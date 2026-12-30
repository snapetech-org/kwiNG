// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "DesktopIntegration.h"
#include "Session.h"
#include "SettingsTestSupport.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "TerminalTab.h"
#include "TerminalView.h"
#include "WindowManager.h"
#include "settings/TerminalPaletteModel.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"
#include "ui/TextFormatting.h"

#include <KLocalizedString>
#include <KirigamiAppDefaults>
#include <QApplication>
#include <QByteArrayView>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QQuickWindow>
#include <QSignalBlocker>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QWindow>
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
    WindowManager windows{&settings, &presets, &palettes};
};

constexpr int TerminalFirstShortcutMode = 0;
constexpr int ApplicationFirstShortcutMode = 2;

// The paired benchmark copies these tests onto older revisions that may lack this setting.
void setShortcutModeIfSupported(TerminalSettings &settings, int mode)
{
    if (settings.metaObject()->indexOfProperty("shortcutMode") >= 0) {
        settings.setProperty("shortcutMode", mode);
    }
}
}

class ApplicationTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void keyboardTabsAndSearch();
    void inputMethodComposition();
    void keyboardPanes();
    void actionPicker();
    void startupStartsShellBeforeQml();
    void startupStartsRequestedCommandBeforeQml();
    void actionPickerFirstInput();
    void firstInputLatency();
    void firstShortcutLatency();
    void firstToolLatency();
    void firstSearchLatency();
    void secondWindowLatency();
    void secondWindowFirstShortcutLatency();
    void secondWindowActionsOnDemand();
    void presetActionsLoadAfterFirstFrame();
    void windowActionsLoadOnFirstUse();
    void keyToolBarLazyInitialization();
    void keyToolBarFirstUseLatency();
    void gettingStartedTour();
    void closePaneButton_data();
    void closePaneButton();
    void detachPreservesSession();
    void pastePreview_data();
    void pastePreview();
    void desktopWallpaperFallback();
    void desktopWallpaperPreferences();
    void desktopWallpaperReuse();
};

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
    QSignalSpy qmlWarnings{qmlEngine(window), &QQmlEngine::warnings};
    QVERIFY(qmlWarnings.isValid());
    QVERIFY(!window->findChild<QQuickItem *>(QStringLiteral("desktopWallpaper")));
    auto *settings = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(settings);
    QVERIFY(QMetaObject::invokeMethod(settings, "openWindow", Q_ARG(QString, QStringLiteral("appearance"))));
    QTRY_VERIFY(window->findChild<QQuickItem *>(QStringLiteral("desktopWallpaper")));
    QCOMPARE(qmlWarnings.size(), 0);
    QPointer<QQuickItem> wallpaper = window->findChild<QQuickItem *>(QStringLiteral("desktopWallpaper"));
    QVERIFY(!wallpaper->isVisible());

    fixture.settings.setUseDesktopWallpaper(true);
    QTRY_VERIFY(wallpaper->isVisible());
    fixture.settings.setUseDesktopWallpaper(false);
    QTRY_VERIFY(!wallpaper->isVisible());
    QVERIFY(wallpaper);
    QCOMPARE(qmlWarnings.size(), 0);

    auto *dialog = qobject_cast<QWindow *>(settings->property("configViewItem").value<QObject *>());
    QVERIFY(dialog);
    QVERIFY(dialog->close());
    QTRY_VERIFY(wallpaper.isNull());
    QCOMPARE(qmlWarnings.size(), 0);

    QVERIFY(QMetaObject::invokeMethod(settings, "openWindow", Q_ARG(QString, QStringLiteral("appearance"))));
    QTRY_COMPARE(settings->property("configViewItem").value<QObject *>(), dialog);
    QTRY_VERIFY(dialog->findChild<QQuickItem *>(QStringLiteral("desktopWallpaperSetting")));
    QVERIFY(dialog->close());
    QCOMPARE(qmlWarnings.size(), 0);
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
    const auto paletteEntry = [picker](const QString &objectName) {
        for (const auto &value : picker->property("entries").toList()) {
            const auto entry = value.toMap();
            const auto action = entry.value(QStringLiteral("action")).value<QObject *>();
            if (action && action->objectName() == objectName)
                return entry;
        }
        return QVariantMap{};
    };
    const auto reverseLastUsed = paletteEntry(QStringLiteral("lastUsedTabReverseAction"));
    QVERIFY(!reverseLastUsed.isEmpty());
    QVERIFY(!reverseLastUsed.value(QStringLiteral("available")).toBool());
    QVERIFY(reverseLastUsed.value(QStringLiteral("description")).toString().contains(QStringLiteral("Requires more than one tab")));
    const auto scrollDown = paletteEntry(QStringLiteral("scrollLineDownAction"));
    QVERIFY(!scrollDown.isEmpty());
    QVERIFY(scrollDown.value(QStringLiteral("available")).toBool());
    const auto firstNumberedTab = paletteEntry(QStringLiteral("switchToTab1Action"));
    QVERIFY(!firstNumberedTab.isEmpty());
    QVERIFY(firstNumberedTab.value(QStringLiteral("available")).toBool());
    for (int tabNumber = 2; tabNumber <= 9; ++tabNumber) {
        const auto numberedTab = paletteEntry(QStringLiteral("switchToTab%1Action").arg(tabNumber));
        QVERIFY2(!numberedTab.isEmpty(), qPrintable(QStringLiteral("Missing numbered tab action %1").arg(tabNumber)));
        QVERIFY(!numberedTab.value(QStringLiteral("available")).toBool());
        QVERIFY(numberedTab.value(QStringLiteral("description")).toString().contains(QStringLiteral("Open tab %1 first").arg(tabNumber)));
    }

    typeText(window, "new tab");
    QTRY_COMPARE(picker->property("text").toString(), QStringLiteral("new tab"));
    QTRY_VERIFY(picker->property("currentItem").value<QQuickItem *>());
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(sessions->count(), 2);
    QTRY_VERIFY(sessions->currentSession() != first);
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));

    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(picker->property("opened").toBool());
    const auto reverseLastUsedNowAvailable = paletteEntry(QStringLiteral("lastUsedTabReverseAction"));
    QVERIFY(!reverseLastUsedNowAvailable.isEmpty());
    QVERIFY(reverseLastUsedNowAvailable.value(QStringLiteral("available")).toBool());
    const auto secondNumberedTab = paletteEntry(QStringLiteral("switchToTab2Action"));
    QVERIFY(!secondNumberedTab.isEmpty());
    QVERIFY(secondNumberedTab.value(QStringLiteral("available")).toBool());
    typeText(window, "switch to tab 1");
    QTRY_VERIFY(picker->property("currentItem").value<QQuickItem *>());
    const auto tabResult = picker->property("currentItem").value<QQuickItem *>();
    const auto tabEntry = tabResult->property("modelData").toMap();
    const auto tabAction = tabEntry.value(QStringLiteral("action")).value<QObject *>();
    QVERIFY(tabAction);
    QCOMPARE(tabAction->objectName(), QStringLiteral("switchToTab1Action"));
    QVERIFY(tabEntry.value(QStringLiteral("available")).toBool());
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(sessions->currentIndex(), 0);
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));

    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(picker->property("opened").toBool());
    typeText(window, "scroll down one page");
    QTRY_VERIFY(picker->property("currentItem").value<QQuickItem *>());
    const auto currentResult = picker->property("currentItem").value<QQuickItem *>();
    const auto currentEntry = currentResult->property("modelData").toMap();
    const auto currentAction = currentEntry.value(QStringLiteral("action")).value<QObject *>();
    QVERIFY(currentAction);
    QCOMPARE(currentAction->objectName(), QStringLiteral("scrollPageDownAction"));
    QVERIFY(currentEntry.value(QStringLiteral("available")).toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));

    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(picker->property("opened").toBool());
    typeText(window, "no such action");
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    QCOMPARE(sessions->count(), 2);
}

