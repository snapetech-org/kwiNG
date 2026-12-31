// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "Frame.h"
#include "ProcessTestSupport.h"
#include "Session.h"
#include "TerminalView.h"

#include <KLocalizedString>
#include <KShell>
#include <KUrlMimeData>
#include <QByteArray>
#include <QChar>
#include <QClipboard>
#include <QBuffer>
#include <QCoreApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QImage>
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
    Session session;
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
    void promptsForTabConversionBeforePasteReview();
    void advancedPasteTransformsAreBounded();
    void clipboardTextRepresentationsAreEditableAndBounded();
    void pasteFileBase64UsesOneLocalClipboardFile();
    void quickPasteUsesDefaultPacedChunks();
    void pasteRateControlsChangeChunkingAndClamp();
    void customPasteRatesStayBoundedAndAdjust();
    void slowPasteUsesPacedBracketedChunks();
    void slowPasteRequiresReviewAndCanBeCancelled();
    void slowPasteStopsWhenReadOnlyOrClosed();
    void reportsMouseTrackingModes_data();
    void reportsMouseTrackingModes();
    void mouseShiftCapture_data();
    void mouseShiftCapture();
    void reportsWheelDirections_data();
    void reportsWheelDirections();
    void wheelReportsDropLocalRemainders();
    void alternateScrollHonorsMode();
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
    void copiesSelectionAsRichAndControlSequenceFormats();
    void shiftClickExtendsSelection_data();
    void shiftClickExtendsSelection();
    void shiftClickAfterScrolling();
    void shiftClickWithoutAnchor_data();
    void shiftClickWithoutAnchor();
    void keyboardSelectionFollowsOutput();
    void keyboardSelectionDoesNotSendInput();
    void paddingUpdatesLayoutAndClamps();
    void backgroundImageVisibilityChanges();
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
    fixture.view.paste();
    QCOMPARE(requested.size(), 1);
    QVERIFY(fixture.captured().isEmpty());
    QCOMPARE(requested.first().at(0).value<Kwi::Session *>(), &fixture.session);
    fixture.session.pasteApprovedText(requested.first().at(1).toString());
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[200~one\rtwo[201~\t") + QStringLiteral("\u202eשלום👩‍💻").toUtf8() + QByteArray("\x1b[201~"));
}

// The optional tab prompt precedes multiline approval and can resume normal or paced paste without prompting twice.
void TerminalInputTest::promptsForTabConversionBeforePasteReview()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.view.setPromptConvertTabsToSpaces(true);
    QSignalSpy tabPrompt{&fixture.view, &TerminalView::tabsToSpacesPasteRequested};
    QSignalSpy multilinePrompt{&fixture.view, &TerminalView::multilinePasteRequested};
    QSignalSpy slowMultilinePrompt{&fixture.view, &TerminalView::slowMultilinePasteRequested};

    const QString multiline{QStringLiteral("one\ttwo\nthree")};
    fixture.view.requestPaste(multiline);
    QCOMPARE(tabPrompt.size(), 1);
    QCOMPARE(tabPrompt.first().at(0).value<Kwi::Session *>(), &fixture.session);
    QCOMPARE(tabPrompt.first().at(1).toString(), multiline);
    QCOMPARE(tabPrompt.first().at(2).toBool(), false);
    QCOMPARE(multilinePrompt.size(), 0);
    QVERIFY(fixture.captured().isEmpty());

    fixture.view.requestPasteAfterTabConversionReview(QStringLiteral("one    two\nthree"));
    QCOMPARE(multilinePrompt.size(), 1);
    QCOMPARE(multilinePrompt.first().at(1).toString(), QStringLiteral("one    two\nthree"));
    QVERIFY(fixture.captured().isEmpty());

    QVERIFY(fixture.view.requestSlowPaste(QStringLiteral("one\ttwo")));
    QCOMPARE(tabPrompt.size(), 2);
    QCOMPARE(tabPrompt.last().at(2).toBool(), true);
    QCOMPARE(slowMultilinePrompt.size(), 0);
    QVERIFY(fixture.view.requestSlowPasteAfterTabConversionReview(QStringLiteral("one    two")));
    QTRY_COMPARE(fixture.captured(), QByteArrayLiteral("one    two"));
}

// Advanced Paste applies reversible text transforms and rejects invalid or oversized input.
void TerminalInputTest::advancedPasteTransformsAreBounded()
{
    InputFixture fixture;
    const auto escaped{fixture.view.transformPasteText(QStringLiteral("two words\\path"), QStringLiteral("escape_special"))};
    QVERIFY(escaped.value(QStringLiteral("ok")).toBool());
    QCOMPARE(escaped.value(QStringLiteral("text")).toString(), QStringLiteral("two\\ words\\\\path"));

    const QString source{QStringLiteral("שלום 👩‍💻")};
    const auto encoded{fixture.view.transformPasteText(source, QStringLiteral("base64_encode"))};
    QVERIFY(encoded.value(QStringLiteral("ok")).toBool());
    QCOMPARE(encoded.value(QStringLiteral("text")).toString(), QString::fromLatin1(source.toUtf8().toBase64()));
    const auto decoded{fixture.view.transformPasteText(encoded.value(QStringLiteral("text")).toString(), QStringLiteral("base64_decode"))};
    QVERIFY(decoded.value(QStringLiteral("ok")).toBool());
    QCOMPARE(decoded.value(QStringLiteral("text")).toString(), source);
    QVERIFY(!fixture.view.transformPasteText(QStringLiteral("not base64!"), QStringLiteral("base64_decode")).value(QStringLiteral("ok")).toBool());
    QVERIFY(!fixture.view.transformPasteText(QStringLiteral("/w=="), QStringLiteral("base64_decode")).value(QStringLiteral("ok")).toBool());

    const QString urlSource{QStringLiteral("hello world/שלום?")};
    const auto urlEncoded{fixture.view.transformPasteText(urlSource, QStringLiteral("url_component_encode"))};
    QVERIFY(urlEncoded.value(QStringLiteral("ok")).toBool());
    QCOMPARE(urlEncoded.value(QStringLiteral("text")).toString(), QStringLiteral("hello%20world%2F%D7%A9%D7%9C%D7%95%D7%9D%3F"));
    const auto urlDecoded{fixture.view.transformPasteText(urlEncoded.value(QStringLiteral("text")).toString(), QStringLiteral("url_component_decode"))};
    QVERIFY(urlDecoded.value(QStringLiteral("ok")).toBool());
    QCOMPARE(urlDecoded.value(QStringLiteral("text")).toString(), urlSource);
    QVERIFY(!fixture.view.transformPasteText(QStringLiteral("broken%2"), QStringLiteral("url_component_decode")).value(QStringLiteral("ok")).toBool());
    QVERIFY(!fixture.view.transformPasteText(QStringLiteral("broken%XZ"), QStringLiteral("url_component_decode")).value(QStringLiteral("ok")).toBool());
    QVERIFY(!fixture.view.transformPasteText(QStringLiteral("%FF"), QStringLiteral("url_component_decode")).value(QStringLiteral("ok")).toBool());

    const auto formattedJson{fixture.view.transformPasteText(QStringLiteral("{\"name\":\"kwiNG\",\"ok\":true,\"items\":[1,2]}"), QStringLiteral("pretty_json"))};
    QVERIFY(formattedJson.value(QStringLiteral("ok")).toBool());
    QCOMPARE(formattedJson.value(QStringLiteral("text")).toString(), QStringLiteral("{\n    \"items\": [\n        1,\n        2\n    ],\n    \"name\": \"kwiNG\",\n    \"ok\": true\n}\n"));
    QVERIFY(!fixture.view.transformPasteText(QStringLiteral("{invalid}"), QStringLiteral("pretty_json")).value(QStringLiteral("ok")).toBool());

    const auto tabsToSpaces{fixture.view.transformPasteText(QStringLiteral("a\tb\n\tend"), QStringLiteral("tabs_to_spaces"), QStringLiteral("4"))};
    QVERIFY(tabsToSpaces.value(QStringLiteral("ok")).toBool());
    QCOMPARE(tabsToSpaces.value(QStringLiteral("text")).toString(), QStringLiteral("a    b\n    end"));
    QVERIFY(!fixture.view.transformPasteText(QStringLiteral("a\tb"), QStringLiteral("tabs_to_spaces"), QStringLiteral("17")).value(QStringLiteral("ok")).toBool());

    const auto replaced{fixture.view.transformPasteText(QStringLiteral("name=alpha"), QStringLiteral("regex_replace"), QStringLiteral("name=(.+)"), QStringLiteral("user=\\1"))};
    QVERIFY(replaced.value(QStringLiteral("ok")).toBool());
    QCOMPARE(replaced.value(QStringLiteral("text")).toString(), QStringLiteral("user=alpha"));
    QVERIFY(!fixture.view.transformPasteText(QStringLiteral("text"), QStringLiteral("regex_replace"), QStringLiteral("("), QString{}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!fixture.view.transformPasteText(QStringLiteral("text"), QStringLiteral("regex_replace"), QStringLiteral("a").repeated(257), QString{}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!fixture.view.transformPasteText(QStringLiteral("x").repeated(4 * 1024 * 1024 + 1), QStringLiteral("escape_special")).value(QStringLiteral("ok")).toBool());
}

// Advanced Paste exposes only bounded text forms of clipboard representations.
void TerminalInputTest::clipboardTextRepresentationsAreEditableAndBounded()
{
    InputFixture fixture;
    QMimeData plain;
    plain.setText(QStringLiteral("plain text"));
    const QVariantList plainRepresentations = TerminalView::textRepresentationsForMimeData(&plain);
    QCOMPARE(plainRepresentations.size(), 1);
    QCOMPARE(plainRepresentations.first().metaType(), QMetaType::fromType<QVariantMap>());
    QCOMPARE(plainRepresentations.first().toMap().value(QStringLiteral("mimeType")).toString(), QStringLiteral("text/plain"));
    QCOMPARE(plainRepresentations.first().toMap().value(QStringLiteral("text")).toString(), QStringLiteral("plain text"));

    QMimeData html;
    html.setHtml(QStringLiteral("<p>formatted <b>text</b></p>"));
    const QVariantList htmlRepresentations = TerminalView::textRepresentationsForMimeData(&html);
    QCOMPARE(htmlRepresentations.size(), 1);
    QCOMPARE(htmlRepresentations.first().toMap().value(QStringLiteral("mimeType")).toString(), QStringLiteral("text/html"));
    QVERIFY(htmlRepresentations.first().toMap().value(QStringLiteral("text")).toString().contains(QStringLiteral("formatted text")));
    QVERIFY(!htmlRepresentations.first().toMap().value(QStringLiteral("text")).toString().contains(QStringLiteral("<b>")));

    QMimeData urls;
    urls.setUrls({QUrl::fromLocalFile(QStringLiteral("/tmp/a file.txt")), QUrl(QStringLiteral("https://example.test/a%20b"))});
    const QVariantList urlRepresentations = TerminalView::textRepresentationsForMimeData(&urls);
    QCOMPARE(urlRepresentations.size(), 2);
    QCOMPARE(urlRepresentations.at(1).toMap().value(QStringLiteral("mimeType")).toString(), QStringLiteral("text/uri-list"));
    QCOMPARE(urlRepresentations.at(1).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("/tmp/a file.txt\nhttps://example.test/a%20b"));

    QMimeData oversized;
    oversized.setHtml(QStringLiteral("<p>") + QString(4 * 1024 * 1024, QLatin1Char('x')) + QStringLiteral("</p>"));
    QVERIFY(TerminalView::textRepresentationsForMimeData(&oversized).isEmpty());

    QMimeData binaryOnly;
    binaryOnly.setData(QStringLiteral("image/png"), QByteArrayLiteral("fake-png"));
    QVERIFY(TerminalView::textRepresentationsForMimeData(&binaryOnly).isEmpty());

    QMimeData imageClipboard;
    QImage sourceImage{8, 6, QImage::Format_ARGB32};
    sourceImage.fill(QColor(220, 35, 70, 180));
    imageClipboard.setImageData(sourceImage);
    const QVariantList imageRepresentations = TerminalView::textRepresentationsForMimeData(&imageClipboard);
    QCOMPARE(imageRepresentations.size(), 1);
    const QVariantMap imageRepresentation{imageRepresentations.first().toMap()};
    QCOMPARE(imageRepresentation.value(QStringLiteral("mimeType")).toString(), QStringLiteral("image/png"));
    const QByteArray encodedImage{imageRepresentation.value(QStringLiteral("text")).toString().toLatin1()};
    const auto decodedPng{QByteArray::fromBase64Encoding(encodedImage, QByteArray::AbortOnBase64DecodingErrors)};
    QVERIFY(decodedPng);
    QCOMPARE(decodedPng.decoded.toBase64(), encodedImage);
    QImage decodedImage;
    QVERIFY(decodedImage.loadFromData(decodedPng.decoded, "PNG"));
    QCOMPARE(decodedImage.size(), sourceImage.size());
    QCOMPARE(decodedImage.pixelColor(2, 3), sourceImage.pixelColor(2, 3));
    QVERIFY(imageRepresentation.value(QStringLiteral("text")).toString().toUtf8().size() <= 4 * 1024 * 1024);

    QMimeData oversizedImage;
    oversizedImage.setImageData(QImage{2049, 1, QImage::Format_ARGB32});
    QVERIFY(TerminalView::textRepresentationsForMimeData(&oversizedImage).isEmpty());
    QMimeData tooManyPixels;
    tooManyPixels.setImageData(QImage{2048, 1025, QImage::Format_ARGB32});
    QVERIFY(TerminalView::textRepresentationsForMimeData(&tooManyPixels).isEmpty());
    QImage overMemoryBudget{1500, 1000, QImage::Format_RGBA32FPx4};
    QVERIFY(overMemoryBudget.sizeInBytes() > 16 * 1024 * 1024);
    QMimeData oversizedMemory;
    oversizedMemory.setImageData(overMemoryBudget);
    QVERIFY(TerminalView::textRepresentationsForMimeData(&oversizedMemory).isEmpty());

    QImage noisyImage{1024, 1024, QImage::Format_ARGB32};
    for (int y = 0; y < noisyImage.height(); ++y) {
        auto *row{reinterpret_cast<QRgb *>(noisyImage.scanLine(y))};
        for (int x = 0; x < noisyImage.width(); ++x) {
            const quint32 value{quint32(x) * 2654435761u ^ quint32(y) * 2246822519u ^ quint32(x + y * 1024) * 1664525u};
            row[x] = qRgba(int(value >> 24), int(value >> 16), int(value >> 8), 255);
        }
    }
    QByteArray noisyPng;
    QBuffer noisyBuffer{&noisyPng};
    QVERIFY(noisyBuffer.open(QIODevice::WriteOnly));
    QVERIFY(noisyImage.save(&noisyBuffer, "PNG"));
    QVERIFY(noisyPng.size() > 3 * 1024 * 1024);
    QMimeData oversizedEncoding;
    oversizedEncoding.setImageData(noisyImage);
    QVERIFY(TerminalView::textRepresentationsForMimeData(&oversizedEncoding).isEmpty());
}

// File Base64 paste reads exactly one bounded local file from the clipboard.
void TerminalInputTest::pasteFileBase64UsesOneLocalClipboardFile()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path{directory.filePath(QStringLiteral("payload.bin"))};
    const QByteArray contents{"local\0payload", 13};
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(contents), contents.size());
    file.close();

    auto *mime = new QMimeData;
    mime->setUrls({QUrl::fromLocalFile(path)});
    QGuiApplication::clipboard()->setMimeData(mime);
    QVERIFY(fixture.view.pasteFileBase64());
    QTRY_COMPARE_WITH_TIMEOUT(fixture.captured(), contents.toBase64(), 1000);

    auto *multipleFiles = new QMimeData;
    multipleFiles->setUrls({QUrl::fromLocalFile(path), QUrl::fromLocalFile(path)});
    QGuiApplication::clipboard()->setMimeData(multipleFiles);
    QVERIFY(!fixture.view.pasteFileBase64());

    const QString oversizedPath{directory.filePath(QStringLiteral("oversized.bin"))};
    QFile oversized{oversizedPath};
    QVERIFY(oversized.open(QIODevice::WriteOnly));
    QVERIFY(oversized.resize(16 * 1024 * 1024 + 1));
    oversized.close();
    auto *oversizedMime = new QMimeData;
    oversizedMime->setUrls({QUrl::fromLocalFile(oversizedPath)});
    QGuiApplication::clipboard()->setMimeData(oversizedMime);
    QVERIFY(!fixture.view.pasteFileBase64());
}

// Regular paste uses iTerm2's documented 1,024-byte and 10 ms default pacing.
void TerminalInputTest::quickPasteUsesDefaultPacedChunks()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?2004h");
    QCOMPARE(fixture.session.quickPasteChunkBytes(), 1024);
    QCOMPARE(fixture.session.quickPasteDelayMs(), 10);
    const QString text{QStringLiteral("x").repeated(1100)};
    const QByteArray expected{QByteArray("\x1b[200~") + text.toUtf8() + QByteArray("\x1b[201~")};
    QElapsedTimer elapsed;
    elapsed.start();

    QVERIFY(fixture.session.pasteApprovedText(text));
    QVERIFY(fixture.session.pasteInProgress());
    QTRY_COMPARE_WITH_TIMEOUT(fixture.captured(), expected, 1000);
    QVERIFY(elapsed.elapsed() >= 8);
    QVERIFY(!fixture.session.pasteInProgress());
}

