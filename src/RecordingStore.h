// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>
#include <optional>

class QSaveFile;

namespace Kwi
{
class ReplayBuffer;
namespace RecordingStore
{
constexpr int MaxSegments = 8;
constexpr qint64 MaxFileBytes = 8 * 1024 * 1024;
constexpr qint64 MaxCaptureBytes = MaxFileBytes * MaxSegments;
constexpr qint64 MaxTotalBytes = 128 * 1024 * 1024;
constexpr int MaxEvents = 50000;
constexpr int MaxCaptureEvents = MaxEvents * MaxSegments;
constexpr qint64 MaxDuration = 24 * 60 * 60 * 1000;
struct Event {
    qint64 time{};
    QByteArray output;
    QString receivedUtc;
    QSize grid;
    QString markerLabel;
    QString exitStatus;
    bool reset{};
    bool noOp{};
    bool marker{};
};
struct Recording {
    QSize initialGrid;
    bool wallClock{};
    QString group;
    int segment{};
    int segmentLimit{1};
    int captureSegments{};
    bool captureComplete{};
    QVector<Event> events;
    qint64 duration{};
};

[[nodiscard]] QVariantList entries();
[[nodiscard]] bool remove(const QString &id);
[[nodiscard]] bool read(const QString &id, Recording &recording);
[[nodiscard]] bool readCapture(const QString &id, Recording &recording);

class Writer final
{
public:
    Writer();
    ~Writer();
    [[nodiscard]] bool start(QSize grid, bool wallClock = false, int segments = 1);
    [[nodiscard]] bool append(const QByteArray &bytes);
    [[nodiscard]] bool appendAt(qint64 time, const QByteArray &bytes);
    [[nodiscard]] bool resize(QSize grid);
    [[nodiscard]] bool resizeAt(qint64 time, QSize grid);
    [[nodiscard]] bool markAt(qint64 time);
    [[nodiscard]] bool markerAt(qint64 time, const QString &label);
    [[nodiscard]] bool exitAt(qint64 time, const QString &status);
    [[nodiscard]] bool resume(QSize grid);
    [[nodiscard]] bool finish();
    void abort();
    [[nodiscard]] const QString &id() const { return m_id; }
    [[nodiscard]] int segment() const { return m_segment; }
    [[nodiscard]] int savedSegments() const { return m_savedSegments; }
    [[nodiscard]] int segmentLimit() const { return m_segments; }
    [[nodiscard]] bool wallClock() const { return m_wallClock; }
private:
    bool event(const QVariantMap &fields, std::optional<qint64> time = std::nullopt);
    bool startSegment(QSize grid);
    bool commitSegment(bool captureComplete);
    std::unique_ptr<QSaveFile> m_file;
    QElapsedTimer m_clock;
    QString m_id,m_group;
    QSize m_grid;
    int m_segment{},m_segments{1},m_savedSegments{};
    qint64 m_written{};
    qint64 m_limit{};
    qint64 m_lastTime{};
    int m_events{};
    bool m_failed{};
    bool m_wallClock{};
    bool m_reserved{};
};
}

class RecordingPlayback : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString text READ text NOTIFY changed)
    Q_PROPERTY(bool hasScreen READ hasScreen NOTIFY changed)
    Q_PROPERTY(qreal speed READ speed WRITE setSpeed NOTIFY changed)
    Q_PROPERTY(qint64 duration READ duration NOTIFY changed)
    Q_PROPERTY(qint64 position READ position NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantList markers READ markers NOTIFY changed)
    Q_PROPERTY(bool markersTruncated READ markersTruncated NOTIFY changed)
public:
    explicit RecordingPlayback(QObject *parent = nullptr);
    ~RecordingPlayback() override;
    [[nodiscard]] QString text() const { return m_text; }
    [[nodiscard]] bool hasScreen() const { return !m_screen.isNull(); }
    [[nodiscard]] const QImage &screen() const { return m_screen; }
    [[nodiscard]] qreal speed() const { return m_speed; }
    void setSpeed(qreal speed);
    [[nodiscard]] qint64 duration() const { return m_recording.duration; }
    [[nodiscard]] qint64 position() const { return m_position; }
    [[nodiscard]] bool playing() const { return m_playing; }
    [[nodiscard]] bool busy() const { return m_busy; }
    [[nodiscard]] bool loaded() const { return m_terminal != nullptr; }
    [[nodiscard]] int checkpointCount() const { return m_checkpoints.size(); }
    [[nodiscard]] QString error() const { return m_error; }
    [[nodiscard]] QVariantList markers() const;
    [[nodiscard]] bool markersTruncated() const;
    Q_INVOKABLE QVariantList entries() const;
    Q_INVOKABLE bool remove(const QString &id);
    Q_INVOKABLE bool exportLiveLog(const QString &id, const QUrl &destination, bool confirmed);
    Q_INVOKABLE bool exportLogSegments(const QStringList &ids,const QUrl &destination,bool confirmed);
    Q_INVOKABLE bool exportPortableRecording(const QString &id, const QUrl &destination, bool confirmed, int version = 3);
    Q_INVOKABLE QVariantMap previewRedactedPortableRecording(const QString &id, const QStringList &terms) const;
    Q_INVOKABLE bool exportRedactedPortableRecording(const QString &id, const QUrl &destination, bool confirmed, int version,
                                                      const QStringList &terms, const QString &reviewRevision);
    Q_INVOKABLE bool importPortableRecording(const QUrl &source, bool confirmed);
    Q_INVOKABLE bool load(const QString &id);
    Q_INVOKABLE void seek(qint64 target);
    Q_INVOKABLE void setPlaying(bool enabled);
    Q_INVOKABLE void clear();
Q_SIGNALS:
    void changed();
private:
    struct Checkpoint {
        qint64 time{};
        qsizetype cursor{};
        QByteArray state;
    };
    void tick();
    bool resetRenderer();
    void maybeCaptureCheckpoint();
    RecordingStore::Recording m_recording;
    QVector<Checkpoint> m_checkpoints;
    qsizetype m_checkpointBytes{};
    qint64 m_nextCheckpointTime{5000};
    std::unique_ptr<ReplayBuffer> m_terminal;
    QTimer m_timer;
    QElapsedTimer m_clock;
    QString m_text;
    QImage m_screen;
    qreal m_speed{1.0};
    QString m_error;
    qsizetype m_cursor{};
    qint64 m_position{};
    qint64 m_target{};
    qint64 m_playStart{};
    bool m_playing{};
    bool m_busy{};
};
}
