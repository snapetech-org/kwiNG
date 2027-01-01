// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "TerminalPreferences.h"

#include <KConfigWatcher>
#include <QFont>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

class QEvent;

namespace Kwi
{

class TerminalSettings : public TerminalPreferences
{
    Q_OBJECT
    QML_NAMED_ELEMENT(AppSettings)
    QML_UNCREATABLE("Settings are shared by the application.")
    Q_PROPERTY(bool useSystemFont READ useSystemFont WRITE setUseSystemFont NOTIFY useSystemFontChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontFamilyChanged)
    Q_PROPERTY(qreal fontPointSize READ fontPointSize WRITE setFontPointSize NOTIFY fontPointSizeChanged)
    Q_PROPERTY(bool followsSystemFontSize READ followsSystemFontSize NOTIFY fontPointSizeChanged)
    Q_PROPERTY(bool fontSizeLocked READ fontSizeLocked NOTIFY useSystemFontChanged)
    Q_PROPERTY(QFont terminalFont READ terminalFont NOTIFY terminalFontChanged)
    Q_PROPERTY(QString colorScheme READ colorScheme WRITE setColorScheme NOTIFY colorSchemeChanged)
    Q_PROPERTY(QString lightColorScheme READ lightColorScheme WRITE setLightColorScheme NOTIFY lightColorSchemeChanged)
    Q_PROPERTY(QString darkColorScheme READ darkColorScheme WRITE setDarkColorScheme NOTIFY darkColorSchemeChanged)
    Q_PROPERTY(QString activeColorScheme READ activeColorScheme NOTIFY activeColorSchemeChanged)
    Q_PROPERTY(QString previewColorScheme READ previewColorScheme WRITE setPreviewColorScheme NOTIFY activeColorSchemeChanged)
    Q_PROPERTY(bool canApplyColorSchemePreview READ canApplyColorSchemePreview NOTIFY activeColorSchemeChanged)
    Q_PROPERTY(QStringList recentColorSchemes READ recentColorSchemes NOTIFY recentColorSchemesChanged)
    Q_PROPERTY(qreal backgroundOpacity READ backgroundOpacity WRITE setBackgroundOpacity NOTIFY backgroundOpacityChanged)
    Q_PROPERTY(int inactivePaneDim READ inactivePaneDim WRITE setInactivePaneDim NOTIFY inactivePaneDimChanged)
    Q_PROPERTY(int scrollbackLines READ scrollbackLines WRITE setScrollbackLines NOTIFY scrollbackLinesChanged)
    Q_PROPERTY(bool sixelScrollsRight READ sixelScrollsRight WRITE setSixelScrollsRight NOTIFY sixelScrollsRightChanged)
    Q_PROPERTY(QString titleFormat READ titleFormat WRITE setTitleFormat NOTIFY titleFormatChanged)
    Q_PROPERTY(QString remoteTitleFormat READ remoteTitleFormat WRITE setRemoteTitleFormat NOTIFY remoteTitleFormatChanged)
    Q_PROPERTY(QString cursorStyle READ cursorStyle WRITE setCursorStyle NOTIFY cursorStyleChanged)
    Q_PROPERTY(QStringList fixedWidthFonts READ fixedWidthFonts NOTIFY fixedWidthFontsChanged)
    Q_PROPERTY(QStringList palettePins READ palettePins NOTIFY palettePinsChanged)
    Q_PROPERTY(bool saveFailed READ saveFailed NOTIFY saveFailedChanged)
    Q_PROPERTY(bool canResetAppearance READ canResetAppearance NOTIFY defaultsStateChanged)
    Q_PROPERTY(bool canResetTerminal READ canResetTerminal NOTIFY defaultsStateChanged)
    Q_PROPERTY(bool canResetBehavior READ canResetBehavior NOTIFY defaultsStateChanged)
    Q_PROPERTY(QStringList clipboardHistory READ clipboardHistory NOTIFY clipboardHistoryChanged)
    Q_PROPERTY(QStringList commandHistory READ commandHistory NOTIFY commandHistoryChanged)
    Q_PROPERTY(QVariantList commandHistoryEntries READ commandHistoryEntries NOTIFY commandHistoryChanged)
    Q_PROPERTY(QStringList groupInputCommandHistory READ groupInputCommandHistory NOTIFY groupInputCommandHistoryChanged)
    Q_PROPERTY(QVariantList savedInputRecipientSets READ savedInputRecipientSets NOTIFY savedInputRecipientSetsChanged)

public:
    explicit TerminalSettings(QObject *parent = nullptr);

    [[nodiscard]] QString fontFamily() const;
    [[nodiscard]] qreal fontPointSize() const;
    [[nodiscard]] bool followsSystemFontSize() const;
    [[nodiscard]] bool fontSizeLocked() const;
    [[nodiscard]] QFont terminalFont() const;
    [[nodiscard]] QString activeColorScheme() const;
    [[nodiscard]] QString previewColorScheme() const { return m_previewColorScheme; }
    [[nodiscard]] bool canApplyColorSchemePreview() const;
    [[nodiscard]] QStringList recentColorSchemes() const { return m_recentColorSchemes; }
    [[nodiscard]] Q_INVOKABLE QString resolveColorScheme(const QString &light, const QString &dark, const QString &fallback) const;
    [[nodiscard]] qreal backgroundOpacity() const;
    [[nodiscard]] int inactivePaneDim() const;
    [[nodiscard]] int scrollbackLines() const;
    [[nodiscard]] bool sixelScrollsRight() const;
    [[nodiscard]] QString titleFormat() const;
    [[nodiscard]] QString remoteTitleFormat() const;
    [[nodiscard]] QString cursorStyle() const;
    [[nodiscard]] QStringList fixedWidthFonts() const;
    [[nodiscard]] bool canResetAppearance() const;
    [[nodiscard]] bool canResetTerminal() const;
    [[nodiscard]] bool canResetBehavior() const;
    [[nodiscard]] bool desktopNotificationEnabled(const QString &event) const;

