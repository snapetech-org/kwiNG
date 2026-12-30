// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "DesktopIntegration.h"
#include "PaneNode.h"
#include "SettingsTestSupport.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "TerminalTab.h"
#include "TerminalView.h"
#include "TerminalColors.h"
#include "WorkflowStore.h"
#include "WindowManager.h"
#include "settings/AutomationGrantStore.h"
#include "settings/TerminalPaletteModel.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"
#include "ui/TextFormatting.h"

#include <KLocalizedString>
#include <KirigamiAppDefaults>
#include <QAccessible>
#include <QApplication>
#include <QByteArrayView>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QProcess>
#include <QSignalSpy>
#include <QStyleHints>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QQuickWindow>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <QWindow>
#include <algorithm>
#include <memory>

using namespace Kwi;

namespace
{
void typeText(QWindow *window, QByteArrayView text)
{
    for (const char character : text) {
        QTest::keyClick(window, character);
    }
}

class ApplicationFixture
{
public:
    ApplicationFixture()
    {
        resetSettingsDefaults(settings);
        presets.setPaletteModel(&palettes);
    }

    static LaunchOptions shell()
    {
        return {.launch = {}, .presetName = QStringLiteral("Test shell")};
    }

    bool prepareShell()
    {
        return presets.savePreset(
            QStringLiteral("Test shell"),
            {.command = {QStringLiteral("/bin/sh"), QStringLiteral("-i")}, .environment = {QStringLiteral("ENV="), QStringLiteral("BASH_ENV=")}});
    }

    TerminalSettings settings;
    TerminalPresets presets{&settings};
    TerminalPaletteModel palettes{&settings};
    QTemporaryDir automationGrantDirectory;
    AutomationGrantStore automationGrants{QDir{automationGrantDirectory.path()}.filePath(QStringLiteral("automationrc"))};
    WindowManager windows{&settings, &presets, &palettes, nullptr, &automationGrants};
};
}

class ApplicationTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void keyboardTabsAndSearch();
    void keyboardPanes();
    void floatingPaneStackControls();
    void keyboardShortcutModes();
    void actionPicker();
    void gettingStartedTour();
    void closePaneButton_data();
    void closePaneButton();
    void detachPreservesSession();
    void pastePreview_data();
    void pastePreview();
    void desktopWallpaperFallback();
    void desktopWallpaperPreferences();
    void desktopWallpaperReuse();
    void automationSettingsCreateAndRevokeFocusGrant();
    void groupInputKeyboardBroadcastReview();
    void keyboardRouteInspectorLayers();
    void livePaneHistorySearch();
    void windowsTerminalPresetImportReview();
    void kittyPresetImportReview();
    void tabbySshProfileImportReview();
    void termiusCsvHostImportReview();
    void openSshConfigHostImportReview();
    void windowsTerminalDesktopWallpaperSource();
    void windowsTerminalIntenseTextStyle();
    void windowsTerminalBuiltInPaletteCatalog();
    void terminalThemeImport_data();
    void terminalThemeImport();
    void ghosttyLightDarkThemeImport();
    void kittyAutomaticThemeImport();
};

void ApplicationTest::terminalThemeImport_data()
{
    QTest::addColumn<QString>("fileName");
    QTest::addColumn<QByteArray>("contents");
    QTest::addColumn<bool>("expectedImport");

    const QStringList ansi{QStringLiteral("#000000"),
                           QStringLiteral("#800000"),
                           QStringLiteral("#008000"),
                           QStringLiteral("#808000"),
                           QStringLiteral("#000080"),
                           QStringLiteral("#800080"),
                           QStringLiteral("#008080"),
                           QStringLiteral("#c0c0c0"),
                           QStringLiteral("#808080"),
                           QStringLiteral("#ff0000"),
                           QStringLiteral("#00ff00"),
                           QStringLiteral("#ffff00"),
                           QStringLiteral("#0000ff"),
                           QStringLiteral("#ff00ff"),
                           QStringLiteral("#00ffff"),
                           QStringLiteral("#ffffff")};
    QString kitty{QStringLiteral("foreground #dddddd\nbackground #111111\nselection_foreground #222222\nselection_background #333333\ncursor #eeeeee\n")};
    for (int index = 0; index < 8; ++index)
        kitty += QStringLiteral("color%1 %2\n").arg(index).arg(ansi.at(index));
    QTest::newRow("kitty base palette") << QStringLiteral("kitty.conf") << kitty.toUtf8() << true;
    QTest::newRow("kitty extended palette") << QStringLiteral("kitty-extended.conf")
                                               << (kitty + QStringLiteral("color255 #654321\n")).toUtf8() << true;

    QString ghostty{
        QStringLiteral("foreground = #dddddd\nbackground = #111111\nselection-foreground = #222222\nselection-background = #333333\ncursor-color = #eeeeee\n")};
    for (int index = 0; index < ansi.size(); ++index)
        ghostty += QStringLiteral("palette = %1=%2\n").arg(index).arg(ansi.at(index));
    QTest::newRow("Ghostty theme") << QStringLiteral("Ghostty Theme") << ghostty.toUtf8() << true;
    QTest::newRow("Ghostty extended palette") << QStringLiteral("ghostty-extended.conf")
                                                 << (ghostty + QStringLiteral("palette = 255=#123456\n")).toUtf8() << true;

    QString alacritty{QStringLiteral("[colors.primary]\nforeground = \"#dddddd\"\nbackground = \"#111111\"\nbright_foreground = \"#eeeeee\"\n")};
    const QStringList names{QStringLiteral("black"),
                            QStringLiteral("red"),
                            QStringLiteral("green"),
                            QStringLiteral("yellow"),
                            QStringLiteral("blue"),
                            QStringLiteral("magenta"),
                            QStringLiteral("cyan"),
                            QStringLiteral("white")};
    alacritty += QStringLiteral("[colors.normal]\n");
    for (int index = 0; index < 8; ++index)
        alacritty += QStringLiteral("%1 = \"%2\"\n").arg(names.at(index), ansi.at(index));
    alacritty += QStringLiteral("[colors.bright]\n");
    for (int index = 0; index < 8; ++index)
        alacritty += QStringLiteral("%1 = \"%2\"\n").arg(names.at(index), ansi.at(index + 8));
    alacritty +=
        QStringLiteral("[colors.selection]\ntext = \"#222222\"\nbackground = \"#333333\"\n[colors.cursor]\ntext = \"#111111\"\ncursor = \"#eeeeee\"\n");
    QTest::newRow("Alacritty TOML") << QStringLiteral("alacritty.toml") << alacritty.toUtf8() << true;

    const auto itermColor = [](const QString &key, const QColor &color) {
        return QStringLiteral(
                   "<key>%1</key><dict><key>Color Space</key><string>sRGB</string><key>Red Component</key><real>%2</real>"
                   "<key>Green Component</key><real>%3</real><key>Blue Component</key><real>%4</real>"
                   "<key>Alpha Component</key><real>1.0</real></dict>")
            .arg(key, QString::number(color.redF(), 'f', 6), QString::number(color.greenF(), 'f', 6), QString::number(color.blueF(), 'f', 6));
    };
    QString iterm{QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?><plist version=\"1.0\"><dict>")};
    iterm += itermColor(QStringLiteral("Foreground Color"), QColor{QStringLiteral("#dddddd")});
    iterm += itermColor(QStringLiteral("Background Color"), QColor{QStringLiteral("#111111")});
    iterm += itermColor(QStringLiteral("Selection Color"), QColor{QStringLiteral("#333333")});
    iterm += itermColor(QStringLiteral("Selected Text Color"), QColor{QStringLiteral("#222222")});
    iterm += itermColor(QStringLiteral("Cursor Color"), QColor{QStringLiteral("#eeeeee")});
    for (int index = 0; index < ansi.size(); ++index)
        iterm += itermColor(QStringLiteral("Ansi %1 Color").arg(index), QColor{ansi.at(index)});
    iterm += QStringLiteral("</dict></plist>");
    QTest::newRow("iTerm2 plist") << QStringLiteral("theme.itermcolors") << iterm.toUtf8() << true;
    QString itermExtended{iterm};
    itermExtended.insert(itermExtended.lastIndexOf(QStringLiteral("</dict></plist>")),
                         itermColor(QStringLiteral("Ansi 255 Color"), QColor{QStringLiteral("#abcdef")}));
    QTest::newRow("iTerm2 extended palette") << QStringLiteral("theme-extended.itermcolors") << itermExtended.toUtf8() << true;

    QTest::newRow("incomplete palette") << QStringLiteral("incomplete.conf") << QByteArrayLiteral("foreground #ffffff\nbackground #000000\ncolor0 #000000\n")
                                        << false;
    QTest::newRow("unsafe iTerm plist") << QStringLiteral("unsafe.itermcolors")
                                        << QByteArrayLiteral("<!DOCTYPE plist [<!ENTITY x SYSTEM 'file:///etc/passwd'>]><plist><dict></dict></plist>") << false;
}

void ApplicationTest::terminalThemeImport()
{
    QFETCH(QString, fileName);
    QFETCH(QByteArray, contents);
    QFETCH(bool, expectedImport);

    ApplicationFixture fixture;
    QTemporaryDir source;
    QVERIFY(source.isValid());
    QFile file{source.filePath(fileName)};
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(contents), contents.size());
    file.close();

    const QString originalScheme{fixture.settings.colorScheme()};
    QCOMPARE(fixture.palettes.importScheme(QUrl::fromLocalFile(file.fileName())), expectedImport);
    if (!expectedImport) {
        QCOMPARE(fixture.settings.colorScheme(), originalScheme);
        return;
    }
    QVERIFY(fixture.settings.colorScheme().startsWith(QStringLiteral("user:")));
    const auto data = fixture.palettes.schemeData(fixture.settings.colorScheme());
    QCOMPARE(data.value(QStringLiteral("foreground")).value<QColor>(), QColor{QStringLiteral("#dddddd")});
    QCOMPARE(data.value(QStringLiteral("background")).value<QColor>(), QColor{QStringLiteral("#111111")});
    QCOMPARE(data.value(QStringLiteral("selectionForeground")).value<QColor>(), QColor{QStringLiteral("#222222")});
    QCOMPARE(data.value(QStringLiteral("selectionBackground")).value<QColor>(), QColor{QStringLiteral("#333333")});
    QCOMPARE(data.value(QStringLiteral("ansi")).toList().size(), 256);
    QCOMPARE(data.value(QStringLiteral("ansi")).toList().at(0).value<QColor>(), QColor{QStringLiteral("#000000")});
    if (fileName == QLatin1String("kitty.conf") || fileName == QLatin1String("kitty-extended.conf")) {
        QCOMPARE(data.value(QStringLiteral("ansi")).toList().at(8).value<QColor>(), QColor{QStringLiteral("#000000")});
    } else {
        QCOMPARE(data.value(QStringLiteral("ansi")).toList().at(15).value<QColor>(), QColor{QStringLiteral("#ffffff")});
    }
    const auto extendedColor = data.value(QStringLiteral("ansi")).toList().at(255).value<QColor>();
    if (fileName == QLatin1String("ghostty-extended.conf")) {
        QCOMPARE(extendedColor, QColor{QStringLiteral("#123456")});
        QTemporaryDir exported;
        QVERIFY(exported.isValid());
        const auto outputPath = exported.filePath(QStringLiteral("roundtrip.colorscheme"));
        QVERIFY(fixture.palettes.exportScheme(fixture.settings.colorScheme(), QUrl::fromLocalFile(outputPath)));
        const auto roundtrip = Kwi::loadTerminalPaletteFile(outputPath, QGuiApplication::palette());
        QVERIFY(roundtrip);
        QCOMPARE(roundtrip->colors.ansi.at(255), qRgb(18, 52, 86));
    } else if (fileName == QLatin1String("kitty-extended.conf")) {
        QCOMPARE(extendedColor, QColor{QStringLiteral("#654321")});
    } else if (fileName == QLatin1String("theme-extended.itermcolors")) {
        QCOMPARE(extendedColor, QColor{QStringLiteral("#abcdef")});
    } else {
        QCOMPARE(data.value(QStringLiteral("ansi")).toList().at(255).value<QColor>(), QColor{QStringLiteral("#eeeeee")});
    }
}

void ApplicationTest::ghosttyLightDarkThemeImport()
{
    ApplicationFixture fixture;
    QTemporaryDir source;
    QVERIFY(source.isValid());
    QVERIFY(QDir{source.path()}.mkpath(QStringLiteral("themes")));

    const auto writeFile = [](const QString &path, const QByteArray &contents) {
        QFile file{path};
        if (!file.open(QIODevice::WriteOnly))
            return false;
        return file.write(contents) == contents.size();
    };
    const auto theme = [](const QString &foreground, const QString &background, const QString &paletteColor) {
        QString contents{QStringLiteral("foreground = %1\nbackground = %2\n").arg(foreground, background)};
        for (int index = 0; index < 8; ++index)
            contents += QStringLiteral("palette = %1=%2\n").arg(index).arg(paletteColor);
        return contents.toUtf8();
    };
    QVERIFY(writeFile(source.filePath(QStringLiteral("themes/Day")), theme(QStringLiteral("#222222"), QStringLiteral("#eeeeee"), QStringLiteral("#aa0000"))));
    QVERIFY(writeFile(source.filePath(QStringLiteral("themes/Night")), theme(QStringLiteral("#dddddd"), QStringLiteral("#111111"), QStringLiteral("#0000bb"))));

    const QString configPath{source.filePath(QStringLiteral("config"))};
    const QByteArray config{QByteArrayLiteral("theme = dark:Night,light:Day\nbackground-opacity = 0.2\npalette = 0=#abcdef\ninclude = ignored.conf\n")};
    QVERIFY(writeFile(configPath, config));
    const qreal originalOpacity{fixture.settings.backgroundOpacity()};
    QVERIFY(fixture.palettes.importScheme(QUrl::fromLocalFile(configPath)));

    const QString lightId{fixture.settings.lightColorScheme()};
    const QString darkId{fixture.settings.darkColorScheme()};
    QVERIFY(lightId.startsWith(QStringLiteral("user:")));
    QVERIFY(darkId.startsWith(QStringLiteral("user:")));
    QVERIFY(lightId != darkId);
    const auto light = fixture.palettes.schemeData(lightId);
    const auto dark = fixture.palettes.schemeData(darkId);
    QCOMPARE(light.value(QStringLiteral("background")).value<QColor>(), QColor{QStringLiteral("#eeeeee")});
    QCOMPARE(dark.value(QStringLiteral("background")).value<QColor>(), QColor{QStringLiteral("#111111")});
    QCOMPARE(light.value(QStringLiteral("ansi")).toList().at(0).value<QColor>(), QColor{QStringLiteral("#abcdef")});
    QCOMPARE(dark.value(QStringLiteral("ansi")).toList().at(0).value<QColor>(), QColor{QStringLiteral("#abcdef")});
    QVERIFY(light.value(QStringLiteral("ansi")).toList().at(1).value<QColor>()
            != dark.value(QStringLiteral("ansi")).toList().at(1).value<QColor>());
    QCOMPARE(fixture.settings.backgroundOpacity(), originalOpacity);
    const auto systemAppearance = qGuiApp->styleHints()->colorScheme();
    if (systemAppearance == Qt::ColorScheme::Light)
        QCOMPARE(fixture.settings.activeColorScheme(), lightId);
    else if (systemAppearance == Qt::ColorScheme::Dark)
        QCOMPARE(fixture.settings.activeColorScheme(), darkId);

    QVERIFY(writeFile(configPath, QByteArrayLiteral("theme = light:Day\n")));
    QVERIFY(!fixture.palettes.importScheme(QUrl::fromLocalFile(configPath)));
    QCOMPARE(fixture.settings.lightColorScheme(), lightId);
    QCOMPARE(fixture.settings.darkColorScheme(), darkId);
}

void ApplicationTest::kittyAutomaticThemeImport()
{
    ApplicationFixture fixture;
    QTemporaryDir source;
    QVERIFY(source.isValid());
    const auto kittyTheme = [](const QString &foreground, const QString &background, const QString &color) {
        QString contents{QStringLiteral("foreground %1\nbackground %2\ninclude ignored.conf\n").arg(foreground, background)};
        for (int index = 0; index < 8; ++index)
            contents += QStringLiteral("color%1 %2\n").arg(index).arg(color);
        return contents.toUtf8();
    };
    const QString lightPath{source.filePath(QStringLiteral("light-theme.auto.conf"))};
    const QString darkPath{source.filePath(QStringLiteral("dark-theme.auto.conf"))};
    const QString fallbackPath{source.filePath(QStringLiteral("no-preference-theme.auto.conf"))};
    const auto writeFile = [](const QString &path, const QByteArray &contents) {
        QFile file{path};
        return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
    };
    QVERIFY(writeFile(lightPath, kittyTheme(QStringLiteral("#222222"), QStringLiteral("#eeeeee"), QStringLiteral("#aa0000"))));
    QVERIFY(writeFile(darkPath, kittyTheme(QStringLiteral("#dddddd"), QStringLiteral("#111111"), QStringLiteral("#0000bb"))));
    QVERIFY(writeFile(fallbackPath, kittyTheme(QStringLiteral("#555555"), QStringLiteral("#999999"), QStringLiteral("#006600"))));

    QVERIFY(fixture.palettes.importScheme(QUrl::fromLocalFile(lightPath)));
    const QString lightId{fixture.settings.lightColorScheme()};
    const QString darkId{fixture.settings.darkColorScheme()};
    const QString fallbackId{fixture.settings.colorScheme()};
    QVERIFY(lightId.startsWith(QStringLiteral("user:")));
    QVERIFY(darkId.startsWith(QStringLiteral("user:")));
    QVERIFY(fallbackId.startsWith(QStringLiteral("user:")));
    const auto light = fixture.palettes.schemeData(lightId);
    const auto dark = fixture.palettes.schemeData(darkId);
    const auto fallback = fixture.palettes.schemeData(fallbackId);
    QCOMPARE(light.value(QStringLiteral("background")).value<QColor>(), QColor{QStringLiteral("#eeeeee")});
    QCOMPARE(dark.value(QStringLiteral("background")).value<QColor>(), QColor{QStringLiteral("#111111")});
    QCOMPARE(fallback.value(QStringLiteral("background")).value<QColor>(), QColor{QStringLiteral("#999999")});
    QCOMPARE(light.value(QStringLiteral("ansi")).toList().at(0).value<QColor>(), QColor{QStringLiteral("#aa0000")});
    QCOMPARE(dark.value(QStringLiteral("ansi")).toList().at(0).value<QColor>(), QColor{QStringLiteral("#0000bb")});

    const qsizetype entryCount{fixture.palettes.entries().size()};
    QVERIFY(writeFile(darkPath, QByteArrayLiteral("foreground #ffffff\nbackground #000000\ncolor0 #123456\n")));
    QVERIFY(!fixture.palettes.importScheme(QUrl::fromLocalFile(lightPath)));
    QCOMPARE(fixture.palettes.entries().size(), entryCount);
    QCOMPARE(fixture.settings.lightColorScheme(), lightId);
    QCOMPARE(fixture.settings.darkColorScheme(), darkId);
    QCOMPARE(fixture.settings.colorScheme(), fallbackId);
}

void ApplicationTest::windowsTerminalBuiltInPaletteCatalog()
{
    ApplicationFixture fixture;
    const QStringList names{QStringLiteral("Dimidium"),
                            QStringLiteral("Ottosson"),
                            QStringLiteral("Campbell"),
                            QStringLiteral("Campbell Powershell"),
                            QStringLiteral("Vintage"),
                            QStringLiteral("One Half Dark"),
                            QStringLiteral("One Half Light"),
                            QStringLiteral("Solarized Dark"),
                            QStringLiteral("Solarized Light"),
                            QStringLiteral("Tango Dark"),
                            QStringLiteral("Tango Light"),
                            QStringLiteral("Dark+"),
                            QStringLiteral("VSCode Dark Modern"),
                            QStringLiteral("VSCode Light Modern"),
                            QStringLiteral("CGA"),
                            QStringLiteral("IBM 5153")};
    const auto entries = fixture.palettes.entries();
    for (const auto &name : names) {
        const QString localName = QStringLiteral("Windows Terminal: ") + name;
        const auto matches = std::ranges::count_if(entries, [&localName](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("name")).toString() == localName;
        });
        QCOMPARE(matches, 1);
        const auto found = std::ranges::find_if(entries, [&localName](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("name")).toString() == localName;
        });
        QVERIFY(found != entries.end());
        const auto data = fixture.palettes.schemeData(found->toMap().value(QStringLiteral("id")).toString());
        QVERIFY(data.value(QStringLiteral("foreground")).value<QColor>().isValid());
        QVERIFY(data.value(QStringLiteral("background")).value<QColor>().isValid());
        QCOMPARE(data.value(QStringLiteral("ansi")).toList().size(), 256);
    }
}

void ApplicationTest::pastePreview_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("preview");
    QTest::newRow("empty") << QString{} << QString{};
    QTest::newRow("plain") << QStringLiteral("<b>printf</b> '\\u202e'\n") << QStringLiteral("<b>printf</b> '\\u202e'\n");
    QTest::newRow("rtl") << QStringLiteral("echo 'مرحبا שלום'\n") << QStringLiteral("echo 'مرحبا שלום'\n");
    QTest::newRow("unicode") << QStringLiteral("e\u0301 辻󠄀 👩‍💻 🇯🇵 \u200c\u200d\ufe0f\n")
                             << QStringLiteral("e\u0301 辻󠄀 👩‍💻 🇯🇵 \u200c\u200d\ufe0f\n");
    QTest::newRow("arabic-letter-mark") << QStringLiteral("\u061c") << QStringLiteral("\\u061c");
    QTest::newRow("left-to-right-mark") << QStringLiteral("\u200e") << QStringLiteral("\\u200e");
    QTest::newRow("right-to-left-mark") << QStringLiteral("\u200f") << QStringLiteral("\\u200f");
    QTest::newRow("left-to-right-embedding") << QStringLiteral("\u202a") << QStringLiteral("\\u202a");
    QTest::newRow("right-to-left-embedding") << QStringLiteral("\u202b") << QStringLiteral("\\u202b");
    QTest::newRow("pop-directional-formatting") << QStringLiteral("\u202c") << QStringLiteral("\\u202c");
    QTest::newRow("left-to-right-override") << QStringLiteral("\u202d") << QStringLiteral("\\u202d");
    QTest::newRow("right-to-left-override") << QStringLiteral("\u202e") << QStringLiteral("\\u202e");
    QTest::newRow("left-to-right-isolate") << QStringLiteral("\u2066") << QStringLiteral("\\u2066");
    QTest::newRow("right-to-left-isolate") << QStringLiteral("\u2067") << QStringLiteral("\\u2067");
    QTest::newRow("first-strong-isolate") << QStringLiteral("\u2068") << QStringLiteral("\\u2068");
    QTest::newRow("pop-directional-isolate") << QStringLiteral("\u2069") << QStringLiteral("\\u2069");
    QTest::newRow("command") << QStringLiteral("x=\u202e;kcalc\n\n") << QStringLiteral("x=\\u202e;kcalc\n\n");
    QTest::newRow("nested") << QStringLiteral("a\u2066b\u202ec\u202cd\u2069e") << QStringLiteral("a\\u2066b\\u202ec\\u202cd\\u2069e");
}

// Paste previews expose bidi controls and preserve ordinary text.
void ApplicationTest::pastePreview()
{
    QFETCH(QString, text);
    QFETCH(QString, preview);
    QCOMPARE(TextFormatting::escapeBidiControls(text), preview);
}

void ApplicationTest::desktopWallpaperPreferences()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    auto *window = fixture.windows.launch(fixture.shell());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QVERIFY(!window->findChild<QQuickItem *>(QStringLiteral("desktopWallpaper")));
    auto *settings = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(settings);
    QVERIFY(QMetaObject::invokeMethod(settings, "open", Q_ARG(QVariant, QStringLiteral("appearance"))));
    QTRY_VERIFY(window->findChild<QQuickItem *>(QStringLiteral("desktopWallpaper")));
    QPointer<QQuickItem> wallpaper = window->findChild<QQuickItem *>(QStringLiteral("desktopWallpaper"));
    QVERIFY(!wallpaper->isVisible());

    fixture.settings.setUseDesktopWallpaper(true);
    QTRY_VERIFY(wallpaper->isVisible());
    fixture.settings.setUseDesktopWallpaper(false);
    QTRY_VERIFY(!wallpaper->isVisible());
    QVERIFY(wallpaper);

    auto *dialog = qobject_cast<QWindow *>(settings->property("configViewItem").value<QObject *>());
    QVERIFY(dialog);
    QVERIFY(dialog->close());
    QTRY_VERIFY(wallpaper.isNull());
}

void ApplicationTest::desktopWallpaperFallback()
{
    QQuickView view;
    view.setColor(Qt::transparent);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(64, 64);
    view.setInitialProperties({{QStringLiteral("fallbackColor"), QColor(53, 107, 169, 32)}, {QStringLiteral("blur"), false}});
    view.loadFromModule(QStringLiteral("io.github.snapetech_org.kwing"), QStringLiteral("WallpaperBackground"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    const auto sample = [&view] {
        const QImage frame = view.grabWindow();
        return frame.isNull() ? QColor{} : frame.pixelColor(frame.rect().center());
    };
    QTRY_COMPARE(sample(), QColor(53, 107, 169));
    view.rootObject()->setVisible(false);
    QTRY_COMPARE(sample(), QColor(Qt::transparent));
}

void ApplicationTest::desktopWallpaperReuse()
{
    QQmlEngine engine;
    QQmlComponent plasmaImage{&engine, QStringLiteral("org.kde.plasma.wallpapers.image"), QStringLiteral("TransientImage")};
    if (plasmaImage.isError()) {
        QSKIP("Plasma image wallpaper support is unavailable");
    }

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("wallpaper.png"));
    QImage image(128, 128, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(path));

    QQmlComponent component{&engine, QUrl{QStringLiteral("qrc:/qt/qml/io/github/snapetech_org/kwing/PlasmaWallpaperImage.qml")}};
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    const QVariantMap wallpaper{{QStringLiteral("source"), QUrl::fromLocalFile(path).toString()}, {QStringLiteral("blur"), false}};
    const QVariantMap properties{{QStringLiteral("wallpaper"), wallpaper},
                                 {QStringLiteral("outputScale"), 1.0},
                                 {QStringLiteral("width"), 64},
                                 {QStringLiteral("height"), 64}};
    std::unique_ptr<QObject> first{component.createWithInitialProperties(properties)};
    QVERIFY(first);
    QTRY_VERIFY(first->property("ready").toBool());
    std::unique_ptr<QObject> second{component.createWithInitialProperties(properties)};
    QVERIFY(second);
    QVERIFY(second->property("ready").toBool());
}

void ApplicationTest::automationSettingsCreateAndRevokeFocusGrant()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    auto *window = fixture.windows.launch(fixture.shell());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *settings = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(settings);
    QVERIFY(QMetaObject::invokeMethod(settings, "open", Q_ARG(QVariant, QStringLiteral("automation"))));

    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("automationSettings")));
    auto *page = window->findChild<QObject *>(QStringLiteral("automationSettings"));
    auto *nameField = page->findChild<QObject *>(QStringLiteral("automationGrantName"));
    auto *createButton = page->findChild<QObject *>(QStringLiteral("createFocusGrantButton"));
    QVERIFY(nameField);
    QVERIFY(createButton);
    nameField->setProperty("text", QStringLiteral("Editor focus"));
    QVERIFY(QMetaObject::invokeMethod(createButton, "clicked"));

    QTRY_COMPARE(fixture.automationGrants.grants().size(), 1);
    auto *tokenField = page->findChild<QObject *>(QStringLiteral("newAutomationGrantToken"));
    QVERIFY(tokenField);
    const auto token = tokenField->property("text").toString();
    QVERIFY(token.startsWith(QStringLiteral("kwng_")));
    QVERIFY(fixture.automationGrants.allows(token, QStringLiteral("focusSession")));

    auto *grantSelector = page->findChild<QObject *>(QStringLiteral("automationGrantSelector"));
    auto *revokeButton = page->findChild<QObject *>(QStringLiteral("revokeAutomationGrantButton"));
    QVERIFY(grantSelector);
    QVERIFY(revokeButton);
    QTRY_VERIFY(grantSelector->property("currentIndex").toInt() >= 0);
    QVERIFY(QMetaObject::invokeMethod(revokeButton, "clicked"));
    QTRY_COMPARE(fixture.automationGrants.grants().size(), 0);
    QVERIFY(!fixture.automationGrants.allows(token, QStringLiteral("focusSession")));

    auto *dialog = qobject_cast<QWindow *>(settings->property("configViewItem").value<QObject *>());
    QVERIFY(dialog);
    QVERIFY(dialog->close());
}

