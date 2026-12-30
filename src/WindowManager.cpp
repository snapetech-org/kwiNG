// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "WindowManager.h"
#include "settings/AutomationGrantStore.h"
#include "settings/ClipboardHistoryStore.h"
#include "DesktopIntegration.h"
#include "ProfileSync.h"
#include "AccountProfileSync.h"
#include "PaneNode.h"
#include "RunningCommandCheck.h"
#include "Session.h"
#include "StartupTrace.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "TerminalTab.h"
#include "WorkflowStore.h"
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
#include <QApplication>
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
#include <QKeyEvent>
#include <QMap>
#include <QMetaObject>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QShortcutEvent>
#include <QStringList>
#include <QProcess>
#include <QRegion>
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
        connect(settings, &TerminalSettings::alwaysOnTopChanged, this, &WindowContext::updateAlwaysOnTop);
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

        if (profileBlurOverrideActive) {
            KWindowEffects::enableBlurBehind(window, !profileBlurRegion.isEmpty() && !sharedSettings->useDesktopWallpaper(), profileBlurRegion);
        } else {
            KWindowEffects::enableBlurBehind(window,
                                             sharedSettings->backgroundBlur() && sharedSettings->backgroundOpacity() < 1
                                                 && !sharedSettings->useDesktopWallpaper());
        }
        window->update();
    }

    void updateAlwaysOnTop()
    {
        if (window) {
            window->setFlag(Qt::WindowStaysOnTopHint, sharedSettings->alwaysOnTop());
        }
    }

    QRegion profileBlurRegion;
    bool profileBlurOverrideActive{false};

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
constexpr qsizetype MaxTerminalFileTransferBytes = 16 * 1024 * 1024;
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

