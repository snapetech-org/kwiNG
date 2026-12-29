// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#pragma once

#include "kwiterminal_export.h"

#include <KJob>
#include <QByteArray>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <memory>

class QThread;

namespace GhosttyQt
{
class HistoryReader;
class Terminal;
}

namespace Kwi
{
class KWI_TERMINAL_EXPORT OutputSaveJob final : public KJob
{
    Q_OBJECT

public:
    enum class Format { Text, JsonLines };
    OutputSaveJob(GhosttyQt::Terminal *terminal, const QString &path, QObject *parent = nullptr);
    OutputSaveJob(GhosttyQt::Terminal *terminal, const QString &path, Format format, QObject *parent = nullptr);
    OutputSaveJob(GhosttyQt::Terminal *terminal, const QString &path, Format format, const QStringList &redactions, QObject *parent = nullptr);
    // A reviewed selected-text snapshot; unlike a history reader, its contents
    // remain stable even when the terminal updates during the file write.
    OutputSaveJob(const QByteArray &selection, const QString &path, Format format, QObject *parent = nullptr);
    OutputSaveJob(const QByteArray &selection, const QString &path, Format format, const QStringList &redactions, QObject *parent = nullptr);
    ~OutputSaveJob() override;

    [[nodiscard]] static bool validRedactionTerms(const QStringList &terms);
    static bool redactPreview(const QByteArray &input, const QStringList &terms, QByteArray *output, int *replacements = nullptr);
    static bool previewHistory(GhosttyQt::Terminal *terminal, const QStringList &terms, QByteArray *output, int *replacements, bool *truncated);
    void start() override;

protected:
    bool doKill() override;

private:
    std::unique_ptr<GhosttyQt::HistoryReader> m_reader;
    QString m_path;
    Format m_format{Format::Text};
    QStringList m_redactions;
    QByteArray m_selection;
    bool m_selectionOnly{false};
    QPointer<QThread> m_thread;
};
}
