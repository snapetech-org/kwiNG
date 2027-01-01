// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "WindowManager.h"
#include "AccountProfileSync.h"
#include "DesktopIntegration.h"
#include "PaneNode.h"
#include "ProfileSync.h"
#include "RunningCommandCheck.h"
#include "Session.h"
#include "StartupTrace.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "TerminalTab.h"
#include "WorkflowStore.h"
#include "TerminalView.h"
#include "ui/QuickTerminalShortcutPortal.h"
#include "settings/PresetEditor.h"
#include "settings/TerminalPaletteModel.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"

#include <KLocalizedQmlContext>
#include <KLocalizedString>
#include <KWindowEffects>
#include <KWindowStateSaver>
#include <KWindowSystem>
#ifdef KWI_HAVE_GLOBAL_ACCEL
#include <KGlobalAccel>
#endif
#include <QCoreApplication>
#include <QAbstractItemModel>
#include <QAction>
#include <QCryptographicHash>
#include <QCursor>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QKeySequence>
#include <QSet>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoopLocker>
#include <QGuiApplication>
#include <QHash>
#include <QKeyEvent>
#include <QMetaObject>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QScreen>
#include <QSize>
#include <QSizeF>
#include <QTimer>
#include <QUuid>
#include <QVariant>
#include <QtAlgorithms>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <utility>

namespace Kwi
{
class WindowManager::WindowContext final : public QObject
{
public:
    WindowContext(TerminalSettings *settings, TerminalPresets *presets, QObject *parent)
        : QObject{parent}
        , sharedSettings{settings}
        , sessions{new TabModel{settings, presets, this}}
        , desktop{new DesktopIntegration{sessions, DesktopIntegration::Mode::Standalone, this}}
    {
        connect(settings, &TerminalSettings::backgroundBlurChanged, this, &WindowContext::updateBlur);
        connect(settings, &TerminalSettings::useDesktopWallpaperChanged, this, &WindowContext::updateBlur);
        connect(settings, &TerminalSettings::backgroundOpacityChanged, this, &WindowContext::updateBlur);
    }

    ~WindowContext() override
    {
        // Destroy QML bindings and render resources before their session owners.
        delete window;
    }

    void updateBlur()
    {
        if (!window) {
            return;
        }

        KWindowEffects::enableBlurBehind(window,
                                         sharedSettings->backgroundBlur() && sharedSettings->backgroundOpacity() < 1 && !sharedSettings->useDesktopWallpaper());
        window->update();
    }

    [[nodiscard]] TerminalSession *findSession(const QUuid &id) const
    {
        if (!window || disposeAfterDrag || id.isNull()) {
            return nullptr;
        }

        const auto snapshot = sessions->sessionSnapshot();
        const auto found = std::ranges::find_if(snapshot, [&id](const auto &session) {
            return session && session->id() == id;
        });
        return found == snapshot.cend() ? nullptr : found->data();
    }

    void rememberNormalGeometry()
    {
        if (window && window->windowState() == Qt::WindowNoState && window->geometry().isValid()) {
            normalGeometry = window->geometry();
        }
    }
    const QString windowId{QUuid::createUuid().toString(QUuid::WithoutBraces)};
    TerminalSettings *const sharedSettings;
    TabModel *sessions;
    DesktopIntegration *desktop;
    PresetEditor *presetEditor{};
    QPointer<QQuickWindow> window{};
    // Keep asynchronous process cleanup alive after the window disappears.
    QEventLoopLocker quitLock{};
    bool disposeAfterDrag{false};
    QRect normalGeometry{};
    QString workspaceGroupId{};

private:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (object == window
            && (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::WindowBlocked
                || (event->type() == QEvent::KeyRelease && !static_cast<QKeyEvent *>(event)->isAutoRepeat()
                    && static_cast<QKeyEvent *>(event)->modifiers() == Qt::NoModifier))) {
            sessions->finishHistoryTraversal();
        }

        if (object == window && (event->type() == QEvent::Move || event->type() == QEvent::Resize)) {
            rememberNormalGeometry();
        }

        return QObject::eventFilter(object, event);
    }
};

namespace {
constexpr int MaxWorkspaceSetWindows = 16;
constexpr int MaxWorkspaceSetRecoverySnapshots = 16;
constexpr qsizetype MaxWorkspaceSetLayoutBytes = 256 * 1024;
constexpr qsizetype MaxWorkspaceSetBytes = MaxWorkspaceSetWindows * MaxWorkspaceSetLayoutBytes + 64 * 1024;
const QString WorkspaceSetRecoveryNamePrefix = QStringLiteral("recovery-set:");
const QString LiveWorkspaceNamePrefix = QStringLiteral("live-workspace:");

struct SavedWorkspaceWindow {
    QByteArray layout;
    QRect geometry;
    QString state;
    QString screen;
    QString recoveryId;
};

struct SavedWorkspaceSet {
    QString name;
    QList<SavedWorkspaceWindow> windows;
};

struct WorkspaceMuxTarget {
    int window{};
    QString key;
    QString provider;
    QString session;
};

void collectWorkspaceMuxTargets(const QJsonObject &node, int window, int tab, int &pane, QList<WorkspaceMuxTarget> &targets)
{
    if (node.value(QStringLiteral("directory")).isString() && node.value(QStringLiteral("preset")).isString()) {
        ++pane;
        const auto provider = node.value(QStringLiteral("context")).toString();
        if (provider == QLatin1String("tmux") || provider == QLatin1String("zellij")) {
            targets.append({window, QString::number(tab) + QLatin1Char(':') + QString::number(pane), provider,
                            node.value(QStringLiteral("muxSession")).toString()});
        }
        return;
    }
    collectWorkspaceMuxTargets(node.value(QStringLiteral("first")).toObject(), window, tab, pane, targets);
    collectWorkspaceMuxTargets(node.value(QStringLiteral("second")).toObject(), window, tab, pane, targets);
}

QList<WorkspaceMuxTarget> workspaceMuxTargets(const SavedWorkspaceSet &set)
{
    QList<WorkspaceMuxTarget> targets;
    for (qsizetype windowIndex = 0; windowIndex < set.windows.size(); ++windowIndex) {
        const auto tabs = QJsonDocument::fromJson(set.windows.at(windowIndex).layout).object().value(QStringLiteral("tabs")).toArray();
        for (qsizetype tabIndex = 0; tabIndex < tabs.size(); ++tabIndex) {
            int pane{};
            collectWorkspaceMuxTargets(tabs.at(tabIndex).toObject().value(QStringLiteral("tree")).toObject(),
                                       static_cast<int>(windowIndex) + 1, static_cast<int>(tabIndex) + 1, pane, targets);
        }
    }
    return targets;
}

QVariantList missingWorkspaceMuxTargets(const SavedWorkspaceSet &set)
{
    const auto targets = workspaceMuxTargets(set);
    if (targets.isEmpty()) return {};
    QSet<QString> availableTmux;
    QSet<QString> availableZellij;
    const bool needsTmux = std::ranges::any_of(targets, [](const WorkspaceMuxTarget &target) { return target.provider == QLatin1String("tmux"); });
    const bool needsZellij = std::ranges::any_of(targets, [](const WorkspaceMuxTarget &target) { return target.provider == QLatin1String("zellij"); });
    if (needsTmux) for (const auto &session : WorkflowStore::muxSessionNames()) availableTmux.insert(session);
    if (needsZellij) for (const auto &session : WorkflowStore::zellijSessionNames()) availableZellij.insert(session);
    QVariantList missing;
    for (const auto &target : targets) {
        const auto &available = target.provider == QLatin1String("tmux") ? availableTmux : availableZellij;
        if (!available.contains(target.session)) {
            missing.append(QVariantMap{{QStringLiteral("window"), target.window}, {QStringLiteral("key"), target.key},
                                       {QStringLiteral("provider"), target.provider}, {QStringLiteral("session"), target.session}});
        }
    }
    return missing;
}

QString workspaceMuxTargetId(int window, const QString &key)
{
    return QString::number(window) + QLatin1Char('/') + key;
}

QString workspaceMuxReviewRevision(const QString &setRevision, const QVariantList &missing)
{
    QJsonArray targets;
    for (const auto &entry : missing) {
        const auto row = entry.toMap();
        targets.append(QJsonObject{{QStringLiteral("window"), row.value(QStringLiteral("window")).toInt()},
                                   {QStringLiteral("key"), row.value(QStringLiteral("key")).toString()},
                                   {QStringLiteral("provider"), row.value(QStringLiteral("provider")).toString()},
                                   {QStringLiteral("session"), row.value(QStringLiteral("session")).toString()}});
    }
    const auto bytes = QJsonDocument(QJsonArray{setRevision, targets}).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

QJsonObject fallbackUnavailableWorkspaceMuxTargets(QJsonObject node, int window, int tab, int &pane, const QSet<QString> &missing)
{
    if (node.value(QStringLiteral("directory")).isString() && node.value(QStringLiteral("preset")).isString()) {
        ++pane;
        const auto provider = node.value(QStringLiteral("context")).toString();
        const auto key = QString::number(tab) + QLatin1Char(':') + QString::number(pane);
        if ((provider == QLatin1String("tmux") || provider == QLatin1String("zellij"))
            && missing.contains(workspaceMuxTargetId(window, key))) {
            node.insert(QStringLiteral("context"), QStringLiteral("local"));
            node.remove(QStringLiteral("muxSession"));
        }
        return node;
    }
    node.insert(QStringLiteral("first"), fallbackUnavailableWorkspaceMuxTargets(
        node.value(QStringLiteral("first")).toObject(), window, tab, pane, missing));
    node.insert(QStringLiteral("second"), fallbackUnavailableWorkspaceMuxTargets(
        node.value(QStringLiteral("second")).toObject(), window, tab, pane, missing));
    return node;
}

QByteArray workspaceLayoutWithMuxFallback(const QByteArray &layoutBytes, int window, const QVariantList &missing)
{
    QSet<QString> keys;
    for (const auto &entry : missing) {
        const auto row = entry.toMap();
        if (row.value(QStringLiteral("window")).toInt() == window)
            keys.insert(workspaceMuxTargetId(window, row.value(QStringLiteral("key")).toString()));
    }
    if (keys.isEmpty()) return layoutBytes;
    auto layout = QJsonDocument::fromJson(layoutBytes).object();
    auto tabs = layout.value(QStringLiteral("tabs")).toArray();
    for (qsizetype tabIndex = 0; tabIndex < tabs.size(); ++tabIndex) {
        auto tab = tabs.at(tabIndex).toObject();
        int pane{};
        tab.insert(QStringLiteral("tree"), fallbackUnavailableWorkspaceMuxTargets(
            tab.value(QStringLiteral("tree")).toObject(), window, static_cast<int>(tabIndex) + 1, pane, keys));
        tabs.replace(tabIndex, tab);
    }
    layout.insert(QStringLiteral("tabs"), tabs);
    return QJsonDocument(layout).toJson(QJsonDocument::Compact);
}

QVariantList reviewWorkspaceSetPanes(QVariantList panes, int window, const QHash<QString, QVariantMap> &missing)
{
    for (auto &paneValue : panes) {
        auto pane = paneValue.toMap();
        const auto key = workspaceMuxTargetId(window, pane.value(QStringLiteral("key")).toString());
        const auto found = missing.constFind(key);
        if (found == missing.cend()) continue;
        const auto &row = *found;
        const auto fallback = i18nc("@info", "Multiplexer session %1 is unavailable or could not be verified: accept a fresh local shell fallback",
                                    row.value(QStringLiteral("session")).toString());
        auto issue = pane.value(QStringLiteral("issue")).toString();
        if (!issue.isEmpty()) issue += QStringLiteral(" · ");
        pane.insert(QStringLiteral("issue"), issue + fallback);
        paneValue = pane;
    }
    return panes;
}

QString workspaceSetDirectory()
{
    const auto dataDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return dataDirectory.isEmpty() ? QString{} : QDir(dataDirectory).filePath(QStringLiteral("workspace-sets"));
}

QString workspaceSetPath(const QString &name)
{
    if (!WorkflowStore::validName(name)) return {};
    const auto filename = QStringLiteral("set-%1.json").arg(QString::fromLatin1(
        QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex()));
    const auto directory = workspaceSetDirectory();
    return directory.isEmpty() ? QString{} : QDir(directory).filePath(filename);
}

QString workspaceSetRecoveryPath(const QString &id)
{
    const QUuid uuid{id};
    if (uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != id) return {};
    const auto directory = workspaceSetDirectory();
    return directory.isEmpty() ? QString{} : QDir(directory).filePath(QStringLiteral("workspace-set-recovery-%1.json").arg(id));
}

QString workspaceSetRecoveryId(const QString &name)
{
    if (!name.startsWith(WorkspaceSetRecoveryNamePrefix)) return {};
    const auto id = name.mid(WorkspaceSetRecoveryNamePrefix.size());
    return workspaceSetRecoveryPath(id).isEmpty() ? QString{} : id;
}

QString liveWorkspaceGroupId(const QString &name)
{
    if (!name.startsWith(LiveWorkspaceNamePrefix)) return {};
    const auto id = name.mid(LiveWorkspaceNamePrefix.size());
    const QUuid uuid{id};
    return uuid.isNull() || uuid.toString(QUuid::WithoutBraces).compare(id, Qt::CaseInsensitive) != 0 ? QString{} : uuid.toString(QUuid::WithoutBraces);
}

QByteArray readWorkspaceSetBytes(const QString &path)
{
    const QFileInfo info(path);
    QFile file(path);
    if (path.isEmpty() || !info.isFile() || info.isSymLink() || info.size() > MaxWorkspaceSetBytes
        || !file.open(QIODevice::ReadOnly)) return {};
    const auto bytes = file.read(MaxWorkspaceSetBytes + 1);
    return bytes.size() <= MaxWorkspaceSetBytes && file.error() == QFileDevice::NoError ? bytes : QByteArray{};
}

std::optional<SavedWorkspaceSet> decodeWorkspaceSet(const QByteArray &bytes, const QString &expectedName = {})
{
    if (bytes.isEmpty() || bytes.size() > MaxWorkspaceSetBytes) return std::nullopt;
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) return std::nullopt;
    const auto object = document.object();
    const auto name = object.value(QStringLiteral("name")).toString();
    const auto values = object.value(QStringLiteral("windows")).toArray();
    if (object.value(QStringLiteral("version")).toInt() != 1 || !WorkflowStore::validName(name)
        || (!expectedName.isEmpty() && name != expectedName) || values.isEmpty() || values.size() > MaxWorkspaceSetWindows) {
        return std::nullopt;
    }

    SavedWorkspaceSet result{name, {}};
    result.windows.reserve(values.size());
    for (const auto &value : values) {
        if (!value.isObject()) return std::nullopt;
        const auto entry = value.toObject();
        const auto layout = entry.value(QStringLiteral("layout")).toObject();
        const auto geometry = entry.value(QStringLiteral("geometry")).toObject();
        const auto state = entry.value(QStringLiteral("state")).toString();
        const auto screen = entry.value(QStringLiteral("screen")).toString();
        const auto recoveryId = entry.value(QStringLiteral("recoveryId")).toString();
        const QUuid recoveryUuid{recoveryId};
        const auto integer = [&geometry](const QString &key, int low, int high) -> std::optional<int> {
            const auto value = geometry.value(key);
            if (!value.isDouble()) return std::nullopt;
            const double number = value.toDouble();
            if (!std::isfinite(number) || std::floor(number) != number || number < low || number > high) return std::nullopt;
            return static_cast<int>(number);
        };
        const auto x = integer(QStringLiteral("x"), -32768, 32768);
        const auto y = integer(QStringLiteral("y"), -32768, 32768);
        const auto width = integer(QStringLiteral("width"), 240, 16384);
        const auto height = integer(QStringLiteral("height"), 180, 16384);
        const auto layoutBytes = QJsonDocument(layout).toJson(QJsonDocument::Compact);
        if (layout.isEmpty() || layoutBytes.size() > MaxWorkspaceSetLayoutBytes || !x || !y || !width || !height
            || (state != QLatin1String("normal") && state != QLatin1String("maximized") && state != QLatin1String("fullscreen"))
            || screen.size() > 256 || !WorkflowStore::validText(screen)
            || (entry.contains(QStringLiteral("recoveryId"))
                && (!entry.value(QStringLiteral("recoveryId")).isString() || recoveryUuid.isNull()
                    || recoveryUuid.toString(QUuid::WithoutBraces) != recoveryId))) {
            return std::nullopt;
        }
        result.windows.append({layoutBytes, QRect(*x, *y, *width, *height), state, screen, recoveryId});
    }
    return result;
}

bool writeWorkspaceSetBytes(const QString &path, const QByteArray &bytes)
{
    if (path.isEmpty() || bytes.isEmpty() || bytes.size() > MaxWorkspaceSetBytes || QFileInfo(path).isSymLink()
        || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        file.cancelWriting();
        return false;
    }
    return true;
}

QString externalWorkspaceSetPath(const QUrl &url)
{
    if (!url.isLocalFile() || !url.host().isEmpty()) return {};
    const QFileInfo file(url.toLocalFile());
    if (!file.isAbsolute() || file.isSymLink()) return {};
    const auto parent = QFileInfo(file.absolutePath()).canonicalFilePath();
    const auto data = QFileInfo(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).canonicalFilePath();
    if (parent.isEmpty() || (!data.isEmpty() && (parent == data || parent.startsWith(data + QLatin1Char('/'))))) return {};
    if (QFileInfo::exists(file.absoluteFilePath()) && !file.isFile()) return {};
    return QDir(parent).filePath(file.fileName());
}

QByteArray readExternalWorkspaceSet(const QUrl &url)
{
    const auto path = externalWorkspaceSetPath(url);
    const QFileInfo info(path);
    QFile file(path);
    if (path.isEmpty() || !info.isFile() || info.isSymLink() || info.size() > MaxWorkspaceSetBytes
        || !file.open(QIODevice::ReadOnly)) return {};
    const auto bytes = file.read(MaxWorkspaceSetBytes + 1);
    return bytes.size() <= MaxWorkspaceSetBytes && file.error() == QFileDevice::NoError ? bytes : QByteArray{};
}

bool writeExternalWorkspaceSet(const QUrl &url, const QByteArray &bytes)
{
    const auto path = externalWorkspaceSetPath(url);
    if (path.isEmpty() || bytes.isEmpty() || bytes.size() > MaxWorkspaceSetBytes) return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly)
        && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}

