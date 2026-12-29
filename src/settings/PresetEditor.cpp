// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "PresetEditor.h"
#include "TerminalPresets.h"

#include <KLocalizedString>
#include <KShell>
#include <QVariantMap>
#include <cmath>

namespace Kwi
{
PresetEditor::PresetEditor(TerminalPresets *presets, QObject *parent)
    : QObject{parent}
    , m_presets{presets}
{
    Q_ASSERT(presets);
    loadValues(presets->defaultPresetName());

    connect(presets, &TerminalPresets::changed, this, [this] {
        if (!m_saving && !isDirty()) {
            const auto selected = m_presets->presetById(m_selectedId);
            loadValues(selected ? selected->name : m_presets->defaultPresetName());
        }
    });
}

QString PresetEditor::selectedName() const
{
    return m_selectedName;
}

QString PresetEditor::name() const
{
    return m_name;
}

QString PresetEditor::command() const
{
    return m_command;
}

QString PresetEditor::container() const
{
    return m_container;
}

bool PresetEditor::inheritContainerContext() const
{
    return m_inheritContainerContext;
}

int PresetEditor::directoryMode() const
{
    return m_directoryMode;
}

QString PresetEditor::directory() const
{
    return m_directory;
}

QString PresetEditor::colorScheme() const
{
    return m_colorScheme;
}

QString PresetEditor::lightColorScheme() const
{
    return m_lightColorScheme;
}

QString PresetEditor::darkColorScheme() const
{
    return m_darkColorScheme;
}

QString PresetEditor::unfocusedColorScheme() const
{
    return m_unfocusedColorScheme;
}

QString PresetEditor::unfocusedLightColorScheme() const
{
    return m_unfocusedLightColorScheme;
}

QString PresetEditor::unfocusedDarkColorScheme() const
{
    return m_unfocusedDarkColorScheme;
}

QString PresetEditor::fontFamily() const
{
    return m_fontFamily;
}

qreal PresetEditor::fontPointSize() const
{
    return m_fontPointSize;
}

int PresetEditor::fontWeight() const { return m_fontWeight; }

QVariantMap PresetEditor::fontFeatures() const { return m_fontFeatures; }

QVariantMap PresetEditor::fontAxes() const { return m_fontAxes; }

qreal PresetEditor::backgroundOpacity() const
{
    return m_backgroundOpacity;
}

qreal PresetEditor::unfocusedBackgroundOpacity() const { return m_unfocusedBackgroundOpacity; }

QString PresetEditor::padding() const { return m_padding; }

QString PresetEditor::scrollbarState() const { return m_scrollbarState; }

QString PresetEditor::backgroundImageSource() const { return m_backgroundImage.source; }

qreal PresetEditor::backgroundImageOpacity() const { return m_backgroundImage.opacity; }

QString PresetEditor::backgroundImageStretchMode() const { return m_backgroundImage.stretchMode; }

QString PresetEditor::backgroundImageAlignment() const { return m_backgroundImage.alignment; }

QString PresetEditor::intenseTextStyle() const { return m_intenseTextStyle; }

QString PresetEditor::cursorShape() const { return m_cursorShape; }

int PresetEditor::cursorHeight() const { return m_cursorHeight; }

QString PresetEditor::unfocusedCursorShape() const { return m_unfocusedCursorShape; }

int PresetEditor::unfocusedCursorHeight() const { return m_unfocusedCursorHeight; }

QString PresetEditor::tabColor() const { return m_tabColor; }

QString PresetEditor::tabTitle() const { return m_tabTitle; }

bool PresetEditor::suppressApplicationTitle() const { return m_suppressApplicationTitle; }

bool PresetEditor::hidden() const { return m_hidden; }

QString PresetEditor::icon() const { return m_icon; }

int PresetEditor::useAcrylic() const { return m_useAcrylic; }

int PresetEditor::unfocusedUseAcrylic() const { return m_unfocusedUseAcrylic; }

int PresetEditor::retroTerminalEffect() const { return m_retroTerminalEffect; }

int PresetEditor::unfocusedRetroTerminalEffect() const { return m_unfocusedRetroTerminalEffect; }

bool PresetEditor::unfocusedBackgroundImageOverride() const { return m_unfocusedBackgroundImageOverride; }

QString PresetEditor::unfocusedBackgroundImageSource() const { return m_unfocusedBackgroundImage.source; }

qreal PresetEditor::unfocusedBackgroundImageOpacity() const { return m_unfocusedBackgroundImage.opacity; }

QString PresetEditor::unfocusedBackgroundImageStretchMode() const { return m_unfocusedBackgroundImage.stretchMode; }

QString PresetEditor::unfocusedBackgroundImageAlignment() const { return m_unfocusedBackgroundImage.alignment; }

QVariantList PresetEditor::environmentEntries() const
{
    QVariantList entries{};

    for (const QString &line : m_environment) {
        const qsizetype separator{line.indexOf(QLatin1Char('='))};
        entries.append(QVariantMap{{QStringLiteral("name"), line.left(separator)}, {QStringLiteral("value"), line.mid(separator + 1)}});
    }

    return entries;
}

QString PresetEditor::errorString() const
{
    return m_error;
}

bool PresetEditor::canRemove() const
{
    const auto preset = m_presets->presetById(m_selectedId);

    return preset && preset->editable;
}

bool PresetEditor::isBuiltin() const
{
    return m_selectedName == TerminalPresets::builtinPresetName();
}

bool PresetEditor::isDirty() const
{
    return m_selectedId.isEmpty() || m_name != m_selectedName || m_command != m_savedCommand || m_container != m_savedContainer
        || m_inheritContainerContext != m_savedInheritContainerContext || m_directoryMode != m_savedDirectoryMode || m_directory != m_savedDirectory
        || m_environment != m_savedEnvironment || m_colorScheme != m_savedColorScheme || m_lightColorScheme != m_savedLightColorScheme
        || m_darkColorScheme != m_savedDarkColorScheme || m_unfocusedColorScheme != m_savedUnfocusedColorScheme
        || m_unfocusedLightColorScheme != m_savedUnfocusedLightColorScheme || m_unfocusedDarkColorScheme != m_savedUnfocusedDarkColorScheme
        || m_fontFamily != m_savedFontFamily || !qFuzzyCompare(m_fontPointSize + 1, m_savedFontPointSize + 1)
        || m_fontWeight != m_savedFontWeight || m_fontFeatures != m_savedFontFeatures || m_fontAxes != m_savedFontAxes
        || !qFuzzyCompare(m_backgroundOpacity + 2, m_savedBackgroundOpacity + 2)
        || !qFuzzyCompare(m_unfocusedBackgroundOpacity + 2, m_savedUnfocusedBackgroundOpacity + 2)
        || m_padding != m_savedPadding || m_scrollbarState != m_savedScrollbarState || m_backgroundImage != m_savedBackgroundImage
        || m_intenseTextStyle != m_savedIntenseTextStyle
        || m_cursorShape != m_savedCursorShape || m_cursorHeight != m_savedCursorHeight
        || m_unfocusedCursorShape != m_savedUnfocusedCursorShape || m_unfocusedCursorHeight != m_savedUnfocusedCursorHeight
        || m_tabColor != m_savedTabColor
        || m_tabTitle != m_savedTabTitle || m_suppressApplicationTitle != m_savedSuppressApplicationTitle || m_hidden != m_savedHidden
        || m_icon != m_savedIcon || m_useAcrylic != m_savedUseAcrylic || m_unfocusedUseAcrylic != m_savedUnfocusedUseAcrylic
        || m_retroTerminalEffect != m_savedRetroTerminalEffect || m_unfocusedRetroTerminalEffect != m_savedUnfocusedRetroTerminalEffect
        || m_unfocusedBackgroundImageOverride != m_savedUnfocusedBackgroundImageOverride
        || m_unfocusedBackgroundImage != m_savedUnfocusedBackgroundImage;
}

bool PresetEditor::setError(const QString &error)
{
    if (m_error != error) {
        m_error = error;

        Q_EMIT errorChanged();
    }

    return false;
}

void PresetEditor::setName(const QString &newName)
{
    if (m_name != newName) {
        m_name = newName;

        Q_EMIT changed();
    }
}

void PresetEditor::setCommand(const QString &newCommand)
{
    if (m_command != newCommand) {
        m_command = newCommand;

        Q_EMIT changed();
    }
}

void PresetEditor::setContainer(const QString &newContainer)
{
    if (m_container != newContainer) {
        m_container = newContainer;

        Q_EMIT changed();
    }
}

void PresetEditor::setInheritContainerContext(bool inherit)
{
    if (m_inheritContainerContext != inherit) {
        m_inheritContainerContext = inherit;

        Q_EMIT changed();
    }
}

void PresetEditor::setDirectoryMode(int mode)
{
    if (mode >= int(LaunchSettings::DirectoryMode::Current) && mode <= int(LaunchSettings::DirectoryMode::Custom) && m_directoryMode != mode) {
        m_directoryMode = mode;

        Q_EMIT changed();
    }
}

void PresetEditor::setDirectory(const QString &newDirectory)
{
    if (m_directory != newDirectory) {
        m_directory = newDirectory;

        Q_EMIT changed();
    }
}

void PresetEditor::setColorScheme(const QString &newColorScheme)
{
    if (m_colorScheme != newColorScheme) {
        m_colorScheme = newColorScheme;
        Q_EMIT changed();
    }
}

void PresetEditor::setLightColorScheme(const QString &newColorScheme)
{
    if (m_lightColorScheme != newColorScheme) {
        m_lightColorScheme = newColorScheme;
        Q_EMIT changed();
    }
}

void PresetEditor::setDarkColorScheme(const QString &newColorScheme)
{
    if (m_darkColorScheme != newColorScheme) {
        m_darkColorScheme = newColorScheme;
        Q_EMIT changed();
    }
}

void PresetEditor::setUnfocusedColorScheme(const QString &newColorScheme)
{
    if (m_unfocusedColorScheme != newColorScheme) {
        m_unfocusedColorScheme = newColorScheme;
        Q_EMIT changed();
    }
}

void PresetEditor::setUnfocusedLightColorScheme(const QString &newColorScheme)
{
    if (m_unfocusedLightColorScheme != newColorScheme) {
        m_unfocusedLightColorScheme = newColorScheme;
        Q_EMIT changed();
    }
}

void PresetEditor::setUnfocusedDarkColorScheme(const QString &newColorScheme)
{
    if (m_unfocusedDarkColorScheme != newColorScheme) {
        m_unfocusedDarkColorScheme = newColorScheme;
        Q_EMIT changed();
    }
}

void PresetEditor::setFontFamily(const QString &newFontFamily)
{
    if (m_fontFamily != newFontFamily) {
        m_fontFamily = newFontFamily;
        Q_EMIT changed();
    }
}

void PresetEditor::setFontPointSize(qreal newFontPointSize)
{
    if (!std::isfinite(newFontPointSize) || (newFontPointSize != 0 && (newFontPointSize < 6 || newFontPointSize > 48))) {
        return;
    }
    if (!qFuzzyCompare(m_fontPointSize + 1, newFontPointSize + 1)) {
        m_fontPointSize = newFontPointSize;
        Q_EMIT changed();
    }
}

void PresetEditor::setFontWeight(int newFontWeight)
{
    if (newFontWeight < 0 || newFontWeight > 1000 || m_fontWeight == newFontWeight)
        return;
    m_fontWeight = newFontWeight;
    Q_EMIT changed();
}

void PresetEditor::setFontFeatures(const QVariantMap &newFontFeatures)
{
    if (m_fontFeatures == newFontFeatures)
        return;
    m_fontFeatures = newFontFeatures;
    Q_EMIT changed();
}

void PresetEditor::setFontAxes(const QVariantMap &newFontAxes)
{
    if (m_fontAxes == newFontAxes)
        return;
    m_fontAxes = newFontAxes;
    Q_EMIT changed();
}

void PresetEditor::setBackgroundOpacity(qreal newBackgroundOpacity)
{
    if (!std::isfinite(newBackgroundOpacity) || (newBackgroundOpacity != -1 && (newBackgroundOpacity < 0 || newBackgroundOpacity > 1))) {
        return;
    }
    if (!qFuzzyCompare(m_backgroundOpacity + 2, newBackgroundOpacity + 2)) {
        m_backgroundOpacity = newBackgroundOpacity;
        Q_EMIT changed();
    }
}

void PresetEditor::setUnfocusedBackgroundOpacity(qreal newBackgroundOpacity)
{
    if (!std::isfinite(newBackgroundOpacity) || (newBackgroundOpacity != -1 && (newBackgroundOpacity < 0 || newBackgroundOpacity > 1)))
        return;
    if (!qFuzzyCompare(m_unfocusedBackgroundOpacity + 2, newBackgroundOpacity + 2)) {
        m_unfocusedBackgroundOpacity = newBackgroundOpacity;
        Q_EMIT changed();
    }
}

void PresetEditor::setPadding(const QString &padding)
{
    if (m_padding == padding)
        return;
    m_padding = padding;
    Q_EMIT changed();
}

void PresetEditor::setScrollbarState(const QString &state)
{
    if (m_scrollbarState == state)
        return;
    m_scrollbarState = state;
    Q_EMIT changed();
}

void PresetEditor::setBackgroundImageSource(const QString &source)
{
    if (m_backgroundImage.source == source)
        return;
    m_backgroundImage.source = source;
    Q_EMIT changed();
}

void PresetEditor::setBackgroundImageOpacity(qreal opacity)
{
    if (!std::isfinite(opacity) || opacity < 0 || opacity > 1 || qFuzzyCompare(m_backgroundImage.opacity + 1, opacity + 1))
        return;
    m_backgroundImage.opacity = opacity;
    Q_EMIT changed();
}

void PresetEditor::setBackgroundImageStretchMode(const QString &mode)
{
    if (mode != QLatin1String("none") && mode != QLatin1String("fill") && mode != QLatin1String("uniform") && mode != QLatin1String("uniformToFill"))
        return;
    if (m_backgroundImage.stretchMode == mode)
        return;
    m_backgroundImage.stretchMode = mode;
    Q_EMIT changed();
}

void PresetEditor::setBackgroundImageAlignment(const QString &alignment)
{
    static const QStringList alignments{QStringLiteral("center"), QStringLiteral("left"), QStringLiteral("top"), QStringLiteral("right"),
                                        QStringLiteral("bottom"), QStringLiteral("topLeft"), QStringLiteral("topRight"),
                                        QStringLiteral("bottomLeft"), QStringLiteral("bottomRight")};
    if (!alignments.contains(alignment) || m_backgroundImage.alignment == alignment)
        return;
    m_backgroundImage.alignment = alignment;
    Q_EMIT changed();
}

void PresetEditor::setUnfocusedBackgroundImageOverride(bool enabled)
{
    if (m_unfocusedBackgroundImageOverride == enabled)
        return;
    if (enabled && !m_unfocusedBackgroundImageOverride)
        m_unfocusedBackgroundImage = m_backgroundImage;
    m_unfocusedBackgroundImageOverride = enabled;
    Q_EMIT changed();
}

void PresetEditor::setUnfocusedBackgroundImageSource(const QString &source)
{
    if (m_unfocusedBackgroundImage.source == source)
        return;
    m_unfocusedBackgroundImage.source = source;
    Q_EMIT changed();
}

void PresetEditor::setUnfocusedBackgroundImageOpacity(qreal opacity)
{
    if (!std::isfinite(opacity) || opacity < 0 || opacity > 1 || qFuzzyCompare(m_unfocusedBackgroundImage.opacity + 1, opacity + 1))
        return;
    m_unfocusedBackgroundImage.opacity = opacity;
    Q_EMIT changed();
}

void PresetEditor::setUnfocusedBackgroundImageStretchMode(const QString &mode)
{
    if (mode != QLatin1String("none") && mode != QLatin1String("fill") && mode != QLatin1String("uniform") && mode != QLatin1String("uniformToFill"))
        return;
    if (m_unfocusedBackgroundImage.stretchMode == mode)
        return;
    m_unfocusedBackgroundImage.stretchMode = mode;
    Q_EMIT changed();
}

void PresetEditor::setUnfocusedBackgroundImageAlignment(const QString &alignment)
{
    static const QStringList alignments{QStringLiteral("center"), QStringLiteral("left"), QStringLiteral("top"), QStringLiteral("right"),
                                        QStringLiteral("bottom"), QStringLiteral("topLeft"), QStringLiteral("topRight"),
                                        QStringLiteral("bottomLeft"), QStringLiteral("bottomRight")};
    if (!alignments.contains(alignment) || m_unfocusedBackgroundImage.alignment == alignment)
        return;
    m_unfocusedBackgroundImage.alignment = alignment;
    Q_EMIT changed();
}

void PresetEditor::setIntenseTextStyle(const QString &style)
{
    if (!style.isEmpty() && style != QLatin1String("none") && style != QLatin1String("bold")
        && style != QLatin1String("bright") && style != QLatin1String("all"))
        return;
    if (m_intenseTextStyle == style)
        return;
    m_intenseTextStyle = style;
    Q_EMIT changed();
}

void PresetEditor::setCursorShape(const QString &shape)
{
    if (!shape.isEmpty() && shape != QLatin1String("bar") && shape != QLatin1String("vintage")
        && shape != QLatin1String("underscore") && shape != QLatin1String("filledBox") && shape != QLatin1String("emptyBox")
        && shape != QLatin1String("doubleUnderscore"))
        return;
    if (m_cursorShape == shape)
        return;
    m_cursorShape = shape;
    Q_EMIT changed();
}

void PresetEditor::setCursorHeight(int height)
{
    if (height < 0 || height > 100 || m_cursorHeight == height)
        return;
    m_cursorHeight = height;
    Q_EMIT changed();
}

void PresetEditor::setUnfocusedCursorShape(const QString &shape)
{
    if (!shape.isEmpty() && shape != QLatin1String("bar") && shape != QLatin1String("vintage")
        && shape != QLatin1String("underscore") && shape != QLatin1String("filledBox") && shape != QLatin1String("emptyBox")
        && shape != QLatin1String("doubleUnderscore"))
        return;
    if (m_unfocusedCursorShape == shape)
        return;
    m_unfocusedCursorShape = shape;
    Q_EMIT changed();
}

void PresetEditor::setUnfocusedCursorHeight(int height)
{
    if (height < 0 || height > 100 || m_unfocusedCursorHeight == height)
        return;
    m_unfocusedCursorHeight = height;
    Q_EMIT changed();
}

void PresetEditor::setTabColor(const QString &color)
{
    if (m_tabColor == color)
        return;
    m_tabColor = color;
    Q_EMIT changed();
}

void PresetEditor::setTabTitle(const QString &title)
{
    if (m_tabTitle == title)
        return;
    m_tabTitle = title;
    Q_EMIT changed();
}

void PresetEditor::setSuppressApplicationTitle(bool suppress)
{
    if (m_suppressApplicationTitle == suppress)
        return;
    m_suppressApplicationTitle = suppress;
    Q_EMIT changed();
}

void PresetEditor::setHidden(bool hidden)
{
    if (m_hidden == hidden)
        return;
    m_hidden = hidden;
    Q_EMIT changed();
}

void PresetEditor::setIcon(const QString &icon)
{
    if (m_icon == icon)
        return;
    m_icon = icon;
    Q_EMIT changed();
}

void PresetEditor::setUseAcrylic(int value)
{
    if (value < -1 || value > 1 || m_useAcrylic == value)
        return;
    m_useAcrylic = value;
    Q_EMIT changed();
}

void PresetEditor::setUnfocusedUseAcrylic(int value)
{
    if (value < -1 || value > 1 || m_unfocusedUseAcrylic == value)
        return;
    m_unfocusedUseAcrylic = value;
    Q_EMIT changed();
}

void PresetEditor::setRetroTerminalEffect(int value)
{
    if (value < -1 || value > 1 || m_retroTerminalEffect == value)
        return;
    m_retroTerminalEffect = value;
    Q_EMIT changed();
}

void PresetEditor::setUnfocusedRetroTerminalEffect(int value)
{
    if (value < -1 || value > 1 || m_unfocusedRetroTerminalEffect == value)
        return;
    m_unfocusedRetroTerminalEffect = value;
    Q_EMIT changed();
}

void PresetEditor::setDirectoryUrl(const QUrl &url)
{
    if (url.isLocalFile()) {
        setDirectoryMode(int(LaunchSettings::DirectoryMode::Custom));
        setDirectory(url.toLocalFile());
    }
}

QString PresetEditor::environmentVariableError(int index, const QString &variableName, const QString &value) const
{
    if (variableName.contains(QLatin1Char('=')) || !validateEnvironment({variableName + QLatin1Char('=')})) {
        return i18n("Use letters, numbers and underscores. The name must not start with a number.");
    }

    if (value.contains(QChar::Null) || value.contains(QLatin1Char('\n')) || value.contains(QLatin1Char('\r'))) {
        return i18n("Enter the value on a single line.");
    }

    QStringList assignments{m_environment};

    if (index < -1 || index >= assignments.size()) {
        return i18n("This variable is no longer available.");
    }

    for (qsizetype row{0}; row < assignments.size(); ++row) {
        const QString &entry = assignments.at(row);

        if (row != index && entry.left(entry.indexOf(QLatin1Char('='))) == variableName) {
            return i18n("A variable with this name already exists.");
        }
    }

    if (index == -1) {
        assignments.append(variableName + QLatin1Char('=') + value);
    } else {
        assignments[index] = variableName + QLatin1Char('=') + value;
    }

    QString error{};
    validateEnvironment(assignments, &error);

    return error;
}

bool PresetEditor::setEnvironmentVariable(int index, const QString &variableName, const QString &value)
{
    const QString error{environmentVariableError(index, variableName, value)};

    if (!error.isEmpty()) {
        return setError(error);
    }

    setError({});
    const QString assignment{variableName + QLatin1Char('=') + value};

    if (index == -1) {
        m_environment.append(assignment);
    } else if (m_environment[index] != assignment) {
        m_environment[index] = assignment;
    } else {
        return true;
    }

    Q_EMIT changed();

    return true;
}

void PresetEditor::removeEnvironmentVariable(int index)
{
    if (index < 0 || index >= m_environment.size()) {
        return;
    }

    m_environment.removeAt(index);
    setError({});

    Q_EMIT changed();
}

void PresetEditor::loadValues(const QString &presetName)
{
    const auto preset = m_presets->preset(presetName);

    if (!preset) {
        return;
    }

    m_selectedId = preset->id;
    m_loadedId = preset->id;
    m_selectedName = preset->name;
    m_name = preset->name;
    m_command = KShell::joinArgs(preset->launch.command);
    m_savedCommand = m_command;
    m_container = preset->launch.container;
    m_savedContainer = m_container;
    m_inheritContainerContext = preset->launch.inheritContainerContext;
    m_savedInheritContainerContext = m_inheritContainerContext;
    m_directoryMode = int(preset->launch.directoryMode);
    m_savedDirectoryMode = m_directoryMode;
    m_directory = preset->launch.directory;
    m_savedDirectory = m_directory;
    m_environment = preset->launch.environment;
    m_savedEnvironment = m_environment;
    m_colorScheme = preset->colorScheme;
    m_savedColorScheme = m_colorScheme;
    m_lightColorScheme = preset->lightColorScheme;
    m_savedLightColorScheme = m_lightColorScheme;
    m_darkColorScheme = preset->darkColorScheme;
    m_savedDarkColorScheme = m_darkColorScheme;
    m_unfocusedColorScheme = preset->unfocusedColorScheme;
    m_savedUnfocusedColorScheme = m_unfocusedColorScheme;
    m_unfocusedLightColorScheme = preset->unfocusedLightColorScheme;
    m_savedUnfocusedLightColorScheme = m_unfocusedLightColorScheme;
    m_unfocusedDarkColorScheme = preset->unfocusedDarkColorScheme;
    m_savedUnfocusedDarkColorScheme = m_unfocusedDarkColorScheme;
    m_fontFamily = preset->fontFamily;
    m_savedFontFamily = m_fontFamily;
    m_fontPointSize = preset->fontPointSize;
    m_savedFontPointSize = m_fontPointSize;
    m_fontWeight = preset->fontWeight;
    m_savedFontWeight = m_fontWeight;
    m_fontFeatures = preset->fontFeatures;
    m_savedFontFeatures = m_fontFeatures;
    m_fontAxes = preset->fontAxes;
    m_savedFontAxes = m_fontAxes;
    m_backgroundOpacity = preset->backgroundOpacity;
    m_savedBackgroundOpacity = m_backgroundOpacity;
    m_unfocusedBackgroundOpacity = preset->unfocusedBackgroundOpacity;
    m_savedUnfocusedBackgroundOpacity = m_unfocusedBackgroundOpacity;
    m_padding = preset->padding;
    m_savedPadding = m_padding;
    m_scrollbarState = preset->scrollbarState;
    m_savedScrollbarState = m_scrollbarState;
    m_backgroundImage = preset->backgroundImage;
    m_savedBackgroundImage = m_backgroundImage;
    m_intenseTextStyle = preset->intenseTextStyle;
    m_savedIntenseTextStyle = m_intenseTextStyle;
    m_cursorShape = preset->cursorShape;
    m_savedCursorShape = m_cursorShape;
    m_cursorHeight = preset->cursorHeight;
    m_savedCursorHeight = m_cursorHeight;
    m_unfocusedCursorShape = preset->unfocusedCursorShape;
    m_savedUnfocusedCursorShape = m_unfocusedCursorShape;
    m_unfocusedCursorHeight = preset->unfocusedCursorHeight;
    m_savedUnfocusedCursorHeight = m_unfocusedCursorHeight;
    m_tabColor = preset->tabColor;
    m_savedTabColor = m_tabColor;
    m_tabTitle = preset->tabTitle;
    m_savedTabTitle = m_tabTitle;
    m_suppressApplicationTitle = preset->suppressApplicationTitle;
    m_savedSuppressApplicationTitle = m_suppressApplicationTitle;
    m_hidden = preset->hidden;
    m_savedHidden = m_hidden;
    m_icon = preset->icon;
    m_savedIcon = m_icon;
    m_useAcrylic = preset->useAcrylic;
    m_savedUseAcrylic = m_useAcrylic;
    m_unfocusedUseAcrylic = preset->unfocusedUseAcrylic;
    m_savedUnfocusedUseAcrylic = m_unfocusedUseAcrylic;
    m_retroTerminalEffect = preset->retroTerminalEffect;
    m_savedRetroTerminalEffect = m_retroTerminalEffect;
    m_unfocusedRetroTerminalEffect = preset->unfocusedRetroTerminalEffect;
    m_savedUnfocusedRetroTerminalEffect = m_unfocusedRetroTerminalEffect;
    m_unfocusedBackgroundImageOverride = preset->unfocusedBackgroundImageOverride;
    m_savedUnfocusedBackgroundImageOverride = m_unfocusedBackgroundImageOverride;
    m_unfocusedBackgroundImage = preset->unfocusedBackgroundImage;
    m_savedUnfocusedBackgroundImage = m_unfocusedBackgroundImage;
    setError({});

    Q_EMIT changed();
}

bool PresetEditor::load(const QString &presetName)
{
    if (isDirty()) {
        return setError(i18n("Save or discard the current preset changes first."));
    }

    if (!m_presets->preset(presetName)) {
        return setError(i18n("The terminal preset is not available."));
    }

    loadValues(presetName);

    return true;
}

QString PresetEditor::uniqueName(const QString &base) const
{
    QString candidateName{base.left(80).trimmed()};
    int suffix{2};

    while (m_presets->preset(candidateName)) {
        const QString number{QStringLiteral(" %1").arg(suffix++)};
        candidateName = base.left(80 - number.size()).trimmed() + number;
    }

    return candidateName;
}

void PresetEditor::beginEdit()
{
    const auto current = m_presets->presetById(m_selectedId);

    if (current && !current->editable && m_name == m_selectedName) {
        const QString label{isBuiltin() ? i18nc("@item terminal preset", "System Shell") : current->name};
        m_name = uniqueName(i18nc("@item terminal preset", "%1 (Modified)", label));

        Q_EMIT changed();
    }
}

void PresetEditor::newCopy()
{
    const QString label{isBuiltin() ? i18nc("@item terminal preset", "System Shell") : m_name};
    m_name = uniqueName(i18nc("@item terminal preset", "Copy of %1", label));
    m_selectedId.clear();
    m_selectedName.clear();
    setError({});

    Q_EMIT changed();
}

bool PresetEditor::save()
{
    LaunchSettings launch{};

    if (!m_command.trimmed().isEmpty()) {
        KShell::Errors error{};
        launch.command = KShell::splitArgs(m_command, KShell::AbortOnMeta, &error);

        if (error != KShell::NoError || launch.command.isEmpty()) {
            return setError(i18n("Enter a program and its arguments. Quote spaces; shell operators and expansions are not supported."));
        }
    }

    launch.directoryMode = static_cast<LaunchSettings::DirectoryMode>(m_directoryMode);
    launch.directory = launch.directoryMode == LaunchSettings::DirectoryMode::Custom ? m_directory : QString{};
    launch.environment = m_environment;
    launch.container = m_container.trimmed();
    launch.inheritContainerContext = m_inheritContainerContext;
    QString error{};

    if (!validateLaunchSettings(launch, &error)) {
        return setError(error);
    }

    const auto current = m_presets->presetById(m_selectedId);
    const bool detach{current && !current->editable};

    if (detach && m_name == current->name) {
        beginEdit();
    }

    if ((!current || detach) && m_presets->preset(m_name)) {
        return setError(i18n("A terminal preset named %1 already exists.", m_name));
    }

    const bool makeDefault{detach && m_presets->defaultPresetName() == current->name};
    m_saving = true;
    const bool result{current && !detach ? m_presets->updatePreset(current->name,
                                                                   m_name,
                                                                   launch,
                                                                   m_colorScheme,
                                                                   m_fontFamily,
                                                                   m_fontPointSize,
                                                                   m_backgroundOpacity,
                                                                   m_lightColorScheme,
                                                                   m_darkColorScheme,
                                                                   m_unfocusedColorScheme,
                                                                   m_unfocusedLightColorScheme,
                                                                   m_unfocusedDarkColorScheme,
                                                                   m_fontWeight,
                                                                   m_fontFeatures,
                                                                   m_fontAxes,
                                                                   m_unfocusedBackgroundOpacity,
                                                                   m_padding,
                                                                   m_scrollbarState,
                                                                   m_backgroundImage,
                                                                   m_unfocusedBackgroundImageOverride,
                                                                   m_unfocusedBackgroundImage,
                                                                   m_intenseTextStyle,
                                                                   m_cursorShape,
                                                                   m_cursorHeight,
                                                                   m_unfocusedCursorShape,
                                                                   m_unfocusedCursorHeight,
                                                                   m_tabColor,
                                                                   m_tabTitle,
                                                                   m_suppressApplicationTitle,
                                                                   m_hidden,
                                                                   m_icon,
                                                                   m_useAcrylic,
                                                                   m_unfocusedUseAcrylic,
                                                                   m_retroTerminalEffect,
                                                                   m_unfocusedRetroTerminalEffect)
                                         : m_presets->savePreset(m_name,
                                                                 launch,
                                                                 true,
                                                                 m_colorScheme,
                                                                 m_fontFamily,
                                                                 m_fontPointSize,
                                                                 m_backgroundOpacity,
                                                                 m_lightColorScheme,
                                                                 m_darkColorScheme,
                                                                 m_unfocusedColorScheme,
                                                                 m_unfocusedLightColorScheme,
                                                                 m_unfocusedDarkColorScheme,
                                                                 m_fontWeight,
                                                                 m_fontFeatures,
                                                                 m_fontAxes,
                                                                 m_unfocusedBackgroundOpacity,
                                                                 m_padding,
                                                                 m_scrollbarState,
                                                                 m_backgroundImage,
                                                                 m_unfocusedBackgroundImageOverride,
                                                                 m_unfocusedBackgroundImage,
                                                                 m_intenseTextStyle,
                                                                 m_cursorShape,
                                                                 m_cursorHeight,
                                                                 m_unfocusedCursorShape,
                                                                 m_unfocusedCursorHeight,
                                                                 m_tabColor,
                                                                 m_tabTitle,
                                                                 m_suppressApplicationTitle,
                                                                 m_hidden,
                                                                 m_icon,
                                                                 m_useAcrylic,
                                                                 m_unfocusedUseAcrylic,
                                                                 m_retroTerminalEffect,
                                                                 m_unfocusedRetroTerminalEffect)};
    const bool defaultSaved{result && makeDefault ? m_presets->setDefaultPreset(m_name) : true};
    m_saving = false;

    if (!result) {
        return setError(m_presets->errorString());
    }

    const QString defaultError{m_presets->errorString()};
    loadValues(m_name);

    if (!defaultSaved) {
        return setError(i18n("The preset was saved, but could not be made the default: %1", defaultError));
    }

    return true;
}

bool PresetEditor::removeCurrent()
{
    const auto current = m_presets->presetById(m_selectedId);

    if (!canRemove() || !current) {
        return setError(i18n("Only user-owned terminal presets can be removed."));
    }

    m_saving = true;
    const bool result{m_presets->removePreset(current->name)};
    m_saving = false;

    if (!result) {
        return setError(m_presets->errorString());
    }

    loadValues(m_presets->defaultPresetName());

    return true;
}

void PresetEditor::discard()
{
    // Unsaved copies have no ID, so discarding restores the source preset.
    const auto current = m_presets->presetById(m_selectedId.isEmpty() ? m_loadedId : m_selectedId);
    loadValues(current ? current->name : m_presets->defaultPresetName());
}
}
