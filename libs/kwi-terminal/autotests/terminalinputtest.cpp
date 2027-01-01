// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "Frame.h"
#include "ProcessTestSupport.h"
#include "Session.h"
#include "Terminal.h"
#include "TerminalView.h"

#include <KLocalizedString>
#include <KShell>
#include <KUrlMimeData>
#include <QByteArray>
#include <QChar>
#include <QClipboard>
#include <QCoreApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QIODevice>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QLatin1Char>
#include <QList>
#include <QMimeData>
#include <QMouseEvent>
#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRectF>
#include <QScopeGuard>
#include <QShortcut>
#include <QSignalSpy>
#include <QSizeF>
#include <QString>
#include <QStringLiteral>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QWheelEvent>
#include <QtMath>
#include <QtQuickTest/quicktest.h>
#include <limits>

using namespace Kwi;

namespace
{
class PolicySession final : public Session
{
public:
    bool allowMouseReporting{true};
    bool allowMouseClickAndDragReporting{true};
    bool allowMouseWheelReporting{true};
    bool restrictMouseReportingToAlternateScreen{false};
    bool allowClipboardPasteEvents{true};

    [[nodiscard]] bool clipboardPasteEventsAllowed(QClipboard::Mode) const override
    {
        return allowClipboardPasteEvents;
    }

    [[nodiscard]] bool mouseReportingEnabled() const override
    {
        return allowMouseReporting && (!restrictMouseReportingToAlternateScreen
            || (terminal() && terminal()->isModeEnabled(GhosttyQt::Mode::AlternateScreen)))
            && Session::mouseReportingEnabled();
    }

    [[nodiscard]] bool mouseClickReportingEnabled() const override
    {
        return allowMouseClickAndDragReporting && Session::mouseClickReportingEnabled();
    }

    [[nodiscard]] bool mouseWheelReportingEnabled() const override
    {
        return allowMouseWheelReporting && Session::mouseWheelReportingEnabled();
    }

};

class InputFixture
{
public:
    InputFixture()
        : view(window.contentItem())
    {
        inputClock.start();
        window.resize(640, 400);
        view.setSize(QSizeF(640, 400));
        view.setSession(&session);
        origin = view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().topLeft();
        window.show();
        view.forceActiveFocus();
    }

    bool start()
    {
        if (!directory.isValid() || !QTest::qWaitForWindowExposed(&window) || !QQuickTest::qWaitForPolish(&view)) {
            return false;
        }

        if (!session.start(testLaunch(QStringLiteral(KWI_TEST_PYTHON),
                                      {QStringLiteral("-u"),
                                       QStringLiteral("-c"),
                                       QStringLiteral("import os,sys,tty\n"
                                                      "tty.setraw(0)\n"
                                                      "capture=open(sys.argv[1],'wb',buffering=0)\n"
                                                      "os.write(1,b'READY')\n"
                                                      "while True:\n"
                                                      " data=os.read(0,4096)\n"
                                                      " if not data: break\n"
                                                      " capture.write(data)\n"),
                                       directory.filePath(QStringLiteral("input"))},
                                      directory.path()))) {
            return false;
        }

        return QTest::qWaitFor(
            [this] {
                return session.historyText().contains(QStringLiteral("READY"));
            },
            5000);
    }

    QByteArray captured() const
    {
        QFile file{directory.filePath(QStringLiteral("input"))};

        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }

        return file.readAll();
    }

    QUrl hoveredLinkAt(QPointF point)
    {
        QHoverEvent event{QEvent::HoverMove, point, point, point, Qt::ControlModifier};
        QCoreApplication::sendEvent(&view, &event);

        return view.hoveredLink();
    }

    void key(QEvent::Type type, int key, Qt::KeyboardModifiers modifiers, const QString &text = {})
    {
        QKeyEvent event{type, key, modifiers, text};
        QCoreApplication::sendEvent(&view, &event);
    }

    void mouse(QMouseEvent &event)
    {
        event.setTimestamp(quint64(inputClock.elapsed()));
        QCoreApplication::sendEvent(&view, &event);
    }

    QPointF position(qreal column = 0.5, qreal row = 0.5) const
    {
        const QSizeF cell{view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().size()};

        return origin + QPointF(column * cell.width(), row * cell.height());
    }

    void wheel(QPoint pixels, QPoint angles, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QWheelEvent event{position(), view.mapToGlobal(position()), pixels, angles, Qt::NoButton, modifiers, Qt::NoScrollPhase, false};
        QCoreApplication::sendEvent(&view, &event);
    }

    QPointF origin;
    QElapsedTimer inputClock;
    PolicySession session;
    QTemporaryDir directory;
    QQuickWindow window;
    TerminalView view;
};

}

class TerminalInputTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void controlAndUnicodeKeys();
    void interruptStaysInTerminal();
    void focusedShortcutPriority();
    void controlWheelReachesMouseClient();
    void interruptReturnsToShell();
    void tabStaysInTerminal();
    void applicationCursorAndKeypad();
    void contextMenuDoesNotSendInput();
    void historyScrollOperations_data();
    void historyScrollOperations();
    void scrollKeysReachChild_data();
    void scrollKeysReachChild();
    void modifiedArrowsReachChild();
    void selectionKeepsShiftArrows();
    void confirmsAndSanitizesPaste();
    void confirmsUnsafeAndLargePastesByPolicy();
    void kittyPasteEventCarriesClipboardFormatsAndGrant();
    void kittyPasteEventFallsBackForTextNeedingSanitization();
    void kittyPasteEventHonorsReadPrivacy();
    void reportsMouseTrackingModes_data();
    void reportsMouseTrackingModes();
    void mouseShiftCapture_data();
    void mouseShiftCapture();
    void reportsWheelDirections_data();
    void reportsWheelDirections();
    void wheelReportsDropLocalRemainders();
    void alternateScrollHonorsMode();
    void mouseReportingPermission();
    void mouseWheelReportingPermission();
    void mouseReportingCanBeRestrictedToAlternateScreen();
    void mouseClickPermissionLeavesWheelIndependent();
    void readOnlyBlocksWheelInput();
    void linkHoverAndActivation();
    void dragBackToLink();
    void wordSelectionAfterRedraw();
    void wordSelectionWhileScrolling();
    void linkSelection();
    void linkSelectionAcrossViewport();
    void separateLinks();
    void clippedLinks();
    void dropsQuotedPathsAndTextWithoutExecuting_data();
    void dropsQuotedPathsAndTextWithoutExecuting();
    void confirmsMultilineDropsAndRejectsMoveOnly();
    void rectangularSelectionOverridesMouseReporting();
    void readOnlyBlocksInputButRepliesToTerminalQueries();
    void copyOnSelectIsOptIn();
    void copyTextToPrimarySelection();
    void shiftClickExtendsSelection_data();
    void shiftClickExtendsSelection();
    void shiftClickAfterScrolling();
    void shiftClickWithoutAnchor_data();
    void shiftClickWithoutAnchor();
    void keyboardSelectionFollowsOutput();
    void keyboardSelectionDoesNotSendInput();
    void fontSizeAndZoom();
    void paddingUpdatesLayoutAndClamps();
};

// Control, Alt, AltGr and Unicode key events deliver the expected bytes to the child.
void TerminalInputTest::controlAndUnicodeKeys()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.key(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier, QString(QChar(3)));
    fixture.key(QEvent::KeyRelease, Qt::Key_C, Qt::ControlModifier, QString(QChar(3)));
    fixture.key(QEvent::KeyPress, Qt::Key_Space, Qt::ControlModifier, QString(QChar(0)));
    fixture.key(QEvent::KeyRelease, Qt::Key_Space, Qt::ControlModifier, QString(QChar(0)));
    fixture.key(QEvent::KeyPress, Qt::Key_X, Qt::AltModifier, QStringLiteral("x"));
    fixture.key(QEvent::KeyRelease, Qt::Key_X, Qt::AltModifier, QStringLiteral("x"));
    fixture.key(QEvent::KeyPress, Qt::Key_At, Qt::ControlModifier | Qt::AltModifier | Qt::GroupSwitchModifier, QStringLiteral("@"));
    fixture.key(QEvent::KeyRelease, Qt::Key_At, Qt::ControlModifier | Qt::AltModifier | Qt::GroupSwitchModifier, QStringLiteral("@"));
    fixture.key(QEvent::KeyPress, 0x00e9, Qt::NoModifier, QStringLiteral("é"));
    fixture.key(QEvent::KeyRelease, 0x00e9, Qt::NoModifier, QStringLiteral("é"));
    QTRY_COMPARE(fixture.captured(), QByteArray::fromHex("03001b7840c3a9"));
}