std::optional<QList<QByteArray>> portableWorkspaceSetLayouts(const QByteArray &bytes, const TabModel &reviewer)
{
    if (bytes.isEmpty() || bytes.size() > MaxWorkspaceSetBytes) return std::nullopt;
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) return std::nullopt;
    const auto object = document.object();
    const auto values = object.value(QStringLiteral("windows")).toArray();
    if (object.value(QStringLiteral("format")).toString() != QLatin1String("kwing-workspace-set")
        || object.value(QStringLiteral("version")).toInt() != 1 || values.isEmpty() || values.size() > MaxWorkspaceSetWindows) {
        return std::nullopt;
    }

    QList<QByteArray> layouts;
    layouts.reserve(values.size());
    for (const auto &value : values) {
        if (!value.isObject()) return std::nullopt;
        const auto layoutValue = value.toObject().value(QStringLiteral("layout"));
        if (!layoutValue.isObject()) return std::nullopt;
        const auto raw = QJsonDocument(layoutValue.toObject()).toJson(QJsonDocument::Compact);
        if (raw.size() > MaxWorkspaceSetLayoutBytes) return std::nullopt;
        const auto portable = reviewer.portableWorkspaceDocument(raw);
        if (portable.isEmpty() || portable.size() > MaxWorkspaceSetLayoutBytes
            || !reviewer.reviewWorkspaceDocument(portable).value(QStringLiteral("valid")).toBool()) return std::nullopt;
        layouts.append(portable);
    }
    return layouts;
}

QString workspaceSetImportRevision(const QByteArray &source, const QString &name, const QByteArray &existing, bool exists)
{
    const auto bytes = QJsonDocument(QJsonArray{QString::fromLatin1(QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex()),
                                                name,
                                                QString::fromLatin1(QCryptographicHash::hash(existing, QCryptographicHash::Sha256).toHex()),
                                                exists})
                           .toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

struct ShortcutRow {
    QModelIndex index;
    QString id, label;
    QList<QKeySequence> pending, applied;
};
int roleNamed(const QAbstractItemModel *model, const QByteArray &name)
{
    return model ? model->roleNames().key(name, -1) : -1;
}
QKeySequence sequence(const QVariant &value)
{
    if (value.metaType() == QMetaType::fromType<QKeySequence>()) return value.value<QKeySequence>();
    return QKeySequence::fromString(value.toString(), QKeySequence::PortableText);
}
QList<ShortcutRow> shortcutRows(QAbstractItemModel *model)
{
    QList<ShortcutRow> rows;
    if (!model) return rows;
    const int actionRole = roleNamed(model,"actionDescription"), primary = roleNamed(model,"shortcut"),
        alternate = roleNamed(model,"alternateShortcut");
    if (actionRole < 0 || primary < 0 || alternate < 0) return rows;
    for (int row = 0; row < model->rowCount(); ++row) {
        const auto index = model->index(row,0);
        auto *action = qobject_cast<QAction *>(model->data(index,actionRole).value<QObject *>());
        if (!action || !action->parent()) continue;
        // The collection name and ActionData name are stable, untranslated
        // identities; multiple preset actions can have the same visible label.
        const auto collection = action->parent()->property("name").toString();
        const auto name = action->property("name").toString();
        if (collection.isEmpty() || name.isEmpty()) continue;
        auto applied = action->shortcuts();
        while (applied.size() < 2) applied.append(QKeySequence());
        rows.append({index, collection + u'/' + name, model->data(index,Qt::DisplayRole).toString(),
            {sequence(model->data(index,primary)),sequence(model->data(index,alternate))},applied});
    }
    return rows;
}
QString relation(const QKeySequence &a,const QKeySequence &b)
{
    if (a.isEmpty() || b.isEmpty()) return {};
    if (a.matches(b)==QKeySequence::ExactMatch) return QStringLiteral("exact");
    if (a.matches(b)==QKeySequence::PartialMatch || b.matches(a)==QKeySequence::PartialMatch)
        return QStringLiteral("prefix");
    return {};
}
QString terminalRoute(const QKeySequence &key, int mode)
{
    if (key.isEmpty()) return {};
    const auto first = key[0];
    const auto modifiers = first.keyboardModifiers();
    const auto code = first.key();
    if (code == Qt::Key_Menu || (code == Qt::Key_F10 && modifiers == Qt::ShiftModifier))
        return i18n("Terminal context menu");
    if (first == QKeyCombination(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_C))
        return i18n("Copy selection. With no selection, no interrupt is sent.");
    if (code == Qt::Key_F3 && (modifiers == Qt::NoModifier || modifiers == Qt::ShiftModifier))
        return i18n("Find next or previous only while a populated Find bar has focus. Otherwise this is terminal input.");
    if (TerminalView::protectsKey(first, mode)) {
        if (key.count() > 1)
            return i18n("The terminal receives the first key. This chord cannot start while the terminal has focus.");
        if (first == QKeyCombination(Qt::ControlModifier, Qt::Key_C))
            return i18n("Sent to the foreground program. In keyboard selection mode this copies and exits selection.");
        if (modifiers.testFlag(Qt::AltModifier))
            return i18n("The terminal receives this Alt combination before tab shortcuts and automatic button mnemonics.");
        return i18n("The terminal receives this key before application shortcuts.");
    }
    if (modifiers == Qt::ControlModifier) {
        switch(code) {
        case Qt::Key_C: return i18n("Interrupt foreground process");
        case Qt::Key_D: return i18n("Shell end-of-input");
        case Qt::Key_Z: return i18n("Suspend foreground process");
        case Qt::Key_R: return i18n("Shell history search");
        case Qt::Key_S: case Qt::Key_Q: return i18n("Terminal flow control (when enabled)");
        case Qt::Key_A: case Qt::Key_E: case Qt::Key_U: case Qt::Key_K: case Qt::Key_W:
        case Qt::Key_B: case Qt::Key_F: case Qt::Key_N: case Qt::Key_P: case Qt::Key_H: case Qt::Key_L:
            return i18n("Common shell or editor navigation");
        default: break;
        }
    }
    if (modifiers == Qt::NoModifier && (code == Qt::Key_Return || code == Qt::Key_Enter || code == Qt::Key_Escape
            || code == Qt::Key_Tab || code == Qt::Key_Backspace || code == Qt::Key_Delete
            || (code >= Qt::Key_Left && code <= Qt::Key_Down) || (code >= Qt::Key_Space && int(code) <= 0xff)))
        return i18n("Ordinary terminal typing or navigation");
    return {};
}
}
QVariantMap WindowManager::pendingShortcutEdits(QAbstractItemModel *model) const
{
    QVariantMap result;
    for (const auto &row : shortcutRows(model)) {
        QVariantMap edits;
        for (int slot=0;slot<2;++slot) if (row.pending[slot]!=row.applied[slot])
            edits.insert(QString::number(slot),row.pending[slot].toString(QKeySequence::PortableText));
        if (!edits.isEmpty()) result.insert(row.id,edits);
    }
    return result;
}
void WindowManager::restoreShortcutEdits(QAbstractItemModel *model,const QVariantMap &edits) const
{
    const auto rows = shortcutRows(model);
    const int primary=roleNamed(model,"shortcut"),alternate=roleNamed(model,"alternateShortcut");
    // Clear deliberately removed bindings first, then restore assigned ones
    // only to the same action. Avoid applying edits to newly inserted rows.
    for (bool clear : {true,false}) {
        for (const auto &row:rows) {
            const auto pending=edits.value(row.id).toMap();
            for(int slot=0;slot<2;++slot){
                const auto id=QString::number(slot);
                if(!pending.contains(id))continue;
                const auto key=QKeySequence::fromString(pending.value(id).toString(),QKeySequence::PortableText);
                if(key.isEmpty()!=clear || key==sequence(model->data(row.index,slot?alternate:primary)))continue;
                model->setData(row.index,QVariant::fromValue(key),slot?alternate:primary);
            }
        }
    }
}
QVariantList WindowManager::shortcutDiagnostics(QAbstractItemModel *model,const QString &probe) const
{
    struct Binding { QString id,label; QKeySequence key; };
    QList<Binding> bindings;
    for (const auto &row:shortcutRows(model)) {
        for(int slot=0;slot<2;++slot) if(!row.pending[slot].isEmpty())
            bindings.append({row.id,slot ? i18n("%1 (alternate)",row.label) : row.label,row.pending[slot]});
    }
    QVariantList result;
    const auto add=[&](const QString &kind,const QString &key,const QString &first,const QString &second) {
        if(result.size()<512)result.append(QVariantMap{{QStringLiteral("kind"),kind},{QStringLiteral("key"),key},
            {QStringLiteral("first"),first},{QStringLiteral("second"),second}});
    };
    const auto inspect=QKeySequence::fromString(probe,QKeySequence::PortableText);
    if(!probe.trimmed().isEmpty() && inspect.isEmpty()){
        add(QStringLiteral("invalid"),probe,i18n("Unrecognized key sequence"),{});
        return result;
    }
    if(!inspect.isEmpty()){
        for(const auto &binding:bindings){
            const auto conflict=relation(inspect,binding.key);
            if(!conflict.isEmpty())add(conflict,binding.key.toString(QKeySequence::NativeText),binding.label,i18n("Inspected sequence"));
        }
        const auto route=terminalRoute(inspect, m_settings->shortcutMode());
        if (!route.isEmpty()) {
            add(QStringLiteral("terminal"), inspect.toString(QKeySequence::NativeText), i18n("Terminal or shell"), route);
        } else {
            add(QStringLiteral("application"), inspect.toString(QKeySequence::NativeText), i18n("Application shortcuts allowed"),
                i18n("Enabled actions or a chord prefix can claim this key. Otherwise the focused terminal receives it."));
        }
        return result;
    }
    for(qsizetype i=0;i<bindings.size();++i){
        const auto &a=bindings[i];
        for(qsizetype j=i+1;j<bindings.size();++j){
            const auto &b=bindings[j];
            const auto conflict=relation(a.key,b.key);
            if(!conflict.isEmpty())add(conflict,a.key.toString(QKeySequence::NativeText),a.label,b.label);
        }
        const auto route=terminalRoute(a.key, m_settings->shortcutMode());
        if(!route.isEmpty() && !(a.id.endsWith(QStringLiteral("/hamburger_menu")) && route==i18n("Terminal context menu")))
            add(QStringLiteral("terminal"),a.key.toString(QKeySequence::NativeText),a.label,route);
    }
    return result;
}

WindowManager::WindowManager(TerminalSettings *settings, TerminalPresets *presets, TerminalPaletteModel *palettes, QObject *parent)
    : QObject{parent}
    , m_settings{settings}
    , m_presets{presets}
    , m_palettes{palettes}
{
    m_activeWorkspaceGroupId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_workspaceSetRecoveryTimer.setSingleShot(true);
    m_workspaceSetRecoveryTimer.setInterval(1500);
    connect(&m_workspaceSetRecoveryTimer, &QTimer::timeout, this, &WindowManager::writeWorkspaceSetRecoverySnapshot);
    const bool traceStartup{StartupTrace::enabled()};
    QElapsedTimer startupPhase;
    if (traceStartup) {
        startupPhase.start();
    }
    m_engine = std::make_unique<QQmlApplicationEngine>();
    if (traceStartup) {
        StartupTrace::duration("qml-engine-created", startupPhase.nsecsElapsed());
        startupPhase.restart();
    }
    m_folderSync = new ProfileSync(this);
    if (traceStartup) {
        StartupTrace::duration("folder-sync-created", startupPhase.nsecsElapsed());
        startupPhase.restart();
    }
    m_accountSync = new AccountProfileSync(this);
    if (traceStartup) {
        StartupTrace::duration("account-sync-created", startupPhase.nsecsElapsed());
        startupPhase.restart();
    }
    KLocalization::setupLocalizedContext(m_engine.get());
    connect(presets, &TerminalPresets::changed, this, &WindowManager::updatePresetActions);
    const auto desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower().split(QLatin1Char(':'));
    const auto kdeFullSession = qEnvironmentVariable("KDE_FULL_SESSION").toLower();
    const bool isKdeSession = desktops.contains(QStringLiteral("kde")) || desktops.contains(QStringLiteral("plasma"))
        || kdeFullSession == QStringLiteral("true") || kdeFullSession == QStringLiteral("1");
#ifdef KWI_HAVE_GLOBAL_ACCEL
    if (isKdeSession) {
        m_quickTerminalShortcutAction = new QAction{this};
        m_quickTerminalShortcutAction->setObjectName(QStringLiteral("summon_quick_terminal_global"));
        m_quickTerminalShortcutAction->setText(i18nc("@action", "Summon Quick Terminal"));
        auto *globalAccel = KGlobalAccel::self();
        const QList<QKeySequence> defaults{QKeySequence(Qt::Key_F12)};
        globalAccel->setDefaultShortcut(m_quickTerminalShortcutAction, defaults);
        globalAccel->setShortcut(m_quickTerminalShortcutAction, defaults);
        connect(m_quickTerminalShortcutAction, &QAction::triggered, this, [this] { summonQuickTerminal(); });
        connect(globalAccel, &KGlobalAccel::globalShortcutChanged, this, [this](QAction *action, const QKeySequence &) {
            if (action == m_quickTerminalShortcutAction) Q_EMIT quickTerminalShortcutChanged();
        });
        Q_EMIT quickTerminalShortcutChanged();
    } else
#endif
    {
#ifdef Q_OS_LINUX
        m_quickTerminalShortcutPortal = new QuickTerminalShortcutPortal(i18nc("@action", "Summon Quick Terminal"), this);
        connect(m_quickTerminalShortcutPortal, &QuickTerminalShortcutPortal::activated, this, [this] { summonQuickTerminal(); });
        connect(m_quickTerminalShortcutPortal, &QuickTerminalShortcutPortal::changed, this, &WindowManager::quickTerminalShortcutChanged);
#endif
    }
    // Only an explicitly opted-in account may access the keychain at launch.
    // Defer this work until the first shell window can become responsive.
    QTimer::singleShot(1500,this,[this]{
        if(m_accountSync->autoReconnectEnabled()&&!m_folderSync->active()&&!m_folderSync->busy()&&!m_accountSync->busy()&&!m_accountSync->active())
            m_accountSync->resumeRemembered(profileSyncModel(),true);
    });
}
TabModel *WindowManager::profileSyncModel()
{
    if(!m_profileModel)m_profileModel=new TabModel(m_settings,m_presets,this);
    return m_profileModel;
}

