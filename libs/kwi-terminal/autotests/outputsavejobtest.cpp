// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "OutputSaveJob.h"

#include <Terminal.h>

#include <KJob>
#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QSignalSpy>
#include <QString>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTest>

namespace
{
QByteArray readFile(const QString &path)
{
    QFile file{path};

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
}

class OutputSaveJobTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void savesOutput_data();
    void savesOutput();
    void structuredHistoryAndSelection();
    void preservesDestinationOnFailure();
    void cancellation();
    void ioErrors();
};

void OutputSaveJobTest::savesOutput_data()
{
    QTest::addColumn<QByteArray>("input");
    QTest::addColumn<QByteArray>("expected");
    QTest::newRow("empty") << QByteArray{} << QByteArray{};
    QTest::newRow("unicode-and-color") << QStringLiteral("\x1b[31m界🙂한글é\x1b[0m\r\nlast").toUtf8() << QStringLiteral("界🙂한글é\nlast").toUtf8();
    QTest::newRow("wrapped") << QByteArray(200, 'x') << QByteArray(200, 'x');
    QTest::newRow("large") << (QByteArrayLiteral("retained output\r\n").repeated(50000) + "last")
                           << (QByteArrayLiteral("retained output\n").repeated(50000) + "last");
}

// Successful output export replaces existing file contents with the complete retained text.
void OutputSaveJobTest::savesOutput()
{
    QFETCH(QByteArray, input);
    QFETCH(QByteArray, expected);
    GhosttyQt::Terminal terminal{80, 24, GhosttyQt::Terminal::UnlimitedScrollback};
    QVERIFY(terminal.feed(input));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("output.txt"));
    QFile existing{path};
    QVERIFY(existing.open(QIODevice::WriteOnly));
    QCOMPARE(existing.write("previous contents"), 17);
    existing.close();

    Kwi::OutputSaveJob job{&terminal, path};
    job.setAutoDelete(false);
    QSignalSpy result{&job, &KJob::result};
    job.start();
    QCOMPARE(readFile(path), QByteArrayLiteral("previous contents"));
    QVERIFY(result.size() == 1 || result.wait());
    QCOMPARE(result.size(), 1);
    QCOMPARE(job.error(), 0);
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), expected);
}

void OutputSaveJobTest::structuredHistoryAndSelection()
{
    GhosttyQt::Terminal terminal{500, 24, GhosttyQt::Terminal::UnlimitedScrollback};
    const QByteArray line = QStringLiteral("🙂界é\"\\").toUtf8().repeated(125) + "\r\n";
    const QByteArray input = line.repeated(400) + "last";
    QVERIFY(terminal.feed(input));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto textPath=dir.filePath(QStringLiteral("plain.txt"));
    const auto jsonPath=dir.filePath(QStringLiteral("structured.jsonl"));
    const auto selectionPath=dir.filePath(QStringLiteral("selection.jsonl"));
    Kwi::OutputSaveJob plain{&terminal,textPath};
    plain.setAutoDelete(false);
    QSignalSpy p{&plain,&KJob::result};
    plain.start();
    QTRY_VERIFY(!p.isEmpty());
    QCOMPARE(plain.error(),0);
    Kwi::OutputSaveJob structured{&terminal,jsonPath,Kwi::OutputSaveJob::Format::JsonLines};
    structured.setAutoDelete(false);
    QSignalSpy j{&structured,&KJob::result};
    structured.start();
    QTRY_VERIFY(!j.isEmpty());
    QCOMPARE(structured.error(),0);
    const auto validate = [](const QByteArray &content, const QString &scope, const QByteArray &expected) {
        auto lines=content.split('\n');
        QVERIFY(lines.size()>=3);
        QVERIFY(lines.takeLast().isEmpty());
        const auto header=QJsonDocument::fromJson(lines.takeFirst()).object();
        QCOMPARE(header.value(QStringLiteral("format")).toString(),QStringLiteral("kwing-terminal-output"));
        QCOMPARE(header.value(QStringLiteral("version")).toInt(),1);
        QCOMPARE(header.value(QStringLiteral("scope")).toString(),scope);
        QCOMPARE(header.value(QStringLiteral("timestampMeaning")).toString(),QStringLiteral("export-time-only"));
        QVERIFY(QDateTime::fromString(header.value(QStringLiteral("exportedAtUtc")).toString(),Qt::ISODateWithMs).isValid());
        QByteArray restored;
        int number=0;
        for (const auto &row:lines) {
            const auto record=QJsonDocument::fromJson(row).object();
            QCOMPARE(record.value(QStringLiteral("sequence")).toInt(-1),number++);
            QVERIFY(record.value(QStringLiteral("text")).isString());
            restored+=record.value(QStringLiteral("text")).toString().toUtf8();
        }
        QCOMPARE(restored,expected);
    };
    const auto plainBytes=readFile(textPath);
    QVERIFY(plainBytes.size()>64*1024);
    validate(readFile(jsonPath),QStringLiteral("retained-history"),plainBytes);
    const auto selected=QStringLiteral("selected \"quote\"\n🙂").toUtf8();
    Kwi::OutputSaveJob selection{selected,selectionPath,Kwi::OutputSaveJob::Format::JsonLines};
    selection.setAutoDelete(false);
    QSignalSpy sel{&selection,&KJob::result};
    selection.start();
    QTRY_VERIFY(!sel.isEmpty());
    QCOMPARE(selection.error(),0);
    validate(readFile(selectionPath),QStringLiteral("selection"),selected);
}

