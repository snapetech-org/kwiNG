// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "LaunchSettings.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace Kwi
{
class TerminalPresets;

class PresetEditor final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Preset drafts are owned by their window or settings dialog.")
    Q_PROPERTY(QString selectedName READ selectedName NOTIFY changed)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed)
    Q_PROPERTY(QString command READ command WRITE setCommand NOTIFY changed)
    Q_PROPERTY(QString container READ container WRITE setContainer NOTIFY changed)
    Q_PROPERTY(bool inheritContainerContext READ inheritContainerContext WRITE setInheritContainerContext NOTIFY changed)
    Q_PROPERTY(int directoryMode READ directoryMode WRITE setDirectoryMode NOTIFY changed)
    Q_PROPERTY(QString directory READ directory WRITE setDirectory NOTIFY changed)
    Q_PROPERTY(QString colorScheme READ colorScheme WRITE setColorScheme NOTIFY changed)
    Q_PROPERTY(QString lightColorScheme READ lightColorScheme WRITE setLightColorScheme NOTIFY changed)
    Q_PROPERTY(QString darkColorScheme READ darkColorScheme WRITE setDarkColorScheme NOTIFY changed)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY changed)
    Q_PROPERTY(qreal fontPointSize READ fontPointSize WRITE setFontPointSize NOTIFY changed)
    Q_PROPERTY(qreal backgroundOpacity READ backgroundOpacity WRITE setBackgroundOpacity NOTIFY changed)
    Q_PROPERTY(QString cursorStyle READ cursorStyle WRITE setCursorStyle NOTIFY changed)
    Q_PROPERTY(int cursorBlinking READ cursorBlinking WRITE setCursorBlinking NOTIFY changed)
    Q_PROPERTY(int scrollbackLines READ scrollbackLines WRITE setScrollbackLines NOTIFY changed)
    Q_PROPERTY(int applicationTitleChanges READ applicationTitleChanges WRITE setApplicationTitleChanges NOTIFY changed)
    Q_PROPERTY(int titleReporting READ titleReporting WRITE setTitleReporting NOTIFY changed)
    Q_PROPERTY(int mouseReporting READ mouseReporting WRITE setMouseReporting NOTIFY changed)
    Q_PROPERTY(int mouseWheelReporting READ mouseWheelReporting WRITE setMouseWheelReporting NOTIFY changed)
    Q_PROPERTY(int mouseClickReporting READ mouseClickReporting WRITE setMouseClickReporting NOTIFY changed)
    Q_PROPERTY(int mouseAlternateScreenOnly READ mouseAlternateScreenOnly WRITE setMouseAlternateScreenOnly NOTIFY changed)
    Q_PROPERTY(int alternateScroll READ alternateScroll WRITE setAlternateScroll NOTIFY changed)
    Q_PROPERTY(int automaticAlternateScroll READ automaticAlternateScroll WRITE setAutomaticAlternateScroll NOTIFY changed)
    Q_PROPERTY(int restrictAlternateScrollToVertical READ restrictAlternateScrollToVertical WRITE setRestrictAlternateScrollToVertical NOTIFY changed)
    Q_PROPERTY(int disableAlternateScreenDragAutoscroll READ disableAlternateScreenDragAutoscroll WRITE setDisableAlternateScreenDragAutoscroll NOTIFY changed)
    Q_PROPERTY(int showScrollbar READ showScrollbar WRITE setShowScrollbar NOTIFY changed)
    Q_PROPERTY(int autoHideScrollbar READ autoHideScrollbar WRITE setAutoHideScrollbar NOTIFY changed)
    Q_PROPERTY(int visualBell READ visualBell WRITE setVisualBell NOTIFY changed)
    Q_PROPERTY(int boldFont READ boldFont WRITE setBoldFont NOTIFY changed)
    Q_PROPERTY(int boldBrightColors READ boldBrightColors WRITE setBoldBrightColors NOTIFY changed)
    Q_PROPERTY(int sixelScrollsRight READ sixelScrollsRight WRITE setSixelScrollsRight NOTIFY changed)
    Q_PROPERTY(int confirmMultilinePaste READ confirmMultilinePaste WRITE setConfirmMultilinePaste NOTIFY changed)
    Q_PROPERTY(int copyOnSelect READ copyOnSelect WRITE setCopyOnSelect NOTIFY changed)
    Q_PROPERTY(int requireCtrlForLinks READ requireCtrlForLinks WRITE setRequireCtrlForLinks NOTIFY changed)
    Q_PROPERTY(int allowBracketedPaste READ allowBracketedPaste WRITE setAllowBracketedPaste NOTIFY changed)
    Q_PROPERTY(int allowTerminalClipboardWrites READ allowTerminalClipboardWrites WRITE setAllowTerminalClipboardWrites NOTIFY changed)
    Q_PROPERTY(int allowTerminalClipboardReads READ allowTerminalClipboardReads WRITE setAllowTerminalClipboardReads NOTIFY changed)
    Q_PROPERTY(int allowTerminalPrimaryReads READ allowTerminalPrimaryReads WRITE setAllowTerminalPrimaryReads NOTIFY changed)
    Q_PROPERTY(int confirmControlCodePaste READ confirmControlCodePaste WRITE setConfirmControlCodePaste NOTIFY changed)
    Q_PROPERTY(int confirmLargePaste READ confirmLargePaste WRITE setConfirmLargePaste NOTIFY changed)
    Q_PROPERTY(QVariantList environmentEntries READ environmentEntries NOTIFY changed)
    Q_PROPERTY(bool canRemove READ canRemove NOTIFY changed)
    Q_PROPERTY(bool dirty READ isDirty NOTIFY changed)
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorChanged)