// Terminal text and IME commits bypass deferred actions until the first shortcut.
void ApplicationTest::actionPickerFirstInput()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    setShortcutModeIfSupported(fixture.settings, TerminalFirstShortcutMode);
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);

    // Keep the window active while holding back the deferred first-frame callback.
    const QSignalBlocker blockFrameCallback{window};
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    auto *paneActionsLoader = window->findChild<QObject *>(QStringLiteral("paneActionsLoader"));
    QVERIFY(paneActionsLoader);
    QVERIFY(!paneActionsLoader->property("active").toBool());
    QVERIFY(!paneActionsLoader->property("item").value<QObject *>());
    auto *windowActionsLoader = window->findChild<QObject *>(QStringLiteral("windowActionsLoader"));
    QVERIFY(windowActionsLoader);
    QVERIFY(!windowActionsLoader->property("active").toBool());
    QVERIFY(!windowActionsLoader->property("item").value<QObject *>());

    auto *terminal = qobject_cast<TerminalView *>(window->activeFocusItem());
    QVERIFY(terminal);
    QTRY_VERIFY(terminal->inputMethodQuery(Qt::ImEnabled).toBool());
    QGuiApplication::inputMethod()->reset();
    auto *terminalSession = terminal->session();
    QVERIFY(terminalSession);
    QSignalSpy outputSpy{terminalSession, &Session::outputChunkReceived};
    QTest::keyClick(window, Qt::Key_Z);
    QTRY_VERIFY([&] {
        for (const auto &arguments : outputSpy) {
            if (arguments.size() == 1 && arguments.constFirst().toByteArray().contains('z'))
                return true;
        }
        return false;
    }());
    QVERIFY(!paneActionsLoader->property("active").toBool());
    QVERIFY(!paneActionsLoader->property("item").value<QObject *>());
    QVERIFY(!windowActionsLoader->property("active").toBool());
    QVERIFY(!windowActionsLoader->property("item").value<QObject *>());

    const QString composedText{QStringLiteral("é")};
    QInputMethodEvent preedit{composedText, {}};
    QVERIFY(QCoreApplication::sendEvent(window, &preedit));
    QVERIFY(!paneActionsLoader->property("active").toBool());
    QVERIFY(!paneActionsLoader->property("item").value<QObject *>());
    QVERIFY(!windowActionsLoader->property("active").toBool());
    QVERIFY(!windowActionsLoader->property("item").value<QObject *>());

    QInputMethodEvent commit;
    commit.setCommitString(QStringLiteral("printf '\\nIME_COMMITTED_é\\n'\n"));
    QVERIFY(QCoreApplication::sendEvent(window, &commit));
    const QByteArray committedMarker{QStringLiteral("IME_COMMITTED_é").toUtf8()};
    const auto observedOutput = [&] {
        QByteArray output;
        for (const auto &arguments : outputSpy) {
            if (arguments.size() == 1)
                output += arguments.constFirst().toByteArray();
        }
        return output;
    };
    QElapsedTimer echoWait;
    echoWait.start();
    while (!observedOutput().contains(committedMarker) && echoWait.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    const auto echoedOutput = observedOutput();
    QVERIFY2(echoedOutput.contains(committedMarker), qPrintable(QString::fromLatin1(echoedOutput.toHex(' '))));
    QVERIFY(!paneActionsLoader->property("active").toBool());
    QVERIFY(!paneActionsLoader->property("item").value<QObject *>());

    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("actionPicker")));
    auto *picker = window->findChild<QObject *>(QStringLiteral("actionPicker"));
    QTRY_VERIFY(picker->property("opened").toBool());
    QTRY_VERIFY(paneActionsLoader->property("item").value<QObject *>());
    QVERIFY(paneActionsLoader->property("item").value<QObject *>()->findChild<QObject *>(QStringLiteral("splitRightAction")));
    QTRY_VERIFY(windowActionsLoader->property("active").toBool());
    QTRY_VERIFY(windowActionsLoader->property("item").value<QObject *>());
    QVERIFY(windowActionsLoader->property("item").value<QObject *>()->findChild<QObject *>(QStringLiteral("newTabAction")));

    QVERIFY(QMetaObject::invokeMethod(picker, "close"));
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
    QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_COMPARE(fixture.windows.count(), 2);
    QQuickWindow *secondWindow{};
    QTRY_VERIFY([&] {
        for (auto *candidate : QGuiApplication::topLevelWindows()) {
            auto *quickWindow = qobject_cast<QQuickWindow *>(candidate);
            if (quickWindow && quickWindow != window && fixture.windows.sessions(quickWindow)) {
                secondWindow = quickWindow;
                return true;
            }
        }
        return false;
    }());
    auto *secondPaneActionsLoader = secondWindow->findChild<QObject *>(QStringLiteral("paneActionsLoader"));
    QVERIFY(secondPaneActionsLoader);
    QVERIFY(secondPaneActionsLoader->property("active").toBool());
    QVERIFY(secondPaneActionsLoader->property("item").value<QObject *>());
}