WindowManager::~WindowManager()
{
    m_workspaceSetRecoveryTimer.stop();
    removeWorkspaceSetRecoverySnapshot();
    clearDrag();

    // Dispose children while members accessed by destroyed callbacks still exist.
    while (!m_windows.isEmpty()) {
        delete m_windows.takeLast();
    }

    qDeleteAll(m_paneContents);
    m_paneContents.clear();
    // Sync objects can own worker tasks which reference the profile model.
    // Destroy them in this order, after disposing all dialog bindings.
    delete m_accountSync; m_accountSync=nullptr;
    delete m_folderSync; m_folderSync=nullptr;
    delete m_profileModel; m_profileModel=nullptr;
}

void WindowManager::updatePresetActions()
{
    if (!m_actionDefinitionsLoaded) {
        return;
    }

    // Use the preset ID in the collection name so saved shortcuts survive a rename.
    // Reuse the action because Kirigami tracks unsaved edits by ActionData pointer.
    QQmlComponent component{m_engine.get(), QStringLiteral("io.github.snapetech_org.kwing"), QStringLiteral("ActionDefinitions.PresetAction")};
    const auto entries = m_presets->entries();
    QHash<QString, QObject *> actions;
    bool changed{false};

    for (const auto &entry : entries) {
        const auto preset = entry.toMap();
        const auto id = preset.value(QStringLiteral("id")).toString();
        const auto label = preset.value(QStringLiteral("label")).toString();
        auto *action = m_presetActions.take(id);

        if (!action) {
            action = component.createWithInitialProperties({{QStringLiteral("presetId"), id}, {QStringLiteral("label"), label}});

            if (!action) {
                qFatal("Could not initialize preset action: %s", qPrintable(component.errorString()));
            }

            action->setParent(m_engine.get());
            changed = true;
        } else if (action->property("label").toString() != label) {
            action->setProperty("label", label);
            changed = true;
        }

        actions.insert(id, action);
    }

    const bool removed{!m_presetActions.isEmpty()};
    qDeleteAll(m_presetActions);
    m_presetActions = std::move(actions);

    if (changed || removed) {
        Q_EMIT presetActionsChanged();
    }
}

QString WindowManager::guideBase() const
{
    return QStringLiteral("https://github.com/snapetech-org/kwiNG/blob/" KWI_GUIDE_REVISION "/docs/");
}

QVariantMap WindowManager::appliedShortcutNames() const
{
    QVariantMap result;
    if (!m_definitions) return result;
    const auto actions = m_definitions->findChildren<QAction *>();
    for (const auto *action : actions) {
        const auto collection = action->parent()->property("name").toString();
        const auto name = action->property("name").toString();
        if (collection.isEmpty() || name.isEmpty()) continue;
        QStringList names;
        const auto sequences = action->shortcuts();
        for (const auto &key : sequences) {
            if (key.isEmpty()) continue;
            names << key.toString(QKeySequence::NativeText) << key.toString(QKeySequence::PortableText);
        }
        names.removeDuplicates();
        result.insert(collection + u'/' + name, names);
    }
    return result;
}

void WindowManager::initializeActionDefinitions()
{
    if (m_actionDefinitionsLoaded) {
        return;
    }

    const bool traceStartup{StartupTrace::enabled()};
    QElapsedTimer startupPhase;
    if (traceStartup) {
        startupPhase.start();
    }

    const auto rootCount = m_engine->rootObjects().size();
    m_engine->loadFromModule(QStringLiteral("io.github.snapetech_org.kwing"), QStringLiteral("ActionDefinitions"));

    if (m_engine->rootObjects().size() <= rootCount) {
        qFatal("Could not initialize application actions.");
    }

    m_actionDefinitionsLoaded = true;
    m_definitions = m_engine->rootObjects().at(rootCount);
    if (m_activeWindow) {
        const auto roots = m_engine->rootObjects();
        if (!roots.isEmpty()) {
            roots.constFirst()->setProperty("pageRow", m_activeWindow->property("pageStack"));
        }
    }
    updatePresetActions();
    Q_EMIT actionDefinitionsReady();
    if (traceStartup) {
        StartupTrace::duration("action-definitions-ready", startupPhase.nsecsElapsed());
    }
}

int WindowManager::count() const
{
    return m_windows.size();
}

QQuickItem *WindowManager::paneContent(PaneNode *pane)
{
    if (!pane || !pane->session()) {
        return nullptr;
    }

    if (auto *content = m_paneContents.value(pane)) {
        return content;
    }

    QQmlComponent component{m_engine.get()};
    component.loadFromModule(QStringLiteral("io.github.snapetech_org.kwing"), QStringLiteral("PaneContent"));
    auto *object = component.createWithInitialProperties({
        {QStringLiteral("pane"), QVariant::fromValue(pane)},
        {QStringLiteral("session"), QVariant::fromValue(pane->session())},
    });
    auto *content = qobject_cast<QQuickItem *>(object);

    if (!content) {
        qWarning() << component.errors();
        delete object;

        return nullptr;
    }

    content->QObject::setParent(this);
    m_paneContents.insert(pane, content);
    connect(pane, &PaneNode::sessionChanged, content, [pane, content] {
        content->setProperty("session", QVariant::fromValue(pane->session()));
    });
    connect(pane, &QObject::destroyed, this, [this, pane] {
        // Remove bindings before the leaf destroys its session.
        delete m_paneContents.take(pane);
    });

    return content;
}

TabModel *WindowManager::sessions(const QQuickWindow *window) const
{
    const auto found = std::ranges::find(m_windows, window, &WindowContext::window);

    return found == m_windows.cend() ? nullptr : (*found)->sessions;
}

PresetEditor *WindowManager::presetEditorFor(TabModel *sessions)
{
    auto *context = contextForSessions(sessions);
    if (!context) return nullptr;
    if (!context->presetEditor) {
        context->presetEditor = new PresetEditor(m_presets, context);
        context->presetEditor->setObjectName(QStringLiteral("windowPresetEditor"));
    }
    return context->presetEditor;
}

WindowManager::WindowContext *WindowManager::contextForSessions(const TabModel *sessionModel) const
{
    const auto found = std::ranges::find(m_windows, sessionModel, &WindowContext::sessions);

    return found == m_windows.cend() ? nullptr : *found;
}

TerminalTab *WindowManager::draggedTab() const
{
    return m_draggedTab;
}

PaneNode *WindowManager::draggedPane() const
{
    return m_draggedPane;
}

QString WindowManager::beginTabDrag(TabModel *source, TerminalTab *tab)
{
    return beginDrag(source, tab, nullptr);
}

QString WindowManager::beginPaneDrag(TabModel *source, TerminalSession *session)
{
    auto *tab = source ? source->tabForSession(session) : nullptr;
    auto *pane = tab ? tab->paneForSession(session) : nullptr;

    return pane ? beginDrag(source, tab, pane) : QString{};
}

QString WindowManager::beginDrag(TabModel *source, TerminalTab *tab, PaneNode *pane)
{
    auto *context = contextForSessions(source);

    if (!m_dragToken.isEmpty() || !context || !tab || source->indexOfTab(tab) < 0 || !context->window || !context->window->isVisible()) {
        return {};
    }

    m_dragToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_dragSource = source;
    m_draggedTab = tab;
    m_draggedPane = pane;
    m_draggingPane = pane != nullptr;

    Q_EMIT dragChanged();

    return m_dragToken;
}

bool WindowManager::acceptsDrag(const QString &token) const
{
    return !m_dragFinishing && !m_dropRecorded && !token.isEmpty() && token == m_dragToken && m_dragSource && m_draggedTab && contextForSessions(m_dragSource)
        && m_dragSource->indexOfTab(m_draggedTab) >= 0
        && (!m_draggingPane || (m_draggedPane && m_draggedTab->paneForSession(m_draggedPane->session()) == m_draggedPane));
}

bool WindowManager::acceptsPaneDrop(const QString &token, TabModel *destination, TerminalSession *target) const
{
    const auto *context = contextForSessions(destination);
    const auto *targetTab = context ? destination->tabForSession(target) : nullptr;

    return acceptsDrag(token) && context && context->window && context->window->isVisible() && targetTab
        && (m_draggingPane ? m_draggedPane->session() != target : m_draggedTab != targetTab);
}

bool WindowManager::dropTab(const QString &token, TabModel *destination, int insertionIndex)
{
    auto *context = contextForSessions(destination);

    if (!acceptsDrag(token) || !context || !context->window || !context->window->isVisible() || destination->count() == 0 || insertionIndex < 0
        || insertionIndex > destination->count()) {
        return false;
    }

    m_dropDestination = destination;
    m_dropAtEnd = insertionIndex == destination->count();
    m_dropBeforeTab = m_dropAtEnd ? nullptr : destination->tabAt(insertionIndex);
    m_dropRecorded = true;

    return true;
}

bool WindowManager::dropPane(const QString &token, TabModel *destination, TerminalSession *target, Qt::Edge edge)
{
    if (!acceptsPaneDrop(token, destination, target) || (edge != Qt::LeftEdge && edge != Qt::RightEdge && edge != Qt::TopEdge && edge != Qt::BottomEdge)) {
        return false;
    }

    m_dropDestination = destination;
    m_dropTargetTab = destination->tabForSession(target);
    m_dropTargetPane = m_dropTargetTab->paneForSession(target);
    m_dropEdge = edge;
    m_dropRecorded = true;

    return true;
}

void WindowManager::finishDrag(const QString &token, int action)
{
    if (token.isEmpty() || token != m_dragToken || m_dragFinishing) {
        return;
    }

    m_dragFinishing = true;

    // Defer teardown until Qt Quick finishes handling the drag event.
    QTimer::singleShot(0, this, [this, token, action] {
        if (token != m_dragToken) {
            return;
        }

        if (action == Qt::MoveAction && m_dropRecorded) {
            completeDrop(token);
        } else {
            clearDrag();
        }
    });
}

void WindowManager::completeDrop(const QString &token)
{
    if (token != m_dragToken) {
        return;
    }

    const QPointer<TabModel> source{m_dragSource};
    const QPointer<TabModel> destination{m_dropDestination};
    const QPointer<TerminalTab> tab{m_draggedTab};
    const QPointer<PaneNode> pane{m_draggedPane};
    const bool draggingPane{m_draggingPane};
    const QPointer<TerminalTab> before{m_dropBeforeTab};
    const bool atEnd{m_dropAtEnd};
    const QPointer<TerminalTab> targetTab{m_dropTargetTab};
    const QPointer<PaneNode> targetPane{m_dropTargetPane};
    const Qt::Edge edge{m_dropEdge};
    clearDrag();
    auto *destinationContext = contextForSessions(destination);

    if (!source || !destination || !tab || !contextForSessions(source) || !destinationContext || !destinationContext->window
        || !destinationContext->window->isVisible() || destination->count() == 0 || source->indexOfTab(tab) < 0
        || (draggingPane && (!pane || tab->paneForSession(pane->session()) != pane))) {
        return;
    }

    // A cross-window drop of the final tab also disposes its window.
    // Check again at drop time, after the asynchronous drag has finished.
    if (source != destination && source->count() == 1 && (!draggingPane || tab->paneCount() == 1)
        && source->blockUnsavedClose()) {
        return;
    }

    TerminalTab *destinationTab = nullptr;

    if (edge != Qt::Edge{}) {
        if (!targetTab || !targetPane || destination->indexOfTab(targetTab) < 0 || targetTab->paneForSession(targetPane->session()) != targetPane
            || (draggingPane ? pane == targetPane : tab == targetTab)) {
            return;
        }

        auto *activeSession = draggingPane ? pane->session() : tab->currentSession();

        if (draggingPane && tab == targetTab) {
            tab->movePane(activeSession, targetPane->session(), edge);
        } else if (draggingPane) {
            destination->adoptPane(source->takePane(activeSession), targetPane->session(), edge);
        } else {
            const std::unique_ptr<TerminalTab> removed{source->takeTab(source->indexOfTab(tab))};
            destination->adoptPane(removed->takeRoot(), targetPane->session(), edge);
        }

        destinationTab = targetTab;
        destinationTab->setCurrentSession(activeSession);
    } else {
        if (!atEnd && (!before || destination->indexOfTab(before) < 0)) {
            return;
        }

        int to{atEnd ? destination->count() : destination->indexOfTab(before)};

        if (draggingPane && tab->paneCount() > 1) {
            destinationTab = new TerminalTab{nullptr};
            destinationTab->insertPane(source->takePane(pane->session()), nullptr, Qt::RightEdge);
            destination->adoptTab(destinationTab, to);
        } else {
            const int from{source->indexOfTab(tab)};
            destinationTab = tab;

            if (source == destination) {
                if (to > from) {
                    --to;
                }

                source->moveTab(from, to);
            } else {
                destination->adoptTab(source->takeTab(from), to);
            }
        }
    }

    destination->setCurrentIndex(destination->indexOfTab(destinationTab));
    activate(destinationContext);
    QMetaObject::invokeMethod(destinationContext->window, "focusTerminal", Qt::QueuedConnection);
}

void WindowManager::clearDrag()
{
    const bool hadDrag{!m_dragToken.isEmpty()};
    const QPointer<WindowContext> sourceContext{contextForSessions(m_dragSource)};
    m_dragSource.clear();
    m_draggedTab.clear();
    m_draggedPane.clear();
    m_draggingPane = false;
    m_dropDestination.clear();
    m_dropBeforeTab.clear();
    m_dropTargetTab.clear();
    m_dropTargetPane.clear();
    m_dropEdge = Qt::Edge{};
    m_dropAtEnd = false;
    m_dropRecorded = false;
    m_dragFinishing = false;
    m_dragToken.clear();

    if (hadDrag) {
        Q_EMIT dragChanged();
    }

    if (sourceContext && sourceContext->disposeAfterDrag) {
        disposeWindow(sourceContext);
    }
}

void WindowManager::disposeWindow(WindowContext *context)
{
    if (context->window && context->window->isVisible()) {
        return;
    }

    if (!m_dragToken.isEmpty() && context->sessions == m_dragSource) {
        context->disposeAfterDrag = true;
    } else {
        context->deleteLater();
    }
}

