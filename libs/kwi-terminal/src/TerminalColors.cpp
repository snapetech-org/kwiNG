// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "TerminalColors.h"
#include <KColorUtils>
#include <KConfig>
#include <KConfigGroup>
#include <QFileInfo>
#include <QPalette>
#include <QStandardPaths>
#include <QStringList>
#include <algorithm>
#include <array>

namespace Kwi
{
namespace
{

QStringList terminalPalettePaths(QStringView id)
{
    const QString canonicalId{canonicalTerminalPaletteId(id)};
    id = canonicalId;
    const bool imported{id.startsWith(u"imported:")};
    const bool installed{id.startsWith(u"konsole:")};
    const bool user{id.startsWith(u"user:")};

    if (!imported && !installed && !user) {
        return {};
    }

    const QString filename{id.mid(imported ? 9 : user ? 5 : 8).toString()};

    if (filename.isEmpty() || filename.contains(QLatin1Char('/')) || filename.contains(QLatin1Char('\\'))
        || !filename.endsWith(QLatin1String(".colorscheme"))) {
        return {};
    }

    if (imported || user) {
        const QString path{QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/kwi/color-schemes/")
                           + (user ? QStringLiteral("user/") : QString{}) + filename};
        const QFileInfo file{path};

        return file.isFile() ? QStringList{path} : QStringList{};
    }

    auto paths = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("kwi/color-schemes/stock/") + filename);
    paths.append(QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("konsole/") + filename));

    return paths;
}

QVector<QRgb> defaultAnsiColors(const QColor &background)
{
    constexpr std::array<QRgb, 16> onDark{0xff2d2d2d,
                                          0xffff5d61,
                                          0xff2ac132,
                                          0xfffb8900,
                                          0xff48a0ff,
                                          0xffd774dc,
                                          0xff00bbcf,
                                          0xffd7d7d7,
                                          0xff989898,
                                          0xffff8989,
                                          0xff5ddb61,
                                          0xffffb836,
                                          0xff70b8ff,
                                          0xfff99afe,
                                          0xff00e2f5,
                                          0xffffffff};
    constexpr std::array<QRgb, 16> onLight{0xff000000,
                                           0xffad1c1c,
                                           0xff13681c,
                                           0xff864000,
                                           0xff2057ad,
                                           0xff8f2c95,
                                           0xff006873,
                                           0xffafafaf,
                                           0xff606060,
                                           0xffc83131,
                                           0xff188023,
                                           0xff996200,
                                           0xff216ad5,
                                           0xffad41b3,
                                           0xff007a85,
                                           0xffffffff};
    const bool light{KColorUtils::contrastRatio(background, Qt::black) > KColorUtils::contrastRatio(background, Qt::white)};
    QVector<QRgb> colors;
    colors.reserve(256);
    const auto basePalette = light ? onLight : onDark;
    for (const auto color : basePalette)
        colors.append(color);

    // Keep the standard xterm 256-color cube and grayscale ramp in every
    // scheme unless a source explicitly overrides those extended slots.
    constexpr std::array<int, 6> levels{0, 95, 135, 175, 215, 255};
    for (const int red : levels)
        for (const int green : levels)
            for (const int blue : levels)
                colors.append(qRgb(red, green, blue));
    for (int index = 0; index < 24; ++index) {
        const int gray = 8 + index * 10;
        colors.append(qRgb(gray, gray, gray));
    }

    // Aim for 5:1 contrast.
    constexpr std::array adjustable{1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14};
    const auto backgroundLuma = KColorUtils::luma(background);
    const auto base = backgroundLuma + 0.05;
    const auto limit = light ? std::max(0.015, base / 5 - 0.05) : std::min(0.75, base * 5 - 0.05);
    qreal amount{};

    for (const int index : adjustable) {
        const auto luma = KColorUtils::luma(QColor::fromRgb(colors[index]));
        amount = std::max(amount, light ? (luma - limit) / luma : (limit - luma) / (1 - luma));
    }

    if (amount > 0) {
        for (const int index : adjustable) {
            const auto color = QColor::fromRgb(colors[index]);
            colors[index] = (light ? KColorUtils::darken(color, amount) : KColorUtils::lighten(color, amount)).rgb();
        }
    }

    if (light) {
        // Give yellow and cyan more room between shades on lighter backgrounds.
        const auto gain = backgroundLuma * (0.08 + 0.07 * backgroundLuma);
        const auto brighten = [&colors, gain](int index, qreal weight) {
            const auto color = QColor::fromRgb(colors[index]);
            colors[index] = KColorUtils::shade(color, gain * weight * KColorUtils::luma(color)).rgb();
        };
        brighten(6, 0.5);
        brighten(11, 1.0);
        brighten(14, 0.85);
    }

    return {colors.begin(), colors.end()};
}

TerminalColors defaultTerminalColors(const QPalette &palette, const QColor &foreground, const QColor &background)
{
    TerminalColors result{};
    result.foreground = foreground;
    result.background = background;
    result.selectionBackground = palette.color(QPalette::Active, QPalette::Highlight);
    result.selectionForeground = palette.color(QPalette::Active, QPalette::HighlightedText);
    result.ansi = defaultAnsiColors(background);

    return result;
}