void TerminalInputTest::interruptStaysInTerminal()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    QVERIFY(QTest::qWaitForWindowActive(&fixture.window));
    QShortcut conflict{QKeySequence(Qt::CTRL | Qt::Key_C), &fixture.window};
    QSignalSpy triggered{&conflict, &QShortcut::activated};
    QTest::keyClick(&fixture.window, Qt::Key_C, Qt::ControlModifier);
    QTRY_COMPARE(fixture.captured(), QByteArray(1, '\x03'));
    QCOMPARE(triggered.size(), 0);

    conflict.setKey(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    QTest::keyClick(&fixture.window, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(triggered.size(), 1);
    QCOMPARE(fixture.captured(), QByteArray(1, '\x03'));
}

void TerminalInputTest::focusedShortcutPriority()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    QVERIFY(QTest::qWaitForWindowActive(&fixture.window));
    QShortcut conflict{QKeySequence(QStringLiteral("Ctrl+K, Ctrl+C")), &fixture.window};
    QSignalSpy triggered{&conflict, &QShortcut::activated};
    QTest::keyClick(&fixture.window, Qt::Key_K, Qt::ControlModifier);
    QTest::keyClick(&fixture.window, Qt::Key_C, Qt::ControlModifier);
    conflict.setKey(QKeySequence(Qt::ALT | Qt::Key_L));
    QTest::keyClick(&fixture.window, Qt::Key_L, Qt::AltModifier);
    conflict.setKey(QKeySequence(Qt::SHIFT | Qt::Key_Left));
    QTest::keyClick(&fixture.window, Qt::Key_Left, Qt::ShiftModifier);
    QTest::keyClick(&fixture.window, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
    QTest::keyClick(&fixture.window, Qt::Key_D, Qt::ControlModifier);
    QTRY_COMPARE(fixture.captured(), QByteArray::fromHex("0b031b6c1b5b313b324404"));
    QCOMPARE(triggered.size(), 0);

    QVERIFY(fixture.view.setProperty("shortcutMode", int(TerminalView::ApplicationFirst)));
    QTest::keyClick(&fixture.window, Qt::Key_Left, Qt::ShiftModifier);
    QCOMPARE(triggered.size(), 1);
    conflict.setKey(QKeySequence(Qt::CTRL | Qt::Key_C));
    QTest::keyClick(&fixture.window, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(triggered.size(), 1);
    QVERIFY(fixture.view.setProperty("shortcutMode", int(TerminalView::PassThrough)));
    conflict.setKey(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T));
    QTest::keyClick(&fixture.window, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_COMPARE(fixture.captured(), QByteArray::fromHex("0b031b6c1b5b313b3244040314"));
    QCOMPARE(triggered.size(), 1);
}

void TerminalInputTest::controlWheelReachesMouseClient()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?1003h\x1b[?1006h");
    const auto zoom = fixture.view.effectiveFontPointSize();
    fixture.wheel({}, {0, 120}, Qt::ControlModifier);
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[<80;1;1M"));
    QCOMPARE(fixture.view.effectiveFontPointSize(), zoom);
}

// A raw-mode CLI can handle one interrupt, then exit on the next one.
// The original shell must still own the PTY and be able to run commands.
void TerminalInputTest::interruptReturnsToShell()
{
    InputFixture fixture;
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.window));
    QVERIFY(QTest::qWaitForWindowActive(&fixture.window));
    const auto cli = QStringLiteral("import os,tty,termios\n"
                                    "old=termios.tcgetattr(0)\n"
                                    "tty.setraw(0)\n"
                                    "try:\n"
                                    " os.write(1,b'CLI-READY')\n"
                                    " assert os.read(0,1)==b'\\x03'\n"
                                    " os.write(1,b'CLI-CANCELLED')\n"
                                    " assert os.read(0,1)==b'\\x03'\n"
                                    "finally:\n"
                                    " termios.tcsetattr(0,termios.TCSANOW,old)\n");
    QVERIFY(fixture.session.start(testLaunch(QStringLiteral("/bin/sh"),
                                             {QStringLiteral("-i")},
                                             fixture.directory.path(),
                                             {QStringLiteral("ENV="), QStringLiteral("PS1=TEST-PROMPT> "),
                                              QStringLiteral("CLI_SCRIPT=") + cli,
                                              QStringLiteral("CLI_PYTHON=") + QStringLiteral(KWI_TEST_PYTHON)})));
    QTRY_VERIFY(fixture.session.historyText().contains(QStringLiteral("TEST-PROMPT>")));
    const auto shell = fixture.session.processId();
    QVERIFY(fixture.session.send("\"$CLI_PYTHON\" -c \"$CLI_SCRIPT\" && echo SHELL-$(echo READY)\r"));
    QTRY_VERIFY(fixture.session.historyText().contains(QStringLiteral("CLI-READY")));
    QTest::keyClick(&fixture.window, Qt::Key_C, Qt::ControlModifier);
    QTRY_VERIFY(fixture.session.historyText().contains(QStringLiteral("CLI-CANCELLED")));
    QTest::keyClick(&fixture.window, Qt::Key_C, Qt::ControlModifier);
    QTRY_VERIFY(fixture.session.historyText().contains(QStringLiteral("SHELL-READY")));
    QCOMPARE(fixture.session.processId(), shell);
    QVERIFY(fixture.session.send("echo STILL-$(echo RUNNING)\r"));
    QTRY_VERIFY(fixture.session.historyText().contains(QStringLiteral("STILL-RUNNING")));
}

// Tab and Shift+Tab reach the child while terminal focus stays in place.
void TerminalInputTest::tabStaysInTerminal()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    QQuickItem next{fixture.window.contentItem()};
    next.setActiveFocusOnTab(true);
    fixture.view.forceActiveFocus();
    fixture.key(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier, QStringLiteral("\t"));
    fixture.key(QEvent::KeyRelease, Qt::Key_Tab, Qt::NoModifier, QStringLiteral("\t"));
    fixture.key(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier, QStringLiteral("\t"));
    fixture.key(QEvent::KeyRelease, Qt::Key_Backtab, Qt::ShiftModifier, QStringLiteral("\t"));
    QTRY_COMPARE(fixture.captured(), QByteArray("\t\x1b[Z"));
    QVERIFY(fixture.view.hasActiveFocus());
}