WindowManager::WindowContext *WindowManager::createWindow()
{
    auto *context = createWindowContext();
    if (!context || !createWindowSurface(context)) {
        return nullptr;
    }
    return context;
}

WindowManager::WindowContext *WindowManager::createWindowContext()
{
    const bool traceStartup{StartupTrace::enabled()};
    QElapsedTimer startupPhase;
    if (traceStartup) {
        startupPhase.start();
    }
    auto *context = new WindowContext{m_settings, m_presets, this};
    context->workspaceGroupId = m_activeWorkspaceGroupId;
    if (traceStartup) {
        StartupTrace::duration("window-context-ready", startupPhase.nsecsElapsed());
    }

    connect(context->sessions, &TabModel::allClosed, context, [this, context] {
        disposeWindow(context);
    });

    connect(context->sessions, &TabModel::currentSessionChanged, this, &WindowManager::updateProgress);
    connect(context->sessions, &TabModel::currentSessionChanged, this, &WindowManager::automationSessionsChanged);
    connect(context->sessions, &TabModel::countChanged, this, &WindowManager::automationSessionsChanged);
    connect(context->sessions, &TabModel::currentIndexChanged, this, &WindowManager::automationSessionsChanged);
    connect(context->sessions, &TabModel::countChanged, this, &WindowManager::panePickerChanged);
    connect(context->sessions, &TabModel::tabPaneCountChanged, this, &WindowManager::panePickerChanged);
    connect(context->sessions, &TabModel::rowsMoved, this, &WindowManager::panePickerChanged);
    connect(context->sessions, &TabModel::countChanged, this, [this] {
        scheduleWorkspaceSetRecoverySnapshot();
    });
    connect(context->sessions, &TabModel::currentIndexChanged, this, [this] {
        scheduleWorkspaceSetRecoverySnapshot();
    });
    connect(context->sessions, &TabModel::currentSessionChanged, this, [this] {
        scheduleWorkspaceSetRecoverySnapshot();
    });
    connect(context->sessions, &TabModel::sessionAdded, this, [this](TerminalSession *) {
        scheduleWorkspaceSetRecoverySnapshot();
    });
    connect(context->sessions, &TabModel::sessionRemoved, this, [this](TerminalSession *) {
        scheduleWorkspaceSetRecoverySnapshot();
    });
    connect(context->sessions, &TabModel::sessionAdded, context, [this, context](TerminalSession *session) {
        Q_EMIT automationSessionsChanged();
        connect(session, &TerminalSession::attentionChanged, context, [this] {
            Q_EMIT panePickerChanged();
        });
        connect(session, &TerminalSession::privatePaneChanged, context, [this] {
            Q_EMIT panePickerChanged();
        });
        connect(session, &TerminalSession::progressChanged, context, [this] {
            updateProgress();
        });
        connect(session, &TerminalSession::privatePaneChanged, context, [this] {
            scheduleWorkspaceSetRecoverySnapshot();
        });
        connect(session, &TerminalSession::privatePaneChanged, this, &WindowManager::automationSessionsChanged);
    });
    connect(context->sessions, &TabModel::sessionRemoved, context, [context](TerminalSession *session) {
        disconnect(session, nullptr, context, nullptr);
    });
    connect(context->sessions, &TabModel::sessionRemoved, this, &WindowManager::automationSessionsChanged);

    connect(context->sessions,
            &TabModel::newWindowRequested,
            this,
            [this](const QString &presetName, const QString &contextDirectory, const QString &inheritedContainer) {
                LaunchOptions options{};
                options.presetName = presetName;
                options.launch.contextDirectory = contextDirectory;
                if (!inheritedContainer.isEmpty()) {
                    options.launch.container = inheritedContainer;
                }
                launch(options);
            });

    connect(context->sessions, &TabModel::detachRequested, this, [this, context](TerminalTab *tab) {
        detach(context, tab);
    });

    connect(context->sessions, &TabModel::quitRequested, this, [this, context](bool force) {
        requestQuit(context, force);
    });

    connect(context->sessions, &TabModel::closeRequestCancelled, this, [this, context] {
        cancelQuit(context->sessions);
    });

    connect(context, &QObject::destroyed, this, [this, context] {
        m_windows.removeAll(context);
        QMetaObject::invokeMethod(this, &WindowManager::panePickerChanged, Qt::QueuedConnection);
        updateProgress();
    });

    m_windows.append(context);

    return context;
}

bool WindowManager::createWindowSurface(WindowContext *context)
{
    if (!context) {
        return false;
    }

    const bool traceStartup{StartupTrace::enabled()};
    QElapsedTimer startupPhase;
    if (traceStartup) {
        startupPhase.start();
    }
    QQmlComponent component{m_engine.get()};
    component.loadFromModule(QStringLiteral("io.github.snapetech_org.kwing"), QStringLiteral("Main"));
    if (traceStartup) {
        StartupTrace::duration("main-qml-loaded", startupPhase.nsecsElapsed());
        startupPhase.restart();
    }
    auto *root = component.createWithInitialProperties({
        {QStringLiteral("appSettings"), QVariant::fromValue(m_settings)},
        {QStringLiteral("terminalPresets"), QVariant::fromValue(m_presets)},
        {QStringLiteral("terminalPalettes"), QVariant::fromValue(m_palettes)},
        {QStringLiteral("sessionModel"), QVariant::fromValue(context->sessions)},
        {QStringLiteral("desktopIntegration"), QVariant::fromValue(context->desktop)},
        {QStringLiteral("windowManager"), QVariant::fromValue(this)},
        {QStringLiteral("continuousProfileSync"), QVariant::fromValue(m_folderSync)},
        {QStringLiteral("accountProfileSync"), QVariant::fromValue(m_accountSync)},
    });
    if (traceStartup) {
        StartupTrace::duration("main-qml-created", startupPhase.nsecsElapsed());
    }

    context->window = qobject_cast<QQuickWindow *>(root);

    if (!context->window) {
        qWarning() << component.errors();
        delete root;
        delete context;

        return false;
    }

    context->window->QObject::setParent(context);
    context->window->installEventFilter(context);
    context->normalGeometry = context->window->geometry();
    context->window->installEventFilter(this);
    connect(context->window,
            &QQuickWindow::frameSwapped,
            context,
            [this, context] {
                const bool actionDefinitionsWereLoaded = m_actionDefinitionsLoaded;
                if (!m_actionDefinitionsLoaded) {
                    initializeActionDefinitions();
                }
                QMetaObject::invokeMethod(context->window, "loadPresetActions");
                if (actionDefinitionsWereLoaded) {
                    QMetaObject::invokeMethod(context->window,
                                              [window = context->window] {
                                                  QMetaObject::invokeMethod(window, "loadWindowActions");
                                              },
                                              Qt::QueuedConnection);
                }
            },
            static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));

    // HACK: Union assumes Quick tab bars are immutable (KDE bug 527467).
    // Look up Union's attached object at runtime to avoid a build dependency.
    // Remove when Qt/Kirigami supports mutable tabs across styles.
    if (auto *tabBar = context->window->findChild<QObject *>(QStringLiteral("terminalTabBar"))) {
        for (auto *object : tabBar->children()) {
            if (!object->inherits("Union::Quick::QuickElement")) {
                continue;
            }

            QObject *hint{};

            if (QMetaObject::invokeMethod(object, "hint", Qt::DirectConnection, Q_RETURN_ARG(QObject *, hint), Q_ARG(QString, QStringLiteral("immutable")))
                && hint) {
                hint->setProperty("when", false);
            }

            break;
        }
    }

    context->desktop->setWindow(context->window);
    context->updateBlur();

    connect(context->window, &QQuickWindow::sceneGraphError, context, [](QQuickWindow::SceneGraphError, const QString &message) {
        qCritical().noquote() << i18n("Could not initialize terminal graphics: %1", message);
        QCoreApplication::exit(1);
    });

    connect(context->window, &QWindow::activeChanged, this, [this, context] {
        if (context->window && context->window->isActive()) {
            setActiveWindow(context->window);
            updateProgress();
        }
    });

    connect(context->window, &QWindow::xChanged, this, [this] {
        scheduleWorkspaceSetRecoverySnapshot();
    });
    connect(context->window, &QWindow::yChanged, this, [this] {
        scheduleWorkspaceSetRecoverySnapshot();
    });
    connect(context->window, &QWindow::widthChanged, this, [this] {
        scheduleWorkspaceSetRecoverySnapshot();
    });
    connect(context->window, &QWindow::heightChanged, this, [this] {
        scheduleWorkspaceSetRecoverySnapshot();
    });
    connect(context->window, &QWindow::windowStateChanged, this, [this] {
        scheduleWorkspaceSetRecoverySnapshot();
    });
    connect(context->sessions, &TabModel::closeConfirmationRequested, context->window, [this, context] {
        activate(context);
    });

    return true;
}

void WindowManager::initializeWindow(WindowContext *context)
{
    if (!m_settings->useCustomWindowSize()) {
        new KWindowStateSaver{context->window, QStringLiteral("MainWindow")};

        return;
    }

    const auto resizeToGrid = [context] {
        if (context->window->windowState() != Qt::WindowNoState) {
            return;
        }

        QSizeF requested;
        QMetaObject::invokeMethod(context->window, "initialWindowSize", Q_RETURN_ARG(QSizeF, requested));
        const QSize size{qCeil(requested.width()), qCeil(requested.height())};
        context->window->resize(size.expandedTo(context->window->minimumSize()).boundedTo(context->window->screen()->availableGeometry().size()));
    };
    resizeToGrid();

    // We get the initial surface scale inbetween show() and delivering the
    // first frame, so we need to derive the initial grid size at that time
    // to take scaling into account.
    const auto scaleConnection = connect(context->window, &QQuickWindow::devicePixelRatioChanged, context, resizeToGrid);
    connect(
        context->window,
        &QQuickWindow::afterAnimating,
        context,
        [scaleConnection] {
            disconnect(scaleConnection);
        },
        Qt::SingleShotConnection);
}

bool WindowManager::eventFilter(QObject *watched, QEvent *event)
{
    bool initializeFromInput{false};
    bool focusedTerminalTextInput{false};
    auto *window = qobject_cast<QQuickWindow *>(watched);
    const auto *terminal = window ? qobject_cast<TerminalView *>(window->activeFocusItem()) : nullptr;
    const bool focusedTerminalInputMethod = terminal && event->type() == QEvent::InputMethod;
    if (event->type() == QEvent::KeyPress) {
        const auto *keyEvent = static_cast<const QKeyEvent *>(event);
        const auto actionModifiers = Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier;
        focusedTerminalTextInput = terminal && !keyEvent->text().isEmpty() && (keyEvent->modifiers() & actionModifiers) == Qt::NoModifier;
    }

    const auto loaderNeedsInitialization = [window](const QString &objectName) {
        if (!window) {
            return false;
        }
        auto *loader = window->findChild<QObject *>(objectName);
        return loader && !loader->property("item").value<QObject *>();
    };
    const bool actionInputEvent = event->type() == QEvent::KeyPress || event->type() == QEvent::MouseButtonPress
        || event->type() == QEvent::TouchBegin || event->type() == QEvent::TabletPress || event->type() == QEvent::InputMethod;
    const bool inputBypassesActionSetup = focusedTerminalTextInput || focusedTerminalInputMethod;
    const bool deferredWindowActionsPending = actionInputEvent && !inputBypassesActionSetup && m_actionDefinitionsLoaded
        && (loaderNeedsInitialization(QStringLiteral("windowActionsLoader"))
            || loaderNeedsInitialization(QStringLiteral("paneActionsLoader")));
    const bool actionSetupPending = !m_actionDefinitionsLoaded || deferredWindowActionsPending;

    switch (event->type()) {
    case QEvent::KeyPress:
        // Plain text already has a destination; don't make it wait for shared action setup.
        initializeFromInput = actionSetupPending && !focusedTerminalTextInput;
        break;
    case QEvent::MouseButtonPress:
    case QEvent::TouchBegin:
    case QEvent::TabletPress:
    case QEvent::InputMethod:
        initializeFromInput = actionSetupPending && !focusedTerminalInputMethod;
        break;
    default:
        break;
    }

    if (initializeFromInput) {
        if (!m_actionDefinitionsLoaded) {
            initializeActionDefinitions();
        }
        QMetaObject::invokeMethod(window, "loadPresetActions");
        QMetaObject::invokeMethod(window, "loadWindowActions");
        std::unique_ptr<QEvent> replay{event->clone()};
        if (replay) {
            QCoreApplication::sendEvent(watched, replay.get());
            return true;
        }
    }

    return QObject::eventFilter(watched, event);
}

void WindowManager::updateProgress()
{
    // Report the last active window, falling back to a surviving window after it closes.
    const auto *model = sessions(m_activeWindow);

    if (!model || model->count() == 0) {
        model = nullptr;

        for (auto candidate = m_windows.crbegin(); candidate != m_windows.crend(); ++candidate) {
            // Assign the model directly without find_if's end check and dereference.
            // cppcheck-suppress useStlAlgorithm
            if ((*candidate)->sessions->count() > 0) {
                model = (*candidate)->sessions;
                break;
            }
        }
    }

    const auto *session = model ? model->currentSession() : nullptr;
    const auto state = session ? session->progressState() : Session::ProgressState::None;
    const int percent = session ? session->progressPercent() : -1;
    // The Unity launcher protocol cannot display indeterminate progress.
    const bool visible =
        session && !session->isFinished() && state != Session::ProgressState::None && state != Session::ProgressState::Indeterminate && percent >= 0;
    QVariantMap properties{{QStringLiteral("progress-visible"), visible}};

    if (visible) {
        properties.insert(QStringLiteral("progress"), percent / 100.0);
    }

    if (m_lastProgress == properties) {
        return;
    }

    m_lastProgress = properties;
    QString launcherId{QStringLiteral("application://") + QGuiApplication::desktopFileName()};

    if (!launcherId.endsWith(QStringLiteral(".desktop"))) {
        launcherId += QStringLiteral(".desktop");
    }

    auto message =
        QDBusMessage::createSignal(QStringLiteral("/io/github/snapetech_org/kwing/UnityLauncher"), QStringLiteral("com.canonical.Unity.LauncherEntry"), QStringLiteral("Update"));
    message.setArguments({launcherId, properties});
    QDBusConnection::sessionBus().send(message);
}

void WindowManager::scheduleWorkspaceSetRecoverySnapshot()
{
    for (const auto *context : m_windows) {
        if (context->window && context->window != m_quickWindow && !context->disposeAfterDrag
            && context->sessions->hasPrivatePanes()) {
            removeWorkspaceSetRecoverySnapshot();
            return;
        }
    }
    if (!m_workspaceSetRecoveryTimer.isActive()) m_workspaceSetRecoveryTimer.start();
}

void WindowManager::removeWorkspaceSetRecoverySnapshot()
{
    if (!m_workspaceSetRecoveryPath.isEmpty()) QFile::remove(m_workspaceSetRecoveryPath);
    m_workspaceSetRecoveryPath.clear();
    m_workspaceSetRecoveryLock.reset();
}

