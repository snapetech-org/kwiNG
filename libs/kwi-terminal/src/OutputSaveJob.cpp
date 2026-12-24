// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "OutputSaveJob.h"

#include <HistoryReader.h>
#include <KLocalizedString>
#include <QByteArray>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QSaveFile>
#include <QThread>
#include <Terminal.h>
#include <utility>

namespace Kwi
{
class OutputWriter final : public QObject
{
    Q_OBJECT

public:
    explicit OutputWriter(const QString &path, OutputSaveJob::Format format, bool selection, QObject *parent = nullptr)
        : QObject{parent}
        , m_file{path, this}
        , m_format{format}
        , m_selection{selection}
    {
        m_file.setDirectWriteFallback(false);
    }

    void open()
    {
        if (QThread::currentThread()->isInterruptionRequested()) {
            return;
        }

        const QFileInfo info(m_file.fileName());
        if (info.isSymLink() || (info.exists() && !info.isFile())) {
            fail(i18n("Choose a regular file, not a symbolic link or device."));
            return;
        }
        if (!m_file.open(QIODevice::WriteOnly) || !m_file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
            fail(m_file.errorString());
            return;
        }

        if (m_format == OutputSaveJob::Format::JsonLines) {
            const QJsonObject header{{QStringLiteral("format"), QStringLiteral("kwing-terminal-output")},
                {QStringLiteral("version"), 1}, {QStringLiteral("scope"), m_selection ? QStringLiteral("selection") : QStringLiteral("retained-history")},
                {QStringLiteral("exportedAtUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
                {QStringLiteral("encoding"), QStringLiteral("UTF-8")}, {QStringLiteral("timestampMeaning"), QStringLiteral("export-time-only")}};
            if (!writeBytes(QJsonDocument(header).toJson(QJsonDocument::Compact) + '\n')) return;
        }
        Q_EMIT ready();
    }

    void write(const QByteArray &bytes, bool last)
    {
        if (QThread::currentThread()->isInterruptionRequested()) {
            return;
        }

        if (m_format == OutputSaveJob::Format::Text) {
            if (!writeBytes(bytes)) return;
        } else {
            // Native history chunks are byte-bounded and can split a UTF-8
            // code point. Carry at most three trailing bytes into the next
            // record rather than introducing replacement characters.
            QByteArray text = std::move(m_tail);
            text += bytes;
            m_tail.clear();
            if (!last && !text.isEmpty()) {
                qsizetype start = text.size() - 1;
                while (start > 0 && (static_cast<unsigned char>(text.at(start)) & 0xc0) == 0x80 && text.size() - start < 4) --start;
                const auto lead = static_cast<unsigned char>(text.at(start));
                const int width = (lead & 0xe0) == 0xc0 ? 2 : (lead & 0xf0) == 0xe0 ? 3 : (lead & 0xf8) == 0xf0 ? 4 : 1;
                if (text.size() - start < width) {
                    m_tail = text.mid(start);
                    text.truncate(start);
                }
            }
            const QString decoded = QString::fromUtf8(text);
            if (decoded.toUtf8() != text) {
                fail(i18n("The terminal output was not valid UTF-8."));
                return;
            }
            if (!decoded.isEmpty()) {
                const QJsonObject record{{QStringLiteral("sequence"), m_sequence++}, {QStringLiteral("text"), decoded}};
                if (!writeBytes(QJsonDocument(record).toJson(QJsonDocument::Compact) + '\n')) return;
            }
        }

        if (QThread::currentThread()->isInterruptionRequested()) {
            return;
        }

        if (last) {
            Q_EMIT finished(m_file.commit() ? QString{} : m_file.errorString());
        } else {
            Q_EMIT ready();
        }
    }

    void fail(const QString &error)
    {
        m_file.cancelWriting();

        Q_EMIT finished(error);
    }

Q_SIGNALS:
    void ready();
    void finished(const QString &error);

private:
    bool writeBytes(const QByteArray &bytes)
    {
        if (m_file.write(bytes) == bytes.size()) return true;
        fail(m_file.errorString());
        return false;
    }
    QSaveFile m_file;
    OutputSaveJob::Format m_format;
    bool m_selection;
    QByteArray m_tail;
    qint64 m_sequence{};
};

OutputSaveJob::OutputSaveJob(GhosttyQt::Terminal *terminal, const QString &path, QObject *parent)
    : OutputSaveJob(terminal, path, Format::Text, parent)
{
}

OutputSaveJob::OutputSaveJob(GhosttyQt::Terminal *terminal, const QString &path, Format format, QObject *parent)
    : KJob{parent}
    , m_reader{terminal ? terminal->createHistoryReader() : nullptr}
    , m_path{path}
    , m_format{format}
{
    setCapabilities(Killable);
}

OutputSaveJob::OutputSaveJob(const QByteArray &selection, const QString &path, Format format, QObject *parent)
    : KJob{parent}
    , m_path{path}
    , m_format{format}
    , m_selection{selection}
    , m_selectionOnly{true}
{
    setCapabilities(Killable);
}

OutputSaveJob::~OutputSaveJob()
{
    OutputSaveJob::doKill();
}

bool OutputSaveJob::doKill()
{
    if (m_thread) {
        m_thread->requestInterruption();
        m_thread->quit();
    }

    return true;
}

void OutputSaveJob::start()
{
    if ((!m_selectionOnly && !m_reader) || (m_selectionOnly && (m_selection.isEmpty() || m_selection.size() > 8 * 1024 * 1024))) {
        setError(UserDefinedError);
        setErrorText(i18n("Could not read terminal output."));
        emitResult();
        return;
    }

    auto *thread = new QThread;
    m_thread = thread;
    auto *writer = new OutputWriter{m_path, m_format, m_selectionOnly};
    writer->moveToThread(thread);
    connect(thread, &QThread::started, writer, &OutputWriter::open);
    connect(thread, &QThread::finished, writer, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    connect(writer, &OutputWriter::finished, thread, &QThread::quit, Qt::DirectConnection);

    // Wait for each write before reading another chunk to bound queued data.
    connect(writer, &OutputWriter::ready, this, [this, writer] {
        if (isFinished()) {
            return;
        }

        if (m_selectionOnly) {
            QMetaObject::invokeMethod(writer, [writer, bytes = std::move(m_selection)] { writer->write(bytes, true); }, Qt::QueuedConnection);
            return;
        }
        const auto chunk = m_reader->read();

        if (!chunk) {
            QString error;

            switch (chunk.error()) {
            case GhosttyQt::HistoryReader::Error::TerminalUnavailable:
                error = i18n("This terminal is no longer available.");
                break;
            case GhosttyQt::HistoryReader::Error::HistoryChanged:
                error = i18n("The terminal history changed while saving output.");
                break;
            case GhosttyQt::HistoryReader::Error::FormattingFailed:
                error = i18n("Could not read terminal output.");
                break;
            }

            QMetaObject::invokeMethod(
                writer,
                [writer, error] {
                    writer->fail(error);
                },
                Qt::QueuedConnection);
            return;
        }

        QMetaObject::invokeMethod(
            writer,
            [writer, chunk = *chunk] {
                writer->write(chunk.bytes, chunk.finished);
            },
            Qt::QueuedConnection);
        setProcessedAmount(Bytes, processedAmount(Bytes) + chunk->bytes.size());
    });

    connect(writer, &OutputWriter::finished, this, [this](const QString &error) {
        if (isFinished()) {
            return;
        }

        if (!error.isEmpty()) {
            setError(UserDefinedError);
            setErrorText(error);
        }

        emitResult();
    });

    thread->start();
}
}

#include "OutputSaveJob.moc"
