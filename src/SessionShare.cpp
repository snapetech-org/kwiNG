// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "SessionShare.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
namespace Kwi {
namespace {
constexpr qint64 MaxFrame=512*1024;
bool validDraft(const QString &text){return !text.isEmpty()&&text.size()<=2048&&!text.contains(QLatin1Char('\n'))&&!text.contains(QLatin1Char('\t'))&&WorkflowStore::validText(text);}
bool equal(const QByteArray &a,const QByteArray &b){
    if(a.size()!=64||b.size()!=64)return false;
    unsigned char delta=0;for(qsizetype i=0;i<a.size();++i)delta|=static_cast<unsigned char>(a[i]^b[i]);return delta==0;
}
QString sanitized(QString text){
    for(qsizetype i=0;i<text.size();++i){
        const auto c=text.at(i).unicode();
        if((c<32&&c!='\n'&&c!='\t')||(c>=127&&c<=159)||(c>=0x202a&&c<=0x202e)||(c>=0x2066&&c<=0x2069)||c==0x061c||c==0x200e||c==0x200f)text[i]=QChar(0xfffd);
    }
    return text;
}
}
SessionShare::SessionShare(QObject *parent):QObject(parent){
    m_expiry.setSingleShot(true);m_auth.setSingleShot(true);m_tick.setInterval(1000);
    connect(&m_expiry,&QTimer::timeout,this,[this]{end(i18n("Sharing invitation expired."));});
    connect(&m_auth,&QTimer::timeout,this,[this]{end(i18n("Peer authentication timed out."));});
    connect(&m_tick,&QTimer::timeout,this,&SessionShare::sample);
    connect(&m_server,&QTcpServer::newConnection,this,[this]{
        while(m_server.hasPendingConnections()){
            auto *socket=m_server.nextPendingConnection();
            if(m_socket||socket->peerAddress()!=QHostAddress::LocalHost){socket->abort();socket->deleteLater();continue;}
            useSocket(socket);m_auth.start(10000);
        }
    });
}
SessionShare::~SessionShare(){stop();}
bool SessionShare::eligible() const{
    return m_model&&m_session&&m_model->indexOf(m_session)>=0&&!m_session->privatePane()
        &&m_session->state()==Session::State::Running&&!m_session->alternateScreen();
}
bool SessionShare::host(TabModel *model,bool drafts,bool confirmed){
    if(!confirmed||!model||hosting()||joining())return false;
    m_model=model;m_session=model->currentSession();m_pane=model->currentPaneId();
    if(!eligible()||!m_server.listen(QHostAddress::LocalHost,0)){end(i18n("Select a running non-private normal-screen pane; local listener must be available."));return false;}
    QByteArray random(32,'\0');
    for(int i=0;i<32;i+=4){const auto value=QRandomGenerator::system()->generate();for(int j=0;j<4;++j)random[i+j]=char(value>>(j*8));}
    m_token=random.toHex();random.fill('\0');m_host=true;m_drafts=drafts;
    connect(m_session,&TerminalSession::privatePaneChanged,this,[this]{if(!eligible())end(i18n("Sharing revoked because the pane became private."));});
    connect(m_session,&Session::stateChanged,this,[this]{if(!eligible())end(i18n("Sharing revoked because the pane stopped."));});
    connect(m_session,&Session::alternateScreenChanged,this,[this]{if(!eligible())end(i18n("Sharing revoked when the alternate screen opened."));});
    connect(m_session,&QObject::destroyed,this,[this]{end(i18n("Shared pane closed."));});
    m_expiry.start(10*60*1000);m_tick.start();m_message=i18n("Waiting for one peer over localhost or your authenticated SSH tunnel. Expires in ten minutes.");Q_EMIT changed();return true;
}
bool SessionShare::join(int port,const QString &token,bool confirmed){
    if(!confirmed||hosting()||joining()||port<1||port>65535||!QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(token).hasMatch())return false;
    m_token=token.toLatin1();auto *socket=new QTcpSocket(this);useSocket(socket);
    connect(socket,&QTcpSocket::connected,this,[this]{
        send({{QStringLiteral("type"),QStringLiteral("hello")},{QStringLiteral("token"),QString::fromLatin1(m_token)}});
        m_token.fill('\0');m_token.clear();
    });
    socket->connectToHost(QHostAddress::LocalHost,static_cast<quint16>(port));m_auth.start(10000);
    m_message=i18n("Connecting to the local forwarding port…");Q_EMIT changed();return true;
}
void SessionShare::useSocket(QTcpSocket *socket){
    m_socket=socket;socket->setReadBufferSize(MaxFrame+1);
    connect(socket,&QTcpSocket::readyRead,this,&SessionShare::receive);
    connect(socket,&QTcpSocket::disconnected,this,[this]{end(i18n("Peer disconnected. Start a new invitation to share again."));});
    connect(socket,&QTcpSocket::errorOccurred,this,[this](QAbstractSocket::SocketError){end(i18n("Sharing transport failed. Check the local forwarding port and SSH tunnel."));});
}
bool SessionShare::send(const QVariantMap &frame){
    if(!m_socket)return false;
    const auto bytes=QJsonDocument(QJsonObject::fromVariantMap(frame)).toJson(QJsonDocument::Compact)+'\n';
    if(bytes.size()>MaxFrame||m_socket->bytesToWrite()+bytes.size()>MaxFrame){end(i18n("Peer is too slow or message exceeds the sharing bound."));return false;}
    return m_socket->write(bytes)==bytes.size();
}
void SessionShare::receive(){
    while(m_socket&&m_socket->canReadLine()){
        const auto line=m_socket->readLine(MaxFrame+1);
        if(line.size()>MaxFrame||!line.endsWith('\n')){end(i18n("Invalid sharing frame."));return;}
        const auto obj=QJsonDocument::fromJson(line).object();const auto type=obj.value(QStringLiteral("type")).toString();
        if(!m_authenticated){
            if(m_host&&type==QLatin1String("hello")&&eligible()&&equal(obj.value(QStringLiteral("token")).toString().toLatin1(),m_token)){
                m_token.fill('\0');m_token.clear();m_authenticated=true;m_auth.stop();m_server.close();
                if(!send({{QStringLiteral("type"),QStringLiteral("welcome")},{QStringLiteral("drafts"),m_drafts}}))return;
                m_message=i18n("Authenticated peer connected. Sharing recent text only.");sample();Q_EMIT changed();
            }else if(!m_host&&type==QLatin1String("welcome")){
                m_authenticated=true;m_drafts=obj.value(QStringLiteral("drafts")).toBool();m_auth.stop();m_expiry.start(10*60*1000);
                m_message=i18n("Connected through the local forwarding port. Recent text only.");Q_EMIT changed();
            }else{end(i18n("Invitation rejected."));return;}
        }else if(m_host&&type==QLatin1String("draft")&&m_drafts&&eligible()&&m_pending.isEmpty()){
            const auto draft=obj.value(QStringLiteral("text")).toString();
            if(!validDraft(draft)){end(i18n("Invalid peer draft."));return;}
            m_pending=draft;Q_EMIT changed();
        }else if(!m_host&&type==QLatin1String("output")){
            const auto text=obj.value(QStringLiteral("text")).toString();
            if(text.size()>128*1024){end(i18n("Peer output exceeds the sharing limit."));return;}
            m_output=sanitized(text);Q_EMIT changed();
        }else if(!m_host&&type==QLatin1String("decision")){
            m_message=obj.value(QStringLiteral("accepted")).toBool()?i18n("Host pasted the reviewed draft without Enter."):i18n("Host declined the draft.");Q_EMIT changed();
        }else{end(i18n("Unexpected sharing message."));return;}
    }
    if(m_socket&&m_socket->bytesAvailable()>=MaxFrame){end(i18n("Sharing frame exceeds the limit."));}
}
void SessionShare::sample(){
    if(!m_host)return;
    if(!eligible()){end(i18n("Sharing stopped because the selected pane is no longer eligible."));return;}
    if(!m_authenticated)return;
    bool complete=false;const auto text=sanitized(m_session->recentHistorySample(complete).right(64*1024));
    if(text==m_output)return;
    m_output=text;
    send({{QStringLiteral("type"),QStringLiteral("output")},{QStringLiteral("text"),text}});
    Q_EMIT changed();
}
bool SessionShare::suggest(const QString &draft){
    return !m_host&&m_authenticated&&m_drafts&&validDraft(draft)&&send({{QStringLiteral("type"),QStringLiteral("draft")},{QStringLiteral("text"),draft}});
}
bool SessionShare::approve(bool accepted){
    if(!m_host||!m_authenticated||m_pending.isEmpty())return false;
    const bool sent=accepted&&eligible()&&m_model->currentPaneId()==m_pane&&m_model->pasteDraft(m_pane,m_pending);
    m_pending.clear();send({{QStringLiteral("type"),QStringLiteral("decision")},{QStringLiteral("accepted"),sent}});
    m_message=sent?i18n("Approved draft pasted without Enter."):i18n("Draft declined or target changed.");Q_EMIT changed();return sent;
}
void SessionShare::end(const QString &reason){
    m_expiry.stop();m_tick.stop();m_auth.stop();m_server.close();
    if(m_socket){auto *socket=m_socket.data();m_socket.clear();socket->disconnect(this);socket->abort();socket->deleteLater();}
    if(m_session)m_session->disconnect(this);
    m_session.clear();m_model.clear();m_pane.clear();m_token.fill('\0');m_token.clear();m_pending.clear();m_output.clear();
    m_host=false;m_authenticated=false;m_drafts=false;m_message=reason;Q_EMIT changed();
}
void SessionShare::stop(){end(i18n("Sharing stopped. No transcript or invitation is saved."));}
}
