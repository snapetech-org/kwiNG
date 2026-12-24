// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "RecordingStore.h"
#include "ShareFrame.h"
#include <Frame.h>

#include <KLocalizedString>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QStandardPaths>
#include <QUuid>
#include <ReplayBuffer.h>

namespace Kwi::RecordingStore
{
namespace
{
// All recording writers belong to GUI-thread sessions. Reserve capacity for
// in-flight QSaveFiles as well as finalized recordings.
qint64 reservedBytes{};
int activeWriters{};

QString directory()
{
    const auto root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return root.isEmpty() ? QString{} : QDir(root).filePath(QStringLiteral("recordings"));
}

QString path(const QString &id)
{
    const QUuid uuid(id);
    const auto dir = directory();
    if (dir.isEmpty() || uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != id) {
        return {};
    }
    return QDir(dir).filePath(id + QStringLiteral(".jsonl"));
}

bool validGrid(QSize grid)
{
    return grid.width() >= 2 && grid.width() <= 1000 && grid.height() >= 1 && grid.height() <= 500;
}

QSize parseGrid(const QJsonObject &obj)
{
    return {obj.value(QStringLiteral("columns")).toInt(), obj.value(QStringLiteral("rows")).toInt()};
}

bool rotationInfo(const QJsonObject &header,QString &group,int &segment)
{
    if(!header.contains(QStringLiteral("group"))&&!header.contains(QStringLiteral("segment")))return true;
    group=header.value(QStringLiteral("group")).toString();
    segment=header.value(QStringLiteral("segment")).toInt(-1);
    const QUuid uuid(group);
    return header.value(QStringLiteral("wallClock")).toBool()&&!uuid.isNull()&&
        uuid.toString(QUuid::WithoutBraces)==group&&segment>=1&&segment<=MaxSegments;
}

QFileInfoList files()
{
    const auto dir = directory();
    if (dir.isEmpty() || QFileInfo(dir).isSymLink()) {
        return {};
    }
    return QDir(dir).entryInfoList({QStringLiteral("*.jsonl")}, QDir::Files | QDir::NoSymLinks, QDir::Time);
}

QJsonObject lineObject(QFile &file)
{
    const auto line = file.readLine(128 * 1024);
    if (!line.endsWith('\n')) {
        return {};
    }
    const auto doc = QJsonDocument::fromJson(line);
    return doc.isObject() ? doc.object() : QJsonObject{};
}
}

QVariantList entries()
{
    QVariantList result;
    for (const auto &info : files()) {
        if (result.size() >= 64 || info.size() > MaxFileBytes || path(info.completeBaseName()) != info.absoluteFilePath()) {
            continue;
        }
        QFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const auto header = lineObject(file);
        QString group;int segment=0;
        if (header.value(QStringLiteral("version")).toInt() != 1 || !validGrid(parseGrid(header))||!rotationInfo(header,group,segment)) {
            continue;
        }
        result.append(QVariantMap{{QStringLiteral("id"), info.completeBaseName()},
                                  {QStringLiteral("started"), header.value(QStringLiteral("started")).toString()},
                                  {QStringLiteral("size"), info.size()}, {QStringLiteral("wallClock"), header.value(QStringLiteral("wallClock")).toBool()},
                                  {QStringLiteral("group"),group},{QStringLiteral("segment"),segment}});
    }
    return result;
}

bool remove(const QString &id)
{
    const auto name = path(id);
    return !name.isEmpty() && !QFileInfo(directory()).isSymLink() && !QFileInfo(name).isSymLink() && QFile::remove(name);
}

bool read(const QString &id, Recording &recording)
{
    const auto name = path(id);
    QFile file(name);
    if (name.isEmpty() || QFileInfo(directory()).isSymLink() || QFileInfo(name).isSymLink()
        || !file.open(QIODevice::ReadOnly) || file.size() > MaxFileBytes) {
        return false;
    }
    const auto header = lineObject(file);
    Recording next;
    next.initialGrid = parseGrid(header);
    next.wallClock = header.value(QStringLiteral("wallClock")).toBool();
    if (header.value(QStringLiteral("version")).toInt() != 1 || !validGrid(next.initialGrid)||!rotationInfo(header,next.group,next.segment)) {
        return false;
    }
    while (!file.atEnd()) {
        const auto item = lineObject(file);
        const auto time = item.value(QStringLiteral("t")).toInteger(-1);
        if (time < next.duration || time > MaxDuration || next.events.size() >= MaxEvents) {
            return false;
        }
        Event event;
        event.time = time;
        if (item.value(QStringLiteral("b")).isString()) {
            const auto decoded = QByteArray::fromBase64Encoding(item.value(QStringLiteral("b")).toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
            if (!decoded || decoded.decoded.isEmpty() || decoded.decoded.size() > 65536) {
                return false;
            }
            event.output = decoded.decoded;
            if (next.wallClock) {
                event.receivedUtc=item.value(QStringLiteral("receivedUtc")).toString();
                const auto utc=QDateTime::fromString(event.receivedUtc,Qt::ISODateWithMs);
                if (!utc.isValid() || !event.receivedUtc.endsWith(u'Z'))return false;
            }
        } else {
            event.grid = parseGrid(item);
            event.reset = item.value(QStringLiteral("reset")).toBool();
            if (!validGrid(event.grid)) {
                return false;
            }
        }
        next.events.append(std::move(event));
        next.duration = time;
    }
    recording = std::move(next);
    return true;
}

Writer::Writer() = default;
Writer::~Writer() { (void)finish(); }

bool Writer::start(QSize grid,bool wallClock,int segments)
{
    if(m_file||segments<1||segments>MaxSegments||(!wallClock&&segments!=1))return false;
    m_wallClock=wallClock;m_segments=segments;m_segment=1;m_savedSegments=0;
    m_group=segments>1?QUuid::createUuid().toString(QUuid::WithoutBraces):QString{};
    return startSegment(grid);
}
bool Writer::startSegment(QSize grid)
{
    const auto dir = directory();
    if (m_file || !validGrid(grid) || dir.isEmpty() || QFileInfo(dir).isSymLink() || !QDir().mkpath(dir)) {
        return false;
    }
    const auto existing = files();
    qint64 used = reservedBytes;
    for (const auto &info : existing) {
        used += info.size();
        if (used >= MaxTotalBytes) {
            return false;
        }
    }
    if (existing.size() + activeWriters >= 64 || MaxTotalBytes - used < 4096) {
        return false;
    }
    m_limit = qMin(MaxFileBytes, MaxTotalBytes - used);
    m_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_file = std::make_unique<QSaveFile>(path(m_id));
    if (!m_file->open(QIODevice::WriteOnly) || !m_file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        m_file.reset();
        return false;
    }
    QJsonObject metadata{{QStringLiteral("version"), 1},
                                                  {QStringLiteral("started"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
                                                  {QStringLiteral("wallClock"), m_wallClock},
                                                  {QStringLiteral("columns"), grid.width()},
                                                  {QStringLiteral("rows"), grid.height()}};
    if(!m_group.isEmpty()){
        metadata.insert(QStringLiteral("group"),m_group);metadata.insert(QStringLiteral("segment"),m_segment);
    }
    const QByteArray header=QJsonDocument(metadata).toJson(QJsonDocument::Compact)+'\n';
    m_written = m_file->write(header);
    if (m_written != header.size()) {
        m_file.reset();
        return false;
    }
    m_events = 0;
    m_failed = false;
    m_reserved = true;
    reservedBytes += m_limit;
    ++activeWriters;
    m_clock.start();
    m_grid=grid;
    return true;
}

bool Writer::event(const QVariantMap &fields)
{
    if(!m_file||m_failed)return false;
    const auto encode=[&]() -> QByteArray {
        auto data=fields;
        data.insert(QStringLiteral("t"),m_clock.elapsed());
        return QJsonDocument(QJsonObject::fromVariantMap(data)).toJson(QJsonDocument::Compact)+'\n';
    };
    auto line=encode();
    if(m_clock.elapsed()>MaxDuration||m_events>=MaxEvents||m_written+line.size()>m_limit){
        if(m_segment>=m_segments)return false;
        // Commit only complete events. Retry this event, not the whole PTY
        // packet (which may already have written previous 64 KiB chunks).
        if(!finish())return false;
        ++m_segment;
        if(!startSegment(m_grid))return false;
        line=encode();
        if(m_written+line.size()>m_limit)return false;
    }
    if(m_file->write(line)!=line.size()){
        m_failed=true;return false;
    }
    m_written+=line.size();++m_events;
    return true;
}

bool Writer::append(const QByteArray &bytes)
{
    const auto received=m_wallClock?QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs):QString();
    for (qsizetype offset = 0; offset < bytes.size(); offset += 65536) {
        QVariantMap fields{{QStringLiteral("b"),QString::fromLatin1(bytes.mid(offset,65536).toBase64())}};
        if(m_wallClock)fields.insert(QStringLiteral("receivedUtc"),received);
        if (!event(fields)) {
            return false;
        }
    }
    return true;
}

bool Writer::resize(QSize grid)
{
    if(!validGrid(grid)||!event({{QStringLiteral("columns"),grid.width()},{QStringLiteral("rows"),grid.height()}}))return false;
    m_grid=grid;return true;
}

bool Writer::resume(QSize grid)
{
    if(!validGrid(grid)||!event({{QStringLiteral("columns"),grid.width()},{QStringLiteral("rows"),grid.height()},{QStringLiteral("reset"),true}}))return false;
    m_grid=grid;return true;
}

bool Writer::finish()
{
    if (!m_file) {
        return false;
    }
    const bool ok = !m_failed && m_file->commit();
    m_file.reset();
    if (m_reserved) {
        reservedBytes -= m_limit;
        --activeWriters;
        m_reserved = false;
    }
    if(ok)++m_savedSegments;
    return ok;
}
}

namespace Kwi
{
RecordingPlayback::RecordingPlayback(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(40);
    connect(&m_timer, &QTimer::timeout, this, &RecordingPlayback::tick);
}
RecordingPlayback::~RecordingPlayback() = default;

QVariantList RecordingPlayback::entries() const { return RecordingStore::entries(); }
bool RecordingPlayback::remove(const QString &id) { return RecordingStore::remove(id); }
bool RecordingPlayback::exportLiveLog(const QString &id,const QUrl &destination,bool confirmed)
{
    return exportLogSegments({id},destination,confirmed);
}
bool RecordingPlayback::exportLogSegments(const QStringList &ids,const QUrl &destination,bool confirmed)
{
    const auto filename=destination.toLocalFile();
    const QFileInfo info(filename);
    if(!confirmed||!destination.isLocalFile()||filename.isEmpty()||info.exists()||info.isSymLink()
        ||!info.dir().exists()||ids.isEmpty()||ids.size()>RecordingStore::MaxSegments)return false;
    const bool multi=ids.size()>1;
    QString group;
    // No overwrite, including symlink races. Hold only a single bounded
    // segment in memory at once; a missing or changed segment aborts export.
    QTemporaryFile file(info.dir().filePath(QStringLiteral(".kwing-log-XXXXXX")));
    if(!file.open()||!file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner))return false;
    const auto write=[&](const QJsonObject &object){
        const QByteArray line=QJsonDocument(object).toJson(QJsonDocument::Compact)+'\n';
        return file.write(line)==line.size();
    };
    for(int i=0;i<ids.size();++i){
        RecordingStore::Recording recording;
        if(!RecordingStore::read(ids[i],recording)||!recording.wallClock)return false;
        if(multi&&(recording.group.isEmpty()||recording.segment!=i+1||(i>0&&group!=recording.group)))return false;
        if(i==0){
            group=recording.group;
            QJsonObject header{{QStringLiteral("format"),QStringLiteral("kwing-live-output")},{QStringLiteral("version"),multi?2:1},
                {QStringLiteral("encoding"),QStringLiteral("base64")},{QStringLiteral("clock"),QStringLiteral("UTC receipt; not command time")}};
            if(!group.isEmpty()){
                header.insert(QStringLiteral("group"),group);
                if(multi)header.insert(QStringLiteral("segments"),int(ids.size()));
                else header.insert(QStringLiteral("segment"),recording.segment);
            }
            if(!write(header))return false;
        }
        for(const auto &event:recording.events)if(!event.output.isEmpty()){
            QJsonObject line{{QStringLiteral("receivedUtc"),event.receivedUtc},{QStringLiteral("elapsedMs"),event.time},
                {QStringLiteral("bytes"),QString::fromLatin1(event.output.toBase64())}};
            if(multi)line.insert(QStringLiteral("segment"),recording.segment);
            if(!write(line))return false;
        }
    }
    if(!file.flush())return false;
    file.close();
    if(!file.rename(filename))return false;
    file.setAutoRemove(false);
    return true;
}

bool RecordingPlayback::load(const QString &id)
{
    clear();
    if (!RecordingStore::read(id, m_recording) || !resetRenderer()) {
        m_error = i18n("This recording could not be opened.");
        Q_EMIT changed();
        return false;
    }
    Q_EMIT changed();
    return true;
}

bool RecordingPlayback::resetRenderer()
{
    const auto grid = m_recording.initialGrid;
    m_terminal = std::make_unique<ReplayBuffer>(grid.width(), grid.height());
    // No PTY, reply handlers, clipboard handler, notification handler, or link
    // dispatch is connected to this separate terminal. A bounded read-only viewport and accessible text are displayed.
    if (!m_terminal->isValid()) {
        m_terminal.reset();
        return false;
    }
    m_cursor = 0;
    m_position = 0;
    m_text.clear();
    GhosttyQt::Frame frame;
    m_screen=m_terminal->snapshot(frame)?renderSharedFrame(frame):QImage{};
    return true;
}

void RecordingPlayback::clear()
{
    m_timer.stop();
    m_recording = {};
    m_terminal.reset();
    m_cursor = 0;
    m_position = 0;
    m_target = 0;
    m_playing = false;
    m_busy = false;
    m_text.clear();
    m_screen={};
    m_error.clear();
    Q_EMIT changed();
}

void RecordingPlayback::seek(qint64 target)
{
    if (!loaded()) {
        return;
    }
    m_playing = false;
    m_target = qBound<qint64>(0, target, duration());
    if (m_target < m_position && !resetRenderer()) {
        clear();
        return;
    }
    m_busy = true;
    m_timer.start();
    Q_EMIT changed();
}

void RecordingPlayback::setPlaying(bool enabled)
{
    if (!loaded() || m_busy) {
        return;
    }
    if (enabled && position() >= duration()) {
        if (!resetRenderer()) {
            return;
        }
        m_target = 0;
    }
    m_playing = enabled;
    if (enabled) {
        m_playStart = position();
        m_clock.start();
        m_timer.start();
    } else {
        m_timer.stop();
    }
    Q_EMIT changed();
}

void RecordingPlayback::setSpeed(qreal speed)
{
    if(speed!=0.5&&speed!=1.0&&speed!=2.0&&speed!=4.0)return;
    if(m_speed==speed)return;
    if(m_playing){m_playStart=m_position;m_clock.restart();}
    m_speed=speed;Q_EMIT changed();
}

void RecordingPlayback::tick()
{
    if (!loaded()) {
        m_timer.stop();
        return;
    }
    if (m_playing) {
        m_target = qMin(duration(), m_playStart + qint64(m_clock.elapsed()*m_speed));
    }
    QElapsedTimer budget;
    budget.start();
    // Process a bounded number of events per frame, allowing seek to yield.
    int steps = 0;
    while (m_cursor < m_recording.events.size() && m_recording.events.at(m_cursor).time <= m_target
           && steps++ < 32 && budget.elapsed() < 12) {
        const auto &event = m_recording.events.at(m_cursor++);
        if (event.reset) {
            m_terminal->reset();
        }
        const bool valid = event.output.isEmpty() ? m_terminal->resize(event.grid.width(), event.grid.height()) : m_terminal->feed(event.output);
        if (!valid) {
            clear();
            m_error = i18n("The recording contains output that could not be replayed.");
            Q_EMIT changed();
            return;
        }
        m_position = event.time;
    }
    const bool caughtUp = m_cursor == m_recording.events.size() || m_recording.events.at(m_cursor).time > m_target;
    if (caughtUp) {
        m_position = m_target;
        m_busy = false;
        if (!m_playing || m_position >= duration()) {
            m_playing = false;
            m_timer.stop();
        }
    }
    if(steps>0||m_screen.isNull()){
        m_text = m_terminal->historyText();
        GhosttyQt::Frame frame;
        m_screen=m_terminal->snapshot(frame)?renderSharedFrame(frame):QImage{};
    }
    Q_EMIT changed();
}
}
