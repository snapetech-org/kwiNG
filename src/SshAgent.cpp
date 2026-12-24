// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "SshAgent.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringDecoder>

namespace Kwi
{
namespace { constexpr qsizetype MaxOutput = 65536; }
SshAgent::SshAgent(QObject *parent) : QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(3000);
    m_process.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        m_aborted = true;
        m_message = i18n("Agent query timed out.");
        m_process.kill();
        Q_EMIT changed();
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
        const auto chunk = m_process.readAllStandardOutput();
        if (chunk.size() > MaxOutput - m_bytes.size()) {
            m_aborted = true;
            m_message = i18n("Agent identity list exceeded its limit.");
            m_bytes.clear();
            m_process.kill();
        } else if (!m_aborted) m_bytes += chunk;
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_timeout.stop();
            m_message = i18n("Could not start ssh-add.");
            Q_EMIT changed();
        }
    });
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_timeout.stop();
        const auto tail = m_process.readAllStandardOutput();
        if (!m_aborted && tail.size() <= MaxOutput - m_bytes.size()) m_bytes += tail;
        else if (!m_aborted) { m_aborted = true; m_message = i18n("Agent identity list exceeded its limit."); }
        if (!m_aborted) {
            if (status == QProcess::NormalExit && code == 0) {
                m_identities = parse(m_bytes);
                m_message = i18n("%1 supported public fingerprint(s).", m_identities.size());
            } else if (status == QProcess::NormalExit && code == 1) m_message = i18n("No accessible identities; the agent may be empty or locked.");
            else m_message = i18n("No reachable SSH agent. Start or unlock your desktop/session agent first.");
        }
        m_bytes.clear();
        Q_EMIT changed();
    });
}
SshAgent::~SshAgent()
{
    m_process.disconnect(this);
    m_timeout.stop();
    if (busy()) { m_process.kill(); m_process.waitForFinished(500); }
}
bool SshAgent::available() const { return !QStandardPaths::findExecutable(QStringLiteral("ssh-add")).isEmpty(); }
void SshAgent::refresh()
{
    if (busy()) return;
    m_identities.clear(); m_bytes.clear(); m_aborted = false;
    const auto program = QStandardPaths::findExecutable(QStringLiteral("ssh-add"));
    if (program.isEmpty()) { m_message = i18n("ssh-add is not installed."); Q_EMIT changed(); return; }
    m_message = i18n("Querying the current SSH agent…");
    m_process.start(program, {QStringLiteral("-l"), QStringLiteral("-E"), QStringLiteral("sha256")}, QIODevice::ReadOnly);
    m_timeout.start();
    Q_EMIT changed();
}
void SshAgent::cancel()
{
    m_timeout.stop();
    m_aborted = true;
    m_identities.clear(); m_bytes.clear(); m_message.clear();
    if (busy()) m_process.kill();
    Q_EMIT changed();
}
QVariantList SshAgent::parse(const QByteArray &bytes)
{
    QVariantList rows;
    if (bytes.size() > MaxOutput) return rows;
    QStringDecoder decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    const QString decoded = decoder(bytes);
    if (decoder.hasError()) return rows;
    static const QRegularExpression pattern(QStringLiteral("\\A([0-9]{1,6}) (SHA256:[A-Za-z0-9+/=]{16,100}) (.*) \\(([A-Za-z0-9_@.+-]{1,40})\\)\\z"));
    for (const auto &line : decoded.split(QLatin1Char('\n'))) {
        if (line.size() > 512 || !WorkflowStore::validText(line)) continue;
        const auto match = pattern.match(line);
        if (!match.hasMatch()) continue;
        rows.append(QVariantMap{{QStringLiteral("bits"), match.captured(1)}, {QStringLiteral("fingerprint"), match.captured(2)},
            {QStringLiteral("comment"), match.captured(3)}, {QStringLiteral("type"), match.captured(4)}});
        if (rows.size() == 128) break;
    }
    return rows;
}
QStringList SshAgent::command(const QString &mode, const QUrl &file, int lifetime, bool confirmEach, bool confirmed)
{
    if (!confirmed) return {};
    QStringList args{QStringLiteral("ssh-add")};
    if (mode == QLatin1String("lock")) return {QStringLiteral("ssh-add"), QStringLiteral("-x")};
    if (mode == QLatin1String("unlock")) return {QStringLiteral("ssh-add"), QStringLiteral("-X")};
    if (mode != QLatin1String("add") && mode != QLatin1String("remove")) return {};
    const QFileInfo path(file.toLocalFile());
    if (!file.isLocalFile() || !file.host().isEmpty() || !path.isAbsolute() || !path.isFile() || path.isSymLink()
        || !path.isReadable() || path.canonicalFilePath().isEmpty() || !WorkflowStore::validText(path.absoluteFilePath())
        || path.absoluteFilePath().size() > 4096) return {};
    if (mode == QLatin1String("remove")) args.append(QStringLiteral("-d"));
    else {
        if (lifetime < 0 || lifetime > 86400) return {};
        if (lifetime > 0) args.append({QStringLiteral("-t"), QString::number(lifetime)});
        if (confirmEach) args.append(QStringLiteral("-c"));
    }
    args.append(path.canonicalFilePath());
    return args;
}
}
