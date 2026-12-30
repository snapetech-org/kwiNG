// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalSettings.h"
#include "ConfigSync_p.h"
#include "SettingsConstraints_p.h"
#include "TerminalColors.h"
#include "TitleFormat_p.h"

#include <KLocalizedString>
#include <KSharedConfig>
#include <KConfigGroup>
#include <QEvent>
#include <QHash>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QKeySequence>
#include <QRectF>
#include <QRegularExpression>
#include <QSet>
#include <QStyleHints>
#include <QStringView>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace Kwi
{
namespace
{
bool parseFontOptions(QStringView options, QFont *font = nullptr)
{
    static const QRegularExpression feature{QStringLiteral(R"(^([a-zA-Z0-9]{4})(?:\s*=\s*([0-9]+))?$)")};
    bool valid{true};

    for (auto option : options.tokenize(u',')) {
        option = option.trimmed();

        if (option.isEmpty()) {
            continue;
        }

        const auto match = feature.matchView(option);
        bool ok{true};
        const auto value = match.hasCaptured(2) ? match.capturedView(2).toUInt(&ok) : 1;

        if (!match.hasMatch() || !ok) {
            valid = false;
        } else if (font) {
            font->setFeature(*QFont::Tag::fromString(match.capturedView(1)), value);
        }
    }

    return valid;
}

bool isFixedWidthFamily(const QString &family)
{
    return family == QFontDatabase::systemFont(QFontDatabase::FixedFont).family() || QFontDatabase::isFixedPitch(family);
}
}

TerminalSettings::TerminalSettings(QObject *parent)
    : TerminalPreferences{KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals), parent}
{
    qGuiApp->installEventFilter(this);
    connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, this, &TerminalSettings::invalidateFixedWidthFonts);

    const auto changeSignals = {&TerminalPreferences::useSystemFontChanged,
                                &TerminalPreferences::fontFamilyChanged,
                                &TerminalPreferences::fontOptionsChanged,
                                &TerminalPreferences::fontPointSizeChanged,
                                &TerminalPreferences::colorSchemeChanged,
                                &TerminalPreferences::lightColorSchemeChanged,
                                &TerminalPreferences::darkColorSchemeChanged,
                                &TerminalPreferences::boldTextStyleChanged,
                                &TerminalPreferences::backgroundOpacityChanged,
                                &TerminalPreferences::backgroundBlurChanged,
                                &TerminalPreferences::useDesktopWallpaperChanged,
                                &TerminalPreferences::profileBackgroundImageAcrossWindowChanged,
                                &TerminalPreferences::showMenuBarChanged,
                                &TerminalPreferences::startInFocusModeChanged,
                                &TerminalPreferences::quickSelectPatternsChanged,
                                &TerminalPreferences::paddingChanged,
                                &TerminalPreferences::tabBarPositionChanged,
                                &TerminalPreferences::tabWidthModeChanged,
                                &TerminalPreferences::newTabPositionChanged,
                                &TerminalPreferences::showTabsFullscreenChanged,
                                &TerminalPreferences::showTerminalTitleInTitlebarChanged,
                                &TerminalPreferences::useAcrylicInTabRowChanged,
                                &TerminalPreferences::autoHideTabBarChanged,
                                &TerminalPreferences::showTabStatusIconsChanged,
                                &TerminalPreferences::showPaneHeadersChanged,
                                &TerminalPreferences::showKeyToolBarChanged,
                                &TerminalPreferences::showScrollBarChanged,
                                &TerminalPreferences::autoHideScrollBarChanged,
                                &TerminalPreferences::useCustomWindowSizeChanged,
                                &TerminalPreferences::windowColumnsChanged,
                                &TerminalPreferences::windowRowsChanged,
                                &TerminalPreferences::scrollbackLinesChanged,
                                &TerminalPreferences::sixelScrollsRightChanged,
                                &TerminalPreferences::silenceSecondsChanged,
                                &TerminalPreferences::titleFormatChanged,
                                &TerminalPreferences::remoteTitleFormatChanged,
                                &TerminalPreferences::screenTitleModeChanged,
                                &TerminalPreferences::windowTitleFromApplicationChanged,
                                &TerminalPreferences::cursorStyleChanged,
                                &TerminalPreferences::cursorBlinkingChanged,
                                &TerminalPreferences::openNewInstancesInTabsChanged,
                                &TerminalPreferences::quickTerminalScreenChanged,
                                &TerminalPreferences::quickTerminalWidthPercentChanged,
                                &TerminalPreferences::quickTerminalHeightPercentChanged,
                                &TerminalPreferences::quickTerminalHideOnFocusLossChanged,
                                &TerminalPreferences::restoreLastLayoutOnStartupChanged,
                                &TerminalPreferences::keyModeTimeoutMsChanged,
                                &TerminalPreferences::customKeyboardModesChanged,
                                &TerminalPreferences::paneLayoutTemplatesChanged,
                                &TerminalPreferences::shortcutReleaseBindingsChanged,
                                &TerminalPreferences::confirmCloseRunningChanged,
                                &TerminalPreferences::confirmCloseAllTabsChanged,
                                &TerminalPreferences::alwaysOnTopChanged,
                                &TerminalPreferences::confirmMultilinePasteChanged,
                                &TerminalPreferences::promptConvertTabsToSpacesChanged,
                                &TerminalPreferences::copyOnSelectChanged,
                                &TerminalPreferences::visualBellChanged,
                                &TerminalPreferences::notifyOnBellChanged,
                                &TerminalPreferences::notifyOnActivityChanged,
                                &TerminalPreferences::notifyOnSilenceChanged,
                                &TerminalPreferences::notifyOnOutputWatchChanged,
                                &TerminalPreferences::notifyOnProcessExitChanged,
                                &TerminalPreferences::notifyOnCommandFailureChanged,
                                &TerminalPreferences::notifyOnCommandCompletionChanged,
                                &TerminalPreferences::notifyWhileFocusedChanged,
                                &TerminalPreferences::requireCtrlForLinksChanged};

    for (const auto signal : changeSignals) {
        // Every entry is a typed signal; Clazy cannot resolve the loop variable.
        connect(this, signal, this, &TerminalSettings::defaultsStateChanged); // clazy:exclude=connect-non-signal
    }

    connect(this, &TerminalPreferences::useSystemFontChanged, this, &TerminalPreferences::fontFamilyChanged);
    connect(this, &TerminalPreferences::useSystemFontChanged, this, &TerminalPreferences::fontPointSizeChanged);
    connect(this, &TerminalSettings::fixedWidthFontsChanged, this, &TerminalPreferences::fontFamilyChanged);
    connect(this, &TerminalPreferences::fontFamilyChanged, this, &TerminalSettings::terminalFontChanged);
    connect(this, &TerminalPreferences::fontPointSizeChanged, this, &TerminalSettings::terminalFontChanged);
    connect(this, &TerminalPreferences::fontOptionsChanged, this, &TerminalSettings::terminalFontChanged);
    connect(this, &TerminalPreferences::colorSchemeChanged, this, &TerminalSettings::activeColorSchemeChanged);
    connect(this, &TerminalPreferences::lightColorSchemeChanged, this, &TerminalSettings::activeColorSchemeChanged);
    connect(this, &TerminalPreferences::darkColorSchemeChanged, this, &TerminalSettings::activeColorSchemeChanged);
    connect(qGuiApp->styleHints(), &QStyleHints::colorSchemeChanged, this, &TerminalSettings::activeColorSchemeChanged);

    read();
    readPalettePins();
    readRecentColorSchemes();
    m_watcher = KConfigWatcher::create(sharedConfig());
    connect(m_watcher.data(), &KConfigWatcher::configChanged, this, [this] {
        read();
        readPalettePins();
        readRecentColorSchemes();
        Q_EMIT defaultsStateChanged();
    });
}

