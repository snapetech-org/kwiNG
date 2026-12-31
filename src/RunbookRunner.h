// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QHash>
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
    Q_PROPERTY(int activeCount READ activeCount NOTIFY changed)
    Q_PROPERTY(bool parallelAvailable READ parallelAvailable NOTIFY changed)
    Q_PROPERTY(QVariantMap bindingValues READ bindingValues NOTIFY changed)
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
    bool running() const { return !m_active.isEmpty(); }
    int activeCount() const { return int(m_active.size()); }
    bool parallelAvailable() const;
    QVariantMap bindingValues() const { return eligible()&&opened()?m_inputs:QVariantMap{}; }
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
    Q_INVOKABLE QVariantMap inputs(const QString &name,const QString &revision) const;
    Q_INVOKABLE bool openWithInputs(const QString &name,const QString &revision,const QString &directory,const QVariantMap &values,bool confirmed);
    Q_INVOKABLE bool release();
    Q_INVOKABLE bool discard(const QString &name,const QString &checkpointToken,bool confirmed);
    Q_INVOKABLE bool perform(bool confirmed);
    Q_INVOKABLE bool beginRollback(bool confirmed);
    Q_INVOKABLE bool runSequence(bool confirmed);
    Q_INVOKABLE bool runParallel(int limit,bool confirmed);
    Q_INVOKABLE void pauseSequence();
    Q_INVOKABLE bool stop(bool confirmed);
    Q_INVOKABLE bool resolve(const QString &decision,bool confirmed);
    Q_INVOKABLE bool showTerminal();
    Q_INVOKABLE bool showStepTerminal(int index);
Q_SIGNALS:
    void changed();
    void draftRequested(const QString &text);
private:
    bool reject(const QString &message);
    void contextChanged();
    bool freshRecipe() const;
    bool save();
    bool changeState(int index,const QString &state,int exitCode=-1,bool attempt=false);
    bool performInternal(int index=-1);
    bool launchWave();
    QStringList blockedBy(int index) const;
    void finish(int index,const QString &state,int code=-1);
    void maybeNext();
    struct Active : QObject {
        explicit Active(QObject *parent):QObject(parent){delay.setSingleShot(true);timeout.setSingleShot(true);}
        QPointer<TerminalSession> process;
        QList<QMetaObject::Connection> connections;
        QTimer delay,timeout;
        bool started{},stopping{},timedOut{};
    };
    void disconnectProcess(Active *active);
    QPointer<TabModel> m_model;
    QPointer<TerminalSession> m_context;
    QMetaObject::Connection m_privateConnection,m_alternateConnection,m_privilegeConnection;
    std::unique_ptr<QLockFile> m_lock;
    QVariantList m_steps;
    QVariantMap m_inputs;
    QString m_inputDigest;
    bool m_parallelJournal{};
    QJsonArray m_states,m_forwardStates;
    QString m_file,m_name,m_revision,m_directory,m_shell,m_runId,m_status,m_sequencePane,m_lastPane;
    QHash<int,Active*> m_active;
    QHash<int,QString> m_stepPanes;
    int m_parallelLimit{1};
    bool m_healthy{},m_sequence{},m_launching{};
};
}