// Faster/slower controls change both chunk size and delay, with bounded rates.
void TerminalInputTest::pasteRateControlsChangeChunkingAndClamp()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?2004h");
    QVERIFY(fixture.session.adjustQuickPasteSpeed(-1));
    QCOMPARE(fixture.session.quickPasteChunkBytes(), 512);
    QCOMPARE(fixture.session.quickPasteDelayMs(), 20);
    const QString quickText{QStringLiteral("q").repeated(600)};
    const QByteArray quickExpected{QByteArray("\x1b[200~") + quickText.toUtf8() + QByteArray("\x1b[201~")};
    QElapsedTimer quickElapsed;
    quickElapsed.start();
    QVERIFY(fixture.session.pasteApprovedText(quickText));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.captured(), quickExpected, 1000);
    QVERIFY(quickElapsed.elapsed() >= 15);
    QVERIFY(fixture.session.adjustQuickPasteSpeed(1));

    QCOMPARE(fixture.session.slowPasteChunkBytes(), 16);
    QCOMPARE(fixture.session.slowPasteDelayMs(), 125);
    const QString slowText{QStringLiteral("s").repeated(40)};
    const QByteArray slowExpected{QByteArray("\x1b[200~") + slowText.toUtf8() + QByteArray("\x1b[201~")};
    QSignalSpy finished{&fixture.session, &Session::slowPasteFinished};
    QElapsedTimer slowElapsed;
    slowElapsed.start();
    QVERIFY(fixture.session.pasteApprovedTextSlow(slowText));
    QTRY_VERIFY_WITH_TIMEOUT(fixture.captured().size() >= quickExpected.size() + 16, 1000);
    QVERIFY(fixture.session.adjustSlowPasteSpeed(1));
    QCOMPARE(fixture.session.slowPasteChunkBytes(), 32);
    QCOMPARE(fixture.session.slowPasteDelayMs(), 80);
    QTRY_COMPARE_WITH_TIMEOUT(fixture.captured(), quickExpected + slowExpected, 1000);
    QVERIFY(slowElapsed.elapsed() >= 65);
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.first().at(0).toBool(), true);

    while (fixture.session.adjustQuickPasteSpeed(-1)) {
    }
    QCOMPARE(fixture.session.quickPasteChunkBytes(), 64);
    QVERIFY(!fixture.session.adjustQuickPasteSpeed(-1));
    while (fixture.session.adjustSlowPasteSpeed(-1)) {
    }
    QCOMPARE(fixture.session.slowPasteChunkBytes(), 1);
    QCOMPARE(fixture.session.slowPasteDelayMs(), 1000);
    QVERIFY(!fixture.session.adjustSlowPasteSpeed(-1));
    while (fixture.session.adjustSlowPasteSpeed(1)) {
    }
    QCOMPARE(fixture.session.slowPasteChunkBytes(), 256);
    QVERIFY(!fixture.session.adjustSlowPasteSpeed(1));
}