TerminalColors systemColors(const QPalette &palette)
{
    return defaultTerminalColors(palette, palette.color(QPalette::Active, QPalette::Text), palette.color(QPalette::Active, QPalette::Base));
}
}

TerminalColors terminalColors(QStringView scheme, const QPalette &applicationPalette)
{
    if (const auto palette = loadTerminalPalette(scheme, applicationPalette)) {
        return palette->colors;
    }

    return systemColors(applicationPalette);
}

QString canonicalTerminalPaletteId(QStringView id)
{
    if (id == u"dark") {
        return QStringLiteral("konsole:Breeze.colorscheme");
    }

    if (id == u"light") {
        return QStringLiteral("konsole:BlackOnWhite.colorscheme");
    }

    return id.toString();
}

QString ownedTerminalPalettePath(QStringView id)
{
    return id.startsWith(u"imported:") || id.startsWith(u"user:") ? terminalPalettePaths(id).value(0) : QString{};
}

std::optional<TerminalPalette> loadTerminalPalette(QStringView id, const QPalette &applicationPalette)
{
    if (id == u"system") {
        return TerminalPalette{{}, {}, systemColors(applicationPalette)};
    }

    const auto paths = terminalPalettePaths(id);

    for (const auto &path : paths) {
        // Return the loaded palette; any_of would need separate result storage.
        // cppcheck-suppress useStlAlgorithm
        if (auto palette = loadTerminalPaletteFile(path, applicationPalette)) {
            return palette;
        }
    }

    return std::nullopt;
}

bool isValidTerminalPalette(QStringView id)
{
    return id == u"system" || id == u"dark" || id == u"light" || loadTerminalPalette(id, QPalette{}).has_value();
}

std::optional<TerminalPalette> loadTerminalPaletteFile(const QString &path, const QPalette &applicationPalette)
{
    const QFileInfo file{path};

    if (path.isEmpty() || !file.isFile() || !file.isReadable() || file.size() > 256 * 1024) {
        return std::nullopt;
    }

    const KConfig config{path, KConfig::SimpleConfig};
    const QColor foreground{KConfigGroup(&config, QStringLiteral("Foreground")).readEntry("Color", QColor{})};
    const QColor background{KConfigGroup(&config, QStringLiteral("Background")).readEntry("Color", QColor{})};

    if (!foreground.isValid() || !background.isValid()) {
        return std::nullopt;
    }

    auto result = defaultTerminalColors(applicationPalette, foreground, background);
    result.foreground.setAlpha(255);
    result.background.setAlpha(255);

    const auto readOptionalColor = [&config](const QString &name, QColor &color) {
        const auto group = config.group(name);
        color = group.readEntry("Color", QColor{});

        if (!color.isValid()) {
            return !group.hasKey("Color");
        }

        color.setAlpha(255);

        return true;
    };
    auto &faint = result.faint.emplace();

    if (!readOptionalColor(QStringLiteral("ForegroundIntense"), result.boldForeground)
        || !readOptionalColor(QStringLiteral("ForegroundFaint"), faint.foreground) || !readOptionalColor(QStringLiteral("BackgroundFaint"), faint.background)) {
        return std::nullopt;
    }

    for (int index{0}; index < 8; ++index) {
        if (!readOptionalColor(QStringLiteral("Color%1Faint").arg(index), faint.ansi[index])) {
            return std::nullopt;
        }
    }

    if (!readOptionalColor(QStringLiteral("Cursor"), result.cursor) || !readOptionalColor(QStringLiteral("CursorText"), result.cursorText)) {
        return std::nullopt;
    }

    const auto readSelectionColor = [&config](const QString &name, QColor &color) {
        const auto group = config.group(name);
        QColor config_color = group.readEntry("Color", QColor{});

        if (!config_color.isValid()) {
            return !group.hasKey("Color");
        }

        color = config_color;
        color.setAlpha(255);

        return true;
    };

    if (!readSelectionColor(QStringLiteral("SelectionForeground"), result.selectionForeground)
        || !readSelectionColor(QStringLiteral("SelectionBackground"), result.selectionBackground)) {
        return std::nullopt;
    }

    for (int index{0}; index < 16; ++index) {
        const QString group{QStringLiteral("Color%1%2").arg(index % 8).arg(index >= 8 ? QStringLiteral("Intense") : QString{})};
        const KConfigGroup colorGroup{&config, group};

        if (!colorGroup.hasKey("Color")) {
            // Omitted intense colors inherit their corresponding normal color.
            result.ansi[index] = result.ansi.at(index % 8);

            continue;
        }

        const QColor color{colorGroup.readEntry("Color", QColor{})};

        if (!color.isValid()) {
            return std::nullopt;
        }

        result.ansi[index] = color.rgb();
    }

    const auto extended = config.group(QStringLiteral("ExtendedColors"));
    for (int index = 16; index < 256; ++index) {
        const QString key{QStringLiteral("Color%1").arg(index)};
        if (!extended.hasKey(key))
            continue;
        const QColor color{extended.readEntry(key, QColor{})};
        if (!color.isValid())
            return std::nullopt;
        result.ansi[index] = color.rgb();
    }

    return TerminalPalette{path, KConfigGroup(&config, QStringLiteral("General")).readEntry("Description", file.completeBaseName()), result};
}

}