public:
    explicit PresetEditor(TerminalPresets *presets, QObject *parent = nullptr);

    [[nodiscard]] QString selectedName() const;
    [[nodiscard]] QString name() const;
    [[nodiscard]] QString command() const;
    [[nodiscard]] QString container() const;
    [[nodiscard]] bool inheritContainerContext() const;
    [[nodiscard]] int directoryMode() const;
    [[nodiscard]] QString directory() const;
    [[nodiscard]] QString colorScheme() const;
    [[nodiscard]] QString lightColorScheme() const;
    [[nodiscard]] QString darkColorScheme() const;
    [[nodiscard]] QString fontFamily() const;
    [[nodiscard]] qreal fontPointSize() const;
    [[nodiscard]] qreal backgroundOpacity() const;
    [[nodiscard]] QString cursorStyle() const;
    [[nodiscard]] int cursorBlinking() const;
    [[nodiscard]] int scrollbackLines() const;
    [[nodiscard]] int applicationTitleChanges() const;
    [[nodiscard]] int titleReporting() const;
    [[nodiscard]] int mouseReporting() const;
    [[nodiscard]] int mouseWheelReporting() const;
    [[nodiscard]] int mouseClickReporting() const;
    [[nodiscard]] int mouseAlternateScreenOnly() const;
    [[nodiscard]] int alternateScroll() const;
    [[nodiscard]] int automaticAlternateScroll() const;
    [[nodiscard]] int restrictAlternateScrollToVertical() const;
    [[nodiscard]] int disableAlternateScreenDragAutoscroll() const;
    [[nodiscard]] int showScrollbar() const;
    [[nodiscard]] int autoHideScrollbar() const;
    [[nodiscard]] int visualBell() const;
    [[nodiscard]] int boldFont() const;
    [[nodiscard]] int boldBrightColors() const;
    [[nodiscard]] int sixelScrollsRight() const;
    [[nodiscard]] int confirmMultilinePaste() const;
    [[nodiscard]] int copyOnSelect() const;
    [[nodiscard]] int requireCtrlForLinks() const;
    [[nodiscard]] int allowBracketedPaste() const;
    [[nodiscard]] int allowTerminalClipboardWrites() const;
    [[nodiscard]] int allowTerminalClipboardReads() const;
    [[nodiscard]] int allowTerminalPrimaryReads() const;
    [[nodiscard]] int confirmControlCodePaste() const;
    [[nodiscard]] int confirmLargePaste() const;
    [[nodiscard]] QVariantList environmentEntries() const;
    [[nodiscard]] bool canRemove() const;
    [[nodiscard]] bool isDirty() const;
    [[nodiscard]] QString errorString() const;

    void setName(const QString &newName);
    void setCommand(const QString &newCommand);
    void setContainer(const QString &newContainer);
    void setInheritContainerContext(bool inherit);
    void setDirectoryMode(int mode);
    void setDirectory(const QString &newDirectory);
    void setColorScheme(const QString &newColorScheme);
    void setLightColorScheme(const QString &newColorScheme);
    void setDarkColorScheme(const QString &newColorScheme);
    void setFontFamily(const QString &newFontFamily);
    void setFontPointSize(qreal newFontPointSize);
    void setBackgroundOpacity(qreal newBackgroundOpacity);
    void setApplicationTitleChanges(int value);
    void setTitleReporting(int value);
    void setMouseReporting(int value);
    void setMouseWheelReporting(int value);
    void setMouseClickReporting(int value);
    void setMouseAlternateScreenOnly(int value);
    void setAlternateScroll(int value);
    void setAutomaticAlternateScroll(int value);
    void setRestrictAlternateScrollToVertical(int value);
    void setDisableAlternateScreenDragAutoscroll(int value);
    void setShowScrollbar(int value);
    void setAutoHideScrollbar(int value);
    void setVisualBell(int value);
    void setBoldFont(int value);
    void setBoldBrightColors(int value);
    void setSixelScrollsRight(int value);
    void setConfirmMultilinePaste(int value);
    void setCopyOnSelect(int value);
    void setRequireCtrlForLinks(int value);
    void setAllowBracketedPaste(int value);
    void setAllowTerminalClipboardWrites(int value);
    void setAllowTerminalClipboardReads(int value);
    void setAllowTerminalPrimaryReads(int value);
    void setConfirmControlCodePaste(int value);
    void setConfirmLargePaste(int value);
    void setCursorStyle(const QString &newCursorStyle);
    void setCursorBlinking(int newCursorBlinking);
    void setScrollbackLines(int newScrollbackLines);
    Q_INVOKABLE void setDirectoryUrl(const QUrl &url);

    [[nodiscard]] Q_INVOKABLE QString environmentVariableError(int index, const QString &variableName, const QString &value) const;
    Q_INVOKABLE bool setEnvironmentVariable(int index, const QString &variableName, const QString &value);
    Q_INVOKABLE void removeEnvironmentVariable(int index);

    Q_INVOKABLE bool load(const QString &presetName);
    Q_INVOKABLE void newCopy();
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool removeCurrent();
    Q_INVOKABLE void discard();