void TerminalInputTest::customPasteRatesStayBoundedAndAdjust()
{
    InputFixture fixture;
    QVERIFY(fixture.session.setQuickPasteRate(1536, 7));
    QCOMPARE(fixture.session.quickPasteChunkBytes(), 1536);
    QCOMPARE(fixture.session.quickPasteDelayMs(), 7);
    QVERIFY(fixture.session.adjustQuickPasteSpeed(1));
    QCOMPARE(fixture.session.quickPasteChunkBytes(), 3072);
    QCOMPARE(fixture.session.quickPasteDelayMs(), 4);

    QVERIFY(fixture.session.setQuickPasteRate(1, 0));
    QCOMPARE(fixture.session.quickPasteChunkBytes(), 64);
    QCOMPARE(fixture.session.quickPasteDelayMs(), 1);
    QVERIFY(fixture.session.adjustQuickPasteSpeed(-1));
    QCOMPARE(fixture.session.quickPasteChunkBytes(), 64);
    QCOMPARE(fixture.session.quickPasteDelayMs(), 2);
    QVERIFY(fixture.session.setQuickPasteRate(64, 250));
    QVERIFY(!fixture.session.adjustQuickPasteSpeed(-1));
    QVERIFY(fixture.session.setQuickPasteRate(16384, 1));
    QVERIFY(!fixture.session.adjustQuickPasteSpeed(1));

    QVERIFY(fixture.session.setSlowPasteRate(23, 175));
    QCOMPARE(fixture.session.slowPasteChunkBytes(), 23);
    QCOMPARE(fixture.session.slowPasteDelayMs(), 175);
    QVERIFY(fixture.session.adjustSlowPasteSpeed(-1));
    QCOMPARE(fixture.session.slowPasteChunkBytes(), 11);
    QCOMPARE(fixture.session.slowPasteDelayMs(), 350);
    QVERIFY(fixture.session.setSlowPasteRate(0, 5000));
    QCOMPARE(fixture.session.slowPasteChunkBytes(), 1);
    QCOMPARE(fixture.session.slowPasteDelayMs(), 1000);
    QVERIFY(!fixture.session.adjustSlowPasteSpeed(-1));
    QVERIFY(fixture.session.setSlowPasteRate(256, 1));
    QVERIFY(!fixture.session.adjustSlowPasteSpeed(1));
}