void ApplicationTest::groupInputKeyboardBroadcastReview()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *sessions = fixture.windows.sessions(window);
    QVERIFY(sessions);
    QVERIFY(sessions->launchTab({}, QStringLiteral("Test shell")));
    QTRY_VERIFY(std::ranges::all_of(sessions->inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));
    const auto recipients = sessions->inputRecipients();
    QCOMPARE(recipients.size(), 2);

    auto *action = window->findChild<QObject *>(QStringLiteral("groupInputAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("groupInputDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    auto *remoteOptIn = window->findChild<QObject *>(QStringLiteral("enableRemoteKeyboardBroadcast"));
    QVERIFY(remoteOptIn);
    QVERIFY(!remoteOptIn->property("enabled").toBool());
    auto fakeRemote = recipients.constFirst().toMap();
    fakeRemote.insert(QStringLiteral("eligible"), false);
    fakeRemote.insert(QStringLiteral("remote"), true);
    fakeRemote.insert(QStringLiteral("remoteEligible"), true);
    fakeRemote.insert(QStringLiteral("revision"), QStringLiteral("stale-remote-review"));
    fakeRemote.insert(QStringLiteral("context"), QStringLiteral("review-user@remote.example:2222 → 192.0.2.10"));
    dialog->setProperty("records", QVariantList{fakeRemote});
    QVERIFY(remoteOptIn->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(remoteOptIn, "click"));
    QVERIFY(dialog->property("remoteBroadcastOptIn").toBool());
    dialog->setProperty("selectedIds", QVariantList{fakeRemote.value(QStringLiteral("id"))});
    auto *pasteButton = window->findChild<QObject *>(QStringLiteral("groupPasteButton"));
    QVERIFY(pasteButton);
    QVERIFY(!pasteButton->property("enabled").toBool());
    auto *reviewButton = window->findChild<QObject *>(QStringLiteral("startKeyboardBroadcastReviewButton"));
    QVERIFY(reviewButton);
    QVERIFY(QMetaObject::invokeMethod(reviewButton, "clicked"));
    auto *review = window->findChild<QObject *>(QStringLiteral("keyboardBroadcastReview"));
    QVERIFY(review);
    QTRY_VERIFY(review->property("visible").toBool());
    auto *preview = window->findChild<QObject *>(QStringLiteral("keyboardBroadcastRecipientsPreview"));
    QVERIFY(preview);
    QVERIFY(preview->property("text").toString().contains(QStringLiteral("review-user@remote.example:2222")));
    auto *confirmButton = window->findChild<QObject *>(QStringLiteral("confirmKeyboardBroadcastButton"));
    QVERIFY(confirmButton);
    QVERIFY(QMetaObject::invokeMethod(confirmButton, "clicked"));
    QVERIFY(!sessions->keyboardBroadcastActive());
    QVERIFY(dialog->property("message").toString().contains(QStringLiteral("changed or is no longer eligible")));
    QVERIFY(QMetaObject::invokeMethod(review, "close"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "refresh"));

    QVariantList selected;
    for (const auto &recipient : recipients)
        selected.append(recipient.toMap().value(QStringLiteral("id")));
    dialog->setProperty("selectedIds", selected);

    reviewButton = window->findChild<QObject *>(QStringLiteral("startKeyboardBroadcastReviewButton"));
    QVERIFY(reviewButton);
    QVERIFY(QMetaObject::invokeMethod(reviewButton, "clicked"));
    QTRY_VERIFY(review->property("visible").toBool());
    confirmButton = window->findChild<QObject *>(QStringLiteral("confirmKeyboardBroadcastButton"));
    QVERIFY(confirmButton);
    QVERIFY(QMetaObject::invokeMethod(confirmButton, "clicked"));
    QTRY_VERIFY(sessions->keyboardBroadcastActive());

    auto *pauseButton = window->findChild<QObject *>(QStringLiteral("pauseKeyboardBroadcastButton"));
    QVERIFY(pauseButton);
    QVERIFY(QMetaObject::invokeMethod(pauseButton, "clicked"));
    QTRY_VERIFY(sessions->keyboardBroadcastPaused());
    auto *stopButton = window->findChild<QObject *>(QStringLiteral("stopKeyboardBroadcastButton"));
    QVERIFY(stopButton);
    QVERIFY(QMetaObject::invokeMethod(stopButton, "clicked"));
    QTRY_VERIFY(!sessions->keyboardBroadcastActive());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
}

void ApplicationTest::keyboardRouteInspectorLayers()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));

    auto *settings = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(settings);
    QVERIFY(QMetaObject::invokeMethod(settings, "open", Q_ARG(QVariant, QVariant(QStringLiteral("keyboard")))));
    auto *page = window->findChild<QObject *>(QStringLiteral("keyboardSettings"));
    QTRY_VERIFY(page);
    auto *dialog = qobject_cast<QWindow *>(settings->property("configViewItem").value<QObject *>());
    QVERIFY(dialog);
    auto *probe = window->findChild<QObject *>(QStringLiteral("shortcutRouteProbe"));
    QVERIFY(probe);
    auto *summary = window->findChild<QObject *>(QStringLiteral("shortcutDiagnosticSummary"));
    QVERIFY(summary);
    auto *releaseActionSelector = window->findChild<QObject *>(QStringLiteral("shortcutReleaseActionSelector"));
    auto *primaryRelease = window->findChild<QObject *>(QStringLiteral("primaryShortcutOnRelease"));
    auto *alternateRelease = window->findChild<QObject *>(QStringLiteral("alternateShortcutOnRelease"));
    QVERIFY(releaseActionSelector);
    QVERIFY(primaryRelease);
    QVERIFY(alternateRelease);
    QVariantList releaseRows = page->property("shortcutReleaseRows").toList();
    auto firstBoundAction = std::ranges::find_if(releaseRows, [](const QVariant &entry) {
        return !entry.toMap().value(QStringLiteral("primary")).toString().isEmpty();
    });
    QVERIFY(firstBoundAction != releaseRows.cend());
    const QString releaseActionId = firstBoundAction->toMap().value(QStringLiteral("id")).toString();
    page->setProperty("shortcutReleaseActionId", releaseActionId);
    QVERIFY(QMetaObject::invokeMethod(page, "setSelectedShortcutReleasePhase", Q_ARG(int, 0), Q_ARG(bool, true)));
    QTRY_VERIFY(primaryRelease->property("checked").toBool());
    QVERIFY(!fixture.settings.shortcutReleaseBindings().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(page, "setSelectedShortcutReleasePhase", Q_ARG(int, 0), Q_ARG(bool, false)));
    QTRY_VERIFY(!primaryRelease->property("checked").toBool());
    QVERIFY(fixture.settings.shortcutReleaseBindings().isEmpty()
            || fixture.settings.shortcutReleaseBindings() == QStringLiteral("[]"));
    probe->setProperty("text", QStringLiteral("Ctrl+B, C"));
    QTRY_VERIFY(!page->property("diagnostics").toList().isEmpty());
    QTRY_VERIFY(summary->property("text").toString().contains(QStringLiteral("possible external routes")));
    bool sawRecommendation = false;
    for (const auto &entry : page->property("diagnostics").toList())
        sawRecommendation = sawRecommendation || !entry.toMap().value(QStringLiteral("recommendation")).toString().isEmpty();
    QVERIFY(sawRecommendation);
    bool sawMultiplexer = false;
    for (const auto &entry : page->property("diagnostics").toList())
        sawMultiplexer = sawMultiplexer || entry.toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("multiplexer");
    QVERIFY(sawMultiplexer);
    auto *captureButton = window->findChild<QObject *>(QStringLiteral("captureKeyEventButton"));
    auto *capturePressReleaseButton = window->findChild<QObject *>(QStringLiteral("captureKeyPressReleaseButton"));
    auto *captureStatus = window->findChild<QObject *>(QStringLiteral("keyEventCaptureStatus"));
    QVERIFY(captureButton);
    QVERIFY(capturePressReleaseButton);
    QVERIFY(captureStatus);
    auto *sessions = fixture.windows.sessions(window);
    QVERIFY(sessions);
    QCOMPARE(sessions->count(), 1);
    QSignalSpy captured{&fixture.windows, &WindowManager::keyboardEventCaptured};
    QVERIFY(QMetaObject::invokeMethod(captureButton, "clicked"));
    QTRY_VERIFY(page->property("captureArmed").toBool());
    QTest::keyClick(dialog, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(!page->property("captureArmed").toBool());
    QCOMPARE(captured.count(), 1);
    const QVariantMap capturedDetails = captured.takeFirst().at(1).toMap();
    QVERIFY(capturedDetails.contains(QStringLiteral("nativeScanCode")));
    QVERIFY(!capturedDetails.contains(QStringLiteral("text")));
    QVERIFY(!page->property("lastKeyEventDetails").toString().isEmpty());
    QTRY_VERIFY(captureStatus->property("text").toString().contains(QStringLiteral("Native scan code")));
    QTRY_VERIFY(captureStatus->property("text").toString().contains(QStringLiteral("Ctrl+Shift+T")));
    QCOMPARE(sessions->count(), 1); // The captured key did not run the new-tab shortcut.

    QVERIFY(QMetaObject::invokeMethod(captureButton, "clicked"));
    QTRY_VERIFY(page->property("captureArmed").toBool());
    QTest::keyPress(dialog, Qt::Key_Shift);
    QTRY_VERIFY(page->property("captureArmed").toBool());
    QVERIFY(QMetaObject::invokeMethod(captureButton, "clicked"));
    QTRY_VERIFY(!page->property("captureArmed").toBool());
    QTest::keyRelease(dialog, Qt::Key_Shift);
    QCOMPARE(captured.count(), 0);

    QVERIFY(QMetaObject::invokeMethod(capturePressReleaseButton, "clicked"));
    QTRY_VERIFY(page->property("captureArmed").toBool());
    QKeyEvent capturedPress{QEvent::KeyPress,
                            Qt::Key_T,
                            Qt::ControlModifier | Qt::ShiftModifier,
                            20,
                            0x54,
                            0,
                            QStringLiteral("t")};
    QCoreApplication::sendEvent(dialog, &capturedPress);
    QTRY_COMPARE(captured.count(), 1);
    QCOMPARE(captured.first().at(1).toMap().value(QStringLiteral("phase")).toString(), QStringLiteral("press"));
    QVERIFY(page->property("captureArmed").toBool());
    QCOMPARE(sessions->count(), 1);
    QKeyEvent repeatedRelease{QEvent::KeyRelease,
                              Qt::Key_T,
                              Qt::ControlModifier | Qt::ShiftModifier,
                              20,
                              0x54,
                              0,
                              QString{},
                              true,
                              1};
    QCoreApplication::sendEvent(dialog, &repeatedRelease);
    QCOMPARE(captured.count(), 1);
    QVERIFY(page->property("captureArmed").toBool());
    QKeyEvent capturedRelease{QEvent::KeyRelease,
                              Qt::Key_T,
                              Qt::ControlModifier | Qt::ShiftModifier,
                              20,
                              0x54,
                              0,
                              QString{}};
    QCoreApplication::sendEvent(dialog, &capturedRelease);
    QTRY_COMPARE(captured.count(), 2);
    QCOMPARE(captured.at(1).at(1).toMap().value(QStringLiteral("phase")).toString(), QStringLiteral("release"));
    QTRY_VERIFY(!page->property("captureArmed").toBool());
    QTRY_VERIFY(page->property("lastKeyEventDetails").toString().contains(QStringLiteral("Event phase: release")));
    QCOMPARE(sessions->count(), 1); // Neither phase reaches the terminal shortcut.

    auto *profileMappingPreset = window->findChild<QObject *>(QStringLiteral("profileKeyboardMappingPreset"));
    auto *profileMappingShortcut = window->findChild<QObject *>(QStringLiteral("profileKeyboardMappingShortcut"));
    auto *profileMappingAction = window->findChild<QObject *>(QStringLiteral("profileKeyboardMappingAction"));
    auto *profileMappingPayload = window->findChild<QObject *>(QStringLiteral("profileKeyboardMappingPayload"));
    auto *profileMappingConflictNotice = window->findChild<QObject *>(QStringLiteral("profileKeyboardMappingConflictNotice"));
    auto *profileMappingPhysicalKey = window->findChild<QObject *>(QStringLiteral("profileKeyboardMappingPhysicalKey"));
    auto *captureProfilePhysicalKeyButton = window->findChild<QObject *>(QStringLiteral("captureProfilePhysicalKeyButton"));
    auto *addProfileMappingButton = window->findChild<QObject *>(QStringLiteral("addProfileKeyboardMappingButton"));
    auto *saveProfileMappingsButton = window->findChild<QObject *>(QStringLiteral("saveProfileKeyboardMappingsButton"));
    QVERIFY(profileMappingPreset);
    QVERIFY(profileMappingShortcut);
    QVERIFY(profileMappingAction);
    QVERIFY(profileMappingPayload);
    QVERIFY(profileMappingConflictNotice);
    QVERIFY(profileMappingPhysicalKey);
    QVERIFY(captureProfilePhysicalKeyButton);
    QVERIFY(addProfileMappingButton);
    QVERIFY(saveProfileMappingsButton);
    const QStringList profileNames = fixture.presets.names();
    const int testShellIndex = profileNames.indexOf(QStringLiteral("Test shell"));
    QVERIFY(testShellIndex >= 0);
    profileMappingPreset->setProperty("currentIndex", testShellIndex);
    profileMappingShortcut->setProperty("text", QStringLiteral("Ctrl+Shift+P"));
    QTRY_VERIFY(profileMappingConflictNotice->property("visible").toBool());
    profileMappingShortcut->setProperty("text", QStringLiteral("Ctrl+Alt+G"));
    profileMappingAction->setProperty("currentIndex", 0);
    profileMappingPayload->setProperty("text", QStringLiteral("printf 'profile-input-map\\n'"));
    QVERIFY(QMetaObject::invokeMethod(addProfileMappingButton, "clicked"));
    profileMappingPhysicalKey->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(captureProfilePhysicalKeyButton, "clicked"));
    QTRY_VERIFY(page->property("physicalMappingCaptureArmed").toBool());
    QKeyEvent physicalCapture{QEvent::KeyPress,
                              Qt::Key_A,
                              Qt::ControlModifier | Qt::AltModifier,
                              30,
                              0x41,
                              0,
                              QStringLiteral("a")};
    QCoreApplication::sendEvent(dialog, &physicalCapture);
    QTRY_COMPARE(page->property("profileMappingNativeScanCode").toInt(), 30);
    profileMappingPayload->setProperty("text", QStringLiteral("printf 'physical-profile-map\\n'"));
    QVERIFY(QMetaObject::invokeMethod(addProfileMappingButton, "clicked"));
    QVERIFY(QMetaObject::invokeMethod(saveProfileMappingsButton, "clicked"));
    QTRY_VERIFY(fixture.settings.profileKeyboardMappings().contains(QStringLiteral("profile-input-map")));
    const auto savedProfileMappings = QJsonDocument::fromJson(fixture.settings.profileKeyboardMappings().toUtf8()).array();
    QCOMPARE(savedProfileMappings.size(), 2);
    QCOMPARE(savedProfileMappings.first().toObject().value(QStringLiteral("presetName")).toString(), QStringLiteral("Test shell"));
    QCOMPARE(savedProfileMappings.at(1).toObject().value(QStringLiteral("matchMode")).toString(), QStringLiteral("physical"));
    QCOMPARE(savedProfileMappings.at(1).toObject().value(QStringLiteral("nativeScanCode")).toInt(), 30);

    auto *modeEditor = window->findChild<QObject *>(QStringLiteral("customKeyboardModesEditor"));
    auto *newModeButton = window->findChild<QObject *>(QStringLiteral("newCustomModeButton"));
    QVERIFY(modeEditor);
    QVERIFY(newModeButton);
    auto *modeName = window->findChild<QObject *>(QStringLiteral("customModeName"));
    auto *modeEntryShortcut = window->findChild<QObject *>(QStringLiteral("customModeEntryShortcut"));
    auto *modeEntryPhysicalMatch = window->findChild<QObject *>(QStringLiteral("customModeEntryPhysicalMatch"));
    auto *captureModeEntryPhysicalStrokeButton = window->findChild<QObject *>(QStringLiteral("captureCustomModeEntryPhysicalStrokeButton"));
    auto *modeBindingShortcut = window->findChild<QObject *>(QStringLiteral("customModeBindingShortcut"));
    auto *modeBindingAction = window->findChild<QObject *>(QStringLiteral("customModeBindingAction"));
    auto *modeBindingText = window->findChild<QObject *>(QStringLiteral("customModeBindingText"));
    auto *modeBindingForwardKey = window->findChild<QObject *>(QStringLiteral("customModeBindingForwardKey"));
    auto *modeBindingOnRelease = window->findChild<QObject *>(QStringLiteral("customModeBindingOnRelease"));
    auto *modePhysicalMatch = window->findChild<QObject *>(QStringLiteral("customModePhysicalMatch"));
    auto *captureModePhysicalStrokeButton = window->findChild<QObject *>(QStringLiteral("captureCustomModePhysicalStrokeButton"));
    auto *modeTimeout = window->findChild<QObject *>(QStringLiteral("customModeTimeout"));
    auto *modeExitAfterAction = window->findChild<QObject *>(QStringLiteral("customModeExitAfterAction"));
    auto *addActionStepButton = window->findChild<QObject *>(QStringLiteral("addCustomModeActionStepButton"));
    auto *shareBinding = window->findChild<QObject *>(QStringLiteral("customModeBindingSharing"));
    QVERIFY(modeName);
    QVERIFY(modeEntryShortcut);
    QVERIFY(modeEntryPhysicalMatch);
    QVERIFY(captureModeEntryPhysicalStrokeButton);
    QVERIFY(modeBindingShortcut);
    QVERIFY(modeBindingAction);
    QVERIFY(modeBindingText);
    QVERIFY(modeBindingForwardKey);
    QVERIFY(modeBindingOnRelease);
    QVERIFY(modePhysicalMatch);
    QVERIFY(captureModePhysicalStrokeButton);
    QVERIFY(modeTimeout);
    QVERIFY(modeExitAfterAction);
    QVERIFY(addActionStepButton);
    QVERIFY(shareBinding);
    modeEditor->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(newModeButton, "clicked"));
    modeName->setProperty("text", QStringLiteral("Review"));
    modeEntryShortcut->setProperty("text", QStringLiteral("Ctrl+Alt+M, C"));
    modeEntryPhysicalMatch->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(captureModeEntryPhysicalStrokeButton, "clicked"));
    QTRY_VERIFY(page->property("customEntryPhysicalCaptureArmed").toBool());
    QKeyEvent firstEntryPhysicalCapture{QEvent::KeyPress,
                                        Qt::Key_M,
                                        Qt::ControlModifier | Qt::AltModifier,
                                        50,
                                        0x4d,
                                        0,
                                        QStringLiteral("m")};
    QCoreApplication::sendEvent(dialog, &firstEntryPhysicalCapture);
    QTRY_COMPARE(page->property("customEntryPhysicalStrokes").toList().size(), 1);
    QVERIFY(QMetaObject::invokeMethod(captureModeEntryPhysicalStrokeButton, "clicked"));
    QTRY_VERIFY(page->property("customEntryPhysicalCaptureArmed").toBool());
    QKeyEvent secondEntryPhysicalCapture{QEvent::KeyPress, Qt::Key_C, Qt::NoModifier, 54, 0x43, 0, QStringLiteral("c")};
    QCoreApplication::sendEvent(dialog, &secondEntryPhysicalCapture);
    QTRY_COMPARE(page->property("customEntryPhysicalStrokes").toList().size(), 2);
    modeTimeout->setProperty("value", 10000);
    modeBindingShortcut->setProperty("text", QStringLiteral("H"));
    modeBindingAction->setProperty("currentIndex", 10);
    auto *addBindingButton = window->findChild<QObject *>(QStringLiteral("addCustomModeBindingButton"));
    auto *saveModeButton = window->findChild<QObject *>(QStringLiteral("saveCustomModeButton"));
    QVERIFY(addBindingButton);
    QVERIFY(saveModeButton);
    QVERIFY(QMetaObject::invokeMethod(addBindingButton, "clicked"));
    modeBindingAction->setProperty("currentIndex", 19);
    modeBindingShortcut->setProperty("text", QStringLiteral("J"));
    modeBindingText->setProperty("text", QStringLiteral("printf 'literal text\\n'"));
    shareBinding->setProperty("currentIndex", 1);
    QVERIFY(QMetaObject::invokeMethod(addActionStepButton, "clicked"));
    modeBindingAction->setProperty("currentIndex", 20);
    modeBindingForwardKey->setProperty("text", QStringLiteral("Return"));
    QVERIFY(QMetaObject::invokeMethod(addActionStepButton, "clicked"));
    QVERIFY(QMetaObject::invokeMethod(addBindingButton, "clicked"));
    modeBindingAction->setProperty("currentIndex", 19);
    modeBindingText->setProperty("text", QStringLiteral("printf 'physical-mode-map\\n'"));
    modePhysicalMatch->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(captureModePhysicalStrokeButton, "clicked"));
    QTRY_VERIFY(page->property("customPhysicalCaptureArmed").toBool());
    QKeyEvent firstModePhysicalCapture{QEvent::KeyPress,
                                       Qt::Key_Q,
                                       Qt::ControlModifier | Qt::AltModifier,
                                       30,
                                       0x51,
                                       0,
                                       QStringLiteral("q")};
    QCoreApplication::sendEvent(dialog, &firstModePhysicalCapture);
    QTRY_COMPARE(page->property("customModePhysicalStrokes").toList().size(), 1);
    QVERIFY(QMetaObject::invokeMethod(captureModePhysicalStrokeButton, "clicked"));
    QTRY_VERIFY(page->property("customPhysicalCaptureArmed").toBool());
    QKeyEvent secondModePhysicalCapture{QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, 48, 0x58, 0, QStringLiteral("x")};
    QCoreApplication::sendEvent(dialog, &secondModePhysicalCapture);
    QTRY_COMPARE(page->property("customModePhysicalStrokes").toList().size(), 2);
    QVERIFY(QMetaObject::invokeMethod(addBindingButton, "clicked"));
    modeBindingShortcut->setProperty("text", QStringLiteral("Y"));
    modeBindingAction->setProperty("currentIndex", 10);
    modeBindingOnRelease->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(addBindingButton, "clicked"));
    modeBindingShortcut->setProperty("text", QStringLiteral("G"));
    modeBindingAction->setProperty("currentIndex", 23);
    modeBindingOnRelease->setProperty("checked", false);
    modePhysicalMatch->setProperty("checked", false);
    QVERIFY(QMetaObject::invokeMethod(addBindingButton, "clicked"));
    modeBindingShortcut->setProperty("text", QStringLiteral("U"));
    modeBindingAction->setProperty("currentIndex", 26);
    QVERIFY(QMetaObject::invokeMethod(addBindingButton, "clicked"));
    modeExitAfterAction->setProperty("checked", false);
    QVERIFY(QMetaObject::invokeMethod(saveModeButton, "clicked"));
    QTRY_VERIFY(fixture.settings.customKeyboardModes().contains(QStringLiteral("Review")));
    const auto modes = QJsonDocument::fromJson(fixture.settings.customKeyboardModes().toUtf8()).array();
    QCOMPARE(modes.size(), 1);
    const auto savedBindings = modes.first().toObject().value(QStringLiteral("bindings")).toArray();
    QCOMPARE(modes.first().toObject().value(QStringLiteral("entryMatchMode")).toString(), QStringLiteral("physical"));
    QCOMPARE(modes.first().toObject().value(QStringLiteral("entryPhysicalStrokes")).toArray().size(), 2);
    QCOMPARE(savedBindings.size(), 6);
    QCOMPARE(savedBindings.first().toObject().value(QStringLiteral("actionId")).toString(), QStringLiteral("pane_maximize"));
    QCOMPARE(savedBindings.at(1).toObject().value(QStringLiteral("actionId")).toString(), QStringLiteral("terminal_send_text"));
    QCOMPARE(savedBindings.at(1).toObject().value(QStringLiteral("text")).toString(), QStringLiteral("printf 'literal text\\n'"));
    QCOMPARE(savedBindings.at(1).toObject().value(QStringLiteral("actions")).toArray().size(), 2);
    QVERIFY(savedBindings.at(1).toObject().value(QStringLiteral("shared")).toBool());
    QCOMPARE(savedBindings.at(2).toObject().value(QStringLiteral("matchMode")).toString(), QStringLiteral("physical"));
    QCOMPARE(savedBindings.at(2).toObject().value(QStringLiteral("physicalStrokes")).toArray().size(), 2);
    QCOMPARE(savedBindings.at(3).toObject().value(QStringLiteral("shortcut")).toString(), QStringLiteral("Y"));
    QVERIFY(savedBindings.at(3).toObject().value(QStringLiteral("triggerOnRelease")).toBool());
    QCOMPARE(savedBindings.at(4).toObject().value(QStringLiteral("shortcut")).toString(), QStringLiteral("G"));
    QCOMPARE(savedBindings.at(4).toObject().value(QStringLiteral("actionId")).toString(), QStringLiteral("pane_arrange_grid"));
    QCOMPARE(savedBindings.at(5).toObject().value(QStringLiteral("shortcut")).toString(), QStringLiteral("U"));
    QCOMPARE(savedBindings.at(5).toObject().value(QStringLiteral("actionId")).toString(), QStringLiteral("pane_layout_undo"));
    const QString customModeId = modes.first().toObject().value(QStringLiteral("id")).toString();
    QVERIFY(!customModeId.isEmpty());
    QVERIFY(dialog->close());
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));

    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
    QPointer<TerminalSession> originalPane{sessions->currentSession()};
    auto *splitRightAction = window->findChild<QObject *>(QStringLiteral("splitRightAction"));
    QVERIFY(splitRightAction);
    QVERIFY(QMetaObject::invokeMethod(splitRightAction, "trigger"));
    QTRY_COMPARE(sessions->currentTab()->paneCount(), 2);
    QVERIFY(originalPane);
    QPointer<TerminalSession> modePane{sessions->currentSession()};
    QVERIFY(modePane);
    auto *enterCustomMode = window->findChild<QObject *>(QStringLiteral("enterCustomKeyboardMode_") + customModeId);
    QVERIFY(enterCustomMode);
    QVERIFY(enterCustomMode->property("enabled").toBool());
    QSignalSpy physicalModeEntryActivated{&fixture.windows, &WindowManager::customKeyboardShortcutActivated};
    QKeyEvent wrongPhysicalEntryFirst{QEvent::KeyPress,
                                      Qt::Key_M,
                                      Qt::ControlModifier | Qt::AltModifier,
                                      31,
                                      0x4d,
                                      0,
                                      QStringLiteral("m")};
    QCoreApplication::sendEvent(window, &wrongPhysicalEntryFirst);
    QKeyEvent wrongPhysicalEntrySecond{QEvent::KeyPress, Qt::Key_C, Qt::NoModifier, 55, 0x43, 0, QStringLiteral("c")};
    QCoreApplication::sendEvent(window, &wrongPhysicalEntrySecond);
    QCOMPARE(physicalModeEntryActivated.count(), 0);
    QCOMPARE(window->property("activeKeyboardMode").toString(), QString{});
    QKeyEvent physicalModeEntryFirst{QEvent::KeyPress,
                                     Qt::Key_Q,
                                     Qt::ControlModifier | Qt::AltModifier,
                                     50,
                                     0x51,
                                     0,
                                     QStringLiteral("q")};
    QCoreApplication::sendEvent(window, &physicalModeEntryFirst);
    QCOMPARE(physicalModeEntryActivated.count(), 0);
    QKeyEvent physicalModeEntrySecond{QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, 54, 0x58, 0, QStringLiteral("x")};
    QCoreApplication::sendEvent(window, &physicalModeEntrySecond);
    QTRY_COMPARE(physicalModeEntryActivated.count(), 1);
    QVERIFY(physicalModeEntryActivated.first().at(3).toBool());
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + customModeId);
    QSignalSpy physicalModeBindingActivated{&fixture.windows, &WindowManager::customKeyboardShortcutActivated};
    QKeyEvent firstModePhysicalPress{QEvent::KeyPress,
                                     Qt::Key_Z,
                                     Qt::ControlModifier | Qt::AltModifier,
                                     30,
                                     0x5a,
                                     0,
                                     QStringLiteral("z")};
    QCoreApplication::sendEvent(window, &firstModePhysicalPress);
    QCOMPARE(physicalModeBindingActivated.count(), 0);
    QKeyEvent secondModePhysicalPress{QEvent::KeyPress, Qt::Key_C, Qt::NoModifier, 48, 0x43, 0, QStringLiteral("c")};
    QCoreApplication::sendEvent(window, &secondModePhysicalPress);
    QTRY_COMPARE(physicalModeBindingActivated.count(), 1);
    QCOMPARE(physicalModeBindingActivated.first().at(1).toString(), customModeId);
    QCOMPARE(physicalModeBindingActivated.first().at(2).toString(), QStringLiteral("terminal_send_text"));
    const QVariantList physicalModeActions = physicalModeBindingActivated.first().at(4).toMap().value(QStringLiteral("actions")).toList();
    QCOMPARE(physicalModeActions.size(), 1);
    QCOMPARE(physicalModeActions.first().toMap().value(QStringLiteral("text")).toString(), QStringLiteral("printf 'physical-mode-map\\n'"));
    QCOMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + customModeId);
    QSignalSpy deadKeyBindingActivated{&fixture.windows, &WindowManager::customKeyboardShortcutActivated};
    QKeyEvent pendingPhysicalPrefix{QEvent::KeyPress,
                                    Qt::Key_Z,
                                    Qt::ControlModifier | Qt::AltModifier,
                                    30,
                                    0x5a,
                                    0,
                                    QStringLiteral("z")};
    QCoreApplication::sendEvent(window, &pendingPhysicalPrefix);
    QCOMPARE(deadKeyBindingActivated.count(), 0);
    QKeyEvent deadKeyPress{QEvent::KeyPress, Qt::Key_Dead_Acute, Qt::NoModifier, 0, 0, 0, QString{}};
    QCoreApplication::sendEvent(window, &deadKeyPress);
    QCOMPARE(deadKeyBindingActivated.count(), 0);
    QKeyEvent afterDeadKeyPress{QEvent::KeyPress, Qt::Key_C, Qt::NoModifier, 48, 0x43, 0, QStringLiteral("c")};
    QCoreApplication::sendEvent(window, &afterDeadKeyPress);
    QCOMPARE(deadKeyBindingActivated.count(), 0);
    QKeyEvent pendingImePrefix{QEvent::KeyPress,
                               Qt::Key_Z,
                               Qt::ControlModifier | Qt::AltModifier,
                               30,
                               0x5a,
                               0,
                               QStringLiteral("z")};
    QCoreApplication::sendEvent(window, &pendingImePrefix);
    QInputMethodEvent composingText{QStringLiteral("e"), {}};
    QCoreApplication::sendEvent(window, &composingText);
    QCoreApplication::sendEvent(window, &afterDeadKeyPress);
    QCOMPARE(deadKeyBindingActivated.count(), 0);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});
    QKeyEvent reentryPhysicalFirst{QEvent::KeyPress,
                                   Qt::Key_Z,
                                   Qt::ControlModifier | Qt::AltModifier,
                                   50,
                                   0x5a,
                                   0,
                                   QStringLiteral("z")};
    QCoreApplication::sendEvent(window, &reentryPhysicalFirst);
    QKeyEvent reentryPhysicalSecond{QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, 54, 0x58, 0, QStringLiteral("x")};
    QCoreApplication::sendEvent(window, &reentryPhysicalSecond);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + customModeId);
    auto *customModeTab = sessions->currentTab();
    customModeTab->root()->setRatio(0.7);
    QTest::keyClick(window, Qt::Key_G);
    QTRY_COMPARE(customModeTab->root()->ratio(), 0.5);
    QCOMPARE(customModeTab->paneCount(), 2);
    QCOMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + customModeId);
    QTest::keyClick(window, Qt::Key_U);
    QTRY_COMPARE(customModeTab->root()->ratio(), 0.7);
    QCOMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + customModeId);
    QTest::keyClick(window, Qt::Key_Q);
    QTRY_VERIFY(modePane->historyText().contains(QLatin1Char('q')));
    QCOMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + customModeId);
    QTest::keyClick(window, Qt::Key_H);
    QTRY_VERIFY(sessions->currentTab()->maximized());
    QCOMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + customModeId);
    QTest::keyClick(window, Qt::Key_J);
    QTRY_VERIFY2(modePane->historyText().contains(QStringLiteral("literal text")), qPrintable(modePane->historyText()));
    QTRY_VERIFY(modePane->historyText().contains(QStringLiteral("printf")));
    QCOMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + customModeId);

    QVariantList modesWithStackedMode;
    for (const auto &modeValue : QJsonDocument::fromJson(fixture.settings.customKeyboardModes().toUtf8()).array())
        modesWithStackedMode.push_back(modeValue.toObject().toVariantMap());
    QVariantMap reviewMode = modesWithStackedMode.first().toMap();
    QVariantList reviewBindings = reviewMode.value(QStringLiteral("bindings")).toList();
    const QVariantList selectedChain{QVariantMap{{QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
                                                  {QStringLiteral("text"), QStringLiteral("printf 'selected-ok\\n'")}},
                                     QVariantMap{{QStringLiteral("actionId"), QStringLiteral("terminal_send_key")},
                                                  {QStringLiteral("forwardKey"), QStringLiteral("Return")}}};
    reviewBindings.push_back(QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("K")},
                                         {QStringLiteral("actions"), selectedChain},
                                         {QStringLiteral("sharingPolicy"), QStringLiteral("selected")},
                                         {QStringLiteral("sharedModeIds"), QVariantList{QStringLiteral("stacked-mode")}}});
    const QVariantList exceptChain{QVariantMap{{QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
                                                {QStringLiteral("text"), QStringLiteral("printf 'except-ok\\n'")}},
                                   QVariantMap{{QStringLiteral("actionId"), QStringLiteral("terminal_send_key")},
                                                {QStringLiteral("forwardKey"), QStringLiteral("Return")}}};
    reviewBindings.push_back(QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("L")},
                                         {QStringLiteral("actions"), exceptChain},
                                         {QStringLiteral("sharingPolicy"), QStringLiteral("except")},
                                         {QStringLiteral("sharedModeIds"), QVariantList{QStringLiteral("blocked-mode")}}});
    reviewBindings.push_back(QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("D")},
                                         {QStringLiteral("actions"), QVariantList{
                                              QVariantMap{{QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
                                                          {QStringLiteral("text"), QStringLiteral("printf 'multi-ok\\n'")}},
                                              QVariantMap{{QStringLiteral("actionId"), QStringLiteral("terminal_send_key")},
                                                          {QStringLiteral("forwardKey"), QStringLiteral("Return, Return")}}}}});
    const QVariantList shortPrefixChain{QVariantMap{{QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
                                                     {QStringLiteral("text"), QStringLiteral("printf 'short-prefix\\n'")}},
                                        QVariantMap{{QStringLiteral("actionId"), QStringLiteral("terminal_send_key")},
                                                     {QStringLiteral("forwardKey"), QStringLiteral("Return")}}};
    const QVariantList longPrefixChain{QVariantMap{{QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
                                                    {QStringLiteral("text"), QStringLiteral("printf 'long-prefix\\n'")}},
                                       QVariantMap{{QStringLiteral("actionId"), QStringLiteral("terminal_send_key")},
                                                    {QStringLiteral("forwardKey"), QStringLiteral("Return")}}};
    reviewBindings.push_back(QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("A")},
                                         {QStringLiteral("actions"), shortPrefixChain}});
    reviewBindings.push_back(QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("A, B")},
                                         {QStringLiteral("actions"), longPrefixChain}});
    reviewBindings.push_back(QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("Z, B")},
                                         {QStringLiteral("actionId"), QStringLiteral("pane_focus_left")}});
    reviewMode.insert(QStringLiteral("bindings"), reviewBindings);
    modesWithStackedMode[0] = reviewMode;
    modesWithStackedMode.push_back(QVariantMap{{QStringLiteral("id"), QStringLiteral("stacked-mode")},
                                               {QStringLiteral("name"), QStringLiteral("Stacked")},
                                               {QStringLiteral("entryShortcut"), QStringLiteral("Ctrl+Alt+N")},
                                               {QStringLiteral("timeoutMs"), 2000},
                                               {QStringLiteral("exitAfterAction"), true},
                                               {QStringLiteral("activationPolicy"), QStringLiteral("stack")},
                                               {QStringLiteral("bindings"), QVariantList{QVariantMap{
                                                    {QStringLiteral("shortcut"), QStringLiteral("O")},
                                                    {QStringLiteral("actionId"), QStringLiteral("pane_focus_right")}}}}});
    modesWithStackedMode.push_back(QVariantMap{{QStringLiteral("id"), QStringLiteral("blocked-mode")},
                                               {QStringLiteral("name"), QStringLiteral("Blocked")},
                                               {QStringLiteral("entryShortcut"), QStringLiteral("Ctrl+Alt+B")},
                                               {QStringLiteral("timeoutMs"), 2000},
                                               {QStringLiteral("exitAfterAction"), true},
                                               {QStringLiteral("bindings"), QVariantList{QVariantMap{
                                                    {QStringLiteral("shortcut"), QStringLiteral("P")},
                                                    {QStringLiteral("actionId"), QStringLiteral("pane_focus_left")}}}}});
    QVERIFY(fixture.settings.saveCustomKeyboardModes(modesWithStackedMode).isEmpty());
    QTest::keyClick(window, Qt::Key_D);
    QTRY_VERIFY(modePane->historyText().contains(QStringLiteral("multi-ok")));
    QTest::keyClick(window, Qt::Key_A);
    QTest::qWait(1100);
    QTRY_VERIFY(modePane->historyText().contains(QStringLiteral("short-prefix")));
    QTest::keyClick(window, Qt::Key_A);
    QTest::keyClick(window, Qt::Key_B);
    QTRY_VERIFY(modePane->historyText().contains(QStringLiteral("long-prefix")));
    QCOMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + customModeId);
    QTest::keyClick(window, Qt::Key_Z);
    QTest::qWait(1100);
    QTRY_VERIFY(modePane->historyText().trimmed().endsWith(QLatin1Char('z')));
    QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:stacked-mode"));
    QTest::keyClick(window, Qt::Key_H);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + customModeId);
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});

    QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:stacked-mode"));
    QTest::keyClick(window, Qt::Key_J);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});
    QTRY_VERIFY(modePane->historyText().contains(QStringLiteral("literal text")));

    QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:stacked-mode"));
    QTest::keyClick(window, Qt::Key_K);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});
    QTRY_VERIFY(modePane->historyText().contains(QStringLiteral("selected-ok")));

    QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:stacked-mode"));
    QTest::keyClick(window, Qt::Key_L);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});
    QTRY_VERIFY(modePane->historyText().contains(QStringLiteral("except-ok")));

    QTest::keyClick(window, Qt::Key_B, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:blocked-mode"));
    QTest::keyClick(window, Qt::Key_L);
    QTest::qWait(100);
    QCOMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:blocked-mode"));

    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});

    const QString currentProfileName = modePane->currentPresetName();
    QVERIFY(!currentProfileName.isEmpty());
    modesWithStackedMode.push_back(QVariantMap{{QStringLiteral("id"), QStringLiteral("profile-only-mode")},
                                               {QStringLiteral("name"), QStringLiteral("Profile Only")},
                                               {QStringLiteral("entryShortcut"), QStringLiteral("Ctrl+Alt+V")},
                                               {QStringLiteral("timeoutMs"), 10000},
                                               {QStringLiteral("exitAfterAction"), true},
                                               {QStringLiteral("presetNames"), QVariantList{currentProfileName}},
                                               {QStringLiteral("bindings"), QVariantList{QVariantMap{
                                                    {QStringLiteral("shortcut"), QStringLiteral("T")},
                                                    {QStringLiteral("actionId"), QStringLiteral("pane_focus_left")}}}}});
    modesWithStackedMode.push_back(QVariantMap{{QStringLiteral("id"), QStringLiteral("other-profile-mode")},
                                               {QStringLiteral("name"), QStringLiteral("Other Profile")},
                                               {QStringLiteral("entryShortcut"), QStringLiteral("Ctrl+Alt+P")},
                                               {QStringLiteral("timeoutMs"), 10000},
                                               {QStringLiteral("exitAfterAction"), true},
                                               {QStringLiteral("presetNames"), QVariantList{QStringLiteral("Not the focused profile")}},
                                               {QStringLiteral("bindings"), QVariantList{QVariantMap{
                                                    {QStringLiteral("shortcut"), QStringLiteral("R")},
                                                    {QStringLiteral("actionId"), QStringLiteral("pane_focus_right")}}}}});
    QVERIFY(fixture.settings.saveCustomKeyboardModes(modesWithStackedMode).isEmpty());
    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::AltModifier);
    QCOMPARE(window->property("activeKeyboardMode").toString(), QString{});
    QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:profile-only-mode"));
    QTest::keyClick(window, Qt::Key_T);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});
    QCOMPARE(modePane->currentPresetName(), QStringLiteral("Test shell"));
    auto *focusedPane = qobject_cast<TerminalSession *>(window->property("currentSession").value<QObject *>());
    QVERIFY(focusedPane);
    QCOMPARE(focusedPane->currentPresetName(), QStringLiteral("Test shell"));

    QVERIFY(fixture.presets.savePreset(QStringLiteral("Alternate shell"), {}));
    QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:profile-only-mode"));
    QVERIFY(focusedPane->setCurrentPreset(QStringLiteral("Alternate shell")));
    QTRY_COMPARE(focusedPane->currentPresetName(), QStringLiteral("Alternate shell"));
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});
    QVERIFY(focusedPane->setCurrentPreset(QStringLiteral("Test shell")));
    QTRY_COMPARE(focusedPane->currentPresetName(), QStringLiteral("Test shell"));
    QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:profile-only-mode"));
    QTest::keyClick(window, Qt::Key_T);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});

    QTRY_COMPARE(window->property("profileKeyboardMappings").toList().size(), 2);
    QSignalSpy profileMappingActivated{&fixture.windows, &WindowManager::customKeyboardShortcutActivated};
    QTest::keyClick(window, Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(profileMappingActivated.count(), 1);
    const QVariantMap profilePayload = profileMappingActivated.first().at(4).toMap();
    QVERIFY(profilePayload.value(QStringLiteral("profileInputMapping")).toBool());
    const QVariantList profileActions = profilePayload.value(QStringLiteral("actions")).toList();
    QCOMPARE(profileActions.size(), 1);
    QCOMPARE(profileActions.first().toMap().value(QStringLiteral("actionId")).toString(), QStringLiteral("terminal_send_text"));
    QCOMPARE(profileActions.first().toMap().value(QStringLiteral("text")).toString(), QStringLiteral("printf 'profile-input-map\\n'"));
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY2(focusedPane->historyText().contains(QStringLiteral("profile-input-map")), qPrintable(focusedPane->historyText()));

    QSignalSpy physicalMappingActivated{&fixture.windows, &WindowManager::customKeyboardShortcutActivated};
    QKeyEvent alternateLayoutKey{QEvent::KeyPress,
                                 Qt::Key_Q,
                                 Qt::ControlModifier | Qt::AltModifier,
                                 30,
                                 0x51,
                                 0,
                                 QStringLiteral("q")};
    QCoreApplication::sendEvent(window, &alternateLayoutKey);
    QTRY_COMPARE(physicalMappingActivated.count(), 1);
    const QVariantMap physicalPayload = physicalMappingActivated.first().at(4).toMap();
    QVERIFY(physicalPayload.value(QStringLiteral("profileInputMapping")).toBool());
    QCOMPARE(physicalPayload.value(QStringLiteral("actions")).toList().first().toMap().value(QStringLiteral("text")).toString(),
             QStringLiteral("printf 'physical-profile-map\\n'"));
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY2(focusedPane->historyText().contains(QStringLiteral("physical-profile-map")), qPrintable(focusedPane->historyText()));
    QSignalSpy altGrMappingActivated{&fixture.windows, &WindowManager::customKeyboardShortcutActivated};
    QKeyEvent altGrText{QEvent::KeyPress,
                        Qt::Key_G,
                        Qt::ControlModifier | Qt::AltModifier | Qt::GroupSwitchModifier,
                        30,
                        0x47,
                        0,
                        QStringLiteral("@")};
    QCoreApplication::sendEvent(window, &altGrText);
    QCOMPARE(altGrMappingActivated.count(), 0);

    const QVariantList scopedMappings{
        QVariantMap{{QStringLiteral("presetName"), QStringLiteral("Test shell")},
                    {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+G")},
                    {QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
                    {QStringLiteral("text"), QStringLiteral("printf 'profile-input-map\\n'")}},
        QVariantMap{{QStringLiteral("presetName"), QStringLiteral("Alternate shell")},
                    {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+G, A")},
                    {QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
                    {QStringLiteral("text"), QStringLiteral("printf 'alternate-profile-map\\n'")}}};
    QVERIFY(fixture.settings.saveProfileKeyboardMappings(scopedMappings).isEmpty());
    QVERIFY(focusedPane->setCurrentPreset(QStringLiteral("Alternate shell")));
    QTRY_COMPARE(focusedPane->currentPresetName(), QStringLiteral("Alternate shell"));
    QSignalSpy alternateProfileMappingActivated{&fixture.windows, &WindowManager::customKeyboardShortcutActivated};
    QTest::keyClick(window, Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    QCOMPARE(alternateProfileMappingActivated.count(), 0);
    QTest::keyClick(window, Qt::Key_A);
    QTRY_COMPARE(alternateProfileMappingActivated.count(), 1);
    QCOMPARE(alternateProfileMappingActivated.first().at(4).toMap().value(QStringLiteral("presetName")).toString(),
             QStringLiteral("Alternate shell"));
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY2(focusedPane->historyText().contains(QStringLiteral("alternate-profile-map")), qPrintable(focusedPane->historyText()));

    auto releaseModes = QJsonDocument::fromJson(fixture.settings.customKeyboardModes().toUtf8()).array().toVariantList();
    releaseModes.push_back(QVariantMap{{QStringLiteral("id"), QStringLiteral("release-phase-mode")},
                                       {QStringLiteral("name"), QStringLiteral("Release phase")},
                                       {QStringLiteral("entryShortcut"), QStringLiteral("Ctrl+Alt+R")},
                                       {QStringLiteral("timeoutMs"), 5000},
                                       {QStringLiteral("exitAfterAction"), true},
                                       {QStringLiteral("bindings"), QVariantList{QVariantMap{
                                            {QStringLiteral("shortcut"), QStringLiteral("X")},
                                            {QStringLiteral("triggerOnRelease"), true},
                                            {QStringLiteral("actionId"), QStringLiteral("pane_split_right")}}}}});
    QVERIFY(fixture.settings.saveCustomKeyboardModes(releaseModes).isEmpty());
    QTest::keyClick(window, Qt::Key_R, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:release-phase-mode"));
    const int panesBeforeRelease = sessions->currentTab()->paneCount();
    QTest::keyPress(window, Qt::Key_X);
    QCOMPARE(sessions->currentTab()->paneCount(), panesBeforeRelease);
    QKeyEvent repeatedReleaseBinding{QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"), true};
    QCoreApplication::sendEvent(window, &repeatedReleaseBinding);
    QCOMPARE(sessions->currentTab()->paneCount(), panesBeforeRelease);
    QTest::keyRelease(window, Qt::Key_X);
    QTRY_COMPARE(sessions->currentTab()->paneCount(), panesBeforeRelease + 1);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});

    QTest::keyClick(window, Qt::Key_R, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:release-phase-mode"));
    const int panesBeforeCancelledRelease = sessions->currentTab()->paneCount();
    QTest::keyPress(window, Qt::Key_X);
    QEvent deactivated{QEvent::WindowDeactivate};
    QCoreApplication::sendEvent(window, &deactivated);
    QTest::keyRelease(window, Qt::Key_X);
    QCOMPARE(sessions->currentTab()->paneCount(), panesBeforeCancelledRelease);
}

void ApplicationTest::livePaneHistorySearch()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *session = fixture.windows.sessions(window)->currentSession();
    QVERIFY(session);
    session->feed("KwiNG-live-Needle\r\n");

    auto *action = window->findChild<QObject *>(QStringLiteral("paneHistoryAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("paneHistorySearch"));
    QTRY_VERIFY(dialog);
    auto *query = window->findChild<QObject *>(QStringLiteral("paneHistoryQuery"));
    auto *smartCase = window->findChild<QObject *>(QStringLiteral("historySearchSmartCase"));
    auto *search = window->findChild<QObject *>(QStringLiteral("workspaceHistorySearch"));
    QVERIFY(query);
    QVERIFY(smartCase);
    QVERIFY(search);
    smartCase->setProperty("checked", true);
    QTRY_VERIFY(smartCase->property("checked").toBool());

    // No Search-button click: typing alone starts a debounced live scan.
    QTRY_VERIFY(query->property("activeFocus").toBool());
    for (const char letter : QByteArrayLiteral("needle")) {
        QTest::keyClick(window, static_cast<Qt::Key>(Qt::Key_A + letter - 'a'));
    }
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("needle"));
    QTRY_VERIFY(search->property("started").toBool());
    QTRY_VERIFY(!search->property("busy").toBool());
    QTRY_COMPARE(dialog->property("matches").toList().size(), 1);

    // Smart case treats lowercase input as insensitive and uppercase as exact.
    query->setProperty("text", QStringLiteral("NEEDLE"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "scheduleRefresh"));
    QTRY_VERIFY(search->property("started").toBool());
    QTRY_VERIFY(!search->property("busy").toBool());
    QTRY_COMPARE(dialog->property("matches").toList().size(), 0);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
}

void ApplicationTest::kittyPresetImportReview()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *settings = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(settings);
    QVERIFY(QMetaObject::invokeMethod(settings, "open", Q_ARG(QVariant, QVariant(QStringLiteral("presets")))));
    auto *page = window->findChild<QObject *>(QStringLiteral("presetsSettings"));
    QTRY_VERIFY(page);

    QTemporaryDir source;
    QVERIFY(source.isValid());
    const QString marker{source.filePath(QStringLiteral("must-not-run"))};
    const QString included{source.filePath(QStringLiteral("included.conf"))};
    QFile includedFile{included};
    QVERIFY(includedFile.open(QIODevice::WriteOnly));
    QCOMPARE(includedFile.write("shell /usr/bin/false\n"), qint64(21));
    includedFile.close();

    QString config = QStringLiteral(
        "shell /usr/bin/touch \n"
        "\\ %1\n"
        "font_family \"Fira Code\"\n"
        "font_size 13.5\n"
        "background_opacity 0.72\n"
        "window_padding_width 4, 8, 12\n"
        "single_window_padding_width 3\n"
        "cursor_shape underline\n"
        "scrollbar hovered\n"
        "foreground #eeeeee\n"
        "background #111111\n"
        "selection_foreground #222222\n"
        "selection_background #333333\n"
        "cursor #dddddd\n"
        "cursor_text_color #000000\n"
        "color0 #000000\n"
        "color1 #800000\n"
        "color2 #008000\n"
        "color3 #808000\n"
        "color4 #000080\n"
        "color5 #800080\n"
        "color6 #008080\n"
        "color7 #c0c0c0\n"
        "color255 #123456\n"
        "color256 #654321\n"
        "include included.conf\n"
        "env TOKEN=never-display-this\n"
        "envinclude PRIVATE_*\n"
        "geninclude generate.py\n"
        "map_timeout 1.25\n"
        "map f1 send_key ctrl+s\n"
        "map ctrl+alt+e send_text normal,application echo build\n"
        "map ctrl+x>ctrl+y send_key ctrl+c alt+y\n"
        "map ctrl+shift+space discard_event\n"
        "map ctrl+alt+r send_text normal,application echo unsafe\\r\n"
        "map --new-mode build --timeout 12.5 --on-action end --on-unknown ignore ctrl+k\n"
        "map --mode build h neighboring_window left\n"
        "map --mode=build ctrl+alt+e send_text normal,application echo mode\n"
        "map --mode build ctrl+shift+space discard_event\n"
        "map --new-mode inherited ctrl+j\n"
        "map --mode inherited escape pop_keyboard_mode\n"
        "map --mode=kitty-app ctrl+alt+f launch /usr/bin/true\n"
        "map ctrl+shift+f1 launch /usr/bin/touch %1\n"
        "working_directory /tmp/not-a-kitty-setting\n")
                       .arg(marker);
    const QString filePath{source.filePath(QStringLiteral("kitty.conf"))};
    QFile file{filePath};
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray bytes{config.toUtf8()};
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();

    auto *review = page->findChild<QObject *>(QStringLiteral("presetTransferReview"));
    QVERIFY(review);
    const QUrl fileUrl{QUrl::fromLocalFile(filePath)};
    QVERIFY(QMetaObject::invokeMethod(review, "openImport", Q_ARG(QUrl, fileUrl), Q_ARG(QString, QString{})));
    const QVariantMap plan = review->property("review").toMap();
    QVERIFY(plan.value(QStringLiteral("valid")).toBool());
    QCOMPARE(plan.value(QStringLiteral("sourceFormat")).toString(), QStringLiteral("kitty"));
    QCOMPARE(plan.value(QStringLiteral("command")).toStringList(), QStringList({QStringLiteral("/usr/bin/touch"), marker}));
    QCOMPARE(plan.value(QStringLiteral("fontFamily")).toString(), QStringLiteral("Fira Code"));
    QCOMPARE(plan.value(QStringLiteral("fontPointSize")).toDouble(), 13.5);
    QCOMPARE(plan.value(QStringLiteral("backgroundOpacity")).toDouble(), 0.72);
    QCOMPARE(plan.value(QStringLiteral("padding")).toString(), QStringLiteral("4, 8, 12, 8"));
    QCOMPARE(plan.value(QStringLiteral("cursorShape")).toString(), QStringLiteral("underscore"));
    QCOMPARE(plan.value(QStringLiteral("scrollbarState")).toString(), QStringLiteral("visible"));
    QVERIFY(plan.value(QStringLiteral("kittyPaletteAvailable")).toBool());
    QVERIFY(plan.value(QStringLiteral("hasAppearance")).toBool());
    QCOMPARE(plan.value(QStringLiteral("profileKeyboardMappingCount")).toInt(), 4);
    QVERIFY(plan.value(QStringLiteral("hasProfileKeyboardMappings")).toBool());
    QCOMPARE(plan.value(QStringLiteral("kittyCustomModeCount")).toInt(), 2);
    const QVariantList reviewedModes = plan.value(QStringLiteral("kittyCustomModes")).toList();
    QCOMPARE(reviewedModes.size(), 2);
    const auto reviewedModeNamed = [&reviewedModes](const QString &name) {
        const auto it = std::find_if(reviewedModes.cbegin(), reviewedModes.cend(), [&name](const QVariant &value) {
            return value.toMap().value(QStringLiteral("name")).toString() == name;
        });
        return it == reviewedModes.cend() ? QVariantMap{} : it->toMap();
    };
    const QVariantMap reviewedMode = reviewedModeNamed(QStringLiteral("build"));
    QCOMPARE(reviewedMode.value(QStringLiteral("entryShortcut")).toString(), QStringLiteral("Ctrl+K"));
    QCOMPARE(reviewedMode.value(QStringLiteral("timeoutMs")).toInt(), 12500);
    QVERIFY(reviewedMode.value(QStringLiteral("exitAfterAction")).toBool());
    QCOMPARE(reviewedMode.value(QStringLiteral("unknownKeyPolicy")).toString(), QStringLiteral("ignore"));
    QCOMPARE(reviewedMode.value(QStringLiteral("bindings")).toList().size(), 3);
    QCOMPARE(reviewedModeNamed(QStringLiteral("inherited")).value(QStringLiteral("timeoutMs")).toInt(), 1250);
    QCOMPARE(reviewedModeNamed(QStringLiteral("inherited")).value(QStringLiteral("unknownKeyPolicy")).toString(), QStringLiteral("beep"));
    const QVariantList reviewedMappings = plan.value(QStringLiteral("profileKeyboardMappings")).toList();
    const auto mappingFor = [&reviewedMappings](const QString &shortcut) -> QVariantMap {
        for (const QVariant &value : reviewedMappings) {
            const QVariantMap mapping = value.toMap();
            if (mapping.value(QStringLiteral("shortcut")).toString() == shortcut)
                return mapping;
        }
        return {};
    };
    QCOMPARE(mappingFor(QStringLiteral("F1")).value(QStringLiteral("forwardKey")).toString(), QStringLiteral("Ctrl+S"));
    QCOMPARE(mappingFor(QStringLiteral("Ctrl+Alt+E")).value(QStringLiteral("text")).toString(), QStringLiteral("echo build"));
    QCOMPARE(mappingFor(QStringLiteral("Ctrl+X, Ctrl+Y")).value(QStringLiteral("forwardKey")).toString(), QStringLiteral("Ctrl+C, Alt+Y"));
    QCOMPARE(mappingFor(QStringLiteral("Ctrl+Shift+Space")).value(QStringLiteral("actionId")).toString(), QStringLiteral("terminal_ignore"));
    const QStringList omitted = plan.value(QStringLiteral("omittedFields")).toStringList();
    QVERIFY(omitted.contains(QStringLiteral("include (not resolved or evaluated)")));
    QVERIFY(omitted.contains(QStringLiteral("env (values are never imported)")));
    QVERIFY(omitted.contains(QStringLiteral("envinclude (not resolved or evaluated)")));
    QVERIFY(omitted.contains(QStringLiteral("geninclude (not resolved or evaluated)")));
    QVERIFY(std::any_of(omitted.cbegin(), omitted.cend(), [](const QString &field) {
        return field.startsWith(QStringLiteral("map (not imported"));
    }));
    QVERIFY(omitted.contains(QStringLiteral("color256 (unsupported color format or value)")));
    QVERIFY(omitted.contains(QStringLiteral("single_window_padding_width")));
    QVERIFY(omitted.contains(QStringLiteral("working_directory")));
    QVERIFY(std::any_of(omitted.cbegin(), omitted.cend(), [](const QString &field) {
        return field.contains(QStringLiteral("send_text needs plain text"));
    }));
    QVERIFY(!omitted.join(QLatin1Char(' ')).contains(QStringLiteral("never-display-this")));
    QVERIFY(!QFileInfo::exists(marker));

    auto *nameField = page->findChild<QObject *>(QStringLiteral("presetTransferName"));
    auto *command = page->findChild<QObject *>(QStringLiteral("presetImportCommand"));
    auto *appearance = page->findChild<QObject *>(QStringLiteral("presetImportAppearance"));
    auto *keyboardMappings = page->findChild<QObject *>(QStringLiteral("presetTransferKeyboardMappings"));
    auto *kittyModes = page->findChild<QObject *>(QStringLiteral("presetTransferKittyModes"));
    auto *kittyAppearanceReview = page->findChild<QObject *>(QStringLiteral("kittyPresetAppearanceReview"));
    QVERIFY(nameField && command && appearance && keyboardMappings && kittyModes && kittyAppearanceReview);
    QCOMPARE(kittyAppearanceReview->property("visible").toBool(), true);
    QCOMPARE(keyboardMappings->property("visible").toBool(), true);
    QCOMPARE(kittyModes->property("visible").toBool(), true);
    nameField->setProperty("text", QStringLiteral("Imported Kitty Profile"));
    command->setProperty("checked", true);
    appearance->setProperty("checked", true);
    keyboardMappings->setProperty("checked", true);
    kittyModes->setProperty("checked", true);
    const QString oldGlobalPalette = fixture.settings.colorScheme();
    QVERIFY(QMetaObject::invokeMethod(review, "commit"));
    QTRY_VERIFY(fixture.presets.preset(QStringLiteral("Imported Kitty Profile")).has_value());
    const auto imported = fixture.presets.preset(QStringLiteral("Imported Kitty Profile"));
    QVERIFY(imported);
    QCOMPARE(imported->launch.command, QStringList({QStringLiteral("/usr/bin/touch"), marker}));
    QCOMPARE(imported->fontFamily, QStringLiteral("Fira Code"));
    QCOMPARE(imported->fontPointSize, 13.5);
    QCOMPARE(imported->backgroundOpacity, 0.72);
    QCOMPARE(imported->padding, QStringLiteral("4, 8, 12, 8"));
    QCOMPARE(imported->cursorShape, QStringLiteral("underscore"));
    QCOMPARE(imported->scrollbarState, QStringLiteral("visible"));
    QVERIFY(imported->colorScheme.startsWith(QStringLiteral("user:")));
    const QJsonArray savedKeyboardMappings = QJsonDocument::fromJson(fixture.settings.profileKeyboardMappings().toUtf8()).array();
    const int importedMappingCount = std::count_if(savedKeyboardMappings.cbegin(), savedKeyboardMappings.cend(), [](const QJsonValue &value) {
        return value.toObject().value(QStringLiteral("presetName")).toString() == QLatin1String("Imported Kitty Profile");
    });
    QCOMPARE(importedMappingCount, 4);
    const auto importedSequenceMapping = std::find_if(savedKeyboardMappings.cbegin(), savedKeyboardMappings.cend(), [](const QJsonValue &value) {
        const QJsonObject mapping = value.toObject();
        return mapping.value(QStringLiteral("presetName")).toString() == QLatin1String("Imported Kitty Profile")
            && mapping.value(QStringLiteral("shortcut")).toString() == QLatin1String("Ctrl+X, Ctrl+Y");
    });
    QVERIFY(importedSequenceMapping != savedKeyboardMappings.cend());
    QCOMPARE(importedSequenceMapping->toObject().value(QStringLiteral("timeoutMs")).toInt(), 1250);
    const QJsonArray importedModes = QJsonDocument::fromJson(fixture.settings.customKeyboardModes().toUtf8()).array();
    QCOMPARE(importedModes.size(), 2);
    const auto importedModeNamed = [&importedModes](const QString &name) {
        const auto it = std::find_if(importedModes.cbegin(), importedModes.cend(), [&name](const QJsonValue &value) {
            return value.toObject().value(QStringLiteral("name")).toString() == name;
        });
        return it == importedModes.cend() ? QJsonObject{} : it->toObject();
    };
    const QJsonObject importedMode = importedModeNamed(QStringLiteral("Kitty Imported Kitty Profile · build"));
    QCOMPARE(importedMode.value(QStringLiteral("entryShortcut")).toString(), QStringLiteral("Ctrl+K"));
    QCOMPARE(importedMode.value(QStringLiteral("timeoutMs")).toInt(), 12500);
    QCOMPARE(importedMode.value(QStringLiteral("unknownKeyPolicy")).toString(), QStringLiteral("ignore"));
    QCOMPARE(importedMode.value(QStringLiteral("presetNames")).toArray(), QJsonArray{QStringLiteral("Imported Kitty Profile")});
    QCOMPARE(importedModeNamed(QStringLiteral("Kitty Imported Kitty Profile · inherited")).value(QStringLiteral("timeoutMs")).toInt(), 1250);
    QCOMPARE(importedModeNamed(QStringLiteral("Kitty Imported Kitty Profile · inherited")).value(QStringLiteral("unknownKeyPolicy")).toString(), QStringLiteral("beep"));
    const QString savedCustomModes = fixture.settings.customKeyboardModes();
    const QString savedProfileMappings = fixture.settings.profileKeyboardMappings();
    fixture.settings.setCustomKeyboardModes(QStringLiteral("{"));
    QVERIFY(!fixture.presets.importReviewedPreset(fileUrl,
                                                  plan.value(QStringLiteral("revision")).toString(),
                                                  QStringLiteral("Rejected Kitty Profile"),
                                                  true,
                                                  false,
                                                  false,
                                                  false,
                                                  true,
                                                  {},
                                                  true));
    QVERIFY(!fixture.presets.preset(QStringLiteral("Rejected Kitty Profile")).has_value());
    QCOMPARE(fixture.settings.profileKeyboardMappings(), savedProfileMappings);
    fixture.settings.setCustomKeyboardModes(savedCustomModes);
    QCOMPARE(fixture.settings.colorScheme(), oldGlobalPalette);
    QVERIFY(!QFileInfo::exists(marker));
    const QVariantMap savedPalette = fixture.palettes.schemeData(imported->colorScheme);
    QCOMPARE(savedPalette.value(QStringLiteral("foreground")).value<QColor>(), QColor{QStringLiteral("#eeeeee")});
    QCOMPARE(savedPalette.value(QStringLiteral("ansi")).toList().at(255).value<QColor>(), QColor{QStringLiteral("#123456")});
    QVERIFY(kittyAppearanceReview->property("text").toString().contains(QStringLiteral("#eeeeee")));

    const QByteArray portableBytes = fixture.presets.portablePreset(QStringLiteral("Imported Kitty Profile"), true, true, true, true);
    const QJsonObject portableObject = QJsonDocument::fromJson(portableBytes).object();
    QCOMPARE(portableObject.value(QStringLiteral("version")).toInt(), 19);
    QJsonObject portablePalettes = portableObject.value(QStringLiteral("portablePalettes")).toObject();
    QVERIFY(portablePalettes.contains(imported->colorScheme));
    const QJsonObject bundledPalette = portablePalettes.value(imported->colorScheme).toObject();
    QCOMPARE(bundledPalette.value(QStringLiteral("ansi")).toArray().size(), 256);
    QCOMPARE(bundledPalette.value(QStringLiteral("ansi")).toArray().at(255).toString(), QStringLiteral("#123456"));
    const QVariantMap exportReview = fixture.presets.reviewPresetExport(QStringLiteral("Imported Kitty Profile"), true, true, true, true);
    QVERIFY(exportReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(exportReview.value(QStringLiteral("portablePaletteCount")).toInt(), 1);
    QVERIFY(exportReview.value(QStringLiteral("missingPortablePaletteIds")).toStringList().isEmpty());

    QVERIFY(QMetaObject::invokeMethod(review, "openExport", Q_ARG(QString, QStringLiteral("Imported Kitty Profile"))));
    auto *portablePaletteReview = page->findChild<QObject *>(QStringLiteral("portablePresetPaletteReview"));
    QVERIFY(portablePaletteReview);
    QVERIFY(portablePaletteReview->property("visible").toBool());
    QVERIFY(portablePaletteReview->property("text").toString().contains(savedPalette.value(QStringLiteral("name")).toString()));

    const QString portablePaletteId = QStringLiteral("user:") + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".colorscheme");
    portablePalettes.remove(imported->colorScheme);
    portablePalettes.insert(portablePaletteId, bundledPalette);
    QJsonObject portableAppearance = portableObject.value(QStringLiteral("appearance")).toObject();
    portableAppearance.insert(QStringLiteral("colorScheme"), portablePaletteId);
    QJsonObject portableImportObject = portableObject;
    portableImportObject.insert(QStringLiteral("appearance"), portableAppearance);
    portableImportObject.insert(QStringLiteral("portablePalettes"), portablePalettes);
    const QByteArray portableImportBytes = QJsonDocument(portableImportObject).toJson(QJsonDocument::Indented);
    const QVariantMap portableImportReview = fixture.presets.reviewPortablePreset(portableImportBytes);
    QVERIFY(portableImportReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(portableImportReview.value(QStringLiteral("portablePaletteCount")).toInt(), 1);
    QVERIFY(fixture.palettes.saveScheme(portablePaletteId,
                                        QStringLiteral("Existing local palette"),
                                        QColor{QStringLiteral("#121212")},
                                        QColor{QStringLiteral("#010101")},
                                        QColor{QStringLiteral("#333333")},
                                        QColor{QStringLiteral("#444444")},
                                        savedPalette.value(QStringLiteral("ansi")).toList(),
                                        {},
                                        false,
                                        {},
                                        {},
                                        {},
                                        false));
    QVERIFY(fixture.presets.importPortablePreset(portableImportBytes,
                                                 portableImportReview.value(QStringLiteral("revision")).toString(),
                                                 QStringLiteral("Portable Kitty Profile"),
                                                 true,
                                                 true,
                                                 true,
                                                 true));
    const auto portableImported = fixture.presets.preset(QStringLiteral("Portable Kitty Profile"));
    QVERIFY(portableImported);
    QVERIFY(portableImported->colorScheme != portablePaletteId);
    const QString restoredPaletteId = portableImported->colorScheme;
    QCOMPARE(fixture.palettes.schemeData(restoredPaletteId).value(QStringLiteral("ansi")).toList().at(255).value<QColor>(),
             QColor{QStringLiteral("#123456")});
    QCOMPARE(fixture.settings.colorScheme(), oldGlobalPalette);

    const QByteArray syncExpected = fixture.presets.portablePreset(QStringLiteral("Portable Kitty Profile"), true, true, true, true);
    QJsonObject syncObject = QJsonDocument::fromJson(syncExpected).object();
    QJsonObject syncPalettes = syncObject.value(QStringLiteral("portablePalettes")).toObject();
    QJsonObject syncPalette = syncPalettes.value(restoredPaletteId).toObject();
    syncPalette.insert(QStringLiteral("foreground"), QStringLiteral("#fafafa"));
    QJsonArray syncAnsi = syncPalette.value(QStringLiteral("ansi")).toArray();
    QCOMPARE(syncAnsi.size(), 256);
    syncAnsi.replace(255, QJsonValue{QStringLiteral("#abcdef")});
    syncPalette.insert(QStringLiteral("ansi"), syncAnsi);
    syncPalettes.insert(restoredPaletteId, syncPalette);
    syncObject.insert(QStringLiteral("portablePalettes"), syncPalettes);
    QVERIFY(fixture.presets.applySyncedPreset(QStringLiteral("Portable Kitty Profile"),
                                              syncExpected,
                                              QJsonDocument(syncObject).toJson(QJsonDocument::Indented)));
    const QVariantMap syncedPalette = fixture.palettes.schemeData(restoredPaletteId);
    QCOMPARE(syncedPalette.value(QStringLiteral("foreground")).value<QColor>(), QColor{QStringLiteral("#fafafa")});
    QCOMPARE(syncedPalette.value(QStringLiteral("ansi")).toList().at(255).value<QColor>(), QColor{QStringLiteral("#abcdef")});
    QVERIFY(fixture.presets.removePreset(QStringLiteral("Portable Kitty Profile")));
    QVERIFY(fixture.palettes.removeScheme(restoredPaletteId));
    QVERIFY(fixture.palettes.removeScheme(portablePaletteId));

    QFile changed{filePath};
    QVERIFY(changed.open(QIODevice::Append));
    QCOMPARE(changed.write("font_size 14\n"), qint64(13));
    changed.close();
    QVERIFY(!fixture.presets.importReviewedPreset(fileUrl,
                                                  plan.value(QStringLiteral("revision")).toString(),
                                                  QStringLiteral("Stale Kitty Profile"),
                                                  true,
                                                  false,
                                                  false,
                                                  true,
                                                  false,
                                                  imported->colorScheme));
    QVERIFY(!fixture.presets.preset(QStringLiteral("Stale Kitty Profile")));
    QVERIFY(!QFileInfo::exists(marker));
    QVERIFY(fixture.presets.removePreset(QStringLiteral("Imported Kitty Profile")));
    QVERIFY(fixture.palettes.removeScheme(imported->colorScheme));
}

void ApplicationTest::tabbySshProfileImportReview()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *settings = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(settings);
    QVERIFY(QMetaObject::invokeMethod(settings, "open", Q_ARG(QVariant, QVariant(QStringLiteral("presets")))));
    auto *page = window->findChild<QObject *>(QStringLiteral("presetsSettings"));
    QTRY_VERIFY(page);

    QTemporaryDir source;
    QVERIFY(source.isValid());
    const QString marker{source.filePath(QStringLiteral("tabby-proxy-must-not-run"))};
    QString config = QStringLiteral(R"yaml(version: 1
profileDefaults:
  options:
    host: default.example.test
    keepaliveCountMax: 10
    algorithms:
      kex: [curve25519-sha256]
profiles:
  - id: ssh:custom:production
    type: ssh
    name: Production database
    group: Infrastructure/Production
    options:
      host: db.example.test
      port: 2201
      user: deploy
      auth: publicKey
      privateKeys: ["~/.ssh/team key"]
      jumpHost: ssh:custom:jump
      agentForward: true
      x11: true
      keepaliveInterval: 4000
      forwardedPorts:
        - type: Local
          host: 127.0.0.1
          port: 15432
          targetAddress: db.internal
          targetPort: 5432
        - type: Dynamic
          host: 127.0.0.1
          port: 1080
          targetAddress: ""
          targetPort: 0
      algorithms:
        cipher: [chacha20-poly1305@openssh.com]
        hmac: [hmac-sha2-256]
        serverHostKey: [ssh-ed25519]
      password: "never-display-this-secret"
      proxyCommand: "touch %1"
      scripts: ["touch %1"]
      cwd: /srv/private
      reuseSession: true
      socksProxyHost: 127.0.0.1
      socksProxyPort: 1081
      term: xterm-256color
  - id: serial:custom:console
    type: serial
    name: Console
    options: {}
  - id: ssh:custom:defaults
    type: ssh
    name: Inherited SSH profile
  - id: ssh:custom:jump
    type: ssh
    name: Jump relay
    options:
      host: jump.example.test
      port: 2222
      user: relay
      jumpHost: ssh:custom:gateway
      auth: publicKey
      privateKeys: ["~/.ssh/jump key"]
  - id: ssh:custom:gateway
    type: ssh
    name: Jump gateway
    options:
      host: gateway.example.test
)yaml")
                         .arg(marker);
    const QString filePath{source.filePath(QStringLiteral("config.yaml"))};
    QFile file{filePath};
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray bytes{config.toUtf8()};
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();

    auto *review = page->findChild<QObject *>(QStringLiteral("presetTransferReview"));
    QVERIFY(review);
    const QUrl fileUrl{QUrl::fromLocalFile(filePath)};
    QVERIFY(QMetaObject::invokeMethod(review, "openImport", Q_ARG(QUrl, fileUrl), Q_ARG(QString, QString{})));
    auto plan = review->property("review").toMap();
    QVERIFY(!plan.value(QStringLiteral("valid")).toBool());
    QCOMPARE(plan.value(QStringLiteral("sourceFormat")).toString(), QStringLiteral("Tabby"));
    QCOMPARE(plan.value(QStringLiteral("profiles")).toList().size(), 4);
    auto *selector = page->findChild<QObject *>(QStringLiteral("tabbyProfileSelector"));
    QVERIFY(selector);
    selector->setProperty("currentIndex", 0);
    QVERIFY(QMetaObject::invokeMethod(review, "chooseWindowsTerminalProfile"));
    plan = review->property("review").toMap();
    QVERIFY(plan.value(QStringLiteral("valid")).toBool());
    QCOMPARE(plan.value(QStringLiteral("sourceFormat")).toString(), QStringLiteral("Tabby SSH"));
    QCOMPARE(plan.value(QStringLiteral("name")).toString(), QStringLiteral("Production database"));
    const QStringList command = plan.value(QStringLiteral("command")).toStringList();
    QCOMPARE(command.first(), QStringLiteral("ssh"));
    QVERIFY(command.contains(QStringLiteral("-l")));
    QVERIFY(command.contains(QStringLiteral("deploy")));
    QVERIFY(command.contains(QStringLiteral("-p")));
    QVERIFY(command.contains(QStringLiteral("2201")));
    QVERIFY(command.contains(QStringLiteral("~/.ssh/team key")));
    QVERIFY(command.contains(QStringLiteral("-A")));
    QVERIFY(command.contains(QStringLiteral("-X")));
    QVERIFY(command.contains(QStringLiteral("root@gateway.example.test,relay@jump.example.test:2222")));
    QVERIFY(command.contains(QStringLiteral("ServerAliveInterval=4")));
    QVERIFY(command.contains(QStringLiteral("ServerAliveCountMax=10")));
    QVERIFY(command.contains(QStringLiteral("KexAlgorithms=curve25519-sha256")));
    QVERIFY(command.contains(QStringLiteral("Ciphers=chacha20-poly1305@openssh.com")));
    QVERIFY(command.contains(QStringLiteral("MACs=hmac-sha2-256")));
    QVERIFY(command.contains(QStringLiteral("HostKeyAlgorithms=ssh-ed25519")));
    QVERIFY(command.contains(QStringLiteral("127.0.0.1:15432:db.internal:5432")));
    QVERIFY(command.contains(QStringLiteral("127.0.0.1:1080")));
    QCOMPARE(command.constLast(), QStringLiteral("db.example.test"));
    const QStringList omitted = plan.value(QStringLiteral("omittedFields")).toStringList();
    QVERIFY(omitted.contains(QStringLiteral("options.password (credential value is never imported)")));
    QVERIFY(omitted.contains(QStringLiteral("options.proxyCommand (local command is never imported)")));
    QVERIFY(omitted.contains(QStringLiteral("options.scripts (local login scripts are never imported)")));
    QVERIFY(omitted.contains(QStringLiteral("options.reuseSession (Tabby session reuse needs a different connection manager)")));
    QVERIFY(omitted.contains(
        QStringLiteral("options.jumpHost profile-specific authentication, keys, and transport settings (configure the jump host in local SSH config)")));
    QVERIFY(omitted.join(QLatin1Char(' ')).contains(QStringLiteral("options.socksProxyHost")));
    QVERIFY(!omitted.join(QLatin1Char(' ')).contains(QStringLiteral("never-display-this-secret")));
    QVERIFY(!omitted.join(QLatin1Char(' ')).contains(marker));
    QVERIFY(!command.join(QLatin1Char(' ')).contains(marker));
    QVERIFY(!QFileInfo::exists(marker));
    const auto inherited = fixture.presets.reviewTabbyProfile(fileUrl, QStringLiteral("ssh:custom:defaults"));
    QVERIFY(inherited.value(QStringLiteral("valid")).toBool());
    QCOMPARE(inherited.value(QStringLiteral("command")).toStringList().constLast(), QStringLiteral("default.example.test"));
    QVERIFY(inherited.value(QStringLiteral("command")).toStringList().contains(QStringLiteral("KexAlgorithms=curve25519-sha256")));
    QVERIFY(inherited.value(QStringLiteral("command")).toStringList().contains(QStringLiteral("root")));

    auto *nameField = page->findChild<QObject *>(QStringLiteral("presetTransferName"));
    auto *includeCommand = page->findChild<QObject *>(QStringLiteral("presetImportCommand"));
    QVERIFY(nameField && includeCommand);
    nameField->setProperty("text", QStringLiteral("Imported Tabby SSH"));
    includeCommand->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(review, "commit"));
    QTRY_VERIFY(fixture.presets.preset(QStringLiteral("Imported Tabby SSH")).has_value());
    const auto imported = fixture.presets.preset(QStringLiteral("Imported Tabby SSH"));
    QVERIFY(imported);
    QCOMPARE(imported->launch.command, command);
    QVERIFY(!QFileInfo::exists(marker));

    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QByteArray changedBytes = bytes;
    changedBytes.append("# changed after review\n");
    QCOMPARE(file.write(changedBytes), changedBytes.size());
    file.close();
    QVERIFY(!fixture.presets.importReviewedTabbyProfile(fileUrl,
                                                        plan.value(QStringLiteral("revision")).toString(),
                                                        QStringLiteral("ssh:custom:production"),
                                                        QStringLiteral("Stale Tabby"),
                                                        true));
    QVERIFY(!fixture.presets.preset(QStringLiteral("Stale Tabby")));
    const QString duplicatePath{source.filePath(QStringLiteral("duplicate.yaml"))};
    QFile duplicateFile{duplicatePath};
    QVERIFY(duplicateFile.open(QIODevice::WriteOnly));
    const QByteArray duplicateBytes{
        "profiles:\n  - id: ssh:duplicate\n    type: ssh\n    name: Duplicate keys\n    options:\n      host: first.example.test\n      host: "
        "second.example.test\n"};
    QCOMPARE(duplicateFile.write(duplicateBytes), duplicateBytes.size());
    duplicateFile.close();
    const auto duplicateReview = fixture.presets.reviewTabbyProfile(QUrl::fromLocalFile(duplicatePath), QStringLiteral("ssh:duplicate"));
    QVERIFY(!duplicateReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(!QFileInfo::exists(marker));
    QVERIFY(fixture.presets.removePreset(QStringLiteral("Imported Tabby SSH")));
}

void ApplicationTest::termiusCsvHostImportReview()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *settings = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(settings);
    QVERIFY(QMetaObject::invokeMethod(settings, "open", Q_ARG(QVariant, QVariant(QStringLiteral("presets")))));
    auto *page = window->findChild<QObject *>(QStringLiteral("presetsSettings"));
    QTRY_VERIFY(page);

    QTemporaryDir source;
    QVERIFY(source.isValid());
    const QString filePath{source.filePath(QStringLiteral("termius-hosts.csv"))};
    QFile file{filePath};
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray bytes{
        "Groups,Label,Tags,Hostname/IP,Protocol,Port,Username,Password\r\n"
        "Platform/Prod,\"Prod, Database\",\"database,critical\",db.example.test,SSH,2209,deploy,never-display-this-secret\r\n"
        "Network,Router,network,router.example.test,Telnet,23,,\r\n"
        "Devices,Serial,hardware,console.example.test,Serial,0,,\r\n"};
    const QString importedName{QStringLiteral("Imported Termius database")};
    const QString collisionName{QStringLiteral("Existing Termius route collision")};
    const auto cleanup = qScopeGuard([&] {
        Q_UNUSED(WorkflowStore::remove(WorkflowStore::Kind::Hosts, importedName));
        Q_UNUSED(WorkflowStore::remove(WorkflowStore::Kind::Hosts, collisionName));
        Q_UNUSED(fixture.presets.removePreset(importedName));
        Q_UNUSED(fixture.presets.removePreset(collisionName));
    });
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();

    auto *review = page->findChild<QObject *>(QStringLiteral("presetTransferReview"));
    QVERIFY(review);
    const QUrl fileUrl{QUrl::fromLocalFile(filePath)};
    QVERIFY(QMetaObject::invokeMethod(review, "openImport", Q_ARG(QUrl, fileUrl), Q_ARG(QString, QString{})));
    auto plan = review->property("review").toMap();
    QVERIFY(!plan.value(QStringLiteral("valid")).toBool());
    QCOMPARE(plan.value(QStringLiteral("sourceFormat")).toString(), QStringLiteral("Termius"));
    QCOMPARE(plan.value(QStringLiteral("profiles")).toList().size(), 2);
    auto *selector = page->findChild<QObject *>(QStringLiteral("termiusHostSelector"));
    QVERIFY(selector);
    selector->setProperty("currentIndex", 0);
    QVERIFY(QMetaObject::invokeMethod(review, "chooseWindowsTerminalProfile"));
    plan = review->property("review").toMap();
    QVERIFY(plan.value(QStringLiteral("valid")).toBool());
    QCOMPARE(plan.value(QStringLiteral("sourceFormat")).toString(), QStringLiteral("Termius Host"));
    QCOMPARE(plan.value(QStringLiteral("name")).toString(), QStringLiteral("Prod, Database"));
    QCOMPARE(plan.value(QStringLiteral("sourceGroup")).toString(), QStringLiteral("Platform/Prod"));
    const QStringList command = plan.value(QStringLiteral("command")).toStringList();
    QCOMPARE(command,
             QStringList({QStringLiteral("ssh"),
                          QStringLiteral("-l"),
                          QStringLiteral("deploy"),
                          QStringLiteral("-p"),
                          QStringLiteral("2209"),
                          QStringLiteral("db.example.test")}));
    const QStringList omitted = plan.value(QStringLiteral("omittedFields")).toStringList();
    QVERIFY(std::any_of(omitted.cbegin(), omitted.cend(), [](const QString &field) {
        return field.startsWith(QStringLiteral("host tags (not represented by terminal presets;"));
    }));
    QCOMPARE(plan.value(QStringLiteral("hostDestination")).toString(), QStringLiteral("deploy@db.example.test"));
    QCOMPARE(plan.value(QStringLiteral("hostGroup")).toString(), QStringLiteral("Platform/Prod"));
    QCOMPARE(plan.value(QStringLiteral("hostTags")).toStringList(), QStringList({QStringLiteral("database"), QStringLiteral("critical")}));
    QCOMPARE(plan.value(QStringLiteral("hostPort")).toInt(), 2209);
    QVERIFY(omitted.contains(QStringLiteral("password (credential values are never imported)")));
    QVERIFY(!QJsonDocument::fromVariant(plan).toJson().contains("never-display-this-secret"));
    const auto telnet = fixture.presets.reviewTermiusHost(fileUrl, QStringLiteral("row:1"));
    QVERIFY(telnet.value(QStringLiteral("valid")).toBool());
    QCOMPARE(telnet.value(QStringLiteral("command")).toStringList(), QStringList({QStringLiteral("telnet"), QStringLiteral("router.example.test")}));

    auto *nameField = page->findChild<QObject *>(QStringLiteral("presetTransferName"));
    auto *includeCommand = page->findChild<QObject *>(QStringLiteral("presetImportCommand"));
    auto *saveHost = page->findChild<QObject *>(QStringLiteral("saveTermiusHostConnection"));
    QVERIFY(nameField && includeCommand && saveHost);
    nameField->setProperty("text", importedName);
    includeCommand->setProperty("checked", true);
    saveHost->setProperty("checked", true);
    QCOMPARE(saveHost->property("checked").toBool(), true);
    QVERIFY(QMetaObject::invokeMethod(review, "commit"));
    QTRY_VERIFY(fixture.presets.preset(importedName).has_value());
    QVERIFY(fixture.presets.menuFolders().contains(QStringLiteral("Platform/Prod")));
    const auto savedHosts = WorkflowStore::entries(WorkflowStore::Kind::Hosts);
    const auto savedHost = std::find_if(savedHosts.cbegin(), savedHosts.cend(), [&importedName](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == importedName;
    });
    QVERIFY(savedHost != savedHosts.cend());
    QCOMPARE(savedHost->toMap().value(QStringLiteral("value")).toString(), QStringLiteral("deploy@db.example.test"));
    QCOMPARE(savedHost->toMap().value(QStringLiteral("group")).toString(), QStringLiteral("Platform/Prod"));
    QCOMPARE(savedHost->toMap().value(QStringLiteral("tags")).toStringList(), QStringList({QStringLiteral("database"), QStringLiteral("critical")}));
    QCOMPARE(savedHost->toMap().value(QStringLiteral("port")).toInt(), 2209);

    const QByteArray conflictBytes{
        "Groups,Label,Tags,Hostname/IP,Protocol,Port,Username,Password\r\n"
        "Temporary/Transaction,Collision route,safe,db.example.test,SSH,2209,deploy,never-import-this-secret\r\n"};
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(conflictBytes), conflictBytes.size());
    file.close();
    QVERIFY(WorkflowStore::saveHost(collisionName, QStringLiteral("original.example.test"), {}, {}));
    QVERIFY(QMetaObject::invokeMethod(review, "openImport", Q_ARG(QUrl, fileUrl), Q_ARG(QString, QStringLiteral("row:0"))));
    nameField->setProperty("text", collisionName);
    includeCommand->setProperty("checked", true);
    saveHost->setProperty("checked", true);
    bool hostConflict = false;
    QVERIFY(QMetaObject::invokeMethod(review, "hostNameConflict", Q_RETURN_ARG(bool, hostConflict)));
    QVERIFY(hostConflict);
    QVERIFY(QMetaObject::invokeMethod(review, "commit"));
    QVERIFY(!fixture.presets.preset(collisionName));
    const auto hostsAfterConflict = WorkflowStore::entries(WorkflowStore::Kind::Hosts);
    const auto preservedHost = std::find_if(hostsAfterConflict.cbegin(), hostsAfterConflict.cend(), [&collisionName](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == collisionName;
    });
    QVERIFY(preservedHost != hostsAfterConflict.cend());
    QCOMPARE(preservedHost->toMap().value(QStringLiteral("value")).toString(), QStringLiteral("original.example.test"));
    QVERIFY(!fixture.presets.menuFolders().contains(QStringLiteral("Temporary/Transaction")));

    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QByteArray changedBytes = bytes;
    changedBytes.append("# changed after review\r\n");
    QCOMPARE(file.write(changedBytes), changedBytes.size());
    file.close();
    QVERIFY(!fixture.presets.importReviewedTermiusHost(fileUrl,
                                                       plan.value(QStringLiteral("revision")).toString(),
                                                       QStringLiteral("row:0"),
                                                       QStringLiteral("Stale Termius"),
                                                       true));
    QVERIFY(!fixture.presets.preset(QStringLiteral("Stale Termius")));
    const QString malformedPath{source.filePath(QStringLiteral("malformed.csv"))};
    QFile malformed{malformedPath};
    QVERIFY(malformed.open(QIODevice::WriteOnly));
    const QByteArray malformedBytes{"Groups,Label,Hostname/IP\r\nOps,\"unfinished,host.example.test\r\n"};
    QCOMPARE(malformed.write(malformedBytes), malformedBytes.size());
    malformed.close();
    const auto malformedReview = fixture.presets.reviewPresetImport(QUrl::fromLocalFile(malformedPath));
    QVERIFY(!malformedReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(malformedReview.value(QStringLiteral("profiles")).toList().isEmpty());
}

void ApplicationTest::openSshConfigHostImportReview()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *settings = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(settings);
    QVERIFY(QMetaObject::invokeMethod(settings, "open", Q_ARG(QVariant, QVariant(QStringLiteral("presets")))));
    auto *page = window->findChild<QObject *>(QStringLiteral("presetsSettings"));
    QTRY_VERIFY(page);

    QTemporaryDir source;
    QVERIFY(source.isValid());
    const QString marker = source.filePath(QStringLiteral("must-not-run"));
    const QString filePath{source.filePath(QStringLiteral("config"))};
    QDir includedDirectory{source.filePath(QStringLiteral("parts"))};
    QVERIFY(includedDirectory.mkpath(QStringLiteral(".")));
    QFile includedLocal{includedDirectory.filePath(QStringLiteral("01-local.conf"))};
    QVERIFY(includedLocal.open(QIODevice::WriteOnly));
    const QByteArray includedLocalBytes{"LocalForward 13307:db.internal.test:3307\nServerAliveInterval 99\n"};
    QCOMPARE(includedLocal.write(includedLocalBytes), includedLocalBytes.size());
    includedLocal.close();
    QFile includedRemote{includedDirectory.filePath(QStringLiteral("02-remote.conf"))};
    QVERIFY(includedRemote.open(QIODevice::WriteOnly));
    const QByteArray includedRemoteBytes{"RemoteForward 127.0.0.1:19091 localhost:9091\n"};
    QCOMPARE(includedRemote.write(includedRemoteBytes), includedRemoteBytes.size());
    includedRemote.close();
    const QByteArray bytes = QStringLiteral(
                                 "Host *\n"
                                 "  User shared\n"
                                 "  ServerAliveInterval 15\n"
                                 "  UserKnownHostsFile \"~/.ssh/kwing known_hosts\" /etc/ssh/kwing-known_hosts %d/.ssh/%h\n"
                                 "Host gateway\n"
                                 "  HostName jump.internal.test\n"
                                 "  Port 2201\n"
                                 "Host app-db\n"
                                 "  HostName db.internal.test # inline comment\n"
                                 "  User = ignored-user\n"
                                 "  Port 2222\n"
                                 "  IdentityFile \"~/.ssh/database key\"\n"
                                 "  CertificateFile \"~/.ssh/database-cert.pub\"\n"
                                 "  ProxyJump gateway\n"
                                 "  ForwardAgent yes\n"
                                 "  ForwardX11 yes\n"
                                 "  ForwardX11Trusted yes\n"
                                 "  LocalForward 127.0.0.1:13306 db.internal.test:3306\n"
                                 "  LocalForward \"   \"\n"
                                 "  RemoteForward 127.0.0.1:19090 localhost:9090\n"
                                 "  DynamicForward 127.0.0.1:1080\n"
                                 "  ServerAliveInterval 30\n"
                                 "  ServerAliveCountMax 4\n"
                                 "  ConnectTimeout 12\n"
                                 "  PreferredAuthentications publickey,keyboard-interactive\n"
                                 "  HostKeyAlgorithms ssh-ed25519\n"
                                 "  UserKnownHostsFile ~/.ssh/database-specific-known_hosts\n"
                                 "  GlobalKnownHostsFile /etc/ssh/ssh_known_hosts\n"
                                 "  HostKeyAlias database-key\n"
                                 "  StrictHostKeyChecking accept-new\n"
                                 "  Compression yes\n"
                                 "  ProxyCommand touch %1\n"
                                 "  RemoteCommand touch %1\n"
                                 "  Include %2/parts/*.conf\n"
                                 "  Include $HOME/not-expanded.conf\n"
                                 "Match exec \"touch %1\"\n"
                                 "  User match-user\n"
                                 "  Include %2/parts/*.conf\n")
                                 .arg(marker, source.path())
                                 .toUtf8();
    QByteArray configBytes = bytes;
    configBytes.append("Host blocked !blocked\n  User never-imported\n");
    {
        QFile rewrite{filePath};
        QVERIFY(rewrite.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(rewrite.write(configBytes), configBytes.size());
    }
    const QByteArray importedBytes = configBytes;

    auto *review = page->findChild<QObject *>(QStringLiteral("presetTransferReview"));
    QVERIFY(review);
    const QUrl fileUrl{QUrl::fromLocalFile(filePath)};
    QVERIFY(QMetaObject::invokeMethod(review, "openImport", Q_ARG(QUrl, fileUrl), Q_ARG(QString, QString{})));
    auto plan = review->property("review").toMap();
    QVERIFY(!plan.value(QStringLiteral("valid")).toBool());
    QCOMPARE(plan.value(QStringLiteral("sourceFormat")).toString(), QStringLiteral("OpenSSH"));
    QCOMPARE(plan.value(QStringLiteral("profiles")).toList().size(), 2);
    auto *selector = page->findChild<QObject *>(QStringLiteral("openSshHostSelector"));
    QVERIFY(selector);
    selector->setProperty("currentIndex", 1);
    QVERIFY(QMetaObject::invokeMethod(review, "chooseWindowsTerminalProfile"));
    plan = review->property("review").toMap();
    QVERIFY(plan.value(QStringLiteral("valid")).toBool());
    QCOMPARE(plan.value(QStringLiteral("sourceFormat")).toString(), QStringLiteral("OpenSSH"));
    QCOMPARE(plan.value(QStringLiteral("name")).toString(), QStringLiteral("app-db"));
    const QStringList command = plan.value(QStringLiteral("command")).toStringList();
    QCOMPARE(command.first(), QStringLiteral("ssh"));
    QCOMPARE(command.at(1), QStringLiteral("-F"));
    QCOMPARE(command.at(2), QProcess::nullDevice());
    QVERIFY(command.contains(QStringLiteral("-l")));
    QVERIFY(command.contains(QStringLiteral("shared")));
    QVERIFY(command.contains(QStringLiteral("-p")));
    QVERIFY(command.contains(QStringLiteral("2222")));
    QVERIFY(command.contains(QStringLiteral("~/.ssh/database key")));
    QVERIFY(command.contains(QStringLiteral("CertificateFile=~/.ssh/database-cert.pub")));
    QVERIFY(command.contains(QStringLiteral("shared@jump.internal.test:2201")));
    QVERIFY(command.contains(QStringLiteral("-A")));
    QVERIFY(command.contains(QStringLiteral("-Y")));
    QVERIFY(command.contains(QStringLiteral("-L")));
    QVERIFY(command.contains(QStringLiteral("127.0.0.1:13306:db.internal.test:3306")));
    QVERIFY(command.contains(QStringLiteral("13307:db.internal.test:3307")));
    const auto routeDetails = plan.value(QStringLiteral("routeDetails")).toList();
    QVERIFY(routeDetails.size() >= 10);
    const auto routeDetail = [&routeDetails](const QString &name) {
        const auto it = std::find_if(routeDetails.cbegin(), routeDetails.cend(), [&name](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("name")).toString() == name;
        });
        return it == routeDetails.cend() ? QVariantMap{} : it->toMap();
    };
    const auto destinationDetail = routeDetail(QStringLiteral("Destination"));
    QCOMPARE(destinationDetail.value(QStringLiteral("value")).toString(), QStringLiteral("db.internal.test"));
    QVERIFY(destinationDetail.value(QStringLiteral("source")).toString().endsWith(QStringLiteral("config:9")));
    const auto userDetail = routeDetail(QStringLiteral("SSH user"));
    QCOMPARE(userDetail.value(QStringLiteral("value")).toString(), QStringLiteral("shared"));
    QVERIFY(userDetail.value(QStringLiteral("source")).toString().endsWith(QStringLiteral("config:2")));
    QVERIFY(routeDetail(QStringLiteral("Jump route")).value(QStringLiteral("value")).toString()
        .contains(QStringLiteral("shared@jump.internal.test:2201")));
    const auto includedForwardDetail = std::find_if(routeDetails.cbegin(), routeDetails.cend(), [](const QVariant &entry) {
        const auto detail = entry.toMap();
        return detail.value(QStringLiteral("name")).toString() == QStringLiteral("Local forward")
            && detail.value(QStringLiteral("value")).toString() == QStringLiteral("13307:db.internal.test:3307");
    });
    QVERIFY(includedForwardDetail != routeDetails.cend());
    QVERIFY(includedForwardDetail->toMap().value(QStringLiteral("source")).toString().endsWith(QStringLiteral("/parts/01-local.conf:1")));
    const auto proxyDetail = routeDetail(QStringLiteral("ProxyCommand"));
    QCOMPARE(proxyDetail.value(QStringLiteral("value")).toString(), QStringLiteral("Configured; not run or imported"));
    QVERIFY(proxyDetail.value(QStringLiteral("source")).toString().endsWith(QStringLiteral("config:32")));
    const auto hostKeyAliasDetail = routeDetail(QStringLiteral("Host key alias"));
    QCOMPARE(hostKeyAliasDetail.value(QStringLiteral("value")).toString(), QStringLiteral("database-key"));
    QVERIFY(hostKeyAliasDetail.value(QStringLiteral("source")).toString().endsWith(QStringLiteral("config:29")));
    const auto userKnownHostDetails = [&routeDetails]() {
        QVariantList result;
        for (const auto &entry : routeDetails) {
            if (entry.toMap().value(QStringLiteral("trustSetting")).toString() == QStringLiteral("userknownhostsfile"))
                result.append(entry);
        }
        return result;
    }();
    QCOMPARE(userKnownHostDetails.size(), 3);
    QVERIFY(userKnownHostDetails.at(0).toMap().value(QStringLiteral("source")).toString().endsWith(QStringLiteral("config:4")));
    QCOMPARE(userKnownHostDetails.at(0).toMap().value(QStringLiteral("reviewPath")).toString(),
             QDir::home().filePath(QStringLiteral(".ssh/kwing known_hosts")));
    QCOMPARE(userKnownHostDetails.at(1).toMap().value(QStringLiteral("reviewPath")).toString(),
             QStringLiteral("/etc/ssh/kwing-known_hosts"));
    QCOMPARE(userKnownHostDetails.at(2).toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("Configured value omitted from preview"));
    QVERIFY(userKnownHostDetails.at(2).toMap().value(QStringLiteral("reviewPath")).toString().isEmpty());
    QVERIFY(plan.value(QStringLiteral("omittedFields")).toStringList().contains(
        QStringLiteral("options.hostkeyalias (not imported or executed)")));
    QVERIFY(plan.value(QStringLiteral("routeLimitations")).toStringList().join(QLatin1Char(' ')).contains(QStringLiteral("System-wide config")));
    for (const auto &detail : routeDetails)
        QVERIFY(!detail.toMap().value(QStringLiteral("value")).toString().contains(QStringLiteral("touch")));
    const auto directRoute = fixture.presets.inspectOpenSshAliasFrom(fileUrl, QStringLiteral("app-db"));
    QVERIFY(directRoute.value(QStringLiteral("valid")).toBool());
    QCOMPARE(directRoute.value(QStringLiteral("routeDetails")).toList(), routeDetails);
    QCOMPARE(directRoute.value(QStringLiteral("hostKeyAlias")).toString(), QStringLiteral("database-key"));
    QVERIFY(directRoute.value(QStringLiteral("userKnownHostsConfigured")).toBool());
    QCOMPARE(directRoute.value(QStringLiteral("port")).toInt(), 2222);
    QVERIFY(directRoute.value(QStringLiteral("portResolved")).toBool());
    QVERIFY(!fixture.presets.inspectOpenSshAliasFrom(fileUrl, QStringLiteral("-oProxyCommand=touch"))
                 .value(QStringLiteral("valid")).toBool());
    auto *routePanel = page->findChild<QObject *>(QStringLiteral("openSshRouteDetails"));
    QVERIFY(routePanel);
    QVERIFY(routePanel->property("visible").toBool());
    QVERIFY(page->findChild<QObject *>(QStringLiteral("openSshRouteLimitations")));
    QVERIFY(command.contains(QStringLiteral("-R")));
    QVERIFY(command.contains(QStringLiteral("127.0.0.1:19090:localhost:9090")));
    QVERIFY(command.contains(QStringLiteral("127.0.0.1:19091:localhost:9091")));
    QVERIFY(command.contains(QStringLiteral("-D")));
    QVERIFY(command.contains(QStringLiteral("127.0.0.1:1080")));
    QVERIFY(command.contains(QStringLiteral("ServerAliveInterval=15")));
    QVERIFY(command.contains(QStringLiteral("ServerAliveCountMax=4")));
    QVERIFY(command.contains(QStringLiteral("ConnectTimeout=12")));
    QVERIFY(command.contains(QStringLiteral("PreferredAuthentications=publickey,keyboard-interactive")));
    QVERIFY(command.contains(QStringLiteral("HostKeyAlgorithms=ssh-ed25519")));
    QVERIFY(command.contains(QStringLiteral("StrictHostKeyChecking=accept-new")));
    QVERIFY(command.contains(QStringLiteral("-C")));
    QCOMPARE(command.constLast(), QStringLiteral("db.internal.test"));
    const QStringList omitted = plan.value(QStringLiteral("omittedFields")).toStringList();
    QVERIFY(omitted.contains(QStringLiteral("Include paths with dynamic tokens or excessive globs are not expanded")));
    QVERIFY(omitted.contains(QStringLiteral("Include directives inside Match blocks are not evaluated")));
    QVERIFY(omitted.contains(QStringLiteral("Match conditions (including exec) are not evaluated")));
    QVERIFY(omitted.contains(QStringLiteral("options.proxycommand (not imported or executed)")));
    QVERIFY(omitted.contains(QStringLiteral("options.remotecommand (not imported or executed)")));
    QVERIFY(omitted.contains(QStringLiteral("options.localforward (unsupported forwarding form)")));
    QVERIFY(!command.join(QLatin1Char(' ')).contains(marker));
    QVERIFY(!omitted.join(QLatin1Char(' ')).contains(marker));
    QVERIFY(!QFileInfo::exists(marker));

    auto *nameField = page->findChild<QObject *>(QStringLiteral("presetTransferName"));
    auto *includeCommand = page->findChild<QObject *>(QStringLiteral("presetImportCommand"));
    QVERIFY(nameField && includeCommand);
    nameField->setProperty("text", QStringLiteral("Imported OpenSSH database"));
    includeCommand->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(review, "commit"));
    QTRY_VERIFY(fixture.presets.preset(QStringLiteral("Imported OpenSSH database")).has_value());
    QCOMPARE(fixture.presets.preset(QStringLiteral("Imported OpenSSH database"))->launch.command, command);
    QVERIFY(!QFileInfo::exists(marker));

    QFile includedChange{includedDirectory.filePath(QStringLiteral("01-local.conf"))};
    QVERIFY(includedChange.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray changedIncludedBytes{"LocalForward 13309:db.internal.test:3309\n"};
    QCOMPARE(includedChange.write(changedIncludedBytes), changedIncludedBytes.size());
    includedChange.close();
    QVERIFY(!fixture.presets.importReviewedOpenSshHost(fileUrl,
                                                       plan.value(QStringLiteral("revision")).toString(),
                                                       QStringLiteral("app-db"),
                                                       QStringLiteral("Stale Included OpenSSH host"),
                                                       true));
    QVERIFY(!fixture.presets.preset(QStringLiteral("Stale Included OpenSSH host")));

    QFile file{filePath};
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QByteArray changedBytes = importedBytes;
    changedBytes.append("# changed after review\n");
    QCOMPARE(file.write(changedBytes), changedBytes.size());
    file.close();
    QVERIFY(!fixture.presets.importReviewedOpenSshHost(fileUrl,
                                                       plan.value(QStringLiteral("revision")).toString(),
                                                       QStringLiteral("app-db"),
                                                       QStringLiteral("Stale OpenSSH host"),
                                                       true));
    QVERIFY(!fixture.presets.preset(QStringLiteral("Stale OpenSSH host")));
    QVERIFY(fixture.presets.removePreset(QStringLiteral("Imported OpenSSH database")));
}

void ApplicationTest::windowsTerminalPresetImportReview()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *settings = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(settings);
    QVERIFY(QMetaObject::invokeMethod(settings, "open", Q_ARG(QVariant, QVariant(QStringLiteral("presets")))));
    auto *page = window->findChild<QObject *>(QStringLiteral("presetsSettings"));
    QTRY_VERIFY(page);

    QTemporaryDir source;
    QVERIFY(source.isValid());
    const auto marker = source.filePath(QStringLiteral("must-not-run"));
    QImage profileImage{2, 2, QImage::Format_ARGB32};
    profileImage.fill(QColor{QStringLiteral("#356a91")});
    const auto backgroundImagePath = source.filePath(QStringLiteral("background.png"));
    QVERIFY(profileImage.save(backgroundImagePath));
    const auto unfocusedBackgroundImagePath = source.filePath(QStringLiteral("unfocused-background.png"));
    profileImage.fill(QColor{QStringLiteral("#8b4d35")});
    QVERIFY(profileImage.save(unfocusedBackgroundImagePath));
    QJsonObject palette{{QStringLiteral("name"), QStringLiteral("Review Palette")},
                        {QStringLiteral("foreground"), QStringLiteral("#eeeeee")},
                        {QStringLiteral("background"), QStringLiteral("#111111")},
                        {QStringLiteral("selectionBackground"), QStringLiteral("#404040")},
                        {QStringLiteral("cursorColor"), QStringLiteral("#ffffff")}};
    const QStringList paletteColors{QStringLiteral("#000000"),
                                    QStringLiteral("#800000"),
                                    QStringLiteral("#008000"),
                                    QStringLiteral("#808000"),
                                    QStringLiteral("#000080"),
                                    QStringLiteral("#800080"),
                                    QStringLiteral("#008080"),
                                    QStringLiteral("#c0c0c0"),
                                    QStringLiteral("#808080"),
                                    QStringLiteral("#ff0000"),
                                    QStringLiteral("#00ff00"),
                                    QStringLiteral("#ffff00"),
                                    QStringLiteral("#0000ff"),
                                    QStringLiteral("#ff00ff"),
                                    QStringLiteral("#00ffff"),
                                    QStringLiteral("#ffffff")};
    const QStringList paletteKeys{QStringLiteral("black"),
                                  QStringLiteral("red"),
                                  QStringLiteral("green"),
                                  QStringLiteral("yellow"),
                                  QStringLiteral("blue"),
                                  QStringLiteral("purple"),
                                  QStringLiteral("cyan"),
                                  QStringLiteral("white"),
                                  QStringLiteral("brightBlack"),
                                  QStringLiteral("brightRed"),
                                  QStringLiteral("brightGreen"),
                                  QStringLiteral("brightYellow"),
                                  QStringLiteral("brightBlue"),
                                  QStringLiteral("brightPurple"),
                                  QStringLiteral("brightCyan"),
                                  QStringLiteral("brightWhite")};
    for (qsizetype index = 0; index < paletteKeys.size(); ++index)
        palette.insert(paletteKeys.at(index), paletteColors.at(index));
    const QJsonObject profile{
        {QStringLiteral("guid"), QStringLiteral("{22222222-2222-2222-2222-222222222222}")},
        {QStringLiteral("name"), QStringLiteral("Windows Review")},
        {QStringLiteral("font"), QJsonObject{{QStringLiteral("face"), QStringLiteral("Cascadia Mono")}, {QStringLiteral("size"), 15},
                                             {QStringLiteral("weight"), QStringLiteral("semi-bold")},
                                             {QStringLiteral("features"), QJsonObject{{QStringLiteral("liga"), 0}, {QStringLiteral("ss01"), 1}}},
                                             {QStringLiteral("axes"), QJsonObject{{QStringLiteral("wght"), 650}, {QStringLiteral("wdth"), 95}}}}},
        {QStringLiteral("opacity"), 78},
        {QStringLiteral("useAcrylic"), true},
        {QStringLiteral("experimental"), QJsonObject{{QStringLiteral("retroTerminalEffect"), true}}},
        {QStringLiteral("backgroundImage"), QStringLiteral("background.png")},
        {QStringLiteral("backgroundImageOpacity"), 0.35},
        {QStringLiteral("backgroundImageAlignment"), QStringLiteral("bottomRight")},
        {QStringLiteral("backgroundImageStretchMode"), QStringLiteral("uniformToFill")},
        {QStringLiteral("padding"), QStringLiteral("1, 2, 3, 4")},
        {QStringLiteral("scrollbarState"), QStringLiteral("hidden")},
        {QStringLiteral("intenseTextStyle"), QStringLiteral("all")},
        {QStringLiteral("cursorShape"), QStringLiteral("vintage")},
        {QStringLiteral("cursorHeight"), 73},
        {QStringLiteral("tabColor"), QStringLiteral("#1a2b3c")},
        {QStringLiteral("tabTitle"), QStringLiteral("Reviewed shell title")},
        {QStringLiteral("suppressApplicationTitle"), true},
        {QStringLiteral("hidden"), true},
        {QStringLiteral("icon"), QStringLiteral("🧭")},
        {QStringLiteral("colorScheme"),
         QJsonObject{{QStringLiteral("light"), QStringLiteral("Review Palette")}, {QStringLiteral("dark"), QStringLiteral("Review Palette")}}},
        {QStringLiteral("foreground"), QStringLiteral("#112233")},
        {QStringLiteral("background"), QStringLiteral("#223344")},
        {QStringLiteral("selectionBackground"), QStringLiteral("#334455")},
        {QStringLiteral("cursorColor"), QStringLiteral("#445566")},
        {QStringLiteral("unfocusedAppearance"),
         QJsonObject{{QStringLiteral("foreground"), QStringLiteral("#aabbcc")}, {QStringLiteral("background"), QStringLiteral("#0a0b0c")},
                     {QStringLiteral("opacity"), 50},
                     {QStringLiteral("useAcrylic"), false},
                     {QStringLiteral("experimental"), QJsonObject{{QStringLiteral("retroTerminalEffect"), false}}},
                     {QStringLiteral("backgroundImage"), QStringLiteral("unfocused-background.png")},
                     {QStringLiteral("backgroundImageOpacity"), 0.65},
                     {QStringLiteral("backgroundImageAlignment"), QStringLiteral("topLeft")},
                     {QStringLiteral("backgroundImageStretchMode"), QStringLiteral("fill")},
                     {QStringLiteral("cursorShape"), QStringLiteral("emptyBox")},
                     {QStringLiteral("cursorHeight"), 42}}},
        {QStringLiteral("commandline"), QStringLiteral("/bin/sh -c \"touch %1\"").arg(marker)}};
    const QJsonObject builtInProfile{{QStringLiteral("guid"), QStringLiteral("{33333333-3333-3333-3333-333333333333}")},
                                     {QStringLiteral("name"), QStringLiteral("Windows Built-in")},
                                     {QStringLiteral("icon"), QStringLiteral("icons/shell.png")},
                                     {QStringLiteral("colorScheme"), QStringLiteral("Campbell Powershell")}};
    const QJsonObject builtInPairProfile{
        {QStringLiteral("guid"), QStringLiteral("{44444444-4444-4444-4444-444444444444}")},
        {QStringLiteral("name"), QStringLiteral("Windows Built-in Pair")},
        {QStringLiteral("colorScheme"),
         QJsonObject{{QStringLiteral("light"), QStringLiteral("Campbell Powershell")}, {QStringLiteral("dark"), QStringLiteral("One Half Dark")}}}};
    const QJsonObject defaultOverrideProfile{{QStringLiteral("guid"), QStringLiteral("{55555555-5555-5555-5555-555555555555}")},
                                             {QStringLiteral("name"), QStringLiteral("Windows Default Override")},
                                             {QStringLiteral("foreground"), QStringLiteral("#010203")}};
    const QJsonObject defaultProfile{{QStringLiteral("guid"), QStringLiteral("{66666666-6666-6666-6666-666666666666}")},
                                     {QStringLiteral("name"), QStringLiteral("Windows Terminal Default")}};
    const QJsonObject root{
        {QStringLiteral("tabWidthMode"), QStringLiteral("titleLength")},
        {QStringLiteral("newTabPosition"), QStringLiteral("afterLastTab")},
        {QStringLiteral("showTabsInTitlebar"), false},
        {QStringLiteral("showTabsFullscreen"), true},
        {QStringLiteral("showTerminalTitleInTitlebar"), false},
        {QStringLiteral("useAcrylicInTabRow"), true},
        {QStringLiteral("alwaysShowTabs"), false},
        {QStringLiteral("confirmCloseAllTabs"), false},
        {QStringLiteral("alwaysOnTop"), true},
        {QStringLiteral("profiles"),
         QJsonObject{{QStringLiteral("defaults"), QJsonObject{{QStringLiteral("experimental"),
                                           QJsonObject{{QStringLiteral("retroTerminalEffect"), true}}},
                                          {QStringLiteral("unfocusedAppearance"),
                                           QJsonObject{{QStringLiteral("experimental"),
                                                        QJsonObject{{QStringLiteral("retroTerminalEffect"), true}}}}}}},
                     {QStringLiteral("list"), QJsonArray{profile, builtInProfile, builtInPairProfile, defaultOverrideProfile, defaultProfile}}}},
        {QStringLiteral("experimental"), QJsonObject{{QStringLiteral("useBackgroundImageForWindow"), true},
                                                      {QStringLiteral("unmappedWindowEffect"), true}}},
        {QStringLiteral("schemes"), QJsonArray{palette}}};
    const auto filePath = source.filePath(QStringLiteral("settings.json"));
    QFile file{filePath};
    QVERIFY(file.open(QIODevice::WriteOnly));
    const auto bytes = QJsonDocument(root).toJson();
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();

    auto *review = page->findChild<QObject *>(QStringLiteral("presetTransferReview"));
    QVERIFY(review);
    const auto fileUrl = QUrl::fromLocalFile(filePath);
    QVERIFY(QMetaObject::invokeMethod(review, "openImport", Q_ARG(QUrl, fileUrl), Q_ARG(QString, QString{})));
    auto *selector = page->findChild<QObject *>(QStringLiteral("windowsTerminalProfileSelector"));
    QVERIFY(selector);
    QCOMPARE(selector->property("profileList").toList().size(), 5);
    selector->setProperty("currentIndex", 0);
    QVERIFY(QMetaObject::invokeMethod(review, "chooseWindowsTerminalProfile"));
    QVERIFY(review->property("review").toMap().value(QStringLiteral("valid")).toBool());
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("sourceFormat")).toString(), QStringLiteral("Windows Terminal"));
    QVERIFY(review->property("review").toMap().value(QStringLiteral("unfocusedBackgroundImageOverride")).toBool());
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("unfocusedBackgroundImageSource")).toString(), unfocusedBackgroundImagePath);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("intenseTextStyle")).toString(), QStringLiteral("all"));
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("cursorShape")).toString(), QStringLiteral("vintage"));
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("cursorHeight")).toInt(), 73);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("unfocusedCursorShape")).toString(), QStringLiteral("emptyBox"));
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("unfocusedCursorHeight")).toInt(), 42);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("tabColor")).toString(), QStringLiteral("#1a2b3c"));
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("tabTitle")).toString(), QStringLiteral("Reviewed shell title"));
    QVERIFY(review->property("review").toMap().value(QStringLiteral("suppressApplicationTitle")).toBool());
    QVERIFY(review->property("review").toMap().value(QStringLiteral("hidden")).toBool());
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("icon")).toString(), QStringLiteral("🧭"));
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("useAcrylic")).toInt(), 1);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("unfocusedUseAcrylic")).toInt(), 0);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("retroTerminalEffect")).toInt(), 1);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("unfocusedRetroTerminalEffect")).toInt(), 0);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("profileBackgroundImageAcrossWindow")).toInt(), 1);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("tabWidthMode")).toInt(), 1);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("newTabPosition")).toInt(), 1);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("showTabsInTitlebar")).toInt(), 0);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("showTabsFullscreen")).toInt(), 1);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("showTerminalTitleInTitlebar")).toInt(), 0);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("useAcrylicInTabRow")).toInt(), 1);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("alwaysShowTabs")).toInt(), 0);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("confirmCloseAllTabs")).toInt(), 0);
    QCOMPARE(review->property("review").toMap().value(QStringLiteral("alwaysOnTop")).toInt(), 1);
    QVERIFY(review->property("review").toMap().value(QStringLiteral("omittedFields")).toStringList()
                .contains(QStringLiteral("experimental.unmappedWindowEffect")));
    const auto imageIconReview = fixture.presets.reviewWindowsTerminalProfile(
        fileUrl, QStringLiteral("{33333333-3333-3333-3333-333333333333}"));
    QCOMPARE(imageIconReview.value(QStringLiteral("icon")).toString(), source.filePath(QStringLiteral("icons/shell.png")));
    QVERIFY(imageIconReview.value(QStringLiteral("iconIsImage")).toBool());
    QVERIFY(!review->property("review").toMap().value(QStringLiteral("omittedFields")).toStringList().contains(QStringLiteral("unfocusedAppearance.backgroundImage")));
    const auto reviewPalettes = review->property("review").toMap().value(QStringLiteral("windowsTerminalPalettes")).toMap();
    QVERIFY(reviewPalettes.contains(QStringLiteral("light")));
    QVERIFY(reviewPalettes.contains(QStringLiteral("dark")));
    auto *nameField = page->findChild<QObject *>(QStringLiteral("presetTransferName"));
    QVERIFY(nameField);
    nameField->setProperty("text", QStringLiteral("Reviewed Windows Preset"));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetMenuFolder")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetNewMenuFolderPath")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetCreateMenuFolder")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetMenuFolderSettingsPath")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetRemoveMenuFolder")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetMenuMoveUp")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetMenuMoveDown")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetMenuSeparatorBefore")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetMenuFolderIcon")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetMenuFolderAllowEmpty")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetMenuFolderInline")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("presetMenuIcon")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("windowsTerminalMenuImportButton")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("windowsTerminalMenuClearButton")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("windowsTerminalMenuImportConfirm")));
    auto *appearance = page->findChild<QObject *>(QStringLiteral("presetImportAppearance"));
    QVERIFY(appearance);
    auto *windowImageSetting = page->findChild<QObject *>(QStringLiteral("presetImportWindowImageAcrossPanes"));
    QVERIFY(windowImageSetting && windowImageSetting->property("visible").toBool());
    QVERIFY(!windowImageSetting->property("checked").toBool());
    auto *tabWidthModeSetting = page->findChild<QObject *>(QStringLiteral("presetImportTabWidthMode"));
    QVERIFY(tabWidthModeSetting && tabWidthModeSetting->property("visible").toBool());
    QVERIFY(!tabWidthModeSetting->property("checked").toBool());
    auto *newTabPositionSetting = page->findChild<QObject *>(QStringLiteral("presetImportNewTabPosition"));
    QVERIFY(newTabPositionSetting && newTabPositionSetting->property("visible").toBool());
    QVERIFY(!newTabPositionSetting->property("checked").toBool());
    auto *showTabsFullscreenSetting = page->findChild<QObject *>(QStringLiteral("presetImportShowTabsFullscreen"));
    QVERIFY(showTabsFullscreenSetting && showTabsFullscreenSetting->property("visible").toBool());
    QVERIFY(!showTabsFullscreenSetting->property("checked").toBool());
    auto *showTerminalTitleInTitlebarSetting = page->findChild<QObject *>(QStringLiteral("presetImportShowTerminalTitleInTitlebar"));
    QVERIFY(showTerminalTitleInTitlebarSetting && showTerminalTitleInTitlebarSetting->property("visible").toBool());
    QVERIFY(!showTerminalTitleInTitlebarSetting->property("checked").toBool());
    auto *useAcrylicInTabRowSetting = page->findChild<QObject *>(QStringLiteral("presetImportUseAcrylicInTabRow"));
    QVERIFY(useAcrylicInTabRowSetting && useAcrylicInTabRowSetting->property("visible").toBool());
    QVERIFY(!useAcrylicInTabRowSetting->property("checked").toBool());
    auto *alwaysShowTabsSetting = page->findChild<QObject *>(QStringLiteral("presetImportAlwaysShowTabs"));
    QVERIFY(alwaysShowTabsSetting && alwaysShowTabsSetting->property("visible").toBool());
    QVERIFY(!alwaysShowTabsSetting->property("checked").toBool());
    auto *titlebarIntegrationReview = page->findChild<QObject *>(QStringLiteral("presetImportShowTabsInTitlebarUnsupported"));
    QVERIFY(titlebarIntegrationReview && titlebarIntegrationReview->property("visible").toBool());
    auto *confirmCloseAllTabsSetting = page->findChild<QObject *>(QStringLiteral("presetImportConfirmCloseAllTabs"));
    QVERIFY(confirmCloseAllTabsSetting && confirmCloseAllTabsSetting->property("visible").toBool());
    QVERIFY(!confirmCloseAllTabsSetting->property("checked").toBool());
    auto *alwaysOnTopSetting = page->findChild<QObject *>(QStringLiteral("presetImportAlwaysOnTop"));
    QVERIFY(alwaysOnTopSetting && alwaysOnTopSetting->property("visible").toBool());
    QVERIFY(!alwaysOnTopSetting->property("checked").toBool());
    const auto originalPalette = fixture.settings.colorScheme();
    appearance->setProperty("checked", true);
    windowImageSetting->setProperty("checked", true);
    tabWidthModeSetting->setProperty("checked", true);
    newTabPositionSetting->setProperty("checked", true);
    showTabsFullscreenSetting->setProperty("checked", true);
    showTerminalTitleInTitlebarSetting->setProperty("checked", true);
    useAcrylicInTabRowSetting->setProperty("checked", true);
    alwaysShowTabsSetting->setProperty("checked", true);
    confirmCloseAllTabsSetting->setProperty("checked", true);
    alwaysOnTopSetting->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(review, "commit"));
    QTRY_VERIFY(fixture.presets.preset(QStringLiteral("Reviewed Windows Preset")));
    QVERIFY(fixture.settings.profileBackgroundImageAcrossWindow());
    QCOMPARE(fixture.settings.tabWidthMode(), TerminalSettings::TitleLength);
    QCOMPARE(fixture.settings.newTabPosition(), TerminalSettings::AtEnd);
    QVERIFY(fixture.settings.showTabsFullscreen());
    QVERIFY(!fixture.settings.showTerminalTitleInTitlebar());
    QVERIFY(fixture.settings.useAcrylicInTabRow());
    QVERIFY(fixture.settings.autoHideTabBar());
    QVERIFY(!fixture.settings.confirmCloseAllTabs());
    QVERIFY(fixture.settings.alwaysOnTop());
    const auto imported = fixture.presets.preset(QStringLiteral("Reviewed Windows Preset"));
    QVERIFY(imported->launch.command.isEmpty());
    QVERIFY(imported->colorScheme.isEmpty());
    QVERIFY(imported->lightColorScheme.startsWith(QStringLiteral("user:")));
    QVERIFY(imported->darkColorScheme.startsWith(QStringLiteral("user:")));
    const auto importedLight = fixture.palettes.schemeData(imported->lightColorScheme);
    const auto importedDark = fixture.palettes.schemeData(imported->darkColorScheme);
    QCOMPARE(importedLight.value(QStringLiteral("foreground")).value<QColor>(), QColor{QStringLiteral("#112233")});
    QCOMPARE(importedDark.value(QStringLiteral("background")).value<QColor>(), QColor{QStringLiteral("#223344")});
    QCOMPARE(importedLight.value(QStringLiteral("selectionBackground")).value<QColor>(), QColor{QStringLiteral("#334455")});
    QCOMPARE(importedDark.value(QStringLiteral("cursor")).value<QColor>(), QColor{QStringLiteral("#445566")});
    QCOMPARE(imported->fontWeight, 600);
    QCOMPARE(imported->fontFeatures.value(QStringLiteral("ss01")).toDouble(), 1.0);
    QCOMPARE(imported->fontAxes.value(QStringLiteral("wght")).toDouble(), 650.0);
    QCOMPARE(imported->backgroundOpacity, 0.78);
    QCOMPARE(imported->unfocusedBackgroundOpacity, 0.5);
    QCOMPARE(imported->backgroundImage.source, backgroundImagePath);
    QCOMPARE(imported->backgroundImage.opacity, 0.35);
    QCOMPARE(imported->backgroundImage.alignment, QStringLiteral("bottomRight"));
    QCOMPARE(imported->backgroundImage.stretchMode, QStringLiteral("uniformToFill"));
    QVERIFY(imported->unfocusedBackgroundImageOverride);
    QCOMPARE(imported->unfocusedBackgroundImage.source, unfocusedBackgroundImagePath);
    QCOMPARE(imported->unfocusedBackgroundImage.opacity, 0.65);
    QCOMPARE(imported->unfocusedBackgroundImage.alignment, QStringLiteral("topLeft"));
    QCOMPARE(imported->unfocusedBackgroundImage.stretchMode, QStringLiteral("fill"));
    QCOMPARE(imported->intenseTextStyle, QStringLiteral("all"));
    QCOMPARE(imported->cursorShape, QStringLiteral("vintage"));
    QCOMPARE(imported->cursorHeight, 73);
    QCOMPARE(imported->unfocusedCursorShape, QStringLiteral("emptyBox"));
    QCOMPARE(imported->unfocusedCursorHeight, 42);
    QCOMPARE(imported->tabColor, QStringLiteral("#1a2b3c"));
    QCOMPARE(imported->tabTitle, QStringLiteral("Reviewed shell title"));
    QVERIFY(imported->suppressApplicationTitle);
    QVERIFY(imported->hidden);
    QCOMPARE(imported->icon, QStringLiteral("🧭"));
    QCOMPARE(imported->useAcrylic, 1);
    QCOMPARE(imported->unfocusedUseAcrylic, 0);
    QCOMPARE(imported->retroTerminalEffect, 1);
    QCOMPARE(imported->unfocusedRetroTerminalEffect, 0);
    const auto visiblePresetEntries = fixture.presets.visibleEntries();
    QVERIFY(std::none_of(visiblePresetEntries.cbegin(), visiblePresetEntries.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == QLatin1String("Reviewed Windows Preset");
    }));
    QTRY_VERIFY(!window->findChild<QObject *>(QStringLiteral("launchPreset_Reviewed Windows Preset")));
    auto *fontWeight = page->findChild<QObject *>(QStringLiteral("presetFontWeight"));
    QVERIFY(fontWeight);
    QCOMPARE(fontWeight->property("value").toInt(), 600);
    auto *intenseTextStyle = page->findChild<QObject *>(QStringLiteral("presetIntenseTextStyle"));
    QVERIFY(intenseTextStyle);
    QCOMPARE(intenseTextStyle->property("currentIndex").toInt(), 4);
    auto *cursorShape = page->findChild<QObject *>(QStringLiteral("presetCursorShape"));
    QVERIFY(cursorShape);
    QCOMPARE(cursorShape->property("currentIndex").toInt(), 2);
    auto *cursorHeight = page->findChild<QObject *>(QStringLiteral("presetCursorHeight"));
    QVERIFY(cursorHeight);
    QCOMPARE(cursorHeight->property("value").toInt(), 73);
    auto *unfocusedCursorShape = page->findChild<QObject *>(QStringLiteral("presetUnfocusedCursorShape"));
    QVERIFY(unfocusedCursorShape);
    QCOMPARE(unfocusedCursorShape->property("currentIndex").toInt(), 5);
    auto *unfocusedCursorHeight = page->findChild<QObject *>(QStringLiteral("presetUnfocusedCursorHeight"));
    QVERIFY(unfocusedCursorHeight);
    QCOMPARE(unfocusedCursorHeight->property("value").toInt(), 42);
    auto *tabColor = page->findChild<QObject *>(QStringLiteral("presetTabColor"));
    QVERIFY(tabColor);
    QCOMPARE(tabColor->property("text").toString(), QStringLiteral("#1a2b3c"));
    auto *tabTitle = page->findChild<QObject *>(QStringLiteral("presetTabTitle"));
    QVERIFY(tabTitle);
    QCOMPARE(tabTitle->property("text").toString(), QStringLiteral("Reviewed shell title"));
    auto *suppressApplicationTitle = page->findChild<QObject *>(QStringLiteral("presetSuppressApplicationTitle"));
    QVERIFY(suppressApplicationTitle);
    QVERIFY(suppressApplicationTitle->property("checked").toBool());
    auto *hiddenPreset = page->findChild<QObject *>(QStringLiteral("presetHidden"));
    QVERIFY(hiddenPreset);
    QVERIFY(hiddenPreset->property("checked").toBool());
    auto *profileIcon = page->findChild<QObject *>(QStringLiteral("presetProfileIcon"));
    QVERIFY(profileIcon);
    QCOMPARE(profileIcon->property("text").toString(), QStringLiteral("🧭"));
    auto *acrylicMaterial = page->findChild<QObject *>(QStringLiteral("presetAcrylicMaterial"));
    QVERIFY(acrylicMaterial);
    QCOMPARE(acrylicMaterial->property("currentIndex").toInt(), 1);
    auto *unfocusedAcrylicMaterial = page->findChild<QObject *>(QStringLiteral("presetUnfocusedAcrylicMaterial"));
    QVERIFY(unfocusedAcrylicMaterial);
    QCOMPARE(unfocusedAcrylicMaterial->property("currentIndex").toInt(), 2);
    auto *retroEffect = page->findChild<QObject *>(QStringLiteral("presetRetroTerminalEffect"));
    QVERIFY(retroEffect);
    QCOMPARE(retroEffect->property("currentIndex").toInt(), 1);
    auto *unfocusedRetroEffect = page->findChild<QObject *>(QStringLiteral("presetUnfocusedRetroTerminalEffect"));
    QVERIFY(unfocusedRetroEffect);
    QCOMPARE(unfocusedRetroEffect->property("currentIndex").toInt(), 2);
    auto *fontFeatures = page->findChild<QObject *>(QStringLiteral("presetFontFeatures"));
    QVERIFY(fontFeatures);
    QVERIFY(fontFeatures->property("text").toString().contains(QStringLiteral("ss01")));
    auto *unfocusedOpacity = page->findChild<QObject *>(QStringLiteral("presetUnfocusedOpacityOverride"));
    QVERIFY(unfocusedOpacity);
    QVERIFY(unfocusedOpacity->property("checked").toBool());
    auto *paddingField = page->findChild<QObject *>(QStringLiteral("presetPadding"));
    QVERIFY(paddingField);
    QCOMPARE(paddingField->property("text").toString(), QStringLiteral("1, 2, 3, 4"));
    auto *scrollbarState = page->findChild<QObject *>(QStringLiteral("presetScrollbarState"));
    QVERIFY(scrollbarState);
    QCOMPARE(scrollbarState->property("currentIndex").toInt(), 2);
    auto *backgroundImageSource = page->findChild<QObject *>(QStringLiteral("presetBackgroundImageSource"));
    QVERIFY(backgroundImageSource);
    QCOMPARE(backgroundImageSource->property("text").toString(), backgroundImagePath);
    auto *backgroundImageOpacity = page->findChild<QObject *>(QStringLiteral("presetBackgroundImageOpacity"));
    QVERIFY(backgroundImageOpacity);
    QCOMPARE(backgroundImageOpacity->property("value").toInt(), 35);
    auto *backgroundImageStretchMode = page->findChild<QObject *>(QStringLiteral("presetBackgroundImageStretchMode"));
    QVERIFY(backgroundImageStretchMode);
    QCOMPARE(backgroundImageStretchMode->property("currentIndex").toInt(), 2);
    auto *backgroundImageAlignment = page->findChild<QObject *>(QStringLiteral("presetBackgroundImageAlignment"));
    QVERIFY(backgroundImageAlignment);
    QCOMPARE(backgroundImageAlignment->property("currentIndex").toInt(), 8);
    auto *unfocusedImageOverride = page->findChild<QObject *>(QStringLiteral("presetUnfocusedBackgroundImageOverride"));
    QVERIFY(unfocusedImageOverride);
    QVERIFY(unfocusedImageOverride->property("checked").toBool());
    auto *unfocusedImageSource = page->findChild<QObject *>(QStringLiteral("presetUnfocusedBackgroundImageSource"));
    QVERIFY(unfocusedImageSource);
    QCOMPARE(unfocusedImageSource->property("text").toString(), unfocusedBackgroundImagePath);
    auto *unfocusedImageOpacity = page->findChild<QObject *>(QStringLiteral("presetUnfocusedBackgroundImageOpacity"));
    QVERIFY(unfocusedImageOpacity);
    QCOMPARE(unfocusedImageOpacity->property("value").toInt(), 65);
    auto *unfocusedImageStretchMode = page->findChild<QObject *>(QStringLiteral("presetUnfocusedBackgroundImageStretchMode"));
    QVERIFY(unfocusedImageStretchMode);
    QCOMPARE(unfocusedImageStretchMode->property("currentIndex").toInt(), 0);
    auto *unfocusedImageAlignment = page->findChild<QObject *>(QStringLiteral("presetUnfocusedBackgroundImageAlignment"));
    QVERIFY(unfocusedImageAlignment);
    QCOMPARE(unfocusedImageAlignment->property("currentIndex").toInt(), 1);
    QVERIFY(fixture.palettes.schemeData(imported->darkColorScheme).value(QStringLiteral("foreground")).value<QColor>().isValid());
    QVERIFY(imported->unfocusedLightColorScheme.startsWith(QStringLiteral("user:")));
    QVERIFY(imported->unfocusedDarkColorScheme.startsWith(QStringLiteral("user:")));
    const auto unfocusedLight = fixture.palettes.schemeData(imported->unfocusedLightColorScheme);
    const auto unfocusedDark = fixture.palettes.schemeData(imported->unfocusedDarkColorScheme);
    QCOMPARE(unfocusedLight.value(QStringLiteral("foreground")).value<QColor>(), QColor{QStringLiteral("#aabbcc")});
    QCOMPARE(unfocusedDark.value(QStringLiteral("background")).value<QColor>(), QColor{QStringLiteral("#0a0b0c")});
    QCOMPARE(fixture.settings.colorScheme(), originalPalette);
    QVERIFY(!QFileInfo::exists(marker));

    auto *sessionModel = fixture.windows.sessions(window);
    QVERIFY(sessionModel && sessionModel->currentSession());
    QVERIFY(sessionModel->currentSession()->setCurrentPreset(QStringLiteral("Reviewed Windows Preset")));
    auto *session = qobject_cast<TerminalSession *>(sessionModel->currentSession());
    QVERIFY(session);
    QTRY_VERIFY(session->isActive());
    QCOMPARE(session->presetPadding(), QStringLiteral("1, 2, 3, 4"));
    QCOMPARE(session->presetScrollbarState(), QStringLiteral("hidden"));
    QVERIFY(session->presetUnfocusedBackgroundImageOverride());
    QCOMPARE(session->presetUnfocusedBackgroundImageSource().toLocalFile(), unfocusedBackgroundImagePath);
    QCOMPARE(session->presetUnfocusedBackgroundImageOpacity(), 0.65);
    QCOMPARE(session->presetIntenseTextStyle(), QStringLiteral("all"));
    QCOMPARE(session->presetCursorShape(), QStringLiteral("vintage"));
    QCOMPARE(session->presetCursorHeight(), 73);
    QCOMPARE(session->presetUnfocusedCursorShape(), QStringLiteral("emptyBox"));
    QCOMPARE(session->presetUnfocusedCursorHeight(), 42);

    selector->setProperty("currentIndex", 1);
    QVERIFY(QMetaObject::invokeMethod(review, "chooseWindowsTerminalProfile"));
    QVERIFY(review->property("review").toMap().value(QStringLiteral("valid")).toBool());
    const auto builtInReview = review->property("review").toMap();
    QCOMPARE(builtInReview.value(QStringLiteral("windowsTerminalSchemeNames")).toMap().value(QStringLiteral("default")).toString(),
             QStringLiteral("Campbell Powershell"));
    const auto builtInOmissions = builtInReview.value(QStringLiteral("omittedFields")).toStringList();
    QVERIFY(std::ranges::none_of(builtInOmissions, [](const QString &field) {
        return field.startsWith(QStringLiteral("colorScheme"));
    }));
    QVERIFY(builtInReview.value(QStringLiteral("hasAppearance")).toBool());
    QCOMPARE(builtInReview.value(QStringLiteral("intenseTextStyle")).toString(), QStringLiteral("bright"));
    const auto builtInLabels = builtInReview.value(QStringLiteral("windowsTerminalPaletteNames")).toStringList();
    QCOMPARE(builtInLabels, QStringList{QStringLiteral("Campbell Powershell")});
    nameField->setProperty("text", QStringLiteral("Reviewed Windows Built-in"));
    appearance->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(review, "commit"));
    const auto importedBuiltIn = fixture.presets.preset(QStringLiteral("Reviewed Windows Built-in"));
    QVERIFY(importedBuiltIn);
    QCOMPARE(importedBuiltIn->colorScheme, QStringLiteral("konsole:WindowsTerminal-Campbell-Powershell.colorscheme"));
    QCOMPARE(importedBuiltIn->intenseTextStyle, QStringLiteral("bright"));
    QCOMPARE(importedBuiltIn->cursorShape, QStringLiteral("bar"));
    QCOMPARE(importedBuiltIn->cursorHeight, 25);
    QVERIFY(session->setCurrentPreset(QStringLiteral("Reviewed Windows Built-in")));
    const auto builtInColors = fixture.palettes.schemeData(importedBuiltIn->colorScheme);
    QCOMPARE(builtInColors.value(QStringLiteral("foreground")).value<QColor>(), QColor{QStringLiteral("#CCCCCC")});
    QCOMPARE(builtInColors.value(QStringLiteral("background")).value<QColor>(), QColor{QStringLiteral("#012456")});

    selector->setProperty("currentIndex", 2);
    QVERIFY(QMetaObject::invokeMethod(review, "chooseWindowsTerminalProfile"));
    const auto builtInPairReview = review->property("review").toMap();
    QVERIFY(builtInPairReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(builtInPairReview.value(QStringLiteral("windowsTerminalSchemeNames")).toMap().value(QStringLiteral("light")).toString(),
             QStringLiteral("Campbell Powershell"));
    QCOMPARE(builtInPairReview.value(QStringLiteral("windowsTerminalSchemeNames")).toMap().value(QStringLiteral("dark")).toString(),
             QStringLiteral("One Half Dark"));
    QCOMPARE(builtInPairReview.value(QStringLiteral("windowsTerminalPaletteNames")).toStringList(),
             (QStringList{QStringLiteral("Campbell Powershell"), QStringLiteral("One Half Dark")}));
    nameField->setProperty("text", QStringLiteral("Reviewed Windows Built-in Pair"));
    appearance->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(review, "commit"));
    const auto importedBuiltInPair = fixture.presets.preset(QStringLiteral("Reviewed Windows Built-in Pair"));
    QVERIFY(importedBuiltInPair);
    QCOMPARE(importedBuiltInPair->lightColorScheme, QStringLiteral("konsole:WindowsTerminal-Campbell-Powershell.colorscheme"));
    QCOMPARE(importedBuiltInPair->darkColorScheme, QStringLiteral("konsole:WindowsTerminal-One-Half-Dark.colorscheme"));

    selector->setProperty("currentIndex", 3);
    QVERIFY(QMetaObject::invokeMethod(review, "chooseWindowsTerminalProfile"));
    const auto defaultOverrideReview = review->property("review").toMap();
    QCOMPARE(defaultOverrideReview.value(QStringLiteral("windowsTerminalSchemeNames")).toMap().value(QStringLiteral("default")).toString(),
             QStringLiteral("Campbell"));
    QCOMPARE(defaultOverrideReview.value(QStringLiteral("retroTerminalEffect")).toInt(), 1);
    QCOMPARE(defaultOverrideReview.value(QStringLiteral("unfocusedRetroTerminalEffect")).toInt(), 1);
    nameField->setProperty("text", QStringLiteral("Reviewed Windows Default Override"));
    appearance->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(review, "commit"));
    const auto importedDefaultOverride = fixture.presets.preset(QStringLiteral("Reviewed Windows Default Override"));
    QVERIFY(importedDefaultOverride);
    QCOMPARE(importedDefaultOverride->retroTerminalEffect, 1);
    QCOMPARE(importedDefaultOverride->unfocusedRetroTerminalEffect, 1);
    QVERIFY(importedDefaultOverride->colorScheme.startsWith(QStringLiteral("user:")));
    const auto defaultOverrideColors = fixture.palettes.schemeData(importedDefaultOverride->colorScheme);
    const auto stockCampbell = fixture.palettes.schemeData(QStringLiteral("konsole:WindowsTerminal-Campbell.colorscheme"));
    QCOMPARE(defaultOverrideColors.value(QStringLiteral("foreground")).value<QColor>(), QColor{QStringLiteral("#010203")});
    QCOMPARE(defaultOverrideColors.value(QStringLiteral("ansi")).toList().at(1).value<QColor>(),
             stockCampbell.value(QStringLiteral("ansi")).toList().at(1).value<QColor>());

    selector->setProperty("currentIndex", 4);
    QVERIFY(QMetaObject::invokeMethod(review, "chooseWindowsTerminalProfile"));
    const auto defaultReview = review->property("review").toMap();
    QCOMPARE(defaultReview.value(QStringLiteral("windowsTerminalSchemeNames")).toMap().value(QStringLiteral("default")).toString(),
             QStringLiteral("Campbell"));
    nameField->setProperty("text", QStringLiteral("Reviewed Windows Terminal Default"));
    appearance->setProperty("checked", true);
    QVERIFY(QMetaObject::invokeMethod(review, "commit"));
    const auto importedDefault = fixture.presets.preset(QStringLiteral("Reviewed Windows Terminal Default"));
    QVERIFY(importedDefault);
    QCOMPARE(importedDefault->colorScheme, QStringLiteral("konsole:WindowsTerminal-Campbell.colorscheme"));

    QVERIFY(fixture.settings.saveProfileKeyboardMappings({QVariantMap{{QStringLiteral("presetName"), QStringLiteral("Reviewed Windows Preset")},
        {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+J")}, {QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
        {QStringLiteral("text"), QStringLiteral("ssh build-host.example")}}}).isEmpty());
    const auto portablePath = source.filePath(QStringLiteral("portable-keyboard-preset.kwipreset.json"));
    QFile portableFile{portablePath};
    QVERIFY(portableFile.open(QIODevice::WriteOnly));
    const auto portableBytes = fixture.presets.portablePreset(QStringLiteral("Reviewed Windows Preset"), false, false, false, false, true);
    const auto portableReview = fixture.presets.reviewPortablePreset(portableBytes);
    QVERIFY(portableReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(portableReview.value(QStringLiteral("hasProfileKeyboardMappings")).toBool());
    QCOMPARE(portableFile.write(portableBytes), portableBytes.size());
    portableFile.close();
    QVERIFY(QMetaObject::invokeMethod(review, "openImport", Q_ARG(QUrl, QUrl::fromLocalFile(portablePath)), Q_ARG(QString, QString{})));
    auto *keyboardMappings = page->findChild<QObject *>(QStringLiteral("presetTransferKeyboardMappings"));
    auto *keyboardMappingReview = page->findChild<QObject *>(QStringLiteral("presetTransferKeyboardMappingsReview"));
    QVERIFY(keyboardMappings);
    QTRY_VERIFY(review->property("review").toMap().value(QStringLiteral("hasProfileKeyboardMappings")).toBool());
    QTRY_VERIFY(keyboardMappings->property("visible").toBool());
    QVERIFY(keyboardMappingReview);
    QVERIFY(!keyboardMappings->property("checked").toBool());
    keyboardMappings->setProperty("checked", true);
    QTRY_VERIFY(keyboardMappingReview->property("text").toString().contains(QStringLiteral("ssh build-host.example")));
    nameField->setProperty("text", QStringLiteral("Portable Keyboard Copy"));
    QVERIFY(QMetaObject::invokeMethod(review, "commit"));
    QVERIFY(fixture.presets.preset(QStringLiteral("Portable Keyboard Copy")));
    const auto portableMappings = QJsonDocument::fromJson(fixture.settings.profileKeyboardMappings().toUtf8()).array();
    QVERIFY(std::any_of(portableMappings.cbegin(), portableMappings.cend(), [](const QJsonValue &value) {
        const auto mapping = value.toObject();
        return mapping.value(QStringLiteral("presetName")).toString() == QLatin1String("Portable Keyboard Copy")
            && mapping.value(QStringLiteral("shortcut")).toString() == QLatin1String("Ctrl+Alt+J")
            && mapping.value(QStringLiteral("text")).toString() == QLatin1String("ssh build-host.example");
    }));
    QVERIFY(QMetaObject::invokeMethod(review, "openExport", Q_ARG(QString, QStringLiteral("Portable Keyboard Copy"))));
    QVERIFY(keyboardMappings->property("visible").toBool());
    QVERIFY(!keyboardMappings->property("checked").toBool());
    QVERIFY(QMetaObject::invokeMethod(review, "close"));

    auto *dialog = qobject_cast<QWindow *>(settings->property("configViewItem").value<QObject *>());
    QVERIFY(dialog);
    QVERIFY(dialog->close());
}

void ApplicationTest::windowsTerminalDesktopWallpaperSource()
{
    ApplicationFixture fixture;
    QTemporaryDir source;
    QVERIFY(source.isValid());

    const QString profileId = QStringLiteral("{77777777-7777-7777-7777-777777777777}");
    const QJsonObject profile{{QStringLiteral("guid"), profileId},
                              {QStringLiteral("name"), QStringLiteral("Desktop wallpaper profile")},
                              {QStringLiteral("backgroundImage"), QStringLiteral("desktopWallpaper")},
                              {QStringLiteral("unfocusedAppearance"),
                               QJsonObject{{QStringLiteral("backgroundImage"), QStringLiteral("desktopWallpaper")}}}};
    const QString localStateDirectory = source.filePath(QStringLiteral("LocalState"));
    const QString roamingStateDirectory = source.filePath(QStringLiteral("RoamingState"));
    QVERIFY(QDir().mkpath(localStateDirectory));
    QVERIFY(QDir().mkpath(roamingStateDirectory));
    const QString localImagePath = QDir(localStateDirectory).filePath(QStringLiteral("background.png"));
    const QString roamingImagePath = QDir(roamingStateDirectory).filePath(QStringLiteral("background.png"));
    for (const auto &path : {localImagePath, roamingImagePath}) {
        QFile image{path};
        QVERIFY(image.open(QIODevice::WriteOnly));
        QCOMPARE(image.write("image"), 5);
    }
    const QString appDataProfileId = QStringLiteral("{88888888-8888-8888-8888-888888888888}");
    const QJsonObject appDataProfile{{QStringLiteral("guid"), appDataProfileId},
                                     {QStringLiteral("name"), QStringLiteral("App data profile")},
                                     {QStringLiteral("backgroundImage"), QStringLiteral("ms-appdata:///Local/background.png")},
                                     {QStringLiteral("unfocusedAppearance"),
                                      QJsonObject{{QStringLiteral("backgroundImage"), QStringLiteral("ms-appdata:///Roaming/background.png")}}}};
    const QJsonObject root{{QStringLiteral("profiles"), QJsonObject{{QStringLiteral("list"), QJsonArray{profile, appDataProfile}}}}};
    const auto settingsPath = QDir(localStateDirectory).filePath(QStringLiteral("settings.json"));
    QFile settingsFile{settingsPath};
    QVERIFY(settingsFile.open(QIODevice::WriteOnly));
    const auto bytes = QJsonDocument(root).toJson();
    QCOMPARE(settingsFile.write(bytes), bytes.size());
    settingsFile.close();

    const auto review = fixture.presets.reviewWindowsTerminalProfile(QUrl::fromLocalFile(settingsPath), profileId);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("backgroundImageSource")).toString(), QStringLiteral("desktopWallpaper"));
    QVERIFY(review.value(QStringLiteral("unfocusedBackgroundImageOverride")).toBool());
    QCOMPARE(review.value(QStringLiteral("unfocusedBackgroundImageSource")).toString(), QStringLiteral("desktopWallpaper"));
    QVERIFY(!review.value(QStringLiteral("omittedFields")).toStringList().contains(QStringLiteral("backgroundImage (desktop wallpaper source is not available on this platform)")));
    QVERIFY(!review.value(QStringLiteral("omittedFields")).toStringList().contains(QStringLiteral("unfocusedAppearance.backgroundImage (desktop wallpaper source is not available on this platform)")));

    const auto appDataReview = fixture.presets.reviewWindowsTerminalProfile(QUrl::fromLocalFile(settingsPath), appDataProfileId);
    QVERIFY(appDataReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(appDataReview.value(QStringLiteral("backgroundImageSource")).toString(), localImagePath);
    QVERIFY(appDataReview.value(QStringLiteral("unfocusedBackgroundImageOverride")).toBool());
    QCOMPARE(appDataReview.value(QStringLiteral("unfocusedBackgroundImageSource")).toString(), roamingImagePath);
    const auto appDataOmissions = appDataReview.value(QStringLiteral("omittedFields")).toStringList();
    QVERIFY(!appDataOmissions.contains(QStringLiteral("backgroundImage (ms-appdata image is missing beside settings.json)")));
    QVERIFY(!appDataOmissions.contains(QStringLiteral("unfocusedAppearance.backgroundImage (ms-appdata image is missing beside settings.json)")));

    QVERIFY(fixture.prepareShell());
    const auto shellPreset = fixture.presets.preset(QStringLiteral("Test shell"));
    QVERIFY(shellPreset);
    const TerminalBackgroundImage desktopWallpaper{QStringLiteral("desktopWallpaper")};
    QVERIFY(fixture.presets.savePreset(QStringLiteral("Desktop wallpaper"),
                                       shellPreset->launch,
                                       false,
                                       {}, {}, 0, -1, {}, {}, {}, {}, {}, 0, {}, {}, -1, {}, {}, desktopWallpaper, true, desktopWallpaper,
                                       {}, {}, 0, {}, 0, QStringLiteral("#abc"), QStringLiteral("Wallpaper terminal"), true));
    fixture.settings.setAutoHideTabBar(false);
    auto options = fixture.shell();
    options.presetName = QStringLiteral("Desktop wallpaper");
    QPointer<QQuickWindow> window{fixture.windows.launch(options)};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *sessions = fixture.windows.sessions(window);
    QVERIFY(sessions);
    QTRY_VERIFY(sessions->desktopWallpaperRequired());
    QVERIFY(window->property("profileDesktopWallpaperSource").isValid());
    QTRY_VERIFY(sessions->currentSession());
    QCOMPARE(sessions->currentSession()->presetTabColor(), QStringLiteral("#abc"));
    QCOMPARE(sessions->currentSession()->presetTabTitle(), QStringLiteral("Wallpaper terminal"));
    QVERIFY(sessions->currentSession()->presetSuppressApplicationTitle());
    QCOMPARE(sessions->currentSession()->title(), QStringLiteral("Wallpaper terminal"));
    QTRY_COMPARE(window->title(), QStringLiteral("Wallpaper terminal"));
}