void ApplicationTest::startupStartsShellBeforeQml()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QVERIFY(fixture.presets.setDefaultPreset(QStringLiteral("Test shell")));

    QPointer<QQuickWindow> window{fixture.windows.launch({.startup = true})};
    QVERIFY(window);
    auto *sessions = fixture.windows.sessions(window);
    QVERIFY(sessions);
    auto *session = sessions->currentSession();
    QVERIFY(session);
    // Clean startup starts the PTY before synchronously constructing Main.qml.
    QCOMPARE(session->state(), Session::State::Starting);

    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    QTRY_VERIFY(session->isActive());
    QSignalSpy outputSpy{session, &Session::outputChunkReceived};
    typeText(window, "echo k01startupready");
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY([&] {
        for (const auto &arguments : outputSpy) {
            if (arguments.size() == 1 && arguments.constFirst().toByteArray().contains("k01startupready")) {
                return true;
            }
        }
        return false;
    }());
}

void ApplicationTest::startupStartsRequestedCommandBeforeQml()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());

    LaunchOptions options{};
    options.startup = true;
    options.launch.command = QStringList{QStringLiteral("/bin/sh"), QStringLiteral("-i")};
    QPointer<QQuickWindow> window{fixture.windows.launch(options)};
    QVERIFY(window);
    auto *sessions = fixture.windows.sessions(window);
    QVERIFY(sessions);
    auto *session = sessions->currentSession();
    QVERIFY(session);
    // Explicit CLI commands use the same pre-QML start path as a plain shell.
    QCOMPARE(session->state(), Session::State::Starting);
    QTRY_VERIFY(session->isActive());
}

// Measure first terminal text with deferred action setup held behind the frame callback.
void ApplicationTest::firstInputLatency()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    setShortcutModeIfSupported(fixture.settings, TerminalFirstShortcutMode);
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);

    const QSignalBlocker blockFrameCallback{window};
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *terminal = qobject_cast<TerminalView *>(window->activeFocusItem());
    QVERIFY(terminal);
    auto *terminalSession = terminal->session();
    QVERIFY(terminalSession);
    QTRY_COMPARE_WITH_TIMEOUT(terminalSession->state(), Session::State::Running, 5000);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);

    auto *paneActionsLoader = window->findChild<QObject *>(QStringLiteral("paneActionsLoader"));
    QVERIFY(paneActionsLoader);
    QVERIFY(!paneActionsLoader->property("active").toBool());
    QVERIFY(!paneActionsLoader->property("item").value<QObject *>());

    QByteArray output;
    bool received{};
    QEventLoop replyLoop;
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, &replyLoop, &QEventLoop::quit);
    connect(terminalSession, &Session::outputChunkReceived, &replyLoop, [&](const QByteArray &chunk) {
        output += chunk;
        if (output.contains('z')) {
            received = true;
            replyLoop.quit();
        }
    });

    QElapsedTimer timer;
    timer.start();
    QTest::keyClick(window, Qt::Key_Z);
    if (!received) {
        timeout.start(5000);
        replyLoop.exec();
    }
    QVERIFY(received);
    if (qEnvironmentVariableIsSet("KWI_FIRST_INPUT_BENCHMARK")) {
        qInfo().noquote() << QStringLiteral("kwing-first-input latency_ms=%1").arg(timer.nsecsElapsed() / 1'000'000.0, 0, 'f', 3);
    }
}

