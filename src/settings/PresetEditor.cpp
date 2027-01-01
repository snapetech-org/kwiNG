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

QString PresetEditor::fontFamily() const
{
    return m_fontFamily;
}

qreal PresetEditor::fontPointSize() const
{
    return m_fontPointSize;
}

qreal PresetEditor::backgroundOpacity() const
{
    return m_backgroundOpacity;
}

QString PresetEditor::cursorStyle() const
{
    return m_cursorStyle;
}

int PresetEditor::cursorBlinking() const
{
    return m_cursorBlinking;
}

int PresetEditor::scrollbackLines() const
{
    return m_scrollbackLines;
}

int PresetEditor::applicationTitleChanges() const
{
    return m_applicationTitleChanges;
}

int PresetEditor::titleReporting() const
{
    return m_titleReporting;
}

int PresetEditor::mouseReporting() const
{
    return m_mouseReporting;
}

int PresetEditor::mouseWheelReporting() const
{
    return m_mouseWheelReporting;
}

int PresetEditor::mouseClickReporting() const
{
    return m_mouseClickReporting;
}

int PresetEditor::mouseAlternateScreenOnly() const
{
    return m_mouseAlternateScreenOnly;
}

int PresetEditor::alternateScroll() const
{
    return m_alternateScroll;
}

int PresetEditor::automaticAlternateScroll() const
{
    return m_automaticAlternateScroll;
}

int PresetEditor::restrictAlternateScrollToVertical() const
{
    return m_restrictAlternateScrollToVertical;
}

int PresetEditor::disableAlternateScreenDragAutoscroll() const
{
    return m_disableAlternateScreenDragAutoscroll;
}

int PresetEditor::showScrollbar() const { return m_showScrollbar; }
int PresetEditor::autoHideScrollbar() const { return m_autoHideScrollbar; }
int PresetEditor::visualBell() const { return m_visualBell; }
int PresetEditor::boldFont() const { return m_boldFont; }
int PresetEditor::boldBrightColors() const { return m_boldBrightColors; }
int PresetEditor::sixelScrollsRight() const { return m_sixelScrollsRight; }
int PresetEditor::confirmMultilinePaste() const { return m_confirmMultilinePaste; }
int PresetEditor::copyOnSelect() const { return m_copyOnSelect; }
int PresetEditor::requireCtrlForLinks() const { return m_requireCtrlForLinks; }
int PresetEditor::allowBracketedPaste() const { return m_allowBracketedPaste; }
int PresetEditor::allowTerminalClipboardWrites() const { return m_allowTerminalClipboardWrites; }
int PresetEditor::allowTerminalClipboardReads() const { return m_allowTerminalClipboardReads; }
int PresetEditor::allowTerminalPrimaryReads() const { return m_allowTerminalPrimaryReads; }
int PresetEditor::confirmControlCodePaste() const { return m_confirmControlCodePaste; }
int PresetEditor::confirmLargePaste() const { return m_confirmLargePaste; }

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
        || m_environment != m_savedEnvironment || m_colorScheme != m_savedColorScheme
        || m_lightColorScheme != m_savedLightColorScheme || m_darkColorScheme != m_savedDarkColorScheme || m_fontFamily != m_savedFontFamily
        || !qFuzzyCompare(m_fontPointSize + 1, m_savedFontPointSize + 1)
        || !qFuzzyCompare(m_backgroundOpacity + 2, m_savedBackgroundOpacity + 2)
        || m_cursorStyle != m_savedCursorStyle || m_cursorBlinking != m_savedCursorBlinking
        || m_scrollbackLines != m_savedScrollbackLines || m_applicationTitleChanges != m_savedApplicationTitleChanges
        || m_titleReporting != m_savedTitleReporting || m_mouseReporting != m_savedMouseReporting
        || m_mouseWheelReporting != m_savedMouseWheelReporting || m_mouseClickReporting != m_savedMouseClickReporting
        || m_mouseAlternateScreenOnly != m_savedMouseAlternateScreenOnly || m_alternateScroll != m_savedAlternateScroll
        || m_automaticAlternateScroll != m_savedAutomaticAlternateScroll
        || m_restrictAlternateScrollToVertical != m_savedRestrictAlternateScrollToVertical
        || m_disableAlternateScreenDragAutoscroll != m_savedDisableAlternateScreenDragAutoscroll
        || m_showScrollbar != m_savedShowScrollbar || m_autoHideScrollbar != m_savedAutoHideScrollbar
        || m_visualBell != m_savedVisualBell || m_boldFont != m_savedBoldFont || m_boldBrightColors != m_savedBoldBrightColors
        || m_sixelScrollsRight != m_savedSixelScrollsRight || m_confirmMultilinePaste != m_savedConfirmMultilinePaste
        || m_copyOnSelect != m_savedCopyOnSelect || m_requireCtrlForLinks != m_savedRequireCtrlForLinks
        || m_allowBracketedPaste != m_savedAllowBracketedPaste
        || m_allowTerminalClipboardWrites != m_savedAllowTerminalClipboardWrites
        || m_allowTerminalClipboardReads != m_savedAllowTerminalClipboardReads
        || m_allowTerminalPrimaryReads != m_savedAllowTerminalPrimaryReads
        || m_confirmControlCodePaste != m_savedConfirmControlCodePaste
        || m_confirmLargePaste != m_savedConfirmLargePaste;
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