namespace {
constexpr qsizetype MaxPalettePins = 32;
constexpr qsizetype MaxRecentColorSchemes = 8;
bool validPaletteId(const QString &id)
{
    // Persist identities only: built-in action object names and stable
    // preset IDs and hashed macro names, never query text, labels, terminal input or output.
    static const QRegularExpression pattern(QStringLiteral("^(?:[A-Za-z][A-Za-z0-9_]{0,95}|preset:[A-Za-z0-9_-]{1,100}|macro:[a-f0-9]{64})$"));
    return pattern.match(id).hasMatch();
}
}

void TerminalSettings::readPalettePins()
{
    const KConfigGroup group(sharedConfig(), QStringLiteral("ActionPalette"));
    QStringList pins;
    for (const auto &id : group.readEntry("PinnedActions", QStringList{})) {
        if (pins.size() >= MaxPalettePins) break;
        if (validPaletteId(id) && !pins.contains(id)) pins.append(id);
    }
    if (pins == m_palettePins) return;
    m_palettePins = pins;
    Q_EMIT palettePinsChanged();
}

void TerminalSettings::readRecentColorSchemes()
{
    const KConfigGroup group(sharedConfig(), QStringLiteral("Appearance"));
    QStringList recent;
    for (const auto &id : group.readEntry("RecentColorSchemes", QStringList{})) {
        if (recent.size() >= MaxRecentColorSchemes) break;
        if (isValidTerminalPalette(id) && !recent.contains(id)) recent.append(id);
    }
    if (recent == m_recentColorSchemes) return;
    m_recentColorSchemes = recent;
    Q_EMIT recentColorSchemesChanged();
}

bool TerminalSettings::rememberColorScheme(const QString &id)
{
    if (!isValidTerminalPalette(id)) return false;

    auto recent = m_recentColorSchemes;
    recent.removeAll(id);
    recent.prepend(id);
    while (recent.size() > MaxRecentColorSchemes) recent.removeLast();
    if (recent == m_recentColorSchemes) return true;

    KConfigGroup group(sharedConfig(), QStringLiteral("Appearance"));
    if (group.isEntryImmutable(QStringLiteral("RecentColorSchemes"))) return false;
    const auto previous = m_recentColorSchemes;
    group.writeEntry("RecentColorSchemes", recent, KConfig::Persistent | KConfig::Notify);
    if (!syncConfig(*sharedConfig())) {
        group.writeEntry("RecentColorSchemes", previous, KConfig::Persistent);
        return false;
    }

    m_recentColorSchemes = recent;
    Q_EMIT recentColorSchemesChanged();
    return true;
}

bool TerminalSettings::applyColorSchemePreview()
{
    if (m_previewColorScheme.isEmpty() || !canApplyColorSchemePreview()) return false;

    const auto appearance = qGuiApp->styleHints()->colorScheme();
    if (appearance == Qt::ColorScheme::Light) {
        setLightColorScheme(m_previewColorScheme);
    } else if (appearance == Qt::ColorScheme::Dark) {
        setDarkColorScheme(m_previewColorScheme);
    } else {
        setColorScheme(m_previewColorScheme);
    }
    setPreviewColorScheme({});
    return true;
}

bool TerminalSettings::writePalettePins(const QStringList &pins)
{
    KConfigGroup group(sharedConfig(), QStringLiteral("ActionPalette"));
    if (group.isEntryImmutable("PinnedActions")) return false;
    group.writeEntry("PinnedActions", pins, KConfig::Persistent | KConfig::Notify);
    if (!syncConfig(*sharedConfig())) {
        group.writeEntry("PinnedActions", m_palettePins, KConfig::Persistent);
        return false;
    }
    if (m_palettePins != pins) {
        m_palettePins = pins;
        Q_EMIT palettePinsChanged();
    }
    return true;
}

bool TerminalSettings::setPalettePinned(const QString &actionId, bool pinned)
{
    if (!validPaletteId(actionId)) return false;
    auto pins = m_palettePins;
    if (pinned) {
        if (pins.contains(actionId)) return true;
        if (pins.size() >= MaxPalettePins) return false;
        pins.append(actionId);
    } else if (!pins.removeAll(actionId)) {
        return true;
    }
    return writePalettePins(pins);
}

bool TerminalSettings::clearPalettePins()
{
    return m_palettePins.isEmpty() || writePalettePins({});
}

void TerminalSettings::usrRead()
{
    if (TerminalPreferences::keyModeTimeoutMs() < 250 || TerminalPreferences::keyModeTimeoutMs() > 10000) {
        TerminalPreferences::setKeyModeTimeoutMs(std::clamp(TerminalPreferences::keyModeTimeoutMs(), 250, 10000));
    }

    if (!std::isfinite(TerminalPreferences::fontPointSize())) {
        TerminalPreferences::setFontPointSize(defaultFontPointSizeValue());
    }

    if (!std::isfinite(TerminalPreferences::backgroundOpacity())) {
        TerminalPreferences::setBackgroundOpacity(defaultBackgroundOpacityValue());
    }

    if (!titleFormatError(TerminalPreferences::titleFormat()).isEmpty()) {
        TerminalPreferences::setTitleFormat(defaultTitleFormatValue());
    }

    if (!titleFormatError(TerminalPreferences::remoteTitleFormat()).isEmpty()) {
        TerminalPreferences::setRemoteTitleFormat(defaultRemoteTitleFormatValue());
    }

    if (!SettingsConstraints::isValidCursorStyle(TerminalPreferences::cursorStyle())) {
        TerminalPreferences::setCursorStyle(defaultCursorStyleValue());
    }

    if (TerminalPreferences::quickTerminalScreen() != QLatin1String("active")
        && TerminalPreferences::quickTerminalScreen() != QLatin1String("pointer")
        && TerminalPreferences::quickTerminalScreen() != QLatin1String("primary")) {
        TerminalPreferences::setQuickTerminalScreen(QStringLiteral("active"));
    }

    if (TerminalPreferences::scrollbackLines() < -1) {
        TerminalPreferences::setScrollbackLines(0);
    }

    const int quickPasteChunkBytes{TerminalPreferences::quickPasteChunkBytes()};
    if (quickPasteChunkBytes < SettingsConstraints::MinimumQuickPasteChunkBytes
        || quickPasteChunkBytes > SettingsConstraints::MaximumQuickPasteChunkBytes) {
        TerminalPreferences::setQuickPasteChunkBytes(std::clamp(quickPasteChunkBytes,
                                                                SettingsConstraints::MinimumQuickPasteChunkBytes,
                                                                SettingsConstraints::MaximumQuickPasteChunkBytes));
    }
    const int quickPasteDelayMs{TerminalPreferences::quickPasteDelayMs()};
    if (quickPasteDelayMs < SettingsConstraints::MinimumQuickPasteDelayMs
        || quickPasteDelayMs > SettingsConstraints::MaximumQuickPasteDelayMs) {
        TerminalPreferences::setQuickPasteDelayMs(std::clamp(quickPasteDelayMs,
                                                             SettingsConstraints::MinimumQuickPasteDelayMs,
                                                             SettingsConstraints::MaximumQuickPasteDelayMs));
    }
    const int slowPasteChunkBytes{TerminalPreferences::slowPasteChunkBytes()};
    if (slowPasteChunkBytes < SettingsConstraints::MinimumSlowPasteChunkBytes
        || slowPasteChunkBytes > SettingsConstraints::MaximumSlowPasteChunkBytes) {
        TerminalPreferences::setSlowPasteChunkBytes(std::clamp(slowPasteChunkBytes,
                                                               SettingsConstraints::MinimumSlowPasteChunkBytes,
                                                               SettingsConstraints::MaximumSlowPasteChunkBytes));
    }
    const int slowPasteDelayMs{TerminalPreferences::slowPasteDelayMs()};
    if (slowPasteDelayMs < SettingsConstraints::MinimumSlowPasteDelayMs
        || slowPasteDelayMs > SettingsConstraints::MaximumSlowPasteDelayMs) {
        TerminalPreferences::setSlowPasteDelayMs(std::clamp(slowPasteDelayMs,
                                                            SettingsConstraints::MinimumSlowPasteDelayMs,
                                                            SettingsConstraints::MaximumSlowPasteDelayMs));
    }
}