// Cursor and keypad keys use their application-mode escape sequences.
void TerminalInputTest::applicationCursorAndKeypad()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?1h\x1b[?1035l\x1b=");
    fixture.key(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
    fixture.key(QEvent::KeyRelease, Qt::Key_Up, Qt::NoModifier);
    fixture.key(QEvent::KeyPress, Qt::Key_Enter, Qt::KeypadModifier, QStringLiteral("\r"));
    fixture.key(QEvent::KeyRelease, Qt::Key_Enter, Qt::KeypadModifier, QStringLiteral("\r"));
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1bOA\x1bOM"));
}

// Menu and Shift+F10 request a context menu without sending terminal key reports.
void TerminalInputTest::contextMenuDoesNotSendInput()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[>3u");
    QSignalSpy menus{&fixture.view, &TerminalView::contextMenuRequested};
    fixture.key(QEvent::KeyPress, Qt::Key_Menu, Qt::NoModifier);
    fixture.key(QEvent::KeyRelease, Qt::Key_Menu, Qt::NoModifier);
    fixture.key(QEvent::KeyPress, Qt::Key_F10, Qt::ShiftModifier);
    fixture.key(QEvent::KeyRelease, Qt::Key_F10, Qt::ShiftModifier);
    QCOMPARE(menus.size(), 2);
    fixture.key(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier, QString(QChar(3)));
    fixture.key(QEvent::KeyRelease, Qt::Key_C, Qt::ControlModifier, QString(QChar(3)));
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[99;5u\x1b[99;5:3u"));
}

void TerminalInputTest::historyScrollOperations_data()
{
    QTest::addColumn<bool>("history");
    QTest::addColumn<bool>("readOnly");
    QTest::newRow("history") << true << false;
    QTest::newRow("history-read-only") << true << true;
    QTest::newRow("no-history") << false << false;
    QTest::newRow("no-history-read-only") << false << true;
}

// Line and page scrolling stays within the scrollback.
void TerminalInputTest::historyScrollOperations()
{
    QFETCH(bool, history);
    QFETCH(bool, readOnly);
    InputFixture fixture;
    QVERIFY(fixture.start());

    if (history) {
        fixture.session.feed(QByteArray("line\r\n").repeated(200));
        QTRY_VERIFY(fixture.view.scrollSize() < 1);
    }

    fixture.session.setReadOnly(readOnly);
    fixture.session.feed("\x1b[>3u");
    GhosttyQt::Frame frame;
    QVERIFY(fixture.session.snapshot(frame));
    const qint64 bottom{qint64(frame.scrollTotal - frame.rows.size())};
    const qint64 page{frame.rows.size() - 1};
    const auto position = [&fixture] {
        return qRound64(fixture.view.scrollPosition() / fixture.view.scrollStepSize());
    };
    fixture.view.scrollLines(-1);
    QTRY_COMPARE(position(), qMax(qint64{0}, bottom - 1));
    fixture.view.scrollLines(1);
    QTRY_COMPARE(position(), bottom);
    fixture.view.scrollPages(-1);
    QTRY_COMPARE(position(), qMax(qint64{0}, bottom - page));
    fixture.view.scrollPages(1);
    QTRY_COMPARE(position(), bottom);

    fixture.view.scrollTo(0);
    fixture.view.scrollLines(-1);
    fixture.view.scrollPages(-1);
    QTRY_COMPARE(position(), 0);
    fixture.view.scrollTo(1);
    fixture.view.scrollLines(1);
    fixture.view.scrollPages(1);
    QTRY_COMPARE(position(), bottom);
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));
}

void TerminalInputTest::scrollKeysReachChild_data()
{
    QTest::addColumn<bool>("kitty");
    QTest::addColumn<bool>("alternateScreen");
    QTest::newRow("normal-legacy") << false << false;
    QTest::newRow("normal-kitty") << true << false;
    QTest::newRow("alternate-legacy") << false << true;
    QTest::newRow("alternate-kitty") << true << true;
}

// Shifted arrow and page keys are sent to the terminal process.
void TerminalInputTest::scrollKeysReachChild()
{
    QFETCH(bool, kitty);
    QFETCH(bool, alternateScreen);
    InputFixture fixture;
    QVERIFY(fixture.start());

    if (alternateScreen) {
        fixture.session.feed("\x1b[?1049h");
    }

    if (kitty) {
        fixture.session.feed("\x1b[>3u");
    }

    for (const auto key : {Qt::Key_Up, Qt::Key_Down, Qt::Key_PageUp, Qt::Key_PageDown}) {
        fixture.key(QEvent::KeyPress, key, Qt::ShiftModifier);
        fixture.key(QEvent::KeyRelease, key, Qt::ShiftModifier);
    }

    const QByteArray expected{kitty ? "\x1b[1;2:1A\x1b[1;2:3A\x1b[1;2:1B\x1b[1;2:3B\x1b[5;2~\x1b[5;2:3~\x1b[6;2~\x1b[6;2:3~"
                                    : "\x1b[1;2A\x1b[1;2B\x1b[5;2~\x1b[6;2~"};
    QTRY_COMPARE(fixture.captured(), expected);
}

// Unmodified arrows and arrows with Ctrl or Alt still act as terminal input on the normal screen.
void TerminalInputTest::modifiedArrowsReachChild()
{
    InputFixture fixture;
    QVERIFY(fixture.start());

    for (const Qt::KeyboardModifiers modifiers : {Qt::KeyboardModifiers{}, Qt::ShiftModifier | Qt::ControlModifier, Qt::ShiftModifier | Qt::AltModifier}) {
        for (const auto key : {Qt::Key_Up, Qt::Key_Down}) {
            fixture.key(QEvent::KeyPress, key, modifiers);
            fixture.key(QEvent::KeyRelease, key, modifiers);
        }
    }

    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[A\x1b[B\x1b[1;6A\x1b[1;6B\x1b[1;4A\x1b[1;4B"));
}

// Shifted arrows extend the selection while keyboard selection mode is active.
void TerminalInputTest::selectionKeepsShiftArrows()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[2J\x1b[Halpha\r\nbeta");
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    fixture.view.setKeyboardSelectionMode(true);
    fixture.key(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("b"));
    fixture.key(QEvent::KeyPress, Qt::Key_Up, Qt::ShiftModifier);
    fixture.key(QEvent::KeyRelease, Qt::Key_Up, Qt::ShiftModifier);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("alpha\nb"));
    fixture.key(QEvent::KeyPress, Qt::Key_Down, Qt::ShiftModifier);
    fixture.key(QEvent::KeyRelease, Qt::Key_Down, Qt::ShiftModifier);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("b"));
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));
}

// Multiline clipboard paste requests confirmation and removes unsafe controls before bracketed delivery.
void TerminalInputTest::confirmsAndSanitizesPaste()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?2004h");
    const QString paste = QStringLiteral("one\r\ntwo\x1b[201~\x03\x7f\t\u202eשלום👩‍💻") + QChar(0x85);
    QGuiApplication::clipboard()->setText(paste);
    QSignalSpy requested{&fixture.view, &TerminalView::multilinePasteRequested};
    QSignalSpy safetyRequested{&fixture.view, &TerminalView::pasteConfirmationRequested};
    fixture.view.paste();
    QCOMPARE(requested.size(), 1);
    QCOMPARE(safetyRequested.size(), 1);
    QCOMPARE(safetyRequested.first().at(2).toBool(), true);
    QCOMPARE(safetyRequested.first().at(3).toBool(), true);
    QCOMPARE(safetyRequested.first().at(4).toBool(), false);
    QCOMPARE(fixture.session.sanitizedPasteText(paste), QStringLiteral("one\rtwo[201~\t\u202eשלום👩‍💻"));
    QVERIFY(fixture.captured().isEmpty());
    QCOMPARE(requested.first().at(0).value<Kwi::Session *>(), &fixture.session);
    fixture.session.pasteApprovedText(requested.first().at(1).toString());
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[200~one\rtwo[201~\t") + QStringLiteral("\u202eשלום👩‍💻").toUtf8() + QByteArray("\x1b[201~"));
}

void TerminalInputTest::confirmsUnsafeAndLargePastesByPolicy()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    QSignalSpy requested{&fixture.view, &TerminalView::pasteConfirmationRequested};

    const QString unsafe = QStringLiteral("echo ") + QChar(0x1b) + QStringLiteral("[31m") + QChar(0x03);
    fixture.view.requestPaste(unsafe);
    QCOMPARE(requested.size(), 1);
    QCOMPARE(requested.first().at(2).toBool(), false);
    QCOMPARE(requested.first().at(3).toBool(), true);
    QCOMPARE(requested.first().at(4).toBool(), false);
    QVERIFY(fixture.captured().isEmpty());

    fixture.view.setConfirmControlCodePaste(false);
    requested.clear();
    fixture.view.requestPaste(unsafe);
    QCOMPARE(requested.size(), 0);
    QTRY_VERIFY(!fixture.captured().isEmpty());

    requested.clear();
    const QString large(16 * 1024 + 1, QLatin1Char('x'));
    fixture.view.requestPaste(large);
    QCOMPARE(requested.size(), 0);

    fixture.view.setConfirmLargePaste(true);
    fixture.view.requestPaste(large);
    QCOMPARE(requested.size(), 1);
    QCOMPARE(requested.first().at(2).toBool(), false);
    QCOMPARE(requested.first().at(3).toBool(), false);
    QCOMPARE(requested.first().at(4).toBool(), true);
}

// Kitty paste mode sends a MIME listing with a one-time grant and reads data only after the app asks.
void TerminalInputTest::kittyPasteEventCarriesClipboardFormatsAndGrant()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    auto *clipboard = QGuiApplication::clipboard();
    const QString originalText = clipboard->text();
    const bool hasSelection = clipboard->supportsSelection();
    const QString originalSelection = hasSelection ? clipboard->text(QClipboard::Selection) : QString{};
    const QScopeGuard restoreClipboard{[clipboard, originalText, hasSelection, originalSelection] {
        clipboard->setText(originalText);
        if (hasSelection) clipboard->setText(originalSelection, QClipboard::Selection);
    }};
    auto *mimeData = new QMimeData;
    mimeData->setText(QStringLiteral("clipboard text"));
    mimeData->setData(QStringLiteral("image/png"), QByteArray("opaque image bytes"));
    clipboard->setMimeData(mimeData);

    GhosttyQt::ClipboardReadRequest received;
    fixture.session.setClipboardReadHandler([&received](const GhosttyQt::ClipboardReadRequest &request) {
        received = request;
        GhosttyQt::ClipboardReadReply reply;
        reply.result = GhosttyQt::ClipboardReadReply::Result::Success;
        reply.contents.insert(QStringLiteral("text/plain"), QByteArray("clipboard text"));
        return reply;
    });
    fixture.session.feed("\x1b[?5522h");
    QSignalSpy input{&fixture.session, &Session::interactiveInputSent};

    fixture.view.paste();

    QTRY_COMPARE(input.size(), 1);
    const QByteArray event = input.constFirst().constFirst().toByteArray();
    const QByteArray okPrefix("\x1b]5522;type=read:status=OK:pw=");
    QVERIFY(event.startsWith(okPrefix));
    QVERIFY(!event.contains("clipboard text"));
    const qsizetype passwordEnd = event.indexOf('\x1b', okPrefix.size());
    QVERIFY(passwordEnd > okPrefix.size());
    const QByteArray password = event.mid(okPrefix.size(), passwordEnd - okPrefix.size());
    const qsizetype listingStart = event.indexOf("mime=Lg==");
    QVERIFY(listingStart >= 0);
    const qsizetype listingSeparator = event.indexOf(';', listingStart);
    const qsizetype listingEnd = event.indexOf('\x1b', listingSeparator);
    QVERIFY(listingSeparator > listingStart && listingEnd > listingSeparator);
    const QByteArray available = QByteArray::fromBase64(event.mid(listingSeparator + 1, listingEnd - listingSeparator - 1));
    QVERIFY(available.contains("image/png"));
    QVERIFY(available.contains("text/plain"));

    fixture.session.feed(QByteArray("\x1b]5522;type=read:pw=") + password
                         + ":name=UGFzdGUgZXZlbnQ=;dGV4dC9wbGFpbg==\x1b\\");
    QVERIFY(received.granted);
    QCOMPARE(received.name, QStringLiteral("Paste event"));
    QCOMPARE(received.mimeTypes, QStringList{QStringLiteral("text/plain")});

    if (hasSelection) {
        clipboard->setText(QStringLiteral("primary selection"), QClipboard::Selection);
        input.clear();
        fixture.view.pasteSelection();
        QTRY_COMPARE(input.size(), 1);
        QVERIFY(input.constFirst().constFirst().toByteArray().contains("loc=primary"));
    }
}

// A paste event cannot bypass the text sanitizer when the clipboard text would be transformed.
void TerminalInputTest::kittyPasteEventFallsBackForTextNeedingSanitization()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    auto *clipboard = QGuiApplication::clipboard();
    const QString originalText = clipboard->text();
    const QScopeGuard restoreClipboard{[clipboard, originalText] { clipboard->setText(originalText); }};
    fixture.session.setClipboardReadHandler([](const GhosttyQt::ClipboardReadRequest &) {
        return GhosttyQt::ClipboardReadReply{};
    });
    fixture.session.feed("\x1b[?5522h");
    fixture.view.setConfirmMultilinePaste(false);
    clipboard->setText(QStringLiteral("first\nsecond"));
    QSignalSpy input{&fixture.session, &Session::interactiveInputSent};

    fixture.view.paste();

    QTRY_COMPARE(input.size(), 1);
    const QByteArray bytes = input.constFirst().constFirst().toByteArray();
    QVERIFY(!bytes.contains("type=read:status=OK"));
    QCOMPARE(bytes, QByteArray("first\rsecond"));
}

// Explicit clipboard-read denial must prevent MIME listings, while manual plain text paste remains available.
void TerminalInputTest::kittyPasteEventHonorsReadPrivacy()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    auto *clipboard = QGuiApplication::clipboard();
    const QString originalText = clipboard->text();
    const QScopeGuard restoreClipboard{[clipboard, originalText] { clipboard->setText(originalText); }};
    auto *mimeData = new QMimeData;
    mimeData->setText(QStringLiteral("clipboard text"));
    mimeData->setData(QStringLiteral("image/png"), QByteArray("opaque image bytes"));
    clipboard->setMimeData(mimeData);
    fixture.session.setClipboardReadHandler([](const GhosttyQt::ClipboardReadRequest &) {
        return GhosttyQt::ClipboardReadReply{};
    });
    fixture.session.allowClipboardPasteEvents = false;
    fixture.session.feed("\x1b[?5522h");
    QSignalSpy input{&fixture.session, &Session::interactiveInputSent};

    fixture.view.paste();

    QTRY_COMPARE(input.size(), 1);
    const QByteArray bytes = input.constFirst().constFirst().toByteArray();
    QVERIFY(!bytes.contains("type=read:status=OK"));
    QVERIFY(!bytes.contains("image/png"));
    QCOMPARE(bytes, QByteArray("clipboard text"));
}

void TerminalInputTest::reportsMouseTrackingModes_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<QByteArray>("expected");
    QTest::newRow("press-only") << 9 << QByteArray("\x1b[<0;1;1M");
    QTest::newRow("press-release") << 1000 << QByteArray("\x1b[<0;1;1M\x1b[<0;2;1m");
    QTest::newRow("button-motion") << 1002 << QByteArray("\x1b[<0;1;1M\x1b[<32;2;1M\x1b[<0;2;1m");
    QTest::newRow("any-motion") << 1003 << QByteArray("\x1b[<0;1;1M\x1b[<32;2;1M\x1b[<0;2;1m\x1b[<35;3;1M");
}

// Mouse tracking modes determine which press, release and movement events reach the child.
void TerminalInputTest::reportsMouseTrackingModes()
{
    QFETCH(int, mode);
    QFETCH(QByteArray, expected);
    InputFixture fixture;
    QVERIFY(fixture.start());
    const qreal cellWidth = fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().width();
    const QPointF start{fixture.position()};
    const QPointF dragged = start + QPointF(cellWidth, 0);
    const QPointF hovered = dragged + QPointF(cellWidth, 0);
    QTest::mouseMove(&fixture.window, dragged.toPoint());
    fixture.session.feed("\x1b[?" + QByteArray::number(mode) + "h\x1b[?1006h");
    QMouseEvent press{QEvent::MouseButtonPress, start, start, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier};
    QCoreApplication::sendEvent(&fixture.view, &press);
    QMouseEvent move{QEvent::MouseMove, dragged, dragged, Qt::NoButton, Qt::LeftButton, Qt::NoModifier};
    QCoreApplication::sendEvent(&fixture.view, &move);
    QMouseEvent release{QEvent::MouseButtonRelease, dragged, dragged, Qt::LeftButton, Qt::NoButton, Qt::NoModifier};
    QCoreApplication::sendEvent(&fixture.view, &release);
    QTest::mouseMove(&fixture.window, hovered.toPoint());
    fixture.session.send("!");
    QTRY_VERIFY(fixture.captured().endsWith('!'));
    QCOMPARE(fixture.captured(), expected + '!');
}

void TerminalInputTest::mouseShiftCapture_data()
{
    QTest::addColumn<QByteArray>("sequence");
    QTest::addColumn<bool>("tracking");
    QTest::addColumn<bool>("readOnly");
    QTest::addColumn<bool>("capture");
    QTest::newRow("default") << QByteArray() << true << false << false;
    QTest::newRow("enabled") << QByteArray("\x1b[>1s") << true << false << true;
    QTest::newRow("disabled") << QByteArray("\x1b[>0s") << true << false << false;
    QTest::newRow("disabled-after-enabled") << QByteArray("\x1b[>1s\x1b[>0s") << true << false << false;
    QTest::newRow("reset") << QByteArray(
        "\x1b[>1s\x1b"
        "c") << true << false
                           << false;
    QTest::newRow("without-tracking") << QByteArray("\x1b[>1s") << false << false << false;
    QTest::newRow("read-only") << QByteArray("\x1b[>1s") << true << true << false;
}

// Shift selects and scrolls locally unless the process requests mouse capture.
void TerminalInputTest::mouseShiftCapture()
{
    QFETCH(QByteArray, sequence);
    QFETCH(bool, tracking);
    QFETCH(bool, readOnly);
    QFETCH(bool, capture);
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed(sequence);
    fixture.session.feed(QByteArray("line\r\n").repeated(200) + "\x1b[2J\x1b[Halpha beta");
    QTRY_VERIFY(fixture.view.scrollSize() < 1);
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    fixture.session.setReadOnly(readOnly);

    if (tracking) {
        fixture.session.feed("\x1b[?1003h\x1b[?1006h");
    }

    const QPointF start{fixture.position()};
    const QPointF dragged{fixture.position(1.5)};
    const QPointF hovered{fixture.position(2.5)};
    QMouseEvent press{QEvent::MouseButtonPress, start, start, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier};
    fixture.mouse(press);
    QMouseEvent move{QEvent::MouseMove, dragged, dragged, Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier};
    fixture.mouse(move);
    QMouseEvent release{QEvent::MouseButtonRelease, dragged, dragged, Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier};
    fixture.mouse(release);
    QCOMPARE(fixture.view.hasSelection(), !capture);
    QHoverEvent hover{QEvent::HoverMove, hovered, fixture.view.mapToGlobal(hovered), dragged, Qt::ShiftModifier};
    QCoreApplication::sendEvent(&fixture.view, &hover);
    QSignalSpy menus{&fixture.view, &TerminalView::contextMenuRequested};
    QMouseEvent rightPress{QEvent::MouseButtonPress, start, start, Qt::RightButton, Qt::RightButton, Qt::ShiftModifier};
    fixture.mouse(rightPress);
    QMouseEvent rightRelease{QEvent::MouseButtonRelease, start, start, Qt::RightButton, Qt::NoButton, Qt::ShiftModifier};
    fixture.mouse(rightRelease);
    QCOMPARE(menus.size(), capture ? 0 : 1);
    const qreal bottom{fixture.view.scrollPosition()};
    fixture.wheel({}, {0, 120}, Qt::ShiftModifier);

    if (capture) {
        QCOMPARE(fixture.view.scrollPosition(), bottom);
    } else {
        QTRY_VERIFY(fixture.view.scrollPosition() < bottom);
    }

    fixture.session.feed("\x1b[5n");
    const QByteArray expected{capture ? "\x1b[<4;1;1M\x1b[<36;2;1M\x1b[<4;2;1m\x1b[<39;3;1M\x1b[<6;1;1M\x1b[<6;1;1m\x1b[<68;1;1M\x1b[0n" : "\x1b[0n"};
    QTRY_COMPARE(fixture.captured(), expected);
}

void TerminalInputTest::reportsWheelDirections_data()
{
    QTest::addColumn<QPoint>("notches");
    QTest::addColumn<QPoint>("cells");
    QTest::addColumn<QByteArray>("expected");
    QTest::newRow("angle-up") << QPoint(0, 1) << QPoint() << QByteArray("\x1b[<64;1;1M");
    QTest::newRow("angle-down") << QPoint(0, -1) << QPoint() << QByteArray("\x1b[<65;1;1M");
    QTest::newRow("angle-left") << QPoint(1, 0) << QPoint() << QByteArray("\x1b[<66;1;1M");
    QTest::newRow("angle-right") << QPoint(-1, 0) << QPoint() << QByteArray("\x1b[<67;1;1M");
    QTest::newRow("angle-diagonal") << QPoint(-1, 1) << QPoint() << QByteArray("\x1b[<64;1;1M\x1b[<67;1;1M");
    QTest::newRow("pixel-up") << QPoint() << QPoint(0, 1) << QByteArray("\x1b[<64;1;1M");
    QTest::newRow("pixel-left") << QPoint() << QPoint(1, 0) << QByteArray("\x1b[<66;1;1M");
    QTest::newRow("pixel-right") << QPoint() << QPoint(-1, 0) << QByteArray("\x1b[<67;1;1M");
}

// Wheel movement on both axes reaches mouse-tracking children, with partial steps accumulating across events.
void TerminalInputTest::reportsWheelDirections()
{
    QFETCH(QPoint, notches);
    QFETCH(QPoint, cells);
    QFETCH(QByteArray, expected);
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?1000h\x1b[?1006h");
    const QSizeF cell{fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().size()};
    const QPoint pixels{cells.x() * qCeil(cell.width()), cells.y() * qCeil(cell.height())};
    const QPoint halfPixels{pixels.x() / 2, pixels.y() / 2};

    // Neither half is a full step, so only their sum may produce a report.
    fixture.wheel(halfPixels, notches * 60);
    fixture.session.send("-");
    fixture.wheel(pixels - halfPixels, notches * 60);
    fixture.session.send("!");
    QTRY_VERIFY(fixture.captured().endsWith('!'));
    QCOMPARE(fixture.captured(), '-' + expected + '!');
}

// Partial steps scrolled locally don't complete a wheel report once mouse tracking starts.
void TerminalInputTest::wheelReportsDropLocalRemainders()
{
    auto *hints = QGuiApplication::styleHints();
    const int previousLines = hints->wheelScrollLines();
    const auto restoreLines = qScopeGuard([hints, previousLines] {
        hints->setWheelScrollLines(previousLines);
    });
    hints->setWheelScrollLines(1);

    InputFixture fixture;
    QVERIFY(fixture.start());
    const QSizeF cell{fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().size()};
    const QPoint half{qCeil(cell.width() / 2), qCeil(cell.height() / 2)};
    fixture.wheel(half, {});
    fixture.session.feed("\x1b[?1000h\x1b[?1006h");
    fixture.wheel(half, {});
    fixture.session.send("!");
    QTRY_COMPARE(fixture.captured(), QByteArray("!"));
}

// Wheel events produce cursor keys on the alternate screen only when alternate scrolling is enabled.
void TerminalInputTest::alternateScrollHonorsMode()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?1049h\x1b[?1007l");
    QWheelEvent disabled{fixture.position(), fixture.position(), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false};
    QCoreApplication::sendEvent(&fixture.view, &disabled);
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));
    fixture.session.feed("\x1b[?1007h");
    QWheelEvent enabled{fixture.position(), fixture.position(), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false};
    QCoreApplication::sendEvent(&fixture.view, &enabled);
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n") + QByteArray("\x1b[A").repeated(QGuiApplication::styleHints()->wheelScrollLines()));
}

// A pane policy can suppress application-requested mouse input without disabling terminal replies.
void TerminalInputTest::mouseReportingPermission()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?1000h\x1b[?1006h");
    QVERIFY(fixture.session.mouseReportingEnabled());
    fixture.session.allowMouseReporting = false;

    QMouseEvent press{QEvent::MouseButtonPress, fixture.position(), fixture.position(), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier};
    fixture.mouse(press);
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));

    fixture.session.allowMouseReporting = true;
    QMouseEvent accepted{QEvent::MouseButtonPress, fixture.position(), fixture.position(), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier};
    fixture.mouse(accepted);
    QTRY_VERIFY(fixture.captured().contains("\x1b[<0;"));
}

