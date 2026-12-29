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
#include <QList>
#include <QMetaObject>
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <Terminal.h>
#include <utility>

namespace Kwi
{
namespace
{
class StreamingRedactor final
{
public:
    explicit StreamingRedactor(const QStringList &terms)
    {
        for (const auto &term : terms) {
            const auto bytes = term.toUtf8();
            m_holdBytes = qMax(m_holdBytes, qsizetype(bytes.size() - 1));
            m_terms.append(bytes);
        }
    }

    QByteArray process(const QByteArray &bytes, bool last)
    {
        if (m_terms.isEmpty()) return bytes;
        m_pending += bytes;
        const qsizetype stableEnd = last ? m_pending.size() : qMax(qsizetype(0), m_pending.size() - m_holdBytes);
        QByteArray output;
        qsizetype cursor = 0;
        while (cursor < stableEnd) {
            qsizetype bestPosition = -1;
            qsizetype bestLength = 0;
            for (const auto &term : m_terms) {
                const auto position = m_pending.indexOf(term, cursor);
                if (position >= 0 && position < stableEnd
                    && (bestPosition < 0 || position < bestPosition || (position == bestPosition && term.size() > bestLength))) {
                    bestPosition = position;
                    bestLength = term.size();
                }
            }
            if (bestPosition < 0) {
                output += m_pending.mid(cursor, stableEnd - cursor);
                cursor = stableEnd;
                break;
            }
            output += m_pending.mid(cursor, bestPosition - cursor);
            output += QByteArrayLiteral("[REDACTED]");
            cursor = bestPosition + bestLength;
            ++m_replacements;
        }

        m_pending.remove(0, qMax(stableEnd, cursor));
        return output;
    }

    int replacements() const { return m_replacements; }

private:
    QList<QByteArray> m_terms;
    QByteArray m_pending;
    qsizetype m_holdBytes{};
    int m_replacements{};
};
}

class OutputWriter final : public QObject
{
    Q_OBJECT

public:
    explicit OutputWriter(const QString &path, OutputSaveJob::Format format, bool selection, const QStringList &redactions, QObject *parent = nullptr)
        : QObject{parent}
        , m_file{path, this}
        , m_format{format}
        , m_selection{selection}
        , m_redacted{!redactions.isEmpty()}
        , m_redactor{redactions}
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
            QJsonObject header{{QStringLiteral("format"), QStringLiteral("kwing-terminal-output")},
                {QStringLiteral("version"), m_redacted ? 2 : 1},
                {QStringLiteral("scope"), m_selection ? QStringLiteral("selection") : QStringLiteral("retained-history")},
                {QStringLiteral("exportedAtUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
                {QStringLiteral("encoding"), QStringLiteral("UTF-8")}, {QStringLiteral("timestampMeaning"), QStringLiteral("export-time-only")}};
            if (m_redacted) {
                header.insert(QStringLiteral("redacted"), true);
                header.insert(QStringLiteral("redactionMethod"), QStringLiteral("literal-case-sensitive"));
            }
            if (!writeBytes(QJsonDocument(header).toJson(QJsonDocument::Compact) + '\n')) return;
        }
        Q_EMIT ready();
    }

