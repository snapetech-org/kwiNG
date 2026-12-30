// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "RecordingStore.h"
#include "OutputSaveJob.h"
#include "ShareFrame.h"
#include <Frame.h>

#include <KLocalizedString>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QCryptographicHash>
#include <QDataStream>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringDecoder>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QStandardPaths>
#include <QUuid>
#include <ReplayBuffer.h>
#include <cmath>

namespace
{
enum class Utf8Status { Valid, Incomplete, Invalid };

Utf8Status utf8Status(const QByteArray &bytes)
{
    const auto *data=reinterpret_cast<const unsigned char *>(bytes.constData());
    qsizetype offset=0;
    while(offset<bytes.size()){
        const unsigned char lead=data[offset];
        if(lead<=0x7f){++offset;continue;}
        int length=0;
        if(lead>=0xc2&&lead<=0xdf)length=2;
        else if(lead>=0xe0&&lead<=0xef)length=3;
        else if(lead>=0xf0&&lead<=0xf4)length=4;
        else return Utf8Status::Invalid;
        const qsizetype available=qMin<qsizetype>(length,bytes.size()-offset);
        for(qsizetype index=1;index<available;++index){
            const unsigned char byte=data[offset+index];
            if(byte<0x80||byte>0xbf)return Utf8Status::Invalid;
            if(index==1&&((lead==0xe0&&byte<0xa0)||(lead==0xed&&byte>0x9f)
                          ||(lead==0xf0&&byte<0x90)||(lead==0xf4&&byte>0x8f)))return Utf8Status::Invalid;
        }
        if(available<length)return Utf8Status::Incomplete;
        offset+=length;
    }
    return Utf8Status::Valid;
}
}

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