void PresetEditor::setCursorStyle(const QString &newCursorStyle)
{
    if (!newCursorStyle.isEmpty() && newCursorStyle != QLatin1String("block") && newCursorStyle != QLatin1String("beam")
        && newCursorStyle != QLatin1String("underline")) return;
    if (m_cursorStyle != newCursorStyle) {
        m_cursorStyle = newCursorStyle;
        Q_EMIT changed();
    }
}

void PresetEditor::setCursorBlinking(int newCursorBlinking)
{
    if (newCursorBlinking < -1 || newCursorBlinking > 1) return;
    if (m_cursorBlinking != newCursorBlinking) {
        m_cursorBlinking = newCursorBlinking;
        Q_EMIT changed();
    }
}

void PresetEditor::setScrollbackLines(int newScrollbackLines)
{
    if (newScrollbackLines < -2 || newScrollbackLines > 100000) return;
    if (m_scrollbackLines != newScrollbackLines) {
        m_scrollbackLines = newScrollbackLines;
        Q_EMIT changed();
    }
}

void PresetEditor::setApplicationTitleChanges(int value)
{
    if (value < -1 || value > 1) return;
    if (m_applicationTitleChanges != value) {
        m_applicationTitleChanges = value;
        Q_EMIT changed();
    }
}

void PresetEditor::setTitleReporting(int value)
{
    if (value < -1 || value > 1) return;
    if (m_titleReporting != value) {
        m_titleReporting = value;
        Q_EMIT changed();
    }
}

void PresetEditor::setMouseReporting(int value)
{
    if (value < -1 || value > 1) return;
    if (m_mouseReporting != value) {
        m_mouseReporting = value;
        Q_EMIT changed();
    }
}

void PresetEditor::setMouseWheelReporting(int value)
{
    if (value < -1 || value > 1) return;
    if (m_mouseWheelReporting != value) {
        m_mouseWheelReporting = value;
        Q_EMIT changed();
    }
}

void PresetEditor::setMouseClickReporting(int value)
{
    if (value < -1 || value > 1) return;
    if (m_mouseClickReporting != value) {
        m_mouseClickReporting = value;
        Q_EMIT changed();
    }
}

void PresetEditor::setMouseAlternateScreenOnly(int value)
{
    if (value < -1 || value > 1) return;
    if (m_mouseAlternateScreenOnly != value) {
        m_mouseAlternateScreenOnly = value;
        Q_EMIT changed();
    }
}

void PresetEditor::setAlternateScroll(int value)
{
    if (value < -1 || value > 1) return;
    beginEdit();
    if (m_alternateScroll != value) {
        m_alternateScroll = value;
        Q_EMIT changed();
    }
}

void PresetEditor::setAutomaticAlternateScroll(int value)
{
    if (value < -1 || value > 1) return;
    beginEdit();
    if (m_automaticAlternateScroll != value) {
        m_automaticAlternateScroll = value;
        Q_EMIT changed();
    }
}

void PresetEditor::setRestrictAlternateScrollToVertical(int value)
{
    if (value < -1 || value > 1) return;
    beginEdit();
    if (m_restrictAlternateScrollToVertical != value) {
        m_restrictAlternateScrollToVertical = value;
        Q_EMIT changed();
    }
}

void PresetEditor::setDisableAlternateScreenDragAutoscroll(int value)
{
    if (value < -1 || value > 1) return;
    beginEdit();
    if (m_disableAlternateScreenDragAutoscroll != value) {
        m_disableAlternateScreenDragAutoscroll = value;
        Q_EMIT changed();
    }
}