void ApplicationTest::windowsTerminalIntenseTextStyle()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *sessions = fixture.windows.sessions(window);
    QVERIFY(sessions);
    auto *session = qobject_cast<TerminalSession *>(sessions->currentSession());
    QVERIFY(session);
    QTRY_VERIFY(session->isActive());
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    auto *terminalView = qobject_cast<TerminalView *>(window->activeFocusItem());

    struct StyleCase {
        QString textStyle;
        bool bold;
        bool bright;
        QString cursorShape;
        int cursorHeight;
    };
    const QList<StyleCase> cases{{QStringLiteral("none"), false, false, QStringLiteral("bar"), 25},
                                 {QStringLiteral("bold"), true, false, QStringLiteral("vintage"), 73},
                                 {QStringLiteral("bright"), false, true, QStringLiteral("underscore"), 35},
                                 {QStringLiteral("all"), true, true, QStringLiteral("filledBox"), 25},
                                 {QStringLiteral("none"), false, false, QStringLiteral("emptyBox"), 25},
                                 {QStringLiteral("bold"), true, false, QStringLiteral("doubleUnderscore"), 25}};
    for (const auto &style : cases) {
        const auto name = QStringLiteral("Intense style %1 %2").arg(style.textStyle, style.cursorShape);
        QVERIFY(fixture.presets.savePreset(name, {}, true, {}, {}, 0, -1, {}, {}, {}, {}, {}, 0, {}, {}, -1, {}, {}, {}, false, {},
                                           style.textStyle, style.cursorShape, style.cursorHeight));
        QVERIFY(session->setCurrentPreset(name));
        QTRY_COMPARE(terminalView->boldFontEnabled(), style.bold);
        QTRY_COMPARE(terminalView->boldIsBright(), style.bright);
        QTRY_COMPARE(terminalView->cursorStyle(), style.cursorShape);
        QTRY_COMPARE(terminalView->cursorHeight(), style.cursorHeight);
    }
}