Q_SIGNALS:
    void changed();
    void errorChanged();

private:
    void beginEdit();
    [[nodiscard]] bool isBuiltin() const;
    [[nodiscard]] QString uniqueName(const QString &base) const;
    bool setError(const QString &error);
    void setInteractionPolicy(int &field, int value);
    void loadValues(const QString &presetName);

    TerminalPresets *m_presets;
    QString m_selectedId{};
    QString m_loadedId{};
    QString m_selectedName{};

    QString m_name{};
    QString m_command{};
    QString m_savedCommand{};
    QString m_container{};
    QString m_savedContainer{};
    bool m_inheritContainerContext{false};
    bool m_savedInheritContainerContext{false};
    int m_directoryMode{int(LaunchSettings::DirectoryMode::Current)};
    int m_savedDirectoryMode{int(LaunchSettings::DirectoryMode::Current)};
    QString m_directory{};
    QString m_savedDirectory{};
    QString m_colorScheme{};
    QString m_savedColorScheme{};
    QString m_lightColorScheme{};
    QString m_savedLightColorScheme{};
    QString m_darkColorScheme{};
    QString m_savedDarkColorScheme{};
    QString m_fontFamily{};
    QString m_savedFontFamily{};
    qreal m_fontPointSize{};
    qreal m_savedFontPointSize{};
    qreal m_backgroundOpacity{-1};
    qreal m_savedBackgroundOpacity{-1};
    QString m_cursorStyle{};
    QString m_savedCursorStyle{};
    int m_cursorBlinking{-1};
    int m_savedCursorBlinking{-1};
    int m_scrollbackLines{-2};
    int m_savedScrollbackLines{-2};
    int m_applicationTitleChanges{-1};
    int m_savedApplicationTitleChanges{-1};
    int m_titleReporting{-1};
    int m_savedTitleReporting{-1};
    int m_mouseReporting{-1};
    int m_savedMouseReporting{-1};
    int m_mouseWheelReporting{-1};
    int m_savedMouseWheelReporting{-1};
    int m_mouseClickReporting{-1};
    int m_savedMouseClickReporting{-1};
    int m_mouseAlternateScreenOnly{-1};
    int m_savedMouseAlternateScreenOnly{-1};
    int m_alternateScroll{-1};
    int m_savedAlternateScroll{-1};
    int m_automaticAlternateScroll{-1};
    int m_savedAutomaticAlternateScroll{-1};
    int m_restrictAlternateScrollToVertical{-1};
    int m_savedRestrictAlternateScrollToVertical{-1};
    int m_disableAlternateScreenDragAutoscroll{-1};
    int m_savedDisableAlternateScreenDragAutoscroll{-1};
    int m_showScrollbar{-1};
    int m_savedShowScrollbar{-1};
    int m_autoHideScrollbar{-1};
    int m_savedAutoHideScrollbar{-1};
    int m_visualBell{-1};
    int m_savedVisualBell{-1};
    int m_boldFont{-1};
    int m_savedBoldFont{-1};
    int m_boldBrightColors{-1};
    int m_savedBoldBrightColors{-1};
    int m_sixelScrollsRight{-1};
    int m_savedSixelScrollsRight{-1};
    int m_confirmMultilinePaste{-1};
    int m_savedConfirmMultilinePaste{-1};
    int m_copyOnSelect{-1};
    int m_savedCopyOnSelect{-1};
    int m_requireCtrlForLinks{-1};
    int m_savedRequireCtrlForLinks{-1};
    int m_allowBracketedPaste{-1};
    int m_savedAllowBracketedPaste{-1};
    int m_allowTerminalClipboardWrites{-1};
    int m_savedAllowTerminalClipboardWrites{-1};
    int m_allowTerminalClipboardReads{-1};
    int m_savedAllowTerminalClipboardReads{-1};
    int m_allowTerminalPrimaryReads{-1};
    int m_savedAllowTerminalPrimaryReads{-1};
    int m_confirmControlCodePaste{-1};
    int m_savedConfirmControlCodePaste{-1};
    int m_confirmLargePaste{-1};
    int m_savedConfirmLargePaste{-1};
    QStringList m_environment{};
    QStringList m_savedEnvironment{};

    QString m_error{};
    bool m_saving{false};
};
}