void PresetEditor::setInteractionPolicy(int &field, int value)
{
    if (value < -1 || value > 1 || field == value) return;
    beginEdit();
    field = value;
    Q_EMIT changed();
}

void PresetEditor::setShowScrollbar(int value) { setInteractionPolicy(m_showScrollbar, value); }
void PresetEditor::setAutoHideScrollbar(int value) { setInteractionPolicy(m_autoHideScrollbar, value); }
void PresetEditor::setVisualBell(int value) { setInteractionPolicy(m_visualBell, value); }
void PresetEditor::setBoldFont(int value) { setInteractionPolicy(m_boldFont, value); }
void PresetEditor::setBoldBrightColors(int value) { setInteractionPolicy(m_boldBrightColors, value); }
void PresetEditor::setSixelScrollsRight(int value) { setInteractionPolicy(m_sixelScrollsRight, value); }
void PresetEditor::setConfirmMultilinePaste(int value) { setInteractionPolicy(m_confirmMultilinePaste, value); }
void PresetEditor::setCopyOnSelect(int value) { setInteractionPolicy(m_copyOnSelect, value); }
void PresetEditor::setRequireCtrlForLinks(int value) { setInteractionPolicy(m_requireCtrlForLinks, value); }
void PresetEditor::setAllowBracketedPaste(int value) { setInteractionPolicy(m_allowBracketedPaste, value); }
void PresetEditor::setAllowTerminalClipboardWrites(int value) { setInteractionPolicy(m_allowTerminalClipboardWrites, value); }
void PresetEditor::setAllowTerminalClipboardReads(int value) { setInteractionPolicy(m_allowTerminalClipboardReads, value); }
void PresetEditor::setAllowTerminalPrimaryReads(int value) { setInteractionPolicy(m_allowTerminalPrimaryReads, value); }
void PresetEditor::setConfirmControlCodePaste(int value) { setInteractionPolicy(m_confirmControlCodePaste, value); }
void PresetEditor::setConfirmLargePaste(int value) { setInteractionPolicy(m_confirmLargePaste, value); }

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
    m_fontFamily = preset->fontFamily;
    m_savedFontFamily = m_fontFamily;
    m_fontPointSize = preset->fontPointSize;
    m_savedFontPointSize = m_fontPointSize;
    m_backgroundOpacity = preset->backgroundOpacity;
    m_savedBackgroundOpacity = m_backgroundOpacity;
    m_cursorStyle = preset->cursorStyle;
    m_savedCursorStyle = m_cursorStyle;
    m_cursorBlinking = preset->cursorBlinking;
    m_savedCursorBlinking = m_cursorBlinking;
    m_scrollbackLines = preset->scrollbackLines;
    m_savedScrollbackLines = m_scrollbackLines;
    m_applicationTitleChanges = preset->applicationTitleChanges;
    m_savedApplicationTitleChanges = m_applicationTitleChanges;
    m_titleReporting = preset->titleReporting;
    m_savedTitleReporting = m_titleReporting;
    m_mouseReporting = preset->mouseReporting;
    m_savedMouseReporting = m_mouseReporting;
    m_mouseWheelReporting = preset->mouseWheelReporting;
    m_savedMouseWheelReporting = m_mouseWheelReporting;
    m_mouseClickReporting = preset->mouseClickReporting;
    m_savedMouseClickReporting = m_mouseClickReporting;
    m_mouseAlternateScreenOnly = preset->mouseAlternateScreenOnly;
    m_savedMouseAlternateScreenOnly = m_mouseAlternateScreenOnly;
    m_alternateScroll = preset->alternateScroll;
    m_savedAlternateScroll = m_alternateScroll;
    m_automaticAlternateScroll = preset->automaticAlternateScroll;
    m_savedAutomaticAlternateScroll = m_automaticAlternateScroll;
    m_restrictAlternateScrollToVertical = preset->restrictAlternateScrollToVertical;
    m_savedRestrictAlternateScrollToVertical = m_restrictAlternateScrollToVertical;
    m_disableAlternateScreenDragAutoscroll = preset->disableAlternateScreenDragAutoscroll;
    m_savedDisableAlternateScreenDragAutoscroll = m_disableAlternateScreenDragAutoscroll;
    m_showScrollbar = preset->interaction.showScrollbar;
    m_savedShowScrollbar = m_showScrollbar;
    m_autoHideScrollbar = preset->interaction.autoHideScrollbar;
    m_savedAutoHideScrollbar = m_autoHideScrollbar;
    m_visualBell = preset->interaction.visualBell;
    m_savedVisualBell = m_visualBell;
    m_boldFont = preset->interaction.boldFont;
    m_savedBoldFont = m_boldFont;
    m_boldBrightColors = preset->interaction.boldBrightColors;
    m_savedBoldBrightColors = m_boldBrightColors;
    m_sixelScrollsRight = preset->interaction.sixelScrollsRight;
    m_savedSixelScrollsRight = m_sixelScrollsRight;
    m_confirmMultilinePaste = preset->interaction.confirmMultilinePaste;
    m_savedConfirmMultilinePaste = m_confirmMultilinePaste;
    m_copyOnSelect = preset->interaction.copyOnSelect;
    m_savedCopyOnSelect = m_copyOnSelect;
    m_requireCtrlForLinks = preset->interaction.requireCtrlForLinks;
    m_savedRequireCtrlForLinks = m_requireCtrlForLinks;
    m_allowBracketedPaste = preset->interaction.allowBracketedPaste;
    m_savedAllowBracketedPaste = m_allowBracketedPaste;
    m_allowTerminalClipboardWrites = preset->interaction.allowTerminalClipboardWrites;
    m_savedAllowTerminalClipboardWrites = m_allowTerminalClipboardWrites;
    m_allowTerminalClipboardReads = preset->interaction.allowTerminalClipboardReads;
    m_savedAllowTerminalClipboardReads = m_allowTerminalClipboardReads;
    m_allowTerminalPrimaryReads = preset->interaction.allowTerminalPrimaryReads;
    m_savedAllowTerminalPrimaryReads = m_allowTerminalPrimaryReads;
    m_confirmControlCodePaste = preset->interaction.confirmControlCodePaste;
    m_savedConfirmControlCodePaste = m_confirmControlCodePaste;
    m_confirmLargePaste = preset->interaction.confirmLargePaste;
    m_savedConfirmLargePaste = m_confirmLargePaste;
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
    const bool result{current && !detach
                          ? m_presets->updatePreset(current->name, m_name, launch, m_colorScheme, m_fontFamily, m_fontPointSize, m_backgroundOpacity,
                                                    m_lightColorScheme, m_darkColorScheme, m_cursorStyle, m_cursorBlinking, m_scrollbackLines,
                                                    m_applicationTitleChanges, m_titleReporting, m_mouseReporting, m_mouseWheelReporting,
                                                    m_mouseClickReporting, m_mouseAlternateScreenOnly, m_alternateScroll,
                                                    m_automaticAlternateScroll, m_restrictAlternateScrollToVertical,
                                                    m_disableAlternateScreenDragAutoscroll,
                                                    TerminalPresetInteraction{m_showScrollbar, m_autoHideScrollbar, m_visualBell, m_boldFont,
                                                        m_boldBrightColors, m_sixelScrollsRight, m_confirmMultilinePaste,
                                                        m_copyOnSelect, m_requireCtrlForLinks, m_allowBracketedPaste,
                                                        m_allowTerminalClipboardWrites, m_allowTerminalClipboardReads,
                                                        m_allowTerminalPrimaryReads,
                                                        m_confirmControlCodePaste, m_confirmLargePaste})
                          : m_presets->savePreset(m_name, launch, true, m_colorScheme, m_fontFamily, m_fontPointSize, m_backgroundOpacity,
                                                  m_lightColorScheme, m_darkColorScheme, m_cursorStyle, m_cursorBlinking, m_scrollbackLines,
                                                  m_applicationTitleChanges, m_titleReporting, m_mouseReporting, m_mouseWheelReporting,
                                                  m_mouseClickReporting, m_mouseAlternateScreenOnly, m_alternateScroll,
                                                  m_automaticAlternateScroll, m_restrictAlternateScrollToVertical,
                                                  m_disableAlternateScreenDragAutoscroll,
                                                  TerminalPresetInteraction{m_showScrollbar, m_autoHideScrollbar, m_visualBell, m_boldFont,
                                                      m_boldBrightColors, m_sixelScrollsRight, m_confirmMultilinePaste,
                                                      m_copyOnSelect, m_requireCtrlForLinks, m_allowBracketedPaste,
                                                      m_allowTerminalClipboardWrites, m_allowTerminalClipboardReads,
                                                      m_allowTerminalPrimaryReads,
                                                      m_confirmControlCodePaste, m_confirmLargePaste})};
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