// Measure the first shortcut while deferred action setup is held behind the frame callback.
void ApplicationTest::firstShortcutLatency()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    setShortcutModeIfSupported(fixture.settings, TerminalFirstShortcutMode);
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);

    const QSignalBlocker blockFrameCallback{window};
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));

    auto *paneActionsLoader = window->findChild<QObject *>(QStringLiteral("paneActionsLoader"));
    QVERIFY(paneActionsLoader);
    QVERIFY(!paneActionsLoader->property("active").toBool());
    QVERIFY(!paneActionsLoader->property("item").value<QObject *>());

    QElapsedTimer timer;
    timer.start();
    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);

    QObject *picker{};
    QTRY_VERIFY([&] {
        picker = window->findChild<QObject *>(QStringLiteral("actionPicker"));
        return picker && picker->property("opened").toBool();
    }());
    const double pickerOpenedMs = timer.nsecsElapsed() / 1'000'000.0;
    if (qEnvironmentVariableIsSet("KWI_FIRST_SHORTCUT_BENCHMARK")) {
        qInfo().noquote() << QStringLiteral("kwing-first-shortcut latency_ms=%1").arg(pickerOpenedMs, 0, 'f', 3);
    }

    auto *windowActionsLoader = window->findChild<QObject *>(QStringLiteral("windowActionsLoader"));
    if (windowActionsLoader) {
        QTRY_VERIFY(windowActionsLoader->property("active").toBool());
        QTRY_VERIFY(windowActionsLoader->property("item").value<QObject *>());
    }
    QTRY_VERIFY(paneActionsLoader->property("active").toBool());
    QTRY_VERIFY(paneActionsLoader->property("item").value<QObject *>());
    const double actionsReadyMs = timer.nsecsElapsed() / 1'000'000.0;
    if (qEnvironmentVariableIsSet("KWI_FIRST_SHORTCUT_BENCHMARK")) {
        qInfo().noquote() << QStringLiteral("kwing-first-shortcut-ready latency_ms=%1").arg(actionsReadyMs, 0, 'f', 3);
    }
}

// Measure the first on-demand settings module becoming visible after startup.
void ApplicationTest::firstToolLatency()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));

    auto *settings = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(settings);
    QVERIFY(!settings->property("active").toBool());
    QVERIFY(!settings->property("configViewItem").value<QObject *>());

    QElapsedTimer timer;
    timer.start();
    QVERIFY(QMetaObject::invokeMethod(window, "openSettings", Q_ARG(QString, QStringLiteral("appearance"))));

    QTRY_VERIFY(settings->property("active").toBool());
    QTRY_VERIFY(settings->property("configViewItem").value<QObject *>());
    auto *toolWindow = qobject_cast<QQuickWindow *>(settings->property("configViewItem").value<QObject *>());
    QVERIFY(toolWindow);
    QTRY_VERIFY(toolWindow->isVisible());
    QTRY_VERIFY(toolWindow->findChild<QQuickItem *>(QStringLiteral("appearanceSettings")));
    auto *appearancePage = toolWindow->findChild<QQuickItem *>(QStringLiteral("appearanceSettings"));
    QTRY_VERIFY(appearancePage->isVisible());

    if (qEnvironmentVariableIsSet("KWI_FIRST_TOOL_BENCHMARK")) {
        qInfo().noquote() << QStringLiteral("kwing-first-tool latency_ms=%1").arg(timer.nsecsElapsed() / 1'000'000.0, 0, 'f', 3);
    }
    QVERIFY(toolWindow->close());
    QTRY_VERIFY(!settings->property("configViewItem").value<QObject *>());
}

// Measure the first Find request until the search field is ready for typing.
void ApplicationTest::firstSearchLatency()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));

    auto *findBarLoader = window->findChild<QObject *>(QStringLiteral("terminalSearchBarLoader"));
    if (findBarLoader) {
        QVERIFY(!findBarLoader->property("active").toBool());
        QVERIFY(!window->findChild<QObject *>(QStringLiteral("findField")));
    }

    QElapsedTimer timer;
    timer.start();
    QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);

    QObject *findField{};
    QTRY_VERIFY([&] {
        findField = window->findChild<QObject *>(QStringLiteral("findField"));
        return findField;
    }());
    QTRY_VERIFY(window->activeFocusItem() == qobject_cast<QQuickItem *>(findField));

    if (qEnvironmentVariableIsSet("KWI_FIRST_SEARCH_BENCHMARK")) {
        qInfo().noquote() << QStringLiteral("kwing-first-search latency_ms=%1").arg(timer.nsecsElapsed() / 1'000'000.0, 0, 'f', 3);
    }
}