// Keyboard shortcuts open, switch and close tabs and return focus from search to the terminal.
void ApplicationTest::actionPicker()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *sessions = fixture.windows.sessions(window);
    QVERIFY(sessions);
    QTRY_VERIFY(sessions->currentSession()->isActive());
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    QPointer<TerminalSession> first{sessions->currentSession()};

    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("actionPicker")));
    auto *picker = window->findChild<QObject *>(QStringLiteral("actionPicker"));
    // SearchDialog clears its field and takes focus at the end of the opening transition.
    QTRY_VERIFY(picker->property("opened").toBool());
    typeText(window, "new tab");
    QTRY_COMPARE(picker->property("text").toString(), QStringLiteral("new tab"));
    QTRY_VERIFY(picker->property("currentItem").value<QQuickItem *>());
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(sessions->count(), 2);
    QTRY_VERIFY(sessions->currentSession() != first);
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));

    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(picker->property("opened").toBool());
    typeText(window, "no such action");
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    QCOMPARE(sessions->count(), 2);
}

void ApplicationTest::gettingStartedTour()
{
    ApplicationFixture fixture;
    fixture.settings.setGettingStartedTourSeen(false);
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));

    auto *hint = window->findChild<QObject *>(QStringLiteral("gettingStartedHint"));
    QVERIFY(hint);
    QTRY_VERIFY(hint->property("visible").toBool());
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
    QVERIFY(!window->findChild<QObject *>(QStringLiteral("gettingStartedDialog")));
    auto *action = window->findChild<QObject *>(QStringLiteral("gettingStartedAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action,"trigger"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("gettingStartedDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(!window->property("terminalActionsEnabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(fixture.settings.gettingStartedTourSeen());
    QTRY_VERIFY(!hint->property("visible").toBool());
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
}

void ApplicationTest::keyboardTabsAndSearch()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *sessions = fixture.windows.sessions(window);
    QVERIFY(sessions);
    QTRY_VERIFY(sessions->currentSession()->isActive());
    QPointer<TerminalSession> first{sessions->currentSession()};
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    auto *view = qobject_cast<TerminalView *>(window->activeFocusItem());
    QCOMPARE(view->session(), first.data());

    typeText(window, "printf '\\nKEYBOARD_READY\\n'");
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(first->historyText().contains(QStringLiteral("\nKEYBOARD_READY\n")));

    QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(window->activeFocusItem() && window->activeFocusItem() != view);
    typeText(window, "KEYBOARD_READY");
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(view->searchMatchCount() > 0);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_COMPARE(window->activeFocusItem(), view);
    QCOMPARE(view->searchMatchCount(), -1);

    QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_COMPARE(sessions->count(), 2);
    QTRY_VERIFY(sessions->currentSession()->isActive());
    QPointer<TerminalSession> second{sessions->currentSession()};
    QVERIFY(first != second);
    QTest::keyClick(window, Qt::Key_1, Qt::AltModifier);
    QTRY_COMPARE(sessions->currentSession(), first.data());
    QTest::keyClick(window, Qt::Key_2, Qt::AltModifier);
    QTRY_COMPARE(sessions->currentSession(), second.data());
    QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_COMPARE(sessions->count(), 1);
    QTRY_VERIFY(second.isNull());
    QCOMPARE(sessions->currentSession(), first.data());
    QVERIFY(first->historyText().contains(QStringLiteral("\nKEYBOARD_READY\n")));

    // Closing the last tab can destroy the window before keyClick releases its modifiers.
    QTest::keyPress(window, Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_COMPARE(fixture.windows.count(), 0);
    QTRY_VERIFY(window.isNull());
    QTRY_VERIFY(first.isNull());
}

// Pane shortcuts route input and search to the focused terminal and don't interfere with other panes.
void ApplicationTest::keyboardPanes()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    fixture.settings.setConfirmCloseRunning(false);
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *model = fixture.windows.sessions(window);
    QVERIFY(model);
    auto *tab = model->currentTab();
    QPointer<TerminalSession> left{model->currentSession()};
    QTRY_COMPARE(left->state(), Session::State::Running);
    const auto leftPid = left->processId();
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    QPointer<TerminalView> leftView{qobject_cast<TerminalView *>(window->activeFocusItem())};
    QCOMPARE(leftView->session(), left.data());

    QTest::keyClick(window, Qt::Key_ParenLeft, Qt::ControlModifier);
    QTRY_COMPARE(tab->paneCount(), 2);
    QCOMPARE(model->count(), 1);
    QPointer<TerminalSession> right{model->currentSession()};
    QVERIFY(right != left);
    QTRY_COMPARE(right->state(), Session::State::Running);
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    QPointer<TerminalView> rightView{qobject_cast<TerminalView *>(window->activeFocusItem())};
    QCOMPARE(rightView->session(), right.data());
    const auto rightPid = right->processId();
    auto *rightContentForDrop = fixture.windows.paneContent(tab->paneForSession(right.data()));
    QVERIFY(rightContentForDrop);
    auto *paneDropArea = rightContentForDrop->findChild<QObject *>(QStringLiteral("paneDropArea"));
    QVERIFY(paneDropArea);
    const QString previewToken = fixture.windows.beginPaneDrag(model, left.data());
    QVERIFY(!previewToken.isEmpty());
    QTRY_COMPARE(paneDropArea->property("draggedSession").value<TerminalSession *>(), left.data());
    QString dropPreviewDescription;
    QVERIFY(QMetaObject::invokeMethod(paneDropArea, "descriptionForEdge", Qt::DirectConnection,
                                      Q_RETURN_ARG(QString, dropPreviewDescription), Q_ARG(int, int(Qt::LeftEdge))));
    QVERIFY(dropPreviewDescription.contains(left->title()));
    QVERIFY(dropPreviewDescription.contains(right->title()));
    QVERIFY(dropPreviewDescription.contains(QStringLiteral("left of")));
    fixture.windows.finishDrag(previewToken, Qt::IgnoreAction);
    QTRY_VERIFY(fixture.windows.draggedPane() == nullptr);
    typeText(window, "printf '\\nRIGHT_ONLY\\n'");
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(right->historyText().contains(QStringLiteral("\nRIGHT_ONLY\n")));
    QVERIFY(!left->historyText().contains(QStringLiteral("RIGHT_ONLY")));

    QTest::keyClick(window, Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_COMPARE(model->currentSession(), left.data());
    QTRY_COMPARE(window->activeFocusItem(), leftView.data());
    typeText(window, "printf '\\nLEFT_ONLY\\n'");
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(left->historyText().contains(QStringLiteral("\nLEFT_ONLY\n")));
    QVERIFY(!right->historyText().contains(QStringLiteral("LEFT_ONLY")));
    QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(window->activeFocusItem() && window->activeFocusItem() != leftView.data());
    typeText(window, "LEFT_ONLY");
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(leftView->searchMatchCount() > 0);
    QCOMPARE(rightView->searchMatchCount(), -1);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_COMPARE(window->activeFocusItem(), leftView.data());

    QTest::keyClick(window, Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(tab->maximized());
    QCOMPARE(tab->paneCount(), 2);
    QCOMPARE(model->currentSession(), left.data());
    QTRY_COMPARE(window->activeFocusItem(), leftView.data());
    QTest::keyClick(window, Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(!tab->maximized());
    QTest::keyClick(window, Qt::Key_Right, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_COMPARE(model->currentSession(), right.data());
    QTRY_COMPARE(window->activeFocusItem(), rightView.data());
    QTest::keyClick(window, Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_COMPARE(window->activeFocusItem(), leftView.data());

    auto *gridAction = window->findChild<QObject *>(QStringLiteral("arrangePanesGridAction"));
    QVERIFY(gridAction);
    QVERIFY(gridAction->property("enabled").toBool());
    tab->root()->setRatio(0.7);
    QVERIFY(QMetaObject::invokeMethod(gridAction, "trigger", Qt::DirectConnection));
    QTRY_COMPARE(tab->root()->orientation(), Qt::Horizontal);
    QCOMPARE(tab->root()->ratio(), 0.5);
    QCOMPARE(tab->paneCount(), 2);
    QCOMPARE(model->currentSession(), left.data());
    QCOMPARE(right->processId(), rightPid);
    auto *undoPaneLayoutAction = window->findChild<QObject *>(QStringLiteral("undoPaneLayoutAction"));
    auto *redoPaneLayoutAction = window->findChild<QObject *>(QStringLiteral("redoPaneLayoutAction"));
    QVERIFY(undoPaneLayoutAction && undoPaneLayoutAction->property("enabled").toBool());
    QVERIFY(redoPaneLayoutAction && !redoPaneLayoutAction->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(undoPaneLayoutAction, "trigger", Qt::DirectConnection));
    QCOMPARE(tab->root()->ratio(), 0.7);
    QVERIFY(redoPaneLayoutAction->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(redoPaneLayoutAction, "trigger", Qt::DirectConnection));
    QCOMPARE(tab->root()->ratio(), 0.5);
    auto *stackPanesAction = window->findChild<QObject *>(QStringLiteral("stackPanesAction"));
    QVERIFY(stackPanesAction && stackPanesAction->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(stackPanesAction, "trigger", Qt::DirectConnection));
    QTRY_VERIFY(tab->stacked());
    auto *stackedPaneHolder = window->findChild<QObject *>(QStringLiteral("stackedPaneHolder"));
    QVERIFY(stackedPaneHolder);
    QTRY_VERIFY(stackedPaneHolder->property("visible").toBool());
    auto *stackedPaneButtonRepeater = window->findChild<QObject *>(QStringLiteral("stackedPaneButtonRepeater"));
    QVERIFY(stackedPaneButtonRepeater);
    QTRY_COMPARE(stackedPaneButtonRepeater->property("count").toInt(), 2);
    tab->focusPane(Qt::RightEdge);
    QTRY_COMPARE(model->currentSession(), right.data());
    QTRY_COMPARE(window->activeFocusItem(), rightView.data());
    QCOMPARE(right->processId(), rightPid);
    tab->focusPane(Qt::LeftEdge);
    QTRY_COMPARE(model->currentSession(), left.data());
    QVERIFY(QMetaObject::invokeMethod(stackPanesAction, "trigger", Qt::DirectConnection));
    QTRY_VERIFY(!tab->stacked());
    QTRY_VERIFY(!stackedPaneHolder->property("visible").toBool());

    auto *floatPaneAction = window->findChild<QObject *>(QStringLiteral("floatPaneAction"));
    auto *toggleFloatingPanesAction = window->findChild<QObject *>(QStringLiteral("toggleFloatingPanesAction"));
    auto *pinFloatingPaneAction = window->findChild<QObject *>(QStringLiteral("pinFloatingPaneAction"));
    QVERIFY(floatPaneAction && floatPaneAction->property("enabled").toBool());
    QVERIFY(toggleFloatingPanesAction && pinFloatingPaneAction);
    QVERIFY(QMetaObject::invokeMethod(floatPaneAction, "trigger", Qt::DirectConnection));
    QTRY_VERIFY(tab->isPaneFloating(left.data()));
    auto *floatingPaneHolder = window->findChild<QObject *>(QStringLiteral("floatingPaneHolder"));
    QVERIFY(floatingPaneHolder);
    QTRY_VERIFY(floatingPaneHolder->property("visible").toBool());
    QCOMPARE(left->processId(), leftPid);
    QVERIFY(tab->setFloatingPaneGeometry(left.data(), QRectF{0.2, 0.15, 0.55, 0.6}));
    auto *moveFloatingRightAction = window->findChild<QObject *>(QStringLiteral("moveFloatingPaneRightAction"));
    auto *resizeFloatingDownAction = window->findChild<QObject *>(QStringLiteral("resizeFloatingPaneDownAction"));
    QVERIFY(moveFloatingRightAction && moveFloatingRightAction->property("enabled").toBool());
    QVERIFY(resizeFloatingDownAction && resizeFloatingDownAction->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(moveFloatingRightAction, "trigger", Qt::DirectConnection));
    QVERIFY(QMetaObject::invokeMethod(resizeFloatingDownAction, "trigger", Qt::DirectConnection));
    QCOMPARE(tab->floatingPaneGeometry(left.data()), QRectF(0.25, 0.15, 0.55, 0.65));
    QVERIFY(pinFloatingPaneAction->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(pinFloatingPaneAction, "trigger", Qt::DirectConnection));
    QVERIFY(tab->floatingPanePinned(left.data()));
    QVERIFY(QMetaObject::invokeMethod(toggleFloatingPanesAction, "trigger", Qt::DirectConnection));
    QVERIFY(!tab->floatingPanesVisible());
    QVERIFY(tab->floatingPanePinned(left.data()));
    QVERIFY(QMetaObject::invokeMethod(toggleFloatingPanesAction, "trigger", Qt::DirectConnection));
    QVERIFY(tab->floatingPanesVisible());
    tab->setCurrentSession(left.data());
    auto *floatingContent = fixture.windows.paneContent(tab->paneForSession(left.data()));
    QVERIFY(floatingContent);
    auto *tilePaneButton = floatingContent->findChild<QQuickItem *>(QStringLiteral("paneFloatButton"));
    auto *resizeFloatingPaneHandle = floatingContent->findChild<QQuickItem *>(QStringLiteral("floatingPaneResizeHandle"));
    auto *floatingPaneFocusCue = floatingContent->findChild<QQuickItem *>(QStringLiteral("floatingPaneFocusCue"));
    QVERIFY(tilePaneButton && resizeFloatingPaneHandle && floatingPaneFocusCue);
    QTRY_VERIFY(tilePaneButton->isVisible() && resizeFloatingPaneHandle->isVisible());
    QTRY_VERIFY(floatingPaneFocusCue->isVisible());
    auto *floatingPaneAccessible = QAccessible::queryAccessibleInterface(floatingContent);
    QVERIFY(floatingPaneAccessible);
    QCOMPARE(floatingPaneAccessible->text(QAccessible::Name), left->title());
    QVERIFY(floatingPaneAccessible->text(QAccessible::Description).contains(QStringLiteral("Active floating pane")));
    QVERIFY(floatingPaneAccessible->text(QAccessible::Description).contains(QStringLiteral("Floating pane positioned")));
    QVERIFY(floatingPaneAccessible->text(QAccessible::Description).contains(QStringLiteral("25 percent from the left")));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      tilePaneButton->mapToScene(QPointF{tilePaneButton->width() / 2, tilePaneButton->height() / 2}).toPoint());
    QTRY_VERIFY(!tab->isPaneFloating(left.data()));
    QTRY_VERIFY(!floatingPaneFocusCue->isVisible());
    QCOMPARE(tab->floatingPaneCount(), 0);

    auto *savePaneLayoutTemplateAction = window->findChild<QObject *>(QStringLiteral("savePaneLayoutTemplateAction"));
    QVERIFY(savePaneLayoutTemplateAction && savePaneLayoutTemplateAction->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(savePaneLayoutTemplateAction, "trigger", Qt::DirectConnection));
    auto *paneLayoutTemplatesDialog = window->findChild<QObject *>(QStringLiteral("paneLayoutTemplatesDialog"));
    QTRY_VERIFY(paneLayoutTemplatesDialog && paneLayoutTemplatesDialog->property("visible").toBool());
    auto *paneLayoutTemplateName = window->findChild<QObject *>(QStringLiteral("paneLayoutTemplateName"));
    auto *savePaneLayoutTemplateButton = window->findChild<QObject *>(QStringLiteral("savePaneLayoutTemplate"));
    QVERIFY(paneLayoutTemplateName && savePaneLayoutTemplateButton);
    paneLayoutTemplateName->setProperty("text", QStringLiteral("Two pane review"));
    QVERIFY(QMetaObject::invokeMethod(savePaneLayoutTemplateButton, "clicked"));
    QTRY_VERIFY(fixture.settings.paneLayoutTemplates().contains(QStringLiteral("Two pane review")));
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("applySavedPaneLayoutTemplate")));
    auto *applySavedPaneLayoutTemplate = window->findChild<QObject *>(QStringLiteral("applySavedPaneLayoutTemplate"));
    QVERIFY(applySavedPaneLayoutTemplate);
    tab->root()->setRatio(0.4);
    QVERIFY(QMetaObject::invokeMethod(applySavedPaneLayoutTemplate, "clicked"));
    QTRY_COMPARE(tab->root()->ratio(), 0.5);
    QTRY_VERIFY(!paneLayoutTemplatesDialog->property("visible").toBool());
    QCOMPARE(tab->paneCount(), 2);
    QCOMPARE(model->currentSession(), left.data());
    QCOMPARE(right->processId(), rightPid);

    QVERIFY(QMetaObject::invokeMethod(savePaneLayoutTemplateAction, "trigger", Qt::DirectConnection));
    QTRY_VERIFY(paneLayoutTemplatesDialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(savePaneLayoutTemplateButton, "clicked"));
    auto *deleteSavedPaneLayoutTemplate = window->findChild<QObject *>(QStringLiteral("deleteSavedPaneLayoutTemplate"));
    QVERIFY(deleteSavedPaneLayoutTemplate && deleteSavedPaneLayoutTemplate->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(deleteSavedPaneLayoutTemplate, "clicked"));
    QTRY_COMPARE(fixture.settings.paneLayoutTemplates(), QStringLiteral("[]"));
    auto *closePaneLayoutTemplatesDialog = window->findChild<QObject *>(QStringLiteral("closePaneLayoutTemplatesDialog"));
    QVERIFY(closePaneLayoutTemplatesDialog);
    QVERIFY(QMetaObject::invokeMethod(closePaneLayoutTemplatesDialog, "clicked"));
    QTRY_VERIFY(!paneLayoutTemplatesDialog->property("visible").toBool());
    QTRY_COMPARE(window->activeFocusItem(), leftView.data());

    QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(left.isNull());
    QCOMPARE(model->count(), 1);
    QCOMPARE(tab->paneCount(), 1);
    QCOMPARE(model->currentSession(), right.data());
    QCOMPARE(right->processId(), rightPid);
    QTRY_COMPARE(window->activeFocusItem(), rightView.data());
    typeText(window, "printf '\\nAFTER_CLOSE\\n'");
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(right->historyText().contains(QStringLiteral("\nAFTER_CLOSE\n")));
    model->closeAll(true);
    QTRY_COMPARE(fixture.windows.count(), 0);
    QTRY_VERIFY(right.isNull());
}

void ApplicationTest::floatingPaneStackControls()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    fixture.settings.setConfirmCloseRunning(false);
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *model = fixture.windows.sessions(window);
    QVERIFY(model);
    auto *tab = model->currentTab();
    QPointer<TerminalSession> first{model->currentSession()};
    QTRY_COMPARE(first->state(), Session::State::Running);
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));

    auto *splitRightAction = window->findChild<QObject *>(QStringLiteral("splitRightAction"));
    QVERIFY(splitRightAction && splitRightAction->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(splitRightAction, "trigger", Qt::DirectConnection));
    QTRY_COMPARE(tab->paneCount(), 2);
    QPointer<TerminalSession> second{model->currentSession()};
    QTRY_COMPARE(second->state(), Session::State::Running);
    QVERIFY(QMetaObject::invokeMethod(splitRightAction, "trigger", Qt::DirectConnection));
    QTRY_COMPARE(tab->paneCount(), 3);
    QPointer<TerminalSession> tiled{model->currentSession()};
    QTRY_COMPARE(tiled->state(), Session::State::Running);

    QVERIFY(tab->setPaneFloating(first.data(), true));
    QVERIFY(tab->setPaneFloating(second.data(), true));
    QVERIFY(tab->stackFloatingPane(first.data(), second.data()));
    tab->setCurrentSession(first.data());
    auto *content = fixture.windows.paneContent(tab->paneForSession(first.data()));
    QVERIFY(content);
    auto *stackButton = content->findChild<QQuickItem *>(QStringLiteral("floatingPaneStackButton"));
    QVERIFY(stackButton);
    QTRY_VERIFY(stackButton->isVisible());
    QVERIFY(QMetaObject::invokeMethod(stackButton, "clicked"));
    auto *stackMenu = content->findChild<QObject *>(QStringLiteral("floatingPaneStackMenu"));
    QTRY_VERIFY(stackMenu && stackMenu->property("visible").toBool());
    auto *unstackItem = stackMenu->findChild<QObject *>(QStringLiteral("unstackFloatingPaneMenuItem"));
    QVERIFY(unstackItem);
    QTRY_VERIFY(unstackItem->property("visible").toBool());
    QVERIFY(tab->unstackFloatingPane(first.data()));
    QVERIFY(!tab->isPaneInFloatingStack(first.data()));
    QVERIFY(!tab->isPaneInFloatingStack(second.data()));
    QVERIFY(!tab->isPaneFloating(tiled.data()));
}

// Shortcut modes route their mapped actions, exit after an action or Escape, and honor the saved timeout.
void ApplicationTest::keyboardShortcutModes()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    fixture.settings.setKeyModeTimeoutMs(500);
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *model = fixture.windows.sessions(window);
    QVERIFY(model);
    QPointer<TerminalSession> left{model->currentSession()};
    QTRY_COMPARE(left->state(), Session::State::Running);

    QTest::keyClick(window, Qt::Key_ParenLeft, Qt::ControlModifier);
    QTRY_COMPARE(model->currentTab()->paneCount(), 2);
    QPointer<TerminalSession> right{model->currentSession()};
    QVERIFY(left != right);

    auto *enterPane = window->findChild<QObject *>(QStringLiteral("enterPaneModeAction"));
    auto *enterTab = window->findChild<QObject *>(QStringLiteral("enterTabModeAction"));
    auto *status = window->findChild<QObject *>(QStringLiteral("keyboardModeStatus"));
    QVERIFY(enterPane);
    QVERIFY(enterTab);
    QVERIFY(status);

    QVERIFY(QMetaObject::invokeMethod(enterPane, "trigger"));
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("pane"));
    QTRY_VERIFY(status->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_H);
    QTRY_COMPARE(model->currentSession(), left.data());
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});
    QTRY_VERIFY(!status->property("visible").toBool());

    fixture.settings.setKeyModeTimeoutMs(5000);
    QVERIFY(QMetaObject::invokeMethod(enterPane, "trigger"));
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("pane"));
    QTest::keyClick(window, Qt::Key_Q);
    QTRY_VERIFY(left->historyText().contains(QLatin1Char('q')));
    QCOMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("pane"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});
    QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);

    QVERIFY(QMetaObject::invokeMethod(enterTab, "trigger"));
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("tab"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});

    fixture.settings.setKeyModeTimeoutMs(500);
    QVERIFY(QMetaObject::invokeMethod(enterPane, "trigger"));
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("pane"));
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});

    const QVariantList indefiniteModes{QVariantMap{{QStringLiteral("id"), QStringLiteral("never-timeout")},
                                                    {QStringLiteral("name"), QStringLiteral("Never timeout")},
                                                    {QStringLiteral("entryShortcut"), QStringLiteral("Ctrl+Shift+K")},
                                                    {QStringLiteral("timeoutMs"), 0},
                                                    {QStringLiteral("exitAfterAction"), false},
                                                    {QStringLiteral("activationPolicy"), QStringLiteral("replace")},
                                                    {QStringLiteral("bindings"), QVariantList{QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("X, Y")},
                                                                                                         {QStringLiteral("actionId"), QStringLiteral("terminal_ignore")}}}}}};
    QCOMPARE(fixture.settings.saveCustomKeyboardModes(indefiniteModes), QString{});
    QVERIFY(QMetaObject::invokeMethod(window, "enterCustomKeyboardMode", Q_ARG(QString, QStringLiteral("never-timeout")),
                                      Q_ARG(QString, QStringLiteral("replace"))));
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:never-timeout"));
    const QString historyBeforeIndefiniteSequence = left->historyText();
    QTest::keyClick(window, Qt::Key_X);
    QTest::qWait(1150);
    QCOMPARE(left->historyText(), historyBeforeIndefiniteSequence);
    QTest::keyClick(window, Qt::Key_Y);
    QTest::qWait(100);
    QCOMPARE(left->historyText(), historyBeforeIndefiniteSequence);
    QCOMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:never-timeout"));
    QVERIFY(QMetaObject::invokeMethod(window, "leaveKeyboardMode"));
    QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});

    const auto makeUnknownPolicyMode = [](const QString &id, const QString &name, const QString &entry, const QString &policy) {
        return QVariantMap{{QStringLiteral("id"), id},
                           {QStringLiteral("name"), name},
                           {QStringLiteral("entryShortcut"), entry},
                           {QStringLiteral("timeoutMs"), 0},
                           {QStringLiteral("exitAfterAction"), false},
                           {QStringLiteral("activationPolicy"), QStringLiteral("replace")},
                           {QStringLiteral("unknownKeyPolicy"), policy},
                           {QStringLiteral("bindings"), QVariantList{QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("X, Y")},
                                                                                {QStringLiteral("actionId"), QStringLiteral("terminal_ignore")}}}}};
    };
    const QVariantList unknownPolicyModes{QVariant{makeUnknownPolicyMode(QStringLiteral("unknown-beep"), QStringLiteral("Unknown Beep"), QStringLiteral("Ctrl+Alt+F5"), QStringLiteral("beep"))},
                                          QVariant{makeUnknownPolicyMode(QStringLiteral("unknown-ignore"), QStringLiteral("Unknown Ignore"), QStringLiteral("Ctrl+Alt+F6"), QStringLiteral("ignore"))},
                                          QVariant{makeUnknownPolicyMode(QStringLiteral("unknown-end"), QStringLiteral("Unknown End"), QStringLiteral("Ctrl+Alt+F7"), QStringLiteral("end"))},
                                          QVariant{makeUnknownPolicyMode(QStringLiteral("unknown-pass"), QStringLiteral("Unknown Pass"), QStringLiteral("Ctrl+Alt+F8"), QStringLiteral("passthrough"))},
                                          QVariant{makeUnknownPolicyMode(QStringLiteral("unknown-pass-end"), QStringLiteral("Unknown Pass and End"), QStringLiteral("Ctrl+Alt+F9"), QStringLiteral("passthrough_and_end"))}};
    QCOMPARE(fixture.settings.saveCustomKeyboardModes(unknownPolicyModes), QString{});
    const auto verifyUnknownPolicy = [&](const QString &id, bool passesToTerminal, bool exitsMode) {
        QVERIFY(QMetaObject::invokeMethod(window, "enterCustomKeyboardMode", Q_ARG(QString, id), Q_ARG(QString, QStringLiteral("replace"))));
        QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + id);
        const QString before = left->historyText();
        QTest::keyClick(window, Qt::Key_Z);
        if (passesToTerminal)
            QTRY_VERIFY(left->historyText().size() > before.size());
        else
            QTest::qWait(50);
        QCOMPARE(left->historyText().size() > before.size(), passesToTerminal);
        if (exitsMode)
            QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});
        else
            QCOMPARE(window->property("activeKeyboardMode").toString(), QStringLiteral("custom:") + id);
        if (!exitsMode) {
            QVERIFY(QMetaObject::invokeMethod(window, "leaveKeyboardMode"));
            QTRY_COMPARE(window->property("activeKeyboardMode").toString(), QString{});
        }
    };
    verifyUnknownPolicy(QStringLiteral("unknown-beep"), false, false);
    verifyUnknownPolicy(QStringLiteral("unknown-ignore"), false, false);
    verifyUnknownPolicy(QStringLiteral("unknown-end"), false, true);
    verifyUnknownPolicy(QStringLiteral("unknown-pass"), true, false);
    verifyUnknownPolicy(QStringLiteral("unknown-pass-end"), true, true);
    model->closeAll(true);
    QTRY_COMPARE(fixture.windows.count(), 0);
}