QString TerminalSettings::fontFamily() const
{
    const QString family{TerminalPreferences::fontFamily()};

    return useSystemFont() || !isFixedWidthFamily(family) ? QFontDatabase::systemFont(QFontDatabase::FixedFont).family() : family;
}

qreal TerminalSettings::fontPointSize() const
{
    const qreal size{TerminalPreferences::fontPointSize()};

    if (!useSystemFont() && std::isfinite(size) && size != 0) {
        return std::clamp(size, SettingsConstraints::MinimumFontPointSize, SettingsConstraints::MaximumFontPointSize);
    }

    const QFont systemFont{QFontDatabase::systemFont(QFontDatabase::FixedFont)};

    return systemFont.pointSizeF() > 0 ? systemFont.pointSizeF() : QFontInfo(systemFont).pointSizeF();
}

QFont TerminalSettings::terminalFont() const
{
    QFont font = useSystemFont() ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QFont{fontFamily()};
    font.setPointSizeF(fontPointSize());
    parseFontOptions(fontOptions(), &font);

    return font;
}

bool TerminalSettings::validFontOptions(const QString &options) const
{
    return parseFontOptions(options);
}

QString TerminalSettings::quickSelectPatternsError(const QString &patterns) const
{
    if (patterns.size() > 4096) {
        return i18n("Quick Select patterns must fit within 4096 characters.");
    }

    const auto lines = patterns.split(QLatin1Char('\n'));
    int count{0};
    for (qsizetype index{0}; index < lines.size(); ++index) {
        QString pattern{lines.at(index)};
        if (pattern.endsWith(QLatin1Char('\r'))) {
            pattern.chop(1);
        }
        if (pattern.trimmed().isEmpty()) {
            continue;
        }
        if (++count > 16) {
            return i18n("Use at most 16 custom Quick Select patterns.");
        }
        if (pattern.size() > 128) {
            return i18n("Quick Select pattern on line %1 is longer than 128 characters.", index + 1);
        }

        const QRegularExpression expression{QStringLiteral("(*LIMIT_MATCH=25000)(*LIMIT_DEPTH=64)(?:") + pattern + QLatin1Char(')')};
        if (!expression.isValid()) {
            return i18n("Quick Select pattern on line %1 is invalid: %2", index + 1, expression.errorString());
        }
    }
    return {};
}

qreal TerminalSettings::backgroundOpacity() const
{
    const qreal value{TerminalPreferences::backgroundOpacity()};

    return std::isfinite(value) ? value : defaultBackgroundOpacityValue();
}

int TerminalSettings::scrollbackLines() const
{
    const int value{TerminalPreferences::scrollbackLines()};

    return value < -1 ? 0 : value;
}

bool TerminalSettings::sixelScrollsRight() const
{
    return TerminalPreferences::sixelScrollsRight();
}

QString TerminalSettings::titleFormat() const
{
    const QString format{TerminalPreferences::titleFormat()};

    return titleFormatError(format).isEmpty() ? format : defaultTitleFormatValue();
}

QString TerminalSettings::remoteTitleFormat() const
{
    const QString format{TerminalPreferences::remoteTitleFormat()};

    return titleFormatError(format).isEmpty() ? format : defaultRemoteTitleFormatValue();
}

QString TerminalSettings::cursorStyle() const
{
    const QString style{TerminalPreferences::cursorStyle()};

    return SettingsConstraints::isValidCursorStyle(style) ? style : defaultCursorStyleValue();
}

QString TerminalSettings::titleFormatError(const QString &value) const
{
    return formatTitle(value).error;
}

QString TerminalSettings::previewTitleFormat(const QString &value, bool remote) const
{
    const auto result = formatTitle(value,
                                    {i18nc("@info title format preview", "Shell"),
                                     QStringLiteral("/home/user/project"),
                                     QStringLiteral("user"),
                                     remote ? QStringLiteral("server.example.org") : QStringLiteral("host"),
                                     remote ? QStringLiteral("top") : QStringLiteral("bash"),
                                     QStringLiteral("/home/user")});

    return result.error.isEmpty() ? result.text : QString{};
}

void TerminalSettings::setTitleFormat(const QString &value)
{
    if (titleFormatError(value).isEmpty()) {
        TerminalPreferences::setTitleFormat(value);
    }
}

void TerminalSettings::setRemoteTitleFormat(const QString &value)
{
    if (titleFormatError(value).isEmpty()) {
        TerminalPreferences::setRemoteTitleFormat(value);
    }
}

QStringList TerminalSettings::fixedWidthFonts() const
{
    if (!m_fixedWidthFonts.isEmpty()) {
        return m_fixedWidthFonts;
    }

    const auto families = QFontDatabase::families();

    for (const QString &family : families) {
        if (QFontDatabase::isFixedPitch(family)) {
            m_fixedWidthFonts.append(family);
        }
    }

    const QString systemFamily{QFontDatabase::systemFont(QFontDatabase::FixedFont).family()};

    if (!m_fixedWidthFonts.contains(systemFamily)) {
        m_fixedWidthFonts.prepend(systemFamily);
    }

    return m_fixedWidthFonts;
}

void TerminalSettings::setUseSystemFont(bool value)
{
    if (value == useSystemFont() || isUseSystemFontImmutable()) {
        return;
    }

    if (!value) {
        // Save the system font on first opt-out, then preserve the user's font across toggles.
        if (!isFixedWidthFamily(TerminalPreferences::fontFamily())) {
            TerminalPreferences::setFontFamily(fontFamily());
        }

        const qreal size{TerminalPreferences::fontPointSize()};

        if (!std::isfinite(size) || size == 0) {
            TerminalPreferences::setFontPointSize(
                std::clamp(fontPointSize(), SettingsConstraints::MinimumFontPointSize, SettingsConstraints::MaximumFontPointSize));
        }
    }

    TerminalPreferences::setUseSystemFont(value);
}

