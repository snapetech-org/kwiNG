// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "RemoteSystem.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QDateTime>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QSet>
#include <cmath>
#include <algorithm>

namespace Kwi
{
namespace
{
constexpr qsizetype MaxResponse = 128 * 1024;
QString script(bool processes)
{
    QString value = QString::fromLatin1(R"SH(
export LC_ALL=C
[ "$(uname -s)" = Linux ] && [ -r /proc/meminfo ] && [ -r /proc/loadavg ] || exit 3
printf 'KWI-REMOTE/1\n'
printf 'arch\t'; uname -m
printf 'kernel\t'; uname -r
awk '/^MemTotal:/ {t=$2} /^MemAvailable:/ {a=$2} END {printf "memory\t%s\t%s\n",t,a}' /proc/meminfo
awk 'NR==1 {printf "load\t%s\t%s\t%s\n",$1,$2,$3}' /proc/loadavg
awk 'NR==1 {printf "uptime\t%s\n",$1}' /proc/uptime
df -Pk / | awk 'NR==2 {printf "disk\t%s\t%s\t%s\n",$2,$3,$4}'
)SH");
    if (processes) value += QString::fromLatin1(R"SH(
ps -u "$(id -u)" -o pid=,ppid=,rss=,comm= | head -n 128 | awk '{printf "proc\t%s\t%s\t%s\t",$1,$2,$3; for(i=4;i<=NF;i++)printf "%s%s",(i==4?"":" "),$i; printf "\n"}'
)SH");
    value += QStringLiteral("\nprintf 'END\\n'\n");
    // Only fixed, developer-authored commands. No destination or user text
    // enters this shell program; the destination is a separate SSH operand.
    value.replace(QStringLiteral("'"), QStringLiteral("'\\''"));
    return QStringLiteral("sh -c '") + value + QLatin1Char('\'');
}
QVariantMap invalid() { return {{QStringLiteral("valid"), false}}; }
bool scalar(const QString &text, double &number)
{
    bool ok = false;
    number = text.toDouble(&ok);
    return ok && std::isfinite(number) && number >= 0 && number <= 1.0e15;
}
bool integer(const QString &text, qulonglong &number)
{
    if (text.isEmpty() || text.size() > 16 || !std::ranges::all_of(text, [](QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); })) return false;
    bool ok = false;
    number = text.toULongLong(&ok);
    return ok && number <= 1000000000000000ULL;
}
}
RemoteSystem::RemoteSystem(QObject *parent) : QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(20000);
    m_process.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        m_aborted = true;
        m_message = i18n("Remote system request timed out.");
        m_process.kill();
        Q_EMIT changed();
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
        const auto bytes = m_process.readAllStandardOutput();
        if (bytes.size() > MaxResponse - m_bytes.size()) {
            m_aborted = true;
            m_bytes.clear();
            m_message = i18n("Remote response exceeded its size limit.");
            m_process.kill();
        } else if (!m_aborted) m_bytes += bytes;
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_timeout.stop();
            m_message = i18n("Could not start the SSH client.");
            Q_EMIT changed();
        }
    });
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_timeout.stop();
        const auto tail = m_process.readAllStandardOutput();
        if (!m_aborted && tail.size() <= MaxResponse - m_bytes.size()) m_bytes += tail;
        else if (!m_aborted) { m_aborted = true; m_message = i18n("Remote response exceeded its size limit."); }
        if (!m_aborted && code == 0 && status == QProcess::NormalExit) {
            m_snapshot = parse(m_bytes, m_includeProcesses);
            if (m_snapshot.value(QStringLiteral("valid")).toBool()) {
                m_snapshot.insert(QStringLiteral("destination"), m_destination);
                m_snapshot.insert(QStringLiteral("updated"), QDateTime::currentDateTime().toString(Qt::ISODate));
                m_message = i18n("Snapshot received.");
            } else m_message = i18n("The host returned an unsupported or malformed Linux snapshot.");
        } else if (!m_aborted) m_message = i18n("SSH failed or the remote host does not provide the required Linux tools. Verify host keys, authentication, route and shell access in Connections.");
        m_bytes.clear();
        Q_EMIT changed();
    });
}
RemoteSystem::~RemoteSystem()
{
    m_process.disconnect(this);
    m_timeout.stop();
    if (busy()) { m_process.kill(); m_process.waitForFinished(500); }
}
bool RemoteSystem::available() const { return !QStandardPaths::findExecutable(QStringLiteral("ssh")).isEmpty(); }
bool RemoteSystem::query(const QString &destination, bool includeProcesses, const QString &user, int port,
                         const QString &jumpHost, const QStringList &environment, const QString &identityFile,
                         const QString &proxyType, const QString &proxyHost, int proxyPort)
{
    if (busy()) return false;
    const auto binary = QStandardPaths::findExecutable(QStringLiteral("ssh"));
    if (binary.isEmpty() || !WorkflowStore::validSshProfile(destination, user, port, jumpHost)
        || !WorkflowStore::validSshEnvironment(environment)
        || (!proxyType.isEmpty() && !WorkflowStore::sshProxyHelperAvailable())
        || (!identityFile.isEmpty() && WorkflowStore::canonicalSshIdentityFilePath(identityFile).isEmpty())) {
        m_message = i18n("Install OpenSSH and check the SSH destination, saved identity and proxy route.");
        Q_EMIT changed();
        return false;
    }
    m_snapshot.clear();
    m_bytes.clear();
    m_destination = destination;
    m_includeProcesses = includeProcesses;
    m_aborted = false;
    m_message = i18n("Requesting a read-only Linux snapshot…");
    QStringList arguments{QStringLiteral("-T"), QStringLiteral("-n"), QStringLiteral("-S"), QStringLiteral("none"),
        QStringLiteral("-o"), QStringLiteral("ControlMaster=no"), QStringLiteral("-o"), QStringLiteral("ControlPersist=no"),
        QStringLiteral("-o"), QStringLiteral("BatchMode=yes"), QStringLiteral("-o"), QStringLiteral("StrictHostKeyChecking=yes"),
        QStringLiteral("-o"), QStringLiteral("UpdateHostKeys=no"), QStringLiteral("-o"), QStringLiteral("ForkAfterAuthentication=no"),
        QStringLiteral("-o"), QStringLiteral("ClearAllForwardings=yes"), QStringLiteral("-o"), QStringLiteral("ForwardAgent=no"),
        QStringLiteral("-o"), QStringLiteral("ForwardX11=no"), QStringLiteral("-o"), QStringLiteral("Tunnel=no"),
        QStringLiteral("-o"), QStringLiteral("RemoteCommand=none"), QStringLiteral("-o"), QStringLiteral("PermitLocalCommand=no"),
        QStringLiteral("-o"), QStringLiteral("ConnectTimeout=10")};
    const auto profileArguments = WorkflowStore::sshProfileArguments(destination, user, port, jumpHost, environment,
        identityFile, proxyType, proxyHost, proxyPort);
    if (!proxyType.isEmpty() && profileArguments.isEmpty()) {
        m_message = i18n("The selected HTTP or SOCKS5 proxy route is invalid or unavailable.");
        Q_EMIT changed();
        return false;
    }
    arguments.append(profileArguments);
    arguments.append({destination, script(includeProcesses)});
    m_process.start(binary, arguments, QIODevice::ReadOnly);
    m_timeout.start();
    Q_EMIT changed();
    return true;
}
void RemoteSystem::cancel()
{
    m_timeout.stop();
    m_aborted = true;
    m_bytes.clear();
    if (busy()) {
        m_message = i18n("Request cancelled.");
        m_process.kill();
    }
    Q_EMIT changed();
}
void RemoteSystem::clear()
{
    cancel();
    m_destination.clear();
    m_snapshot.clear();
    m_message.clear();
    Q_EMIT changed();
}
QVariantMap RemoteSystem::parse(const QByteArray &bytes, bool includeProcesses)
{
    if (bytes.isEmpty() || bytes.size() > MaxResponse) return invalid();
    QStringDecoder decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    const QString reply = decoder(bytes);
    if (decoder.hasError() || reply.contains(QChar::Null)) return invalid();
    const auto lines = reply.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (lines.size() < 8 || lines.first() != QLatin1String("KWI-REMOTE/1") || lines.last() != QLatin1String("END")) return invalid();
    QSet<QString> seen;
    QVariantMap result;
    QVariantList processRows;
    for (qsizetype index = 1; index < lines.size() - 1; ++index) {
        const auto fields = lines.at(index).split(QLatin1Char('\t'));
        const auto key = fields.value(0);
        if (key != QLatin1String("proc") && seen.contains(key)) return invalid();
        seen.insert(key);
        qulonglong a{}, b{}, c{};
        double x{}, y{}, z{};
        if ((key == QLatin1String("arch") || key == QLatin1String("kernel")) && fields.size() == 2
            && fields.at(1).size() <= 128 && !fields.at(1).isEmpty() && WorkflowStore::validText(fields.at(1))) {
            result.insert(key, fields.at(1));
        } else if (key == QLatin1String("memory") && fields.size() == 3 && integer(fields.at(1), a) && integer(fields.at(2), b) && a > 0 && b <= a) {
            result.insert(QStringLiteral("memoryTotal"), QVariant::fromValue(a));
            result.insert(QStringLiteral("memoryAvailable"), QVariant::fromValue(b));
        } else if (key == QLatin1String("disk") && fields.size() == 4 && integer(fields.at(1), a) && integer(fields.at(2), b) && integer(fields.at(3), c) && a > 0 && b <= a && c <= a) {
            result.insert(QStringLiteral("diskTotal"), QVariant::fromValue(a));
            result.insert(QStringLiteral("diskUsed"), QVariant::fromValue(b));
            result.insert(QStringLiteral("diskAvailable"), QVariant::fromValue(c));
        } else if (key == QLatin1String("load") && fields.size() == 4 && scalar(fields.at(1), x) && scalar(fields.at(2), y) && scalar(fields.at(3), z)) {
            result.insert(QStringLiteral("load"), QVariantList{x,y,z});
        } else if (key == QLatin1String("uptime") && fields.size() == 2 && scalar(fields.at(1), x)) {
            result.insert(QStringLiteral("uptime"), x);
        } else if (key == QLatin1String("proc") && includeProcesses && fields.size() == 5 && processRows.size() < 128
            && integer(fields.at(1), a) && a > 0 && integer(fields.at(2), b) && integer(fields.at(3), c)
            && fields.at(4).size() <= 128 && WorkflowStore::validText(fields.at(4))) {
            processRows.append(QVariantMap{{QStringLiteral("pid"), QVariant::fromValue(a)}, {QStringLiteral("ppid"), QVariant::fromValue(b)},
                {QStringLiteral("rss"), QVariant::fromValue(c)}, {QStringLiteral("name"), fields.at(4)}});
        } else return invalid();
    }
    for (const auto &required : {QStringLiteral("arch"), QStringLiteral("kernel"), QStringLiteral("memory"), QStringLiteral("disk"),
                                 QStringLiteral("load"), QStringLiteral("uptime")}) if (!seen.contains(required)) return invalid();
    result.insert(QStringLiteral("valid"), true);
    result.insert(QStringLiteral("processes"), processRows);
    return result;
}
}