// Per-pane wheel policy can return mouse wheels to local scroll handling.
void TerminalInputTest::mouseWheelReportingPermission()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?1000h\x1b[?1006h");
    QVERIFY(fixture.session.mouseWheelReportingEnabled());
    fixture.session.allowMouseWheelReporting = false;
    fixture.wheel({}, {0, 120});
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));

    fixture.session.allowMouseWheelReporting = true;
    fixture.wheel({}, {0, 120});
    QTRY_VERIFY(fixture.captured().contains("\x1b[<64;"));
}

// Restricted mouse reporting is active only in the alternate screen.
void TerminalInputTest::mouseReportingCanBeRestrictedToAlternateScreen()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?1000h\x1b[?1006h");
    fixture.session.restrictMouseReportingToAlternateScreen = true;
    QVERIFY(!fixture.session.mouseReportingEnabled());
    fixture.session.feed("\x1b[?1049h");
    QVERIFY(fixture.session.mouseReportingEnabled());
    fixture.session.feed("\x1b[?1049l");
    QVERIFY(!fixture.session.mouseReportingEnabled());
}

// Click/drag permission is independent from mouse-wheel reporting.
void TerminalInputTest::mouseClickPermissionLeavesWheelIndependent()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?1000h\x1b[?1006h");
    fixture.session.allowMouseClickAndDragReporting = false;
    QMouseEvent press{QEvent::MouseButtonPress, fixture.position(), fixture.position(), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier};
    fixture.mouse(press);
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));
    fixture.wheel({}, {0, 120});
    QTRY_VERIFY(fixture.captured().contains("\x1b[<64;"));
}

