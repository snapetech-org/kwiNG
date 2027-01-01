// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "LaunchSettings.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>
#include <optional>

class KDirWatch;

namespace Kwi
{
class TerminalSettings;

struct TerminalPresetInteraction {
    int showScrollbar{-1};
    int autoHideScrollbar{-1};
    int visualBell{-1};
    int boldFont{-1};
    int boldBrightColors{-1};
    int sixelScrollsRight{-1};
    int confirmMultilinePaste{-1};
    int copyOnSelect{-1};
    int requireCtrlForLinks{-1};
    int allowBracketedPaste{-1};
    int allowTerminalClipboardWrites{-1};
    int allowTerminalClipboardReads{-1};
    int allowTerminalPrimaryReads{-1};
    int confirmControlCodePaste{-1};
    int confirmLargePaste{-1};

    friend bool operator==(const TerminalPresetInteraction &, const TerminalPresetInteraction &) = default;
};

struct TerminalPreset {
    QString id{};
    QString name{};
    QString path{};
    LaunchSettings launch{};
    QString colorScheme{};
    QString lightColorScheme{};
    QString darkColorScheme{};
    QString fontFamily{};
    qreal fontPointSize{};
    qreal backgroundOpacity{-1};
    QString cursorStyle{};
    int cursorBlinking{-1};
    int scrollbackLines{-2};
    bool editable{false};
    int applicationTitleChanges{-1};
    int titleReporting{-1};
    int mouseReporting{-1};
    int mouseWheelReporting{-1};
    int mouseClickReporting{-1};
    int mouseAlternateScreenOnly{-1};
    int alternateScroll{-1};
    int automaticAlternateScroll{-1};
    int restrictAlternateScrollToVertical{-1};
    int disableAlternateScreenDragAutoscroll{-1};
    TerminalPresetInteraction interaction{};
};

class TerminalPresets : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PresetCatalog)
    QML_UNCREATABLE("Presets are shared by the application.")
    Q_PROPERTY(QStringList names READ names NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QString defaultPresetName READ defaultPresetName NOTIFY defaultPresetNameChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorChanged)

public:
    explicit TerminalPresets(TerminalSettings *settings, QObject *parent = nullptr);

    [[nodiscard]] static QString builtinPresetName();
    [[nodiscard]] bool isLoaded() const noexcept;
    [[nodiscard]] QString defaultPresetName() const;
    Q_INVOKABLE bool setDefaultPreset(const QString &name);

    [[nodiscard]] QStringList names() const;
    [[nodiscard]] QVariantList entries() const;
    [[nodiscard]] std::optional<TerminalPreset> preset(const QString &name) const;
    [[nodiscard]] std::optional<TerminalPreset> presetById(const QString &id) const;
    [[nodiscard]] QString errorString() const;

    bool savePreset(const QString &name, const LaunchSettings &launch, bool replaceExisting = true, const QString &colorScheme = {},
                    const QString &fontFamily = {}, qreal fontPointSize = 0, qreal backgroundOpacity = -1,
                    const QString &lightColorScheme = {}, const QString &darkColorScheme = {}, const QString &cursorStyle = {},
                    int cursorBlinking = -1, int scrollbackLines = -2, int applicationTitleChanges = -1, int titleReporting = -1,
                    int mouseReporting = -1, int mouseWheelReporting = -1, int mouseClickReporting = -1,
                    int mouseAlternateScreenOnly = -1, int alternateScroll = -1, int automaticAlternateScroll = -1,
                    int restrictAlternateScrollToVertical = -1, int disableAlternateScreenDragAutoscroll = -1,
                    TerminalPresetInteraction interaction = {});
    bool updatePreset(const QString &name, const QString &newName, const LaunchSettings &launch, const QString &colorScheme = {},
                      const QString &fontFamily = {}, qreal fontPointSize = 0, qreal backgroundOpacity = -1,
                      const QString &lightColorScheme = {}, const QString &darkColorScheme = {}, const QString &cursorStyle = {},
                      int cursorBlinking = -1, int scrollbackLines = -2, int applicationTitleChanges = -1, int titleReporting = -1,
                      int mouseReporting = -1, int mouseWheelReporting = -1, int mouseClickReporting = -1,
                      int mouseAlternateScreenOnly = -1, int alternateScroll = -1, int automaticAlternateScroll = -1,
                      int restrictAlternateScrollToVertical = -1, int disableAlternateScreenDragAutoscroll = -1,
                      TerminalPresetInteraction interaction = {});
    bool removePreset(const QString &name);
    Q_INVOKABLE bool importPreset(const QUrl &url);
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewPresetImport(const QUrl &url) const;
    Q_INVOKABLE bool importReviewedPreset(const QUrl &url, const QString &revision, const QString &name,
                                         bool command, bool directory, bool container, bool appearance);
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewPresetExport(const QString &name, bool command, bool directory, bool container, bool appearance) const;
    Q_INVOKABLE bool exportPreset(const QString &name, const QUrl &url, const QString &revision, bool command, bool directory, bool container, bool appearance);
    [[nodiscard]] QByteArray portablePreset(const QString &name, bool command, bool directory, bool container, bool appearance = true) const;
    [[nodiscard]] QVariantMap reviewPortablePreset(const QByteArray &bytes) const;
    bool importPortablePreset(const QByteArray &bytes, const QString &revision, const QString &name,
                              bool command, bool directory, bool container, bool appearance);
    bool applySyncedPreset(const QString &name,const QByteArray &expected,const QByteArray &incoming);
    void refresh();

Q_SIGNALS:
    void changed();
    void defaultPresetNameChanged();
    void errorChanged();

private:
    void ensureLoaded() const;
    void ensureWatching();
    void loadPresets(bool notify);
    bool setError(const QString &error);

    QList<TerminalPreset> m_presets{};
    TerminalSettings *m_settings;
    KDirWatch *m_watcher{};
    QString m_error{};
    bool m_loaded{false};
};
}