// Measure a second window's app-internal first frame after the shared manager is warm.
void ApplicationTest::secondWindowLatency()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> firstWindow{fixture.windows.launch(fixture.shell())};
    QVERIFY(firstWindow);
    QVERIFY(QTest::qWaitForWindowExposed(firstWindow));
    firstWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(firstWindow));
    QTRY_VERIFY(qobject_cast<TerminalView *>(firstWindow->activeFocusItem()));
    QTRY_VERIFY(firstWindow->property("terminalActionsEnabled").toBool());

    QElapsedTimer timer;
    timer.start();
    QPointer<QQuickWindow> secondWindow{fixture.windows.launch(fixture.shell())};
    QVERIFY(secondWindow);
    QVERIFY(secondWindow != firstWindow);
    QTRY_COMPARE(fixture.windows.count(), 2);
    QSignalSpy frameSpy{secondWindow, &QQuickWindow::frameSwapped};
    QTRY_VERIFY_WITH_TIMEOUT(frameSpy.count() > 0, 5000);
    const double frameLatencyMs = timer.nsecsElapsed() / 1'000'000.0;

    auto *secondSessions = fixture.windows.sessions(secondWindow);
    QVERIFY(secondSessions);
    QTRY_COMPARE(secondSessions->count(), 1);
    QTRY_VERIFY(secondWindow->property("terminalActionsEnabled").toBool());
    auto *windowActionsLoader = secondWindow->findChild<QObject *>(QStringLiteral("windowActionsLoader"));
    if (windowActionsLoader) {
        QTRY_VERIFY(windowActionsLoader->property("active").toBool());
        QTRY_VERIFY(windowActionsLoader->property("item").value<QObject *>());
    }
    auto *paneActionsLoader = secondWindow->findChild<QObject *>(QStringLiteral("paneActionsLoader"));
    QVERIFY(paneActionsLoader);
    QTRY_VERIFY(paneActionsLoader->property("active").toBool());
    QTRY_VERIFY(paneActionsLoader->property("item").value<QObject *>());
    if (qEnvironmentVariableIsSet("KWI_SECOND_WINDOW_BENCHMARK")) {
        qInfo().noquote() << QStringLiteral("kwing-second-window latency_ms=%1").arg(frameLatencyMs, 0, 'f', 3);
    }
}

// Measure a second window's first shortcut while its frame callback is held.
void ApplicationTest::secondWindowFirstShortcutLatency()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> firstWindow{fixture.windows.launch(fixture.shell())};
    QVERIFY(firstWindow);
    QVERIFY(QTest::qWaitForWindowExposed(firstWindow));
    firstWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(firstWindow));
    QTRY_VERIFY(qobject_cast<TerminalView *>(firstWindow->activeFocusItem()));
    QTRY_VERIFY(firstWindow->property("terminalActionsEnabled").toBool());

    auto *firstPaneActionsLoader = firstWindow->findChild<QObject *>(QStringLiteral("paneActionsLoader"));
    QVERIFY(firstPaneActionsLoader);
    auto *firstWindowActionsLoader = firstWindow->findChild<QObject *>(QStringLiteral("windowActionsLoader"));
    QVERIFY(firstWindowActionsLoader);
    QVERIFY(!firstPaneActionsLoader->property("item").value<QObject *>());
    QVERIFY(!firstWindowActionsLoader->property("item").value<QObject *>());

    QTest::keyClick(firstWindow, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    auto *firstPicker = firstWindow->findChild<QObject *>(QStringLiteral("actionPicker"));
    QTRY_VERIFY(firstPicker && firstPicker->property("opened").toBool());
    QTRY_VERIFY(firstPaneActionsLoader->property("item").value<QObject *>());
    QTRY_VERIFY(firstWindowActionsLoader->property("item").value<QObject *>());
    QVERIFY(QMetaObject::invokeMethod(firstPicker, "close"));
    QTRY_VERIFY(firstWindow->property("terminalActionsEnabled").toBool());

    QPointer<QQuickWindow> secondWindow{fixture.windows.launch(fixture.shell())};
    QVERIFY(secondWindow);
    QVERIFY(secondWindow != firstWindow);
    const QSignalBlocker blockFrameCallback{secondWindow};
    QVERIFY(QTest::qWaitForWindowExposed(secondWindow));
    secondWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(secondWindow));
    QTRY_VERIFY(qobject_cast<TerminalView *>(secondWindow->activeFocusItem()));
    QTRY_VERIFY(secondWindow->property("terminalActionsEnabled").toBool());

    QElapsedTimer timer;
    timer.start();
    QTest::keyClick(secondWindow, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);

    QObject *picker{};
    QTRY_VERIFY([&] {
        picker = secondWindow->findChild<QObject *>(QStringLiteral("actionPicker"));
        return picker && picker->property("opened").toBool();
    }());
    const double pickerOpenedMs = timer.nsecsElapsed() / 1'000'000.0;
    if (qEnvironmentVariableIsSet("KWI_SECOND_WINDOW_FIRST_SHORTCUT_BENCHMARK")) {
        qInfo().noquote() << QStringLiteral("kwing-second-window-first-shortcut latency_ms=%1").arg(pickerOpenedMs, 0, 'f', 3);
    }

    auto *windowActionsLoader = secondWindow->findChild<QObject *>(QStringLiteral("windowActionsLoader"));
    if (windowActionsLoader) {
        QTRY_VERIFY(windowActionsLoader->property("active").toBool());
        QTRY_VERIFY(windowActionsLoader->property("item").value<QObject *>());
    }
    auto *paneActionsLoader = secondWindow->findChild<QObject *>(QStringLiteral("paneActionsLoader"));
    QVERIFY(paneActionsLoader);
    QTRY_VERIFY(paneActionsLoader->property("active").toBool());
    QTRY_VERIFY(paneActionsLoader->property("item").value<QObject *>());
    const double actionsReadyMs = timer.nsecsElapsed() / 1'000'000.0;
    if (qEnvironmentVariableIsSet("KWI_SECOND_WINDOW_FIRST_SHORTCUT_BENCHMARK")) {
        qInfo().noquote() << QStringLiteral("kwing-second-window-first-shortcut-ready latency_ms=%1").arg(actionsReadyMs, 0, 'f', 3);
    }
}

