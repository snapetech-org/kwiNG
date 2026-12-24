// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "LocalSystem.h"

#include <KLocalizedString>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMap>
#include <limits>
#include <QStorageInfo>
#include <QSysInfo>
#include <QThread>
#include <QVariantList>
#include <algorithm>
#ifdef Q_OS_LINUX
#include <unistd.h>
#elif defined(Q_OS_WIN)
#define NOMINMAX
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <mach/mach.h>
#include <sys/sysctl.h>
#include <cstdlib>
#endif

namespace Kwi::LocalSystem
{
namespace
{
QByteArray readBounded(const QString &path, qsizetype limit)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto data = file.read(limit + 1);
    return file.error() == QFileDevice::NoError && data.size() <= limit ? data : QByteArray{};
}

QMap<QByteArray, QByteArray> fields(const QByteArray &bytes)
{
    QMap<QByteArray, QByteArray> result;
    for (const auto &line : bytes.split('\n')) {
        const auto colon = line.indexOf(':');
        if (colon > 0) result.insert(line.left(colon), line.mid(colon + 1).trimmed());
    }
    return result;
}

qint64 kib(const QByteArray &value)
{
    bool ok = false;
    const auto number = value.simplified().split(' ').value(0).toLongLong(&ok);
    return ok && number >= 0 && number <= (std::numeric_limits<qint64>::max() / 1024) ? number * 1024 : -1;
}

QString amount(qint64 bytes)
{
    return bytes >= 0 ? QLocale().formattedDataSize(bytes) : i18n("Unavailable");
}

QString displayName(const QByteArray &value)
{
    QString text = QString::fromUtf8(value.left(256));
    for (auto &c : text) {
        const auto u = c.unicode();
        if (c.category() == QChar::Other_Control || (u >= 0x202a && u <= 0x202e) || (u >= 0x2066 && u <= 0x2069)) c = QLatin1Char(' ');
    }
    return text;
}
}

