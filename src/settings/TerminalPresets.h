// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "LaunchSettings.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>
#include <optional>

namespace Kwi
{
class TerminalSettings;
class TerminalPaletteModel;

struct TerminalBackgroundImage {
    QString source{};
    qreal opacity{1};
    QString alignment{QStringLiteral("center")};
    QString stretchMode{QStringLiteral("uniformToFill")};

    friend bool operator==(const TerminalBackgroundImage &, const TerminalBackgroundImage &) = default;
};

struct TerminalPreset {
    QString id{};
    QString name{};
    QString path{};
    LaunchSettings launch{};
    QString colorScheme{};
    QString lightColorScheme{};
    QString darkColorScheme{};
    QString unfocusedColorScheme{};
    QString unfocusedLightColorScheme{};
    QString unfocusedDarkColorScheme{};
    QString fontFamily{};
    qreal fontPointSize{};
    int fontWeight{};
    QVariantMap fontFeatures{};
    QVariantMap fontAxes{};
    qreal backgroundOpacity{-1};
    qreal unfocusedBackgroundOpacity{-1};
    QString padding{};
    QString scrollbarState{};
    QString intenseTextStyle{};
    QString cursorShape{};
    int cursorHeight{};
    QString unfocusedCursorShape{};
    int unfocusedCursorHeight{};
    QString tabColor{};
    QString tabTitle{};
    bool suppressApplicationTitle{false};
    bool hidden{false};
    QString icon{};
    int useAcrylic{-1};
    int unfocusedUseAcrylic{-1};
    int retroTerminalEffect{-1};
    int unfocusedRetroTerminalEffect{-1};
    TerminalBackgroundImage backgroundImage{};
    bool unfocusedBackgroundImageOverride{false};
    TerminalBackgroundImage unfocusedBackgroundImage{};
    bool editable{false};
};

class TerminalPresets : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PresetCatalog)
    QML_UNCREATABLE("Presets are shared by the application.")
    Q_PROPERTY(QStringList names READ names NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QVariantList visibleEntries READ visibleEntries NOTIFY changed)
    Q_PROPERTY(QStringList menuFolders READ menuFolders NOTIFY changed)
    Q_PROPERTY(QVariantList menuFolderEntries READ menuFolderEntries NOTIFY changed)
    Q_PROPERTY(bool hasImportedWindowsTerminalMenu READ hasImportedWindowsTerminalMenu NOTIFY changed)
    Q_PROPERTY(QVariantList importedWindowsTerminalMenu READ importedWindowsTerminalMenu NOTIFY changed)
    Q_PROPERTY(QString defaultPresetName READ defaultPresetName NOTIFY defaultPresetNameChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorChanged)