    void write(const QByteArray &bytes, bool last)
    {
        if (QThread::currentThread()->isInterruptionRequested()) {
            return;
        }

        const QByteArray filtered = m_redactor.process(bytes, last);
        if (m_format == OutputSaveJob::Format::Text) {
            if (!writeBytes(filtered)) return;
        } else {
            // Native history chunks are byte-bounded and can split a UTF-8
            // code point. Carry at most three trailing bytes into the next
            // record rather than introducing replacement characters.
            QByteArray text = std::move(m_tail);
            text += filtered;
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
    bool m_redacted;
    StreamingRedactor m_redactor;
    QByteArray m_tail;
    qint64 m_sequence{};
};

OutputSaveJob::OutputSaveJob(GhosttyQt::Terminal *terminal, const QString &path, QObject *parent)
    : OutputSaveJob(terminal, path, Format::Text, parent)
{
}

OutputSaveJob::OutputSaveJob(GhosttyQt::Terminal *terminal, const QString &path, Format format, QObject *parent)
    : OutputSaveJob(terminal, path, format, {}, parent)
{
}

OutputSaveJob::OutputSaveJob(GhosttyQt::Terminal *terminal, const QString &path, Format format, const QStringList &redactions, QObject *parent)
    : KJob{parent}
    , m_reader{terminal ? terminal->createHistoryReader() : nullptr}
    , m_path{path}
    , m_format{format}
    , m_redactions{redactions}
{
    setCapabilities(Killable);
}

OutputSaveJob::OutputSaveJob(const QByteArray &selection, const QString &path, Format format, QObject *parent)
    : OutputSaveJob(selection, path, format, {}, parent)
{
}

OutputSaveJob::OutputSaveJob(const QByteArray &selection, const QString &path, Format format, const QStringList &redactions, QObject *parent)
    : KJob{parent}
    , m_path{path}
    , m_format{format}
    , m_redactions{redactions}
    , m_selection{selection}
    , m_selectionOnly{true}
{
    setCapabilities(Killable);
}

bool OutputSaveJob::validRedactionTerms(const QStringList &terms)
{
    if (terms.size() > 16) return false;
    QSet<QString> seen;
    for (const auto &term : terms) {
        const auto encoded = term.toUtf8();
        if (term.isEmpty() || term.size() > 256 || term.trimmed().isEmpty() || encoded.size() > 1024
            || QString::fromUtf8(encoded) != term || seen.contains(term)) return false;
        for (const auto character : term) {
            const auto code = character.unicode();
            if (code < 0x20 || (code >= 0x7f && code <= 0x9f) || code == 0x061c || code == 0x200e || code == 0x200f
                || (code >= 0x202a && code <= 0x202e) || (code >= 0x2066 && code <= 0x2069)) return false;
        }
        seen.insert(term);
    }
    return true;
}

bool OutputSaveJob::redactPreview(const QByteArray &input, const QStringList &terms, QByteArray *output, int *replacements)
{
    if (!output || !validRedactionTerms(terms)) return false;
    StreamingRedactor redactor{terms};
    output->clear();
    constexpr qsizetype previewChunkSize{4096};
    if (input.isEmpty()) {
        *output = redactor.process({}, true);
    } else {
        for (qsizetype offset = 0; offset < input.size(); offset += previewChunkSize) {
            const auto count = qMin(previewChunkSize, input.size() - offset);
            *output += redactor.process(input.mid(offset, count), offset + count == input.size());
        }
    }
    if (replacements) *replacements = redactor.replacements();
    return true;
}

bool OutputSaveJob::previewHistory(GhosttyQt::Terminal *terminal, const QStringList &terms, QByteArray *output, int *replacements, bool *truncated)
{
    if (!terminal || !output || !truncated || terms.isEmpty() || !validRedactionTerms(terms)) return false;
    auto reader = terminal->createHistoryReader();
    if (!reader) return false;
    const auto chunk = reader->read();
    if (!chunk) return false;
    constexpr qsizetype maximumPreviewBytes{8 * 1024};
    *truncated = chunk->bytes.size() > maximumPreviewBytes || !chunk->finished;
    return redactPreview(chunk->bytes.left(maximumPreviewBytes), terms, output, replacements);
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
    if ((!m_selectionOnly && !m_reader) || (m_selectionOnly && (m_selection.isEmpty() || m_selection.size() > 8 * 1024 * 1024))
        || !validRedactionTerms(m_redactions)) {
        setError(UserDefinedError);
        setErrorText(!validRedactionTerms(m_redactions) ? i18n("Redaction terms are invalid.") : i18n("Could not read terminal output."));
        emitResult();
        return;
    }

    auto *thread = new QThread;
    m_thread = thread;
    auto *writer = new OutputWriter{m_path, m_format, m_selectionOnly, m_redactions};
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