// Invalidating the history snapshot makes the save fail and preserves the existing file.
void OutputSaveJobTest::preservesDestinationOnFailure()
{
    GhosttyQt::Terminal terminal;
    QVERIFY(terminal.feed("output"));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("output.txt"));
    QFile existing{path};
    QVERIFY(existing.open(QIODevice::WriteOnly));
    QCOMPARE(existing.write("previous contents"), 17);
    existing.close();
    Kwi::OutputSaveJob job{&terminal, path};
    job.setAutoDelete(false);
    terminal.reset();
    QSignalSpy result{&job, &KJob::result};
    job.start();
    QTRY_COMPARE(result.size(), 1);
    QVERIFY(job.error() != 0);
    QVERIFY(!job.errorString().isEmpty());
    QCOMPARE(readFile(path), QByteArrayLiteral("previous contents"));
}

// Cancelling an output save destroys the job and leaves the existing file unchanged.
void OutputSaveJobTest::cancellation()
{
    GhosttyQt::Terminal terminal;
    QVERIFY(terminal.feed("output"));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("output.txt"));
    QFile existing{path};
    QVERIFY(existing.open(QIODevice::WriteOnly));
    QCOMPARE(existing.write("previous contents"), 17);
    existing.close();
    auto *job = new Kwi::OutputSaveJob{&terminal, path};
    QSignalSpy result{job, &KJob::result};
    QSignalSpy destroyed{job, &QObject::destroyed};
    job->start();
    QVERIFY(job->kill());
    QTRY_COMPARE(destroyed.size(), 1);
    QCOMPARE(result.size(), 0);
    QCOMPARE(readFile(path), QByteArrayLiteral("previous contents"));
}

// Output saves report an error when the destination is a directory.
void OutputSaveJobTest::ioErrors()
{
    GhosttyQt::Terminal terminal;
    QVERIFY(terminal.feed("output"));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Kwi::OutputSaveJob job{&terminal, directory.path()};
    job.setAutoDelete(false);
    QSignalSpy result{&job, &KJob::result};
    job.start();
    QVERIFY(result.size() == 1 || result.wait());
    QCOMPARE(result.size(), 1);
    QVERIFY(job.error() != 0);
    QVERIFY(!job.errorString().isEmpty());
}

QTEST_GUILESS_MAIN(OutputSaveJobTest)
#include "outputsavejobtest.moc"
