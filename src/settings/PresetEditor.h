// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "LaunchSettings.h"
#include "TerminalPresets.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace Kwi
{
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
    Q_PROPERTY(QString unfocusedColorScheme READ unfocusedColorScheme WRITE setUnfocusedColorScheme NOTIFY changed)
    Q_PROPERTY(QString unfocusedLightColorScheme READ unfocusedLightColorScheme WRITE setUnfocusedLightColorScheme NOTIFY changed)
    Q_PROPERTY(QString unfocusedDarkColorScheme READ unfocusedDarkColorScheme WRITE setUnfocusedDarkColorScheme NOTIFY changed)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY changed)
    Q_PROPERTY(qreal fontPointSize READ fontPointSize WRITE setFontPointSize NOTIFY changed)
    Q_PROPERTY(int fontWeight READ fontWeight WRITE setFontWeight NOTIFY changed)
    Q_PROPERTY(QVariantMap fontFeatures READ fontFeatures WRITE setFontFeatures NOTIFY changed)
    Q_PROPERTY(QVariantMap fontAxes READ fontAxes WRITE setFontAxes NOTIFY changed)
    Q_PROPERTY(qreal backgroundOpacity READ backgroundOpacity WRITE setBackgroundOpacity NOTIFY changed)
    Q_PROPERTY(qreal unfocusedBackgroundOpacity READ unfocusedBackgroundOpacity WRITE setUnfocusedBackgroundOpacity NOTIFY changed)
    Q_PROPERTY(QString padding READ padding WRITE setPadding NOTIFY changed)
    Q_PROPERTY(QString scrollbarState READ scrollbarState WRITE setScrollbarState NOTIFY changed)
    Q_PROPERTY(QString backgroundImageSource READ backgroundImageSource WRITE setBackgroundImageSource NOTIFY changed)
    Q_PROPERTY(qreal backgroundImageOpacity READ backgroundImageOpacity WRITE setBackgroundImageOpacity NOTIFY changed)
    Q_PROPERTY(QString backgroundImageStretchMode READ backgroundImageStretchMode WRITE setBackgroundImageStretchMode NOTIFY changed)
    Q_PROPERTY(QString backgroundImageAlignment READ backgroundImageAlignment WRITE setBackgroundImageAlignment NOTIFY changed)
    Q_PROPERTY(QString intenseTextStyle READ intenseTextStyle WRITE setIntenseTextStyle NOTIFY changed)
    Q_PROPERTY(QString cursorShape READ cursorShape WRITE setCursorShape NOTIFY changed)
    Q_PROPERTY(int cursorHeight READ cursorHeight WRITE setCursorHeight NOTIFY changed)
    Q_PROPERTY(QString unfocusedCursorShape READ unfocusedCursorShape WRITE setUnfocusedCursorShape NOTIFY changed)
    Q_PROPERTY(int unfocusedCursorHeight READ unfocusedCursorHeight WRITE setUnfocusedCursorHeight NOTIFY changed)
    Q_PROPERTY(QString tabColor READ tabColor WRITE setTabColor NOTIFY changed)
    Q_PROPERTY(QString tabTitle READ tabTitle WRITE setTabTitle NOTIFY changed)
    Q_PROPERTY(bool suppressApplicationTitle READ suppressApplicationTitle WRITE setSuppressApplicationTitle NOTIFY changed)
    Q_PROPERTY(bool hidden READ hidden WRITE setHidden NOTIFY changed)
    Q_PROPERTY(QString icon READ icon WRITE setIcon NOTIFY changed)
    Q_PROPERTY(int useAcrylic READ useAcrylic WRITE setUseAcrylic NOTIFY changed)
    Q_PROPERTY(int unfocusedUseAcrylic READ unfocusedUseAcrylic WRITE setUnfocusedUseAcrylic NOTIFY changed)
    Q_PROPERTY(int retroTerminalEffect READ retroTerminalEffect WRITE setRetroTerminalEffect NOTIFY changed)
    Q_PROPERTY(int unfocusedRetroTerminalEffect READ unfocusedRetroTerminalEffect WRITE setUnfocusedRetroTerminalEffect NOTIFY changed)
    Q_PROPERTY(bool unfocusedBackgroundImageOverride READ unfocusedBackgroundImageOverride WRITE setUnfocusedBackgroundImageOverride NOTIFY changed)
    Q_PROPERTY(QString unfocusedBackgroundImageSource READ unfocusedBackgroundImageSource WRITE setUnfocusedBackgroundImageSource NOTIFY changed)
    Q_PROPERTY(qreal unfocusedBackgroundImageOpacity READ unfocusedBackgroundImageOpacity WRITE setUnfocusedBackgroundImageOpacity NOTIFY changed)
    Q_PROPERTY(QString unfocusedBackgroundImageStretchMode READ unfocusedBackgroundImageStretchMode WRITE setUnfocusedBackgroundImageStretchMode NOTIFY changed)
    Q_PROPERTY(QString unfocusedBackgroundImageAlignment READ unfocusedBackgroundImageAlignment WRITE setUnfocusedBackgroundImageAlignment NOTIFY changed)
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
    [[nodiscard]] QString unfocusedColorScheme() const;
    [[nodiscard]] QString unfocusedLightColorScheme() const;
    [[nodiscard]] QString unfocusedDarkColorScheme() const;
    [[nodiscard]] QString fontFamily() const;
    [[nodiscard]] qreal fontPointSize() const;
    [[nodiscard]] int fontWeight() const;
    [[nodiscard]] QVariantMap fontFeatures() const;
    [[nodiscard]] QVariantMap fontAxes() const;
    [[nodiscard]] qreal backgroundOpacity() const;
    [[nodiscard]] qreal unfocusedBackgroundOpacity() const;
    [[nodiscard]] QString padding() const;
    [[nodiscard]] QString scrollbarState() const;
    [[nodiscard]] QString backgroundImageSource() const;
    [[nodiscard]] qreal backgroundImageOpacity() const;
    [[nodiscard]] QString backgroundImageStretchMode() const;
    [[nodiscard]] QString backgroundImageAlignment() const;
    [[nodiscard]] QString intenseTextStyle() const;
    [[nodiscard]] QString cursorShape() const;
    [[nodiscard]] int cursorHeight() const;
    [[nodiscard]] QString unfocusedCursorShape() const;
    [[nodiscard]] int unfocusedCursorHeight() const;
    [[nodiscard]] QString tabColor() const;
    [[nodiscard]] QString tabTitle() const;
    [[nodiscard]] bool suppressApplicationTitle() const;
    [[nodiscard]] bool hidden() const;
    [[nodiscard]] QString icon() const;
    [[nodiscard]] int useAcrylic() const;
    [[nodiscard]] int unfocusedUseAcrylic() const;
    [[nodiscard]] int retroTerminalEffect() const;
    [[nodiscard]] int unfocusedRetroTerminalEffect() const;
    [[nodiscard]] bool unfocusedBackgroundImageOverride() const;
    [[nodiscard]] QString unfocusedBackgroundImageSource() const;
    [[nodiscard]] qreal unfocusedBackgroundImageOpacity() const;
    [[nodiscard]] QString unfocusedBackgroundImageStretchMode() const;
    [[nodiscard]] QString unfocusedBackgroundImageAlignment() const;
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
    void setUnfocusedColorScheme(const QString &newColorScheme);
    void setUnfocusedLightColorScheme(const QString &newColorScheme);
    void setUnfocusedDarkColorScheme(const QString &newColorScheme);
    void setFontFamily(const QString &newFontFamily);
    void setFontPointSize(qreal newFontPointSize);
    void setFontWeight(int newFontWeight);
    void setFontFeatures(const QVariantMap &newFontFeatures);
    void setFontAxes(const QVariantMap &newFontAxes);
    void setBackgroundOpacity(qreal newBackgroundOpacity);
    void setUnfocusedBackgroundOpacity(qreal newBackgroundOpacity);
    void setPadding(const QString &padding);
    void setScrollbarState(const QString &state);
    void setBackgroundImageSource(const QString &source);
    void setBackgroundImageOpacity(qreal opacity);
    void setBackgroundImageStretchMode(const QString &mode);
    void setBackgroundImageAlignment(const QString &alignment);
    void setIntenseTextStyle(const QString &style);
    void setCursorShape(const QString &shape);
    void setCursorHeight(int height);
    void setUnfocusedCursorShape(const QString &shape);
    void setUnfocusedCursorHeight(int height);
    void setTabColor(const QString &color);
    void setTabTitle(const QString &title);
    void setSuppressApplicationTitle(bool suppress);
    void setHidden(bool hidden);
    void setIcon(const QString &icon);
    void setUseAcrylic(int value);
    void setUnfocusedUseAcrylic(int value);
    void setRetroTerminalEffect(int value);
    void setUnfocusedRetroTerminalEffect(int value);
    void setUnfocusedBackgroundImageOverride(bool enabled);
    void setUnfocusedBackgroundImageSource(const QString &source);
    void setUnfocusedBackgroundImageOpacity(qreal opacity);
    void setUnfocusedBackgroundImageStretchMode(const QString &mode);
    void setUnfocusedBackgroundImageAlignment(const QString &alignment);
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
    QString m_unfocusedColorScheme{};
    QString m_savedUnfocusedColorScheme{};
    QString m_unfocusedLightColorScheme{};
    QString m_savedUnfocusedLightColorScheme{};
    QString m_unfocusedDarkColorScheme{};
    QString m_savedUnfocusedDarkColorScheme{};
    QString m_fontFamily{};
    QString m_savedFontFamily{};
    qreal m_fontPointSize{};
    qreal m_savedFontPointSize{};
    int m_fontWeight{};
    int m_savedFontWeight{};
    QVariantMap m_fontFeatures{};
    QVariantMap m_savedFontFeatures{};
    QVariantMap m_fontAxes{};
    QVariantMap m_savedFontAxes{};
    qreal m_backgroundOpacity{-1};
    qreal m_savedBackgroundOpacity{-1};
    qreal m_unfocusedBackgroundOpacity{-1};
    qreal m_savedUnfocusedBackgroundOpacity{-1};
    QString m_padding{};
    QString m_savedPadding{};
    QString m_scrollbarState{};
    QString m_savedScrollbarState{};
    TerminalBackgroundImage m_backgroundImage{};
    TerminalBackgroundImage m_savedBackgroundImage{};
    QString m_intenseTextStyle{};
    QString m_savedIntenseTextStyle{};
    QString m_cursorShape{};
    QString m_savedCursorShape{};
    int m_cursorHeight{};
    int m_savedCursorHeight{};
    QString m_unfocusedCursorShape{};
    QString m_savedUnfocusedCursorShape{};
    int m_unfocusedCursorHeight{};
    int m_savedUnfocusedCursorHeight{};
    QString m_tabColor{};
    QString m_savedTabColor{};
    QString m_tabTitle{};
    QString m_savedTabTitle{};
    bool m_suppressApplicationTitle{false};
    bool m_savedSuppressApplicationTitle{false};
    bool m_hidden{false};
    bool m_savedHidden{false};
    QString m_icon{};
    QString m_savedIcon{};
    int m_useAcrylic{-1};
    int m_savedUseAcrylic{-1};
    int m_unfocusedUseAcrylic{-1};
    int m_savedUnfocusedUseAcrylic{-1};
    int m_retroTerminalEffect{-1};
    int m_savedRetroTerminalEffect{-1};
    int m_unfocusedRetroTerminalEffect{-1};
    int m_savedUnfocusedRetroTerminalEffect{-1};
    bool m_unfocusedBackgroundImageOverride{false};
    bool m_savedUnfocusedBackgroundImageOverride{false};
    TerminalBackgroundImage m_unfocusedBackgroundImage{};
    TerminalBackgroundImage m_savedUnfocusedBackgroundImage{};
    QStringList m_environment{};
    QStringList m_savedEnvironment{};

    QString m_error{};
    bool m_saving{false};
};
}
