// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "Terminal.h"
#include "Frame.h"
#include "LegacyGraphics.h"
#include "Unicode.h"

#include <QBuffer>
#include <QByteArray>
#include <QByteArrayView>
#include <QChar>
#include <QColor>
#include <QEvent>
#include <QIODevice>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QKeyEvent>
#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QRgb>
#include <QSignalSpy>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTest>
#include <QVector>

#include <array>

using namespace GhosttyQt;

namespace
{
QByteArray tinyPdf()
{
    QByteArray pdf{"%PDF-1.4\n"};
    QList<qint64> offsets{0};
    const auto appendObject=[&](QByteArray object){offsets.append(pdf.size());pdf+=object;};
    appendObject("1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
    appendObject("2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n");
    appendObject("3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 20 20] /Contents 4 0 R >>\nendobj\n");
    const QByteArray stream{"1 0 0 rg 0 0 20 20 re f"};
    appendObject("4 0 obj\n<< /Length "+QByteArray::number(stream.size())+" >>\nstream\n"+stream+"\nendstream\nendobj\n");
    const auto xref=pdf.size();
    pdf+="xref\n0 5\n0000000000 65535 f \n";
    for(qsizetype i=1;i<offsets.size();++i)pdf+=QByteArray::number(offsets[i]).rightJustified(10,'0')+" 00000 n \n";
    pdf+="trailer\n<< /Size 5 /Root 1 0 R >>\nstartxref\n"+QByteArray::number(xref)+"\n%%EOF\n";
    return pdf;
}

QByteArray tinyIcns(const QImage &image)
{
    QByteArray png;QBuffer pngBuffer(&png);
    if(!pngBuffer.open(QIODevice::WriteOnly)||!image.save(&pngBuffer,"PNG"))return {};
    QByteArray contents("icp5");
    const auto appendBigEndian32=[](QByteArray &bytes,quint32 value){
        bytes+=char(value>>24);bytes+=char(value>>16);bytes+=char(value>>8);bytes+=char(value);
    };
    appendBigEndian32(contents,quint32(png.size()+8));contents+=png;
    QByteArray icns("icns");appendBigEndian32(icns,quint32(contents.size()+8));icns+=contents;
    return icns;
}

bool gesture(Terminal &terminal, SelectionEvent::Type type, QPoint cell, bool rectangle = false)
{
    static quint64 timestamp{1};

    return terminal.selectionGesture({
        .type = type,
        .cell = cell,
        .position = QPointF(cell.x() * 10 + (type == SelectionEvent::Type::Drag ? 9 : 5), cell.y() * 20 + 10),
        .timestamp = timestamp++,
        .repeatInterval = 500,
        .repeatDistance = 5,
        .rectangle = rectangle,
    });
}

bool clickSelection(Terminal &terminal, QPoint cell, int clicks)
{
    terminal.cancelSelectionGesture();

    for (int click = 0; click < clicks; ++click) {
        if (click && !gesture(terminal, SelectionEvent::Type::Release, cell))
            return false;

        if (!gesture(terminal, SelectionEvent::Type::Press, cell))
            return false;
    }

    return true;
}
}

class TerminalTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    // Completed OSC 7 sequences update directory metadata, which clears on an empty report or terminal reset.
    void workingDirectoryEffects()
    {
        Terminal terminal;
        QStringList directories;
        connect(&terminal, &Terminal::workingDirectoryChanged, this, [&] {
            directories.append(terminal.workingDirectoryUrl());
        });

        QVERIFY(terminal.feed("plain output\x1b]7;file:///tmp"));
        QVERIFY(directories.isEmpty());
        QVERIFY(terminal.feed("\x1b\\more output"));
        QCOMPARE(directories, QStringList{QStringLiteral("file:///tmp")});
        QVERIFY(terminal.feed("\r\nordinary output"));
        QCOMPARE(directories.size(), 1);

        QVERIFY(terminal.feed("\x1b]7;file://remote.example/home/user\x1b\\\x1b]7;\x1b\\"));
        QCOMPARE(directories.at(1), QStringLiteral("file://remote.example/home/user"));
        QVERIFY(directories.last().isEmpty());

        QVERIFY(
            terminal.feed("\x1b]7;file:///tmp\x1b\\\x1b"
                          "c"));
        QVERIFY(directories.last().isEmpty());
        QVERIFY(terminal.workingDirectoryUrl().isEmpty());
        QVERIFY(terminal.feed("\x1b]7;file:///tmp\x1b\\"));
        terminal.reset();
        QVERIFY(directories.last().isEmpty());
        QVERIFY(terminal.workingDirectoryUrl().isEmpty());
    }

    // Color scheme replies follow the configured background through application color overrides and resets.
    void colorSchemeQueriesFollowConfiguredBackground()
    {
        Terminal terminal;
        QSignalSpy replies{&terminal, &Terminal::writeRequested};
        terminal.setColors(Qt::white, Qt::black, {});
        QVERIFY(terminal.feed("\x1b[?996n"));
        QCOMPARE(replies.size(), 1);
        QCOMPARE(replies.takeFirst().at(0).toByteArray(), QByteArray("\x1b[?997;1n"));

        terminal.setColors(Qt::black, Qt::white, {});
        QVERIFY(terminal.feed("\x1b[?996n"));
        QCOMPARE(replies.size(), 1);
        QCOMPARE(replies.takeFirst().at(0).toByteArray(), QByteArray("\x1b[?997;2n"));

        QVERIFY(terminal.feed("\x1b]11;#000000\x1b\\\x1b[?996n"));
        QCOMPARE(replies.size(), 1);
        QCOMPARE(replies.takeFirst().at(0).toByteArray(), QByteArray("\x1b[?997;2n"));
        QVERIFY(terminal.feed("\x1b]111\x1b\\\x1b[?996n"));
        QCOMPARE(replies.size(), 1);
        QCOMPARE(replies.takeFirst().at(0).toByteArray(), QByteArray("\x1b[?997;2n"));
    }

    // Color scheme changes produce replies only while reporting is enabled.
    void colorSchemeChangesReportedWhenRequested()
    {
        Terminal terminal;
        QSignalSpy replies{&terminal, &Terminal::writeRequested};
        terminal.setColors(Qt::white, Qt::black, {});
        QVERIFY(replies.isEmpty());
        QVERIFY(terminal.feed("\x1b[?2031h"));
        terminal.setColors(Qt::black, Qt::white, {});
        QCOMPARE(replies.size(), 1);
        QCOMPARE(replies.takeFirst().at(0).toByteArray(), QByteArray("\x1b[?997;2n"));
        terminal.setColors(Qt::white, Qt::black, {});
        QCOMPARE(replies.size(), 1);
        QCOMPARE(replies.takeFirst().at(0).toByteArray(), QByteArray("\x1b[?997;1n"));
        QVERIFY(terminal.feed("\x1b[?2031l"));
        terminal.setColors(Qt::black, Qt::white, {});
        QVERIFY(replies.isEmpty());
    }