void TerminalSettings::setFontFamily(const QString &value)
{
    if (!isFixedWidthFamily(value) || isFontFamilyImmutable() || (useSystemFont() && isUseSystemFontImmutable())) {
        return;
    }

    TerminalPreferences::setFontFamily(value);
    setUseSystemFont(false);
}

void TerminalSettings::setFontPointSize(qreal value)
{
    if (!std::isfinite(value) || isFontPointSizeImmutable() || (useSystemFont() && isUseSystemFontImmutable())) {
        return;
    }

    TerminalPreferences::setFontPointSize(std::clamp(value, SettingsConstraints::MinimumFontPointSize, SettingsConstraints::MaximumFontPointSize));
    setUseSystemFont(false);
}

void TerminalSettings::invalidateFixedWidthFonts()
{
    m_fixedWidthFonts.clear();
    Q_EMIT fixedWidthFontsChanged();
}

bool TerminalSettings::eventFilter(QObject *object, QEvent *event)
{
    if (object == qGuiApp && (event->type() == QEvent::ApplicationFontChange || event->type() == QEvent::ThemeChange)) {
        invalidateFixedWidthFonts();
        Q_EMIT fontPointSizeChanged();
    }

    return TerminalPreferences::eventFilter(object, event);
}

void TerminalSettings::setColorScheme(const QString &value)
{
    if (isValidTerminalPalette(value)) {
        TerminalPreferences::setColorScheme(value);
    }
}

QString TerminalSettings::activeColorScheme() const
{
    return resolveColorScheme(lightColorScheme(), darkColorScheme(), colorScheme());
}

bool TerminalSettings::canApplyColorSchemePreview() const
{
    if (isColorSchemeImmutable()) return false;

    const auto appearance = qGuiApp->styleHints()->colorScheme();
    if (appearance == Qt::ColorScheme::Light) return !isLightColorSchemeImmutable();
    if (appearance == Qt::ColorScheme::Dark) return !isDarkColorSchemeImmutable();
    return true;
}

QString TerminalSettings::resolveColorScheme(const QString &light, const QString &dark, const QString &fallback) const
{
    if (!m_previewColorScheme.isEmpty()) return m_previewColorScheme;
    const auto systemScheme = qGuiApp->styleHints()->colorScheme();
    if (systemScheme == Qt::ColorScheme::Light && !light.isEmpty()) return light;
    if (systemScheme == Qt::ColorScheme::Dark && !dark.isEmpty()) return dark;
    return fallback;
}

void TerminalSettings::setLightColorScheme(const QString &value)
{
    if ((value.isEmpty() || isValidTerminalPalette(value)) && !isColorSchemeImmutable() && !isLightColorSchemeImmutable()) {
        TerminalPreferences::setLightColorScheme(value);
    }
}

void TerminalSettings::setDarkColorScheme(const QString &value)
{
    if ((value.isEmpty() || isValidTerminalPalette(value)) && !isColorSchemeImmutable() && !isDarkColorSchemeImmutable()) {
        TerminalPreferences::setDarkColorScheme(value);
    }
}

void TerminalSettings::setPreviewColorScheme(const QString &value)
{
    if ((!value.isEmpty() && !isValidTerminalPalette(value)) || m_previewColorScheme == value) return;
    m_previewColorScheme = value;
    Q_EMIT activeColorSchemeChanged();
}

void TerminalSettings::setScrollbackLines(int value)
{
    TerminalPreferences::setScrollbackLines(value < -1 ? 0 : value);
}

void TerminalSettings::setSixelScrollsRight(bool enabled)
{
    TerminalPreferences::setSixelScrollsRight(enabled);
}