// Read-only sessions suppress wheel reports and alternate-screen cursor keys while still answering terminal queries.
void TerminalInputTest::readOnlyBlocksWheelInput()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.setReadOnly(true);
    fixture.session.feed("\x1b[?1000h\x1b[?1006h");
    fixture.wheel({0, 120}, {0, 360});
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));

    fixture.session.feed("\x1b[?1000l\x1b[?1049h\x1b[?1007h");
    fixture.wheel({0, 120}, {0, 360});
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n\x1b[0n"));
}

// Explicit and detected links support hover lookup, and Ctrl-click emits the selected URL.
void TerminalInputTest::linkHoverAndActivation()
{
    InputFixture fixture;
    fixture.session.feed("\x1b]8;;https://example.org/explicit\x07label\x1b]8;;\x07\r\nhttps://example.org/a_(b).");
    QTRY_COMPARE(fixture.hoveredLinkAt(fixture.position()), QUrl(QStringLiteral("https://example.org/explicit")));
    QCOMPARE(fixture.hoveredLinkAt(fixture.position(0.5, 1.5)), QUrl(QStringLiteral("https://example.org/a_(b)")));
    QHoverEvent hover{QEvent::HoverMove, fixture.position(), fixture.position(), fixture.position(1.5, 0.5), Qt::ControlModifier};
    QCoreApplication::sendEvent(&fixture.view, &hover);
    QCOMPARE(fixture.view.hoveredLink(), QUrl(QStringLiteral("https://example.org/explicit")));
    QSignalSpy activated{&fixture.view, &TerminalView::linkActivated};
    QMouseEvent press{QEvent::MouseButtonPress, fixture.position(), fixture.position(), Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier};
    QCoreApplication::sendEvent(&fixture.view, &press);
    QMouseEvent release{QEvent::MouseButtonRelease, fixture.position(), fixture.position(), Qt::LeftButton, Qt::NoButton, Qt::ControlModifier};
    QCoreApplication::sendEvent(&fixture.view, &release);
    QCOMPARE(activated.size(), 1);
    QCOMPARE(activated.first().first().toUrl(), QUrl(QStringLiteral("https://example.org/explicit")));
    QHoverEvent leave{QEvent::HoverLeave, fixture.position(), fixture.position(), fixture.position()};
    QCoreApplication::sendEvent(&fixture.view, &leave);
    QVERIFY(fixture.view.hoveredLink().isEmpty());
    QVERIFY(fixture.session.addOutputWatchLink(QStringLiteral("https://example.org/a_(b)"),
        QUrl(QStringLiteral("https://errors.example/build/503"))));
    QTRY_COMPARE(fixture.hoveredLinkAt(fixture.position(0.5, 1.5)), QUrl(QStringLiteral("https://errors.example/build/503")));
    QMouseEvent watchPress{QEvent::MouseButtonPress, fixture.position(0.5, 1.5), fixture.position(0.5, 1.5),
        Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier};
    QCoreApplication::sendEvent(&fixture.view, &watchPress);
    QMouseEvent watchRelease{QEvent::MouseButtonRelease, fixture.position(0.5, 1.5), fixture.position(0.5, 1.5),
        Qt::LeftButton, Qt::NoButton, Qt::ControlModifier};
    QCoreApplication::sendEvent(&fixture.view, &watchRelease);
    QCOMPARE(activated.size(), 2);
    QCOMPARE(activated.last().first().toUrl(), QUrl(QStringLiteral("https://errors.example/build/503")));
    fixture.session.clearOutputWatchLinks();
    QTRY_COMPARE(fixture.hoveredLinkAt(fixture.position(0.5, 1.5)), QUrl(QStringLiteral("https://example.org/a_(b)")));
    QVERIFY(!fixture.session.isActive());
}

// Dragging back to the start of a selection doesn't open a link.
void TerminalInputTest::dragBackToLink()
{
    InputFixture fixture;
    fixture.view.setRequireCtrlForLinks(false);
    fixture.session.feed("https://example.org");
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.window));
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));

    QSignalSpy opened{&fixture.view, &TerminalView::linkActivated};
    const QPoint start{fixture.position(1.5).toPoint()};
    QTest::mousePress(&fixture.window, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(&fixture.window, fixture.position(10.5).toPoint());
    QVERIFY(fixture.view.hasSelection());
    QTest::mouseMove(&fixture.window, start);
    QTest::mouseRelease(&fixture.window, Qt::LeftButton, Qt::NoModifier, start);
    QVERIFY(!fixture.view.hasSelection());
    QVERIFY(opened.isEmpty());
}