void WindowManager::writeWorkspaceSetRecoverySnapshot()
{
    QJsonArray windows;
    int captured{0};
    for (const auto *context : m_windows) {
        if (!context->window || !context->window->isVisible() || context->sessions->count() == 0
            || context->disposeAfterDrag || context->window == m_quickWindow) continue;
        if (context->sessions->hasPrivatePanes() || captured >= MaxWorkspaceSetWindows) {
            removeWorkspaceSetRecoverySnapshot();
            return;
        }
        const auto recoveryId = context->sessions->refreshRecoverySnapshot();
        const auto layoutBytes = context->sessions->workspaceDocument();
        if (recoveryId.isEmpty() || layoutBytes.isEmpty() || layoutBytes.size() > MaxWorkspaceSetLayoutBytes) {
            removeWorkspaceSetRecoverySnapshot();
            return;
        }
        const auto windowState = context->window->windowState();
        const auto state = windowState == Qt::WindowFullScreen ? QStringLiteral("fullscreen")
            : windowState == Qt::WindowMaximized ? QStringLiteral("maximized") : QStringLiteral("normal");
        const auto geometry = windowState == Qt::WindowNoState || !context->normalGeometry.isValid()
            ? context->window->geometry() : context->normalGeometry;
        if (!geometry.isValid() || geometry.width() < 240 || geometry.height() < 180) {
            removeWorkspaceSetRecoverySnapshot();
            return;
        }
        const auto screen = context->window->screen();
        windows.append(QJsonObject{
            {QStringLiteral("layout"), QJsonDocument::fromJson(layoutBytes).object()},
            {QStringLiteral("geometry"), QJsonObject{{QStringLiteral("x"), geometry.x()},
                                                     {QStringLiteral("y"), geometry.y()},
                                                     {QStringLiteral("width"), geometry.width()},
                                                     {QStringLiteral("height"), geometry.height()}}},
            {QStringLiteral("state"), state},
            {QStringLiteral("screen"), screen ? screen->name() : QString{}},
            {QStringLiteral("recoveryId"), recoveryId}});
        ++captured;
    }
    if (captured < 2) {
        removeWorkspaceSetRecoverySnapshot();
        return;
    }

    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                                 {QStringLiteral("name"), QStringLiteral("Recovered multi-window workspace")},
                                                 {QStringLiteral("windows"), windows}})
                           .toJson(QJsonDocument::Compact);
    if (bytes.size() > MaxWorkspaceSetBytes) {
        removeWorkspaceSetRecoverySnapshot();
        return;
    }

    if (m_workspaceSetRecoveryPath.isEmpty()) {
        const auto directoryPath = workspaceSetDirectory();
        if (directoryPath.isEmpty() || !QDir().mkpath(directoryPath)) {
            m_workspaceSetRecoveryTimer.start(5000);
            return;
        }
        const QDir directory{directoryPath};
        const auto existing = directory.entryInfoList({QStringLiteral("workspace-set-recovery-*.json")},
                                                      QDir::Files | QDir::NoSymLinks, QDir::Time);
        int remaining = existing.size();
        for (auto it = existing.crbegin(); remaining >= MaxWorkspaceSetRecoverySnapshots && it != existing.crend(); ++it) {
            const auto path = it->absoluteFilePath();
            QLockFile lock(path + QStringLiteral(".lock"));
            if (!lock.tryLock(0)) continue;
            if (QFile::remove(path)) --remaining;
        }
        if (remaining >= MaxWorkspaceSetRecoverySnapshots) {
            m_workspaceSetRecoveryTimer.start(5000);
            return;
        }
        for (int attempt = 0; attempt < 8 && m_workspaceSetRecoveryPath.isEmpty(); ++attempt) {
            const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            const auto path = workspaceSetRecoveryPath(id);
            auto lock = std::make_unique<QLockFile>(path + QStringLiteral(".lock"));
            if (!path.isEmpty() && lock->tryLock(0)) {
                m_workspaceSetRecoveryPath = path;
                m_workspaceSetRecoveryLock = std::move(lock);
            }
        }
        if (m_workspaceSetRecoveryPath.isEmpty()) {
            m_workspaceSetRecoveryTimer.start(5000);
            return;
        }
    }

    if (readWorkspaceSetBytes(m_workspaceSetRecoveryPath) != bytes) writeWorkspaceSetBytes(m_workspaceSetRecoveryPath, bytes);
    m_workspaceSetRecoveryTimer.start(5000);
}

QList<QPointer<TerminalSession>> WindowManager::sessionSnapshot() const
{
    QList<QPointer<TerminalSession>> snapshot{};

    for (const auto *context : m_windows) {
        // Flatten session lists with Qt's bulk append; transform maps individual entries.
        // cppcheck-suppress useStlAlgorithm
        snapshot.append(context->sessions->sessionSnapshot());
    }

    return snapshot;
}

void WindowManager::requestQuit(WindowContext *context, bool force)
{
    // Cancellation signals must finish before advancing the quit generation.
    for (auto *candidate : std::as_const(m_windows)) {
        candidate->sessions->cancelClose();
    }

    // Preflight every window before tearing any of them down, including after async checks.
    for (auto *candidate : std::as_const(m_windows)) {
        if (candidate->sessions->blockUnsavedClose()) {
            activate(candidate);
            return;
        }
    }
    const auto serial = ++m_quitRequestSerial;

    if (!force && m_settings->confirmCloseRunning()) {
        m_quitRequester = context->sessions;
        const auto snapshot = sessionSnapshot();
        const QPointer<WindowContext> requester{context};
        checkRunningCommands(snapshot, this, [this, snapshot, requester, serial](bool running) {
            if (!requester || serial != m_quitRequestSerial) {
                return;
            }

            if (snapshot != sessionSnapshot()) {
                requestQuit(requester, false);
            } else if (m_settings->confirmCloseRunning() && (running || std::ranges::any_of(m_windows, [](auto *window) {
                return window->sessions->pinnedCount() > 0;
            }))) {
                requester->sessions->requestCloseConfirmation(TabModel::CloseScope::Application);
            } else {
                requestQuit(requester, true);
            }
        });

        return;
    }

    for (auto *candidate : std::as_const(m_windows)) {
        candidate->sessions->closeAll(true);
    }
}

void WindowManager::cancelQuit(const TabModel *source)
{
    ++m_quitRequestSerial;
    const auto requester = std::exchange(m_quitRequester, {});

    if (requester && requester != source) {
        requester->cancelClose();
    }
}

void WindowManager::setActiveWindow(QQuickWindow *window)
{
    m_activeWindow = window;
    m_engine->setIncubationController(window->incubationController());
    if (m_actionDefinitionsLoaded) {
        const auto roots = m_engine->rootObjects();
        if (!roots.isEmpty()) {
            roots.constFirst()->setProperty("pageRow", window->property("pageStack"));
        }
    }
}

void WindowManager::activate(WindowContext *context, bool fullscreen)
{
    auto states = context->window->windowStates() & ~Qt::WindowMinimized;

    if (fullscreen) {
        states |= Qt::WindowFullScreen;
    }

    context->window->setWindowStates(states);
    context->window->setVisible(true);
    setActiveWindow(context->window);
    updateProgress();
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    context->window->raise();
    context->window->requestActivate();
#else
    KWindowSystem::updateStartupId(context->window);
    KWindowSystem::activateWindow(context->window);
#endif
}

QVariantList WindowManager::describeSessions() const
{
    QVariantList entries;
    int windowIndex{0};

    for (const auto *context : m_windows) {
        if (!context->window || context->disposeAfterDrag || context->sessions->count() == 0) {
            continue;
        }

        const auto *model = context->sessions;
        int tabIndex{0};

        for (int row = 0; row < model->count(); ++row) {
            const auto *tab = model->tabAt(row);
            int paneIndex{0};

            for (const auto *session : tab->sessions()) {
                if (session->privatePane()) {
                    continue;
                }
                entries.append(QVariantMap{
                    {QStringLiteral("sessionId"), session->id().toString(QUuid::WithoutBraces)},
                    {QStringLiteral("windowIndex"), windowIndex},
                    {QStringLiteral("tabIndex"), tabIndex},
                    {QStringLiteral("paneIndex"), paneIndex},
                    {QStringLiteral("selected"), session == model->currentSession()},
                });
                ++paneIndex;
            }

            if (paneIndex > 0) {
                ++tabIndex;
            }
        }

        if (tabIndex > 0) {
            ++windowIndex;
        }
    }

    return entries;
}

QVariantMap WindowManager::workgroupClippingAction(const QString &operation, const QString &sessionId,
                                                    const QString &type, const QString &title, const QString &detail,
                                                    const QString &clippingId)
{
    const QUuid id{sessionId};
    const QString stableId = id.isNull() ? QString{} : id.toString(QUuid::WithoutBraces);
    const auto result = [&stableId](bool ok, const QString &code, const QString &message, const QString &createdId = QString{}) {
        QVariantMap response{{QStringLiteral("schemaVersion"), 1}, {QStringLiteral("ok"), ok},
                             {QStringLiteral("code"), code}, {QStringLiteral("sessionId"), stableId},
                             {QStringLiteral("message"), message}};
        if (!createdId.isEmpty()) response.insert(QStringLiteral("clippingId"), createdId);
        return response;
    };
    if (operation != QLatin1String("addClipping") && operation != QLatin1String("deleteClipping")
        && operation != QLatin1String("archiveClippings")) {
        return result(false, QStringLiteral("invalid_operation"), QStringLiteral("Unknown Workgroup Clippings operation."));
    }
    bool invalidArguments{false};
    if (operation == QLatin1String("addClipping")) {
        invalidArguments = !clippingId.isEmpty();
    } else if (operation == QLatin1String("deleteClipping")) {
        invalidArguments = !type.isEmpty() || !title.isEmpty() || !detail.isEmpty() || clippingId.isEmpty();
    } else {
        invalidArguments = !type.isEmpty() || !title.isEmpty() || !detail.isEmpty() || !clippingId.isEmpty();
    }
    if (invalidArguments) return result(false, QStringLiteral("invalid_arguments"), QStringLiteral("Arguments do not match the requested clipping action."));
    if (id.isNull()) return result(false, QStringLiteral("invalid_id"), QStringLiteral("The pane ID is not a valid session ID."));

    for (auto *context : std::as_const(m_windows)) {
        if (!context || !context->window || context->disposeAfterDrag) continue;
        const auto snapshot = context->sessions->sessionSnapshot();
        const auto found = std::ranges::find_if(snapshot, [&id](const auto &session) {
            return session && session->id() == id;
        });
        if (found == snapshot.cend()) continue;
        auto *session = found->data();
        if (!session || session->privatePane()) {
            return result(false, QStringLiteral("unavailable"), QStringLiteral("Pane is unavailable, private, or no longer running."));
        }
        if (context->sessions->activeWorkgroup(session).isEmpty()) {
            return result(false, QStringLiteral("not_in_workgroup"), QStringLiteral("The pane is not in an active Workgroup."));
        }
        if (session->state() != Session::State::Running) {
            return result(false, QStringLiteral("unavailable"), QStringLiteral("Pane is unavailable, private, or no longer running."));
        }
        if (operation == QLatin1String("addClipping")) {
            const auto clippingType = type.isEmpty() ? QStringLiteral("Note") : type;
            const auto createdId = context->sessions->addTypedWorkgroupClipping(session, clippingType, title, detail);
            return createdId.isEmpty()
                ? result(false, QStringLiteral("rejected"), QStringLiteral("The clipping was rejected by Workgroup limits or session state."))
                : result(true, QStringLiteral("added"), QStringLiteral("Clipping added to the Workgroup."), createdId);
        }
        if (operation == QLatin1String("deleteClipping")) {
            const bool removed = context->sessions->removeWorkgroupClipping(session, clippingId);
            return result(removed, removed ? QStringLiteral("deleted") : QStringLiteral("unavailable"),
                          removed ? QStringLiteral("Clipping removed from the Workgroup.")
                                  : QStringLiteral("Clipping is unavailable, archived, or no longer exists."));
        }
        const bool archived = context->sessions->archiveWorkgroupClippings(session);
        return result(archived, archived ? QStringLiteral("archived") : QStringLiteral("rejected"),
                      archived ? QStringLiteral("Workgroup Clippings archived and live list cleared.")
                               : QStringLiteral("The live list is empty or cannot be archived."));
    }
    return result(false, QStringLiteral("unavailable"), QStringLiteral("Pane is unavailable, private, or no longer exists."));
}

QList<QPair<QPointer<TerminalSession>, QString>> WindowManager::historySearchTargets(const TabModel *scope) const
{
    QList<QPair<QPointer<TerminalSession>, QString>> result;
    int index = 0;
    for (const auto *context : m_windows) {
        if (!context->window || context->disposeAfterDrag) continue;
        ++index;
        if (scope && context->sessions != scope) continue;
        const auto label = i18nc("@item", "Window %1", index);
        for (const auto &session : context->sessions->sessionSnapshot()) result.append(qMakePair(session, label));
    }
    return result;
}

static QVariantList recoverySetEntries(const QDir &directory)
{
    QVariantList result;
    if (!directory.exists()) return result;
    const auto recoveryFiles = directory.entryInfoList({QStringLiteral("workspace-set-recovery-*.json")},
                                                       QDir::Files | QDir::NoSymLinks, QDir::Time);
    for (const auto &file : recoveryFiles) {
        const QString prefix = QStringLiteral("workspace-set-recovery-");
        const auto base = file.completeBaseName();
        if (!base.startsWith(prefix)) continue;
        const auto id = base.mid(prefix.size());
        const auto path = workspaceSetRecoveryPath(id);
        if (path.isEmpty() || QFileInfo(path).absoluteFilePath() != file.absoluteFilePath()) continue;
        QLockFile lock(path + QStringLiteral(".lock"));
        if (!lock.tryLock(0)) continue;
        const auto bytes = readWorkspaceSetBytes(path);
        const auto set = decodeWorkspaceSet(bytes);
        if (!set || set->windows.size() < 2) continue;
        result.append(QVariantMap{{QStringLiteral("name"), QStringLiteral("recovery-set:%1").arg(id)},
                                  {QStringLiteral("label"), i18nc("@item", "Recovered window set · %1",
                                                                    file.lastModified().toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")))},
                                  {QStringLiteral("kind"), QStringLiteral("recovery")},
                                  {QStringLiteral("windows"), set->windows.size()},
                                  {QStringLiteral("revision"), QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())}});
    }
    return result;
}

static bool canAutoRecover(const QVariantMap &review)
{
    const auto panes = review.value(QStringLiteral("panes")).toList();
    return review.value(QStringLiteral("valid")).toBool() && !review.value(QStringLiteral("needsReplacement")).toBool()
        && !panes.isEmpty() && std::ranges::all_of(panes, [](const QVariant &row) {
            return row.toMap().value(QStringLiteral("context")).toString() == QLatin1String("local");
        });
}

QVariantList WindowManager::workspaceSetEntries() const
{
    QVariantList result;
    const QDir directory{workspaceSetDirectory()};
    if (directory.exists()) {
        const auto files = directory.entryInfoList({QStringLiteral("set-*.json")}, QDir::Files, QDir::Name);
        for (const auto &file : files) {
            const auto bytes = readWorkspaceSetBytes(file.absoluteFilePath());
            const auto set = decodeWorkspaceSet(bytes);
            if (!set || workspaceSetPath(set->name) != file.absoluteFilePath()) continue;
            bool running{false};
            for (auto groupIt = m_workspaceGroupSetNames.cbegin(); groupIt != m_workspaceGroupSetNames.cend() && !running; ++groupIt) {
                if (groupIt.value() != set->name) continue;
                const auto groupId = groupIt.key();
                running = std::ranges::any_of(m_windows, [&groupId](const WindowContext *context) {
                    return context && context->window && context->sessions->count() > 0
                        && !context->disposeAfterDrag && context->workspaceGroupId == groupId;
                });
            }
            result.append(QVariantMap{{QStringLiteral("name"), set->name},
                                      {QStringLiteral("label"), i18nc("@item", "%1 · %2 windows", set->name, set->windows.size())},
                                      {QStringLiteral("kind"), QStringLiteral("saved")},
                                      {QStringLiteral("running"), running},
                                      {QStringLiteral("windows"), set->windows.size()},
                                      {QStringLiteral("revision"), QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())}});
        }
        result.append(recoverySetEntries(directory));
    }
    for (auto it = m_hiddenWorkspaceGroups.cbegin(); it != m_hiddenWorkspaceGroups.cend(); ++it) {
        const QString name{LiveWorkspaceNamePrefix + it.key()};
        const auto review = reviewWorkspaceSet(name);
        if (!review.value(QStringLiteral("valid")).toBool()) continue;
        auto label = m_workspaceGroupLabels.value(it.key());
        if (label.isEmpty()) label = i18nc("@item", "Running workspace");
        result.append(QVariantMap{{QStringLiteral("name"), name},
                                  {QStringLiteral("label"), i18nc("@item", "%1 · %2 running windows", label,
                                                                    review.value(QStringLiteral("windows")).toList().size())},
                                  {QStringLiteral("kind"), QStringLiteral("live")},
                                  {QStringLiteral("windows"), review.value(QStringLiteral("windows")).toList().size()},
                                  {QStringLiteral("revision"), review.value(QStringLiteral("revision"))}});
    }
    std::ranges::sort(result, {}, [](const QVariant &value) { return value.toMap().value(QStringLiteral("name")).toString(); });
    return result;
}

