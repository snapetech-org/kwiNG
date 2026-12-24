// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QJsonArray>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>

class QLockFile;
Q_MOC_INCLUDE("TabModel.h")
namespace Kwi {
class TabModel;
class TerminalSession;

// A window-local executor for explicit, saved local runbooks. The journal
// records progress only, never commands, filled parameters or transcripts.
class RunbookRunner : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Kwi::TabModel *model READ model WRITE setModel NOTIFY changed)
    Q_PROPERTY(bool eligible READ eligible NOTIFY changed)
    Q_PROPERTY(bool opened READ opened NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool sequence READ sequence NOTIFY changed)
    Q_PROPERTY(bool healthy READ healthy NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString directory READ directory NOTIFY changed)
    Q_PROPERTY(QString shell READ shell NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString paneId READ paneId NOTIFY changed)
    Q_PROPERTY(int nextIndex READ nextIndex NOTIFY changed)
    Q_PROPERTY(QVariantList steps READ steps NOTIFY changed)
    Q_PROPERTY(bool rollingBack READ rollingBack NOTIFY changed)
    Q_PROPERTY(QVariantList rollbackPreview READ rollbackPreview NOTIFY changed)
public:
    explicit RunbookRunner(QObject *parent=nullptr);
    ~RunbookRunner() override;
    TabModel *model() const;
    void setModel(TabModel *model);
    bool eligible() const;
    bool opened() const { return bool(m_lock); }
    bool running() const { return m_active>=0; }
    bool sequence() const { return m_sequence; }
    bool healthy() const { return m_healthy; }
    QString name() const { return eligible()?m_name:QString{}; }
    QString directory() const { return eligible()?m_directory:QString{}; }
    QString shell() const;
    QString status() const { return m_status; }
    QString paneId() const;
    int nextIndex() const;
    QVariantList steps() const;
    bool rollingBack() const { return opened()&&!m_forwardStates.isEmpty(); }
    QVariantList rollbackPreview() const;

    Q_INVOKABLE QUrl directoryUrl(const QString &directory) const;
    Q_INVOKABLE QString directoryFromUrl(const QUrl &url) const;
    Q_INVOKABLE QVariantMap checkpoint(const QString &name) const;
    Q_INVOKABLE bool open(const QString &name,const QString &revision,const QString &directory,bool confirmed);
    Q_INVOKABLE bool release();
    Q_INVOKABLE bool discard(const QString &name,const QString &checkpointToken,bool confirmed);
    Q_INVOKABLE bool perform(bool confirmed);
    Q_INVOKABLE bool beginRollback(bool confirmed);
    Q_INVOKABLE bool runSequence(bool confirmed);
    Q_INVOKABLE void pauseSequence();
    Q_INVOKABLE bool stop(bool confirmed);
    Q_INVOKABLE bool resolve(const QString &decision,bool confirmed);
    Q_INVOKABLE bool showTerminal();
Q_SIGNALS:
    void changed();
    void draftRequested(const QString &text);
private:
    bool reject(const QString &message);
    void contextChanged();
    bool freshRecipe() const;
    bool save();
    bool changeState(int index,const QString &state,int exitCode=-1,bool attempt=false);
    bool performInternal();
    QStringList blockedBy(int index) const;
    void finish(const QString &state,int code=-1);
    void maybeNext();
    void disconnectProcess();
    QPointer<TabModel> m_model;
    QPointer<TerminalSession> m_context,m_process;
    QMetaObject::Connection m_privateConnection,m_alternateConnection;
    QList<QMetaObject::Connection> m_processConnections;
    std::unique_ptr<QLockFile> m_lock;
    QTimer m_delay,m_timeout;
    QVariantList m_steps;
    QJsonArray m_states,m_forwardStates;
    QString m_file,m_name,m_revision,m_directory,m_shell,m_runId,m_status,m_sequencePane,m_lastPane;
    int m_active{-1};
    bool m_healthy{},m_sequence{},m_started{},m_stopping{},m_launching{},m_timedOut{};
};
}