// A word can change under the pointer during a drag.
void TerminalInputTest::wordSelectionAfterRedraw()
{
    InputFixture fixture;
    fixture.session.feed("one two");
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.window));
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));

    const QPoint start{fixture.position(1.5).toPoint()};
    QTest::mouseClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, start, 8);
    QTest::mousePress(&fixture.window, Qt::LeftButton, Qt::NoModifier, start, 8);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("one"));

    fixture.session.feed("\rnewword two");
    QTest::mouseMove(&fixture.window, fixture.position(9.5).toPoint());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("newword two"));
    QTest::mouseMove(&fixture.window, start);
    QTest::mouseRelease(&fixture.window, Qt::LeftButton, Qt::NoModifier, start);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("newword"));
}

// Autoscrolling onto a link selects the whole label.
void TerminalInputTest::wordSelectionWhileScrolling()
{
    InputFixture fixture;
    fixture.view.setSize(fixture.view.sizeForGrid(24, 4));
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.window));
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    fixture.session.feed("one\r\nstart\r\nthree\r\nfour\r\nfive\r\n\x1b]8;;https://example.org\x07two words\x1b]8;;\x07 after");
    fixture.view.scrollTo(0);
    fixture.view.ensurePolished();

    const QPoint start{fixture.position(2.5, 1.5).toPoint()};
    const QPoint end{fixture.position(1.5, 4.2).toPoint()};
    QTest::mouseClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, start, 8);
    QTest::mousePress(&fixture.window, Qt::LeftButton, Qt::NoModifier, start, 8);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("start"));
    QTest::mouseMove(&fixture.window, end);
    QTRY_COMPARE(fixture.view.selectedText(), QStringLiteral("start\nthree\nfour\nfive\ntwo words"));
    QTest::mouseRelease(&fixture.window, Qt::LeftButton, Qt::NoModifier, end);
}

// Word selection treats a link as a single word.
void TerminalInputTest::linkSelection()
{
    InputFixture fixture;
    fixture.session.feed(
        "left \x1b]8;;https://example.org\x07two words\x1b]8;;\x07 right\r\n"
        "see https://example.org/a_(b).\r\n"
        "open '/tmp/path with spaces'");
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.window));
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));

    const auto at = [&](int x, int y = 0) {
        return fixture.position(x + 0.5, y + 0.5).toPoint();
    };
    QTest::mouseClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, at(11), 8);
    QTest::mousePress(&fixture.window, Qt::LeftButton, Qt::NoModifier, at(11), 8);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("two words"));
    QTest::mouseMove(&fixture.window, at(17));
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("two words right"));
    QTest::mouseMove(&fixture.window, at(9, 1));
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("two words right\nsee https://example.org/a_(b)"));
    QTest::mouseMove(&fixture.window, at(1));
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("left two words"));
    QTest::mouseRelease(&fixture.window, Qt::LeftButton, Qt::NoModifier, at(1));
    QTest::mouseClick(&fixture.window, Qt::LeftButton, Qt::ShiftModifier, at(9, 1));
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("two words right\nsee https://example.org/a_(b)"));

    QTest::mouseDClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, at(9, 1));
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("https://example.org/a_(b)"));
    QTest::mouseDClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, at(17, 2));
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("/tmp/path with spaces"));

    QTest::mouseClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, at(17), 8);
    QTest::mousePress(&fixture.window, Qt::LeftButton, Qt::NoModifier, at(17), 8);
    QTest::mouseMove(&fixture.window, at(11));
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("two words right"));
    QTest::mouseRelease(&fixture.window, Qt::LeftButton, Qt::NoModifier, at(11));
}

// Double-clicking a wrapped link also selects the part outside the viewport.
void TerminalInputTest::linkSelectionAcrossViewport()
{
    InputFixture fixture;
    fixture.view.setSize(fixture.view.sizeForGrid(10, 2));
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.window));
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    fixture.session.feed("left \x1b]8;;https://example.org\x07up front middle end\x1b]8;;\x07 right");
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));

    QTest::mouseDClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, fixture.position(6.5, 0.5).toPoint());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("up front middle end"));
    fixture.view.scrollTo(0);
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    QTest::mouseDClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, fixture.position(8.5, 0.5).toPoint());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("up front middle end"));

    fixture.view.scrollTo(1);
    fixture.session.feed("\r\nhttps://ab/path/to/file.");
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    QTest::mouseDClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, fixture.position(2.5, 0.5).toPoint());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("https://ab/path/to/file"));
}

// Links to the same URL can be selected independently.
void TerminalInputTest::separateLinks()
{
    InputFixture fixture;
    fixture.view.setSize(fixture.view.sizeForGrid(10, 2));
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.window));
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    fixture.session.feed(
        "head\r\n    \x1b]8;id=a;https://example.org\x07日本語\x1b]8;;\x07\r\n"
        "\x1b]8;id=b;https://example.org\x07Italiano\x1b]8;;\x07\r\ntail");
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));

    QTest::mouseDClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, fixture.position(2.5, 0.5).toPoint());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("Italiano"));

    fixture.view.scrollTo(0);
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    QTest::mouseDClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, fixture.position(7.5, 1.5).toPoint());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("日本語"));

    fixture.view.scrollLines(1);
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    QTest::mouseDClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, fixture.position(2.5, 1.5).toPoint());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("Italiano"));

    fixture.session.feed("\r\n\x1b]8;;https://example.org\x07one\x1b]8;;\x07\x1b[6C\x1b]8;;https://example.org\x07two words\x1b]8;;\x07\r\ntail");
    fixture.view.ensurePolished();
    fixture.view.scrollTo(1);
    fixture.view.ensurePolished();
    QTest::mouseDClick(&fixture.window, Qt::LeftButton, Qt::NoModifier, fixture.position(1.5, 0.5).toPoint());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("two words"));
}

// Part of a wrapped path or URL can't be opened as a file.
void TerminalInputTest::clippedLinks()
{
    InputFixture fixture;
    fixture.view.setSize(fixture.view.sizeForGrid(10, 2));
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.window));
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));

    fixture.session.feed("'/tmp/file name/example.c'");
    fixture.view.scrollTo(0);
    fixture.view.ensurePolished();
    QVERIFY(fixture.hoveredLinkAt(fixture.position(2.5)).isEmpty());
    QVERIFY(fixture.view.links().isEmpty());

    fixture.session.feed("\r\nhttps://ab/path/to/file");
    fixture.view.ensurePolished();
    fixture.view.scrollTo(1);
    fixture.view.ensurePolished();
    QVERIFY(fixture.hoveredLinkAt(fixture.position(2.5)).isEmpty());
    QVERIFY(fixture.view.links().isEmpty());
}

void TerminalInputTest::dropsQuotedPathsAndTextWithoutExecuting_data()
{
    QTest::addColumn<int>("mimeFormat");
    QTest::newRow("standard-uri-list") << 0;
    QTest::newRow("kde-prefer-local") << 1;
    QTest::newRow("kde-only") << 2;
}

// Dropped paths and URLs are quoted, and plain text is inserted without submitting a command.
void TerminalInputTest::dropsQuotedPathsAndTextWithoutExecuting()
{
    QFETCH(int, mimeFormat);
    InputFixture fixture;
    QVERIFY(fixture.start());
    const QString path = QStringLiteral("/tmp/a b'$(touch nope).txt");
    const QUrl remote{QStringLiteral("https://example.org/a?x=1&y=2")};
    QMimeData files;
    const QList<QUrl> urls{QUrl::fromLocalFile(path), remote};

    if (mimeFormat == 0) {
        files.setUrls(urls);
    } else if (mimeFormat == 1) {
        KUrlMimeData::setUrls({QUrl(QStringLiteral("desktop:/different")), remote}, urls, &files);
    } else {
        KUrlMimeData::setUrls(urls, {}, &files);
        files.removeFormat(QStringLiteral("text/uri-list"));
        files.removeFormat(QStringLiteral("text/plain"));
        QVERIFY(!files.hasUrls());
        QVERIFY(!files.hasText());
    }

    QDragEnterEvent enter{fixture.position().toPoint(), Qt::CopyAction | Qt::MoveAction, &files, Qt::LeftButton, Qt::NoModifier};
    QCoreApplication::sendEvent(&fixture.view, &enter);
    QVERIFY(enter.isAccepted());
    QCOMPARE(enter.dropAction(), Qt::CopyAction);
    QDropEvent drop{fixture.position(), Qt::CopyAction | Qt::MoveAction, &files, Qt::LeftButton, Qt::NoModifier};
    QCoreApplication::sendEvent(&fixture.view, &drop);
    QVERIFY(drop.isAccepted());
    QCOMPARE(drop.dropAction(), Qt::CopyAction);
    const QByteArray expected = (KShell::quoteArg(path) + QLatin1Char(' ') + KShell::quoteArg(remote.toString(QUrl::FullyEncoded)) + QLatin1Char(' ')).toUtf8();
    QTRY_COMPARE(fixture.captured(), expected);
    QVERIFY(!fixture.captured().contains('\r'));
    QVERIFY(!fixture.captured().contains('\n'));

    QMimeData text;
    text.setText(QStringLiteral("echo 日本語"));
    QDropEvent textDrop{fixture.position(), Qt::CopyAction, &text, Qt::LeftButton, Qt::NoModifier};
    QCoreApplication::sendEvent(&fixture.view, &textDrop);
    QVERIFY(textDrop.isAccepted());
    const QByteArray withText = expected + QStringLiteral("echo 日本語").toUtf8();
    QTRY_COMPARE(fixture.captured(), withText);
}