QVariantMap WindowManager::reviewWorkspaceSet(const QString &name) const
{
    const auto liveGroupId = liveWorkspaceGroupId(name);
    if (!liveGroupId.isEmpty()) {
        const auto group = m_hiddenWorkspaceGroups.constFind(liveGroupId);
        if (group == m_hiddenWorkspaceGroups.cend()) return {{QStringLiteral("valid"), false}};
        QJsonArray windowsJson;
        QVariantList windows;
        bool needsReplacement{false};
        bool containsPrivatePanes{false};
        int tabCount{0};
        int paneCount{0};
        int index{0};
        TabModel reviewer{m_settings, m_presets};
        for (const auto &weakContext : *group) {
            auto *context = weakContext.data();
            if (!context || !context->window || context->disposeAfterDrag || context->sessions->count() == 0
                || context->window == m_quickWindow) continue;
            const bool privatePanes = context->sessions->hasPrivatePanes();
            const auto layoutBytes = privatePanes ? QByteArray{} : context->sessions->workspaceDocument();
            const auto review = privatePanes
                ? QVariantMap{{QStringLiteral("valid"), true}, {QStringLiteral("tabs"), context->sessions->count()}, {QStringLiteral("panes"), QVariantList{}}}
                : reviewer.reviewWorkspaceDocument(layoutBytes);
            if ((!privatePanes && layoutBytes.isEmpty()) || !review.value(QStringLiteral("valid")).toBool()) return {{QStringLiteral("valid"), false}};
            containsPrivatePanes |= privatePanes;
            const int tabs = context->sessions->count();
            const auto sessions = context->sessions->sessionSnapshot();
            const int panes = static_cast<int>(std::ranges::count_if(sessions, [](const auto &session) { return session && !session->privatePane(); }));
            tabCount += tabs;
            paneCount += panes;
            const auto state = context->window->windowState();
            const QString stateName = state == Qt::WindowFullScreen ? QStringLiteral("fullscreen")
                : state == Qt::WindowMaximized ? QStringLiteral("maximized") : QStringLiteral("normal");
            const auto geometry = context->window->windowState() == Qt::WindowNoState || !context->normalGeometry.isValid()
                ? context->window->geometry() : context->normalGeometry;
            if (!geometry.isValid() || geometry.width() < 240 || geometry.height() < 180) return {{QStringLiteral("valid"), false}};
            const auto screen = context->window->screen();
            QJsonObject windowJson{{QStringLiteral("geometry"), QJsonObject{{QStringLiteral("x"), geometry.x()},
                                                                             {QStringLiteral("y"), geometry.y()},
                                                                             {QStringLiteral("width"), geometry.width()},
                                                                             {QStringLiteral("height"), geometry.height()}}},
                                   {QStringLiteral("state"), stateName},
                                   {QStringLiteral("screen"), screen ? screen->name() : QString{}},
                                   {QStringLiteral("privatePanes"), privatePanes},
                                   {QStringLiteral("tabs"), tabs},
                                   {QStringLiteral("panes"), panes}};
            if (!privatePanes) windowJson.insert(QStringLiteral("layout"), QJsonDocument::fromJson(layoutBytes).object());
            windowsJson.append(windowJson);
            auto displayReview = review;
            displayReview.insert(QStringLiteral("needsReplacement"), false);
            if (!privatePanes) {
                QVariantList safePanes;
                const auto paneRows = review.value(QStringLiteral("panes")).toList();
                if (paneRows.size() != sessions.size()) return {{QStringLiteral("valid"), false}};
                for (qsizetype paneIndex = 0; paneIndex < paneRows.size(); ++paneIndex) {
                    const auto &paneValue = paneRows[paneIndex];
                    const auto session = sessions.at(paneIndex);
                    if (!session || session->privatePane()) return {{QStringLiteral("valid"), false}};
                    auto pane = paneValue.toMap();
                    pane.insert(QStringLiteral("issue"), QString{});
                    pane.insert(QStringLiteral("paneId"), session->id().toString(QUuid::WithoutBraces));
                    safePanes.append(pane);
                }
                displayReview.insert(QStringLiteral("panes"), safePanes);
            }
            windows.append(QVariantMap{{QStringLiteral("index"), ++index},
                                       {QStringLiteral("state"), stateName},
                                       {QStringLiteral("x"), geometry.x()},
                                       {QStringLiteral("y"), geometry.y()},
                                       {QStringLiteral("width"), geometry.width()},
                                       {QStringLiteral("height"), geometry.height()},
                                       {QStringLiteral("privatePanes"), privatePanes},
                                       {QStringLiteral("review"), displayReview}});
        }
        if (windows.isEmpty()) return {{QStringLiteral("valid"), false}};
        const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                                     {QStringLiteral("name"), name},
                                                     {QStringLiteral("windows"), windowsJson}})
                               .toJson(QJsonDocument::Compact);
        return {{QStringLiteral("valid"), true},
                {QStringLiteral("name"), name},
                {QStringLiteral("revision"), QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())},
                {QStringLiteral("kind"), QStringLiteral("live")},
                {QStringLiteral("windows"), windows},
                {QStringLiteral("tabs"), tabCount},
                {QStringLiteral("panes"), paneCount},
                {QStringLiteral("containsPrivatePanes"), containsPrivatePanes},
                {QStringLiteral("needsReplacement"), needsReplacement}};
    }
    const auto recoveryId = workspaceSetRecoveryId(name);
    const auto path = recoveryId.isEmpty() ? workspaceSetPath(name) : workspaceSetRecoveryPath(recoveryId);
    std::unique_ptr<QLockFile> recoveryLock;
    if (!recoveryId.isEmpty()) {
        recoveryLock = std::make_unique<QLockFile>(path + QStringLiteral(".lock"));
        if (!recoveryLock->tryLock(0)) return {{QStringLiteral("valid"), false}};
    }
    const auto bytes = readWorkspaceSetBytes(path);
    const auto set = decodeWorkspaceSet(bytes, recoveryId.isEmpty() ? name : QString{});
    if (!set || path.isEmpty() || QFileInfo(path).absoluteFilePath() != path) return {{QStringLiteral("valid"), false}};

    const auto setRevision = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    const auto missingMuxTargets = missingWorkspaceMuxTargets(*set);
    const auto muxRevision = workspaceMuxReviewRevision(setRevision, missingMuxTargets);
    QHash<QString, QVariantMap> missingByPane;
    QSet<int> windowsWithMissingMux;
    for (const auto &entry : missingMuxTargets) {
        const auto target = entry.toMap();
        missingByPane.insert(workspaceMuxTargetId(target.value(QStringLiteral("window")).toInt(),
                                                   target.value(QStringLiteral("key")).toString()), target);
        windowsWithMissingMux.insert(target.value(QStringLiteral("window")).toInt());
    }
    QVariantList windows;
    bool needsReplacement = !missingMuxTargets.isEmpty();
    int tabCount{0};
    int paneCount{0};
    TabModel reviewer{m_settings, m_presets};
    for (qsizetype index = 0; index < set->windows.size(); ++index) {
        const auto &saved = set->windows[index];
        const auto review = reviewer.reviewWorkspaceDocument(saved.layout);
        if (!review.value(QStringLiteral("valid")).toBool()) return {{QStringLiteral("valid"), false}};
        needsReplacement |= review.value(QStringLiteral("needsReplacement")).toBool();
        tabCount += review.value(QStringLiteral("tabs")).toInt();
        paneCount += review.value(QStringLiteral("panes")).toList().size();
        auto windowReview = review;
        auto paneRows = reviewWorkspaceSetPanes(review.value(QStringLiteral("panes")).toList(), static_cast<int>(index) + 1, missingByPane);
        const bool windowHasMissingMux = windowsWithMissingMux.contains(static_cast<int>(index) + 1);
        windowReview.insert(QStringLiteral("panes"), paneRows);
        if (windowHasMissingMux) windowReview.insert(QStringLiteral("needsReplacement"), true);
        windows.append(QVariantMap{{QStringLiteral("index"), index + 1},
                                   {QStringLiteral("state"), saved.state},
                                   {QStringLiteral("x"), saved.geometry.x()},
                                   {QStringLiteral("y"), saved.geometry.y()},
                                   {QStringLiteral("width"), saved.geometry.width()},
                                   {QStringLiteral("height"), saved.geometry.height()},
                                   {QStringLiteral("review"), windowReview}});
    }
    return {{QStringLiteral("valid"), true},
            {QStringLiteral("name"), set->name},
            {QStringLiteral("revision"), setRevision},
            {QStringLiteral("muxReviewRevision"), muxRevision},
            {QStringLiteral("missingMuxTargets"), missingMuxTargets},
            {QStringLiteral("kind"), recoveryId.isEmpty() ? QStringLiteral("saved") : QStringLiteral("recovery")},
            {QStringLiteral("windows"), windows},
            {QStringLiteral("tabs"), tabCount},
            {QStringLiteral("panes"), paneCount},
            {QStringLiteral("needsReplacement"), needsReplacement}};
}

QVariantMap WindowManager::previewLiveWorkspacePane(const QString &name, const QString &revision,
                                                     const QString &paneId, bool confirmed) const
{
    const auto groupId = liveWorkspaceGroupId(name);
    const QUuid id{paneId};
    if (!confirmed || groupId.isEmpty() || revision.isEmpty() || id.isNull()
        || id.toString(QUuid::WithoutBraces) != paneId || !m_hiddenWorkspaceGroups.contains(groupId)) {
        return {{QStringLiteral("valid"), false}};
    }
    const auto review = reviewWorkspaceSet(name);
    if (!review.value(QStringLiteral("valid")).toBool() || review.value(QStringLiteral("revision")).toString() != revision) {
        return {{QStringLiteral("valid"), false}};
    }
    const auto group = m_hiddenWorkspaceGroups.constFind(groupId);
    for (const auto &weakContext : *group) {
        auto *context = weakContext.data();
        auto *session = context ? context->findSession(id) : nullptr;
        if (!session) continue;
        if (session->privatePane() || session->alternateScreen()) return {{QStringLiteral("valid"), false}};
        bool complete{false};
        auto text = session->recentHistorySample(complete).right(8192);
        if (!complete) return {{QStringLiteral("valid"), false}};
        if (!text.isEmpty() && text.at(0).isLowSurrogate()) text.remove(0, 1);
        if (!WorkflowStore::validText(text)) return {{QStringLiteral("valid"), false}};
        return {{QStringLiteral("valid"), true}, {QStringLiteral("text"), text}};
    }
    return {{QStringLiteral("valid"), false}};
}

bool WindowManager::saveWorkspaceSet(const QString &name, const QString &expectedRevision)
{
    if (!WorkflowStore::validName(name) || name.startsWith(WorkspaceSetRecoveryNamePrefix)
        || name.startsWith(LiveWorkspaceNamePrefix)) return false;
    QJsonArray windows;
    int captured{0};
    for (const auto *context : m_windows) {
        if (!context->window || !context->window->isVisible() || context->sessions->count() == 0
            || context->disposeAfterDrag || context->window == m_quickWindow
            || context->workspaceGroupId != m_activeWorkspaceGroupId) continue;
        if (context->sessions->hasPrivatePanes() || captured >= MaxWorkspaceSetWindows) return false;
        const auto layoutBytes = context->sessions->workspaceDocument();
        if (layoutBytes.isEmpty() || layoutBytes.size() > MaxWorkspaceSetLayoutBytes) return false;
        const auto state = context->window->windowState();
        const QString stateName = state == Qt::WindowFullScreen ? QStringLiteral("fullscreen")
            : state == Qt::WindowMaximized ? QStringLiteral("maximized") : QStringLiteral("normal");
        const auto geometry = context->window->windowState() == Qt::WindowNoState || !context->normalGeometry.isValid()
            ? context->window->geometry() : context->normalGeometry;
        if (!geometry.isValid() || geometry.width() < 240 || geometry.height() < 180) return false;
        const auto screen = context->window->screen();
        const auto layout = QJsonDocument::fromJson(layoutBytes).object();
        windows.append(QJsonObject{{QStringLiteral("layout"), layout},
                                   {QStringLiteral("geometry"), QJsonObject{{QStringLiteral("x"), geometry.x()},
                                                                            {QStringLiteral("y"), geometry.y()},
                                                                            {QStringLiteral("width"), geometry.width()},
                                                                            {QStringLiteral("height"), geometry.height()}}},
                                   {QStringLiteral("state"), stateName},
                                   {QStringLiteral("screen"), screen ? screen->name() : QString{}}});
        ++captured;
    }
    if (captured == 0) return false;
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("name"), name},
                                                 {QStringLiteral("windows"), windows}}).toJson(QJsonDocument::Compact);
    if (bytes.size() > MaxWorkspaceSetBytes) return false;
    const auto path = workspaceSetPath(name);
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QLockFile lock(path + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return false;
    const auto existing = readWorkspaceSetBytes(path);
    if (QFileInfo::exists(path)) {
        if (existing.isEmpty() || !decodeWorkspaceSet(existing, name)
            || QString::fromLatin1(QCryptographicHash::hash(existing, QCryptographicHash::Sha256).toHex()) != expectedRevision) return false;
    } else if (!expectedRevision.isEmpty()) {
        return false;
    }
    if (!writeWorkspaceSetBytes(path, bytes)) return false;
    for (auto it = m_workspaceGroupSetNames.begin(); it != m_workspaceGroupSetNames.end();) {
        if (it.value() == name) it = m_workspaceGroupSetNames.erase(it);
        else ++it;
    }
    m_workspaceGroupLabels.insert(m_activeWorkspaceGroupId, name);
    m_workspaceGroupSetNames.insert(m_activeWorkspaceGroupId, name);
    return true;
}