// Closing a pane with its button keeps the other terminal and window open.
void ApplicationTest::closePaneButton_data()
{
    QTest::addColumn<bool>("closeActive");
    QTest::addColumn<bool>("confirmRunning");
    QTest::newRow("active") << true << true;
    QTest::newRow("inactive") << false << true;
    QTest::newRow("active-without-confirmation") << true << false;
    QTest::newRow("inactive-without-confirmation") << false << false;
}

void ApplicationTest::closePaneButton()
{
    QFETCH(bool, closeActive);
    QFETCH(bool, confirmRunning);
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    fixture.settings.setConfirmCloseRunning(confirmRunning);
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *model = fixture.windows.sessions(window);
    auto *tab = model->currentTab();
    QPointer<TerminalSession> left{model->currentSession()};
    QTRY_COMPARE(left->state(), Session::State::Running);
    QTest::keyClick(window, Qt::Key_ParenLeft, Qt::ControlModifier);
    QTRY_COMPARE(tab->paneCount(), 2);
    QPointer<TerminalSession> right{model->currentSession()};
    QTRY_COMPARE(right->state(), Session::State::Running);
    QPointer<TerminalSession> closing{closeActive ? right : left};
    QPointer<TerminalSession> survivor{closeActive ? left : right};
    const auto pid = survivor->processId();
    auto *content = fixture.windows.paneContent(tab->paneForSession(closing));
    QVERIFY(content);
    auto *button = content->findChild<QQuickItem *>(QStringLiteral("paneCloseButton"));
    QVERIFY(button);
    QTRY_VERIFY(button->isVisible() && button->width() > 0);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, button->mapToScene(QPointF{button->width() / 2, button->height() / 2}).toPoint());
    QVERIFY(window && window->isVisible());
    QCOMPARE(fixture.windows.count(), 1);
    QTRY_COMPARE(tab->paneCount(), 1);
    QTRY_VERIFY(closing.isNull());
    QCOMPARE(model->currentSession(), survivor.data());
    QCOMPARE(survivor->processId(), pid);
    QVERIFY(survivor->isActive());
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    QCOMPARE(qobject_cast<TerminalView *>(window->activeFocusItem())->session(), survivor.data());
    typeText(window, "printf '\\nPANE_SURVIVED\\n'");
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(survivor->historyText().contains(QStringLiteral("\nPANE_SURVIVED\n")));
    model->closeAll(true);
    QTRY_COMPARE(fixture.windows.count(), 0);
    QTRY_VERIFY(window.isNull());
    QTRY_VERIFY(survivor.isNull());
}