// Keep per-window action objects deferred until the second window has rendered or receives input.
void ApplicationTest::secondWindowActionsOnDemand()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> firstWindow{fixture.windows.launch(fixture.shell())};
    QVERIFY(firstWindow);
    const QSignalBlocker firstFrameCallback{firstWindow};
    QVERIFY(QTest::qWaitForWindowExposed(firstWindow));
    firstWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(firstWindow));
    QTRY_VERIFY(qobject_cast<TerminalView *>(firstWindow->activeFocusItem()));
    auto *firstWindowActionsLoader = firstWindow->findChild<QObject *>(QStringLiteral("windowActionsLoader"));
    QVERIFY(firstWindowActionsLoader);
    QVERIFY(!firstWindowActionsLoader->property("item").value<QObject *>());

    QPointer<QQuickWindow> secondWindow{fixture.windows.launch(fixture.shell())};
    QVERIFY(secondWindow);
    QVERIFY(secondWindow != firstWindow);
    const QSignalBlocker blockFrameCallback{secondWindow};
    QVERIFY(QTest::qWaitForWindowExposed(secondWindow));
    secondWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(secondWindow));
    QTRY_VERIFY(qobject_cast<TerminalView *>(secondWindow->activeFocusItem()));
    QTRY_VERIFY(secondWindow->property("terminalActionsEnabled").toBool());

    auto *windowActionsLoader = secondWindow->findChild<QObject *>(QStringLiteral("windowActionsLoader"));
    QVERIFY(windowActionsLoader);
    QVERIFY(!windowActionsLoader->property("active").toBool());
    QVERIFY(!windowActionsLoader->property("item").value<QObject *>());
    QVERIFY(!secondWindow->findChild<QObject *>(QStringLiteral("switchToTab1Action")));
    auto *presetActionsLoader = secondWindow->findChild<QObject *>(QStringLiteral("presetActionsLoader"));
    QVERIFY(presetActionsLoader);
    QVERIFY(!presetActionsLoader->property("active").toBool());
    QVERIFY(!presetActionsLoader->property("item").value<QObject *>());
    auto *paneActionsLoader = secondWindow->findChild<QObject *>(QStringLiteral("paneActionsLoader"));
    QVERIFY(paneActionsLoader);
    QVERIFY(!paneActionsLoader->property("active").toBool());
    QVERIFY(!paneActionsLoader->property("item").value<QObject *>());

    firstWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(firstWindow));
    QTest::keyClick(firstWindow, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    auto *firstPicker = firstWindow->findChild<QObject *>(QStringLiteral("actionPicker"));
    QTRY_VERIFY(firstPicker && firstPicker->property("opened").toBool());
    QTRY_VERIFY(firstWindowActionsLoader->property("item").value<QObject *>());
    QVERIFY(!windowActionsLoader->property("item").value<QObject *>());
    QVERIFY(!presetActionsLoader->property("item").value<QObject *>());
    QVERIFY(!paneActionsLoader->property("item").value<QObject *>());

    QTest::keyClick(firstWindow, Qt::Key_Escape);
    QTRY_VERIFY(!firstPicker->property("opened").toBool());
    QTRY_VERIFY(firstWindow->property("terminalActionsEnabled").toBool());
    secondWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(secondWindow));

    QTest::keyClick(secondWindow, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    auto *picker = secondWindow->findChild<QObject *>(QStringLiteral("actionPicker"));
    QTRY_VERIFY(picker && picker->property("opened").toBool());
    QTRY_VERIFY(windowActionsLoader->property("item").value<QObject *>());
    auto *windowActions = windowActionsLoader->property("item").value<QObject *>();
    QVERIFY(windowActions);
    QTRY_VERIFY(windowActions->findChild<QObject *>(QStringLiteral("switchToTab1Action")));
    QTRY_VERIFY(paneActionsLoader->property("item").value<QObject *>());
    QTRY_VERIFY(presetActionsLoader->property("active").toBool());
    QTRY_VERIFY(presetActionsLoader->property("item").value<QObject *>());
}

void ApplicationTest::presetActionsLoadAfterFirstFrame()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    auto *presetActionsLoader = window->findChild<QObject *>(QStringLiteral("presetActionsLoader"));
    QVERIFY(presetActionsLoader);
    QVERIFY(!presetActionsLoader->property("active").toBool());

    QSignalSpy frameSpy{window, &QQuickWindow::frameSwapped};
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTRY_VERIFY_WITH_TIMEOUT(frameSpy.count() > 0, 5000);
    QTRY_VERIFY(presetActionsLoader->property("active").toBool());
    QVERIFY(presetActionsLoader->property("item").value<QObject *>());
}