bool WindowManager::exportWorkspaceSet(const QString &name, const QString &revision, const QUrl &file) const
{
    if (!WorkflowStore::validName(name) || name.startsWith(WorkspaceSetRecoveryNamePrefix)
        || name.startsWith(LiveWorkspaceNamePrefix) || revision.isEmpty()) return false;
    const auto sourcePath = workspaceSetPath(name);
    if (sourcePath.isEmpty()) return false;
    QLockFile lock(sourcePath + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return false;
    const auto source = readWorkspaceSetBytes(sourcePath);
    const auto set = decodeWorkspaceSet(source, name);
    if (!set || QString::fromLatin1(QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex()) != revision) return false;

    TabModel reviewer{m_settings, m_presets};
    QJsonArray windows;
    for (const auto &saved : set->windows) {
        const auto layout = reviewer.portableWorkspaceDocument(saved.layout);
        if (layout.isEmpty() || layout.size() > MaxWorkspaceSetLayoutBytes
            || !reviewer.reviewWorkspaceDocument(layout).value(QStringLiteral("valid")).toBool()) return false;
        windows.append(QJsonObject{{QStringLiteral("layout"), QJsonDocument::fromJson(layout).object()}});
    }
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("format"), QStringLiteral("kwing-workspace-set")},
                                                 {QStringLiteral("version"), 1},
                                                 {QStringLiteral("windows"), windows}})
                           .toJson(QJsonDocument::Compact);
    return bytes.size() <= MaxWorkspaceSetBytes && writeExternalWorkspaceSet(file, bytes);
}

QVariantMap WindowManager::reviewWorkspaceSetImport(const QString &name, const QUrl &file) const
{
    if (!WorkflowStore::validName(name) || name.startsWith(WorkspaceSetRecoveryNamePrefix)
        || name.startsWith(LiveWorkspaceNamePrefix)) return {{QStringLiteral("valid"), false}};
    const auto destination = workspaceSetPath(name);
    if (destination.isEmpty() || QFileInfo(destination).isSymLink()) return {{QStringLiteral("valid"), false}};
    const bool exists = QFileInfo::exists(destination);
    const auto existing = exists ? readWorkspaceSetBytes(destination) : QByteArray{};
    if (exists && !decodeWorkspaceSet(existing, name)) return {{QStringLiteral("valid"), false}};

    const auto source = readExternalWorkspaceSet(file);
    TabModel reviewer{m_settings, m_presets};
    const auto layouts = portableWorkspaceSetLayouts(source, reviewer);
    if (!layouts) return {{QStringLiteral("valid"), false}};

    QVariantList windows;
    bool needsReplacement{false};
    int tabs{0};
    int panes{0};
    for (qsizetype index = 0; index < layouts->size(); ++index) {
        const auto &layout = layouts->at(index);
        const auto review = reviewer.reviewWorkspaceDocument(layout);
        if (!review.value(QStringLiteral("valid")).toBool()) return {{QStringLiteral("valid"), false}};
        needsReplacement |= review.value(QStringLiteral("needsReplacement")).toBool();
        tabs += review.value(QStringLiteral("tabs")).toInt();
        panes += review.value(QStringLiteral("panes")).toList().size();
        windows.append(QVariantMap{{QStringLiteral("index"), index + 1},
                                   {QStringLiteral("state"), QStringLiteral("normal")},
                                   {QStringLiteral("x"), 80 + static_cast<int>(index) * 32},
                                   {QStringLiteral("y"), 80 + static_cast<int>(index) * 32},
                                   {QStringLiteral("width"), 920},
                                   {QStringLiteral("height"), 640},
                                   {QStringLiteral("review"), review}});
    }
    return {{QStringLiteral("valid"), true},
            {QStringLiteral("name"), name},
            {QStringLiteral("revision"), workspaceSetImportRevision(source, name, existing, exists)},
            {QStringLiteral("kind"), QStringLiteral("import")},
            {QStringLiteral("windows"), windows},
            {QStringLiteral("tabs"), tabs},
            {QStringLiteral("panes"), panes},
            {QStringLiteral("needsReplacement"), needsReplacement},
            {QStringLiteral("exists"), exists}};
}

bool WindowManager::importWorkspaceSet(const QString &name, const QUrl &file, const QString &revision, bool replace)
{
    if (!WorkflowStore::validName(name) || name.startsWith(WorkspaceSetRecoveryNamePrefix)
        || name.startsWith(LiveWorkspaceNamePrefix) || revision.isEmpty()) return false;
    const auto destination = workspaceSetPath(name);
    if (destination.isEmpty() || QFileInfo(destination).isSymLink() || !QDir().mkpath(QFileInfo(destination).absolutePath())) return false;
    QLockFile lock(destination + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return false;
    const bool exists = QFileInfo::exists(destination);
    const auto existing = exists ? readWorkspaceSetBytes(destination) : QByteArray{};
    if ((exists && (!replace || !decodeWorkspaceSet(existing, name))) || (!exists && replace)) return false;
    const auto source = readExternalWorkspaceSet(file);
    if (workspaceSetImportRevision(source, name, existing, exists) != revision) return false;
    TabModel reviewer{m_settings, m_presets};
    const auto layouts = portableWorkspaceSetLayouts(source, reviewer);
    if (!layouts) return false;

    QJsonArray windows;
    for (qsizetype index = 0; index < layouts->size(); ++index) {
        const int offset = static_cast<int>(index) * 32;
        windows.append(QJsonObject{{QStringLiteral("layout"), QJsonDocument::fromJson(layouts->at(index)).object()},
                                   {QStringLiteral("geometry"), QJsonObject{{QStringLiteral("x"), 80 + offset},
                                                                            {QStringLiteral("y"), 80 + offset},
                                                                            {QStringLiteral("width"), 920},
                                                                            {QStringLiteral("height"), 640}}},
                                   {QStringLiteral("state"), QStringLiteral("normal")},
                                   {QStringLiteral("screen"), QString{}}});
    }
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                                 {QStringLiteral("name"), name},
                                                 {QStringLiteral("windows"), windows}})
                           .toJson(QJsonDocument::Compact);
    if (bytes.size() > MaxWorkspaceSetBytes || !writeWorkspaceSetBytes(destination, bytes)) return false;
    return true;
}

bool WindowManager::removeWorkspaceSet(const QString &name, const QString &revision)
{
    if (!liveWorkspaceGroupId(name).isEmpty()) return false;
    const auto recoveryId = workspaceSetRecoveryId(name);
    const auto path = recoveryId.isEmpty() ? workspaceSetPath(name) : workspaceSetRecoveryPath(recoveryId);
    if (path.isEmpty() || revision.isEmpty() || QFileInfo(path).isSymLink()) return false;
    QLockFile lock(path + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return false;
    const auto bytes = readWorkspaceSetBytes(path);
    if (!decodeWorkspaceSet(bytes, recoveryId.isEmpty() ? name : QString{})
        || QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()) != revision
        || !QFile::remove(path)) return false;
    if (recoveryId.isEmpty()) {
        for (auto it = m_workspaceGroupSetNames.begin(); it != m_workspaceGroupSetNames.end();) {
            if (it.value() == name) it = m_workspaceGroupSetNames.erase(it);
            else ++it;
        }
    }
    return true;
}

