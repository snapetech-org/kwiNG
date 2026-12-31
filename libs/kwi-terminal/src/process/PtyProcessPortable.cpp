// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "PtyProcess.h"
#include "ProcessLaunch.h"
#include "NativePty.h"
#include <KLocalizedString>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QStandardPaths>
#include <algorithm>
#include <utility>

namespace Kwi
{
namespace {
constexpr qsizetype MaxPending = 4 * 1024 * 1024;
constexpr qsizetype Chunk = 256 * 1024;
std::string utf8(const QString &value) {
    const auto bytes = value.toUtf8();
    return {bytes.constData(), static_cast<std::size_t>(bytes.size())};
}
}
PtyProcess::PtyProcess(QObject *parent) : QObject(parent)
{
    m_portableTimer.setInterval(10);
    connect(&m_portableTimer,&QTimer::timeout,this,&PtyProcess::readOutput);
}
PtyProcess::~PtyProcess() = default;
bool PtyProcess::attach(int,int,int) {
    Q_EMIT errorOccurred(i18n("Attaching an external terminal master is not supported by this native backend."));
    return false;
}
bool PtyProcess::start(const TerminalLaunch &launch,int columns,int rows,int masterFd)
{
    if (masterFd >= 0) return attach(masterFd,columns,rows);
    if (m_portableRunning) return false;
    if (const auto error=launch.validationError(); !error.isEmpty()) { Q_EMIT errorOccurred(error); return false; }
    const auto environment = launch.environment();
    const auto directory = launch.directory.isEmpty() ? QDir::homePath() : launch.directory;
    const auto requested = launch.program.isEmpty() ? systemShell(launch.inheritedEnvironment) : launch.program;
    QString program;
    if (QDir::isAbsolutePath(requested) || requested.contains(QLatin1Char('/')) || requested.contains(QLatin1Char('\\'))) {
        program = QStandardPaths::findExecutable(QDir(directory).absoluteFilePath(requested));
    } else {
        auto paths=environment.value(QStringLiteral("PATH")).split(QDir::listSeparator());
        for (auto &path : paths) path=QDir(directory).absoluteFilePath(path);
        program=QStandardPaths::findExecutable(requested,paths);
    }
    if (program.isEmpty()) { Q_EMIT errorOccurred(i18n("Could not find executable: %1",requested)); return false; }
    Platform::Launch request{utf8(QFileInfo(program).absoluteFilePath()),utf8(directory),{},{}};
    for (const auto &arg:launch.arguments) request.arguments.push_back(utf8(arg));
    for (const auto &name:environment.keys()) request.environment.push_back(utf8(name+QLatin1Char('=')+environment.value(name)));
    auto transport=std::make_unique<Platform::NativePty>();
    std::string message;
    if (!transport->start(request,columns,rows,message)) {
        Q_EMIT errorOccurred(i18n("Could not start the native terminal: %1",QString::fromStdString(message)));
        return false;
    }
    m_portablePid=transport->status().pid;
    m_portable=std::move(transport); m_portableDirectory=directory; m_portableProgram=program;
    m_portableRunning=true; m_closing=false; m_pendingInput.clear(); m_inputOffset=0;
    m_portableTimer.setInterval(10); m_portableTimer.start();
    Q_EMIT started();
    return true;
}
bool PtyProcess::write(const QByteArray &data)
{
    if (!m_portableRunning || m_closing || !m_portable) return false;
    if (data.size()>MaxPending-m_pendingInput.size()+m_inputOffset) {
        Q_EMIT errorOccurred(i18n("The terminal input queue is full. Wait for the running program before pasting more text."));
        return false;
    }
    if (m_inputOffset) { m_pendingInput.remove(0,m_inputOffset); m_inputOffset=0; }
    m_pendingInput+=data;
    flushInput();
    return true;
}
void PtyProcess::flushInput()
{
    if (!m_portable || m_closing || m_pendingInput.size()==m_inputOffset) return;
    const auto accepted=m_portable->write(m_pendingInput.constData()+m_inputOffset,
        static_cast<std::size_t>(std::min(Chunk,m_pendingInput.size()-m_inputOffset)));
    m_inputOffset+=static_cast<qsizetype>(accepted);
    if (m_inputOffset==m_pendingInput.size()) { m_pendingInput.clear(); m_inputOffset=0; }
}
void PtyProcess::readOutput()
{
    if (!m_portable) return;
    flushInput();
    auto data=m_portable->read(Chunk);
    const QPointer<PtyProcess> guard(this);
    if (!data.empty()) {
        Q_EMIT dataReceived(QByteArray(data.data(),static_cast<qsizetype>(data.size())));
        if (!guard || !m_portable) return;
    }
    const auto state=m_portable->status();
    if (state.exited) {
        m_portableTimer.stop(); m_portableRunning=false; m_portablePid=-1;
        m_pendingInput.clear(); m_inputOffset=0;
        m_portable.reset();
        Q_EMIT exited(state.code,state.crashed ? QProcess::CrashExit : QProcess::NormalExit);
    } else {
        // Drain active output promptly, poll less frequently while idle.
        m_portableTimer.setInterval(!data.empty() || !m_pendingInput.isEmpty() ? 5 : 25);
    }
}
void PtyProcess::resize(int columns,int rows,QSize)
{
    if (!m_portable || m_closing) return;
    std::string error;
    if (!m_portable->resize(columns,rows,error)) Q_EMIT errorOccurred(i18n("Could not resize the native terminal: %1",QString::fromStdString(error)));
}
void PtyProcess::close()
{
    if (!m_portable || m_closing) return;
    m_closing=true; m_pendingInput.clear(); m_inputOffset=0;
    m_portable->close();
}
bool PtyProcess::isRunning() const { return m_portableRunning; }
// Do not guess foreground identity on a platform without a trustworthy process
// inspection adapter. The conservative busy state prevents unsafe group input.
bool PtyProcess::isBusy() const { return m_portableRunning; }
QString PtyProcess::workingDirectory() const { return m_portableDirectory; }
qint64 PtyProcess::processId() const { return m_portableRunning ? m_portablePid : -1; }
QString PtyProcess::program() const { return m_portableProgram; }
qint64 PtyProcess::foregroundProcessId() const { return -1; }
bool PtyProcess::safeForPasteHistory(bool) const { return false; }
QString PtyProcess::foregroundHelper() const { return {}; }
QString PtyProcess::foregroundProcessName() const { return {}; }
SshProcessInfo PtyProcess::sshProcessInfo() const { return {}; }
void PtyProcess::refreshProcessInfo(std::function<void()> callback) { if (callback) callback(); }
}