// Slow paste preserves one bracketed stream while pacing later byte chunks.
void TerminalInputTest::slowPasteUsesPacedBracketedChunks()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?2004h");
    QSignalSpy finished{&fixture.session, &Session::slowPasteFinished};
    QElapsedTimer elapsed;
    elapsed.start();

    QVERIFY(fixture.session.pasteApprovedTextSlow(QStringLiteral("abcdefghijklmnopq")));
    QVERIFY(fixture.session.slowPasteInProgress());
    QTRY_COMPARE_WITH_TIMEOUT(fixture.captured(), QByteArray("\x1b[200~abcdefghijklmnopq\x1b[201~"), 1000);
    QVERIFY(elapsed.elapsed() >= 100);
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.takeFirst().at(0).toBool(), true);
    QVERIFY(!fixture.session.slowPasteInProgress());
}

// Multiline slow paste keeps the confirmation and cancellation closes an already-open bracketed paste.
void TerminalInputTest::slowPasteRequiresReviewAndCanBeCancelled()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?2004h");
    QGuiApplication::clipboard()->setText(QStringLiteral("a").repeated(64) + QLatin1Char('\n') + QStringLiteral("tail"));
    QSignalSpy requested{&fixture.view, &TerminalView::slowMultilinePasteRequested};
    QSignalSpy finished{&fixture.session, &Session::slowPasteFinished};
    QVERIFY(fixture.view.pasteSlow());
    QCOMPARE(requested.size(), 1);
    QVERIFY(fixture.captured().isEmpty());
    QCOMPARE(requested.first().at(0).value<Kwi::Session *>(), &fixture.session);

    QVERIFY(fixture.session.pasteApprovedTextSlow(requested.first().at(1).toString()));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.captured().size(), 16, 1000);
    const QByteArray firstChunk{fixture.captured()};
    QVERIFY(firstChunk.startsWith("\x1b[200~"));
    fixture.session.cancelSlowPaste();
    const QByteArray cancelledStream{firstChunk + QByteArray("\x1b[201~")};
    QTRY_COMPARE_WITH_TIMEOUT(fixture.captured(), cancelledStream, 500);
    QTest::qWait(160);
    QCOMPARE(fixture.captured(), cancelledStream);
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.takeFirst().at(0).toBool(), false);
    QVERIFY(!fixture.session.slowPasteInProgress());
}