// Multiline text drops request confirmation, and drops offering only a move action are rejected.
void TerminalInputTest::confirmsMultilineDropsAndRejectsMoveOnly()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    QMimeData text;
    text.setText(QStringLiteral("first\nsecond"));
    QSignalSpy requested{&fixture.view, &TerminalView::multilinePasteRequested};
    QDropEvent drop{fixture.position(), Qt::CopyAction, &text, Qt::LeftButton, Qt::NoModifier};
    QCoreApplication::sendEvent(&fixture.view, &drop);
    QVERIFY(drop.isAccepted());
    QCOMPARE(requested.size(), 1);
    QCOMPARE(requested.first().at(1).toString(), text.text());
    QVERIFY(fixture.captured().isEmpty());
    QDropEvent moveOnly{fixture.position(), Qt::MoveAction, &text, Qt::LeftButton, Qt::NoModifier};
    QCoreApplication::sendEvent(&fixture.view, &moveOnly);
    QVERIFY(!moveOnly.isAccepted());
    QCOMPARE(requested.size(), 1);
    QVERIFY(fixture.captured().isEmpty());
}

// Rectangular selection keeps its initial mode throughout a drag and suppresses terminal mouse reports.
void TerminalInputTest::rectangularSelectionOverridesMouseReporting()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[2J\x1b[Halpha beta\r\nbravo char\r\ncider date\x1b[?1000h\x1b[?1006h");
    QTRY_VERIFY(fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().y()
                >= 2 * fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().height());
    const QPointF start{fixture.position(1.5, 0.5)};
    const QPointF end{fixture.position(3.9, 2.5)};
    QMouseEvent press{QEvent::MouseButtonPress, start, start, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier};
    fixture.mouse(press);
    // Releasing modifiers during the drag must preserve the initial selection mode.
    QMouseEvent move{QEvent::MouseMove, end, end, Qt::NoButton, Qt::LeftButton, Qt::NoModifier};
    fixture.mouse(move);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("lph\nrav\nide"));
    QMouseEvent release{QEvent::MouseButtonRelease, end, end, Qt::LeftButton, Qt::NoButton, Qt::NoModifier};
    fixture.mouse(release);
    QCOMPARE(fixture.session.selectionText(), QStringLiteral("lph\nrav\nide"));
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));
}

// Read-only mode blocks user input while preserving copying and terminal protocol replies.
void TerminalInputTest::readOnlyBlocksInputButRepliesToTerminalQueries()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?1000h\x1b[?1006h");
    fixture.session.setReadOnly(true);
    fixture.key(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
    fixture.view.requestPaste(QStringLiteral("paste"));
    QInputMethodEvent commit;
    commit.setCommitString(QStringLiteral("日本語"));
    QCoreApplication::sendEvent(&fixture.view, &commit);
    QMouseEvent press{QEvent::MouseButtonPress, fixture.position(), fixture.position(), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier};
    QCoreApplication::sendEvent(&fixture.view, &press);
    QMimeData mime;
    mime.setText(QStringLiteral("drop"));
    QDropEvent drop{fixture.position(), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier};
    QCoreApplication::sendEvent(&fixture.view, &drop);
    QVERIFY(!drop.isAccepted());
    QVERIFY(!fixture.view.inputMethodQuery(Qt::ImEnabled).toBool());
    QVERIFY(fixture.captured().isEmpty());
    fixture.view.selectAll();
    fixture.view.copy();
    QVERIFY(QGuiApplication::clipboard()->text().contains(QStringLiteral("READY")));
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));
    fixture.session.setReadOnly(false);
    fixture.key(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0nx"));
}

// Selecting text updates the clipboard only when copy-on-select is enabled.
void TerminalInputTest::copyOnSelectIsOptIn()
{
    InputFixture fixture;
    fixture.session.feed("alpha beta\r\n");
    QTRY_VERIFY(fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().y() >= fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().height());
    auto select = [&](int start, int end) {
        const QPointF first{fixture.position(start + 0.5, 0.5)};
        const QPointF last{fixture.position(end + 0.9, 0.5)};
        QMouseEvent press{QEvent::MouseButtonPress, first, first, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier};
        fixture.mouse(press);
        QMouseEvent move{QEvent::MouseMove, last, last, Qt::NoButton, Qt::LeftButton, Qt::NoModifier};
        fixture.mouse(move);
        QMouseEvent release{QEvent::MouseButtonRelease, last, last, Qt::LeftButton, Qt::NoButton, Qt::NoModifier};
        fixture.mouse(release);
    };
    QGuiApplication::clipboard()->setText(QStringLiteral("original"));
    select(0, 4);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("alpha"));
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("original"));
    QVERIFY(fixture.view.setProperty("copyOnSelect", true));
    select(6, 9);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("beta"));
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("beta"));
}

void TerminalInputTest::copyTextToPrimarySelection()
{
    TerminalView view;
    auto *clipboard = QGuiApplication::clipboard();
    const bool supported = clipboard->supportsSelection();
    const QString prior = supported ? clipboard->text(QClipboard::Selection) : QString{};

    QCOMPARE(view.copyTextToPrimarySelection(QStringLiteral("primary value")), supported);
    if (supported) {
        QCOMPARE(clipboard->text(QClipboard::Selection), QStringLiteral("primary value"));
        clipboard->setText(prior, QClipboard::Selection);
    }
    QVERIFY(!view.copyTextToPrimarySelection({}));
    QVERIFY(!view.copyTextToPrimarySelection(QString(1024 * 1024 + 1, QLatin1Char('x'))));
}

void TerminalInputTest::shiftClickExtendsSelection_data()
{
    QTest::addColumn<bool>("reverse");
    QTest::addColumn<bool>("mouseTracking");
    QTest::newRow("forward") << false << false;
    QTest::newRow("reverse") << true << false;
    QTest::newRow("mouse-tracking-forward") << false << true;
    QTest::newRow("mouse-tracking-reverse") << true << true;
}

// Shift-click resumes a mouse selection and publishes the extended text only on release.
void TerminalInputTest::shiftClickExtendsSelection()
{
    QFETCH(bool, reverse);
    QFETCH(bool, mouseTracking);
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[2J\x1b[H0123456789");

    if (mouseTracking) {
        fixture.session.feed("\x1b[?1000h\x1b[?1006h");
    }

    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    QVERIFY(fixture.view.setProperty("copyOnSelect", true));
    const auto modifiers{mouseTracking ? Qt::ShiftModifier : Qt::NoModifier};
    const QPoint start{fixture.position(reverse ? 7.9 : 1.1, 0.5).toPoint()};
    const QPoint end{fixture.position(reverse ? 5.1 : 3.9, 0.5).toPoint()};
    QTest::mousePress(&fixture.window, Qt::LeftButton, modifiers, start);
    QTest::mouseMove(&fixture.window, end);
    QTest::mouseRelease(&fixture.window, Qt::LeftButton, modifiers, end);
    const QString initial{reverse ? QStringLiteral("567") : QStringLiteral("123")};
    QCOMPARE(fixture.view.selectedText(), initial);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), initial);

    const QPoint extended{fixture.position(reverse ? 2.1 : 6.9, 0.5).toPoint()};
    QTest::mousePress(&fixture.window, Qt::LeftButton, Qt::ShiftModifier, extended);
    QCOMPARE(fixture.view.selectedText(), reverse ? QStringLiteral("234567") : QStringLiteral("123456"));
    QCOMPARE(QGuiApplication::clipboard()->text(), initial);
    const QPoint dragged{fixture.position(reverse ? 0.1 : 8.9, 0.5).toPoint()};
    QTest::mouseMove(&fixture.window, dragged);
    const QString result{reverse ? QStringLiteral("01234567") : QStringLiteral("12345678")};
    QCOMPARE(fixture.view.selectedText(), result);
    QTest::mouseRelease(&fixture.window, Qt::LeftButton, Qt::ShiftModifier, dragged);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), result);
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));
}

// Shift-click extends from the original content after output and scrolling move it out of view.
void TerminalInputTest::shiftClickAfterScrolling()
{
    InputFixture fixture;
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.window));
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    fixture.session.feed("anchor text");
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    QTest::mousePress(&fixture.window, Qt::LeftButton, Qt::NoModifier, fixture.position(0.1, 0.5).toPoint());
    QTest::mouseMove(&fixture.window, fixture.position(5.9, 0.5).toPoint());
    QTest::mouseRelease(&fixture.window, Qt::LeftButton, Qt::NoModifier, fixture.position(5.9, 0.5).toPoint());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("anchor"));
    fixture.session.feed(QByteArray("\r\nmore text").repeated(100));
    fixture.view.scrollTo(0);
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("anchor"));
    fixture.view.scrollHistory({}, {0, -120});
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    QVERIFY(fixture.view.scrollPosition() > 0);
    const QPoint end{fixture.position(8.9, 0.5).toPoint()};
    QTest::mouseClick(&fixture.window, Qt::LeftButton, Qt::ShiftModifier, end);
    const QString selected{fixture.view.selectedText()};
    QVERIFY(selected.startsWith(QStringLiteral("anchor text\nmore text")));
    QVERIFY(selected.endsWith(QStringLiteral("more text")));
    const qreal position{fixture.view.scrollPosition()};
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    QCOMPARE(fixture.view.scrollPosition(), position);
}