QVariantMap snapshot(const QString &directory, qint64 panePid, qint64 foregroundPid)
{
    const QStorageInfo volume(directory);
    const bool diskValid = volume.isValid() && volume.isReady() && volume.bytesTotal() > 0 && volume.bytesAvailable() >= 0;
    const qint64 diskAvailable = diskValid ? volume.bytesAvailable() : -1;
    const qint64 diskTotal = diskValid ? volume.bytesTotal() : -1;
    qint64 memTotal = -1;
    qint64 memAvailable = -1;
    QString load;
    QVariantList processes;
    bool truncated = false;
    bool processAvailable = false;
#ifdef Q_OS_LINUX
    const auto memory = fields(readBounded(QStringLiteral("/proc/meminfo"), 32768));
    memTotal = kib(memory.value("MemTotal"));
    memAvailable = kib(memory.value("MemAvailable"));
    const auto loads = readBounded(QStringLiteral("/proc/loadavg"), 256).simplified().split(' ');
    if (loads.size() >= 3) {
        const QByteArray averages = loads.at(0) + " / " + loads.at(1) + " / " + loads.at(2);
        load = QString::fromLatin1(averages);
    }
    const QFileInfo proc(QStringLiteral("/proc"));
    processAvailable = proc.isDir() && proc.isReadable();
    if (processAvailable) {
        const auto uid = ::geteuid();
        QDirIterator it(QStringLiteral("/proc"), QDir::Dirs | QDir::NoDotAndDotDot);
        // Explicit snapshot, not a background process monitor.
        constexpr qsizetype maxProcesses = 512;
        constexpr qsizetype maxScanned = 8192;
        qsizetype scanned = 0;
        while (it.hasNext() && processes.size() < maxProcesses && scanned++ < maxScanned) {
            it.next();
            const auto info = it.fileInfo();
            bool ok = false;
            const qint64 pid = info.fileName().toLongLong(&ok);
            if (!ok || pid <= 0 || info.ownerId() != uid || info.isSymLink()) continue;
            const auto status = fields(readBounded(info.absoluteFilePath() + QStringLiteral("/status"), 65536));
            const auto ids = status.value("Uid").simplified().split(' ');
            bool uidOk = false;
            const auto realUid = ids.value(0).toULongLong(&uidOk);
            if (!uidOk || realUid != uid || status.value("Name").isEmpty()) continue;
            const auto rss = kib(status.value("VmRSS"));
            processes.append(QVariantMap{{QStringLiteral("pid"), pid}, {QStringLiteral("parent"), status.value("PPid").toLongLong()},
                {QStringLiteral("name"), displayName(status.value("Name"))}, {QStringLiteral("state"), displayName(status.value("State"))},
                {QStringLiteral("rss"), rss}, {QStringLiteral("memory"), amount(rss)},
                {QStringLiteral("pane"), pid == panePid}, {QStringLiteral("foreground"), pid == foregroundPid}});
        }
        truncated = it.hasNext();
        std::ranges::sort(processes, [](const QVariant &left, const QVariant &right) {
            const auto a = left.toMap();
            const auto b = right.toMap();
            const bool selectedA = a.value(QStringLiteral("pane")).toBool() || a.value(QStringLiteral("foreground")).toBool();
            const bool selectedB = b.value(QStringLiteral("pane")).toBool() || b.value(QStringLiteral("foreground")).toBool();
            if (selectedA != selectedB) return selectedA;
            return a.value(QStringLiteral("rss")).toLongLong() > b.value(QStringLiteral("rss")).toLongLong();
        });
    }
#elif defined(Q_OS_WIN)
    Q_UNUSED(panePid); Q_UNUSED(foregroundPid);
    MEMORYSTATUSEX memory{};
    memory.dwLength=sizeof(memory);
    if(GlobalMemoryStatusEx(&memory)) {
        memTotal=static_cast<qint64>(memory.ullTotalPhys);
        memAvailable=static_cast<qint64>(memory.ullAvailPhys);
    }
#elif defined(Q_OS_MACOS)
    Q_UNUSED(panePid); Q_UNUSED(foregroundPid);
    uint64_t total{};size_t length=sizeof(total);
    if(sysctlbyname("hw.memsize",&total,&length,nullptr,0)==0)memTotal=static_cast<qint64>(total);
    const auto host=mach_host_self();
    vm_statistics64_data_t vm{};mach_msg_type_number_t count=HOST_VM_INFO64_COUNT;
    vm_size_t page{};
    if(host_page_size(host,&page)==KERN_SUCCESS && host_statistics64(host,HOST_VM_INFO64,reinterpret_cast<host_info64_t>(&vm),&count)==KERN_SUCCESS)
        memAvailable=static_cast<qint64>(page)*static_cast<qint64>(vm.free_count+vm.inactive_count);
    mach_port_deallocate(mach_task_self(),host);
    double averages[3]{};
    if(getloadavg(averages,3)==3)load=QStringLiteral("%1 / %2 / %3").arg(averages[0],0,'f',2).arg(averages[1],0,'f',2).arg(averages[2],0,'f',2);
#else
    Q_UNUSED(panePid);
    Q_UNUSED(foregroundPid);
#endif
    const bool memoryValid = memTotal > 0 && memAvailable >= 0 && memAvailable <= memTotal;
    const QString os = QSysInfo::prettyProductName();
    const QString kernel = QSysInfo::kernelType() + QLatin1Char(' ') + QSysInfo::kernelVersion();
    const QString architecture = QSysInfo::currentCpuArchitecture();
    const QString memoryLabel = memoryValid ? i18n("%1 available of %2", amount(memAvailable), amount(memTotal)) : i18n("Unavailable");
    const QString diskLabel = diskValid ? i18n("%1 available of %2", amount(diskAvailable), amount(diskTotal)) : i18n("Unavailable");
    const int threads = QThread::idealThreadCount();
    const auto summary = i18n("Operating system: %1\nKernel: %2\nArchitecture: %3\nLogical CPUs: %4\nMemory: %5\nCurrent volume: %6\nLoad averages: %7",
        os, kernel, architecture, threads, memoryLabel, diskLabel, load.isEmpty() ? i18n("Unavailable") : load);
    return {{QStringLiteral("time"), QDateTime::currentDateTime().toString(Qt::ISODate)}, {QStringLiteral("os"), os},
            {QStringLiteral("kernel"), kernel}, {QStringLiteral("architecture"), architecture},
            {QStringLiteral("threads"), threads}, {QStringLiteral("memoryValid"), memoryValid},
            {QStringLiteral("memoryLabel"), memoryLabel},
            {QStringLiteral("memoryUsed"), memoryValid ? 1.0 - double(memAvailable) / double(memTotal) : 0.0},
            {QStringLiteral("diskValid"), diskValid}, {QStringLiteral("diskLabel"), diskLabel},
            {QStringLiteral("diskUsed"), diskValid ? 1.0 - double(qMin(diskAvailable, diskTotal)) / double(diskTotal) : 0.0},
            {QStringLiteral("load"), load}, {QStringLiteral("processAvailable"), processAvailable},
            {QStringLiteral("truncated"), truncated}, {QStringLiteral("processes"), processes}, {QStringLiteral("summary"), summary}};
}
}