QString safeTerminalFileName(QString fileName)
{
    fileName = fileName.normalized(QString::NormalizationForm_C);
    fileName = fileName.mid(std::max(fileName.lastIndexOf(QLatin1Char('/')), fileName.lastIndexOf(QLatin1Char('\\'))) + 1);
    QString safe;
    safe.reserve(fileName.size());
    for (const QChar character : fileName) {
        const auto code = character.unicode();
        const bool forbidden = character.category() == QChar::Other_Control || QStringLiteral("<>:\"/\\|?*").contains(character)
            || (code >= 0x202a && code <= 0x202e) || (code >= 0x2066 && code <= 0x2069) || code == 0x200e || code == 0x200f;
        safe.append(forbidden ? QLatin1Char('_') : character);
    }
    safe = safe.trimmed();
    while (safe.endsWith(QLatin1Char('.'))) safe.chop(1);
    if (safe.isEmpty() || safe == QLatin1String(".") || safe == QLatin1String("..")) safe = QStringLiteral("Unnamed file");
    if (safe.size() > 128) safe.truncate(128);
    return safe;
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
QString shortcutActionId(const QAction *action)
{
    if (!action || !action->parent()) return {};
    const auto collection = action->parent()->property("name").toString();
    const auto name = action->property("name").toString();
    return collection.isEmpty() || name.isEmpty() ? QString{} : collection + u'/' + name;
}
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
        const auto id = shortcutActionId(action);
        if (id.isEmpty()) continue;
        auto applied = action->shortcuts();
        while (applied.size() < 2) applied.append(QKeySequence());
        rows.append({index, id, model->data(index,Qt::DisplayRole).toString(),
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
QString terminalRoute(const QKeySequence &key)
{
    if (key.isEmpty()) return {};
    const auto first = key[0];
    const auto modifiers = first.keyboardModifiers();
    const auto code = first.key();
    if (code == Qt::Key_Menu || (code == Qt::Key_F10 && modifiers == Qt::ShiftModifier))
        return i18n("Terminal context menu");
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
QList<QPair<QString, QString>> commonExternalRoutes(const QKeySequence &key)
{
    QList<QPair<QString, QString>> routes;
    if (key.isEmpty()) return routes;
    const auto first = key[0];
    const auto modifiers = first.keyboardModifiers();
    const auto code = first.key();
    if (modifiers == Qt::ControlModifier && code == Qt::Key_B)
        routes.append({QStringLiteral("multiplexer"), i18n("Possible tmux prefix (default Ctrl+B; configuration can change it)")});
    if (modifiers == Qt::ControlModifier && code == Qt::Key_A) {
        routes.append({QStringLiteral("multiplexer"), i18n("Possible GNU Screen command prefix (default Ctrl+A; configuration can change it)")});
        routes.append({QStringLiteral("shell"), i18n("Possible shell beginning-of-line command")});
    }
    if (modifiers == Qt::ControlModifier && (code == Qt::Key_P || code == Qt::Key_G))
        routes.append({QStringLiteral("multiplexer"), i18n("Possible Zellij mode shortcut (default bindings can be customized)")});
    if (modifiers == Qt::AltModifier && code == Qt::Key_Tab)
        routes.append({QStringLiteral("system"), i18n("Possible operating-system or window-manager task switch")});
#ifdef Q_OS_WIN
    if (modifiers == Qt::MetaModifier && (code == Qt::Key_L || code == Qt::Key_R || code == Qt::Key_E || code == Qt::Key_S))
        routes.append({QStringLiteral("system"), i18n("Possible Windows system shortcut; verify in Windows keyboard settings")});
#elif defined(Q_OS_MACOS)
    if (modifiers == Qt::MetaModifier && (code == Qt::Key_Space || code == Qt::Key_Tab || code == Qt::Key_Q
            || code == Qt::Key_H || code == Qt::Key_M))
        routes.append({QStringLiteral("system"), i18n("Possible macOS system shortcut; verify in Keyboard Shortcuts settings")});
#elif defined(Q_OS_LINUX)
    if (modifiers == Qt::MetaModifier && code == Qt::Key_L)
        routes.append({QStringLiteral("system"), i18n("Possible desktop lock-screen shortcut; verify in compositor settings")});
    if (modifiers == (Qt::ControlModifier | Qt::AltModifier)
        && ((code >= Qt::Key_F1 && code <= Qt::Key_F12) || code == Qt::Key_Delete))
        routes.append({QStringLiteral("system"), i18n("Possible Linux virtual-terminal or system shortcut; verify in compositor settings")});
#endif
    if (modifiers == Qt::ControlModifier && (code == Qt::Key_C || code == Qt::Key_D || code == Qt::Key_Z || code == Qt::Key_R
            || code == Qt::Key_S || code == Qt::Key_Q || code == Qt::Key_E || code == Qt::Key_U || code == Qt::Key_K
            || code == Qt::Key_W || code == Qt::Key_F || code == Qt::Key_N))
        routes.append({QStringLiteral("shell"), i18n("Common shell, line-editor or foreground-program key (application-dependent)")});
    return routes;
}
}
QVariantList WindowManager::shortcutBindingRows(QAbstractItemModel *model) const
{
    QSet<QString> releaseBindings;
    const auto document = QJsonDocument::fromJson(m_settings->shortcutReleaseBindings().toUtf8());
    if (document.isArray()) {
        for (const auto &value : document.array()) {
            const auto object = value.toObject();
            const int slot = object.value(QStringLiteral("slot")).toInt(-1);
            const QString id = object.value(QStringLiteral("action")).toString();
            if (!id.isEmpty() && (slot == 0 || slot == 1)) {
                releaseBindings.insert(id + u'#' + QString::number(slot));
            }
        }
    }

    QVariantList result;
    for (const auto &row : shortcutRows(model)) {
        QVariantMap item{{QStringLiteral("id"), row.id}, {QStringLiteral("label"), row.label}};
        for (int slot = 0; slot < 2; ++slot) {
            item.insert(slot == 0 ? QStringLiteral("primary") : QStringLiteral("alternate"),
                        row.pending[slot].toString(QKeySequence::PortableText));
            item.insert(slot == 0 ? QStringLiteral("primaryRelease") : QStringLiteral("alternateRelease"),
                        releaseBindings.contains(row.id + u'#' + QString::number(slot)));
        }
        result.append(item);
    }
    return result;
}

bool WindowManager::setShortcutReleasePhase(QAbstractItemModel *model,
                                             const QString &actionId,
                                             int slot,
                                             bool enabled)
{
    if (slot < 0 || slot > 1 || actionId.isEmpty()) {
        return false;
    }
    const auto rows = shortcutRows(model);
    const auto row = std::ranges::find(rows, actionId, &ShortcutRow::id);
    if (row == rows.cend() || row->pending[slot].isEmpty()) {
        return false;
    }

    const QByteArray source = m_settings->shortcutReleaseBindings().toUtf8();
    const auto document = QJsonDocument::fromJson(source);
    if (!source.isEmpty() && (!document.isArray() || document.isNull())) {
        return false;
    }
    QMap<QString, QSet<int>> bindings;
    for (const auto &value : document.array()) {
        const auto object = value.toObject();
        const QString id = object.value(QStringLiteral("action")).toString();
        const int existingSlot = object.value(QStringLiteral("slot")).toInt(-1);
        if (!id.isEmpty() && (existingSlot == 0 || existingSlot == 1)) {
            bindings[id].insert(existingSlot);
        }
    }
    if (enabled) {
        bindings[actionId].insert(slot);
    } else if (auto it = bindings.find(actionId); it != bindings.end()) {
        it->remove(slot);
        if (it->isEmpty()) bindings.erase(it);
    }

    QJsonArray result;
    for (auto it = bindings.cbegin(); it != bindings.cend(); ++it) {
        for (int bindingSlot = 0; bindingSlot < 2; ++bindingSlot) {
            if (it.value().contains(bindingSlot)) {
                result.append(QJsonObject{{QStringLiteral("action"), it.key()},
                                          {QStringLiteral("slot"), bindingSlot}});
            }
        }
    }
    m_settings->setShortcutReleaseBindings(QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact)));
    return true;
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
    const auto add = [&result](const QString &kind, const QString &key, const QString &first, const QString &second, const QString &layer = QString()) {
        QString severity = QStringLiteral("context");
        QString confidence = QStringLiteral("possible");
        QString recommendation;
        if (kind == QLatin1String("exact")) {
            severity = QStringLiteral("conflict");
            confidence = QStringLiteral("certain");
            recommendation = i18n("Choose another key sequence or remove one of the identical bindings.");
        } else if (kind == QLatin1String("prefix")) {
            severity = QStringLiteral("conflict");
            confidence = QStringLiteral("certain");
            recommendation = i18n("Change one sequence so a complete shortcut is not also another shortcut's chord prefix.");
        } else if (kind == QLatin1String("global")) {
            severity = QStringLiteral("warning");
            confidence = QStringLiteral("registered");
            recommendation = i18n("The desktop manager owns this shortcut; change this binding or edit the registered shortcut in its owning component.");
        } else if (kind == QLatin1String("terminal")) {
            severity = QStringLiteral("warning");
            confidence = QStringLiteral("possible");
            recommendation = i18n("Check whether kwiNG or the terminal program should receive this sequence, then keep or pass it through deliberately.");
        } else if (kind == QLatin1String("multiplexer")) {
            recommendation = i18n("Check the active tmux, Screen, or Zellij prefix and mode; these defaults can be changed by configuration.");
        } else if (kind == QLatin1String("system")) {
            recommendation = i18n("Verify this sequence in the current desktop or operating-system shortcut settings.");
        } else if (kind == QLatin1String("shell")) {
            recommendation = i18n("Check the current shell, line editor, and foreground program before assigning this sequence.");
        } else if (kind == QLatin1String("invalid")) {
            severity = QStringLiteral("invalid");
            confidence = QStringLiteral("certain");
            recommendation = i18n("Use plus signs between modifiers and a comma between shortcut strokes.");
        }
        if (result.size() < 512)
            result.append(QVariantMap{{QStringLiteral("kind"), kind},
                                      {QStringLiteral("key"), key},
                                      {QStringLiteral("first"), first},
                                      {QStringLiteral("second"), second},
                                      {QStringLiteral("layer"), layer},
                                      {QStringLiteral("severity"), severity},
                                      {QStringLiteral("confidence"), confidence},
                                      {QStringLiteral("recommendation"), recommendation}});
    };
    const auto inspect=QKeySequence::fromString(probe,QKeySequence::PortableText);
    if(!probe.trimmed().isEmpty() && inspect.isEmpty()){
        add(QStringLiteral("invalid"),probe,i18n("Unrecognized key sequence"),{});
        return result;
    }
#ifdef KWI_HAVE_GLOBAL_ACCEL
    QSet<QString> seenGlobal;
    const auto inspectGlobal = [&add, &seenGlobal](const QKeySequence &candidate, const QString &localLabel) {
        for (const auto match : {KGlobalAccel::Equal, KGlobalAccel::Shadows, KGlobalAccel::Shadowed}) {
            for (const auto &shortcut : KGlobalAccel::globalShortcutsByKey(candidate, match)) {
                const QString component = shortcut.componentFriendlyName();
                const QString label = shortcut.friendlyName();
                const QString action = component.isEmpty() ? label : label.isEmpty() ? component : component + QStringLiteral(" · ") + label;
                for (const auto &registered : shortcut.keys()) {
                    if (relation(candidate, registered).isEmpty())
                        continue;
                    const auto identity = shortcut.componentUniqueName() + QLatin1Char('/') + shortcut.uniqueName()
                        + QLatin1Char('/') + registered.toString(QKeySequence::PortableText) + QLatin1Char('/') + localLabel;
                    if (seenGlobal.contains(identity))
                        continue;
                    seenGlobal.insert(identity);
                    add(QStringLiteral("global"),
                        registered.toString(QKeySequence::NativeText),
                        localLabel,
                        action + i18n(" · registered desktop-wide shortcut; the desktop manager owns dispatch"),
                        QStringLiteral("desktop"));
                }
            }
        }
    };
#endif
    if(!inspect.isEmpty()){
        for(const auto &binding:bindings){
            const auto conflict=relation(inspect,binding.key);
            if(!conflict.isEmpty())add(conflict,binding.key.toString(QKeySequence::NativeText),binding.label,i18n("Inspected sequence"),QStringLiteral("application"));
        }
        const auto route=terminalRoute(inspect);
        if(!route.isEmpty())add(QStringLiteral("terminal"),inspect.toString(QKeySequence::NativeText),i18n("Terminal"),route,QStringLiteral("terminal"));
        for (const auto &external : commonExternalRoutes(inspect))
            add(external.first, inspect.toString(QKeySequence::NativeText), i18n("Possible external route"), external.second, external.first);
        #ifdef KWI_HAVE_GLOBAL_ACCEL
        inspectGlobal(inspect, i18n("Inspected sequence"));
#endif
        return result;
    }
    for(qsizetype i=0;i<bindings.size();++i){
        const auto &a=bindings[i];
        for(qsizetype j=i+1;j<bindings.size();++j){
            const auto &b=bindings[j];
            const auto conflict=relation(a.key,b.key);
            if(!conflict.isEmpty())add(conflict,a.key.toString(QKeySequence::NativeText),a.label,b.label);
        }
        const auto route=terminalRoute(a.key);
        if(!route.isEmpty() && !(a.id.endsWith(QStringLiteral("/hamburger_menu")) && route==i18n("Terminal context menu")))
            add(QStringLiteral("terminal"),a.key.toString(QKeySequence::NativeText),a.label,route,QStringLiteral("terminal"));
        for (const auto &external : commonExternalRoutes(a.key))
            add(external.first, a.key.toString(QKeySequence::NativeText), a.label, external.second, external.first);
#ifdef KWI_HAVE_GLOBAL_ACCEL
        inspectGlobal(a.key, a.label);
#endif
    }
    return result;
}

bool WindowManager::captureNextKeyEvent(QQuickWindow *window)
{
    return startKeyEventCapture(window, false);
}

bool WindowManager::captureKeyPressAndRelease(QQuickWindow *window)
{
    return startKeyEventCapture(window, true);
}

bool WindowManager::startKeyEventCapture(QQuickWindow *window, bool waitForRelease)
{
    if (!window || !window->isVisible()) {
        return false;
    }
    if (m_keyEventCaptureWindow == window) {
        m_keyEventCaptureWaitForRelease = waitForRelease;
        m_keyEventCaptureKey = 0;
        m_keyEventCaptureScanCode = 0;
        m_keyEventCaptureVirtualKey = 0;
        return true;
    }
    if (m_keyEventCaptureWindow) {
        m_keyEventCaptureWindow->removeEventFilter(this);
        Q_EMIT keyboardEventCaptureStateChanged(m_keyEventCaptureWindow, false);
    }
    m_keyEventCaptureWindow = window;
    m_keyEventCaptureWaitForRelease = waitForRelease;
    m_keyEventCaptureKey = 0;
    m_keyEventCaptureScanCode = 0;
    m_keyEventCaptureVirtualKey = 0;
    m_keyEventCaptureWindow->installEventFilter(this);
    Q_EMIT keyboardEventCaptureStateChanged(window, true);
    return true;
}

bool WindowManager::cancelKeyEventCapture(QQuickWindow *window)
{
    if (!window || m_keyEventCaptureWindow != window) {
        return false;
    }
    window->removeEventFilter(this);
    m_keyEventCaptureWindow.clear();
    m_keyEventCaptureWaitForRelease = false;
    m_keyEventCaptureKey = 0;
    m_keyEventCaptureScanCode = 0;
    m_keyEventCaptureVirtualKey = 0;
    Q_EMIT keyboardEventCaptureStateChanged(window, false);
    return true;
}

QVariantMap WindowManager::keyEventDetails(const QKeyEvent &event, const QString &phase) const
{
    QVariantMap details;
    details.insert(QStringLiteral("phase"), phase);
    details.insert(QStringLiteral("key"), QKeySequence{event.keyCombination()}.toString(QKeySequence::PortableText));
    details.insert(QStringLiteral("qtKey"), event.key());
    details.insert(QStringLiteral("modifiers"), static_cast<int>(event.modifiers().toInt()));
    details.insert(QStringLiteral("nativeScanCode"), event.nativeScanCode());
    details.insert(QStringLiteral("nativeVirtualKey"), event.nativeVirtualKey());
    details.insert(QStringLiteral("nativeModifiers"), event.nativeModifiers());
    details.insert(QStringLiteral("autoRepeat"), event.isAutoRepeat());
    details.insert(QStringLiteral("count"), event.count());
    details.insert(QStringLiteral("timestamp"), event.timestamp());

    QStringList codePoints;
    for (const uint codePoint : event.text().toUcs4()) {
        codePoints.push_back(QStringLiteral("U+%1").arg(codePoint, codePoint <= 0xffff ? 4 : 6, 16, QLatin1Char('0')).toUpper());
        if (codePoints.size() == 8) {
            break;
        }
    }
    details.insert(QStringLiteral("textCodePoints"), codePoints.join(QLatin1Char(' ')));
    return details;
}

void WindowManager::configureCustomKeyboardModeRoutes(QQuickWindow *window,
                                                       const QVariantList &modes,
                                                       const QString &activeModeId,
                                                       const QVariantList &modeResolutionOrder,
                                                       const QString &activePresetName,
                                                       const QVariantList &profileKeyboardMappings,
                                                       bool enabled)
{
    static const QSet<QString> supportedActions{
        QStringLiteral("pane_focus_left"), QStringLiteral("pane_focus_right"), QStringLiteral("pane_focus_up"), QStringLiteral("pane_focus_down"),
        QStringLiteral("pane_resize_left"), QStringLiteral("pane_resize_right"), QStringLiteral("pane_resize_up"), QStringLiteral("pane_resize_down"),
        QStringLiteral("pane_split_right"), QStringLiteral("pane_split_below"), QStringLiteral("pane_maximize"), QStringLiteral("pane_close"),
        QStringLiteral("tab_previous"), QStringLiteral("tab_next"), QStringLiteral("tab_move_left"), QStringLiteral("tab_move_right"),
        QStringLiteral("tab_new"), QStringLiteral("tab_close"), QStringLiteral("tab_rename"), QStringLiteral("terminal_send_text"),
        QStringLiteral("terminal_send_key"), QStringLiteral("terminal_ignore"), QStringLiteral("keyboard_mode_exit"),
        QStringLiteral("pane_arrange_columns"), QStringLiteral("pane_arrange_rows"),
        QStringLiteral("pane_arrange_grid"), QStringLiteral("pane_arrange_main_left"), QStringLiteral("pane_arrange_main_top"),
        QStringLiteral("pane_layout_undo"), QStringLiteral("pane_layout_redo"),
    };
    if (!window) {
        return;
    }

    CustomKeyboardRouteState state;
    state.enabled = enabled;
    state.activeModeId = activeModeId;
    const auto appliesToPreset = [&activePresetName](const QVariantMap &mode) {
        const QVariantList presetNames = mode.value(QStringLiteral("presetNames")).toList();
        if (presetNames.isEmpty()) {
            return true;
        }
        return std::any_of(presetNames.cbegin(), presetNames.cend(), [&activePresetName](const QVariant &presetName) {
            return presetName.toString() == activePresetName;
        });
    };
    if (!activeModeId.isEmpty()) {
        for (const QVariant &modeValue : modes) {
            const QVariantMap mode = modeValue.toMap();
            if (mode.value(QStringLiteral("id")).toString() == activeModeId && appliesToPreset(mode)) {
                const QString policy = mode.value(QStringLiteral("unknownKeyPolicy")).toString();
                if (policy == QLatin1String("beep") || policy == QLatin1String("ignore") || policy == QLatin1String("end")
                    || policy == QLatin1String("passthrough") || policy == QLatin1String("passthrough_and_end")) {
                    state.unknownKeyPolicy = policy;
                }
                break;
            }
        }
    }
    QSet<QString> resolvedSequences;
    const auto addBindingRoutes = [&](const QVariantMap &mode, bool sharedOnly) {
        const QString modeId = mode.value(QStringLiteral("id")).toString();
        if (modeId.isEmpty() || !appliesToPreset(mode)) {
            return;
        }
        for (const QVariant &bindingValue : mode.value(QStringLiteral("bindings")).toList()) {
            const QVariantMap binding = bindingValue.toMap();
            if (sharedOnly) {
                const QString policy = binding.value(QStringLiteral("sharingPolicy")).toString().isEmpty()
                    ? (binding.value(QStringLiteral("shared")).toBool() ? QStringLiteral("all") : QStringLiteral("none"))
                    : binding.value(QStringLiteral("sharingPolicy")).toString();
                const QStringList sharedModeIds = [&binding] {
                    QStringList result;
                    for (const QVariant &id : binding.value(QStringLiteral("sharedModeIds")).toList()) {
                        result.push_back(id.toString());
                    }
                    return result;
                }();
                const bool available = policy == QLatin1String("all")
                    || (policy == QLatin1String("selected") && sharedModeIds.contains(activeModeId))
                    || (policy == QLatin1String("except") && !sharedModeIds.contains(activeModeId));
                if (!available) {
                    continue;
                }
            }
            const QKeySequence sequence = QKeySequence::fromString(binding.value(QStringLiteral("shortcut")).toString(), QKeySequence::PortableText);
            if (sequence.isEmpty() || sequence.count() > 4) {
                continue;
            }
            const bool physical = binding.value(QStringLiteral("matchMode")).toString() == QLatin1String("physical");
            QList<PhysicalKeyboardStroke> physicalSequence;
            QString sequenceKey = sequence.toString(QKeySequence::PortableText);
            if (physical) {
                const QVariantList strokeValues = binding.value(QStringLiteral("physicalStrokes")).toList();
                if (strokeValues.size() != sequence.count()) {
                    continue;
                }
                QStringList physicalIdentity;
                bool validPhysicalSequence = true;
                for (const QVariant &strokeValue : strokeValues) {
                    const QVariantMap stroke = strokeValue.toMap();
                    bool scanCodeValid{false};
                    const quint32 scanCode = stroke.value(QStringLiteral("nativeScanCode")).toUInt(&scanCodeValid);
                    const int modifierMask = stroke.value(QStringLiteral("modifiers")).toInt();
                    const quint32 allowedModifiers = static_cast<quint32>(Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier
                                                                          | Qt::MetaModifier | Qt::KeypadModifier | Qt::GroupSwitchModifier);
                    if (!scanCodeValid || scanCode == 0 || modifierMask < 0 || (static_cast<quint32>(modifierMask) & ~allowedModifiers) != 0) {
                        validPhysicalSequence = false;
                        break;
                    }
                    const quint32 modifiers = static_cast<quint32>(modifierMask);
                    physicalSequence.push_back({scanCode, modifiers});
                    physicalIdentity.push_back(QStringLiteral("%1:%2").arg(scanCode).arg(modifiers));
                }
                if (!validPhysicalSequence) {
                    continue;
                }
                sequenceKey = QStringLiteral("physical:") + physicalIdentity.join(QLatin1Char(','));
            }
            if (resolvedSequences.contains(sequenceKey)) {
                continue;
            }
            QVariantList actions = binding.value(QStringLiteral("actions")).toList();
            if (actions.isEmpty()) {
                QVariantMap action{{QStringLiteral("actionId"), binding.value(QStringLiteral("actionId")).toString()}};
                if (binding.contains(QStringLiteral("text"))) {
                    action.insert(QStringLiteral("text"), binding.value(QStringLiteral("text")));
                }
                if (binding.contains(QStringLiteral("forwardKey"))) {
                    action.insert(QStringLiteral("forwardKey"), binding.value(QStringLiteral("forwardKey")));
                }
                actions.push_back(action);
            }
            if (actions.isEmpty() || actions.size() > 16) {
                continue;
            }
            QVariantList normalizedActions;
            bool valid = true;
            for (const QVariant &actionValue : actions) {
                const QVariantMap action = actionValue.toMap();
                const QString actionId = action.value(QStringLiteral("actionId")).toString();
                if (!supportedActions.contains(actionId)) {
                    valid = false;
                    break;
                }
                QVariantMap normalizedAction{{QStringLiteral("actionId"), actionId}};
                if (actionId == QLatin1String("terminal_send_text")) {
                    const QString text = action.value(QStringLiteral("text")).toString();
                    if (text.isEmpty() || text.size() > 512 || text.contains(QLatin1Char('\r')) || text.contains(QLatin1Char('\n'))
                        || text.contains(QChar::Null)) {
                        valid = false;
                        break;
                    }
                    normalizedAction.insert(QStringLiteral("text"), text);
                } else if (actionId == QLatin1String("terminal_send_key")) {
                    const QString forwardKeyText = action.value(QStringLiteral("forwardKey")).toString();
                    const QKeySequence forwardKey = QKeySequence::fromString(forwardKeyText,
                                                                             QKeySequence::PortableText);
                    if (forwardKeyText.count(QLatin1Char(',')) > 3 || forwardKey.count() < 1 || forwardKey.count() > 4 || forwardKey.isEmpty()) {
                        valid = false;
                        break;
                    }
                    QVariantList keys;
                    for (qsizetype index = 0; index < forwardKey.count(); ++index) {
                        const QKeyCombination combination = forwardKey[static_cast<int>(index)];
                        keys.push_back(QVariantMap{{QStringLiteral("key"), static_cast<int>(combination.key())},
                                                   {QStringLiteral("modifiers"), combination.keyboardModifiers().toInt()}});
                    }
                    normalizedAction.insert(QStringLiteral("keys"), keys);
                }
                normalizedActions.push_back(normalizedAction);
            }
            if (!valid) {
                continue;
            }
            QVariantMap payload{{QStringLiteral("actions"), normalizedActions}};
            const QString actionId = normalizedActions.first().toMap().value(QStringLiteral("actionId")).toString();
            CustomKeyboardRoute route{sequence, activeModeId, actionId, false, payload, false, 0, 0, {}};
            route.physical = physical;
            route.physicalSequence = std::move(physicalSequence);
            route.triggerOnRelease = binding.value(QStringLiteral("triggerOnRelease")).toBool();
            route.sequenceTimeoutMs = mode.contains(QStringLiteral("timeoutMs"))
                ? std::max(0, mode.value(QStringLiteral("timeoutMs")).toInt()) : 1000;
            state.routes.push_back(std::move(route));
            resolvedSequences.insert(sequenceKey);
        }
    };

    if (!activeModeId.isEmpty()) {
        QStringList resolutionOrder;
        for (const QVariant &modeIdValue : modeResolutionOrder) {
            const QString modeId = modeIdValue.toString();
            if (!modeId.isEmpty() && !resolutionOrder.contains(modeId)) {
                resolutionOrder.push_back(modeId);
            }
        }
        if (resolutionOrder.isEmpty()) {
            resolutionOrder.push_back(activeModeId);
        }
        // Resolve the active layer first, then fall through older stacked
        // layers. A repeated sequence is claimed by the first table.
        for (const QString &modeId : std::as_const(resolutionOrder)) {
            for (const QVariant &modeValue : modes) {
                const QVariantMap mode = modeValue.toMap();
                if (mode.value(QStringLiteral("id")).toString() == modeId) {
                    addBindingRoutes(mode, false);
                    break;
                }
            }
        }
        // Shared bindings from modes outside the activation stack are the
        // final lookup layer, with saved mode order resolving collisions.
        for (const QVariant &modeValue : modes) {
            const QVariantMap mode = modeValue.toMap();
            if (!resolutionOrder.contains(mode.value(QStringLiteral("id")).toString())) {
                addBindingRoutes(mode, true);
            }
        }
    }
    for (const QVariant &modeValue : modes) {
        const QVariantMap mode = modeValue.toMap();
        const QString modeId = mode.value(QStringLiteral("id")).toString();
        if (modeId.isEmpty() || !appliesToPreset(mode)) {
            continue;
        }
        const QKeySequence entry = QKeySequence::fromString(mode.value(QStringLiteral("entryShortcut")).toString(), QKeySequence::PortableText);
        if (!entry.isEmpty() && entry.count() <= 4) {
            const QString policy = mode.value(QStringLiteral("activationPolicy")).toString() == QLatin1String("stack")
                ? QStringLiteral("stack") : QStringLiteral("replace");
            const bool physical = mode.value(QStringLiteral("entryMatchMode")).toString() == QLatin1String("physical");
            QList<PhysicalKeyboardStroke> physicalSequence;
            if (physical) {
                const QVariantList strokeValues = mode.value(QStringLiteral("entryPhysicalStrokes")).toList();
                if (strokeValues.size() != entry.count()) {
                    continue;
                }
                bool validPhysicalSequence = true;
                for (const QVariant &strokeValue : strokeValues) {
                    const QVariantMap stroke = strokeValue.toMap();
                    bool scanCodeValid{false};
                    const quint32 scanCode = stroke.value(QStringLiteral("nativeScanCode")).toUInt(&scanCodeValid);
                    const int modifierMask = stroke.value(QStringLiteral("modifiers")).toInt();
                    const quint32 allowedModifiers = static_cast<quint32>(Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier
                                                                          | Qt::MetaModifier | Qt::KeypadModifier | Qt::GroupSwitchModifier);
                    if (!scanCodeValid || scanCode == 0 || modifierMask < 0 || (static_cast<quint32>(modifierMask) & ~allowedModifiers) != 0) {
                        validPhysicalSequence = false;
                        break;
                    }
                    physicalSequence.push_back({scanCode, static_cast<quint32>(modifierMask)});
                }
                if (!validPhysicalSequence) {
                    continue;
                }
            }
            CustomKeyboardRoute route{entry, modeId, {}, true, {{QStringLiteral("activationPolicy"), policy}}, physical, 0, 0, {}};
            route.physicalSequence = std::move(physicalSequence);
            route.sequenceTimeoutMs = mode.contains(QStringLiteral("timeoutMs"))
                ? std::max(0, mode.value(QStringLiteral("timeoutMs")).toInt()) : 1000;
            state.routes.push_back(std::move(route));
        }
    }

    for (const QVariant &mappingValue : profileKeyboardMappings) {
        const QVariantMap mapping = mappingValue.toMap();
        if (mapping.value(QStringLiteral("presetName")).toString() != activePresetName) {
            continue;
        }
        const QKeySequence sequence = QKeySequence::fromString(mapping.value(QStringLiteral("shortcut")).toString(), QKeySequence::PortableText);
        const QString actionId = mapping.value(QStringLiteral("actionId")).toString();
        const bool physical = mapping.value(QStringLiteral("matchMode")).toString() == QLatin1String("physical");
        if (sequence.isEmpty() || sequence.count() > 4
            || (physical && sequence.count() != 1)
            || (actionId != QLatin1String("terminal_send_text") && actionId != QLatin1String("terminal_send_key")
                && actionId != QLatin1String("terminal_ignore"))) {
            continue;
        }
        bool scanCodeValid{false};
        const quint32 nativeScanCode = physical ? mapping.value(QStringLiteral("nativeScanCode")).toUInt(&scanCodeValid) : 0;
        const int modifierMask = physical ? mapping.value(QStringLiteral("modifiers")).toInt() : 0;
        if (physical && (!scanCodeValid || nativeScanCode == 0 || modifierMask < 0)) {
            continue;
        }
        const quint32 physicalModifiers = static_cast<quint32>(modifierMask);
        if (std::ranges::any_of(state.routes, [&sequence, physical, nativeScanCode, physicalModifiers](const CustomKeyboardRoute &route) {
                return route.physical == physical
                    && (physical ? route.physicalSequence.size() == 1 && route.physicalSequence.first().nativeScanCode == nativeScanCode
                                      && route.physicalSequence.first().modifiers == physicalModifiers
                                 : route.sequence == sequence);
            })) {
            continue;
        }
        QVariantMap action{{QStringLiteral("actionId"), actionId}};
        if (actionId == QLatin1String("terminal_send_text")) {
            const QString text = mapping.value(QStringLiteral("text")).toString();
            if (text.isEmpty() || text.size() > 512 || text.contains(QLatin1Char('\r')) || text.contains(QLatin1Char('\n'))
                || text.contains(QChar::Null)) {
                continue;
            }
            action.insert(QStringLiteral("text"), text);
        } else if (actionId == QLatin1String("terminal_send_key")) {
            const QKeySequence forwardKey = QKeySequence::fromString(mapping.value(QStringLiteral("forwardKey")).toString(), QKeySequence::PortableText);
            if (forwardKey.isEmpty() || forwardKey.count() < 1 || forwardKey.count() > 4) {
                continue;
            }
            QVariantList keys;
            for (qsizetype index = 0; index < forwardKey.count(); ++index) {
                const QKeyCombination combination = forwardKey[static_cast<int>(index)];
                keys.push_back(QVariantMap{{QStringLiteral("key"), static_cast<int>(combination.key())},
                                           {QStringLiteral("modifiers"), combination.keyboardModifiers().toInt()}});
            }
            action.insert(QStringLiteral("keys"), keys);
        }
        CustomKeyboardRoute route{sequence,
                                  {},
                                  actionId,
                                  false,
                                  {{QStringLiteral("profileInputMapping"), true},
                                   {QStringLiteral("presetName"), activePresetName},
                                   {QStringLiteral("actions"), QVariantList{action}}},
                                  false,
                                  0,
                                  0,
                                  {}};
        route.physical = physical;
        route.nativeScanCode = nativeScanCode;
        route.physicalModifiers = physicalModifiers;
        route.sequenceTimeoutMs = mapping.contains(QStringLiteral("timeoutMs"))
            ? std::max(0, mapping.value(QStringLiteral("timeoutMs")).toInt()) : 1000;
        if (physical) {
            route.physicalSequence.push_back({nativeScanCode, physicalModifiers});
        }
        state.routes.push_back(std::move(route));
    }

    const bool firstRegistration = !m_customKeyboardRoutes.contains(window);
    if (state.routes.isEmpty()) {
        if (auto it = m_customKeyboardRoutes.find(window); it != m_customKeyboardRoutes.end() && it->sequenceTimer) {
            it->sequenceTimer->stop();
        }
        m_customKeyboardRoutes.remove(window);
        if (window != m_keyEventCaptureWindow) {
            window->removeEventFilter(this);
        }
        return;
    }
    if (const auto existing = m_customKeyboardRoutes.constFind(window); existing != m_customKeyboardRoutes.cend()) {
        state.sequenceTimer = existing->sequenceTimer;
    }
    if (!state.sequenceTimer) {
        auto *timer = new QTimer(window);
        timer->setSingleShot(true);
        state.sequenceTimer = timer;
        connect(timer, &QTimer::timeout, this, [this, window] {
            auto it = m_customKeyboardRoutes.find(window);
            if (it == m_customKeyboardRoutes.end()) {
                return;
            }
            const bool dispatchExact = it->hasPendingExact;
            const CustomKeyboardRoute route = it->pendingExact;
            const QList<PendingKeyboardKey> replayEvents = it->pendingEvents;
            QPointer<QQuickItem> replayTarget = it->pendingTarget;
            it->pending.clear();
            it->pendingEvents.clear();
            it->pendingTarget.clear();
            it->pendingExact = {};
            it->hasPendingExact = false;
            if (dispatchExact) {
                if (!replayEvents.isEmpty()) {
                    dispatchCustomKeyboardRoute(window, route, replayEvents.constLast());
                } else {
                    Q_EMIT customKeyboardShortcutActivated(window, route.modeId, route.actionId, route.entersMode, route.payload);
                }
            } else if (replayTarget) {
                for (const PendingKeyboardKey &pendingKey : replayEvents) {
                    QKeyEvent replay{QEvent::KeyPress,
                                     pendingKey.key,
                                     pendingKey.modifiers,
                                     pendingKey.text,
                                     pendingKey.autoRepeat,
                                     pendingKey.count};
                    QCoreApplication::sendEvent(replayTarget, &replay);
                }
            }
        });
    } else {
        state.sequenceTimer->stop();
    }
    m_customKeyboardRoutes.insert(window, std::move(state));
    if (enabled) {
        window->installEventFilter(this);
    } else if (window != m_keyEventCaptureWindow) {
        window->removeEventFilter(this);
    }
    if (firstRegistration) {
        connect(window, &QObject::destroyed, this, [this, window] { m_customKeyboardRoutes.remove(window); });
    }
}

void WindowManager::dispatchCustomKeyboardRoute(QQuickWindow *window,
                                                const CustomKeyboardRoute &route,
                                                const PendingKeyboardKey &key,
                                                bool released)
{
    if (route.triggerOnRelease && !released) {
        auto state = m_customKeyboardRoutes.find(window);
        if (state == m_customKeyboardRoutes.end()) {
            return;
        }
        const bool alreadyWaiting = std::ranges::any_of(state->pendingReleases, [&key](const PendingKeyboardRelease &pending) {
            return pending.key.key == key.key
                && (pending.key.nativeScanCode == 0 || key.nativeScanCode == 0 || pending.key.nativeScanCode == key.nativeScanCode);
        });
        if (!alreadyWaiting) {
            state->pendingReleases.push_back({route, key, window->activeFocusItem()});
        }
        return;
    }
    Q_EMIT customKeyboardShortcutActivated(window, route.modeId, route.actionId, route.entersMode, route.payload);
}

bool WindowManager::eventFilter(QObject *watched, QEvent *event)
{
    const auto keyIdentityMatches = [](const PendingKeyboardKey &pressed, const QKeyEvent &event) {
        if (pressed.key != event.key()) {
            return false;
        }
        if (pressed.nativeScanCode != 0 && event.nativeScanCode() != 0) {
            return pressed.nativeScanCode == event.nativeScanCode();
        }
        if (pressed.nativeVirtualKey != 0 && event.nativeVirtualKey() != 0) {
            return pressed.nativeVirtualKey == event.nativeVirtualKey();
        }
        return true;
    };
    if (event->type() == QEvent::Shortcut) {
        auto *action = qobject_cast<QAction *>(watched);
        auto *shortcutEvent = static_cast<QShortcutEvent *>(event);
        if (!action || shortcutEvent->isAmbiguous()) {
            return QObject::eventFilter(watched, event);
        }
        const QString actionId = shortcutActionId(action);
        auto *window = qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow());
        if (!window) window = m_activeWindow;
        if (actionId.isEmpty() || !window) {
            return QObject::eventFilter(watched, event);
        }
        const auto pressed = m_recentApplicationShortcutKeys.constFind(window);
        if (pressed == m_recentApplicationShortcutKeys.cend()) {
            return QObject::eventFilter(watched, event);
        }
        const auto document = QJsonDocument::fromJson(m_settings->shortcutReleaseBindings().toUtf8());
        if (!document.isArray()) {
            return QObject::eventFilter(watched, event);
        }
        int configuredSlot = -1;
        const auto actionShortcuts = action->shortcuts();
        for (const auto &value : document.array()) {
            const auto object = value.toObject();
            const int slot = object.value(QStringLiteral("slot")).toInt(-1);
            if (object.value(QStringLiteral("action")).toString() == actionId && (slot == 0 || slot == 1)
                && slot < actionShortcuts.size() && actionShortcuts.at(slot) == shortcutEvent->key()) {
                configuredSlot = slot;
                break;
            }
        }
        if (configuredSlot < 0) {
            return QObject::eventFilter(watched, event);
        }

        auto &pending = m_pendingApplicationShortcutReleases[window];
        const bool alreadyPending = std::ranges::any_of(pending, [action, configuredSlot, &pressed](const PendingApplicationShortcutRelease &entry) {
            return entry.action == action && entry.slot == configuredSlot
                && entry.key.key == pressed->key
                && (entry.key.nativeScanCode == 0 || pressed->nativeScanCode == 0
                    || entry.key.nativeScanCode == pressed->nativeScanCode);
        });
        if (!alreadyPending) {
            pending.append({action, window, window->activeFocusItem(), shortcutEvent->key(), configuredSlot, pressed.value()});
        }
        if (!pending.isEmpty() && !m_applicationShortcutFocusConnections.contains(window)) {
            const auto connection = connect(window, &QQuickWindow::activeFocusItemChanged, this, [this, window] {
                auto it = m_pendingApplicationShortcutReleases.find(window);
                if (it == m_pendingApplicationShortcutReleases.end()) return;
                QList<PendingApplicationShortcutRelease> stillFocused;
                for (const auto &pendingRelease : std::as_const(it.value())) {
                    if (pendingRelease.focusItem == window->activeFocusItem()) stillFocused.append(pendingRelease);
                }
                if (stillFocused.isEmpty()) {
                    m_pendingApplicationShortcutReleases.erase(it);
                    QObject::disconnect(m_applicationShortcutFocusConnections.take(window));
                } else {
                    it.value() = std::move(stillFocused);
                }
            });
            m_applicationShortcutFocusConnections.insert(window, connection);
        }
        return true;
    }

    auto *window = qobject_cast<QQuickWindow *>(watched);
    if (!window) {
        return QObject::eventFilter(watched, event);
    }
    if (event->type() == QEvent::KeyPress) {
        auto *pressed = static_cast<QKeyEvent *>(event);
        if (!pressed->isAutoRepeat()) {
            m_recentApplicationShortcutKeys.insert(window,
                {pressed->key(), pressed->modifiers(), pressed->text(), false, static_cast<ushort>(pressed->count()),
                 pressed->nativeScanCode(), pressed->nativeVirtualKey()});
        }
    }
    if (event->type() == QEvent::Destroy) {
        m_recentApplicationShortcutKeys.remove(window);
        m_pendingApplicationShortcutReleases.remove(window);
        QObject::disconnect(m_applicationShortcutFocusConnections.take(window));
    }
    if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::WindowBlocked) {
        m_recentApplicationShortcutKeys.remove(window);
        m_pendingApplicationShortcutReleases.remove(window);
        QObject::disconnect(m_applicationShortcutFocusConnections.take(window));
        if (window == m_keyEventCaptureWindow) {
            cancelKeyEventCapture(window);
        }
        if (auto it = m_customKeyboardRoutes.find(window); it != m_customKeyboardRoutes.end()) {
            if (it->sequenceTimer) {
                it->sequenceTimer->stop();
            }
            it->pending.clear();
            it->pendingEvents.clear();
            it->pendingTarget.clear();
            it->pendingExact = {};
            it->pendingReleases.clear();
            it->hasPendingExact = false;
        }
        return QObject::eventFilter(watched, event);
    }
    if (event->type() == QEvent::KeyRelease) {
        auto *released = static_cast<QKeyEvent *>(event);
        auto pendingIt = m_pendingApplicationShortcutReleases.find(window);
        if (pendingIt != m_pendingApplicationShortcutReleases.end()) {
            bool matchedRelease = false;
            QList<QPointer<QAction>> dispatch;
            QList<PendingApplicationShortcutRelease> remaining;
            for (const auto &pending : std::as_const(pendingIt.value())) {
                if (!keyIdentityMatches(pending.key, *released)) {
                    remaining.append(pending);
                    continue;
                }
                matchedRelease = true;
                if (released->isAutoRepeat()) {
                    return true;
                }
                const auto shortcuts = pending.action ? pending.action->shortcuts() : QList<QKeySequence>{};
                if (pending.action && pending.action->isEnabled() && pending.slot >= 0
                    && pending.slot < shortcuts.size() && shortcuts.at(pending.slot) == pending.shortcut
                    && pending.window == window && pending.focusItem == window->activeFocusItem()) {
                    dispatch.append(pending.action);
                }
            }
            if (matchedRelease) {
                if (remaining.isEmpty()) {
                    m_pendingApplicationShortcutReleases.erase(pendingIt);
                    QObject::disconnect(m_applicationShortcutFocusConnections.take(window));
                } else {
                    pendingIt.value() = std::move(remaining);
                }
                m_recentApplicationShortcutKeys.remove(window);
                for (const auto &action : std::as_const(dispatch)) {
                    if (action) action->trigger();
                }
                return true;
            }
        }
        auto recent = m_recentApplicationShortcutKeys.constFind(window);
        if (recent != m_recentApplicationShortcutKeys.cend() && keyIdentityMatches(recent.value(), *released)) {
            m_recentApplicationShortcutKeys.remove(window);
        }
    }
    const auto replayPendingForComposition = [this, window] {
        if (window == m_keyEventCaptureWindow) {
            return;
        }
        auto routeState = m_customKeyboardRoutes.find(window);
        if (routeState == m_customKeyboardRoutes.end() || routeState->pending.isEmpty()) {
            return;
        }
        const QList<PendingKeyboardKey> pendingEvents = routeState->pendingEvents;
        QPointer<QQuickItem> pendingTarget = routeState->pendingTarget;
        if (routeState->sequenceTimer) {
            routeState->sequenceTimer->stop();
        }
        routeState->pending.clear();
        routeState->pendingEvents.clear();
        routeState->pendingTarget.clear();
        routeState->pendingExact = {};
        routeState->hasPendingExact = false;
        if (pendingTarget) {
            for (const PendingKeyboardKey &pendingKey : pendingEvents) {
                QKeyEvent replay{QEvent::KeyPress,
                                 pendingKey.key,
                                 pendingKey.modifiers,
                                 pendingKey.text,
                                 pendingKey.autoRepeat,
                                 pendingKey.count};
                QCoreApplication::sendEvent(pendingTarget, &replay);
            }
        }
    };
    if (event->type() == QEvent::InputMethod) {
        replayPendingForComposition();
        return QObject::eventFilter(watched, event);
    }
    if (window == m_keyEventCaptureWindow && m_keyEventCaptureWaitForRelease && event->type() == QEvent::KeyRelease) {
        auto *releasedKey = static_cast<QKeyEvent *>(event);
        if (releasedKey->isAutoRepeat()) {
            return true;
        }
        bool matchesCapturedKey = releasedKey->key() == m_keyEventCaptureKey;
        if (m_keyEventCaptureScanCode != 0 && releasedKey->nativeScanCode() != 0) {
            matchesCapturedKey = matchesCapturedKey && releasedKey->nativeScanCode() == m_keyEventCaptureScanCode;
        } else if (m_keyEventCaptureVirtualKey != 0 && releasedKey->nativeVirtualKey() != 0) {
            matchesCapturedKey = matchesCapturedKey && releasedKey->nativeVirtualKey() == m_keyEventCaptureVirtualKey;
        }
        if (!matchesCapturedKey) {
            return QObject::eventFilter(watched, event);
        }
        const QVariantMap details = keyEventDetails(*releasedKey, QStringLiteral("release"));
        cancelKeyEventCapture(window);
        Q_EMIT keyboardEventCaptured(window, details);
        return true;
    }
    if (event->type() == QEvent::KeyRelease && window != m_keyEventCaptureWindow) {
        auto routeState = m_customKeyboardRoutes.find(window);
        if (routeState != m_customKeyboardRoutes.end()) {
            auto *releasedKey = static_cast<QKeyEvent *>(event);
            for (qsizetype index = 0; index < routeState->pendingReleases.size(); ++index) {
                const PendingKeyboardRelease pending = routeState->pendingReleases.at(index);
                if (!keyIdentityMatches(pending.key, *releasedKey)) {
                    continue;
                }
                if (releasedKey->isAutoRepeat()) {
                    return true;
                }
                routeState->pendingReleases.removeAt(index);
                if (pending.target && pending.target == window->activeFocusItem()) {
                    dispatchCustomKeyboardRoute(window, pending.route, pending.key, true);
                }
                return true;
            }
            if (routeState->hasPendingExact && routeState->pendingExact.triggerOnRelease && !routeState->pendingEvents.isEmpty()
                && keyIdentityMatches(routeState->pendingEvents.constLast(), *releasedKey)) {
                if (releasedKey->isAutoRepeat()) {
                    return true;
                }
                const CustomKeyboardRoute pending = routeState->pendingExact;
                const PendingKeyboardKey pressed = routeState->pendingEvents.constLast();
                const bool sameTarget = routeState->pendingTarget && routeState->pendingTarget == window->activeFocusItem();
                if (routeState->sequenceTimer) {
                    routeState->sequenceTimer->stop();
                }
                routeState->pending.clear();
                routeState->pendingEvents.clear();
                routeState->pendingTarget.clear();
                routeState->pendingExact = {};
                routeState->hasPendingExact = false;
                if (sameTarget) {
                    dispatchCustomKeyboardRoute(window, pending, pressed, true);
                }
                return true;
            }
        }
    }
    if (event->type() != QEvent::KeyPress) {
        return QObject::eventFilter(watched, event);
    }

    auto *key = static_cast<QKeyEvent *>(event);
    if (window != m_keyEventCaptureWindow) {
        auto routeState = m_customKeyboardRoutes.find(window);
        if (routeState == m_customKeyboardRoutes.end() || !routeState->enabled) {
            return QObject::eventFilter(watched, event);
        }
        if (key->isAutoRepeat()) {
            const bool sequenceKey = std::ranges::any_of(routeState->pendingEvents, [key, &keyIdentityMatches](const PendingKeyboardKey &pressed) {
                return keyIdentityMatches(pressed, *key);
            });
            const bool releaseKey = std::ranges::any_of(routeState->pendingReleases, [key, &keyIdentityMatches](const PendingKeyboardRelease &pending) {
                return keyIdentityMatches(pending.key, *key);
            });
            return sequenceKey || releaseKey ? true : QObject::eventFilter(watched, event);
        }
        if (key->key() == Qt::Key_unknown) {
            return QObject::eventFilter(watched, event);
        }
        const bool modifierKey{key->key() == Qt::Key_Shift || key->key() == Qt::Key_Control || key->key() == Qt::Key_Alt
                               || key->key() == Qt::Key_Meta || key->key() == Qt::Key_AltGr};
        if (modifierKey) {
            return QObject::eventFilter(watched, event);
        }
        const bool deadKey = (key->key() >= Qt::Key_Dead_Grave && key->key() <= Qt::Key_Dead_Currency)
            || (key->key() >= Qt::Key_Dead_a && key->key() <= Qt::Key_Dead_Longsolidusoverlay);
        if (deadKey) {
            replayPendingForComposition();
            return QObject::eventFilter(watched, event);
        }
        const auto keyCombination = key->keyCombination();
        const auto matchSequence = [&routeState](const QList<QKeyCombination> &pressed,
                                                  const QList<PendingKeyboardKey> &pressedEvents,
                                                  CustomKeyboardRoute *exact,
                                                  bool *partial,
                                                  int *timeoutMs) {
            *exact = {};
            *partial = false;
            *timeoutMs = -1;
            for (const auto &route : routeState->routes) {
                if (pressed.size() > route.sequence.count()) {
                    continue;
                }
                bool matches = true;
                for (qsizetype index = 0; index < pressed.size(); ++index) {
                    if (route.physical) {
                        if (pressed.size() > route.physicalSequence.size() || pressedEvents.size() < pressed.size()) {
                            matches = false;
                            break;
                        }
                        const auto &stroke = route.physicalSequence.at(static_cast<qsizetype>(index));
                        if (pressedEvents.at(static_cast<qsizetype>(index)).nativeScanCode != stroke.nativeScanCode
                            || static_cast<quint32>(pressedEvents.at(static_cast<qsizetype>(index)).modifiers.toInt()) != stroke.modifiers) {
                            matches = false;
                            break;
                        }
                    } else if (route.sequence[static_cast<int>(index)] != pressed[index]) {
                        matches = false;
                        break;
                    }
                }
                if (!matches) {
                    continue;
                }
                if (pressed.size() == route.sequence.count()) {
                    if (exact->sequence.isEmpty()) {
                        *exact = route;
                    }
                } else {
                    *partial = true;
                }
                if (*timeoutMs < 0 || route.sequenceTimeoutMs == 0)
                    *timeoutMs = route.sequenceTimeoutMs;
                else if (*timeoutMs > 0)
                    *timeoutMs = std::min(*timeoutMs, route.sequenceTimeoutMs);
            }
        };

        routeState->pending.push_back(keyCombination);
        routeState->pendingEvents.push_back({key->key(), key->modifiers(), key->text(), key->isAutoRepeat(), static_cast<ushort>(key->count()),
                                             key->nativeScanCode(), key->nativeVirtualKey()});
        if (routeState->pendingEvents.size() == 1) {
            routeState->pendingTarget = window->activeFocusItem();
        }
        CustomKeyboardRoute exactRoute;
        bool partialMatch{false};
        int sequenceTimeoutMs{1000};
        matchSequence(routeState->pending, routeState->pendingEvents, &exactRoute, &partialMatch, &sequenceTimeoutMs);
        if (!exactRoute.sequence.isEmpty() && !partialMatch) {
            const PendingKeyboardKey matchedKey = routeState->pendingEvents.constLast();
            if (routeState->sequenceTimer) {
                routeState->sequenceTimer->stop();
            }
            routeState->pending.clear();
            routeState->pendingEvents.clear();
            routeState->pendingTarget.clear();
            routeState->pendingExact = {};
            routeState->hasPendingExact = false;
            dispatchCustomKeyboardRoute(window, exactRoute, matchedKey);
            return true;
        }
        if (partialMatch) {
            if (!exactRoute.sequence.isEmpty()) {
                routeState->pendingExact = exactRoute;
                routeState->hasPendingExact = true;
            } else {
                routeState->pendingExact = {};
                routeState->hasPendingExact = false;
            }
            if (sequenceTimeoutMs > 0)
                routeState->sequenceTimer->start(sequenceTimeoutMs);
            else
                routeState->sequenceTimer->stop();
            return true;
        }

        const bool hadPending = routeState->pending.size() > 1;
        const bool dispatchPendingExact = routeState->hasPendingExact;
        const CustomKeyboardRoute pendingExact = routeState->pendingExact;
        const QList<PendingKeyboardKey> pendingEvents = routeState->pendingEvents;
        QPointer<QQuickItem> pendingTarget = routeState->pendingTarget;
        routeState->pending.clear();
        routeState->pendingEvents.clear();
        routeState->pendingTarget.clear();
        routeState->pendingExact = {};
        routeState->hasPendingExact = false;
        if (routeState->sequenceTimer) {
            routeState->sequenceTimer->stop();
        }
        if (dispatchPendingExact) {
            if (!pendingEvents.isEmpty()) {
                dispatchCustomKeyboardRoute(window, pendingExact, pendingEvents.constLast());
            } else {
                Q_EMIT customKeyboardShortcutActivated(window,
                                                       pendingExact.modeId,
                                                       pendingExact.actionId,
                                                       pendingExact.entersMode,
                                                       pendingExact.payload);
            }
        } else if (hadPending && pendingTarget
                   && (routeState->activeModeId.isEmpty()
                       || routeState->unknownKeyPolicy == QLatin1String("passthrough")
                       || routeState->unknownKeyPolicy == QLatin1String("passthrough_and_end"))) {
            for (qsizetype index = 0; index + 1 < pendingEvents.size(); ++index) {
                const PendingKeyboardKey &pendingKey = pendingEvents[static_cast<int>(index)];
                QKeyEvent replay{QEvent::KeyPress,
                                 pendingKey.key,
                                 pendingKey.modifiers,
                                 pendingKey.text,
                                 pendingKey.autoRepeat,
                                 pendingKey.count};
                QCoreApplication::sendEvent(pendingTarget, &replay);
            }
        }
        if (hadPending) {
            routeState = m_customKeyboardRoutes.find(window);
            if (routeState == m_customKeyboardRoutes.end() || !routeState->enabled) {
                return QObject::eventFilter(watched, event);
            }
            routeState->pending.push_back(keyCombination);
            routeState->pendingEvents.push_back({key->key(), key->modifiers(), key->text(), key->isAutoRepeat(), static_cast<ushort>(key->count()),
                                                 key->nativeScanCode(), key->nativeVirtualKey()});
            routeState->pendingTarget = window->activeFocusItem();
            sequenceTimeoutMs = 1000;
            matchSequence(routeState->pending, routeState->pendingEvents, &exactRoute, &partialMatch, &sequenceTimeoutMs);
            if (!exactRoute.sequence.isEmpty() && !partialMatch) {
                const PendingKeyboardKey matchedKey = routeState->pendingEvents.constLast();
                routeState->pending.clear();
                routeState->pendingEvents.clear();
                routeState->pendingTarget.clear();
                routeState->pendingExact = {};
                routeState->hasPendingExact = false;
                dispatchCustomKeyboardRoute(window, exactRoute, matchedKey);
                return true;
            }
            if (partialMatch) {
                if (!exactRoute.sequence.isEmpty()) {
                    routeState->pendingExact = exactRoute;
                    routeState->hasPendingExact = true;
                } else {
                    routeState->pendingExact = {};
                    routeState->hasPendingExact = false;
                }
                if (sequenceTimeoutMs > 0)
                    routeState->sequenceTimer->start(sequenceTimeoutMs);
                else
                    routeState->sequenceTimer->stop();
                return true;
            }
            routeState->pending.clear();
            routeState->pendingEvents.clear();
            routeState->pendingTarget.clear();
            routeState->pendingExact = {};
            routeState->hasPendingExact = false;
        }
        if (!routeState->activeModeId.isEmpty()) {
            const QString policy = routeState->unknownKeyPolicy;
            if (policy == QLatin1String("beep")) {
                QApplication::beep();
                return true;
            }
            if (policy == QLatin1String("ignore"))
                return true;
            if (policy == QLatin1String("end") || policy == QLatin1String("passthrough_and_end")) {
                if (policy == QLatin1String("end"))
                    QApplication::beep();
                Q_EMIT customKeyboardShortcutActivated(window,
                                                       routeState->activeModeId,
                                                       QStringLiteral("keyboard_mode_exit"),
                                                       false,
                                                       {});
                if (policy == QLatin1String("end"))
                    return true;
            }
        }
        return QObject::eventFilter(watched, event);
    }

    const bool modifierKey{key->key() == Qt::Key_Shift || key->key() == Qt::Key_Control || key->key() == Qt::Key_Alt
                           || key->key() == Qt::Key_Meta || key->key() == Qt::Key_AltGr};
    if (modifierKey) {
        return QObject::eventFilter(watched, event);
    }
    if (m_keyEventCaptureWaitForRelease) {
        if (key->isAutoRepeat()) {
            return true;
        }
        m_keyEventCaptureKey = key->key();
        m_keyEventCaptureScanCode = key->nativeScanCode();
        m_keyEventCaptureVirtualKey = key->nativeVirtualKey();
        Q_EMIT keyboardEventCaptured(window, keyEventDetails(*key, QStringLiteral("press")));
        return true;
    }
    const QVariantMap details = keyEventDetails(*key, QStringLiteral("press"));
    cancelKeyEventCapture(window);
    Q_EMIT keyboardEventCaptured(window, details);
    return true; // One-shot capture deliberately consumes this key to avoid side effects.
}