QString TerminalSettings::saveCustomKeyboardModes(const QVariantList &modes)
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
    static const QSet<QString> supportedUnknownKeyPolicies{
        QStringLiteral("beep"), QStringLiteral("ignore"), QStringLiteral("end"),
        QStringLiteral("passthrough"), QStringLiteral("passthrough_and_end"),
    };
    if (modes.size() > 16) {
        return i18n("Keep at most 16 custom shortcut modes.");
    }

    QJsonArray normalizedModes;
    QSet<QString> allModeIds;
    for (const QVariant &value : modes) {
        const QString id = value.toMap().value(QStringLiteral("id")).toString().trimmed();
        if (!id.isEmpty()) {
            allModeIds.insert(id);
        }
    }
    QSet<QString> ids;
    QSet<QString> names;
    QSet<QString> entryKeys;
    for (const QVariant &value : modes) {
        const QVariantMap mode = value.toMap();
        const QString id = mode.value(QStringLiteral("id")).toString().trimmed();
        const QString name = mode.value(QStringLiteral("name")).toString().trimmed();
        const QString entryShortcutText = mode.value(QStringLiteral("entryShortcut")).toString().trimmed();
        const int timeoutMs = mode.value(QStringLiteral("timeoutMs")).toInt();
        if (id.isEmpty() || id.size() > 64 || id.contains(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]"))) || ids.contains(id)) {
            return i18n("Each shortcut mode needs a unique identifier.");
        }
        if (name.isEmpty() || name.size() > 64 || name.contains(QLatin1Char('\n')) || name.contains(QLatin1Char('\r'))
            || names.contains(name.toCaseFolded())) {
            return i18n("Shortcut mode names must be unique and contain at most 64 characters.");
        }
        if (entryShortcutText.size() > 256) {
            return i18n("Shortcut mode entry sequences must contain at most four strokes.");
        }
        const QKeySequence entryShortcut = QKeySequence::fromString(entryShortcutText, QKeySequence::PortableText);
        const QString normalizedEntryShortcut = entryShortcut.toString(QKeySequence::PortableText);
        const QString entryMatchMode = mode.value(QStringLiteral("entryMatchMode")).toString().isEmpty()
            ? QStringLiteral("logical") : mode.value(QStringLiteral("entryMatchMode")).toString();
        if (entryShortcut.isEmpty() || entryShortcut.count() > 4 || normalizedEntryShortcut.isEmpty()
            || (entryMatchMode != QLatin1String("logical") && entryMatchMode != QLatin1String("physical"))) {
            return i18n("Each shortcut mode needs a unique entry sequence of one to four strokes.");
        }
        QString entryKey = QStringLiteral("logical:") + normalizedEntryShortcut;
        QJsonArray normalizedEntryPhysicalStrokes;
        if (entryMatchMode == QLatin1String("physical")) {
            const QVariantList physicalStrokes = mode.value(QStringLiteral("entryPhysicalStrokes")).toList();
            if (physicalStrokes.size() != entryShortcut.count()) {
                return i18n("A physical mode entry needs one captured scan code for each stroke.");
            }
            QStringList physicalIdentity;
            const int allowedModifiers = (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier | Qt::KeypadModifier
                                          | Qt::GroupSwitchModifier)
                                             .toInt();
            for (const QVariant &strokeValue : physicalStrokes) {
                const QVariantMap stroke = strokeValue.toMap();
                const quint64 nativeScanCode = stroke.value(QStringLiteral("nativeScanCode")).toULongLong();
                const int modifiers = stroke.value(QStringLiteral("modifiers")).toInt();
                if (nativeScanCode == 0 || nativeScanCode > std::numeric_limits<quint32>::max() || modifiers < 0
                    || (modifiers & ~allowedModifiers) != 0) {
                    return i18n("Every physical mode-entry stroke needs a captured scan code and supported modifiers.");
                }
                physicalIdentity.push_back(QStringLiteral("%1:%2").arg(nativeScanCode).arg(modifiers));
                normalizedEntryPhysicalStrokes.append(QJsonObject{{QStringLiteral("nativeScanCode"), static_cast<qint64>(nativeScanCode)},
                                                                  {QStringLiteral("modifiers"), modifiers}});
            }
            entryKey = QStringLiteral("physical:") + physicalIdentity.join(QLatin1Char(','));
        }
        if (entryKeys.contains(entryKey)) {
            return i18n("Each shortcut mode needs a unique logical or captured physical entry sequence.");
        }
        if (timeoutMs < 0) {
            return i18n("Shortcut mode timeouts must be disabled or a positive number of milliseconds.");
        }
        const QString activationPolicy = mode.value(QStringLiteral("activationPolicy")).toString().isEmpty()
            ? QStringLiteral("replace") : mode.value(QStringLiteral("activationPolicy")).toString();
        if (activationPolicy != QLatin1String("replace") && activationPolicy != QLatin1String("stack")) {
            return i18n("Shortcut mode activation must replace the current mode or stack on it.");
        }
        const QString unknownKeyPolicy = mode.value(QStringLiteral("unknownKeyPolicy")).toString().isEmpty()
            ? QStringLiteral("passthrough") : mode.value(QStringLiteral("unknownKeyPolicy")).toString();
        if (!supportedUnknownKeyPolicies.contains(unknownKeyPolicy)) {
            return i18n("Shortcut mode unknown-key behavior must beep, ignore, end, pass through, or pass through and end.");
        }
        const QVariantList bindings = mode.value(QStringLiteral("bindings")).toList();
        if (bindings.isEmpty() || bindings.size() > 32) {
            return i18n("Each custom shortcut mode needs between one and 32 bindings.");
        }
        const QVariantList presetNameValues = mode.value(QStringLiteral("presetNames")).toList();
        if (presetNameValues.size() > 16) {
            return i18n("A shortcut mode can target at most 16 launch profiles.");
        }
        QStringList presetNames;
        QSet<QString> uniquePresetNames;
        for (const QVariant &presetNameValue : presetNameValues) {
            const QString presetName = presetNameValue.toString().trimmed();
            if (presetName.isEmpty() || presetName.size() > 128 || uniquePresetNames.contains(presetName.toCaseFolded())) {
                return i18n("Shortcut mode profile names must be unique and contain at most 128 characters.");
            }
            presetNames.push_back(presetName);
            uniquePresetNames.insert(presetName.toCaseFolded());
        }

        QJsonArray normalizedBindings;
        QSet<QString> bindingKeys;
        for (const QVariant &bindingValue : bindings) {
            const QVariantMap binding = bindingValue.toMap();
            const QString shortcutText = binding.value(QStringLiteral("shortcut")).toString().trimmed();
            if (shortcutText.size() > 256) {
                return i18n("Mode binding sequences must contain at most four strokes.");
            }
            const QKeySequence shortcut = QKeySequence::fromString(shortcutText, QKeySequence::PortableText);
            const QString normalizedShortcut = shortcut.toString(QKeySequence::PortableText);
            const QString matchMode = binding.value(QStringLiteral("matchMode")).toString().isEmpty()
                ? QStringLiteral("logical") : binding.value(QStringLiteral("matchMode")).toString();
            if (shortcut.isEmpty() || shortcut.count() > 4 || normalizedShortcut.isEmpty()
                || (matchMode != QLatin1String("logical") && matchMode != QLatin1String("physical"))) {
                return i18n("Mode bindings need unique key sequences of one to four strokes.");
            }
            QString bindingKey = QStringLiteral("logical:") + normalizedShortcut;
            QJsonArray normalizedPhysicalStrokes;
            if (matchMode == QLatin1String("physical")) {
                const QVariantList physicalStrokes = binding.value(QStringLiteral("physicalStrokes")).toList();
                if (physicalStrokes.size() != shortcut.count()) {
                    return i18n("A physical shortcut binding needs one captured scan code for each stroke.");
                }
                QStringList physicalIdentity;
                const int allowedModifiers = (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier | Qt::KeypadModifier
                                              | Qt::GroupSwitchModifier)
                                                 .toInt();
                for (const QVariant &strokeValue : physicalStrokes) {
                    const QVariantMap stroke = strokeValue.toMap();
                    const quint64 nativeScanCode = stroke.value(QStringLiteral("nativeScanCode")).toULongLong();
                    const int modifiers = stroke.value(QStringLiteral("modifiers")).toInt();
                    if (nativeScanCode == 0 || nativeScanCode > std::numeric_limits<quint32>::max() || modifiers < 0
                        || (modifiers & ~allowedModifiers) != 0) {
                        return i18n("Every physical shortcut stroke needs a captured scan code and supported modifiers.");
                    }
                    physicalIdentity.push_back(QStringLiteral("%1:%2").arg(nativeScanCode).arg(modifiers));
                    normalizedPhysicalStrokes.append(QJsonObject{{QStringLiteral("nativeScanCode"), static_cast<qint64>(nativeScanCode)},
                                                                 {QStringLiteral("modifiers"), modifiers}});
                }
                bindingKey = QStringLiteral("physical:") + physicalIdentity.join(QLatin1Char(','));
            }
            if (bindingKeys.contains(bindingKey)) {
                return i18n("Mode bindings need unique logical sequences or captured physical key sequences.");
            }
            bindingKeys.insert(bindingKey);
            QVariantList actions = binding.value(QStringLiteral("actions")).toList();
            if (actions.isEmpty()) {
                QVariantMap action{{QStringLiteral("actionId"), binding.value(QStringLiteral("actionId")).toString()}};
                for (const QString &field : {QStringLiteral("text"), QStringLiteral("forwardKey")}) {
                    if (binding.contains(field)) {
                        action.insert(field, binding.value(field));
                    }
                }
                actions.push_back(action);
            }
            if (actions.isEmpty() || actions.size() > 16) {
                return i18n("Each shortcut binding needs between one and 16 ordered actions.");
            }
            QJsonArray normalizedActions;
            for (const QVariant &actionValue : actions) {
                const QVariantMap action = actionValue.toMap();
                const QString actionId = action.value(QStringLiteral("actionId")).toString();
                if (!supportedActions.contains(actionId)) {
                    return i18n("A custom shortcut mode refers to an unsupported action.");
                }
                QJsonObject normalizedAction{{QStringLiteral("actionId"), actionId}};
                if (actionId == QLatin1String("terminal_send_text")) {
                    const QString text = action.value(QStringLiteral("text")).toString();
                    if (text.isEmpty() || text.size() > 512 || text.contains(QLatin1Char('\r')) || text.contains(QLatin1Char('\n'))
                        || text.contains(QChar::Null)) {
                        return i18n("Text bindings must contain 1 to 512 characters and cannot include Enter or line breaks.");
                    }
                    normalizedAction.insert(QStringLiteral("text"), text);
                } else if (actionId == QLatin1String("terminal_send_key")) {
                    const QString forwardKeyText = action.value(QStringLiteral("forwardKey")).toString().trimmed();
                    if (forwardKeyText.size() > 128 || forwardKeyText.count(QLatin1Char(',')) > 3) {
                        return i18n("A forwarded key sequence can contain one to four strokes.");
                    }
                    const QKeySequence forwardKey = QKeySequence::fromString(forwardKeyText, QKeySequence::PortableText);
                    if (forwardKey.count() < 1 || forwardKey.count() > 4 || forwardKey.isEmpty()) {
                        return i18n("A forwarded key sequence can contain one to four strokes.");
                    }
                    normalizedAction.insert(QStringLiteral("forwardKey"), forwardKey.toString(QKeySequence::PortableText));
                }
                normalizedActions.append(normalizedAction);
            }
            QJsonObject normalizedBinding{{QStringLiteral("shortcut"), normalizedShortcut},
                                          {QStringLiteral("actions"), normalizedActions},
                                          {QStringLiteral("matchMode"), matchMode},
                                          {QStringLiteral("triggerOnRelease"), binding.value(QStringLiteral("triggerOnRelease")).toBool()},
                                          {QStringLiteral("shared"), binding.value(QStringLiteral("shared")).toBool()}};
            if (matchMode == QLatin1String("physical")) {
                normalizedBinding.insert(QStringLiteral("physicalStrokes"), normalizedPhysicalStrokes);
            }
            QString sharingPolicy = binding.value(QStringLiteral("sharingPolicy")).toString();
            if (sharingPolicy.isEmpty()) {
                sharingPolicy = binding.value(QStringLiteral("shared")).toBool() ? QStringLiteral("all") : QStringLiteral("none");
            }
            if (sharingPolicy != QLatin1String("none") && sharingPolicy != QLatin1String("all")
                && sharingPolicy != QLatin1String("selected") && sharingPolicy != QLatin1String("except")) {
                return i18n("Binding sharing must target every mode, selected modes, or all except selected modes.");
            }
            const QVariantList sharedModeIds = binding.value(QStringLiteral("sharedModeIds")).toList();
            if (sharedModeIds.size() > 16) {
                return i18n("A shared binding can name at most 16 shortcut modes.");
            }
            QSet<QString> normalizedSharedModeIds;
            QJsonArray sharedModeIdsJson;
            for (const QVariant &sharedModeValue : sharedModeIds) {
                const QString sharedModeId = sharedModeValue.toString();
                if (!allModeIds.contains(sharedModeId) || normalizedSharedModeIds.contains(sharedModeId)) {
                    return i18n("Shared bindings must reference unique existing shortcut modes.");
                }
                normalizedSharedModeIds.insert(sharedModeId);
                sharedModeIdsJson.append(sharedModeId);
            }
            if (sharingPolicy == QLatin1String("selected") && sharedModeIdsJson.isEmpty()) {
                return i18n("Choose at least one mode for a selected-mode binding.");
            }
            normalizedBinding.insert(QStringLiteral("sharingPolicy"), sharingPolicy);
            normalizedBinding.insert(QStringLiteral("sharedModeIds"), sharedModeIdsJson);
            normalizedBinding.insert(QStringLiteral("shared"), sharingPolicy == QLatin1String("all"));
            const QJsonObject firstAction = normalizedActions.first().toObject();
            normalizedBinding.insert(QStringLiteral("actionId"), firstAction.value(QStringLiteral("actionId")));
            if (firstAction.contains(QStringLiteral("text"))) {
                normalizedBinding.insert(QStringLiteral("text"), firstAction.value(QStringLiteral("text")));
            }
            if (firstAction.contains(QStringLiteral("forwardKey"))) {
                normalizedBinding.insert(QStringLiteral("forwardKey"), firstAction.value(QStringLiteral("forwardKey")));
            }
            normalizedBindings.append(normalizedBinding);
        }

        ids.insert(id);
        names.insert(name.toCaseFolded());
        entryKeys.insert(entryKey);
        QJsonObject normalizedMode{{QStringLiteral("id"), id},
                                   {QStringLiteral("name"), name},
                                   {QStringLiteral("entryShortcut"), normalizedEntryShortcut},
                                   {QStringLiteral("entryMatchMode"), entryMatchMode},
                                   {QStringLiteral("timeoutMs"), timeoutMs},
                                   {QStringLiteral("exitAfterAction"), mode.value(QStringLiteral("exitAfterAction")).toBool()},
                                   {QStringLiteral("activationPolicy"), activationPolicy},
                                   {QStringLiteral("unknownKeyPolicy"), unknownKeyPolicy},
                                   {QStringLiteral("presetNames"), QJsonArray::fromStringList(presetNames)},
                                   {QStringLiteral("bindings"), normalizedBindings}};
        if (entryMatchMode == QLatin1String("physical")) {
            normalizedMode.insert(QStringLiteral("entryPhysicalStrokes"), normalizedEntryPhysicalStrokes);
        }
        normalizedModes.append(normalizedMode);
    }

    const QString previous = customKeyboardModes();
    setCustomKeyboardModes(QString::fromUtf8(QJsonDocument{normalizedModes}.toJson(QJsonDocument::Compact)));
    if (!save()) {
        setCustomKeyboardModes(previous);
        return i18n("Could not save custom shortcut modes.");
    }
    return {};
}