// Read-only changes and session close stop a paced transfer without leaving bracketed paste open.
void TerminalInputTest::slowPasteStopsWhenReadOnlyOrClosed()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    fixture.session.feed("\x1b[?2004h");
    QSignalSpy finished{&fixture.session, &Session::slowPasteFinished};

    QVERIFY(fixture.session.pasteApprovedTextSlow(QStringLiteral("read-only-").repeated(8)));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.captured().size(), 16, 1000);
    const QByteArray firstChunk{fixture.captured()};
    fixture.session.setReadOnly(true);
    const QByteArray readOnlyStream{firstChunk + QByteArray("\x1b[201~")};
    QTRY_COMPARE_WITH_TIMEOUT(fixture.captured(), readOnlyStream, 500);
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.first().at(0).toBool(), false);
    QTest::qWait(160);
    QCOMPARE(fixture.captured(), readOnlyStream);

    fixture.session.setReadOnly(false);
    QVERIFY(fixture.session.pasteApprovedTextSlow(QStringLiteral("session-close-").repeated(8)));
    QTRY_VERIFY_WITH_TIMEOUT(fixture.captured().size() >= readOnlyStream.size() + 16, 1000);
    const QByteArray secondChunk{fixture.captured()};
    fixture.session.close();
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, 500);
    QCOMPARE(finished.last().at(0).toBool(), false);
    QVERIFY(!fixture.session.slowPasteInProgress());
    QTest::qWait(160);
    QCOMPARE(fixture.captured(), secondChunk);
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

    QDragEnterEvent enter{fixture.position(), Qt::CopyAction | Qt::MoveAction, &files, Qt::LeftButton, Qt::NoModifier};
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