// A detached session keeps its process and history and accepts input after its original window closes.
void ApplicationTest::detachPreservesSession()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    auto options = fixture.shell();
    QPointer<QQuickWindow> first{fixture.windows.launch(options)};
    QVERIFY(first);
    QVERIFY(QTest::qWaitForWindowExposed(first));
    auto *source = fixture.windows.sessions(first);
    QVERIFY(source);
    QTRY_VERIFY(source->currentSession()->isActive());
    QPointer<TerminalSession> original{source->currentSession()};
    original->send("printf '\\nBEFORE_DETACH\\n'\n");
    QTRY_VERIFY(original->historyText().contains(QStringLiteral("\nBEFORE_DETACH\n")));
    const auto pid = original->processId();

    options.newTab = true;
    QCOMPARE(fixture.windows.launch(options), first.data());
    QCOMPARE(source->count(), 2);
    source->detachTab(0);
    QTRY_COMPARE(fixture.windows.count(), 2);
    QCOMPARE(source->count(), 1);
    QQuickWindow *detached{nullptr};

    const auto windows = QGuiApplication::allWindows();

    for (auto *window : windows) {
        auto *quick = qobject_cast<QQuickWindow *>(window);

        if (quick && quick != first && fixture.windows.sessions(quick)) {
            detached = quick;
            break;
        }
    }

    QVERIFY(detached);
    QVERIFY(QTest::qWaitForWindowExposed(detached));
    auto *destination = fixture.windows.sessions(detached);
    QCOMPARE(destination->currentSession(), original.data());
    QCOMPARE(original->processId(), pid);
    QVERIFY(original->historyText().contains(QStringLiteral("\nBEFORE_DETACH\n")));
    source->closeAll(true);
    QTRY_COMPARE(fixture.windows.count(), 1);
    QVERIFY(original->sendInput(QStringLiteral("printf '\\nAFTER_DETACH\\n'\n")));
    QTRY_VERIFY(original->historyText().contains(QStringLiteral("\nAFTER_DETACH\n")));

    destination->closeAll(true);
    QTRY_COMPARE(fixture.windows.count(), 0);
    QTRY_VERIFY(original.isNull());
}

int main(int argc, char **argv)
{
    QTemporaryDir directory{QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/applicationtest-XXXXXX")};

    if (!directory.isValid()) {
        return 1;
    }

    qputenv("XDG_CONFIG_HOME", QFile::encodeName(directory.path()));
    qputenv("XDG_DATA_HOME", QFile::encodeName(directory.filePath(QStringLiteral("data"))));
    qputenv("XDG_STATE_HOME", QFile::encodeName(directory.filePath(QStringLiteral("state"))));
    qputenv("XDG_CACHE_HOME", QFile::encodeName(directory.filePath(QStringLiteral("cache"))));
    qputenv("SHELL", "/bin/sh");
    QQuickWindow::setDefaultAlphaBuffer(true);
    QApplication application{argc, argv};
    KirigamiAppDefaults::apply(&application);
    application.setQuitOnLastWindowClosed(false);
    KLocalizedString::setApplicationDomain("kwi");
    DesktopIntegration::initializeApplicationIcon();
    ApplicationTest test;

    return QTest::qExec(&test, argc, argv);
}

#include "applicationtest.moc"