QString TerminalSettings::savePaneLayoutTemplates(const QVariantList &templates)
{
    if (templates.size() > 32) {
        return i18n("Keep at most 32 saved pane layouts.");
    }

    QJsonArray normalizedTemplates;
    QSet<QString> names;
    for (const QVariant &value : templates) {
        const QVariantMap entry = value.toMap();
        const QString name = entry.value(QStringLiteral("name")).toString().trimmed();
        const QVariant layoutValue = entry.value(QStringLiteral("layout"));
        const QString layoutText = layoutValue.toString();
        const QString foldedName = name.toCaseFolded();
        if (name.isEmpty() || name.size() > 64 || name.contains(QLatin1Char('\n')) || name.contains(QLatin1Char('\r')) || name.contains(QChar::Null)) {
            return i18n("Saved pane layouts need a name of 1 to 64 characters without line breaks.");
        }
        if (names.contains(foldedName)) {
            return i18n("Saved pane layout names must be unique.");
        }
        if (layoutText.size() > 64 * 1024) {
            return i18n("A saved pane layout is empty or too large.");
        }

        QJsonObject layout;
        if (layoutValue.canConvert<QVariantMap>() && !layoutValue.toMap().isEmpty()) {
            layout = QJsonObject::fromVariantMap(layoutValue.toMap());
        } else {
            if (layoutText.isEmpty()) {
                return i18n("A saved pane layout is empty or too large.");
            }
            QJsonParseError parseError;
            const auto layoutDocument = QJsonDocument::fromJson(layoutText.toUtf8(), &parseError);
            if (parseError.error != QJsonParseError::NoError || !layoutDocument.isObject()) {
                return i18n("A saved pane layout is not valid JSON.");
            }
            layout = layoutDocument.object();
        }
        if (QJsonDocument(layout).toJson(QJsonDocument::Compact).size() > 64 * 1024) {
            return i18n("A saved pane layout is empty or too large.");
        }
        const int paneCount = layout.value(QStringLiteral("paneCount")).toInt(-1);
        const int version = layout.value(QStringLiteral("version")).toInt(-1);
        const auto root = layout.value(QStringLiteral("root"));
        if (version < 1 || version > 4 || (version >= 2 && !layout.value(QStringLiteral("stacked")).isBool())
            || (version >= 3 && (!layout.value(QStringLiteral("floatingPanesVisible")).isBool()
                || !layout.value(QStringLiteral("floatingPanes")).isArray()))
            || paneCount < 2 || paneCount > 256 || !root.isObject()) {
            return i18n("A saved pane layout has an unsupported version or pane count.");
        }

        QSet<int> paneIndices;
        qsizetype visitedNodes = 0;
        const qsizetype maxNodes{paneCount * 2 - 1};
        std::function<bool(const QJsonValue &, qsizetype)> validNode = [&](const QJsonValue &nodeValue, qsizetype depth) {
            if (!nodeValue.isObject() || depth > paneCount || ++visitedNodes > maxNodes) {
                return false;
            }
            const auto node = nodeValue.toObject();
            if (node.contains(QStringLiteral("pane"))) {
                const auto paneValue = node.value(QStringLiteral("pane"));
                if (!paneValue.isDouble()) {
                    return false;
                }
                const double paneIndex = paneValue.toDouble();
                if (!std::isfinite(paneIndex) || std::floor(paneIndex) != paneIndex || paneIndex < 0 || paneIndex >= paneCount) {
                    return false;
                }
                const int index = static_cast<int>(paneIndex);
                if (paneIndices.contains(index)) {
                    return false;
                }
                paneIndices.insert(index);
                return true;
            }

            const int orientation = node.value(QStringLiteral("orientation")).toInt(-1);
            const double ratio = node.value(QStringLiteral("ratio")).toDouble(std::numeric_limits<double>::quiet_NaN());
            const auto first = node.value(QStringLiteral("first"));
            const auto second = node.value(QStringLiteral("second"));
            return (orientation == static_cast<int>(Qt::Horizontal) || orientation == static_cast<int>(Qt::Vertical))
                && std::isfinite(ratio) && ratio > 0 && ratio < 1 && first.isObject() && second.isObject()
                && validNode(first, depth + 1) && validNode(second, depth + 1);
        };
        if (!validNode(root, 0) || paneIndices.size() != paneCount) {
            return i18n("A saved pane layout must use each pane exactly once in a valid split tree.");
        }
        if (version >= 3) {
            QSet<int> floatingIndices;
            QHash<QString, int> stackMembers;
            QHash<QString, QRectF> stackGeometry;
            for (const auto &floatingValue : layout.value(QStringLiteral("floatingPanes")).toArray()) {
                const auto floating = floatingValue.toObject();
                const auto paneValue = floating.value(QStringLiteral("pane"));
                const double paneIndex = paneValue.toDouble(std::numeric_limits<double>::quiet_NaN());
                const double x = floating.value(QStringLiteral("x")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const double y = floating.value(QStringLiteral("y")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const double width = floating.value(QStringLiteral("width")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const double height = floating.value(QStringLiteral("height")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const auto stack = floating.value(QStringLiteral("stack")).toString();
                if (!paneValue.isDouble() || !std::isfinite(paneIndex) || std::floor(paneIndex) != paneIndex
                    || paneIndex < 0 || paneIndex >= paneCount || floatingIndices.contains(static_cast<int>(paneIndex))
                    || !floating.value(QStringLiteral("pinned")).isBool() || !std::isfinite(x) || !std::isfinite(y)
                    || !std::isfinite(width) || !std::isfinite(height) || width < 0.2 || height < 0.2
                    || x < 0 || y < 0 || x + width > 1 || y + height > 1
                    || (version >= 4 && !floating.value(QStringLiteral("stack")).isString())
                    || (!stack.isEmpty() && QUuid(stack).isNull())
                    || (!stack.isEmpty() && stackGeometry.contains(stack)
                        && stackGeometry.value(stack) != QRectF{x, y, width, height})) {
                    return i18n("A saved floating pane needs a unique pane index and bounded position and size.");
                }
                if (!stack.isEmpty()) {
                    ++stackMembers[stack];
                    stackGeometry.insert(stack, QRectF{x, y, width, height});
                }
                floatingIndices.insert(static_cast<int>(paneIndex));
            }
            if (floatingIndices.size() >= paneCount
                || std::ranges::any_of(stackMembers, [](int count) { return count < 2; })) {
                return i18n("A saved pane layout must keep at least one pane tiled.");
            }
        }

        names.insert(foldedName);
        normalizedTemplates.append(QJsonObject{{QStringLiteral("name"), name},
                                               {QStringLiteral("layout"), layout}});
    }

    const QString previous = paneLayoutTemplates();
    setPaneLayoutTemplates(QString::fromUtf8(QJsonDocument{normalizedTemplates}.toJson(QJsonDocument::Compact)));
    if (!save()) {
        setPaneLayoutTemplates(previous);
        return i18n("Could not save pane layout templates.");
    }
    return {};
}

QString TerminalSettings::normalizeProfileKeyboardMappings(const QVariantList &mappings, QVariantList &normalizedMappings)
{
    normalizedMappings.clear();
    if (mappings.size() > 2048) {
        return i18n("Keep at most 2,048 profile key mappings.");
    }

    QHash<QString, int> mappingCountByPreset;
    QSet<QString> uniqueShortcuts;
    for (const QVariant &mappingValue : mappings) {
        const QVariantMap mapping = mappingValue.toMap();
        const QString presetName = mapping.value(QStringLiteral("presetName")).toString().trimmed();
        const QString shortcutText = mapping.value(QStringLiteral("shortcut")).toString().trimmed();
        const QString actionId = mapping.value(QStringLiteral("actionId")).toString();
        const QString matchMode = mapping.value(QStringLiteral("matchMode")).toString().isEmpty()
            ? QStringLiteral("logical") : mapping.value(QStringLiteral("matchMode")).toString();
        if (presetName.isEmpty() || presetName.size() > 128 || presetName.contains(QLatin1Char('\n')) || presetName.contains(QLatin1Char('\r'))) {
            return i18n("Profile key mappings need a launch profile name of at most 128 characters.");
        }
        if (++mappingCountByPreset[presetName.toCaseFolded()] > 32) {
            return i18n("Keep at most 32 key mappings per launch profile.");
        }
        if (shortcutText.size() > 256) {
            return i18n("Profile key sequences can contain at most four strokes.");
        }
        const QKeySequence shortcut = QKeySequence::fromString(shortcutText, QKeySequence::PortableText);
        const QString normalizedShortcut = shortcut.toString(QKeySequence::PortableText);
        if (matchMode != QLatin1String("logical") && matchMode != QLatin1String("physical")) {
            return i18n("Profile key mappings must match a logical shortcut or a captured physical key.");
        }
        if (shortcut.isEmpty() || shortcut.count() > 4 || normalizedShortcut.isEmpty()
            || (matchMode == QLatin1String("physical") && shortcut.count() != 1)) {
            return i18n("Profile key mappings need unique key sequences of one to four strokes per launch profile; physical mappings use one stroke.");
        }
        const quint64 nativeScanCode = matchMode == QLatin1String("physical") ? mapping.value(QStringLiteral("nativeScanCode")).toULongLong() : 0;
        const int modifiers = matchMode == QLatin1String("physical") ? mapping.value(QStringLiteral("modifiers")).toInt() : 0;
        const int allowedModifiers = (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier | Qt::KeypadModifier
                                      | Qt::GroupSwitchModifier)
                                         .toInt();
        if (matchMode == QLatin1String("physical")
            && (nativeScanCode == 0 || nativeScanCode > std::numeric_limits<quint32>::max() || modifiers < 0 || (modifiers & ~allowedModifiers) != 0)) {
            return i18n("A physical key mapping needs a captured native scan code and supported modifier keys.");
        }
        QString shortcutKey = presetName.toCaseFolded() + QLatin1Char('\n');
        if (matchMode == QLatin1String("physical")) {
            shortcutKey += QStringLiteral("physical:%1:%2").arg(nativeScanCode).arg(modifiers);
        } else {
            shortcutKey += QStringLiteral("logical:");
            shortcutKey += normalizedShortcut;
        }
        if (uniqueShortcuts.contains(shortcutKey)) {
            return i18n("Profile key mappings need unique key sequences of one to four strokes per launch profile.");
        }

        QVariantMap normalizedMapping{{QStringLiteral("presetName"), presetName},
                                       {QStringLiteral("shortcut"), normalizedShortcut},
                                       {QStringLiteral("matchMode"), matchMode},
                                       {QStringLiteral("actionId"), actionId}};
        if (matchMode == QLatin1String("physical")) {
            normalizedMapping.insert(QStringLiteral("nativeScanCode"), static_cast<qulonglong>(nativeScanCode));
            normalizedMapping.insert(QStringLiteral("modifiers"), modifiers);
        }
        if (mapping.contains(QStringLiteral("timeoutMs"))) {
            bool timeoutValid = false;
            const int timeoutMs = mapping.value(QStringLiteral("timeoutMs")).toInt(&timeoutValid);
            if (!timeoutValid || timeoutMs < 0) {
                return i18n("Profile key mapping timeout must be disabled or a positive number of milliseconds.");
            }
            normalizedMapping.insert(QStringLiteral("timeoutMs"), timeoutMs);
        }
        if (actionId == QLatin1String("terminal_send_text")) {
            const QString text = mapping.value(QStringLiteral("text")).toString();
            if (text.isEmpty() || text.size() > 512 || text.contains(QLatin1Char('\r')) || text.contains(QLatin1Char('\n'))
                || text.contains(QChar::Null)) {
                return i18n("Profile text mappings must contain 1 to 512 characters and cannot include Enter or line breaks.");
            }
            normalizedMapping.insert(QStringLiteral("text"), text);
        } else if (actionId == QLatin1String("terminal_send_key")) {
            const QString forwardKeyText = mapping.value(QStringLiteral("forwardKey")).toString().trimmed();
            if (forwardKeyText.size() > 128 || forwardKeyText.count(QLatin1Char(',')) > 3) {
                return i18n("A forwarded terminal key sequence can contain one to four strokes.");
            }
            const QKeySequence forwardKey = QKeySequence::fromString(forwardKeyText, QKeySequence::PortableText);
            if (forwardKey.isEmpty() || forwardKey.count() < 1 || forwardKey.count() > 4) {
                return i18n("A forwarded terminal key sequence can contain one to four strokes.");
            }
            normalizedMapping.insert(QStringLiteral("forwardKey"), forwardKey.toString(QKeySequence::PortableText));
        } else if (actionId != QLatin1String("terminal_ignore")) {
            return i18n("A profile key mapping refers to an unsupported terminal action.");
        }
        uniqueShortcuts.insert(shortcutKey);
        normalizedMappings.append(normalizedMapping);
    }
    return {};
}

QString TerminalSettings::saveProfileKeyboardMappings(const QVariantList &mappings)
{
    QVariantList normalizedMappings;
    if (const QString error = normalizeProfileKeyboardMappings(mappings, normalizedMappings); !error.isEmpty()) {
        return error;
    }
    QJsonArray normalizedJson;
    for (const QVariant &mapping : normalizedMappings) {
        normalizedJson.append(QJsonObject::fromVariantMap(mapping.toMap()));
    }

    const QString previous = profileKeyboardMappings();
    setProfileKeyboardMappings(QString::fromUtf8(QJsonDocument{normalizedJson}.toJson(QJsonDocument::Compact)));
    if (!save()) {
        setProfileKeyboardMappings(previous);
        return i18n("Could not save profile key mappings.");
    }
    return {};
}

void TerminalSettings::setBackgroundOpacity(qreal value)
{
    if (std::isfinite(value)) {
        TerminalPreferences::setBackgroundOpacity(value);
    }
}

void TerminalSettings::setCursorStyle(const QString &value)
{
    if (SettingsConstraints::isValidCursorStyle(value)) {
        TerminalPreferences::setCursorStyle(value);
    }
}

void TerminalSettings::resetAppearanceDefaults()
{
    resetGroupDefaults(QStringLiteral("Appearance"));
}

void TerminalSettings::resetTerminalDefaults()
{
    resetGroupDefaults(QStringLiteral("Terminal"));
}

void TerminalSettings::resetBehaviorDefaults()
{
    resetGroupDefaults(QStringLiteral("Behavior"));
}

bool TerminalSettings::canResetAppearance() const
{
    return canResetGroup(QStringLiteral("Appearance"));
}

bool TerminalSettings::canResetTerminal() const
{
    return canResetGroup(QStringLiteral("Terminal"));
}

bool TerminalSettings::canResetBehavior() const
{
    return canResetGroup(QStringLiteral("Behavior"));
}

bool TerminalSettings::desktopNotificationEnabled(const QString &event) const
{
    if (event == QLatin1String("bell")) return notifyOnBell();
    if (event == QLatin1String("activity")) return notifyOnActivity();
    if (event == QLatin1String("silence")) return notifyOnSilence();
    if (event == QLatin1String("output-watch")) return notifyOnOutputWatch();
    if (event == QLatin1String("process-exit")) return notifyOnProcessExit();
    if (event == QLatin1String("command-failure")) return notifyOnCommandFailure();
    if (event == QLatin1String("command-complete")) return notifyOnCommandCompletion();
    return true;
}

bool TerminalSettings::canResetGroup(const QString &name) const
{
    const auto preferences = items();

    return std::any_of(preferences.cbegin(), preferences.cend(), [&name](const KConfigSkeletonItem *item) {
        return item->group() == name && !item->isImmutable() && !item->isDefault();
    });
}

void TerminalSettings::resetGroupDefaults(const QString &name)
{
    const auto preferences = items();

    for (KConfigSkeletonItem *item : preferences) {
        if (item->group() == name && !item->isImmutable()) {
            item->setDefault();
        }
    }
}

}