// Rich copy keeps plain text, styled HTML escapes terminal content, and VT copy generates style controls.
void TerminalInputTest::copiesSelectionAsRichAndControlSequenceFormats()
{
    InputFixture fixture;
    fixture.session.feed("\x1b[31m<red>\x1b[0m");
    QVERIFY(QQuickTest::qWaitForPolish(&fixture.view));
    const QPointF first{fixture.position(0.5, 0.5)};
    const QPointF last{fixture.position(4.9, 0.5)};
    QMouseEvent press{QEvent::MouseButtonPress, first, first, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier};
    fixture.mouse(press);
    QMouseEvent move{QEvent::MouseMove, last, last, Qt::NoButton, Qt::LeftButton, Qt::NoModifier};
    fixture.mouse(move);
    QMouseEvent release{QEvent::MouseButtonRelease, last, last, Qt::LeftButton, Qt::NoButton, Qt::NoModifier};
    fixture.mouse(release);
    QCOMPARE(fixture.view.selectedText(), QStringLiteral("<red>"));

    QSignalSpy copied{&fixture.view, &TerminalView::clipboardTextCopied};
    QVERIFY(fixture.view.copyWithStyles());
    const QMimeData *mime{QGuiApplication::clipboard()->mimeData()};
    QVERIFY(mime->hasHtml());
    QCOMPARE(mime->text(), QStringLiteral("<red>"));
    QVERIFY(mime->html().contains(QStringLiteral("&lt;red&gt;")));
    QVERIFY(mime->html().contains(QStringLiteral("style=")));
    QCOMPARE(copied.size(), 1);
    QCOMPARE(copied.takeFirst().at(0).toString(), QStringLiteral("<red>"));

    QVERIFY(fixture.view.copyWithControlSequences());
    const QString controlSequenceText{QGuiApplication::clipboard()->text()};
    const auto sgrStart{controlSequenceText.indexOf(QString{QChar(0x1b)} + QLatin1Char('['))};
    QVERIFY(sgrStart >= 0);
    QVERIFY(controlSequenceText.indexOf(QLatin1Char('m'), sgrStart) > sgrStart);
    QVERIFY(sgrStart < controlSequenceText.indexOf(QStringLiteral("<red>")));
    QCOMPARE(copied.size(), 1);
    QCOMPARE(copied.takeFirst().at(0).toString(), controlSequenceText);

    fixture.view.clearSearch();
    QGuiApplication::clipboard()->setText(QStringLiteral("unchanged"));
    QVERIFY(!fixture.view.copyWithStyles());
    QVERIFY(!fixture.view.copyWithControlSequences());
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("unchanged"));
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
    fixture.session.feed("\x1b[5n");
    QTRY_COMPARE(fixture.captured(), QByteArray("\x1b[0n"));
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

    const QSizeF uniformSize{fixture.view.sizeForGrid(20, 10)};
    fixture.view.setPaddingMargins({2.0, 3.0, 5.0, 7.0});
    QCOMPARE(fixture.view.paddingMargins(), QVariantList({2.0, 3.0, 5.0, 7.0}));
    QCOMPARE(fixture.view.sizeForGrid(20, 10), uniformSize + QSizeF(-121, -118));
    QCOMPARE(fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().topLeft(), defaultOrigin + QPointF(1, 2));
    fixture.view.setPaddingMargins({1.0, 2.0, 3.0});
    QCOMPARE(fixture.view.paddingMargins(), QVariantList({2.0, 3.0, 5.0, 7.0}));
    fixture.view.setPaddingMargins({});
    QVERIFY(fixture.view.paddingMargins().isEmpty());
    QCOMPARE(fixture.view.inputMethodQuery(Qt::ImCursorRectangle).toRectF().topLeft(), defaultOrigin + QPointF(63, 63));
}

void TerminalInputTest::backgroundImageVisibilityChanges()
{
    InputFixture fixture;
    QVERIFY(fixture.start());
    QSignalSpy visibilityChanges(&fixture.view, &TerminalView::backgroundImageVisibleChanged);
    QCOMPARE(fixture.view.backgroundImageVisible(), false);
    fixture.view.setBackgroundImageVisible(true);
    QCOMPARE(fixture.view.backgroundImageVisible(), true);
    QCOMPARE(visibilityChanges.count(), 1);

    fixture.view.setBackgroundImageVisible(true);
    QCOMPARE(visibilityChanges.count(), 1);

    fixture.view.setBackgroundImageVisible(false);
    QCOMPARE(fixture.view.backgroundImageVisible(), false);
    QCOMPARE(visibilityChanges.count(), 2);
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