WindowManager::WindowManager(TerminalSettings *settings,
                             TerminalPresets *presets,
                             TerminalPaletteModel *palettes,
                             QObject *parent,
                             AutomationGrantStore *automationGrantStore,
                             ClipboardHistoryStore *clipboardHistoryStore)
    : QObject{parent}
    , m_settings{settings}
    , m_presets{presets}
    , m_palettes{palettes}
    , m_automationGrantStore{automationGrantStore}
    , m_clipboardHistoryStore{clipboardHistoryStore ? clipboardHistoryStore : new ClipboardHistoryStore{this}}
    , m_engine{std::make_unique<QQmlApplicationEngine>()}
    , m_folderSync{new ProfileSync(this)}
    , m_accountSync{new AccountProfileSync(this)}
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
    KLocalization::setupLocalizedContext(m_engine.get());
    m_engine->loadFromModule(QStringLiteral("io.github.snapetech_org.kwing"), QStringLiteral("ActionDefinitions"));

    if (m_engine->rootObjects().isEmpty()) {
        qFatal("Could not initialize application actions.");
    }
    QCoreApplication::instance()->installEventFilter(this);

    connect(presets, &TerminalPresets::changed, this, &WindowManager::updatePresetActions);
    updatePresetActions();
#ifdef KWI_HAVE_GLOBAL_ACCEL
    const auto desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower().split(QLatin1Char(':'));
    const auto kdeFullSession = qEnvironmentVariable("KDE_FULL_SESSION").toLower();
    const bool isKdeSession = desktops.contains(QStringLiteral("kde")) || desktops.contains(QStringLiteral("plasma"))
        || kdeFullSession == QStringLiteral("true") || kdeFullSession == QStringLiteral("1");
    if (isKdeSession) {
        m_quickTerminalShortcutAction = new QAction{this};
        m_quickTerminalShortcutAction->setObjectName(QStringLiteral("summon_quick_terminal_global"));
        m_quickTerminalShortcutAction->setText(i18nc("@action", "Summon Quick Terminal"));
        auto *globalAccel = KGlobalAccel::self();
        const QList<QKeySequence> defaults{QKeySequence(Qt::Key_F12)};
        globalAccel->setDefaultShortcut(m_quickTerminalShortcutAction, defaults);
        globalAccel->setShortcut(m_quickTerminalShortcutAction, defaults);
        connect(m_quickTerminalShortcutAction, &QAction::triggered, this, [this] { summonQuickTerminal(); });
        connect(globalAccel, &KGlobalAccel::globalShortcutChanged, this,
                [this](QAction *action, const QKeySequence &) {
                    if (action == m_quickTerminalShortcutAction) Q_EMIT quickTerminalShortcutChanged();
                });
        Q_EMIT quickTerminalShortcutChanged();
    }