    void setUseSystemFont(bool value);
    void setFontFamily(const QString &value);
    void setFontPointSize(qreal value);
    void setColorScheme(const QString &value);
    void setLightColorScheme(const QString &value);
    void setDarkColorScheme(const QString &value);
    void setPreviewColorScheme(const QString &value);
    void setBackgroundOpacity(qreal value);
    void setInactivePaneDim(int value);
    void setTitleFormat(const QString &value);
    void setRemoteTitleFormat(const QString &value);
    void setCursorStyle(const QString &value);
    // -1 removes the line limit. Other negative values disable history.
    void setScrollbackLines(int value);
    void setSixelScrollsRight(bool enabled);

    [[nodiscard]] bool saveFailed() const { return m_saveFailed; }
    Q_INVOKABLE bool saveChanges();
    Q_INVOKABLE bool saveFontSize(qreal points);
    Q_INVOKABLE bool saveWindowGrid(int columns, int rows);
    Q_INVOKABLE void resetAppearanceDefaults();
    Q_INVOKABLE void resetTerminalDefaults();
    Q_INVOKABLE void resetBehaviorDefaults();
    [[nodiscard]] QStringList palettePins() const { return m_palettePins; }
    [[nodiscard]] QStringList clipboardHistory() const { return m_clipboardHistory; }
    Q_INVOKABLE void rememberClipboardHistory(const QString &text);
    Q_INVOKABLE void clearClipboardHistory();
    [[nodiscard]] QStringList commandHistory() const;
    [[nodiscard]] QVariantList commandHistoryEntries() const;
    Q_INVOKABLE void rememberCommandHistory(const QString &text, const QString &directory = {},
        const QString &sshUser = {}, const QString &sshHost = {}, const QString &remoteDirectory = {});
    Q_INVOKABLE void clearCommandHistory();
    [[nodiscard]] QStringList groupInputCommandHistory() const { return m_groupInputCommandHistory; }
    Q_INVOKABLE bool rememberGroupInputCommandHistory(const QString &command);
    Q_INVOKABLE bool clearGroupInputCommandHistory();
    [[nodiscard]] QVariantList savedInputRecipientSets() const;
    Q_INVOKABLE bool saveInputRecipientSet(const QString &name, const QStringList &targetKeys);
    Q_INVOKABLE bool removeInputRecipientSet(const QString &name);
    Q_INVOKABLE bool setPalettePinned(const QString &actionId, bool pinned);
    Q_INVOKABLE bool clearPalettePins();
    Q_INVOKABLE bool applyColorSchemePreview();
    Q_INVOKABLE bool rememberColorScheme(const QString &id);

    [[nodiscard]] Q_INVOKABLE QString titleFormatError(const QString &value) const;
    [[nodiscard]] Q_INVOKABLE bool validFontOptions(const QString &options) const;
    [[nodiscard]] Q_INVOKABLE QString quickSelectPatternsError(const QString &patterns) const;
    [[nodiscard]] Q_INVOKABLE QString quickSelectMatcherError(const QString &commandLine) const;
    [[nodiscard]] Q_INVOKABLE QString quickSelectAlphabetError(const QString &alphabet) const;
    [[nodiscard]] Q_INVOKABLE QString quickSelectUrlTemplateError(const QString &urlTemplate) const;
    [[nodiscard]] Q_INVOKABLE QString quickSelectActionsError(const QString &actions) const;
    [[nodiscard]] Q_INVOKABLE QVariantList parseQuickSelectActions(const QString &actions) const;
    [[nodiscard]] Q_INVOKABLE QString previewTitleFormat(const QString &value, bool remote = false) const;

Q_SIGNALS:
    void terminalFontChanged();
    void activeColorSchemeChanged();
    void fixedWidthFontsChanged();
    void defaultsStateChanged();
    void saveFailedChanged();
    void palettePinsChanged();
    void clipboardHistoryChanged();
    void commandHistoryChanged();
    void groupInputCommandHistoryChanged();
    void savedInputRecipientSetsChanged();
    void recentColorSchemesChanged();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void usrRead() override;

private:
    struct CommandHistoryRecord {
        QString command, directory, remoteDirectory, sshUser, sshHost;
    };
    void invalidateFixedWidthFonts();
    void readPalettePins();
    void readRecentColorSchemes();
    void readClipboardHistoryFromDisk();
    void writeClipboardHistoryToDisk();
    void eraseClipboardHistoryFromDisk();
    void readCommandHistoryFromDisk(bool includeMemory = false);
    void writeCommandHistoryToDisk();
    void eraseCommandHistoryFromDisk();
    void readGroupInputCommandHistoryFromDisk();
    void readSavedInputRecipientSetsFromDisk();
    bool writePalettePins(const QStringList &pins);
    [[nodiscard]] bool canResetGroup(const QString &name) const;
    void resetGroupDefaults(const QString &name);

    bool m_saveFailed{false};
    QStringList m_palettePins;
    QStringList m_clipboardHistory;
    QList<CommandHistoryRecord> m_commandHistoryEntries;
    QStringList m_groupInputCommandHistory;
    struct SavedInputRecipientSet {
        QString name;
        QStringList targetKeys;
    };
    QList<SavedInputRecipientSet> m_savedInputRecipientSets;
    QStringList m_recentColorSchemes;
    QString m_previewColorScheme;
    KConfigWatcher::Ptr m_watcher{};
    mutable QStringList m_fixedWidthFonts{};
};

}
