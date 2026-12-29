// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "Terminal.h"
#include "HistoryReader.h"
#include <QElapsedTimer>
#include <QTest>
#include <algorithm>
using namespace GhosttyQt;
class PerformanceQualificationTest : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void sustainedCompressionPreservesHistory() {
        Terminal terminal{100,30,Terminal::UnlimitedScrollback};
        QVERIFY(terminal.feed("compression-start\r\n"));
        const QByteArray block=QByteArray("retained unicode 界é with color \x1b[31mred\x1b[0m\r\n").repeated(4096);
        for(int i=0;i<12;++i){
            QVERIFY(terminal.feed(block));
            QCoreApplication::processEvents();
            QTest::qWait(5);
        }
        QVERIFY(terminal.feed("compression-end\r\n"));
        QTest::qWait(300);
        const auto history=terminal.historyText();
        QVERIFY(history.contains(QStringLiteral("compression-start")));
        QVERIFY(history.contains(QStringLiteral("compression-end")));
        QCOMPARE(history.count(QStringLiteral("retained unicode")),12*4096);
    }
    void repeatedSnapshotsReuseQualifiedFrame() {
        QElapsedTimer timer;timer.start();
        Terminal terminal{160,60,1000};
        const auto startup=timer.nsecsElapsed();
        QVERIFY(terminal.feed(QByteArray("line with \x1b[5mblink\x1b[0m and unicode 界\r\n").repeated(60)));
        Frame current;
        timer.restart();QVERIFY(terminal.snapshot(current));
        const auto firstFrame=timer.nsecsElapsed();
        const auto generation=current.generation;
        QVERIFY(current.hasBlinkingText);
        timer.restart();
        for(int i=0;i<5000;++i){
            Frame consumer;
            QVERIFY(terminal.snapshot(consumer));
            QCOMPARE(consumer.generation,generation);
            QVERIFY(consumer.hasBlinkingText);
        }
        const auto cached=timer.nsecsElapsed();
        QVERIFY(terminal.feed("\x1b[2J"));
        QVERIFY(terminal.snapshot(current));
        QVERIFY(current.generation>generation);
        QVERIFY(!current.hasBlinkingText);
        qInfo("first terminal %.3f ms; first populated frame %.3f ms; 5000 cached consumer snapshots %.3f ms",
              startup/1e6,firstFrame/1e6,cached/1e6);
    }
    void movedRowSnapshotReuse()
    {
        constexpr int columns{160};
        constexpr int cycles{512};
        Terminal terminal{columns, 60, 1000};
        QByteArray output;
        for (int line = 0; line < 512; ++line) {
            const bool blinking = line % 13 == 0;
            const int contentLength = line % 3 == 0 ? columns + 1 : columns / 2;
            if (blinking)
                output += "\x1b[5m";
            output += "line-" + QByteArray::number(line) + QByteArray(contentLength, char('a' + line % 26));
            if (blinking)
                output += "\x1b[0m";
            output += "\r\n";
        }
        QVERIFY(terminal.feed(output));
        Frame frame;
        QVERIFY(terminal.snapshot(frame));
        const auto originalRows = frame.rows;
        QElapsedTimer timer;
        qint64 captureNanoseconds{0};
        for (int i = 0; i < cycles; ++i) {
            QVERIFY(terminal.feed("\x1b[2;1H\x1b[L"));
            timer.start();
            QVERIFY(terminal.snapshot(frame));
            captureNanoseconds += timer.nsecsElapsed();
            QVERIFY(terminal.feed("\x1b[2;1H\x1b[M"));
            timer.start();
            QVERIFY(terminal.snapshot(frame));
            captureNanoseconds += timer.nsecsElapsed();
        }
        QCOMPARE(frame.rows, originalRows);
        qInfo("kwing-moved-row-snapshot cycles=%d snapshots=%d capture_ms=%.3f us_per_snapshot=%.3f",
              cycles,
              cycles * 2,
              double(captureNanoseconds) / 1e6,
              double(captureNanoseconds) / 1e3 / (cycles * 2));
    }
    void boundedMixedStream() {
        QElapsedTimer timer; timer.start();
        Terminal terminal{120,40,10000};
        const auto startup=timer.nsecsElapsed();
        const QByteArray block=QByteArray("\x1b[38;2;20;100;200mcolored log 界é\x1b[0m\r\n").repeated(1024);
        QList<qint64> latencies;
        timer.restart();
        for(int i=0;i<128;++i) {
            QElapsedTimer chunk; chunk.start();
            QVERIFY(terminal.feed(block));
            latencies.append(chunk.nsecsElapsed());
            if(i%16==0)QVERIFY(terminal.resize(100+i%40,24+i%20));
        }
        const auto feed=timer.nsecsElapsed();
        std::sort(latencies.begin(),latencies.end());
        timer.restart();
        auto reader=terminal.createRecentHistoryReader(256);
        QVERIFY(reader);
        QByteArray text;
        for(int i=0;i<32;++i) {
            const auto chunk=reader->read();QVERIFY(chunk.has_value());
            text+=chunk->bytes;
            if(chunk->finished)break;
            QVERIFY(text.size()<128*1024);
        }
        QVERIFY(text.contains("colored log"));
        qInfo("terminal qualification: startup %.3f ms; feed %.2f MiB/s; chunk p95 %.3f ms; recent history %.3f ms",
              startup/1e6,double(block.size())*128/(1024*1024)/(feed/1e9),latencies.at(121)/1e6,timer.nsecsElapsed()/1e6);
        // Generous hang/complexity fence, not a hardware-specific performance claim.
        QVERIFY(feed<20'000'000'000LL);
        QVERIFY(terminal.feed("\x1b[?1049hfull screen\x1b[?1049l\r\nfinal marker"));
        QVERIFY(terminal.historyText().contains(QStringLiteral("final marker")));
    }
};
QTEST_GUILESS_MAIN(PerformanceQualificationTest)
#include "performancequalificationtest.moc"
