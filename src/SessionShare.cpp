// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "SessionShare.h"
#include "ShareFrame.h"
#include "Frame.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageAuthenticationCode>
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUuid>
namespace Kwi {
namespace {
constexpr qint64 MaxFrame=2*1024*1024;
constexpr int MaxPeers=8;
bool validDraft(const QString &text){return !text.isEmpty()&&text.size()<=2048&&!text.contains(QLatin1Char('\n'))&&!text.contains(QLatin1Char('\t'))&&WorkflowStore::validText(text);}
bool tokenValid(const QByteArray &s){return s.size()==64&&QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(QString::fromLatin1(s)).hasMatch();}
bool equal(const QByteArray &a,const QByteArray &b){
    if(a.size()!=64||b.size()!=64)return false;
    unsigned char delta=0;for(qsizetype i=0;i<a.size();++i)delta|=static_cast<unsigned char>(a[i]^b[i]);return delta==0;
}
QByteArray nonce(){
    QByteArray r(32,'\0');
    for(int i=0;i<32;i+=4){const auto v=QRandomGenerator::system()->generate();for(int j=0;j<4;++j)r[i+j]=char(v>>(j*8));}
    auto out=r.toHex();r.fill('\0');return out;
}
QByteArray proof(const QByteArray &key,const QByteArray &label,const QByteArray &host,const QByteArray &guest){
    const QByteArray data=label+':'+host+':'+guest;
    return QMessageAuthenticationCode::hash(data,key,QCryptographicHash::Sha256).toHex();
}
QString visibleText(const GhosttyQt::Frame &frame){
    QString text;
    for(const auto &row:frame.rows){
        QString line;
        for(const auto &cell:row){
            if(cell.width==0)continue;
            if(cell.flags&GhosttyQt::Invisible||cell.text.isEmpty())line+=QString(qBound(1,int(cell.width),2),QLatin1Char(' '));
            else line+=cell.text.left(64);
            if(text.size()+line.size()>65535)return text;
        }
        while(line.endsWith(QLatin1Char(' ')))line.chop(1);
        text+=line+QLatin1Char('\n');
    }
    return text;
}
QString sanitized(QString text){
    for(qsizetype i=0;i<text.size();++i){
        const auto c=text.at(i).unicode();
        if((c<32&&c!='\n'&&c!='\t')||(c>=127&&c<=159)||(c>=0x202a&&c<=0x202e)||(c>=0x2066&&c<=0x2069)||c==0x061c||c==0x200e||c==0x200f)text[i]=QChar(0xfffd);
    }
    return text;
}
QByteArray value(const QJsonObject &obj,const char *key){return obj.value(QString::fromLatin1(key)).toString().toLatin1();}
}
SessionShare::SessionShare(QObject *parent):QObject(parent){
    m_expiry.setSingleShot(true);m_auth.setSingleShot(true);m_tick.setInterval(500);
    connect(&m_expiry,&QTimer::timeout,this,[this]{end(i18n("Sharing session expired."));});
    connect(&m_auth,&QTimer::timeout,this,[this]{end(i18n("Peer authentication timed out."));});
    connect(&m_tick,&QTimer::timeout,this,[this]{sample();});
    connect(&m_server,&QTcpServer::newConnection,this,[this]{
        while(m_server.hasPendingConnections()){
            auto *socket=m_server.nextPendingConnection();
            if(!m_host||m_paused||m_token.isEmpty()||m_peers.size()>=MaxPeers||socket->peerAddress()!=QHostAddress::LocalHost){socket->abort();socket->deleteLater();continue;}
            Peer peer;peer.challenge=nonce();m_peers.insert(socket,peer);listenSocket(socket);
            send(socket,{{QStringLiteral("type"),QStringLiteral("challenge")},{QStringLiteral("nonce"),QString::fromLatin1(peer.challenge)}});
            QTimer::singleShot(10000,socket,[this,socket]{if(m_peers.contains(socket)&&!m_peers.value(socket).authenticated)drop(socket,i18n("Unauthenticated peer timed out."));});
        }
    });
}
SessionShare::~SessionShare(){stop();}
int SessionShare::peerCount() const{
    int count=0;for(const auto &peer:m_peers)if(peer.authenticated)++count;return count;
}
QVariantList SessionShare::peers() const{
    QVariantList rows;
    for(const auto &peer:m_peers)if(peer.authenticated)rows.append(QVariantMap{{QStringLiteral("id"),peer.id},{QStringLiteral("label"),peer.label},{QStringLiteral("drafts"),peer.drafts}});
    return rows;
}
QString SessionShare::pendingPeer() const{return m_pendingPeer?m_peers.value(m_pendingPeer.data()).label:QString{};}
bool SessionShare::eligible() const{
    return m_model&&m_session&&m_model->indexOf(m_session)>=0&&!m_session->privatePane()&&!m_session->privilegeBoundary()
        &&m_session->state()==Session::State::Running&&(m_alternate||!m_session->alternateScreen());
}
bool SessionShare::host(TabModel *model,bool drafts,bool confirmed){return hostGraphical(model,drafts,false,confirmed);}
bool SessionShare::hostGraphical(TabModel *model,bool drafts,bool alternate,bool confirmed){return hostWithScope(model,drafts,alternate,true,confirmed);}
bool SessionShare::hostWithScope(TabModel *model,bool drafts,bool alternate,bool history,bool confirmed){
    if(!confirmed||!model||hosting()||joining())return false;
    m_model=model;m_session=model->currentSession();m_pane=model->currentPaneId();m_alternate=alternate;m_history=history;
    if(!eligible()||!m_server.listen(QHostAddress::LocalHost,0)){end(i18n("Select a running non-private eligible pane; local listener must be available."));return false;}
    m_host=true;m_drafts=drafts;m_nextPeer=0;
    connect(m_session, &TerminalSession::privilegeEntered, this, [this] {
        end(i18n("Sharing stopped because the pane changed privileges."));
    });
    connect(m_session,&TerminalSession::privilegeChanged,this,[this]{
        if(!eligible())end(i18n("Sharing stopped because the pane changed privileges."));
        else if(!m_pending.isEmpty())approve(false);
    });
    connect(m_session,&TerminalSession::privatePaneChanged,this,[this]{if(!eligible())end(i18n("Sharing revoked because the pane became private."));});
    connect(m_session,&Session::stateChanged,this,[this]{if(!eligible())end(i18n("Sharing revoked because the pane stopped."));});
    connect(m_session,&Session::alternateScreenChanged,this,[this]{if(!eligible())end(i18n("Sharing revoked when an unapproved alternate screen opened."));});
    connect(m_session,&QObject::destroyed,this,[this]{end(i18n("Shared pane closed."));});
    m_expiry.start(10*60*1000);m_tick.start();return inviteNext();
}
bool SessionShare::inviteNext(){
    if(!m_host||m_paused||!eligible()||peerCount()>=MaxPeers)return false;
    m_token.fill('\0');m_token=nonce();
    m_message=i18n("One new invitation available. Existing guests remain connected; session expires ten minutes after starting.");
    Q_EMIT changed();return true;
}
bool SessionShare::setGuestDrafts(const QString &id,bool allowed,bool confirmed){
    if(!confirmed||!m_host||!eligible()||m_paused)return false;
    for(auto it=m_peers.begin();it!=m_peers.end();++it){
        if(!it->authenticated||it->id!=id)continue;
        auto *socket=it.key();it->drafts=allowed;
        if(!allowed&&m_pendingPeer==socket){m_pending.clear();m_pendingPeer.clear();
            if(!send(socket,{{QStringLiteral("type"),QStringLiteral("decision")},{QStringLiteral("accepted"),false}}))return false;}
        const bool ok=send(socket,{{QStringLiteral("type"),QStringLiteral("permissions")},{QStringLiteral("drafts"),allowed}});
        if(ok)m_message=allowed?i18n("This guest may suggest drafts. Every paste still requires host approval."):i18n("This guest is now view-only.");
        Q_EMIT changed();return ok;
    }
    return false;
}
bool SessionShare::setPaused(bool paused,bool confirmed){
    if(!confirmed||!m_host||!eligible()||paused==m_paused)return false;
    m_paused=paused;
    if(paused){
        // No retained history after resuming: it could contain paused output.
        // The current viewport may still contain it, so resume requires review.
        m_history=false;m_token.fill('\0');m_token.clear();
        if(m_pendingPeer){auto *socket=m_pendingPeer.data();m_pending.clear();m_pendingPeer.clear();
            send(socket,{{QStringLiteral("type"),QStringLiteral("decision")},{QStringLiteral("accepted"),false}});}
        m_output.clear();m_screen={};m_lastPng.clear();
    }
    const auto sockets=m_peers.keys();
    for(auto *socket:sockets){
        if(!m_peers.contains(socket))continue;
        if(!m_peers.value(socket).authenticated){if(paused)drop(socket,i18n("Invitation cancelled by pause."));continue;}
        send(socket,{{QStringLiteral("type"),QStringLiteral("pause")},{QStringLiteral("paused"),paused}});
    }
    m_message=paused?i18n("Sharing paused. No new screen or text is sent. Resume will share only the current viewport."):i18n("Sharing resumed with viewport-only text; retained history is no longer sent.");
    if(!paused)sample(true);
    Q_EMIT changed();return true;
}
bool SessionShare::revoke(const QString &id){
    if(!m_host)return false;
    for(auto it=m_peers.cbegin();it!=m_peers.cend();++it)if(it->authenticated&&it->id==id){auto *socket=it.key();drop(socket,i18n("A guest's access was revoked."));return true;}
    return false;
}
bool SessionShare::join(int port,const QString &token,bool confirmed){
    if(!confirmed||hosting()||joining()||port<1||port>65535||!tokenValid(token.toLatin1()))return false;
    m_token=token.toLatin1();auto *socket=new QTcpSocket(this);m_guest=socket;listenSocket(socket);
    socket->connectToHost(QHostAddress::LocalHost,static_cast<quint16>(port));m_auth.start(10000);
    m_message=i18n("Connecting to the verified local forwarding port…");Q_EMIT changed();return true;
}
void SessionShare::listenSocket(QTcpSocket *socket){
    socket->setReadBufferSize(MaxFrame+1);
    connect(socket,&QTcpSocket::readyRead,this,[this,socket]{receive(socket);});
    connect(socket,&QTcpSocket::disconnected,this,[this,socket]{drop(socket,i18n("A sharing peer disconnected."));});
    connect(socket,&QTcpSocket::errorOccurred,this,[this,socket](QAbstractSocket::SocketError){drop(socket,i18n("Sharing transport failed."));});
}
bool SessionShare::send(QTcpSocket *socket,const QVariantMap &frame){
    if(!socket)return false;
    const auto bytes=QJsonDocument(QJsonObject::fromVariantMap(frame)).toJson(QJsonDocument::Compact)+'\n';
    if(bytes.size()>MaxFrame||socket->bytesToWrite()+bytes.size()>MaxFrame||socket->write(bytes)!=bytes.size()){
        drop(socket,i18n("A peer was too slow or a frame exceeded its limit."));return false;
    }
    return true;
}
void SessionShare::receive(QTcpSocket *socket){
    while((m_host?m_peers.contains(socket):m_guest==socket)&&socket->canReadLine()){
        const auto line=socket->readLine(MaxFrame+1);
        if(line.size()>MaxFrame||!line.endsWith('\n')){drop(socket,i18n("Invalid sharing frame."));return;}
        const auto obj=QJsonDocument::fromJson(line).object();const auto type=obj.value(QStringLiteral("type")).toString();
        if(m_host){
            if(!m_peers.value(socket).authenticated){
                const auto challenge=m_peers.value(socket).challenge,remote=value(obj,"nonce");
                if(type!=QLatin1String("hello")||m_paused||!eligible()||m_token.isEmpty()||!tokenValid(remote)
                    ||!equal(value(obj,"proof"),proof(m_token,"join/v2",challenge,remote))){
                    drop(socket,i18n("Invitation rejected."));return;
                }
                const auto response=proof(m_token,"host/v2",challenge,remote);
                m_token.fill('\0');m_token.clear();
                auto &peer=m_peers[socket];peer.authenticated=true;peer.drafts=m_drafts;peer.id=QUuid::createUuid().toString(QUuid::WithoutBraces);peer.label=i18n("Guest %1",++m_nextPeer);peer.challenge.clear();
                if(!send(socket,{{QStringLiteral("type"),QStringLiteral("welcome")},{QStringLiteral("proof"),QString::fromLatin1(response)},{QStringLiteral("drafts"),peer.drafts}}))return;
                m_message=i18n("%1 authenticated guests. Share another one-time invitation or revoke individual guests.",peerCount());
                sample(true);Q_EMIT changed();
            }else if(type==QLatin1String("draft")){
                if(m_paused||!m_peers.value(socket).drafts||!eligible()){
                    send(socket,{{QStringLiteral("type"),QStringLiteral("decision")},{QStringLiteral("accepted"),false}});continue;
                }
                const auto draft=obj.value(QStringLiteral("text")).toString();
                if(!validDraft(draft)){drop(socket,i18n("Invalid peer draft."));return;}
                if(!m_pending.isEmpty()){
                    send(socket,{{QStringLiteral("type"),QStringLiteral("decision")},{QStringLiteral("accepted"),false}});continue;
                }
                m_pending=draft;m_pendingPeer=socket;Q_EMIT changed();
            }else{drop(socket,i18n("Unexpected guest message."));return;}
        }else if(!m_authenticated){
            if(type==QLatin1String("challenge")&&m_hostNonce.isEmpty()&&tokenValid(value(obj,"nonce"))){
                m_hostNonce=value(obj,"nonce");m_guestNonce=nonce();
                if(!send(socket,{{QStringLiteral("type"),QStringLiteral("hello")},{QStringLiteral("nonce"),QString::fromLatin1(m_guestNonce)},
                        {QStringLiteral("proof"),QString::fromLatin1(proof(m_token,"join/v2",m_hostNonce,m_guestNonce))}}))return;
            }else if(type==QLatin1String("welcome")&&!m_hostNonce.isEmpty()&&tokenValid(m_guestNonce)
                &&equal(value(obj,"proof"),proof(m_token,"host/v2",m_hostNonce,m_guestNonce))){
                m_token.fill('\0');m_token.clear();m_hostNonce.clear();m_guestNonce.clear();
                m_authenticated=true;m_drafts=obj.value(QStringLiteral("drafts")).toBool();m_auth.stop();m_expiry.start(10*60*1000);
                m_message=i18n("Authenticated host. Read-only graphical terminal stream.");Q_EMIT changed();
            }else{drop(socket,i18n("Host proof or invitation rejected."));return;}
        }else if(type==QLatin1String("permissions")&&obj.value(QStringLiteral("drafts")).isBool()){
            m_drafts=obj.value(QStringLiteral("drafts")).toBool();
            m_message=m_drafts?i18n("Host allows draft suggestions for review."):i18n("Host changed your access to view-only.");Q_EMIT changed();
        }else if(type==QLatin1String("pause")&&obj.value(QStringLiteral("paused")).isBool()){
            m_paused=obj.value(QStringLiteral("paused")).toBool();m_output.clear();m_screen={};
            m_message=m_paused?i18n("Host paused the stream."):i18n("Host resumed the current viewport.");Q_EMIT changed();
        }else if(type==QLatin1String("output")&&!m_paused){
            const auto text=obj.value(QStringLiteral("text")).toString();
            const auto encoded=value(obj,"png");
            if(text.size()>128*1024||encoded.size()>1024*1024){drop(socket,i18n("Peer output exceeds the sharing limit."));return;}
            QImage image;
            if(!encoded.isEmpty()){
                const auto png=QByteArray::fromBase64(encoded,QByteArray::AbortOnBase64DecodingErrors);
                image=decodeSharedFrame(png);
                if(image.isNull()){drop(socket,i18n("Peer supplied an invalid graphical frame."));return;}
            }
            m_output=sanitized(text);m_screen=image;Q_EMIT changed();
        }else if(type==QLatin1String("decision")){
            m_message=obj.value(QStringLiteral("accepted")).toBool()?i18n("Host pasted the reviewed draft without Enter."):i18n("Host declined the draft or another draft is pending.");Q_EMIT changed();
        }else{drop(socket,i18n("Unexpected sharing message."));return;}
    }
    if((m_host?m_peers.contains(socket):m_guest==socket)&&socket->bytesAvailable()>=MaxFrame)drop(socket,i18n("Sharing frame exceeds the limit."));
}
void SessionShare::sample(bool force){
    if(!m_host)return;
    if(!eligible()){end(i18n("Sharing stopped because the selected pane is no longer eligible."));return;}
    if(m_paused||!peerCount())return;
    GhosttyQt::Frame frame;QImage image;
    const bool snap=m_session->snapshot(frame);
    if(snap)image=renderSharedFrame(frame);
    bool complete=false;
    const QString text=sanitized(m_history?m_session->recentHistorySample(complete).right(64*1024):(snap?visibleText(frame):QString{}));
    const auto png=encodeSharedFrame(image);
    if(!force&&text==m_output&&png==m_lastPng)return;
    m_output=text;m_lastPng=png;m_screen=png.isEmpty()?QImage{}:image;
    const QVariantMap data{{QStringLiteral("type"),QStringLiteral("output")},{QStringLiteral("text"),text},{QStringLiteral("png"),QString::fromLatin1(png.toBase64())}};
    const auto sockets=m_peers.keys();
    for(auto *socket:sockets)if(m_peers.contains(socket)&&m_peers.value(socket).authenticated)send(socket,data);
    Q_EMIT changed();
}
bool SessionShare::suggest(const QString &draft){
    return !m_host&&m_authenticated&&!m_paused&&m_drafts&&validDraft(draft)&&send(m_guest,{{QStringLiteral("type"),QStringLiteral("draft")},{QStringLiteral("text"),draft}});
}
bool SessionShare::approve(bool accepted){
    if(!m_host||!m_pendingPeer||m_pending.isEmpty())return false;
    auto *socket=m_pendingPeer.data();
    const bool sent=accepted&&!m_paused&&m_peers.value(socket).authenticated&&m_peers.value(socket).drafts&&eligible()&&m_model->currentPaneId()==m_pane&&m_model->pasteDraft(m_pane,m_pending);
    m_pending.clear();m_pendingPeer.clear();send(socket,{{QStringLiteral("type"),QStringLiteral("decision")},{QStringLiteral("accepted"),sent}});
    m_message=sent?i18n("Approved draft pasted without Enter."):i18n("Draft declined or target changed.");Q_EMIT changed();return sent;
}
void SessionShare::drop(QTcpSocket *socket,const QString &reason){
    if(!socket)return;
    if(!m_host){if(m_guest==socket)end(reason);return;}
    if(!m_peers.remove(socket))return;
    if(m_pendingPeer==socket){m_pendingPeer.clear();m_pending.clear();}
    socket->disconnect(this);socket->abort();socket->deleteLater();
    m_message=reason;Q_EMIT changed();
}
void SessionShare::end(const QString &reason){
    m_expiry.stop();m_tick.stop();m_auth.stop();m_server.close();
    for(auto *socket:m_peers.keys()){socket->disconnect(this);socket->abort();socket->deleteLater();}
    m_peers.clear();
    if(m_guest){auto *socket=m_guest.data();m_guest.clear();socket->disconnect(this);socket->abort();socket->deleteLater();}
    if(m_session)m_session->disconnect(this);
    m_session.clear();m_model.clear();m_pane.clear();m_token.fill('\0');m_token.clear();m_hostNonce.clear();m_guestNonce.clear();
    m_pendingPeer.clear();m_pending.clear();m_output.clear();m_lastPng.clear();m_screen={};
    m_host=false;m_authenticated=false;m_drafts=false;m_alternate=false;m_paused=false;m_history=false;m_message=reason;Q_EMIT changed();
}
void SessionShare::stop(){end(i18n("Sharing stopped. No transcript or invitation is saved."));}
}