void ApplicationTest::windowActionsLoadOnFirstUse()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);

    auto *windowActionsLoader = window->findChild<QObject *>(QStringLiteral("windowActionsLoader"));
    QVERIFY(windowActionsLoader);
    QVERIFY(!windowActionsLoader->property("active").toBool());
    QVERIFY(!windowActionsLoader->property("item").value<QObject *>());

    QSignalSpy frameSpy{window, &QQuickWindow::frameSwapped};
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QTRY_VERIFY_WITH_TIMEOUT(frameSpy.count() > 0, 5000);
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    QVERIFY(!windowActionsLoader->property("active").toBool());
    QVERIFY(!windowActionsLoader->property("item").value<QObject *>());

    auto *terminal = qobject_cast<TerminalView *>(window->activeFocusItem());
    QVERIFY(terminal);
    QSignalSpy outputSpy{terminal->session(), &Session::outputChunkReceived};
    QTest::keyClick(window, Qt::Key_Z);
    QTRY_VERIFY([&] {
        for (const auto &arguments : outputSpy) {
            if (arguments.size() == 1 && arguments.constFirst().toByteArray().contains('z'))
                return true;
        }
        return false;
    }());
    QVERIFY(!windowActionsLoader->property("active").toBool());
    QVERIFY(!windowActionsLoader->property("item").value<QObject *>());

    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    QObject *picker{};
    QTRY_VERIFY_WITH_TIMEOUT([&] {
        picker = window->findChild<QObject *>(QStringLiteral("actionPicker"));
        return picker && picker->property("opened").toBool();
    }(), 5000);
    QTRY_VERIFY(windowActionsLoader->property("active").toBool());
    QTRY_VERIFY(windowActionsLoader->property("item").value<QObject *>());
    QVERIFY(windowActionsLoader->property("item").value<QObject *>()->findChild<QObject *>(QStringLiteral("newTabAction")));
}

void ApplicationTest::keyToolBarLazyInitialization()
{
    ApplicationFixture fixture;
    fixture.settings.setShowKeyToolBar(false);
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));

    auto *loader = window->findChild<QObject *>(QStringLiteral("terminalKeyToolBarLoader"));
    QVERIFY(loader);
    QVERIFY(!loader->property("active").toBool());
    QVERIFY(!loader->property("item").value<QObject *>());
    const bool dynamicallyLoaded = loader->property("sourceComponent").isNull();
    if (dynamicallyLoaded)
        QVERIFY(loader->property("source").toUrl().isEmpty());

    fixture.settings.setShowKeyToolBar(true);
    QTRY_VERIFY(loader->property("active").toBool());
    if (dynamicallyLoaded)
        QTRY_VERIFY(!loader->property("source").toUrl().isEmpty());
    QTRY_VERIFY(loader->property("item").value<QObject *>());
    QCOMPARE(loader->property("item").value<QObject *>()->objectName(), QStringLiteral("terminalKeyToolBar"));

    fixture.settings.setShowKeyToolBar(false);
    QTRY_VERIFY(!loader->property("active").toBool());
    QTRY_VERIFY(!loader->property("item").value<QObject *>());

    fixture.settings.setShowKeyToolBar(true);
    QTRY_VERIFY(loader->property("active").toBool());
    QTRY_VERIFY(loader->property("item").value<QObject *>());
    QCOMPARE(loader->property("item").value<QObject *>()->objectName(), QStringLiteral("terminalKeyToolBar"));

    fixture.settings.setShowKeyToolBar(false);
    QTRY_VERIFY(!loader->property("active").toBool());
    QTRY_VERIFY(!loader->property("item").value<QObject *>());
}