#endif
    if (traceStartup) {
        StartupTrace::duration("action-definitions-ready", startupPhase.nsecsElapsed());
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
    if (QCoreApplication::instance()) {
        QCoreApplication::instance()->removeEventFilter(this);
    }
    if (m_keyEventCaptureWindow) {
        cancelKeyEventCapture(m_keyEventCaptureWindow);
    }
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
    connect(pane, &QObject::destroyed, this, [this, pane] {
        // Remove bindings before the leaf destroys its session.
        delete m_paneContents.take(pane);
    });

    return content;
}

void WindowManager::setProfileBlurRegions(QQuickWindow *window, const QVariantList &rectangles, bool overrideApplicationSetting)
{
    const auto found = std::ranges::find_if(m_windows, [window](const WindowContext *context) {
        return context && context->window == window;
    });
    if (found == m_windows.end())
        return;

    QRegion region;
    const QRect bounds{0, 0, window->width(), window->height()};
    for (const auto &value : rectangles) {
        const auto rectangle = value.toMap();
        const QRect rect = QRectF{rectangle.value(QStringLiteral("x")).toDouble(),
                                  rectangle.value(QStringLiteral("y")).toDouble(),
                                  rectangle.value(QStringLiteral("width")).toDouble(),
                                  rectangle.value(QStringLiteral("height")).toDouble()}
                               .toAlignedRect()
                               .intersected(bounds);
        if (!rect.isEmpty())
            region += rect;
    }
    (*found)->profileBlurRegion = std::move(region);
    (*found)->profileBlurOverrideActive = overrideApplicationSetting;
    (*found)->updateBlur();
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
    const bool traceStartup{StartupTrace::enabled()};
    QElapsedTimer startupPhase;
    if (traceStartup) {
        startupPhase.start();
    }
    auto *context = new WindowContext{m_settings, m_presets, this};
    context->workspaceGroupId = m_activeWorkspaceGroupId;
    QQmlComponent component{m_engine.get()};
    if (traceStartup) {
        StartupTrace::duration("window-context-ready", startupPhase.nsecsElapsed());
        startupPhase.restart();
    }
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

        return nullptr;
    }

    context->window->QObject::setParent(context);
    context->window->installEventFilter(context);
    context->updateAlwaysOnTop();
    context->normalGeometry = context->window->geometry();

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

    connect(context->sessions, &TabModel::allClosed, context, [this, context] {
        disposeWindow(context);
    });

    connect(context->sessions, &TabModel::currentSessionChanged, this, &WindowManager::updateProgress);
    connect(context->sessions, &TabModel::currentSessionChanged, this, &WindowManager::automationSessionsChanged);
    connect(context->sessions, &TabModel::countChanged, this, &WindowManager::automationSessionsChanged);
    connect(context->sessions, &TabModel::currentIndexChanged, this, &WindowManager::automationSessionsChanged);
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
    connect(context->sessions, &TabModel::sessionAdded, context, [this, context](TerminalSession *session) {
        Q_EMIT automationSessionsChanged();
        connect(session, &TerminalSession::titleChanged, this, &WindowManager::automationSessionsChanged);
        connect(session, &TerminalSession::workingDirectoryChanged, this, &WindowManager::automationSessionsChanged);
        connect(session, &TerminalSession::gridSizeChanged, this, &WindowManager::automationSessionsChanged);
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

    connect(context->sessions, &TabModel::closeConfirmationRequested, context->window, [this, context] {
        activate(context);
    });

    connect(context->sessions, &TabModel::closeRequestCancelled, this, [this, context] {
        cancelQuit(context->sessions);
    });

    connect(context, &QObject::destroyed, this, [this, context] {
        m_windows.removeAll(context);
        updateProgress();
    });

    m_windows.append(context);

    return context;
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
            } else if (m_settings->confirmCloseRunning() && running) {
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
    m_engine->rootObjects().constFirst()->setProperty("pageRow", window->property("pageStack"));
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
                    {QStringLiteral("title"), session->title()},
                    {QStringLiteral("cwd"), session->workingDirectory()},
                    {QStringLiteral("columns"), session->gridSize().width()},
                    {QStringLiteral("rows"), session->gridSize().height()},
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

    QVariantList windows;
    bool needsReplacement{false};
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
        windows.append(QVariantMap{{QStringLiteral("index"), index + 1},
                                   {QStringLiteral("state"), saved.state},
                                   {QStringLiteral("x"), saved.geometry.x()},
                                   {QStringLiteral("y"), saved.geometry.y()},
                                   {QStringLiteral("width"), saved.geometry.width()},
                                   {QStringLiteral("height"), saved.geometry.height()},
                                   {QStringLiteral("review"), review}});
    }
    return {{QStringLiteral("valid"), true},
            {QStringLiteral("name"), set->name},
            {QStringLiteral("revision"), QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())},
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

QUrl WindowManager::terminalFileTransferDefaultUrl(const QString &fileName) const
{
    auto directory = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (directory.isEmpty() || !QDir(directory).exists()) directory = QDir::homePath();
    return QUrl::fromLocalFile(QDir(directory).filePath(safeTerminalFileName(fileName)));
}

bool WindowManager::saveTerminalFileTransfer(const QUrl &destination, const QByteArray &contents) const
{
    if (contents.size() > MaxTerminalFileTransferBytes) return false;
    const auto path = externalWorkspaceSetPath(destination);
    if (path.isEmpty()) return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly)
        && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(contents) == contents.size() && file.commit();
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
    if (!restoreWorkspaceSet(name, revision, allowReplacement)) {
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

bool WindowManager::restoreWorkspaceSet(const QString &name, const QString &revision, bool allowReplacement)
{
    const auto recoveryId = workspaceSetRecoveryId(name);
    const auto path = recoveryId.isEmpty() ? workspaceSetPath(name) : workspaceSetRecoveryPath(recoveryId);
    if (path.isEmpty() || revision.isEmpty()) return false;
    QLockFile lock(path + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return false;
    const auto bytes = readWorkspaceSetBytes(path);
    const auto set = decodeWorkspaceSet(bytes, recoveryId.isEmpty() ? name : QString{});
    if (!set || QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()) != revision) return false;

    TabModel reviewer{m_settings, m_presets};
    for (const auto &saved : set->windows) {
        const auto review = reviewer.reviewWorkspaceDocument(saved.layout);
        if (!review.value(QStringLiteral("valid")).toBool()
            || (review.value(QStringLiteral("needsReplacement")).toBool() && !allowReplacement)) return false;
    }

    QList<WindowContext *> created;
    for (const auto &saved : set->windows) {
        auto *context = createWindow();
        if (!context || !context->sessions->restoreWorkspaceDocument(
                saved.layout,
                QString::fromLatin1(QCryptographicHash::hash(saved.layout, QCryptographicHash::Sha256).toHex()),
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
    return {};
}
bool WindowManager::quickTerminalGlobalShortcutSupported() const
{
    return m_quickTerminalShortcutAction != nullptr;
}
bool WindowManager::configureQuickTerminalGlobalShortcut()
{
    if (!m_quickTerminalShortcutAction) return false;
    const auto executable = QStandardPaths::findExecutable(QStringLiteral("kcmshell6"));
    return !executable.isEmpty() && QProcess::startDetached(executable, {QStringLiteral("keys")});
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

            if (!candidate->sessions->splitPane(target,
                                                *options.splitEdge,
                                                options.launch,
                                                options.presetName,
                                                options.hold,
                                                options.suppressApplicationTitle)) {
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

    if (newWindow) {
        // Reject a missing explicit preset before creating any QML window.
        if(!options.presetName.isEmpty()&&!m_presets->preset(options.presetName))return nullptr;
        context = createWindow();
    }

    if (!context) {
        return nullptr;
    }

    LaunchRequest request{options.launch};
    QString presetName{options.presetName};

    if (options.newTab && context->sessions->currentSession()) {
        const auto *current = context->sessions->currentSession();

        if (request.contextDirectory.isEmpty()) {
            request.contextDirectory = current->workingDirectory();
        }

        if (presetName.isEmpty()) {
            presetName = current->currentPresetName();
        }
    }

    const bool wantsStartupLayout = options.startup && m_settings->restoreLastLayoutOnStartup()
        && !options.newTab && !options.quickTerminal && !options.splitEdge
        && !options.launch.command.has_value() && options.launch.directory.isEmpty()
        && options.presetName.isEmpty() && options.title.isEmpty() && !options.hold && !options.suppressApplicationTitle.has_value();
    const bool restoredStartupLayout = wantsStartupLayout && context->sessions->restoreLayout();
    if (!restoredStartupLayout
        && !context->sessions->launchTab(request, presetName, options.hold, options.title, false, options.suppressApplicationTitle)) {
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

void WindowManager::detach(WindowContext *source, TerminalTab *tab)
{
    const int index{source->sessions->indexOfTab(tab)};

    if (index < 0) {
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