void TerminalInputTest::shiftClickWithoutAnchor_data()
{
    QTest::addColumn<int>("change");
    QTest::newRow("clear") << 0;
    QTest::newRow("select-all") << 1;
    QTest::newRow("reset") << 2;
    QTest::newRow("alternate-screen") << 3;
}

// Clearing, replacing or resetting a selection makes Shift-click start a new gesture.
void TerminalInputTest::shiftClickWithoutAnchor()
{
    QFETCH(int, change);
    InputFixture fixture;
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.window));
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    fixture.session.feed("0123456789");
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    QTest::mousePress(&fixture.window, Qt::LeftButton, Qt::NoModifier, fixture.position(0.1, 0.5).toPoint());
    QTest::mouseMove(&fixture.window, fixture.position(2.9, 0.5).toPoint());
    QTest::mouseRelease(&fixture.window, Qt::LeftButton, Qt::NoModifier, fixture.position(2.9, 0.5).toPoint());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("012"));

    switch (change) {
    case 0:
        fixture.view.clearSearch();
        break;
    case 1:
        fixture.view.selectAll();
        break;
    case 2:
        fixture.session.feed(
            "\x1b"
            "c0123456789");
        break;
    case 3:
        fixture.session.feed("\x1b[?1049h\x1b[H0123456789");
        break;
    }

    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    QTest::mousePress(&fixture.window, Qt::LeftButton, Qt::ShiftModifier, fixture.position(5.1, 0.5).toPoint());
    QVERIFY(!fixture.view.hasSelection());
    QTest::mouseMove(&fixture.window, fixture.position(7.9, 0.5).toPoint());
    QTest::mouseRelease(&fixture.window, Qt::LeftButton, Qt::ShiftModifier, fixture.position(7.9, 0.5).toPoint());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("567"));
}

// The keyboard cursor follows the selection as rows move in and out of view.
void TerminalInputTest::keyboardSelectionFollowsOutput()
{
    InputFixture fixture;
    fixture.view.setSize(fixture.view.sizeForGrid(12, 4));
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.window));
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    fixture.session.feed("a\r\nb\r\nc\r\nd\r");
    fixture.view.ensurePolished();
    fixture.view.setKeyboardSelectionMode(true);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("d"));

    fixture.session.feed("\r\ne\r");
    QTRY_COMPARE(fixture.view.selectionCursorRectangle().center(), fixture.position(0.5, 2.5));
    fixture.view.setSize(fixture.view.sizeForGrid(12, 2));
    QTRY_COMPARE(fixture.view.selectionCursorRectangle().center(), fixture.position());
    fixture.view.scrollTo(0);
    QTRY_VERIFY(fixture.view.selectionCursorRectangle().isEmpty());
    QVERIFY(fixture.view.keyboardSelectionMode());
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("d"));
    fixture.view.scrollLines(2);
    QTRY_COMPARE(fixture.view.selectionCursorRectangle().center(), fixture.position(0.5, 1.5));
}

// Keyboard selection handles wide cells and copying without sending keys or IME commits to the child.
void TerminalInputTest::keyboardSelectionDoesNotSendInput()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[2J\x1b[Halpha beta");
    QTRY_VERIFY(fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().left()
                > fixture.origin.x() + 9 * fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().width());
    fixture.view.setKeyboardSelectionMode(true);
    QVERIFY(fixture.view.keyboardSelectionMode());
    QVERIFY(!fixture.view.inputMethodQuery(Qt::ImEnabled).toBool());
    QInputMethodEvent commit;
    commit.setCommitString(QStringLiteral("日本語"));
    QCoreApplication::sendEvent(&fixture.view, &commit);
    fixture.key(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("a"));
    fixture.key(QEvent::KeyPress, Qt::Key_Right, Qt::ShiftModifier);
    fixture.key(QEvent::KeyPress, Qt::Key_Right, Qt::ShiftModifier);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("alp"));
    fixture.key(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
    QVERIFY(!fixture.view.keyboardSelectionMode());
    QVERIFY(fixture.view.inputMethodQuery(Qt::ImEnabled).toBool());
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("alp"));
    QVERIFY(fixture.captured().isEmpty());
    fixture.session.feed(QStringLiteral("\x1b[2J\x1b[HA界B").toUtf8());
    QTRY_VERIFY(fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().left()
                < fixture.origin.x() + 5 * fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().width());
    fixture.view.setKeyboardSelectionMode(true);
    fixture.key(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
    fixture.key(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("界"));
    QCOMPARE(fixture.view.selectionCursorRectangle().width(), 2 * fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().width());
    fixture.key(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("B"));
    fixture.key(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QVERIFY(!fixture.view.keyboardSelectionMode());

    // A frame can be stale when output removes the native selection. Neither
    // the copy gesture nor a held Return may reach the foreground process.
    for (const int key : {Qt::Key_C, Qt::Key_Return}) {
        fixture.view.setKeyboardSelectionMode(true);
        fixture.session.terminal()->clearSelection();
        const auto mods = key == Qt::Key_C ? Qt::ControlModifier : Qt::NoModifier;
        const QString text = key == Qt::Key_C ? QString(QChar(3)) : QStringLiteral("\r");
        fixture.key(QEvent::KeyPress, key, mods, text);
        QVERIFY(!fixture.view.keyboardSelectionMode());
        QKeyEvent repeat(QEvent::KeyPress, key, mods, text, true);
        QCoreApplication::sendEvent(&fixture.view, &repeat);
        fixture.key(QEvent::KeyRelease, key, mods, text);
    }
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));
}

void TerminalInputTest::fontSizeAndZoom()
{
    InputFixture fixture;
    auto &view = fixture.view;
    view.setFontPointSize(13.5);
    QSignalSpy changed(&view, &TerminalView::fontChanged);
    view.zoomIn();
    QCOMPARE(view.fontPointSize(), 13.5);
    QCOMPARE(view.effectiveFontPointSize(), 14.5);
    QVERIFY(!changed.isEmpty());
    const auto grid = view.sizeForGrid(80, 24);
    view.setFontPointSize(view.effectiveFontPointSize());
    QCOMPARE(fixture.session.zoomOffset(), 0.0);
    QCOMPARE(view.effectiveFontPointSize(), 14.5);
    QCOMPARE(view.sizeForGrid(80, 24), grid);

    view.zoomOut();
    view.setFontPointSize(20);
    QCOMPARE(view.effectiveFontPointSize(), 13.5);
    view.resetZoom();
    QCOMPARE(view.effectiveFontPointSize(), 20.0);
    view.setFontPointSize(71.5);
    view.zoomIn();
    QCOMPARE(view.effectiveFontPointSize(), 72.0);
    view.setFontPointSize(72);
    QCOMPARE(view.effectiveFontPointSize(), 72.0);
    view.zoomOut();
    QCOMPARE(view.effectiveFontPointSize(), 71.0);
    view.resetZoom();
    view.setFontPointSize(6);
    view.zoomOut();
    QCOMPARE(view.effectiveFontPointSize(), 6.0);
    view.zoomIn();
    QCOMPARE(view.effectiveFontPointSize(), 7.0);
}

// Padding shifts cell geometry, updates sizeForGrid, clamps out-of-range values, and ignores non-finite input.
void TerminalInputTest::paddingUpdatesLayoutAndClamps()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    QCOMPARE(fixture.view.padding(), 1.0);
    const QSizeF defaultSize{fixture.view.sizeForGrid(20, 10)};
    const QPointF defaultOrigin{fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().topLeft()};
    QCOMPARE(defaultOrigin.y(), 1.0);

    QSignalSpy spy(&fixture.view, &TerminalView::paddingChanged);
    fixture.view.setPadding(8.0);
    QCOMPARE(fixture.view.padding(), 8.0);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(fixture.view.sizeForGrid(20, 10), defaultSize + QSizeF(14.0, 14.0));
    QCOMPARE(fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().topLeft(), defaultOrigin + QPointF(7.0, 7.0));

    fixture.view.setPadding(-5.0);
    QCOMPARE(fixture.view.padding(), 0.0);
    QCOMPARE(spy.count(), 2);

    fixture.view.setPadding(200.0);
    QCOMPARE(fixture.view.padding(), 64.0);
    QCOMPARE(spy.count(), 3);

    fixture.view.setPadding(std::numeric_limits<qreal>::quiet_NaN());
    fixture.view.setPadding(std::numeric_limits<qreal>::infinity());
    QCOMPARE(fixture.view.padding(), 64.0);
    QCOMPARE(spy.count(), 3);
}

int main(int argc, char **argv)
{
    QTemporaryDir configuration;

    if (!configuration.isValid()) {
        return 1;
    }

    qputenv("XDG_CONFIG_HOME", QFile::encodeName(configuration.path()));
    QGuiApplication application(argc, argv);
    KLocalizedString::setApplicationDomain("kwi");
    TerminalInputTest test;

    return QTest::qExec(&test, argc, argv);
}

#include "terminalinputtest.moc"
