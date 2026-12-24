// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>
Q_MOC_INCLUDE("TabModel.h")
namespace Kwi {
class TabModel;
class TerminalSession;
class SessionShare : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool hosting READ hosting NOTIFY changed)
    Q_PROPERTY(bool joining READ joining NOTIFY changed)
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(int port READ port NOTIFY changed)
    Q_PROPERTY(QString invitation READ invitation NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString output READ output NOTIFY changed)
    Q_PROPERTY(QString pendingDraft READ pendingDraft NOTIFY changed)
    Q_PROPERTY(bool draftsAllowed READ draftsAllowed NOTIFY changed)
    Q_PROPERTY(int peerCount READ peerCount NOTIFY changed)
    Q_PROPERTY(QVariantList peers READ peers NOTIFY changed)
    Q_PROPERTY(QString pendingPeer READ pendingPeer NOTIFY changed)
    Q_PROPERTY(bool hasScreen READ hasScreen NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(bool includesHistory READ includesHistory NOTIFY changed)
public:
    explicit SessionShare(QObject *parent=nullptr);
    ~SessionShare() override;
    bool hosting() const {return m_host;}
    bool joining() const {return !m_host&&!m_guest.isNull();}
    bool connected() const {return m_host?peerCount()>0:m_authenticated;}
    int port() const {return m_server.serverPort();}
    QString invitation() const {return QString::fromLatin1(m_token);}
    QString message() const {return m_message;}
    QString output() const {return m_output;}
    QString pendingDraft() const {return m_pending;}
    bool draftsAllowed() const {return m_drafts;}
    int peerCount() const;
    QVariantList peers() const;
    QString pendingPeer() const;
    bool hasScreen() const {return !m_screen.isNull();}
    bool paused() const {return m_paused;}
    bool includesHistory() const {return m_history;}
    const QImage &screen() const {return m_screen;}
    Q_INVOKABLE bool host(TabModel *model,bool drafts,bool confirmed);
    Q_INVOKABLE bool hostGraphical(TabModel *model,bool drafts,bool alternate,bool confirmed);
    Q_INVOKABLE bool hostWithScope(TabModel *model,bool drafts,bool alternate,bool history,bool confirmed);
    Q_INVOKABLE bool setPaused(bool paused,bool confirmed);
    Q_INVOKABLE bool setGuestDrafts(const QString &id,bool allowed,bool confirmed);
    Q_INVOKABLE bool inviteNext();
    Q_INVOKABLE bool revoke(const QString &id);
    Q_INVOKABLE bool join(int port,const QString &token,bool confirmed);
    Q_INVOKABLE bool suggest(const QString &draft);
    Q_INVOKABLE bool approve(bool accepted);
    Q_INVOKABLE void stop();
Q_SIGNALS: void changed();
private:
    struct Peer { QByteArray challenge; QString id,label; bool authenticated{},drafts{}; };
    bool eligible() const;
    void listenSocket(QTcpSocket *socket);
    void receive(QTcpSocket *socket);
    bool send(QTcpSocket *socket,const QVariantMap &frame);
    void drop(QTcpSocket *socket,const QString &reason);
    void sample(bool force=false);
    void end(const QString &reason);
    QTcpServer m_server;
    QHash<QTcpSocket*,Peer> m_peers;
    QPointer<QTcpSocket> m_guest,m_pendingPeer;
    QPointer<TabModel> m_model;
    QPointer<TerminalSession> m_session;
    QTimer m_expiry,m_tick,m_auth;
    QByteArray m_token,m_hostNonce,m_guestNonce,m_lastPng;
    QImage m_screen;
    QString m_message,m_output,m_pending,m_pane;
    int m_nextPeer{};
    bool m_host{},m_authenticated{},m_drafts{},m_alternate{},m_paused{},m_history{};
};
}