public:
    explicit TerminalPresets(TerminalSettings *settings, QObject *parent = nullptr);
    void setPaletteModel(TerminalPaletteModel *palettes);

    [[nodiscard]] static QString builtinPresetName();
    [[nodiscard]] QString defaultPresetName() const;
    Q_INVOKABLE bool setDefaultPreset(const QString &name);

    [[nodiscard]] QStringList names() const;
    [[nodiscard]] QVariantList entries() const;
    [[nodiscard]] QVariantList visibleEntries() const;
    [[nodiscard]] QStringList menuFolders() const;
    [[nodiscard]] QVariantList menuFolderEntries() const;
    [[nodiscard]] bool hasImportedWindowsTerminalMenu() const;
    [[nodiscard]] QVariantList importedWindowsTerminalMenu() const;
    Q_INVOKABLE bool addMenuFolder(const QString &folder);
    Q_INVOKABLE bool removeMenuFolder(const QString &folder);
    Q_INVOKABLE bool setMenuFolderForPreset(const QString &name, const QString &folder);
    Q_INVOKABLE bool setMenuFolderIcon(const QString &folder, const QString &icon);
    Q_INVOKABLE bool setMenuFolderOptions(const QString &folder, bool allowEmpty, bool inlineSingleEntry);
    Q_INVOKABLE bool setMenuFolderIconForPreset(const QString &name, const QString &icon);
    Q_INVOKABLE bool setMenuFolderOptionsForPreset(const QString &name, bool allowEmpty, bool inlineSingleEntry);
    Q_INVOKABLE bool setMenuIconForPreset(const QString &name, const QString &icon);
    Q_INVOKABLE bool setMenuSeparatorBeforePreset(const QString &name, bool separatorBefore);
    Q_INVOKABLE bool movePresetMenuEntry(const QString &name, int delta);
    [[nodiscard]] std::optional<TerminalPreset> preset(const QString &name) const;
    [[nodiscard]] std::optional<TerminalPreset> presetById(const QString &id) const;
    [[nodiscard]] QString errorString() const;

    bool savePreset(const QString &name, const LaunchSettings &launch, bool replaceExisting = true, const QString &colorScheme = {},
                    const QString &fontFamily = {}, qreal fontPointSize = 0, qreal backgroundOpacity = -1,
                    const QString &lightColorScheme = {}, const QString &darkColorScheme = {},
                    const QString &unfocusedColorScheme = {}, const QString &unfocusedLightColorScheme = {},
                    const QString &unfocusedDarkColorScheme = {}, int fontWeight = 0, const QVariantMap &fontFeatures = {},
                    const QVariantMap &fontAxes = {}, qreal unfocusedBackgroundOpacity = -1, const QString &padding = {},
                    const QString &scrollbarState = {}, const TerminalBackgroundImage &backgroundImage = {},
                    bool unfocusedBackgroundImageOverride = false, const TerminalBackgroundImage &unfocusedBackgroundImage = {},
                    const QString &intenseTextStyle = {}, const QString &cursorShape = {}, int cursorHeight = 0,
                    const QString &unfocusedCursorShape = {}, int unfocusedCursorHeight = 0, const QString &tabColor = {},
                    const QString &tabTitle = {}, bool suppressApplicationTitle = false, bool hidden = false, const QString &icon = {},
                    int useAcrylic = -1, int unfocusedUseAcrylic = -1, int retroTerminalEffect = -1, int unfocusedRetroTerminalEffect = -1);
    bool updatePreset(const QString &name, const QString &newName, const LaunchSettings &launch, const QString &colorScheme = {},
                      const QString &fontFamily = {}, qreal fontPointSize = 0, qreal backgroundOpacity = -1,
                      const QString &lightColorScheme = {}, const QString &darkColorScheme = {},
                      const QString &unfocusedColorScheme = {}, const QString &unfocusedLightColorScheme = {},
                      const QString &unfocusedDarkColorScheme = {}, int fontWeight = 0, const QVariantMap &fontFeatures = {},
                      const QVariantMap &fontAxes = {}, qreal unfocusedBackgroundOpacity = -1, const QString &padding = {},
                      const QString &scrollbarState = {}, const TerminalBackgroundImage &backgroundImage = {},
                      bool unfocusedBackgroundImageOverride = false, const TerminalBackgroundImage &unfocusedBackgroundImage = {},
                      const QString &intenseTextStyle = {}, const QString &cursorShape = {}, int cursorHeight = 0,
                      const QString &unfocusedCursorShape = {}, int unfocusedCursorHeight = 0, const QString &tabColor = {},
                      const QString &tabTitle = {}, bool suppressApplicationTitle = false, bool hidden = false, const QString &icon = {},
                      int useAcrylic = -1, int unfocusedUseAcrylic = -1, int retroTerminalEffect = -1, int unfocusedRetroTerminalEffect = -1);
    bool removePreset(const QString &name);
    Q_INVOKABLE bool importPreset(const QUrl &url);
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewPresetImport(const QUrl &url) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWindowsTerminalProfile(const QUrl &url, const QString &profileId) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewTabbyProfile(const QUrl &url, const QString &profileId) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewTermiusHost(const QUrl &url, const QString &profileId) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewOpenSshHost(const QUrl &url, const QString &profileId) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap inspectOpenSshAlias(const QString &alias) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap inspectOpenSshAliasFrom(const QUrl &url, const QString &alias) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWindowsTerminalMenu(const QUrl &url) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWindowsTerminalMenu(const QUrl &url, const QVariantMap &profileMappings) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWindowsTerminalMenu(const QUrl &url,
                                                                    const QVariantMap &profileMappings,
                                                                    const QVariantMap &actionMappings) const;
    Q_INVOKABLE bool importReviewedWindowsTerminalMenu(const QUrl &url, const QString &revision);
    Q_INVOKABLE bool importReviewedWindowsTerminalMenu(const QUrl &url, const QString &revision, const QVariantMap &profileMappings);
    Q_INVOKABLE bool importReviewedWindowsTerminalMenu(const QUrl &url,
                                                       const QString &revision,
                                                       const QVariantMap &profileMappings,
                                                       const QVariantMap &actionMappings);
    Q_INVOKABLE bool clearImportedWindowsTerminalMenu();
    Q_INVOKABLE bool importReviewedPreset(const QUrl &url, const QString &revision, const QString &name,
                                         bool command, bool directory, bool container, bool appearance,
                                         bool profileKeyboardMappings = false, const QString &importedColorScheme = {},
                                         bool kittyCustomModes = false);
    Q_INVOKABLE bool importReviewedWindowsTerminalProfile(const QUrl &url, const QString &revision, const QString &profileId,
                                                          const QString &name, bool command, bool directory, bool appearance,
                                                          const QString &colorScheme, const QString &lightColorScheme,
                                                          const QString &darkColorScheme, const QString &unfocusedColorScheme = {},
                                                          const QString &unfocusedLightColorScheme = {}, const QString &unfocusedDarkColorScheme = {});
    Q_INVOKABLE bool importReviewedTabbyProfile(const QUrl &url, const QString &revision, const QString &profileId,
                                                const QString &name, bool command);
    Q_INVOKABLE bool importReviewedTermiusHost(const QUrl &url, const QString &revision, const QString &profileId,
                                               const QString &name, bool command, bool saveConnection = false);
    Q_INVOKABLE bool importReviewedOpenSshHost(const QUrl &url, const QString &revision, const QString &profileId,
                                               const QString &name, bool command);
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewPresetExport(const QString &name, bool command, bool directory, bool container, bool appearance,
                                                              bool profileKeyboardMappings = false) const;
    Q_INVOKABLE bool exportPreset(const QString &name, const QUrl &url, const QString &revision, bool command, bool directory, bool container,
                                  bool appearance, bool profileKeyboardMappings = false);
    [[nodiscard]] QByteArray portablePreset(const QString &name, bool command, bool directory, bool container, bool appearance = true,
                                            bool profileKeyboardMappings = false) const;
    [[nodiscard]] QVariantMap reviewPortablePreset(const QByteArray &bytes) const;
    bool importPortablePreset(const QByteArray &bytes, const QString &revision, const QString &name,
                              bool command, bool directory, bool container, bool appearance,
                              bool profileKeyboardMappings = false);
    bool applySyncedPreset(const QString &name,const QByteArray &expected,const QByteArray &incoming);
    void refresh();

Q_SIGNALS:
    void changed();
    void defaultPresetNameChanged();
    void errorChanged();

private:
    bool setError(const QString &error);

    QList<TerminalPreset> m_presets{};
    TerminalSettings *m_settings;
    QPointer<TerminalPaletteModel> m_paletteModel{};
    QString m_error{};
};
}