    void extendedAnsiPaletteRendersIndexedText()
    {
        Terminal terminal{4,2};
        QVector<QRgb> palette(256,qRgb(0,0,0));
        palette[255]=qRgb(18,52,86);
        terminal.setColors(Qt::white,Qt::black,palette);
        QVERIFY(terminal.feed("\x1b[38;5;255mX"));
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.rows.at(0).at(0).foreground,qRgb(18,52,86));
    }

    void boldDefaultForegroundRespectsCellStyles_data()
    {
        QTest::addColumn<bool>("boldFont");
        QTest::addColumn<bool>("brightColors");
        QTest::newRow("font") << true << false;
        QTest::newRow("colors") << false << true;
        QTest::newRow("both") << true << true;
        QTest::newRow("neither") << false << false;
    }

    // Bold rendering preferences preserve explicit colors and other cell styles.
    void boldDefaultForegroundRespectsCellStyles()
    {
        QFETCH(bool, boldFont);
        QFETCH(bool, brightColors);
        Terminal terminal{12, 2};
        const QColor foreground{12, 34, 56};
        const QColor background{3, 4, 5};
        const QColor bold{220, 210, 200};
        QVector<QRgb> palette(16, qRgb(1, 2, 3));
        palette[1] = qRgb(150, 20, 30);
        palette[9] = qRgb(240, 50, 60);
        const auto expected = brightColors ? bold.rgb() : foreground.rgb();
        terminal.setColors(foreground, background, palette, bold);
        terminal.setBoldRendering(boldFont, brightColors);
        QVERIFY(
            terminal.feed("N\x1b[1mB\x1b[31mA\x1b[38;2;12;34;56mR\x1b[39;7mI\x1b[27;2mF"
                          "\x1b[22;1;4mU\x1b[58;2;70;80;90mC\x1b[0mN\x1b[1;48;2;40;50;60mE\x1b[7mV\x1b[22;27;49mN"));
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        const auto &row = frame.rows.at(0);
        QCOMPARE(row.at(0).foreground, foreground.rgb());
        QCOMPARE(row.at(1).foreground, expected);
        QCOMPARE(bool(row.at(1).flags & BoldFont), boldFont);
        QCOMPARE(row.at(1).background, background.rgb());
        QVERIFY(row.at(1).defaultBackground);
        QCOMPARE(row.at(2).foreground, palette.at(brightColors ? 9 : 1));
        QCOMPARE(row.at(3).foreground, foreground.rgb()); // Explicit RGB equal to the default is still explicit.
        QCOMPARE(row.at(4).foreground, background.rgb());
        QCOMPARE(row.at(4).background, expected);
        QVERIFY(!row.at(4).defaultBackground);
        QCOMPARE(row.at(5).foreground, expected);
        QVERIFY(row.at(5).flags & Faint);
        QCOMPARE(row.at(6).foreground, expected);
        QCOMPARE(row.at(6).underlineColor, expected);
        QCOMPARE(row.at(7).foreground, expected);
        QCOMPARE(row.at(7).underlineColor, qRgb(70, 80, 90));
        QCOMPARE(row.at(8).foreground, foreground.rgb());
        QVERIFY(!(row.at(8).flags & BoldFont));
        QCOMPARE(row.at(9).foreground, expected);
        QCOMPARE(row.at(9).background, qRgb(40, 50, 60));
        QVERIFY(!row.at(9).defaultBackground);
        QCOMPARE(row.at(10).foreground, qRgb(40, 50, 60));
        QCOMPARE(row.at(10).background, expected);
        QVERIFY(!row.at(10).defaultBackground);
        QCOMPARE(row.at(11).foreground, foreground.rgb());
        QCOMPARE(row.at(11).background, background.rgb());
        QVERIFY(row.at(11).defaultBackground);
        QVERIFY(!(row.at(11).flags & BoldFont));

        terminal.setBoldRendering(!boldFont, !brightColors);
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.rows.at(0).at(1).foreground, brightColors ? foreground.rgb() : bold.rgb());
        QCOMPARE(bool(frame.rows.at(0).at(1).flags & BoldFont), !boldFont);
    }

    // Bold text follows changes to the default foreground when no bold color is set.
    void boldForegroundFollowsDefault()
    {
        Terminal terminal;
        terminal.setColors(Qt::white, Qt::black, {}, Qt::red);
        terminal.setBoldRendering(true, false);
        QVERIFY(terminal.feed("\x1b[1mB\x1b]10;#123456\x1b\\"));
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.rows.at(0).at(0).foreground, qRgb(0x12, 0x34, 0x56));
        terminal.setBoldRendering(true, true);
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.rows.at(0).at(0).foreground, QColor(Qt::red).rgb());
        terminal.setColors(Qt::white, Qt::black, {});
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.rows.at(0).at(0).foreground, qRgb(0x12, 0x34, 0x56));
    }

    // Terminal output produces replies, title and bell signals, styled Unicode cells and retained primary-screen text.
    void emulationAndEffects()
    {
        Terminal terminal{12, 4};
        QVERIFY(terminal.isValid());
        QSignalSpy replies{&terminal, &Terminal::writeRequested};
        QSignalSpy titles{&terminal, &Terminal::titleChanged};
        QSignalSpy bells{&terminal, &Terminal::bell};
        QVERIFY(terminal.feed("hello\x1b[6n\x1b]2;title\x07\x07"));
        QCOMPARE(replies.size(), 1);
        QCOMPARE(replies.at(0).at(0).toByteArray(), QByteArray("\x1b[1;6R"));
        QCOMPARE(titles.size(), 1);
        QCOMPARE(titles.at(0).at(0).toString(), QStringLiteral("title"));
        QCOMPARE(bells.size(), 1);
        QVERIFY(terminal.feed("\x1b[2J\x1b[H\x1b[1;3;4;38;2;1;2;3mA\x1b[0m界é"));
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.rows.size(), 4);
        QCOMPARE(frame.rows[0][0].foreground, qRgb(1, 2, 3));
        QCOMPARE(frame.rows[0][0].flags & (BoldFont | Italic | Underline), BoldFont | Italic | Underline);
        QCOMPARE(frame.rows[0][1].width, 2);
        QCOMPARE(frame.rows[0][2].width, 0);
        QCOMPARE(frame.rows[0][3].text, QStringLiteral("é"));
        QVERIFY(terminal.select({0, 0}, {3, 0}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("A界é"));
        terminal.feed("\x1b[?1049hALT");
        QVERIFY(terminal.isModeEnabled(Mode::AlternateScreen));
        terminal.feed("\x1b[?1049l");
        QVERIFY(!terminal.isModeEnabled(Mode::AlternateScreen));
        QVERIFY(terminal.historyText().contains(QStringLiteral("A界é")));
    }

    // Application color overrides survive palette updates until their reset sequences restore the configured colors.
    void colorsAndDecorations()
    {
        Terminal terminal{12, 4};
        terminal.setColors(QColor(0xaa, 0xbb, 0xcc), QColor(0x11, 0x22, 0x33), {});
        terminal.setDecorations(QColor(0, 255, 0), QColor(0, 0, 255), Qt::white, Qt::blue);
        terminal.feed("\x1b]10;#123456\x1b\\\x1b]11;#654321\x1b\\\x1b]12;#102030\x1b\\");
        terminal.setColors(QColor(0xaa, 0xbb, 0xcc), QColor(0x11, 0x22, 0x33), {});
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.foreground, QColor(0x12, 0x34, 0x56));
        QCOMPARE(frame.background, QColor(0x65, 0x43, 0x21));
        QCOMPARE(frame.cursorColor, QColor(0x10, 0x20, 0x30));
        QCOMPARE(frame.cursorTextColor, QColor(0, 0, 255));
        terminal.feed("\x1b]110\x1b\\\x1b]111\x1b\\\x1b]112\x1b\\\x1b[7;4:3;58:2::1:2:3mA");
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.foreground, QColor(0xaa, 0xbb, 0xcc));
        QCOMPARE(frame.background, QColor(0x11, 0x22, 0x33));
        QCOMPARE(frame.cursorColor, QColor(Qt::green));
        QCOMPARE(frame.rows[0][0].foreground, frame.background.rgb());
        QCOMPARE(frame.rows[0][0].background, frame.foreground.rgb());
        QCOMPARE(frame.rows[0][0].underline, 3);
        QCOMPARE(frame.rows[0][0].underlineColor, qRgb(1, 2, 3));
        QVERIFY(!frame.rows[0][0].defaultBackground);
    }

    // Both halves of a wide cell carry the same colors, decorations and style flags.
    void wideCellAppearance()
    {
        Terminal terminal{12, 4};
        terminal.feed("\x1b[1;3;7;4:3;38;2;1;2;3;48;2;4;5;6;58:2::7:8:9m界\x1b[0m");
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        const Cell &lead = frame.rows[0][0];
        const Cell &tail = frame.rows[0][1];
        QCOMPARE(lead.width, 2);
        QCOMPARE(tail.width, 0);
        QCOMPARE(tail.foreground, lead.foreground);
        QCOMPARE(tail.background, lead.background);
        QCOMPARE(tail.underlineColor, lead.underlineColor);
        QCOMPARE(tail.underline, lead.underline);
        QCOMPARE(tail.flags, lead.flags);
        QCOMPARE(tail.defaultBackground, lead.defaultBackground);
    }

    // Repeated clicks alternate between selecting a word and a line.
    void repeatedClicks()
    {
        Terminal terminal{48, 3};
        terminal.feed("\x1b]133;A\x07$ \x1b]133;B\x07ip 12:34:56:78:9a:bc 2001:db8::1");
        const QPoint address{8, 0};
        QVERIFY(gesture(terminal, SelectionEvent::Type::Press, address));

        for (int click = 2; click <= 6; ++click) {
            QVERIFY(gesture(terminal, SelectionEvent::Type::Release, address));
            QVERIFY(gesture(terminal, SelectionEvent::Type::Press, address));
            QCOMPARE(terminal.selectionText(), click % 2 ? QStringLiteral("ip 12:34:56:78:9a:bc 2001:db8::1") : QStringLiteral("12:34:56:78:9a:bc"));
        }

        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {27, 0}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("12:34:56:78:9a:bc 2001:db8::1"));

        terminal.feed("\r\nkey: 2001:db8::");
        QVERIFY(clickSelection(terminal, {1, 1}, 2));
        QCOMPARE(terminal.selectionText(), QStringLiteral("key"));
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {1, 1}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("key"));
        QVERIFY(clickSelection(terminal, {3, 1}, 2));
        QCOMPARE(terminal.selectionText(), QStringLiteral("key:"));
        QVERIFY(clickSelection(terminal, {6, 1}, 2));
        QCOMPARE(terminal.selectionText(), QStringLiteral("2001:db8::"));
    }

    // Dragging a word selection treats runs of identical punctuation as words.
    void wordDragPunctuation()
    {
        Terminal terminal{32, 2};
        terminal.feed("left !!!$$ user@ right");
        QVERIFY(clickSelection(terminal, {6, 0}, 2));
        QCOMPARE(terminal.selectionText(), QStringLiteral("!!!"));
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {9, 0}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("!!!$$"));
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {12, 0}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("!!!$$ user"));
        QVERIFY(clickSelection(terminal, {8, 0}, 2));
        QCOMPARE(terminal.selectionText(), QStringLiteral("$$"));
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {2, 0}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("left !!!$$"));
    }

    // Dragging across a blank line keeps the selection anchored to the first word.
    void wordDragAcrossBlankLines()
    {
        Terminal terminal{16, 3};
        terminal.feed("first\r\n\r\nlast");
        QVERIFY(clickSelection(terminal, {1, 0}, 2));
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {3, 1}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("first"));
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {2, 2}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("first\n\nlast"));
    }

    // Word and line drags retain their anchors through scrolling and reflow, and reset clears the selection.
    void selectionGestures()
    {
        Terminal terminal{20, 5};
        QVERIFY(terminal.resize(20, 5, {10, 20}));
        terminal.feed("alpha beta gamma\r\nlogical line wraps over columns\r\nlast line");
        QVERIFY(clickSelection(terminal, {7, 0}, 2));
        QCOMPARE(terminal.selectionText(), QStringLiteral("beta"));
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {12, 0}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("beta gamma"));
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {1, 0}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("alpha beta"));
        QVERIFY(clickSelection(terminal, {6, 2}, 3));
        QCOMPARE(terminal.selectionText(), QStringLiteral("logical line wraps over columns"));
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {3, 3}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("logical line wraps over columns\nlast line"));
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {3, 0}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("alpha beta gamma\nlogical line wraps over columns"));
        QVERIFY(clickSelection(terminal, {7, 0}, 2));
        terminal.feed("\r\nnew one\r\nnew two\r\nnew three");
        terminal.scrollTo(0);
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {12, 0}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("beta gamma"));
        QVERIFY(terminal.resize(10, 5));
        terminal.scrollTo(0);
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {2, 1}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("beta gamma"));
        terminal.feed("\x1b[?1049h\x1b[Hword");
        QVERIFY(clickSelection(terminal, {0, 0}, 2));
        terminal.feed(
            "\x1b"
            "c");
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {0, 0}));
        QVERIFY(terminal.selectionText().isEmpty());
    }

    // Enabled terminal modes determine encoded key, focus, paste and mouse input and supported query replies.
    void inputAndQueries()
    {
        Terminal terminal;
        terminal.setTerminfoName("xterm-256color");
        terminal.feed("\x1b[?2004h\x1b[?1004h\x1b[?1000h\x1b[?1006h\x1b[?1h");
        QKeyEvent up{QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier};
        QCOMPARE(terminal.encodeKey(up), QByteArray("\x1bOA"));
        QKeyEvent controlC{QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier, QString(QChar(u'\x03'))};
        QCOMPARE(terminal.encodeKey(controlC), QByteArray(1, '\x03'));
        QCOMPARE(terminal.encodeFocus(true), QByteArray("\x1b[I"));
        QCOMPARE(terminal.encodePaste("hello"), QByteArray("\x1b[200~hello\x1b[201~"));
        MouseEvent mouse;
        mouse.button = Qt::LeftButton;
        mouse.position = {25, 35};
        mouse.cellSize = {10, 20};
        mouse.size = {800, 480};
        QCOMPARE(terminal.encodeMouse(mouse), QByteArray("\x1b[<0;3;2M"));
        mouse.action = MouseEvent::Action::Release;
        QCOMPARE(terminal.encodeMouse(mouse), QByteArray("\x1b[<0;3;2m"));
        QSignalSpy replies{&terminal, &Terminal::writeRequested};
        terminal.feed("\x1b]11;?\x1b\\\x1bP$qm\x1b\\\x1bP+q544e\x1b\\");
        QByteArray output;

        for (const auto &args : replies)
            output += args[0].toByteArray();
        QVERIFY(output.contains("\x1b]11;rgb:"));
        QVERIFY(output.contains("\x1bP1$r"));
        QVERIFY(output.contains("\x1bP1+r544E="));
    }

    // Clipboard access is denied when no clipboard handler is installed.
    void clipboardNegotiation()
    {
        Terminal terminal;
        QSignalSpy replies{&terminal, &Terminal::writeRequested};
        terminal.feed("\x1b[?5522$p");
        QCOMPARE(replies.size(), 1);
        QCOMPARE(replies.takeFirst().at(0).toByteArray(), QByteArray("\x1b[?5522;0$y"));
        terminal.feed("\x1b[?5522h\x1b[?5522$p");
        QCOMPARE(replies.size(), 1);
        QCOMPARE(replies.takeFirst().at(0).toByteArray(), QByteArray("\x1b[?5522;0$y"));
        terminal.feed("\x1b]5522;type=read:id=test;dGV4dC9wbGFpbg==\x1b\\");
        QCOMPARE(replies.size(), 1);
        QCOMPARE(replies.takeFirst().at(0).toByteArray(), QByteArray("\x1b]5522;type=read:status=EPERM:id=test\x1b\\"));
        terminal.feed("\x1b]5522;type=write\x1b\\\x1b]5522;type=wdata\x1b\\");
        QCOMPARE(replies.size(), 1);
        QCOMPARE(replies.takeFirst().at(0).toByteArray(), QByteArray("\x1b]5522;type=write:status=EPERM\x1b\\"));
        terminal.feed("\x1b]52;c;?\x07");
        QVERIFY(replies.isEmpty());
    }

    // Qt key events encode modifiers, application keypad keys and Kitty press, repeat and release events.
    void qtKeyTranslation()
    {
        Terminal terminal;
        QKeyEvent backtab{QEvent::KeyPress, Qt::Key_Backtab, Qt::NoModifier, QStringLiteral("\t")};
        QCOMPARE(terminal.encodeKey(backtab), QByteArray("\x1b[Z"));
        QKeyEvent shifted{QEvent::KeyPress, Qt::Key_A, Qt::ShiftModifier, QStringLiteral("A")};
        QCOMPARE(terminal.encodeKey(shifted), QByteArray("A"));
        QKeyEvent alt{QEvent::KeyPress, Qt::Key_A, Qt::AltModifier, QStringLiteral("a")};
        QCOMPARE(terminal.encodeKey(alt),
                 QByteArray("\x1b"
                            "a"));
        QKeyEvent altgr{QEvent::KeyPress, Qt::Key_At, Qt::ControlModifier | Qt::AltModifier | Qt::GroupSwitchModifier, QStringLiteral("@")};
        QCOMPARE(terminal.encodeKey(altgr), QByteArray("@"));
        QKeyEvent function{QEvent::KeyPress, Qt::Key_F5, Qt::ControlModifier};
        QCOMPARE(terminal.encodeKey(function), QByteArray("\x1b[15;5~"));
        terminal.feed("\x1b=\x1b[?1035l");
        QKeyEvent keypad{QEvent::KeyPress, Qt::Key_1, Qt::KeypadModifier, QStringLiteral("1")};
        QCOMPARE(terminal.encodeKey(keypad), QByteArray("\x1bOq"));
        terminal.feed("\x1b[>3u");
        QKeyEvent press{QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier, QString(QChar(u'\x03'))};
        QCOMPARE(terminal.encodeKey(press), QByteArray("\x1b[99;5u"));
        QKeyEvent repeat{QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier, QString(QChar(u'\x03')), true};
        QCOMPARE(terminal.encodeKey(repeat), QByteArray("\x1b[99;5:2u"));
        QKeyEvent release{QEvent::KeyRelease, Qt::Key_C, Qt::ControlModifier, QString(QChar(u'\x03'))};
        QCOMPARE(terminal.encodeKey(release), QByteArray("\x1b[99;5:3u"));
    }

    // Caps Lock and Num Lock affect keypad output and Kitty modifier bits according to the active modes.
    void keyboardLocks()
    {
        Terminal terminal;
        QKeyEvent letter{QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("A")};
        QCOMPARE(terminal.encodeKey(letter, {.capsLock = true}), QByteArray("A"));
        terminal.feed("\x1b=\x1b[?1035l");
        QKeyEvent keypad{QEvent::KeyPress, Qt::Key_1, Qt::KeypadModifier, QStringLiteral("1")};
        QCOMPARE(terminal.encodeKey(keypad), QByteArray("\x1bOq"));
        QCOMPARE(terminal.encodeKey(keypad, {.numLock = true}), QByteArray("\x1bOq"));
        terminal.feed("\x1b[?1035h");
        QCOMPARE(terminal.encodeKey(keypad, {.numLock = true}), QByteArray("1"));
        terminal.feed("\x1b[>3u");
        QKeyEvent control{QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier, QString(QChar(u'\x03'))};
        QCOMPARE(terminal.encodeKey(control, {.capsLock = true}), QByteArray("\x1b[99;69u"));
        QCOMPARE(terminal.encodeKey(control, {.numLock = true}), QByteArray("\x1b[99;133u"));
        QCOMPARE(terminal.encodeKey(control, {.capsLock = true, .numLock = true}), QByteArray("\x1b[99;197u"));
        QKeyEvent release{QEvent::KeyRelease, Qt::Key_C, Qt::ControlModifier, QString(QChar(u'\x03'))};
        QCOMPARE(terminal.encodeKey(release, {.capsLock = true}), QByteArray("\x1b[99;69:3u"));
        QKeyEvent repeat{QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier, QString(QChar(u'\x03')), true};
        QCOMPARE(terminal.encodeKey(repeat, {.numLock = true}), QByteArray("\x1b[99;133:2u"));
    }

    // Mouse motion and wheel events encode their buttons, modifiers and terminal cell coordinates.
    void qtMouseTranslation()
    {
        Terminal terminal;
        terminal.feed("\x1b[?1003h\x1b[?1006h");
        MouseEvent mouse;
        mouse.action = MouseEvent::Action::Move;
        mouse.button = Qt::RightButton;
        mouse.buttons = Qt::RightButton;
        mouse.modifiers = Qt::ControlModifier;
        mouse.position = {25, 35};
        mouse.cellSize = {10, 20};
        mouse.size = {800, 480};
        QCOMPARE(terminal.encodeMouse(mouse), QByteArray("\x1b[<50;3;2M"));
        mouse.action = MouseEvent::Action::Press;
        mouse.button = Qt::NoButton;
        mouse.buttons = Qt::NoButton;
        mouse.modifiers = Qt::NoModifier;
        mouse.wheel = MouseEvent::WheelDirection::Up;
        QCOMPARE(terminal.encodeMouse(mouse), QByteArray("\x1b[<64;3;2M"));
        mouse.wheel = MouseEvent::WheelDirection::Right;
        QCOMPARE(terminal.encodeMouse(mouse), QByteArray("\x1b[<67;3;2M"));
    }

    // Terminal metadata exposes links and working directories and consumes the latest sanitized notification once.
    void passiveMetadata()
    {
        Terminal terminal{20, 3};
        terminal.feed("\x1b]8;id=test;https://example.org/path\x1b\\link\x1b]8;;\x1b\\ plain");
        QCOMPARE(terminal.linkAt({2, 0}), QStringLiteral("https://example.org/path"));
        QVERIFY(terminal.linkAt({6, 0}).isEmpty());
        QVERIFY(terminal.linkAt({-1, 0}).isEmpty());
        terminal.feed("\x1b]7;file://localhost/tmp/project%20name\x07");
        QCOMPARE(terminal.workingDirectoryUrl(), QStringLiteral("file://localhost/tmp/project%20name"));
        terminal.feed("\x1b]777;notify;Build ready;All checks passed\x07");
        const auto notification = terminal.takeNotification();
        QVERIFY(notification);
        QCOMPARE(notification->title, QStringLiteral("Build ready"));
        QCOMPARE(notification->body, QStringLiteral("All checks passed"));
        QVERIFY(!terminal.takeNotification());
        terminal.feed("\x1b]9;first\x07\x1b]9;last\xe2\x80\xae\x07");
        const auto latest = terminal.takeNotification();
        QVERIFY(latest);
        QCOMPARE(latest->body, QStringLiteral("last"));
    }

    void progressReports_data()
    {
        QTest::addColumn<QByteArray>("reports");
        QTest::addColumn<Progress::State>("state");
        QTest::addColumn<int>("percent");

        const QByteArray known{"\x1b]9;4;1;42\x07"};
        QTest::newRow("zero") << QByteArray("\x1b]9;4;1;0\x07") << Progress::State::Normal << 0;
        QTest::newRow("complete") << QByteArray("\x1b]9;4;1;100\x07") << Progress::State::Normal << 100;
        QTest::newRow("over-100") << QByteArray("\x1b]9;4;1;999\x07") << Progress::State::Normal << 100;
        QTest::newRow("pause-value") << known + "\x1b]9;4;4;0\x07" << Progress::State::Paused << 0;
        QTest::newRow("pause-retains-value") << known + "\x1b]9;4;4\x07" << Progress::State::Paused << 42;
        QTest::newRow("pause-without-value") << QByteArray("\x1b]9;4;4\x07") << Progress::State::Paused << -1;
        QTest::newRow("error-value") << known + "\x1b]9;4;2;73\x07" << Progress::State::Error << 73;
        QTest::newRow("error-without-value") << known + "\x1b]9;4;2\x07" << Progress::State::Error << -1;
        QTest::newRow("remove-ignores-value") << known + "\x1b]9;4;0;90\x07" << Progress::State::None << -1;
    }

    // Progress reports clamp percentages and retain the previous percentage when a pause omits it.
    void progressReports()
    {
        QFETCH(QByteArray, reports);
        QFETCH(Progress::State, state);
        QFETCH(int, percent);

        Terminal terminal;
        QVERIFY(terminal.feed(reports));
        QCOMPARE(terminal.progress().state, state);
        QCOMPARE(terminal.progress().percent, percent);
    }

    // Terminal resets clear progress state and prevent later pauses from recovering the old percentage.
    void progressReset()
    {
        Terminal terminal;

        for (bool inputReset : {false, true}) {
            QVERIFY(terminal.feed("\x1b]9;4;1;42\x07"));

            if (inputReset) {
                QVERIFY(
                    terminal.feed("\x1b"
                                  "c"));
            } else {
                terminal.reset();
            }

            QCOMPARE(terminal.progress().state, Progress::State::None);
            QCOMPARE(terminal.progress().percent, -1);
            QVERIFY(terminal.feed("\x1b]9;4;4\x07"));
            QCOMPARE(terminal.progress().state, Progress::State::Paused);
            QCOMPARE(terminal.progress().percent, -1);
        }
    }

    // Snapshots retain replaced image data, and file or shared-memory transfers are rejected.
    void imageSnapshotsAndTransferRestrictions()
    {
        Terminal terminal{20, 4};
        terminal.resize(20, 4, {10, 20});
        terminal.feed("\x1b_Ga=T,i=1,s=1,v=1,f=32,c=2,r=1;/wAA/w==\x1b\\");
        Frame before;
        QVERIFY(terminal.snapshot(before));
        QCOMPARE(before.images.size(), 1);
        QCOMPARE(before.images.at(0).image.pixelColor(0, 0), QColor(Qt::red));
        QCOMPARE(before.images.at(0).pixelSize, QSize(20, 20));
        QSignalSpy replies{&terminal, &Terminal::writeRequested};

        for (const char medium : {'f', 't', 's'}) {
            const QByteArray request = QByteArray("\x1b_Ga=q,i=32,s=1,v=1,f=24,t=") + medium + ";L3RtcC9rd2ktbm90LWFuLWltYWdl\x1b\\";
            terminal.feed(request);
            QVERIFY(!replies.isEmpty());
            const auto response = replies.takeLast().at(0).toByteArray();
            QVERIFY2(response.contains("unsupported medium"), response.constData());
        }

        QImage png{2, 2, QImage::Format_RGBA8888};
        png.fill(Qt::green);
        QByteArray bytes;
        QBuffer buffer{&bytes};
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(png.save(&buffer, "PNG"));
        const QByteArray imageCommand{QByteArrayLiteral("\x1b_Ga=T,i=2,f=100;") + bytes.toBase64() + "\x1b\\"};
        QVERIFY(terminal.feed(imageCommand));
        Frame after;
        QVERIFY(terminal.snapshot(after));
        QCOMPARE(after.images.size(), 2);
        QCOMPARE(after.images.at(1).image.pixelColor(0, 0), QColor(Qt::green));
        terminal.feed("\x1b_Ga=T,i=1,s=1,v=1,f=32,c=2,r=1;AAD//w==\x1b\\");
        QVERIFY(terminal.snapshot(after));
        QCOMPARE(before.images.at(0).image.pixelColor(0, 0), QColor(Qt::red));
        QCOMPARE(after.images.at(0).image.pixelColor(0, 0), QColor(Qt::blue));
        const quint64 primaryGeneration = after.images.at(0).generation;
        terminal.feed("\x1b[?1049h\x1b_Ga=T,i=1,s=1,v=1,f=32,c=1,r=1;/wAA/w==\x1b\\");
        QVERIFY(terminal.snapshot(after));
        QCOMPARE(after.images.size(), 1);
        QCOMPARE(after.images.at(0).image.pixelColor(0, 0), QColor(Qt::red));
        QVERIFY(after.images.at(0).generation != primaryGeneration);
        terminal.feed("\x1b[?1049l");
        QVERIFY(terminal.snapshot(after));
        QCOMPARE(after.images.at(0).image.pixelColor(0, 0), QColor(Qt::blue));
    }

    // Legacy image adapters must not alter unrelated VT strings, even when
    // received one byte at a time or when an image-like prefix is nested.
    void legacyGraphicsStreamIsolation()
    {
        LegacyGraphics filter;
        const QByteArray original("\x1b[31mred\x1b[0m\x1b]7;file:///tmp\x1b\\"
            "\x1bP$qm\x1b\\\x1b_ordinary\x1b]1337;File=inline=1:invalid\x1b\\"
            "\x1b]1337;SetMark\x07\x1b[?2004h");
        QByteArray reconstructed;
        QList<LegacyGraphics::Reply> events;
        for(const char byte:original){
            const QByteArrayView one(&byte,1);
            const auto result=filter.translate(one,{80,24},{10,20},Qt::black,&events);
            if(result)reconstructed+=*result;
            else reconstructed+=byte;
        }
        // SetMark is now intentionally consumed into an ordered host event;
        // all other bytes, including nested image-looking strings, survive.
        auto expected=original;
        expected.replace("\x1b]1337;SetMark\x07","");
        QCOMPARE(reconstructed,expected);
        QCOMPARE(events.size(),1);
        QVERIFY(events.first().mark);
        QVERIFY(events.first().bytes.isEmpty());
        const QByteArray normal("\x1b[31mstyled\x1b[0mplain");
        QVERIFY(!filter.translate(normal,{80,24},{10,20},Qt::black).has_value());
        // A reset clears an incomplete multipart header or data packet.
        const QByteArray start("\x1b]1337;MultipartFile=inline=1\x07");
        const auto begin=filter.translate(start,{80,24},{10,20},Qt::black);
        QVERIFY(begin&&begin->isEmpty());
        filter.reset();
        const QByteArray end("\x1b]1337;FileEnd\x07");
        const auto finish=filter.translate(end,{80,24},{10,20},Qt::black);
        QVERIFY(finish&&finish->isEmpty());
    }

    void legacyInlineBitmapDisplay()
    {
        Terminal terminal{20,12};
        QVERIFY(terminal.resize(20,12,{10,20}));
        QSignalSpy replies(&terminal,&Terminal::writeRequested);
        QSignalSpy downloads(&terminal,&Terminal::fileTransferReceived);
        QImage png{3,2,QImage::Format_RGBA8888};
        png.fill(QColor(Qt::green));
        QByteArray bytes;
        QBuffer buffer(&bytes);QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(png.save(&buffer,"PNG"));
        const auto encoded=bytes.toBase64();
        const QByteArray header="inline=1;width=2;height=1;preserveAspectRatio=0;doNotMoveCursor=1;size="+QByteArray::number(bytes.size());
        const QByteArray inlinePacket="\x1b]1337;File="+header+":"+encoded+"\x07";
        for(const char byte:inlinePacket)QVERIFY(terminal.feed(QByteArrayView(&byte,1)));
        Frame frame;QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(),1);
        QCOMPARE(frame.images.first().image.size(),png.size());
        QCOMPARE(frame.images.first().image.pixelColor(0,0),QColor(Qt::green));
        QCOMPARE(frame.images.first().pixelSize,QSize(20,20));
        QCOMPARE(frame.cursor,QPoint(0,0));
        QVERIFY(replies.isEmpty()); // synthetic Kitty protocol is quiet

        // Split encoded content at arbitrary boundaries, with BEL and ST
        // terminators. Only FileEnd commits a validated PNG payload.
        terminal.reset();
        const QByteArray multipart="\x1b]1337;MultipartFile="+header+"\x1b\\";
        QVERIFY(terminal.feed(multipart));
        const QByteArray part1="\x1b]1337;FilePart="+encoded.left(17)+"\x07";
        const QByteArray part2="\x1b]1337;FilePart="+encoded.mid(17)+"\x1b\\";
        QVERIFY(terminal.feed(part1));QVERIFY(terminal.feed(part2));
        QVERIFY(terminal.snapshot(frame));QVERIFY(frame.images.isEmpty());
        QVERIFY(terminal.feed("\x1b]1337;FileEnd\x07"));
        QVERIFY(terminal.snapshot(frame));QCOMPARE(frame.images.size(),1);

        // Non-inline downloads produce a reviewed host event, never an image.
        // Malformed base64 is rejected; advertised size remains advisory.
        terminal.reset();
        const QByteArray transfer="\x1b]1337;File=name=L3RtcC9rd2ktbm90LWEtdHJhbnNmZXI=;size=1:"+bytes.toBase64()+"\x07";
        QVERIFY(terminal.feed(transfer));
        QCOMPARE(downloads.size(),1);
        QCOMPARE(downloads.first().at(1).toString(),QStringLiteral("kwi-not-a-transfer"));
        QCOMPARE(downloads.first().at(2).toByteArray(),bytes);
        QCOMPARE(downloads.first().at(3).toInt(),bytes.size());
        const QByteArray multipartDownload="\x1b]1337;MultipartFile=inline=0;name=cmVhZG1lLnR4dA==;size=1\x07"
            "\x1b]1337;FilePart="+bytes.toBase64().left(9)+"\x07"
            "\x1b]1337;FilePart="+bytes.toBase64().mid(9)+"\x1b\\"
            "\x1b]1337;FileEnd\x07";
        QVERIFY(terminal.feed(multipartDownload));
        QCOMPARE(downloads.size(),2);
        QCOMPARE(downloads.last().at(1).toString(),QStringLiteral("readme.txt"));
        QCOMPARE(downloads.last().at(2).toByteArray(),bytes);
        QCOMPARE(downloads.last().at(3).toInt(),bytes.size());
        QVERIFY(terminal.feed("\x1b]1337;File=name=ZW1wdHkudHh0;size=0:\x07"));
        QCOMPARE(downloads.size(),3);
        QCOMPARE(downloads.last().at(1).toString(),QStringLiteral("empty.txt"));
        QVERIFY(downloads.last().at(2).toByteArray().isEmpty());
        QCOMPARE(downloads.last().at(3).toInt(),0);
        const QByteArray oversizedDownload="\x1b]1337;File=inline=0:"+QByteArray(16*1024*1024+1,'a').toBase64()+"\x07";
        QVERIFY(terminal.feed(oversizedDownload));
        QCOMPARE(downloads.size(),3);
        QVERIFY(terminal.feed("\x1b]1337;File=inline=1:bad!\x07"));
        const QByteArray mismatch="\x1b]1337;File=inline=1;size=1:"+encoded+"\x07";
        QVERIFY(terminal.feed(mismatch));
        QVERIFY(terminal.snapshot(frame));QCOMPARE(frame.images.size(),1);
        terminal.reset();
        const QByteArray oversize=QByteArray("\x1b]1337;File=inline=1:")+QByteArray(2*1024*1024+1,'A')+"\x07";
        QVERIFY(terminal.feed(oversize));
        QVERIFY(terminal.feed("after invalid image"));
        QVERIFY(terminal.snapshot(frame));QVERIFY(frame.images.isEmpty());
        QVERIFY(terminal.historyText().contains(QStringLiteral("after invalid image")));
        QVERIFY(replies.isEmpty());
        QCOMPARE(downloads.size(),3);
        // The following valid image still renders after the rejected packet.
        QVERIFY(terminal.feed(inlinePacket));QVERIFY(terminal.snapshot(frame));QCOMPARE(frame.images.size(),1);
    }

    void legacyFileTransferProgress()
    {
        Terminal terminal{40,12};
        QSignalSpy progress(&terminal,&Terminal::fileTransferProgress);
        QSignalSpy downloads(&terminal,&Terminal::fileTransferReceived);
        const QByteArray contents(12*1024,'p');
        const auto encoded=contents.toBase64();
        const QByteArray prefix="\x1b]1337;File=inline=0;name=c3RyZWFtLnR4dA==;size="
            +QByteArray::number(contents.size())+':';
        QVERIFY(terminal.feed(prefix));
        QCOMPARE(progress.size(),1);
        const auto transferId=progress.first().at(0).toUInt();
        QVERIFY(transferId>0);
        QCOMPARE(progress.first().at(1).toString(),QStringLiteral("stream.txt"));
        QCOMPARE(progress.first().at(2).toInt(),0);
        QCOMPARE(progress.first().at(3).toInt(),contents.size());
        QVERIFY(progress.first().at(4).toBool());

        QVERIFY(terminal.feed(encoded.left(8192)));
        QCOMPARE(progress.size(),2);
        QCOMPARE(progress.last().at(0).toUInt(),transferId);
        QCOMPARE(progress.last().at(2).toInt(),contents.size()/2);
        QByteArray finalChunk=encoded.mid(8192);
        finalChunk+='\x07';
        QVERIFY(terminal.feed(finalChunk));
        QCOMPARE(downloads.size(),1);
        QCOMPARE(downloads.first().at(0).toUInt(),transferId);
        QCOMPARE(downloads.first().at(2).toByteArray(),contents);

        terminal.reset();
        progress.clear();
        downloads.clear();
        const QByteArray multipartHeader="\x1b]1337;MultipartFile=inline=0;name=c3RyZWFtLnR4dA==;size="
            +QByteArray::number(contents.size())+"\x07";
        QVERIFY(terminal.feed(multipartHeader));
        QCOMPARE(progress.size(),1);
        const auto multipartId=progress.first().at(0).toUInt();
        QVERIFY(multipartId>0);
        QByteArray firstPart{"\x1b]1337;FilePart="};
        firstPart+=encoded.left(8192);
        firstPart+='\x07';
        QVERIFY(terminal.feed(firstPart));
        QCOMPARE(progress.size(),2);
        QCOMPARE(progress.last().at(2).toInt(),contents.size()/2);
        QByteArray secondPart{"\x1b]1337;FilePart="};
        secondPart+=encoded.mid(8192);
        secondPart+='\x07';
        QVERIFY(terminal.feed(secondPart));
        QCOMPARE(progress.size(),3);
        QCOMPARE(progress.last().at(2).toInt(),contents.size());
        QVERIFY(terminal.feed("\x1b]1337;FileEnd\x07"));
        QCOMPARE(downloads.size(),1);
        QCOMPARE(downloads.first().at(0).toUInt(),multipartId);
        QCOMPARE(downloads.first().at(2).toByteArray(),contents);

        terminal.reset();
        progress.clear();
        const QByteArray cancelledPrefix="\x1b]1337;File=inline=0;name=Y2FuY2VsLnR4dA==;size=20000:";
        QVERIFY(terminal.feed(cancelledPrefix));
        QCOMPARE(progress.size(),1);
        QVERIFY(terminal.feed(QByteArray(8192,'A')));
        QVERIFY(terminal.feed(QByteArray(1,'\x18')));
        QCOMPARE(progress.last().at(4).toBool(),false);
    }

    void legacyInlineDocumentRendering()
    {
        Terminal terminal{48,12};
        QVERIFY(terminal.resize(48,12,{10,20}));
        const QByteArray markdown="# Guide\n\nA **bold** note with `code`, [docs](https://docs.example/path), and [unsafe](javascript:alert(1)).\n\n"
            "- first item\n- second item\n\n![diagram](https://assets.example/diagram.png)\n";
        QByteArray packet{"\x1b]1337;File=inline=1;type=text/markdown;mode=regular;name="};
        packet+=QByteArray("guide.md").toBase64();
        packet+=':';
        packet+=markdown.toBase64();
        packet+='\x07';
        QSignalSpy inlineDocuments(&terminal,&Terminal::inlineDocumentReceived);
        QVERIFY(terminal.feed(packet));
        QCOMPARE(inlineDocuments.size(),1);
        QCOMPARE(inlineDocuments.first().at(0).toString(),QStringLiteral("guide.md"));
        QCOMPARE(inlineDocuments.first().at(1).toString(),QStringLiteral("guide.md"));
        QVERIFY(inlineDocuments.first().at(2).toString().contains(QStringLiteral("[docs](https://docs.example/path)")));
        QCOMPARE(inlineDocuments.first().at(3).toString(),QStringLiteral("regular"));
        QVERIFY(inlineDocuments.first().at(4).toBool());

        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(frame.images.isEmpty());
        const auto rendered=terminal.historyText();
        QVERIFY(rendered.contains(QStringLiteral("Guide")));
        QVERIFY(rendered.contains(QStringLiteral("bold")));
        QVERIFY(rendered.contains(QStringLiteral("code")));
        QVERIFY(rendered.contains(QStringLiteral("first item")));
        QVERIFY(rendered.contains(QStringLiteral("second item")));
        QVERIFY2(rendered.contains(QStringLiteral("diagram")),qPrintable(rendered));
        QVERIFY(!rendered.contains(QStringLiteral("assets.example")));
        QVERIFY(!rendered.contains(QStringLiteral("docs.example")));
        QVERIFY(frame.rows[0][0].flags&BoldFont);
        const auto linkForWord=[&](QStringView word){
            for(int y=0;y<frame.rows.size();++y){
                for(int x=0;x+word.size()<=frame.rows[y].size();++x){
                    bool matches=true;
                    for(qsizetype offset=0;offset<word.size();++offset){
                        if(frame.rows[y][x+offset].text!=word.mid(offset,1)){matches=false;break;}
                    }
                    if(matches)return terminal.linkAt(QPoint(x,y));
                }
            }
            return QString{};
        };
        QCOMPARE(linkForWord(QStringLiteral("docs")),QStringLiteral("https://docs.example/path"));
        QCOMPARE(linkForWord(QStringLiteral("diagram")),QStringLiteral("https://assets.example/diagram.png"));
        QVERIFY(linkForWord(QStringLiteral("unsafe")).isEmpty());

        terminal.reset();
        QByteArray unsafe="# Safe\nInjected \x1b[2J text\n<script>alert(1)</script>\n<img src=\"https://assets.example/hidden.png\">";
        packet=QByteArray("\x1b]1337;File=inline=1;type=markdown:")+unsafe.toBase64()+"\x07";
        QVERIFY(terminal.feed(packet));
        QVERIFY(terminal.feed(" after"));
        const auto safeRendered=terminal.historyText();
        QVERIFY(safeRendered.contains(QStringLiteral("Safe")));
        QVERIFY(safeRendered.contains(QStringLiteral("[2J text")));
        QVERIFY(!safeRendered.contains(QStringLiteral("assets.example")));
        QVERIFY(safeRendered.contains(QStringLiteral("after")));

        terminal.reset();
        QByteArray invalidUtf8{"\xc3\x28",2};
        packet=QByteArray("\x1b]1337;File=inline=1;type=text/markdown:")+invalidUtf8.toBase64()+"\x07";
        QVERIFY(terminal.feed(packet));
        QVERIFY(terminal.feed("fallback"));
        QVERIFY(terminal.historyText().contains(QStringLiteral("fallback")));
        QVERIFY(terminal.historyText().contains(QStringLiteral("not valid UTF-8")));

        terminal.reset();
        const QByteArray tooLarge=QByteArray(256*1024+1,'x');
        packet=QByteArray("\x1b]1337;File=inline=1;type=markdown:")+tooLarge.toBase64()+"\x07";
        QVERIFY(terminal.feed(packet));
        QVERIFY(terminal.feed("after limit"));
        QVERIFY(terminal.historyText().contains(QStringLiteral("after limit")));
        QVERIFY(terminal.historyText().contains(QStringLiteral("256 KiB render limit")));
        QVERIFY(!terminal.historyText().contains(QStringLiteral("xxxxx")));

        terminal.reset();
        const QByteArray tooManyLines(16*1024+1,'\n');
        packet=QByteArray("\x1b]1337;File=inline=1;type=markdown:")+tooManyLines.toBase64()+"\x07";
        QVERIFY(terminal.feed(packet));
        QVERIFY(terminal.historyText().contains(QStringLiteral("16,384 line render limit")));

        Terminal lineEndingTerminal{48,12};
        QVERIFY(lineEndingTerminal.resize(48,12,{10,20}));
        packet=QByteArray("\x1b]1337;File=inline=1;type=text/plain:")+QByteArray("alpha\r\nbeta").toBase64()+"\x07";
        QVERIFY(lineEndingTerminal.feed(packet));
        QVERIFY2(lineEndingTerminal.historyText().contains(QStringLiteral("alpha\nbeta")),qPrintable(lineEndingTerminal.historyText()));
        QVERIFY(!lineEndingTerminal.historyText().contains(QStringLiteral("alpha\n\nbeta")));

        Terminal featureTerminal{80,32};
        QVERIFY(featureTerminal.resize(80,32,{10,20}));
        const QByteArray markdownFeatures="A paragraph split\nacross source lines.\n\n"
            "- [x] complete\n- [ ] open\n- nested\n  - child\n\n"
            "> quoted line\n> second quote line\n\n"
            "| Name | Value |\n| --- | ---: |\n| first | 7 |\n| **second** | 12 |\n\n"
            "~~~cpp\nint number = 1;\nstd::vector<int> values;\n~~~\n\n"
            "Visit https://docs.example/a?b=1&amp;c=2, www.example.org, and support@example.org.\n\n"
            "See note[^tip].\n\n[^tip]: Footnote text.\n";
        packet=QByteArray("\x1b]1337;File=inline=1;type=text/markdown;mode=regular:")+markdownFeatures.toBase64()+"\x07";
        QVERIFY(featureTerminal.feed(packet));
        const auto featureText=featureTerminal.historyText();
        QVERIFY(featureText.contains(QStringLiteral("A paragraph split across source lines.")));
        QVERIFY(featureText.contains(QStringLiteral("☑ complete")));
        QVERIFY(featureText.contains(QStringLiteral("☐ open")));
        QVERIFY(featureText.contains(QStringLiteral("  • child")));
        QVERIFY(featureText.contains(QStringLiteral("│ quoted line")));
        QVERIFY(featureText.contains(QStringLiteral("Name   │ Value")));
        QVERIFY(featureText.contains(QStringLiteral("───────┼──────")));
        QVERIFY(featureText.contains(QStringLiteral("second │ 12")));
        QVERIFY(featureText.contains(QStringLiteral("std::vector<int> values;")));
        QVERIFY(featureText.contains(QStringLiteral("See note[1].")));
        QVERIFY(featureText.contains(QStringLiteral("Footnotes\n1. Footnote text.")));
        QVERIFY(featureText.contains(QStringLiteral("b=1&c=2")));
        QVERIFY(!featureText.contains(QStringLiteral("&amp;")));
        Frame featureFrame;
        QVERIFY(featureTerminal.snapshot(featureFrame));
        const auto foregroundForWord=[&featureFrame](QStringView word)->std::optional<QRgb>{
            for(const auto &row:featureFrame.rows){
                for(int x=0;x+word.size()<=row.size();++x){
                    bool matches=true;
                    for(qsizetype offset=0;offset<word.size();++offset)
                        if(row[x+offset].text!=word.mid(offset,1)){matches=false;break;}
                    if(matches)return row[x].foreground;
                }
            }
            return {};
        };
        const auto keywordForeground=foregroundForWord(QStringLiteral("int"));
        const auto identifierForeground=foregroundForWord(QStringLiteral("number"));
        QVERIFY(keywordForeground.has_value());
        QVERIFY(identifierForeground.has_value());
        QVERIFY(*keywordForeground!=*identifierForeground);
        const auto inlineLinkForWord=[&featureTerminal,&featureFrame](QStringView word){
            for(int y=0;y<featureFrame.rows.size();++y){
                const auto &row=featureFrame.rows[y];
                for(int x=0;x+word.size()<=row.size();++x){
                    bool matches=true;
                    for(qsizetype offset=0;offset<word.size();++offset)
                        if(row[x+offset].text!=word.mid(offset,1)){matches=false;break;}
                    if(matches)return featureTerminal.linkAt(QPoint(x,y));
                }
            }
            return QString{};
        };
        QVERIFY(inlineLinkForWord(QStringLiteral("docs.example")).startsWith(QStringLiteral("https://docs.example/a?b=1&c=2")));
        QCOMPARE(inlineLinkForWord(QStringLiteral("www.example.org")),QStringLiteral("https://www.example.org"));
        QCOMPARE(inlineLinkForWord(QStringLiteral("support@example.org")),QStringLiteral("mailto:support@example.org"));

        Terminal regularTableTerminal{12,12};
        QVERIFY(regularTableTerminal.resize(12,12,{10,20}));
        packet=QByteArray("\x1b]1337;File=inline=1;type=markdown;mode=regular:")+markdownFeatures.toBase64()+"\x07";
        QVERIFY(regularTableTerminal.feed(packet));
        QVERIFY(regularTableTerminal.historyText().contains(QStringLiteral("Name: first")));
        Terminal wideTableTerminal{12,12};
        QVERIFY(wideTableTerminal.resize(12,12,{10,20}));
        QSignalSpy wideDocuments(&wideTableTerminal,&Terminal::inlineDocumentReceived);
        packet=QByteArray("\x1b]1337;File=inline=1;type=markdown;mode=wide:")+markdownFeatures.toBase64()+"\x07";
        QVERIFY(wideTableTerminal.feed(packet));
        QVERIFY(wideTableTerminal.historyText().contains(QStringLiteral("Name   │ Value")));
        QCOMPARE(wideDocuments.size(),1);
        QCOMPARE(wideDocuments.first().at(3).toString(),QStringLiteral("wide"));
        Terminal invalidModeTerminal{12,12};
        packet=QByteArray("\x1b]1337;File=inline=1;type=markdown;mode=sideways:")+markdownFeatures.toBase64()+"\x07";
        QVERIFY(invalidModeTerminal.feed(packet));
        QVERIFY(!invalidModeTerminal.historyText().contains(QStringLiteral("A paragraph split")));
    }

    void legacyInlineBitmapFormatCoverage()
    {
        Terminal terminal{20,12};
        QVERIFY(terminal.resize(20,12,{10,20}));
        QImage source{32,32,QImage::Format_RGB32};
        source.fill(Qt::white);
        const auto checkImage=[&](const QByteArray &bytes,QColor expected,const QByteArray &format){
            terminal.reset();
            QByteArray packet("\x1b]1337;File=inline=1;doNotMoveCursor=1:");packet+=bytes.toBase64();packet+='\x07';
            QVERIFY(terminal.feed(packet));
            Frame frame;QVERIFY(terminal.snapshot(frame));
            QVERIFY2(frame.images.size()==1,format.constData());
            const auto pixel=frame.images.first().image.pixelColor(0,0);
            QVERIFY(qAbs(pixel.red()-expected.red())<=4);
            QVERIFY(qAbs(pixel.green()-expected.green())<=4);
            QVERIFY(qAbs(pixel.blue()-expected.blue())<=4);
            QCOMPARE(frame.cursor,QPoint(0,0));
        };
        for(const auto &format:{QByteArray("BMP"),QByteArray("PPM")}){
            QByteArray bytes;QBuffer buffer(&bytes);QVERIFY(buffer.open(QIODevice::WriteOnly));
            QVERIFY2(source.save(&buffer,format.constData()),format.constData());
            checkImage(bytes,Qt::white,format);
        }

        // Optional Qt format plugins add these handlers without changing the
        // protocol adapter or application dependency set.
        const auto readers=QImageReader::supportedImageFormats();
        const auto writers=QImageWriter::supportedImageFormats();
        for(const auto &format:{QByteArray("tiff"),QByteArray("qoi"),QByteArray("jp2"),QByteArray("avif"),
                                QByteArray("heif"),QByteArray("ico"),QByteArray("dds"),
                                QByteArray("psd"),QByteArray("pcx"),QByteArray("sgi"),QByteArray("ras"),
                                QByteArray("exr"),QByteArray("hdr"),QByteArray("jxl")}){
            if(!readers.contains(format)||!writers.contains(format))continue;
            QByteArray bytes;QBuffer buffer(&bytes);QVERIFY(buffer.open(QIODevice::WriteOnly));
            QVERIFY2(source.save(&buffer,format.constData()),format.constData());
            checkImage(bytes,Qt::white,format);
        }

        if(readers.contains(QByteArray("icns")))checkImage(tinyIcns(source),Qt::white,QByteArray("icns"));
        QImage oversizedIcon{2049,1,QImage::Format_RGB32};oversizedIcon.fill(Qt::white);
        const auto oversizedBytes=tinyIcns(oversizedIcon);QVERIFY(!oversizedBytes.isEmpty());
        terminal.reset();
        QByteArray oversizedPacket("\x1b]1337;File=inline=1;doNotMoveCursor=1:");
        oversizedPacket+=oversizedBytes.toBase64();oversizedPacket+='\x07';
        QVERIFY(terminal.feed(oversizedPacket));
        Frame rejected;QVERIFY(terminal.snapshot(rejected));QVERIFY(rejected.images.isEmpty());
        if(!readers.contains(QByteArray("pdf")))QSKIP("Qt PDF image plugin is not installed");
        checkImage(tinyPdf(),QColor(Qt::red),QByteArray("pdf"));
    }

    void terminalCheckpointRestoresHistoryAndGraphics()
    {
        Terminal original{20, 12};
        QVERIFY(original.resize(20, 12, {10, 20}));
        original.setCellScale(1.5);
        QVERIFY(original.feed("checkpoint history\r\n"));
        QVERIFY(original.feed("\x1b[?1070l\x1bP7;1q#1;2;100;0;0~\x1b\\"));

        QImage png{3, 2, QImage::Format_RGBA8888};
        png.fill(QColor(Qt::green));
        QByteArray bytes;
        QBuffer buffer(&bytes);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(png.save(&buffer, "PNG"));
        const auto encoded = bytes.toBase64();
        const QByteArray header = "inline=1;width=2;height=1;preserveAspectRatio=0;doNotMoveCursor=1;size="
            + QByteArray::number(bytes.size()) + ";name=Y2hhcnQucG5n";
        const QByteArray kittyImage = "\x1b]1337;File=" + header + ':' + encoded + '\x07';
        QVERIFY(original.feed(kittyImage));

        const QByteArray state = original.checkpoint();
        QVERIFY(!state.isEmpty());
        Terminal restored{20, 12};
        QVERIFY(restored.restoreCheckpoint(state));
        QCOMPARE(restored.historyText(), original.historyText());

        Frame originalFrame;
        Frame restoredFrame;
        QVERIFY(original.snapshot(originalFrame));
        QVERIFY(restored.snapshot(restoredFrame));
        QCOMPARE(restoredFrame.cursor, originalFrame.cursor);
        QCOMPARE(restoredFrame.images.size(), originalFrame.images.size());
        QCOMPARE(restoredFrame.images.size(), 2);
        QCOMPARE(restoredFrame.images[0].image.pixelColor(0, 0), originalFrame.images[0].image.pixelColor(0, 0));
        QCOMPARE(restoredFrame.images[1].image.pixelColor(0, 0), originalFrame.images[1].image.pixelColor(0, 0));
        const auto originalNamedImage=std::find_if(originalFrame.images.cbegin(),originalFrame.images.cend(),[](const auto &image){
            return image.accessibleFileName==QStringLiteral("chart.png");
        });
        QVERIFY(originalNamedImage!=originalFrame.images.cend());
        QCOMPARE(originalNamedImage->imageId,quint32(0x70000000u));
        const auto restoredNamedImage=std::find_if(restoredFrame.images.cbegin(),restoredFrame.images.cend(),[originalNamedImage](const auto &image){
            return image.imageId==originalNamedImage->imageId;
        });
        QVERIFY(restoredNamedImage!=restoredFrame.images.cend());
        QCOMPARE(restoredNamedImage->accessibleFileName,QStringLiteral("chart.png"));

        const QByteArray sharedRegisterUse = "\x1bP7;1q#1~\x1b\\";
        QVERIFY(original.feed(sharedRegisterUse));
        QVERIFY(restored.feed(sharedRegisterUse));
        QVERIFY(original.snapshot(originalFrame));
        QVERIFY(restored.snapshot(restoredFrame));
        QCOMPARE(restoredFrame.images.size(), originalFrame.images.size());
        QCOMPARE(restoredFrame.images.last().image.pixelColor(0, 0), QColor(Qt::red));
        QCOMPARE(restoredFrame.images.last().image.pixelColor(0, 0), originalFrame.images.last().image.pixelColor(0, 0));
    }

    void legacySixelDisplay()
    {
        Terminal terminal{30,12};
        QVERIFY(terminal.resize(30,12,{10,20}));
        QSignalSpy replies(&terminal,&Terminal::writeRequested);
        const QByteArray raster("\x1bP0;1;0q\"1;1;6;6#1;2;100;0;0!3~#2;2;0;100;0!3~\x1b\\");
        for(const char byte:raster)QVERIFY(terminal.feed(QByteArrayView(&byte,1)));
        Frame frame;QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(),1);
        const auto image=frame.images.first().image;
        QCOMPARE(image.size(),QSize(6,6));
        QCOMPARE(image.pixelColor(0,0),QColor(Qt::red));
        QCOMPARE(image.pixelColor(5,5),QColor(Qt::green));
        QVERIFY(replies.isEmpty());

        // Transparent untouched pixels, DEC HLS, carriage return, new band.
        terminal.reset();
        const QByteArray transparent("\x1bP0;1;0q\"1;1;2;12#1;1;0;50;100@?$-#2;2;100;100;100?@\x1b\\");
        QVERIFY(terminal.feed(transparent));QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(),1);
        QCOMPARE(frame.images.first().image.pixelColor(0,0),QColor(Qt::blue));
        QCOMPARE(frame.images.first().image.pixelColor(1,0).alpha(),0);
        QCOMPARE(frame.images.first().image.pixelColor(1,6),QColor(Qt::white));

        terminal.reset();
        QVERIFY(terminal.feed("\x1bPq!999999999~\x1b\\"));
        QVERIFY(terminal.feed("\x1bPq\"1;1;4096;4096~\x1b\\"));
        QVERIFY(terminal.feed("\x1bPq#256;2;100;0;0~\x1b\\"));
        QVERIFY(terminal.feed("recovered"));
        QVERIFY(terminal.snapshot(frame));QVERIFY(frame.images.isEmpty());
        QVERIFY(terminal.historyText().contains(QStringLiteral("recovered")));
        QVERIFY(terminal.feed(raster));QVERIFY(terminal.snapshot(frame));QCOMPARE(frame.images.size(),1);
    }

    void legacySixelLatePaletteDefinitionRecolorsEarlierPixels()
    {
        Terminal terminal{4,3};
        QVERIFY(terminal.resize(4,3,{10,20}));

        // Sixel pixels keep register indices until the complete DCS has been
        // decoded. The second definition therefore changes both pixels that
        // were written before and after it.
        QVERIFY(terminal.feed("\x1bP0;1;0q#1;2;100;0;0@#1;2;0;100;0@\x1b\\"));
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(),1);
        QCOMPARE(frame.images.first().image.pixelColor(0,0),QColor(Qt::green));
        QCOMPARE(frame.images.first().image.pixelColor(1,0),QColor(Qt::green));
    }

    // VT340 shared register definitions persist even when a DCS paints no pixels.
    void legacySixelSharedPaletteUpdatesWithoutRaster()
    {
        Terminal terminal{4,3};
        QVERIFY(terminal.resize(4,3,{10,20}));
        QVERIFY(terminal.feed("\x1b[?1070l"));
        // The omitted final RGB component defaults to zero, as do empty
        // parameter fields in the DEC graphics string.
        QVERIFY(terminal.feed("\x1bP7;1q#1;2;100;;\x1b\\"));
        QVERIFY(terminal.feed("\x1bP7;1q#1~\x1b\\"));

        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(),1);
        QCOMPARE(frame.images.first().image.pixelColor(0,0),QColor(Qt::red));

        terminal.reset();
        QVERIFY(terminal.feed("\x1bP7;1q#1~\x1b\\"));
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(),1);
        QCOMPARE(frame.images.first().image.pixelColor(0,0),QColor(51,51,204));
    }

    void legacySixelSharedPaletteRecolorsEarlierPlacement()
    {
        Terminal terminal{4,3};
        QVERIFY(terminal.resize(4,3,{10,20}));
        QVERIFY(terminal.feed("\x1b[?1070l"));
        QVERIFY(terminal.feed("\x1bP7;1q#1;2;100;0;0@\x1b\\"));

        Frame before;
        QVERIFY(terminal.snapshot(before));
        QCOMPARE(before.images.size(),1);
        QCOMPARE(before.images.first().image.pixelColor(0,0),QColor(Qt::red));

        // A later image redefines the shared register, recoloring the first.
        QVERIFY(terminal.feed("\x1bP7;1q#1;2;0;0;100@\x1b\\"));
        // A register-only DCS then updates both existing placements.
        QVERIFY(terminal.feed("\x1bP7;1q#1;2;0;100;0\x1b\\"));
        Frame after;
        QVERIFY(terminal.snapshot(after));
        QCOMPARE(after.images.size(),2);
        const auto first=std::find_if(after.images.cbegin(),after.images.cend(),[&before](const auto &image){
            return image.imageId==before.images.first().imageId;
        });
        QVERIFY(first!=after.images.cend());
        QCOMPARE(first->placementId,before.images.first().placementId);
        QCOMPARE(first->cell,before.images.first().cell);
        for(const auto &image:after.images)QCOMPARE(image.image.pixelColor(0,0),QColor(Qt::green));
    }

    void legacySixelSharedPaletteCheckpointRestoresEarlierPlacement()
    {
        Terminal original{4,3};
        QVERIFY(original.resize(4,3,{10,20}));
        QVERIFY(original.feed("\x1b[?1070l"));
        QVERIFY(original.feed("\x1bP7;1q#1;2;100;0;0@\x1b\\"));
        Frame before;
        QVERIFY(original.snapshot(before));
        QCOMPARE(before.images.size(),1);
        const auto checkpoint=original.checkpoint();
        QVERIFY(!checkpoint.isEmpty());

        Terminal restored{4,3};
        QVERIFY(restored.restoreCheckpoint(checkpoint));
        QVERIFY(restored.feed("\x1bP7;1q#1;2;0;0;100\x1b\\"));
        Frame after;
        QVERIFY(restored.snapshot(after));
        QCOMPARE(after.images.size(),1);
        QCOMPARE(after.images.first().image.pixelColor(0,0),QColor(Qt::blue));
    }

    void legacySixelPrivatePaletteDoesNotRecolorEarlierPlacement()
    {
        Terminal terminal{4,3};
        QVERIFY(terminal.resize(4,3,{10,20}));
        QVERIFY(terminal.feed("\x1bP7;1q#1;2;100;0;0@\x1b\\"));
        QVERIFY(terminal.feed("\x1b[?1070l"));
        QVERIFY(terminal.feed("\x1bP7;1q#1;2;0;0;100\x1b\\"));
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(),1);
        QCOMPARE(frame.images.first().image.pixelColor(0,0),QColor(Qt::red));
    }

    void legacySixelPreservesPendingWrap()
    {
        Terminal terminal{5, 3};
        QVERIFY(terminal.resize(5, 3, {10, 20}));
        QVERIFY(terminal.feed("\x1b[?80h"));
        QVERIFY(terminal.feed("abcde"));

        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.cursor, QPoint(4, 0));

        // DECSDM draws the image at home. The screen's pending-wrap state
        // must still apply to the next printable character after the image.
        QVERIFY(terminal.feed("\x1bP0;1;0q??\x1b\\"));
        QVERIFY(terminal.feed("X"));
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(), 1);
        QCOMPARE(frame.images.first().cell, QPoint(0, 0));
        QCOMPARE(frame.rows.at(0).at(4).text, QStringLiteral("e"));
        QCOMPARE(frame.rows.at(1).at(0).text, QStringLiteral("X"));
        QCOMPARE(frame.cursor, QPoint(1, 1));
    }

    void legacySixelPreservesPendingWrapAndCurrentRendition()
    {
        Terminal terminal{5, 3};
        QVERIFY(terminal.resize(5, 3, {10, 20}));
        QVERIFY(terminal.feed("\x1b[?80h\x1b[38;2;1;2;3mabcde\x1b[38;2;4;5;6m"));

        QVERIFY(terminal.feed("\x1bP0;1;0q??\x1b\\"));
        QVERIFY(terminal.feed("X"));

        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(), 1);
        QCOMPARE(frame.rows.at(1).at(0).text, QStringLiteral("X"));
        QCOMPARE(frame.rows.at(1).at(0).foreground, qRgb(4, 5, 6));
    }

    void legacySixelPreservesPendingWrapWithMargins()
    {
        Terminal terminal{6, 4};
        QVERIFY(terminal.resize(6, 4, {10, 20}));
        QVERIFY(terminal.feed("\x1b[?69h\x1b[2;5s\x1b[2;4r\x1b[?6h\x1b[2B\x1b[?80h"));
        QVERIFY(terminal.feed("abcd"));

        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.cursor, QPoint(4, 3));

        QVERIFY(terminal.feed("\x1bP0;1;0q??\x1b\\"));
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.cursor, QPoint(4, 3));
        QVERIFY(terminal.feed("X"));
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(), 1);
        QCOMPARE(frame.images.first().cell, QPoint(0, 0));
        QCOMPARE(frame.cursor, QPoint(2, 3));
        QCOMPARE(frame.rows.at(2).at(1).text, QStringLiteral("a"));
        QCOMPARE(frame.rows.at(2).at(4).text, QStringLiteral("d"));
        QCOMPARE(frame.rows.at(3).at(1).text, QStringLiteral("X"));
    }

    void legacyGraphicsQueriesAndSharedPalette()
    {
        Terminal terminal{30,12};
        QVERIFY(terminal.resize(30,12,{12,24}));
        terminal.setCellScale(1.5);
        QSignalSpy replies(&terminal,&Terminal::writeRequested);
        const QByteArray query("\x1b]1337;ReportCellSize\x07");
        for(const char byte:query)QVERIFY(terminal.feed(QByteArrayView(&byte,1)));
        QCOMPARE(replies.size(),1);
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b]1337;ReportCellSize=16.00;8.00;1.5\x1b\\"));
        // Native reply, adapter reply, native reply: wire ordering matters.
        QVERIFY(terminal.feed("\x1b[?5522$p\x1b[?1070$p\x1b[?5522$p"));
        QCOMPARE(replies.size(),3);
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?5522;0$y"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?1070;1$y"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?5522;0$y"));
        // Multiple private mode values retain native cursor processing.
        const QByteArray shared("\x1b[?25;1070l\x1b[?1070$p");
        for(const char byte:shared)QVERIFY(terminal.feed(QByteArrayView(&byte,1)));
        QCOMPARE(replies.size(),1);
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?1070;2$y"));
        // Shared palette changes apply only after successful decoding.
        QVERIFY(terminal.feed("\x1b[1;1H\x1bP7;1q#1;2;100;0;0~\x1b\\"));
        QVERIFY(terminal.feed("\x1bP7;1q#1;2;0;100;0!999999~\x1b\\"));
        QVERIFY(terminal.feed("\x1b[3;1H\x1bP7;1q#1~\x1b\\"));
        QVERIFY(terminal.feed("\x1b[?1070h\x1b[5;1H\x1bP7;1q#1~\x1b\\"));
        Frame frame;QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(),3);
        int red=0,blue=0;
        for(const auto &placement:frame.images){
            red+=placement.image.pixelColor(0,0)==QColor(Qt::red);
            blue+=placement.image.pixelColor(0,0)==QColor(51,51,204); // VT340 register 1
        }
        QCOMPARE(red,2);QCOMPARE(blue,1);
        terminal.reset();
        QVERIFY(terminal.feed("\x1b[?80$p"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?80;2$y"));
        QVERIFY(terminal.feed("\x1b[?1070$p"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?1070;1$y"));
        // P1 legacy ratio, an explicit raster ratio override, and a blank
        // opaque sixel band all retain a real extent.
        QVERIFY(terminal.resize(30,12,{2,2}));
        QVERIFY(terminal.snapshot(frame));
        const auto priorScrollTotal = frame.scrollTotal;
        QVERIFY(terminal.feed("\x1b[6;5H\x1bP2;1q~\x1b\\"));
        QVERIFY(terminal.snapshot(frame));QCOMPARE(frame.images.size(),1);
        QCOMPARE(frame.images.first().image.size(),QSize(1,6));
        // Scrolling mode retains natural raster height; terminal rows scroll
        // under the image instead of scaling it down to the viewport.
        QCOMPARE(frame.images.first().pixelSize.height(),30);
        QCOMPARE(frame.cursor,QPoint(4,11));
        QCOMPARE(frame.scrollTotal-priorScrollTotal,9);
        terminal.reset();
        QVERIFY(terminal.feed("\x1b[?80h\x1b[?80$p"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?80;1$y"));
        QVERIFY(terminal.feed("\x1b[10;1H\x1bP0;1;0q??\x1b\\"));
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.cursor,QPoint(0,9)); // DECSDM set leaves the cursor unchanged.
        QVERIFY(terminal.feed("\x1b[?80l\x1b[?80$p"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?80;2$y"));
        terminal.reset();
        QVERIFY(terminal.feed("\x1bP7;0q??\x1b\\"));
        QVERIFY(terminal.snapshot(frame));QCOMPARE(frame.images.size(),1);
        QCOMPARE(frame.images.first().image.size(),QSize(2,6));
        QVERIFY(replies.isEmpty());
    }

    void legacySixelMatchesAllVT340DefaultRegisters()
    {
        Terminal terminal{2,20};
        QVERIFY(terminal.resize(2,20,{1,1}));
        constexpr std::array<std::array<int,3>,17> expectedPercent{{
            {0,0,0},{20,20,80},{80,13,13},{20,80,20},
            {80,20,80},{20,80,80},{80,80,20},{53,53,53},
            {26,26,26},{33,33,60},{60,26,26},{33,60,33},
            {60,33,60},{33,60,60},{60,60,33},{80,80,80},
            {0,0,0} // Extended registers start black.
        }};

        QVERIFY(terminal.feed("\x1b[?80h")); // Fixed-screen mode keeps all probes at one position.
        for(int index=0;index<int(expectedPercent.size());++index){
            QByteArray image="\x1bP7;0;0q\"1;1;1;1#";
            image+=QByteArray::number(index);
            image+="~\x1b\\";
            QVERIFY(terminal.feed(image));
        }

        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(),int(expectedPercent.size()));
        for(int index=0;index<int(expectedPercent.size());++index){
            const auto &percent=expectedPercent[size_t(index)];
            const QColor expected(percent[0]*255/100,percent[1]*255/100,percent[2]*255/100);
            QCOMPARE(frame.images.at(index).image.pixelColor(0,0),expected);
        }
    }

    // DEC HLS colors use a blue-zero hue wheel and map RGB primaries to 120-degree steps.
    void legacySixelHlsUsesDecHueWheel()
    {
        Terminal terminal{2, 4};
        QVERIFY(terminal.resize(2, 4, {1, 1}));
        QVERIFY(terminal.feed("\x1b[?80h"));
        QVERIFY(terminal.feed("\x1bP7;1q#1;1;0;50;100~\x1b\\"));
        QVERIFY(terminal.feed("\x1bP7;1q#1;1;120;50;100~\x1b\\"));
        QVERIFY(terminal.feed("\x1bP7;1q#1;1;240;50;100~\x1b\\"));

        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(), 3);
        QCOMPARE(frame.images.at(0).image.pixelColor(0, 0), QColor(Qt::blue));
        QCOMPARE(frame.images.at(1).image.pixelColor(0, 0), QColor(Qt::red));
        QCOMPARE(frame.images.at(2).image.pixelColor(0, 0), QColor(Qt::green));
    }

    void iTermApplicationMarks()
    {
        Terminal terminal{20,5};
        QList<quint64> marks;
        connect(&terminal,&Terminal::programMarkRequested,&terminal,[&]{marks.append(terminal.markActiveCursor());});
        QSignalSpy replies(&terminal,&Terminal::writeRequested);
        const QByteArray first="first\x1b]1337;SetMark\x07";
        for(const char byte:first)QVERIFY(terminal.feed(QByteArrayView(&byte,1)));
        QVERIFY(terminal.feed("\r\nsecond\r\nthird\x1b]1337;SetMark\x1b\\\r\n"));
        QCOMPARE(marks.size(),2);
        QVERIFY(marks[0]&&marks[1]);
        QVERIFY(terminal.feed(QByteArray("filler\r\n").repeated(20)));
        QVERIFY(terminal.scrollToMark(marks[0]));
        Frame frame;QVERIFY(terminal.snapshot(frame));const auto a=frame.scrollOffset;
        QVERIFY(terminal.scrollToMark(marks[1]));
        QVERIFY(terminal.snapshot(frame));QCOMPARE(frame.scrollOffset,a+2);
        QVERIFY(terminal.feed("\x1b]1337;SetMark=unexpected\x07"));
        QCOMPARE(marks.size(),2);
        QVERIFY(replies.isEmpty());
    }

    void sixelCapabilityNegotiation()
    {
        Terminal terminal{30,12};
        QVERIFY(terminal.resize(30,12,{12,24}));
        QSignalSpy replies(&terminal,&Terminal::writeRequested);
        QVERIFY(terminal.feed("\x1b[c"));
        QCOMPARE(replies.size(),1);
        const auto attributes=replies.takeFirst().first().toByteArray();
        QVERIFY(attributes.startsWith("\x1b[?62;"));
        QVERIFY(attributes.contains(";4;")); // advertise only implemented static graphics
        const QByteArray requests="\x1b[?1;1;0S\x1b[?1;4;0S\x1b[?2;1;0S\x1b[?2;4;0S\x1b[?3;1;0S\x1b[?2;3;5;5S\x1b[?1;5;0S";
        for(const char byte:requests)QVERIFY(terminal.feed(QByteArrayView(&byte,1)));
        const QList<QByteArray> expected{"\x1b[?1;0;256S","\x1b[?1;0;256S","\x1b[?2;0;360;288S","\x1b[?2;0;2048;1024S","\x1b[?3;1S","\x1b[?2;3S","\x1b[?1;2S"};
        QCOMPARE(replies.size(),expected.size());
        for(const auto &reply:expected)QCOMPARE(replies.takeFirst().first().toByteArray(),reply);
        QVERIFY(terminal.feed("\x1b[?1;3;16S\x1b[?1;3;257S\x1b[?1;1S"));
        QCOMPARE(replies.size(),3);
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?1;0;16S"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?1;3S"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?1;0;16S"));
        QVERIFY(terminal.feed("\x1bP7;1q#16;2;100;0;0~\x1b\\"));
        Frame frame;QVERIFY(terminal.snapshot(frame));QVERIFY(frame.images.isEmpty());
        QVERIFY(terminal.feed("\x1bP7;1q#15;2;100;0;0~\x1b\\"));
        QVERIFY(terminal.snapshot(frame));QCOMPARE(frame.images.size(),1);
        QVERIFY(terminal.feed("\x1b[?1;2S"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?1;0;256S"));
        QVERIFY(terminal.feed("\x1b[3;1H\x1bP7;1q#255;2;0;100;0~\x1b\\"));
        QVERIFY(terminal.snapshot(frame));QCOMPARE(frame.images.size(),2);
        QVERIFY(terminal.feed("\x1b[?1;3;8S\x1b""c\x1b[?1;1S"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?1;0;8S"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?1;0;256S"));
        QVERIFY(replies.isEmpty());
    }

    void sixelScrollsRightPreferenceAndModeOverride()
    {
        Terminal terminal{5,8};
        QVERIFY(terminal.resize(5,8,{1,1}));
        QSignalSpy replies(&terminal,&Terminal::writeRequested);
        QVERIFY(terminal.feed("\x1b[?8452$p"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?8452;2$y"));

        const QByteArray image="\x1bP7;0;0q\"1;1;2;1#1;2;100;0;0@\x1b\\";
        QVERIFY(terminal.feed("\x1b[2;4H"));
        QVERIFY(terminal.feed(image));
        Frame frame;QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(),1);
        QCOMPARE(frame.cursor,QPoint(3,2)); // Default leaves text at the image's starting column.

        terminal.reset();
        terminal.setSixelScrollsRight(true);
        QVERIFY(terminal.feed("\x1b[?8452$p"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?8452;1$y"));
        QVERIFY(terminal.feed("\x1b[2;4H"));
        QVERIFY(terminal.feed(image));
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.cursor,QPoint(0,2)); // Image crosses the right margin and wraps to the next row.

        QVERIFY(terminal.feed("\x1b[?8452l\x1b[?8452$p"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?8452;2$y"));
        terminal.reset();
        QVERIFY(terminal.feed("\x1b[?8452$p"));
        QCOMPARE(replies.takeFirst().first().toByteArray(),QByteArray("\x1b[?8452;1$y"));
    }

    void sixelScrollsRightWrapsWithinActiveMargins()
    {
        Terminal terminal{8,5};
        QVERIFY(terminal.resize(8,5,{1,1}));
        QVERIFY(terminal.feed("0AAAAAAA\r\n1BBBBBBB\r\n2CCCCCCC\r\n3DDDDDDD\r\n4EEEEEEE"));

        // Keep the right-scroll behavior inside both the horizontal margins
        // and the vertical scrolling region when the image crosses the edge.
        QVERIFY(terminal.feed("\x1b[?69h\x1b[2;5s\x1b[2;4r\x1b[?6h\x1b[?8452h\x1b[3;4H"));
        const QByteArray image="\x1bP7;0;0q\"1;1;2;1#1;2;100;0;0@\x1b\\";
        QVERIFY(terminal.feed(image));

        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(),1);
        QCOMPARE(frame.cursor,QPoint(1,3)); // Wrapped to the left margin at the region's bottom.
        QCOMPARE(frame.rows.at(0).at(1).text,QStringLiteral("A"));
        QCOMPARE(frame.rows.at(1).at(0).text,QStringLiteral("1")); // Outside DECLRMM remains fixed.
        QCOMPARE(frame.rows.at(1).at(1).text,QStringLiteral("C"));
        QCOMPARE(frame.rows.at(2).at(1).text,QStringLiteral("D"));
        QCOMPARE(frame.rows.at(4).at(1).text,QStringLiteral("E"));
    }

    // Tall scrolling Sixel advances stay inside the configured vertical region.
    void legacySixelScrollsTallImageWithinVerticalMargins()
    {
        Terminal terminal{8, 5};
        QVERIFY(terminal.resize(8, 5, {1, 1}));
        QVERIFY(terminal.feed("0AAAAAAA\r\n1BBBBBBB\r\n2CCCCCCC\r\n3DDDDDDD\r\n4EEEEEEE"));
        QVERIFY(terminal.feed("\x1b[?69h\x1b[2;7s\x1b[2;3r\x1b[?6h\x1b[2;4H"));
        QVERIFY(terminal.feed("\x1bP7;0;0q~-~-~\x1b\\"));

        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.images.size(), 1);
        QCOMPARE(frame.images.first().pixelSize, QSize(1, 18));
        QCOMPARE(frame.cursor, QPoint(4, 2));
        QCOMPARE(frame.rows.at(0).at(0).text, QStringLiteral("0"));
        QCOMPARE(frame.rows.at(3).at(0).text, QStringLiteral("3"));
        QCOMPARE(frame.rows.at(4).at(0).text, QStringLiteral("4"));
    }

    // Prompt markers support command output and history navigation, and clearing scrollback preserves modes until reset.
    void promptsAndHistory()
    {
        Terminal terminal{20, 3};

        for (int i = 0; i < 5; ++i) {
            terminal.feed(
                "\x1b]133;A\x07$ \x1b]133;B\x07"
                "command\r\n\x1b]133;C\x07result\r\n\x1b]133;D;0\x07");
        }

        terminal.feed("\x1b]133;A\x07$ \x1b]133;B\x07");
        QCOMPARE(terminal.commandOutput(), QStringLiteral("result"));
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        const auto bottom = frame.scrollOffset;
        terminal.scrollPrompt(-1);
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(frame.scrollOffset < bottom);
        terminal.scrollPrompt(100);
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.scrollOffset, bottom);
        terminal.feed("\x1b[?2004h");
        terminal.clearScrollback();
        QVERIFY(terminal.isModeEnabled(Mode::BracketedPaste));
        terminal.reset();
        QVERIFY(!terminal.isModeEnabled(Mode::BracketedPaste));
        QVERIFY(terminal.historyText().isEmpty());
    }

    // Reading the latest command output preserves the selection and remains independent of cursor position.
    void recentCommandOutput()
    {
        Terminal terminal{80, 4};
        terminal.feed(
            "\x1b]133;A\x07$ \x1b]133;B\x07first\r\n\x1b]133;C\x07older\r\n\x1b]133;D;0\x07"
            "\x1b]133;A\x07$ \x1b]133;B\x07second\r\n\x1b]133;C\x07latest\x1b]133;D;0\x07"
            "\x1b]133;A\x07$ \x1b]133;B\x07");
        QVERIFY(terminal.select({0, 0}, {0, 0}));
        const QString selected = terminal.selectionText();
        QCOMPARE(terminal.commandOutput(), QStringLiteral("latest"));
        QCOMPARE(terminal.selectionText(), selected);
        terminal.feed("\x1b[H");
        QCOMPARE(terminal.commandOutput(), QStringLiteral("latest"));
        terminal.reset();
        QVERIFY(terminal.commandOutput().isEmpty());
    }

    // Fragmented input preserves Unicode styling, and resize or reset keeps the selected scrollback policy.
    void fragmentedInputAndUnlimitedHistory()
    {
        Terminal terminal{80, 5, Terminal::UnlimitedScrollback};
        const QByteArray input = "\x1b[38;2;42;43;44m界\x1b[0m";

        for (char byte : input)
            QVERIFY(terminal.feed(QByteArrayView(&byte, 1)));
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.rows[0][0].foreground, qRgb(42, 43, 44));
        QCOMPARE(frame.rows[0][0].width, 2);
        terminal.reset();

        for (int i = 0; i < 2000; ++i)
            terminal.feed(QByteArray("history-" + QByteArray::number(i) + "\r\n"));
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.scrollTotal, 2001);
        terminal.feed("\x1b[?2004h\x1b[?1049hALTERNATE");
        terminal.setScrollbackLines(512);
        QVERIFY(terminal.historyText().contains(QStringLiteral("ALTERNATE")));
        terminal.feed("\x1b[?1049l");
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(frame.scrollTotal < 2001);
        QVERIFY(terminal.historyText().contains(QStringLiteral("history-1999")));
        QVERIFY(!terminal.historyText().contains(QStringLiteral("history-0\n")));
        QVERIFY(terminal.isModeEnabled(Mode::BracketedPaste));
        terminal.setScrollbackLines(0);
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.scrollTotal, 5);
        terminal.setScrollbackLines(Terminal::UnlimitedScrollback);
        terminal.feed("unlimited-again\r\n");

        for (int i = 0; i < 2000; ++i)
            terminal.feed("new history\r\n");
        QVERIFY(terminal.resize(40, 10));
        QVERIFY(terminal.historyText().contains(QStringLiteral("unlimited-again\n")));
        terminal.feed(
            "\x1b"
            "creset-unlimited\r\n");

        for (int i = 0; i < 2000; ++i)
            terminal.feed("after reset\r\n");
        QVERIFY(terminal.historyText().contains(QStringLiteral("reset-unlimited\n")));
    }

    void clearScrollbackPreservesScreenAndModes_data()
    {
        QTest::addColumn<bool>("alternate");
        QTest::newRow("primary") << false;
        QTest::newRow("alternate") << true;
    }

    // Clearing scrollback preserves screen cells, the cursor and terminal modes on either screen.
    void clearScrollbackPreservesScreenAndModes()
    {
        QFETCH(bool, alternate);
        Terminal terminal{20, 4};
        const QByteArray output{QByteArray("old history\r\n") + QByteArray("filler\r\n").repeated(100) + "primary screen"};
        QVERIFY(terminal.feed(output));

        if (alternate) {
            QVERIFY(terminal.feed("\x1b[?1049hALT SCREEN"));
        }

        QVERIFY(terminal.feed("\x1b[?2004h"));
        Frame before;
        QVERIFY(terminal.snapshot(before));
        terminal.clearScrollback();
        Frame after;
        QVERIFY(terminal.snapshot(after));
        QCOMPARE(after.rows, before.rows);
        QCOMPARE(after.cursor, before.cursor);
        QVERIFY(terminal.isModeEnabled(Mode::BracketedPaste));
        QCOMPARE(terminal.isModeEnabled(Mode::AlternateScreen), alternate);

        if (alternate) {
            QVERIFY(terminal.feed("\x1b[?1049l"));
        }

        QVERIFY(!terminal.historyText().contains(QStringLiteral("old history")));
        QVERIFY(terminal.historyText().contains(QStringLiteral("primary screen")));
        QVERIFY(terminal.snapshot(after));
        QCOMPARE(after.scrollTotal, 4U);
    }

    // Rectangular selections mark the expected cells, and drag anchors follow content as new rows arrive.
    void selectionAnchorsAndRectangles()
    {
        Terminal terminal{12, 3};
        QVERIFY(terminal.resize(12, 3, {10, 20}));
        terminal.feed("012345\r\nabcdef\r\nUVWXYZ");
        QVERIFY(terminal.select({3, 2}, {1, 0}, true));
        QCOMPARE(terminal.selectionText(), QStringLiteral("123\nbcd\nVWX"));
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(frame.rows[0][1].flags & Selected);
        QVERIFY(!(frame.rows[0][0].flags & Selected));
        terminal.clearSelection();
        QVERIFY(terminal.selectionText().isEmpty());
        QVERIFY(gesture(terminal, SelectionEvent::Type::Press, {0, 1}));
        terminal.feed("\r\nnew row");
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {2, 1}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("abcdef\nUVW"));
        terminal.clearSelection();
        QVERIFY(gesture(terminal, SelectionEvent::Type::Drag, {0, 0}));
        QVERIFY(terminal.selectionText().isEmpty());
        QVERIFY(terminal.selectAll());
        QCOMPARE(terminal.selectionText(), terminal.historyText());
    }

    // Selection adjustments move or extend the selected text and return the resulting cell position.
    void semanticSelectionAdjustment()
    {
        Terminal terminal{8, 3};
        QVERIFY(terminal.feed("abcde\r\nfghij\r\nklmno"));
        QVERIFY(terminal.select({2, 1}, {2, 1}));
        QCOMPARE(terminal.selectionText(), QStringLiteral("h"));

        auto cursor = terminal.adjustSelection(SelectionAdjustment::Right, true);
        QVERIFY(cursor);
        QCOMPARE(*cursor, QPoint(3, 1));
        QCOMPARE(terminal.selectionText(), QStringLiteral("hi"));

        cursor = terminal.adjustSelection(SelectionAdjustment::Up, false);
        QVERIFY(cursor);
        QCOMPARE(*cursor, QPoint(3, 0));
        QCOMPARE(terminal.selectionText(), QStringLiteral("d"));

        cursor = terminal.adjustSelection(SelectionAdjustment::StartOfLine, true);
        QVERIFY(cursor);
        QCOMPARE(*cursor, QPoint(0, 0));
        QCOMPARE(terminal.selectionText(), QStringLiteral("abcd"));

        terminal.clearSelection();
        QVERIFY(!terminal.adjustSelection(SelectionAdjustment::Right, false));
    }

    // Reset preserves grapheme cell widths, and history extraction handles wide and combining text at the line edge.
    void unicodeWidthAndReset()
    {
        Terminal terminal{20, 3};
        terminal.feed("👩‍💻🇺🇳❤️");
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.cursor.x(), 6);
        QCOMPARE(frame.rows[0][0].text, QStringLiteral("👩‍💻"));
        QCOMPARE(frame.rows[0][0].width, 2);
        terminal.feed(
            "\x1b[?2027l\x1b"
            "c👩‍💻");
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.cursor.x(), 2);

        for (bool wrap : {true, false}) {
            Terminal narrow{9, 3};

            if (!wrap)
                narrow.feed("\x1b[?7l");
            narrow.feed("Älpha 界é");
            QCOMPARE(narrow.historyText(), QStringLiteral("Älpha 界é"));
        }
    }

    void incrementalBlinkingText()
    {
        Terminal terminal{12,3};
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(!frame.hasBlinkingText);
        const auto initialGeneration=frame.generation;
        Frame second;
        QVERIFY(terminal.snapshot(second));
        QCOMPARE(second.generation,initialGeneration);
        QVERIFY(terminal.feed("\x1b[5mA\x1b[0m\x1b[3;1HB"));
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(frame.hasBlinkingText);
        QVERIFY(frame.generation>initialGeneration);
        const auto generation=frame.generation;
        QVERIFY(terminal.snapshot(second));
        QCOMPARE(second.generation,generation);
        QVERIFY(terminal.selectAll());
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(frame.generation>generation);
        QVERIFY(frame.rows[0][0].flags & Selected);
        terminal.clearSelection();
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(!(frame.rows[0][0].flags & Selected));
        // Cursor-only and independent row changes preserve the earlier flag.
        QVERIFY(terminal.feed("\x1b[2;1HC\x1b[3;3H"));
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(frame.hasBlinkingText);
        QVERIFY(terminal.feed("\x1b[1;1H\x1b[2K\x1b[5;8mA\x1b[0m"));
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(!frame.hasBlinkingText);
        QVERIFY(terminal.feed("\x1b[2;1H\x1b[5mD\x1b[0m"));
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(frame.hasBlinkingText);
        QVERIFY(terminal.feed("\x1b[2J"));
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(!frame.hasBlinkingText);
    }

    // Frames preserve cursor and palette overrides, and grapheme queries report UTF-16 lengths and cell widths.
    void cursorAndPalettePolicy()
    {
        Terminal terminal{12, 3};
        terminal.setDefaultCursor(CursorStyle::Underline, false);
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.cursorStyle, CursorStyle::Underline);
        QVERIFY(!frame.cursorBlinking);
        terminal.feed("\x1b[5 q界\x1b[1;2H");
        terminal.setDefaultCursor(CursorStyle::Block, false);
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.cursorStyle, CursorStyle::Beam);
        QVERIFY(frame.cursorBlinking);
        QVERIFY(frame.cursorWideTail);
        terminal.feed("\x1b[0 q\x1b[?25l");
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.cursorStyle, CursorStyle::Block);
        QVERIFY(!frame.cursorVisible);
        terminal.feed("\x1b[?25h\x1b[H\x1b]4;1;#123456\x1b\\\x1b[31mA\x1b[1mB\x1b[91mC");
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.rows[0][0].foreground, qRgb(0x12, 0x34, 0x56));
        QCOMPARE(frame.rows[0][1].foreground, frame.rows[0][0].foreground);
        QVERIFY(frame.rows[0][1].flags & BoldFont);
        QVERIFY(frame.rows[0][2].foreground != frame.rows[0][1].foreground);
        terminal.setDecorations(Qt::yellow, QColor{}, Qt::black, Qt::cyan);
        terminal.feed("\x1b]17;#ff0000\x1b\\\x1b]19;#ffffff\x1b\\");
        QVERIFY(terminal.snapshot(frame));
        QCOMPARE(frame.selectionBackground, QColor(Qt::cyan));
        QCOMPARE(frame.selectionForeground, QColor(Qt::black));
        const auto graphemes = GhosttyQt::graphemes(QStringLiteral("é界👩‍💻"));
        QCOMPARE(graphemes.size(), 3);
        QCOMPARE(graphemes[0].length, 2);
        QCOMPARE(graphemes[0].width, 1);
        QCOMPARE(graphemes[1].length, 1);
        QCOMPARE(graphemes[1].width, 2);
        QCOMPARE(graphemes[2].length, 5);
        QCOMPARE(graphemes[2].width, 2);
    }

    // Invalid images are rejected without interrupting text output or exposing clipboard data.
    void rejectedImagesAndClipboard()
    {
        Terminal terminal{20, 3};
        QSignalSpy replies{&terminal, &Terminal::writeRequested};
        QVERIFY(
            terminal.feed("\x1b_Ga=T,i=4,s=4294967295,v=4294967295,f=32;AAAA\x1b\\"
                          "\x1b_Ga=T,i=5,f=100;bm90cG5n\x1b\\"
                          "\x1b]52;c;ZXh0ZXJuYWwgY2xpcGJvYXJk\x07"
                          "\x1b]52;c;?\x07"
                          "safe"));
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        QVERIFY(frame.images.isEmpty());
        QCOMPARE(frame.rows[0][0].text, QStringLiteral("s"));

        for (const auto &reply : replies)
            QVERIFY(!reply[0].toByteArray().contains("ZXh0ZXJuYWwgY2xpcGJvYXJk"));
    }
};

QTEST_GUILESS_MAIN(TerminalTest)
#include "terminaltest.moc"