bool rotationInfo(const QJsonObject &header,QString &group,int &segment,int &segmentLimit)
{
    if(!header.contains(QStringLiteral("group"))&&!header.contains(QStringLiteral("segment"))
       &&!header.contains(QStringLiteral("segments")))return true;
    group=header.value(QStringLiteral("group")).toString();
    segment=header.value(QStringLiteral("segment")).toInt(-1);
    segmentLimit=header.contains(QStringLiteral("segments"))?header.value(QStringLiteral("segments")).toInt(-1):0;
    const QUuid uuid(group);
    return !uuid.isNull()&&uuid.toString(QUuid::WithoutBraces)==group&&segment>=1&&segment<=MaxSegments
        &&(segmentLimit==0||(segmentLimit>=2&&segmentLimit<=MaxSegments&&segment<=segmentLimit));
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
    QHash<QString,int> observedGroupLimits;
    for (const auto &info : files()) {
        if (result.size() >= 64 || info.size() > MaxFileBytes || path(info.completeBaseName()) != info.absoluteFilePath()) {
            continue;
        }
        QFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const auto header = lineObject(file);
        QString group;int segment=0;int segmentLimit=1;
        if (header.value(QStringLiteral("version")).toInt() != 1 || !validGrid(parseGrid(header))||!rotationInfo(header,group,segment,segmentLimit)) {
            continue;
        }
        result.append(QVariantMap{{QStringLiteral("id"), info.completeBaseName()},
                                  {QStringLiteral("started"), header.value(QStringLiteral("started")).toString()},
                                  {QStringLiteral("size"), info.size()}, {QStringLiteral("wallClock"), header.value(QStringLiteral("wallClock")).toBool()},
                                  {QStringLiteral("group"),group},{QStringLiteral("segment"),segment},{QStringLiteral("segmentLimit"),segmentLimit}});
        if(!group.isEmpty())observedGroupLimits[group]=qMax(observedGroupLimits.value(group),segment);
    }
    for(auto &entry:result){
        auto row=entry.toMap();
        const auto group=row.value(QStringLiteral("group")).toString();
        if(!group.isEmpty()&&row.value(QStringLiteral("segmentLimit")).toInt()==0)
            row.insert(QStringLiteral("segmentLimit"),observedGroupLimits.value(group));
        entry=row;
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
    if (header.value(QStringLiteral("version")).toInt() != 1 || !validGrid(next.initialGrid)
        ||!rotationInfo(header,next.group,next.segment,next.segmentLimit)) {
        return false;
    }
    while (!file.atEnd()) {
        const auto item = lineObject(file);
        if(item.value(QStringLiteral("end")).isBool()){
            const int captureSegments=item.value(QStringLiteral("captureSegments")).toInt(-1);
            if(!item.value(QStringLiteral("end")).toBool()||next.group.isEmpty()||item.size()!=2
               ||captureSegments!=next.segment||captureSegments<1||captureSegments>MaxSegments||!file.atEnd())return false;
            next.captureComplete=true;
            next.captureSegments=captureSegments;
            break;
        }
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
        } else if (item.value(QStringLiteral("noop")).toBool()) {
            event.noOp = true;
            if(item.value(QStringLiteral("marker")).isString()){
                event.marker=true;
                event.markerLabel=item.value(QStringLiteral("marker")).toString();
                if(event.markerLabel.size()>1024)return false;
            }
            if(item.value(QStringLiteral("exit")).isString()){
                event.exitStatus=item.value(QStringLiteral("exit")).toString();
                bool statusOk=false;
                const int status=event.exitStatus.toInt(&statusOk);
                if(!statusOk||status<0||status>255||event.marker)return false;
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

bool readCapture(const QString &id,Recording &recording)
{
    Recording selected;
    if(!read(id,selected))return false;
    if(selected.group.isEmpty()){
        selected.captureComplete=true;
        selected.captureSegments=1;
        recording=std::move(selected);
        return true;
    }
    if(selected.wallClock){
        selected.captureComplete=true;
        selected.captureSegments=1;
        recording=std::move(selected);
        return true;
    }

    QVector<Recording> segments;
    for(const auto &info:files()){
        const auto candidate=info.completeBaseName();
        if(path(candidate)!=info.absoluteFilePath()||QFileInfo(info.absoluteFilePath()).isSymLink())continue;
        QFile indexedFile(info.absoluteFilePath());
        if(!indexedFile.open(QIODevice::ReadOnly))continue;
        const auto indexedHeader=lineObject(indexedFile);
        if(indexedHeader.value(QStringLiteral("group")).toString()!=selected.group)continue;
        Recording part;
        if(!read(candidate,part)||part.group!=selected.group||part.wallClock)return false;
        segments.append(std::move(part));
        if(segments.size()>MaxSegments)return false;
    }
    std::sort(segments.begin(),segments.end(),[](const Recording &left,const Recording &right){return left.segment<right.segment;});
    if(segments.isEmpty()||segments.first().segment!=1)return false;
    for(qsizetype index=0;index<segments.size();++index){
        const auto &part=segments.at(index);
        if(part.segment!=index+1||part.segmentLimit!=selected.segmentLimit||part.group!=selected.group)return false;
    }
    const auto &last=segments.constLast();
    if(last.captureComplete&&(last.captureSegments!=last.segment||last.segment!=segments.size()))return false;
    for(qsizetype index=0;index+1<segments.size();++index)
        if(segments.at(index).captureComplete)return false;

    Recording combined=segments.first();
    qint64 totalBytes{};
    qsizetype totalEvents{};
    for(const auto &part:segments){
        totalEvents+=part.events.size();
        for(const auto &event:part.events)totalBytes+=event.output.size();
        if(totalEvents>MaxCaptureEvents||totalBytes>MaxCaptureBytes)return false;
        if(&part==&segments.first())continue;
        if(!part.events.isEmpty()&&!combined.events.isEmpty()&&part.events.first().time<combined.events.constLast().time)return false;
        combined.events+=part.events;
        if(!part.events.isEmpty())combined.duration=part.events.constLast().time;
    }
    combined.segment=1;
    combined.segmentLimit=selected.segmentLimit;
    combined.captureSegments=segments.size();
    combined.captureComplete=last.captureComplete;
    recording=std::move(combined);
    return true;
}

Writer::Writer() = default;
Writer::~Writer() { (void)finish(); }

bool Writer::start(QSize grid,bool wallClock,int segments)
{
    if(m_file||segments<1||segments>MaxSegments)return false;
    m_wallClock=wallClock;m_segments=segments;m_segment=1;m_savedSegments=0;
    m_group=segments>1?QUuid::createUuid().toString(QUuid::WithoutBraces):QString{};
    m_clock.start();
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
        metadata.insert(QStringLiteral("segments"),m_segments);
    }
    const QByteArray header=QJsonDocument(metadata).toJson(QJsonDocument::Compact)+'\n';
    m_written = m_file->write(header);
    if (m_written != header.size()) {
        m_file.reset();
        return false;
    }
    m_events = 0;
    m_lastTime = 0;
    m_failed = false;
    m_reserved = true;
    reservedBytes += m_limit;
    ++activeWriters;
    if(m_wallClock&&m_segment>1)m_clock.start();
    m_grid=grid;
    return true;
}

bool Writer::event(const QVariantMap &fields, std::optional<qint64> requestedTime)
{
    if(!m_file||m_failed)return false;
    qint64 eventTime=requestedTime.value_or(m_clock.elapsed());
    if(eventTime<m_lastTime)return false;
    const bool durationElapsed=eventTime>MaxDuration;
    if(durationElapsed&&(!m_wallClock||requestedTime||m_segment>=m_segments))return false;
    const auto encode=[&]() -> QByteArray {
        auto data=fields;
        data.insert(QStringLiteral("t"),eventTime);
        return QJsonDocument(QJsonObject::fromVariantMap(data)).toJson(QJsonDocument::Compact)+'\n';
    };
    auto line=encode();
    const qint64 footerReserve=m_group.isEmpty()?0:96;
    if(durationElapsed||m_clock.elapsed()>MaxDuration||m_events>=MaxEvents||m_written+line.size()+footerReserve>m_limit){
        if(m_segment>=m_segments)return false;
        // Commit only complete events. Retry this event, not the whole PTY
        // packet (which may already have written previous 64 KiB chunks).
        if(!commitSegment(false))return false;
        ++m_segment;
        if(!startSegment(m_grid))return false;
        if(!requestedTime)eventTime=m_clock.elapsed();
        line=encode();
        if(m_written+line.size()+footerReserve>m_limit)return false;
    }
    if(m_file->write(line)!=line.size()){
        m_failed=true;return false;
    }
    m_written+=line.size();++m_events;m_lastTime=eventTime;
    return true;
}

bool Writer::appendAt(qint64 time,const QByteArray &bytes)
{
    if(bytes.isEmpty())return false;
    for(qsizetype offset=0;offset<bytes.size();offset+=65536){
        const auto chunk=bytes.mid(offset,65536);
        if(!event({{QStringLiteral("b"),QString::fromLatin1(chunk.toBase64())}},time))return false;
    }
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

bool Writer::resizeAt(qint64 time,QSize grid)
{
    if(!validGrid(grid)||!event({{QStringLiteral("columns"),grid.width()},{QStringLiteral("rows"),grid.height()}},time))return false;
    m_grid=grid;return true;
}

bool Writer::markAt(qint64 time)
{
    return event({{QStringLiteral("noop"),true}},time);
}

bool Writer::markerAt(qint64 time,const QString &label)
{
    return label.size()<=1024&&event({{QStringLiteral("noop"),true},{QStringLiteral("marker"),label}},time);
}

bool Writer::exitAt(qint64 time,const QString &status)
{
    bool statusOk=false;
    const int numericStatus=status.toInt(&statusOk);
    return statusOk&&numericStatus>=0&&numericStatus<=255
        &&event({{QStringLiteral("noop"),true},{QStringLiteral("exit"),status}},time);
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
    return commitSegment(!m_group.isEmpty());
}

bool Writer::commitSegment(bool captureComplete)
{
    if(!m_file)return false;
    if(captureComplete&&!m_failed){
        const QByteArray footer=QJsonDocument(QJsonObject{{QStringLiteral("end"),true},
                                                         {QStringLiteral("captureSegments"),m_segment}})
            .toJson(QJsonDocument::Compact)+'\n';
        if(m_written+footer.size()>m_limit||m_file->write(footer)!=footer.size())m_failed=true;
        else m_written+=footer.size();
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

void Writer::abort()
{
    if(!m_file)return;
    m_file->cancelWriting();
    m_file.reset();
    if(m_reserved){
        reservedBytes-=m_limit;
        --activeWriters;
        m_reserved=false;
    }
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
QVariantList RecordingPlayback::markers() const
{
    QVariantList result;
    for(const auto &event:m_recording.events){
        if(event.marker){
            result.append(QVariantMap{{QStringLiteral("time"),event.time},{QStringLiteral("label"),event.markerLabel}});
            if(result.size()>=256)break;
        }
    }
    return result;
}
bool RecordingPlayback::markersTruncated() const
{
    int count=0;
    for(const auto &event:m_recording.events){
        if(event.marker&&++count>256)return true;
    }
    return false;
}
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

namespace
{
bool exportPortableRecordingFile(const QString &id, const QUrl &destination, bool confirmed, int version,
                                 const QStringList &redactions, const QString &expectedRevision);
}

bool RecordingPlayback::exportPortableRecording(const QString &id,const QUrl &destination,bool confirmed,int version)
{
    return exportPortableRecordingFile(id, destination, confirmed, version, {}, {});
}

bool RecordingPlayback::importPortableRecording(const QUrl &source,bool confirmed)
{
    if(!confirmed||!source.isLocalFile())return false;
    const auto filename=source.toLocalFile();
    const QFileInfo info(filename);
    QFile file(filename);
    if(filename.isEmpty()||info.isSymLink()||!file.open(QIODevice::ReadOnly)||file.size()<1
       ||file.size()>RecordingStore::MaxCaptureBytes)return false;
    qint64 bytesRead=0;
    const auto readLine=[&](QByteArray &line){
        line=file.readLine(RecordingStore::MaxCaptureBytes+1);
        if(line.isEmpty()||line.size()>RecordingStore::MaxCaptureBytes||(!line.endsWith('\n')&&!file.atEnd()))return false;
        bytesRead+=line.size();
        if(bytesRead>RecordingStore::MaxCaptureBytes)return false;
        if(line.endsWith('\n'))line.chop(1);
        if(line.endsWith('\r'))line.chop(1);
        return !line.isEmpty();
    };
    QByteArray headerLine;
    if(!readLine(headerLine))return false;
    const auto headerDoc=QJsonDocument::fromJson(headerLine);
    if(!headerDoc.isObject())return false;
    const auto header=headerDoc.object();
    const int version=header.value(QStringLiteral("version")).toInt(-1);
    const auto validGrid=[](QSize grid){return grid.width()>=2&&grid.width()<=1000&&grid.height()>=1&&grid.height()<=500;};
    QSize initialGrid;
    if(version==2){
        initialGrid={header.value(QStringLiteral("width")).toInt(),header.value(QStringLiteral("height")).toInt()};
    }else if(version==3&&header.value(QStringLiteral("term")).isObject()){
        const auto term=header.value(QStringLiteral("term")).toObject();
        initialGrid={term.value(QStringLiteral("cols")).toInt(),term.value(QStringLiteral("rows")).toInt()};
    }else{
        return false;
    }
    if(!validGrid(initialGrid))return false;

    RecordingStore::Writer writer;
    if(!writer.start(initialGrid,false,RecordingStore::MaxSegments))return false;
    bool valid=true;
    qint64 lastTime=0;
    double v3ElapsedSeconds=0.0;
    while(!file.atEnd()&&valid){
        QByteArray line;
        if(!readLine(line)){valid=false;break;}
        if(version==3&&line.startsWith('#'))continue;
        const auto doc=QJsonDocument::fromJson(line);
        if(!doc.isArray()){valid=false;break;}
        const auto event=doc.array();
        if(event.size()!=3||!event.at(0).isDouble()||!event.at(1).isString()) {valid=false;break;}
        const double seconds=event.at(0).toDouble();
        if(!std::isfinite(seconds)||seconds<0.0||seconds>double(RecordingStore::MaxDuration)/1000.0){valid=false;break;}
        qint64 time{};
        if(version==2){
            time=qRound64(seconds*1000.0);
        }else{
            v3ElapsedSeconds+=seconds;
            if(!std::isfinite(v3ElapsedSeconds)||v3ElapsedSeconds>double(RecordingStore::MaxDuration)/1000.0){valid=false;break;}
            time=qRound64(v3ElapsedSeconds*1000.0);
        }
        if(time<lastTime){valid=false;break;}
        lastTime=time;
        const QString type=event.at(1).toString();
        const QJsonValue data=event.at(2);
        if(type==QStringLiteral("o")){
            if(!data.isString()){valid=false;break;}
            const QByteArray output=data.toString().toUtf8();
            valid=output.isEmpty()?writer.markAt(time):writer.appendAt(time,output);
        }else if(type==QStringLiteral("r")){
            if(!data.isString()){valid=false;break;}
            const QString dimensions=data.toString();
            const qsizetype separator=dimensions.indexOf(u'x');
            if(separator<1||separator!=dimensions.lastIndexOf(u'x')){valid=false;break;}
            bool widthOk=false,heightOk=false;
            const int width=dimensions.left(separator).toInt(&widthOk);
            const int height=dimensions.mid(separator+1).toInt(&heightOk);
            const QSize grid{width,height};
            const QString canonicalDimensions=QString::number(width)+u'x'+QString::number(height);
            if(!widthOk||!heightOk||!validGrid(grid)||dimensions!=canonicalDimensions){valid=false;break;}
            valid=writer.resizeAt(time,grid);
        }else if(type==QStringLiteral("m")){
            if(!data.isString()){valid=false;break;}
            valid=writer.markerAt(time,data.toString());
        }else if(version==3&&type==QStringLiteral("x")){
            if(!data.isString()){valid=false;break;}
            valid=writer.exitAt(time,data.toString());
        }else{
            // Input, markers, and future event kinds never enter the terminal or
            // the stored recording. A timestamp-only event keeps the replay timeline.
            valid=writer.markAt(time);
        }
    }
    if(valid&&writer.finish())return true;
    writer.abort();
    return false;
}

bool RecordingPlayback::load(const QString &id)
{
    clear();
    if (!RecordingStore::readCapture(id, m_recording) || !resetRenderer()) {
        m_error = i18n("This recording could not be opened.");
        Q_EMIT changed();
        return false;
    }
    if(!m_recording.group.isEmpty()&&!m_recording.captureComplete)
        m_error=i18n("This capture ended before its final segment was saved. Replaying the saved segments only.");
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
    m_nextCheckpointTime = m_checkpoints.isEmpty() ? 5000 : m_checkpoints.constLast().time + 5000;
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
    m_checkpoints.clear();
    m_checkpointBytes = 0;
    m_nextCheckpointTime = 5000;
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
    if (m_target < m_position) {
        bool restored{};
        for (auto it = m_checkpoints.crbegin(); it != m_checkpoints.crend(); ++it) {
            if (it->time > m_target || it->cursor < 0 || it->cursor > m_recording.events.size())
                continue;
            if (!m_terminal->restoreCheckpoint(it->state))
                continue;
            m_cursor = it->cursor;
            m_position = it->time;
            m_nextCheckpointTime = m_position + 5000;
            m_text = m_terminal->historyText();
            GhosttyQt::Frame frame;
            m_screen = m_terminal->snapshot(frame) ? renderSharedFrame(frame) : QImage{};
            restored = true;
            break;
        }
        if (!restored && !resetRenderer()) {
            clear();
            return;
        }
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

namespace
{
struct RedactedOutputPiece {
    qint64 time{};
    QByteArray bytes;
};

class RecordingRedactor final
{
public:
    explicit RecordingRedactor(const QStringList &terms)
    {
        for (const auto &term : terms) {
            const QByteArray bytes = term.toUtf8();
            m_holdBytes = qMax(m_holdBytes, qsizetype(bytes.size() - 1));
            m_terms.append(bytes);
        }
    }

    QVector<RedactedOutputPiece> process(qint64 time, const QByteArray &bytes, bool last)
    {
        if (!bytes.isEmpty()) {
            m_pending += bytes;
            m_boundaries.append({m_pending.size(), time});
        }

        QVector<RedactedOutputPiece> output;
        const qsizetype stableEnd = last ? m_pending.size() : qMax(qsizetype(0), m_pending.size() - m_holdBytes);
        qsizetype cursor{};
        while (cursor < stableEnd) {
            qsizetype bestPosition{-1};
            qsizetype bestLength{};
            for (const auto &term : m_terms) {
                const qsizetype position = m_pending.indexOf(term, cursor);
                if (position >= 0 && position < stableEnd
                    && (bestPosition < 0 || position < bestPosition || (position == bestPosition && term.size() > bestLength))) {
                    bestPosition = position;
                    bestLength = term.size();
                }
            }
            if (bestPosition < 0) {
                appendOriginal(cursor, stableEnd, output);
                cursor = stableEnd;
                break;
            }

            appendOriginal(cursor, bestPosition, output);
            const qsizetype matchEnd = bestPosition + bestLength;
            appendPiece(output, timeAt(matchEnd - 1), QByteArrayLiteral("[REDACTED]"));
            cursor = matchEnd;
            ++m_replacements;
        }

        const qsizetype consumed = qMax(stableEnd, cursor);
        if (consumed > 0) {
            m_pending.remove(0, consumed);
            while (!m_boundaries.isEmpty() && m_boundaries.first().end <= consumed)
                m_boundaries.removeFirst();
            for (auto &boundary : m_boundaries)
                boundary.end -= consumed;
        }
        return output;
    }

    [[nodiscard]] int replacements() const { return m_replacements; }

private:
    struct Boundary {
        qsizetype end{};
        qint64 time{};
    };

    qint64 timeAt(qsizetype offset) const
    {
        const auto it = std::upper_bound(m_boundaries.cbegin(), m_boundaries.cend(), offset,
                                         [](qsizetype position, const Boundary &boundary) { return position < boundary.end; });
        return it == m_boundaries.cend() ? m_boundaries.constLast().time : it->time;
    }

    static void appendPiece(QVector<RedactedOutputPiece> &output, qint64 time, const QByteArray &bytes)
    {
        if (bytes.isEmpty())
            return;
        if (!output.isEmpty() && output.constLast().time == time)
            output.last().bytes += bytes;
        else
            output.append({time, bytes});
    }

    void appendOriginal(qsizetype first, qsizetype last, QVector<RedactedOutputPiece> &output) const
    {
        if (first >= last)
            return;
        auto boundary = std::upper_bound(m_boundaries.cbegin(), m_boundaries.cend(), first,
                                         [](qsizetype position, const Boundary &candidate) { return position < candidate.end; });
        while (first < last && boundary != m_boundaries.cend()) {
            const qsizetype end = qMin(last, boundary->end);
            appendPiece(output, boundary->time, m_pending.mid(first, end - first));
            first = end;
            ++boundary;
        }
    }

    QList<QByteArray> m_terms;
    QByteArray m_pending;
    QVector<Boundary> m_boundaries;
    qsizetype m_holdBytes{};
    int m_replacements{};
};

QString reviewRevision(const RecordingStore::Recording &recording, const QStringList &terms)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << qint32(recording.initialGrid.width()) << qint32(recording.initialGrid.height()) << recording.wallClock
           << recording.group << qint32(recording.segment) << recording.duration << quint32(recording.events.size());
    for (const auto &term : terms)
        stream << term;
    for (const auto &event : recording.events) {
        stream << event.time << event.output << event.receivedUtc << qint32(event.grid.width()) << qint32(event.grid.height())
               << event.markerLabel << event.exitStatus << event.reset << event.noOp << event.marker;
    }
    if (stream.status() != QDataStream::Ok)
        return {};
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool redactRecording(const RecordingStore::Recording &source, const QStringList &terms, RecordingStore::Recording *redacted, int *replacements)
{
    if (!redacted || !replacements || terms.isEmpty() || !OutputSaveJob::validRedactionTerms(terms))
        return false;

    *redacted = source;
    redacted->events.clear();
    RecordingRedactor redactor{terms};
    qint64 outputBytes{};
    const auto appendOutput = [&](const RedactedOutputPiece &piece) {
        if (piece.bytes.isEmpty())
            return true;
        outputBytes += piece.bytes.size();
        if (outputBytes > RecordingStore::MaxCaptureBytes)
            return false;
        if (!redacted->events.isEmpty() && !redacted->events.constLast().output.isEmpty()
            && redacted->events.constLast().time == piece.time)
            redacted->events.last().output += piece.bytes;
        else {
            RecordingStore::Event event;
            event.time = piece.time;
            event.output = piece.bytes;
            redacted->events.append(std::move(event));
        }
        return redacted->events.size() <= RecordingStore::MaxCaptureEvents;
    };

    for (const auto &event : source.events) {
        if (!event.output.isEmpty()) {
            const auto pieces = redactor.process(event.time, event.output, false);
            for (const auto &piece : pieces) {
                if (!appendOutput(piece))
                    return false;
            }
            continue;
        }
        const auto pending = redactor.process(event.time, {}, true);
        for (const auto &piece : pending) {
            if (!appendOutput(piece))
                return false;
        }
        redacted->events.append(event);
    }
    const auto pending = redactor.process(source.duration, {}, true);
    for (const auto &piece : pending) {
        if (!appendOutput(piece))
            return false;
    }
    if (redacted->events.size() > RecordingStore::MaxCaptureEvents)
        return false;
    QByteArray utf8Pending;
    for (const auto &event : redacted->events) {
        if (event.output.isEmpty()) {
            if (!utf8Pending.isEmpty())
                return false;
            continue;
        }
        utf8Pending += event.output;
        const auto status = ::utf8Status(utf8Pending);
        if (status == ::Utf8Status::Invalid)
            return false;
        if (status == ::Utf8Status::Valid)
            utf8Pending.clear();
    }
    if (!utf8Pending.isEmpty())
        return false;
    *replacements = redactor.replacements();
    return true;
}

bool exportPortableRecordingFile(const QString &id, const QUrl &destination, bool confirmed, int version,
                                 const QStringList &redactions, const QString &expectedRevision)
{
    const auto filename = destination.toLocalFile();
    const QFileInfo info(filename);
    RecordingStore::Recording recording;
    const auto validGrid = [](QSize grid) { return grid.width() >= 2 && grid.width() <= 1000 && grid.height() >= 1 && grid.height() <= 500; };
    if (!confirmed || (version != 2 && version != 3) || !destination.isLocalFile() || filename.isEmpty() || info.exists() || info.isSymLink()
        || !info.dir().exists() || !RecordingStore::readCapture(id, recording) || recording.wallClock
        || (!recording.group.isEmpty()&&!recording.captureComplete))
        return false;
    if (!redactions.isEmpty()) {
        if (expectedRevision.isEmpty() || reviewRevision(recording, redactions) != expectedRevision)
            return false;
        RecordingStore::Recording redacted;
        int replacements{};
        if (!redactRecording(recording, redactions, &redacted, &replacements))
            return false;
        recording = std::move(redacted);
    } else if (!expectedRevision.isEmpty()) {
        return false;
    }

    QTemporaryFile file(info.dir().filePath(QStringLiteral(".kwing-cast-XXXXXX")));
    if (!file.open() || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner))
        return false;
    const qint64 exportLimit=recording.group.isEmpty()?RecordingStore::MaxFileBytes:RecordingStore::MaxCaptureBytes;
    qint64 exportedBytes = 0;
    const auto write = [&](const QJsonDocument &document) {
        const QByteArray line = document.toJson(QJsonDocument::Compact) + '\n';
        if (exportedBytes + line.size() > exportLimit)
            return false;
        exportedBytes += line.size();
        return file.write(line) == line.size();
    };
    qint64 portableLastTime = 0;
    const auto writeEvent = [&](qint64 time, const QString &type, const QJsonValue &data) {
        if (time < portableLastTime)
            return false;
        const double eventTime = version == 2 ? double(time) / 1000.0 : double(time - portableLastTime) / 1000.0;
        if (!write(QJsonDocument(QJsonArray{eventTime, type, data})))
            return false;
        portableLastTime = time;
        return true;
    };
    const auto writeOutput = [&](qint64 time, const QByteArray &bytes) {
        if (::utf8Status(bytes) != ::Utf8Status::Valid)
            return false;
        QStringDecoder decoder(QStringDecoder::Utf8);
        const QString output = decoder.decode(bytes);
        return !decoder.hasError() && output.toUtf8() == bytes && writeEvent(time, QStringLiteral("o"), output);
    };
    QJsonObject header{{QStringLiteral("version"), version}};
    if (version == 2) {
        header.insert(QStringLiteral("width"), recording.initialGrid.width());
        header.insert(QStringLiteral("height"), recording.initialGrid.height());
    } else {
        header.insert(QStringLiteral("term"), QJsonObject{{QStringLiteral("cols"), recording.initialGrid.width()},
                                                          {QStringLiteral("rows"), recording.initialGrid.height()}});
    }
    if (!write(QJsonDocument(header)))
        return false;
    QByteArray pendingOutput;
    for (const auto &event : recording.events) {
        if (!event.output.isEmpty()) {
            pendingOutput += event.output;
            const auto status = ::utf8Status(pendingOutput);
            if (status == ::Utf8Status::Invalid)
                return false;
            if (status == ::Utf8Status::Valid) {
                if (!writeOutput(event.time, pendingOutput))
                    return false;
                pendingOutput.clear();
            }
            continue;
        }
        if (!pendingOutput.isEmpty())
            return false;
        if (event.exitStatus.size() > 0) {
            if (version != 3 || !writeEvent(event.time, QStringLiteral("x"), event.exitStatus))
                return false;
        } else if (event.marker) {
            if (!writeEvent(event.time, QStringLiteral("m"), event.markerLabel))
                return false;
        } else if (event.noOp) {
            if (!writeEvent(event.time, QStringLiteral("m"), QString{}))
                return false;
        } else if (event.reset) {
            if (!writeEvent(event.time, QStringLiteral("o"), QStringLiteral("\u001b[2J\u001b[H")))
                return false;
            if (validGrid(event.grid)) {
                const QString dimensions = QString::number(event.grid.width()) + u'x' + QString::number(event.grid.height());
                if (!writeEvent(event.time, QStringLiteral("r"), dimensions))
                    return false;
            }
        } else if (validGrid(event.grid)) {
            const QString dimensions = QString::number(event.grid.width()) + u'x' + QString::number(event.grid.height());
            if (!writeEvent(event.time, QStringLiteral("r"), dimensions))
                return false;
        } else {
            return false;
        }
    }
    if (!pendingOutput.isEmpty() || !file.flush())
        return false;
    file.close();
    if (!file.rename(filename))
        return false;
    file.setAutoRemove(false);
    return true;
}
}

QVariantMap RecordingPlayback::previewRedactedPortableRecording(const QString &id, const QStringList &terms) const
{
    const auto reject = [](const QString &error) {
        return QVariantMap{{QStringLiteral("valid"), false}, {QStringLiteral("error"), error}};
    };
    RecordingStore::Recording recording;
    if (!RecordingStore::readCapture(id, recording) || recording.wallClock
        || (!recording.group.isEmpty()&&!recording.captureComplete))
        return reject(i18n("This portable visual recording is unavailable."));
    if (terms.isEmpty() || !OutputSaveJob::validRedactionTerms(terms))
        return reject(i18n("Enter up to 16 unique literal terms, each at most 256 characters."));

    RecordingStore::Recording redacted;
    int replacements{};
    if (!redactRecording(recording, terms, &redacted, &replacements))
        return reject(i18n("The redacted recording exceeds export limits or could not be processed."));
    const QString revision = reviewRevision(recording, terms);
    if (revision.isEmpty())
        return reject(i18n("The recording changed while the redaction preview was prepared."));

    constexpr qsizetype previewLimit = 8 * 1024;
    QByteArray sample;
    qint64 totalOutput{};
    for (const auto &event : redacted.events) {
        if (event.output.isEmpty())
            continue;
        totalOutput += event.output.size();
        const qsizetype remaining = previewLimit - sample.size();
        if (remaining > 0)
            sample += event.output.first(qMin(remaining, event.output.size()));
    }
    if (::utf8Status(sample) == ::Utf8Status::Incomplete) {
        while (!sample.isEmpty() && ::utf8Status(sample) == ::Utf8Status::Incomplete)
            sample.chop(1);
    }
    if (::utf8Status(sample) == ::Utf8Status::Invalid)
        return reject(i18n("The preview contains output that is not valid UTF-8."));

    QString visible;
    visible.reserve(sample.size());
    for (const QChar character : QString::fromUtf8(sample)) {
        const ushort code = character.unicode();
        if (character == u'\r') {
            visible.append(u'\n');
        } else if (code == '\n' || code == '\t' || !(code < 0x20 || (code >= 0x7f && code <= 0x9f)
                                                        || code == 0x061c || code == 0x200e || code == 0x200f
                                                        || (code >= 0x202a && code <= 0x202e) || (code >= 0x2066 && code <= 0x2069))) {
            visible.append(character);
        }
    }
    return {{QStringLiteral("valid"), true},
            {QStringLiteral("preview"), visible},
            {QStringLiteral("replacements"), replacements},
            {QStringLiteral("truncated"), totalOutput > previewLimit},
            {QStringLiteral("revision"), revision}};
}

bool RecordingPlayback::exportRedactedPortableRecording(const QString &id, const QUrl &destination, bool confirmed, int version,
                                                         const QStringList &terms, const QString &reviewRevisionValue)
{
    if (terms.isEmpty() || reviewRevisionValue.isEmpty())
        return false;
    return exportPortableRecordingFile(id, destination, confirmed, version, terms, reviewRevisionValue);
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
        const bool valid = event.noOp || (event.output.isEmpty() ? m_terminal->resize(event.grid.width(), event.grid.height()) : m_terminal->feed(event.output));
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
    maybeCaptureCheckpoint();
    if(steps>0||m_screen.isNull()){
        m_text = m_terminal->historyText();
        GhosttyQt::Frame frame;
        m_screen=m_terminal->snapshot(frame)?renderSharedFrame(frame):QImage{};
    }
    Q_EMIT changed();
}

void RecordingPlayback::maybeCaptureCheckpoint()
{
    if (m_position < m_nextCheckpointTime)
        return;
    m_nextCheckpointTime = m_position + 5000;
    if (!m_terminal || (!m_checkpoints.isEmpty() && m_position <= m_checkpoints.constLast().time))
        return;

    const QByteArray state = m_terminal->checkpoint();
    constexpr qsizetype maxCheckpointBytes = 32 * 1024 * 1024;
    constexpr int maxCheckpoints = 16;
    if (state.isEmpty() || state.size() > maxCheckpointBytes)
        return;

    while (!m_checkpoints.isEmpty()
           && (m_checkpoints.size() >= maxCheckpoints || m_checkpointBytes + state.size() > maxCheckpointBytes)) {
        m_checkpointBytes -= m_checkpoints.first().state.size();
        m_checkpoints.removeFirst();
    }
    m_checkpointBytes += state.size();
    m_checkpoints.append({m_position, m_cursor, state});
}
}