bool WindowManager::switchWorkspaceSet(const QString &name, const QString &revision, bool allowReplacement)
{
    const auto review = reviewWorkspaceSet(name);
    if (!review.value(QStringLiteral("valid")).toBool() || revision.isEmpty()
        || review.value(QStringLiteral("revision")).toString() != revision) return false;

    const auto liveGroupId = liveWorkspaceGroupId(name);
    QString targetGroupId = liveGroupId;
    if (targetGroupId.isEmpty()) {
        for (auto it = m_workspaceGroupSetNames.cbegin(); it != m_workspaceGroupSetNames.cend(); ++it) {
            if (it.value() == name) {
                targetGroupId = it.key();
                break;
            }
        }
    }
    const bool hasRunningTarget = !targetGroupId.isEmpty()
        && (targetGroupId == m_activeWorkspaceGroupId || m_hiddenWorkspaceGroups.contains(targetGroupId));
    if (!hasRunningTarget && review.value(QStringLiteral("needsReplacement")).toBool() && !allowReplacement) return false;

    const QString previousGroupId = m_activeWorkspaceGroupId;
    const auto hideVisibleGroup = [this](const QString &groupId) {
        QList<QPointer<WindowContext>> hidden;
        for (auto *context : m_windows) {
            if (!context || !context->window || context->disposeAfterDrag
                || context->sessions->count() == 0 || context->window == m_quickWindow || context->workspaceGroupId != groupId) continue;
            hidden.append(context);
        }
        if (hidden.isEmpty()) {
            m_hiddenWorkspaceGroups.remove(groupId);
            return;
        }
        for (const auto &context : hidden) context->window->setVisible(false);
        m_hiddenWorkspaceGroups.insert(groupId, hidden);
    };
    const auto showHiddenGroup = [this, &hideVisibleGroup, &previousGroupId](const QString &groupId) {
        if (groupId == previousGroupId) return true;
        const auto found = m_hiddenWorkspaceGroups.constFind(groupId);
        if (found == m_hiddenWorkspaceGroups.cend()) return false;
        QList<QPointer<WindowContext>> shown;
        for (const auto &weakContext : *found) {
            auto *context = weakContext.data();
            if (!context || !context->window || context->disposeAfterDrag || context->sessions->count() == 0
                || context->window == m_quickWindow) continue;
            context->window->setVisible(true);
            shown.append(context);
        }
        if (shown.isEmpty()) {
            m_hiddenWorkspaceGroups.remove(groupId);
            return false;
        }
        m_hiddenWorkspaceGroups.remove(groupId);
        m_activeWorkspaceGroupId = groupId;
        m_previousWorkspaceGroupId = previousGroupId;
        activate(shown.constLast());
        hideVisibleGroup(previousGroupId);
        scheduleWorkspaceSetRecoverySnapshot();
        return true;
    };

    if (!targetGroupId.isEmpty() && targetGroupId == previousGroupId) return true;
    if (!targetGroupId.isEmpty() && m_hiddenWorkspaceGroups.contains(targetGroupId)) return showHiddenGroup(targetGroupId);

    const auto recoveryId = workspaceSetRecoveryId(name);
    if (recoveryId.isEmpty() && targetGroupId.isEmpty()) {
        // A saved set without a live counterpart becomes a new running group.
        targetGroupId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    if (targetGroupId.isEmpty()) targetGroupId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_activeWorkspaceGroupId = targetGroupId;
    if (!restoreWorkspaceSet(name, revision, allowReplacement, review.value(QStringLiteral("muxReviewRevision")).toString())) {
        m_activeWorkspaceGroupId = previousGroupId;
        return false;
    }
    if (recoveryId.isEmpty()) {
        for (auto it = m_workspaceGroupSetNames.begin(); it != m_workspaceGroupSetNames.end();) {
            if (it.value() == name) it = m_workspaceGroupSetNames.erase(it);
            else ++it;
        }
        m_workspaceGroupLabels.insert(targetGroupId, name);
        m_workspaceGroupSetNames.insert(targetGroupId, name);
    } else {
        m_workspaceGroupLabels.insert(targetGroupId, i18nc("@item", "Recovered workspace"));
    }
    m_previousWorkspaceGroupId = previousGroupId;
    hideVisibleGroup(previousGroupId);
    scheduleWorkspaceSetRecoverySnapshot();
    return true;
}

bool WindowManager::switchPreviousWorkspace()
{
    if (m_previousWorkspaceGroupId.isEmpty()) return false;
    const auto name = LiveWorkspaceNamePrefix + m_previousWorkspaceGroupId;
    const auto review = reviewWorkspaceSet(name);
    if (!review.value(QStringLiteral("valid")).toBool()) {
        m_previousWorkspaceGroupId.clear();
        return false;
    }
    return switchWorkspaceSet(name, review.value(QStringLiteral("revision")).toString(), false);
}

bool WindowManager::restoreWorkspaceSet(const QString &name, const QString &revision, bool allowReplacement,
                                        const QString &muxReviewRevision)
{
    const auto recoveryId = workspaceSetRecoveryId(name);
    const auto path = recoveryId.isEmpty() ? workspaceSetPath(name) : workspaceSetRecoveryPath(recoveryId);
    if (path.isEmpty() || revision.isEmpty()) return false;
    QLockFile lock(path + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return false;
    const auto bytes = readWorkspaceSetBytes(path);
    const auto set = decodeWorkspaceSet(bytes, recoveryId.isEmpty() ? name : QString{});
    if (!set || QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()) != revision) return false;
    const auto missingMuxTargets = missingWorkspaceMuxTargets(*set);
    if (muxReviewRevision.isEmpty() || workspaceMuxReviewRevision(revision, missingMuxTargets) != muxReviewRevision
        || (!missingMuxTargets.isEmpty() && !allowReplacement)) return false;

    TabModel reviewer{m_settings, m_presets};
    for (const auto &saved : set->windows) {
        const auto review = reviewer.reviewWorkspaceDocument(saved.layout);
        if (!review.value(QStringLiteral("valid")).toBool()
            || (review.value(QStringLiteral("needsReplacement")).toBool() && !allowReplacement)) return false;
    }

    QList<WindowContext *> created;
    for (qsizetype index = 0; index < set->windows.size(); ++index) {
        const auto &saved = set->windows.at(index);
        const auto launchLayout = workspaceLayoutWithMuxFallback(saved.layout, static_cast<int>(index) + 1, missingMuxTargets);
        auto *context = createWindow();
        if (!context || !context->sessions->restoreWorkspaceDocument(
                launchLayout,
                QString::fromLatin1(QCryptographicHash::hash(launchLayout, QCryptographicHash::Sha256).toHex()),
                allowReplacement)) {
            if (context) created.append(context);
            for (auto *opened : created) {
                if (opened->sessions->count() > 0) opened->sessions->closeAll(true);
                else disposeWindow(opened);
            }
            return false;
        }
        created.append(context);
    }

    for (qsizetype index = 0; index < created.size(); ++index) {
        auto *context = created[index];
        const auto &saved = set->windows[index];
        auto *screen = QGuiApplication::primaryScreen();
        for (auto *candidate : QGuiApplication::screens()) {
            if (!saved.screen.isEmpty() && candidate->name() == saved.screen) {
                screen = candidate;
                break;
            }
        }
        if (screen) context->window->setScreen(screen);
        initializeWindow(context);
        QRect geometry = saved.geometry;
        if (screen) {
            const auto available = screen->availableGeometry();
            geometry.setWidth(qBound(240, geometry.width(), qMax(240, available.width())));
            geometry.setHeight(qBound(180, geometry.height(), qMax(180, available.height())));
            const int visible = qMin(80, qMin(geometry.width(), geometry.height()));
            geometry.moveLeft(qBound(available.left() - geometry.width() + visible, geometry.left(), available.right() - visible + 1));
            geometry.moveTop(qBound(available.top() - geometry.height() + visible, geometry.top(), available.bottom() - visible + 1));
        }
        context->window->setGeometry(geometry);
        context->normalGeometry = geometry;
        if (saved.state == QLatin1String("maximized")) context->window->setWindowState(Qt::WindowMaximized);
        else if (saved.state == QLatin1String("fullscreen")) context->window->setWindowState(Qt::WindowFullScreen);
        context->window->setVisible(true);
    }
    activate(created.constLast());
    if (!recoveryId.isEmpty()) {
        for (const auto &saved : set->windows) {
            if (!saved.recoveryId.isEmpty()) TabModel::removeRecoverySnapshotById(saved.recoveryId);
        }
        QFile::remove(path);
    }
    return true;
}

bool WindowManager::historySearchContains(const TerminalSession *session) const
{
    if (!session || session->privatePane() || session->alternateScreen()) return false;
    for (const auto *context : m_windows)
        if (context->findSession(session->id()) == session) return true;
    return false;
}

bool WindowManager::focusHistorySession(const QString &id)
{
    const QUuid uuid(id);
    for (auto *context : m_windows) {
        if (auto *session = context->findSession(uuid); session && !session->privatePane() && !session->alternateScreen()) {
            return focusSession(uuid);
        }
    }
    return false;
}

QVariantList WindowManager::panePickerEntries(TabModel *source) const
{
    QVariantList result;
    if (!contextForSessions(source)) {
        return result;
    }
    // Local results retain custom tab names. A foreign tab's name can
    // originate from a private sibling, so only expose the public pane.
    result = source->paneEntries();
    int number = 0;
    for (const auto *context : m_windows) {
        if (!context->window || context->disposeAfterDrag) {
            continue;
        }
        ++number;
        if (context->sessions == source) {
            continue;
        }
        const auto entries = context->sessions->paneEntries();
        for (const auto &entry : entries) {
            auto row = entry.toMap();
            auto *session = row.value(QStringLiteral("session")).value<TerminalSession *>();
            if (!session || session->privatePane()) {
                continue;
            }
            row.insert(QStringLiteral("label"), session->title());
            auto contextLabel = i18nc("@item", "Window %1", number);
            contextLabel += QStringLiteral(" · ");
            contextLabel += row.value(QStringLiteral("context")).toString();
            row.insert(QStringLiteral("context"), contextLabel);
            result.append(row);
        }
    }
    return result;
}

int WindowManager::pendingBellTabs(TabModel *source) const
{
    if (!contextForSessions(source)) {
        return 0;
    }
    int total = 0;
    for (const auto *context : m_windows) {
        if (!context->window || context->disposeAfterDrag) {
            continue;
        }
        const auto *model = context->sessions;
        for (int index = 0; index < model->count(); ++index) {
            const auto *tab = model->tabAt(index);
            if (tab && tab->bellPending() && (source == model || std::ranges::any_of(tab->allSessions(), [](const TerminalSession *session) {
                return !session->privatePane() && session->bellPending();
            }))) {
                ++total;
            }
        }
    }
    return total;
}

bool WindowManager::focusPickedPane(TabModel *source, const QString &id)
{
    return contextForSessions(source) && (source->activatePaneId(id) || focusSession(QUuid(id)));
}

bool WindowManager::focusSession(const QUuid &id)
{
    for (auto *context : std::as_const(m_windows)) {
        if (auto *session = context->findSession(id); session && !session->privatePane()) {
            context->sessions->activateSession(session);
            activate(context);
            QMetaObject::invokeMethod(context->window, "focusTerminal");
            return true;
        }
    }

    return false;
}

bool WindowManager::summonQuickTerminal()
{
    return toggleQuickTerminal() != nullptr;
}
QString WindowManager::quickTerminalGlobalShortcut() const
{
#ifdef KWI_HAVE_GLOBAL_ACCEL
    if (m_quickTerminalShortcutAction) {
        const auto shortcuts = KGlobalAccel::self()->shortcut(m_quickTerminalShortcutAction);
        if (!shortcuts.isEmpty()) return shortcuts.first().toString(QKeySequence::NativeText);
    }
#endif
    if (m_quickTerminalShortcutPortal) return m_quickTerminalShortcutPortal->triggerDescription();
    return {};
}
bool WindowManager::quickTerminalGlobalShortcutSupported() const
{
    return m_quickTerminalShortcutAction != nullptr
        || (m_quickTerminalShortcutPortal && m_quickTerminalShortcutPortal->supported());
}
bool WindowManager::configureQuickTerminalGlobalShortcut()
{
    if (m_quickTerminalShortcutAction) {
        const auto executable = QStandardPaths::findExecutable(QStringLiteral("kcmshell6"));
        return !executable.isEmpty() && QProcess::startDetached(executable, {QStringLiteral("keys")});
    }
    return m_quickTerminalShortcutPortal && m_quickTerminalShortcutPortal->configure();
}
bool WindowManager::minimizeQuickTerminal()
{
    if (!m_quickWindow) return false;
    m_quickWindow->setWindowStates(m_quickWindow->windowStates() | Qt::WindowMinimized);
    return true;
}
QQuickWindow *WindowManager::toggleQuickTerminal()
{
    if (m_quickWindow) {
        for (auto *context : std::as_const(m_windows)) {
            if (context->window != m_quickWindow || context->sessions->count() == 0) continue;
            // A dedicated terminal is minimized rather than closed. The same
            // PTYs continue to live; no command is replayed on repeated summon.
            if (m_quickWindow->isActive() && !(m_quickWindow->windowStates() & Qt::WindowMinimized)) {
                minimizeQuickTerminal();
            } else {
                activate(context);
                QMetaObject::invokeMethod(context->window, "focusTerminal", Qt::QueuedConnection);
            }
            return m_quickWindow;
        }
        m_quickWindow.clear();
    }
    QScreen *screen{};
    const auto screenPreference = m_settings->quickTerminalScreen();
    if (screenPreference == QLatin1String("primary")) {
        screen = QGuiApplication::primaryScreen();
    } else if (screenPreference == QLatin1String("pointer")) {
        screen = QGuiApplication::screenAt(QCursor::pos());
    }
    if (!screen) screen = m_activeWindow ? m_activeWindow->screen() : QGuiApplication::primaryScreen();
    if (!screen) screen = QGuiApplication::primaryScreen();
    const auto area = screen ? screen->availableGeometry() : QRect{};
    LaunchOptions options;
    options.launch.command = QStringList{};
    options.launch.directory = QDir::homePath();
    options.launch.container = QString{};
    options.presetName = TerminalPresets::builtinPresetName();
    auto *window = launch(options);
    if (!window) return nullptr;
    m_quickWindow = window;
    if (!area.isEmpty()) {
        const int widthPercent = qBound(30, m_settings->quickTerminalWidthPercent(), 100);
        const int heightPercent = qBound(20, m_settings->quickTerminalHeightPercent(), 100);
        window->resize(qMax(window->minimumWidth(), qRound(area.width() * widthPercent / 100.0)),
                       qMax(window->minimumHeight(), qRound(area.height() * heightPercent / 100.0)));
        // Wayland compositors own placement; on X11 center at the screen top.
        if (QGuiApplication::platformName() == QLatin1String("xcb"))
            window->setPosition(area.center().x() - window->width() / 2, area.top());
    }
    connect(window, &QWindow::activeChanged, this, [this, window] {
        if (window->isActive() || !m_settings->quickTerminalHideOnFocusLoss()) return;
        const QPointer<QQuickWindow> quickWindow{window};
        QTimer::singleShot(120, this, [this, quickWindow] {
            if (quickWindow && m_quickWindow == quickWindow && !quickWindow->isActive()) minimizeQuickTerminal();
        });
    });
    window->setProperty("quickTerminalWindow", true);
    return window;
}

QQuickWindow *WindowManager::launch(const LaunchOptions &options)
{
    if (options.quickTerminal) return toggleQuickTerminal();
    if (!options.presetName.isEmpty() && !m_presets->preset(options.presetName)) {
        qWarning().noquote() << i18n("The terminal preset %1 is not available.", options.presetName);

        return nullptr;
    }

    if (options.splitEdge) {
        for (auto *candidate : std::as_const(m_windows)) {
            auto *target = candidate->findSession(options.targetId);

            if (!target) {
                continue;
            }

            if (!candidate->sessions->splitPane(target, *options.splitEdge, options.launch, options.presetName, options.hold)) {
                return nullptr;
            }

            activate(candidate);
            QMetaObject::invokeMethod(candidate->window, "focusTerminal");

            return candidate->window;
        }

        qWarning().noquote() << i18n("The target terminal pane is no longer available.");

        return nullptr;
    }

    WindowContext *context = nullptr;

    if (options.newTab && !m_windows.isEmpty()) {
        for (auto *candidate : std::as_const(m_windows)) {
            // Assign the context directly without find_if's end check and dereference.
            // cppcheck-suppress useStlAlgorithm
            if (candidate->window == m_activeWindow && candidate->sessions->count() > 0
                && candidate->window != m_quickWindow) {
                context = candidate;
                break;
            }
        }

        if (!context) {
            // A drag may be keeping an already closed window context alive.
            for (auto candidate = m_windows.crbegin(); candidate != m_windows.crend(); ++candidate) {
                // Assign the context directly without find_if's end check and dereference.
                // cppcheck-suppress useStlAlgorithm
                if ((*candidate)->sessions->count() > 0 && (*candidate)->window != m_quickWindow) {
                    context = *candidate;
                    break;
                }
            }
        }
    }

    const bool newWindow{!context};
    const bool plainStartup = options.startup && m_windows.isEmpty() && !options.newTab
        && !options.launch.command && !options.launch.container && options.launch.environmentChanges.isEmpty()
        && options.launch.directory.isEmpty() && options.presetName.isEmpty() && options.title.isEmpty() && !options.hold;
    const bool initialStartup = options.startup && m_windows.isEmpty() && !options.newTab;
    QString pendingRecovery;
    if (plainStartup) {
        // Prefer an intact set over its component checkpoints. Multiple candidates require a choice.
        const auto sets = recoverySetEntries(QDir(workspaceSetDirectory()));
        if (!sets.isEmpty()) {
            pendingRecovery = sets.constFirst().toMap().value(QStringLiteral("name")).toString();
            if (m_settings->autoRecoverWorkspaces() && sets.size() == 1) {
                const auto review = reviewWorkspaceSet(pendingRecovery);
                const auto windows = review.value(QStringLiteral("windows")).toList();
                if (!windows.isEmpty() && std::ranges::all_of(windows, [](const QVariant &window) {
                        return canAutoRecover(window.toMap().value(QStringLiteral("review")).toMap());
                    }) && restoreWorkspaceSet(pendingRecovery, review.value(QStringLiteral("revision")).toString(), false,
                                               review.value(QStringLiteral("muxReviewRevision")).toString())) {
                    if (options.fullscreen) m_activeWindow->setWindowState(Qt::WindowFullScreen);
                    return m_activeWindow.data();
                }
            }
        }
    }

    LaunchRequest request{options.launch};
    QString presetName{options.presetName};
    bool restored = false;

    if (newWindow) {
        // Reject a missing explicit preset before creating any QML window.
        if(!options.presetName.isEmpty()&&!m_presets->preset(options.presetName))return nullptr;
        if (initialStartup && (!plainStartup || (pendingRecovery.isEmpty() && !m_settings->restoreLastLayoutOnStartup()))) {
            context = createWindowContext();
            if (!context) {
                return nullptr;
            }

            const bool shouldPrelaunchSession = !plainStartup || context->sessions->recoveryEntries().isEmpty();
            if (shouldPrelaunchSession) {
                restored = context->sessions->launchTab(request, presetName, options.hold, options.title, false, true);
                if (!restored) {
                    delete context;
                    return nullptr;
                }
            }

            if (!createWindowSurface(context)) {
                return nullptr;
            }
        } else {
            context = createWindow();
        }
    }

    if (!context) {
        return nullptr;
    }

    if (options.newTab && context->sessions->currentSession()) {
        const auto *current = context->sessions->currentSession();

        if (request.contextDirectory.isEmpty()) {
            request.contextDirectory = current->workingDirectory();
        }

        if (presetName.isEmpty()) {
            presetName = current->currentPresetName();
        }
    }

    if (!restored && plainStartup && pendingRecovery.isEmpty()) {
        const auto snapshots = context->sessions->recoveryEntries();
        if (!snapshots.isEmpty()) {
            pendingRecovery = snapshots.constFirst().toMap().value(QStringLiteral("name")).toString();
            if (m_settings->autoRecoverWorkspaces() && snapshots.size() == 1) {
                const auto review = context->sessions->reviewWorkspace(pendingRecovery);
                restored = canAutoRecover(review)
                    && context->sessions->restoreWorkspace(pendingRecovery, review.value(QStringLiteral("revision")).toString(), false);
                if (restored) pendingRecovery.clear();
            }
        }
    }
    if (!pendingRecovery.isEmpty()) context->window->setProperty("pendingRecovery", pendingRecovery);
    if (!restored && plainStartup && m_settings->restoreLastLayoutOnStartup()) restored = context->sessions->restoreLayout();
    if (!restored && !context->sessions->launchTab(request, presetName, options.hold, options.title)) {
        if(newWindow)disposeWindow(context);
        return nullptr;
    }

    if (newWindow) {
        context->window->setProperty("gettingStartedHintEligible", (!options.launch.command || options.launch.command->isEmpty()) && !options.hold);
        initializeWindow(context);
    }

    activate(context, options.fullscreen);

    return context->window;
}

QVariantList WindowManager::tabDestinations(TabModel *source) const
{
    QVariantList result;
    int number = 0;
    for (const auto *context : m_windows) {
        ++number;
        if (context->sessions == source || !context->window || context->disposeAfterDrag || !context->sessions->count()) continue;
        const auto label = context->sessions->hasPrivatePanes() ? i18n("Window %1", number)
            : i18n("Window %1 — %2", number, context->window->title().simplified().left(48));
        result.append(QVariantMap{{QStringLiteral("id"), context->windowId}, {QStringLiteral("label"), label}});
    }
    return result;
}

bool WindowManager::moveTabToWindow(TabModel *source, TerminalTab *tab, const QString &windowId)
{
    if (!source || !tab || !contextForSessions(source) || source->indexOfTab(tab) < 0 || m_draggedTab) return false;
    for (auto *context : std::as_const(m_windows)) {
        if (context->windowId != windowId || context->sessions == source || context->disposeAfterDrag
            || !context->window || !context->sessions->count()) continue;
        if (source->count() == 1 && source->blockUnsavedClose()) {
            return false;
        }
        context->sessions->adoptTab(source->takeTab(source->indexOfTab(tab)));
        activate(context);
        QMetaObject::invokeMethod(context->window, "focusTerminal", Qt::QueuedConnection);
        return true;
    }
    return false;
}

bool WindowManager::detachTabs(TabModel *source, const QVariantList &tabs)
{
    if (!source || !contextForSessions(source) || m_draggedTab || m_dragSource) return false;
    const auto selected = source->orderedSelection(tabs);
    if (selected.isEmpty() || (source->count() == selected.size() && source->blockUnsavedClose())) return false;
    auto *destination = createWindow();
    if (!destination) return false;
    auto *current = source->currentTab();
    const auto folded = source->collapsedGroups();
    for (auto *tab : selected) destination->sessions->adoptTab(source->takeTab(source->indexOfTab(tab)));
    for (const auto &group : folded) {
        if (destination->sessions->tabGroups().contains(group)) destination->sessions->toggleTabGroup(group);
    }
    if (selected.contains(current)) destination->sessions->setCurrentIndex(destination->sessions->indexOfTab(current));
    initializeWindow(destination);
    activate(destination);
    QMetaObject::invokeMethod(destination->window, "focusTerminal", Qt::QueuedConnection);
    return true;
}

void WindowManager::detach(WindowContext *source, TerminalTab *tab)
{
    const int index{source->sessions->indexOfTab(tab)};

    if (index < 0 || (source->sessions->count() == 1 && source->sessions->blockUnsavedClose())) {
        return;
    }

    auto *destination = createWindow();

    if (!destination) {
        return;
    }

    destination->sessions->adoptTab(source->sessions->takeTab(index));
    initializeWindow(destination);
    activate(destination);
    QMetaObject::invokeMethod(destination->window, "focusTerminal", Qt::QueuedConnection);
}

void WindowManager::detachPane(TabModel *source, TerminalSession *session)
{
    auto *sourceContext = contextForSessions(source);
    auto *tab = sourceContext ? source->tabForSession(session) : nullptr;

    if (!tab) {
        return;
    }

    if (tab->paneCount() == 1) {
        if (source->count() > 1) {
            detach(sourceContext, tab);
        }

        return;
    }

    auto *destination = createWindow();

    if (!destination) {
        return;
    }

    auto *newTab = new TerminalTab{nullptr};
    newTab->insertPane(source->takePane(session), nullptr, Qt::RightEdge);
    destination->sessions->adoptTab(newTab);
    initializeWindow(destination);
    activate(destination);
    QMetaObject::invokeMethod(destination->window, "focusTerminal", Qt::QueuedConnection);
}
}