void ApplicationTest::keyToolBarFirstUseLatency()
{
    ApplicationFixture fixture;
    fixture.settings.setShowKeyToolBar(false);
    QVERIFY(fixture.prepareShell());
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));

    auto *loader = window->findChild<QObject *>(QStringLiteral("terminalKeyToolBarLoader"));
    QVERIFY(loader);
    QVERIFY(!loader->property("active").toBool());
    QVERIFY(loader->property("source").toUrl().isEmpty());
    QVERIFY(!loader->property("item").value<QObject *>());

    bool toolbarFrameSwapped = false;
    const auto frameConnection = connect(window, &QQuickWindow::frameSwapped, window, [&] {
        auto *toolbar = qobject_cast<QQuickItem *>(loader->property("item").value<QObject *>());
        if (toolbar && toolbar->isVisible())
            toolbarFrameSwapped = true;
    });

    QElapsedTimer timer;
    timer.start();
    fixture.settings.setShowKeyToolBar(true);
    QTRY_VERIFY(loader->property("active").toBool());
    QTRY_VERIFY(loader->property("item").value<QObject *>());
    auto *toolbar = qobject_cast<QQuickItem *>(loader->property("item").value<QObject *>());
    QVERIFY(toolbar);
    QCOMPARE(toolbar->objectName(), QStringLiteral("terminalKeyToolBar"));
    QTRY_VERIFY(toolbar->isVisible());
    QTRY_VERIFY(toolbarFrameSwapped);
    if (qEnvironmentVariableIsSet("KWI_KEY_TOOLBAR_BENCHMARK")) {
        qInfo().noquote() << QStringLiteral("kwing-first-key-toolbar latency_ms=%1")
                                 .arg(timer.nsecsElapsed() / 1'000'000.0, 0, 'f', 3);
    }
    disconnect(frameConnection);

    fixture.settings.setShowKeyToolBar(false);
    QTRY_VERIFY(!loader->property("active").toBool());
    QTRY_VERIFY(!loader->property("item").value<QObject *>());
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

    // The first shortcut initializes window actions now that the startup frame no longer does.
    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    auto *picker = window->findChild<QObject *>(QStringLiteral("actionPicker"));
    QTRY_VERIFY(picker && picker->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(picker, "close"));
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());

    auto *windowActionsLoader = window->findChild<QObject *>(QStringLiteral("windowActionsLoader"));
    QVERIFY(windowActionsLoader);
    QTRY_VERIFY(windowActionsLoader->property("item").value<QObject *>());
    auto *action = window->findChild<QObject *>(QStringLiteral("gettingStartedAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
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
    setShortcutModeIfSupported(fixture.settings, ApplicationFirstShortcutMode);
    QPointer<QQuickWindow> window{fixture.windows.launch(fixture.shell())};
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *sessions = fixture.windows.sessions(window);
    QVERIFY(sessions);
    QTRY_VERIFY(sessions->currentSession()->isActive());
    auto *findBarLoader = window->findChild<QObject *>(QStringLiteral("terminalSearchBarLoader"));
    QVERIFY(findBarLoader);
    QVERIFY(!findBarLoader->property("active").toBool());
    QVERIFY(!window->findChild<QObject *>(QStringLiteral("terminalSearchBar")));
    QPointer<TerminalSession> first{sessions->currentSession()};
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    auto *view = qobject_cast<TerminalView *>(window->activeFocusItem());
    QCOMPARE(view->session(), first.data());

    typeText(window, "printf '\\nKEYBOARD_READY\\n'");
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(first->historyText().contains(QStringLiteral("\nKEYBOARD_READY\n")));

    QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(window->activeFocusItem() && window->activeFocusItem() != view);
    QTRY_VERIFY(findBarLoader->property("active").toBool());
    QVERIFY(window->findChild<QObject *>(QStringLiteral("terminalSearchBar")));
    typeText(window, "KEYBOARD_READY");
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(view->searchMatchCount() > 0);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_COMPARE(window->activeFocusItem(), view);
    QCOMPARE(view->searchMatchCount(), -1);
    QVERIFY(findBarLoader->property("active").toBool());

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

// IME preedit stays out of the PTY until commit, and cursor offsets snap to grapheme boundaries.
void ApplicationTest::inputMethodComposition()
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
    auto *session = sessions->currentSession();
    QVERIFY(session);
    QTRY_COMPARE(session->state(), Session::State::Running);
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    auto *terminal = qobject_cast<TerminalView *>(window->activeFocusItem());
    QVERIFY(terminal);
    QCOMPARE(terminal->session(), session);
    QVERIFY(terminal->inputMethodQuery(Qt::ImEnabled).toBool());

    const QRectF initialCaret{terminal->inputMethodQuery(Qt::ImCursorRectangle).toRectF()};
    const QString preedit{QStringLiteral("e\u0301界")};
    QInputMethodEvent insideCombiningCluster{
        preedit,
        {{QInputMethodEvent::Cursor, 1, 1, {}}},
    };
    QVERIFY(QCoreApplication::sendEvent(terminal, &insideCombiningCluster));
    QCOMPARE(terminal->inputMethodQuery(Qt::ImCursorRectangle).toRectF().x(), initialCaret.x());
    QVERIFY(!session->historyText().contains(preedit));

    QInputMethodEvent atWideGrapheme{
        preedit,
        {{QInputMethodEvent::Cursor, 2, 1, {}}},
    };
    QVERIFY(QCoreApplication::sendEvent(terminal, &atWideGrapheme));
    const QRectF wideGraphemeCaret{terminal->inputMethodQuery(Qt::ImCursorRectangle).toRectF()};
    QVERIFY(wideGraphemeCaret.x() > initialCaret.x());

    QInputMethodEvent cancelPreedit;
    QVERIFY(QCoreApplication::sendEvent(terminal, &cancelPreedit));
    QCOMPARE(terminal->inputMethodQuery(Qt::ImCursorRectangle).toRectF().x(), initialCaret.x());

    QInputMethodEvent commit;
    commit.setCommitString(QStringLiteral("printf '\\nIME_COMMITTED_日本語\\n'\n"));
    QVERIFY(QCoreApplication::sendEvent(terminal, &commit));
    QTRY_VERIFY(session->historyText().contains(QStringLiteral("IME_COMMITTED_日本語")));

    sessions->closeAll(true);
    QTRY_COMPARE(fixture.windows.count(), 0);
}

// Pane shortcuts route input and search to the focused terminal and don't interfere with other panes.
void ApplicationTest::keyboardPanes()
{
    ApplicationFixture fixture;
    QVERIFY(fixture.prepareShell());
    setShortcutModeIfSupported(fixture.settings, ApplicationFirstShortcutMode);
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
    setShortcutModeIfSupported(fixture.settings, ApplicationFirstShortcutMode);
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
