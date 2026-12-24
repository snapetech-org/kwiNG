// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "ProfileSync.h"
#include "CredentialVault.h"
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QTimer>
#include <memory>
#include <QtQmlIntegration/qqmlintegration.h>
Q_MOC_INCLUDE("TabModel.h")
class QLockFile;
namespace Kwi {
class AccountProfileSync : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool keychainBusy READ keychainBusy NOTIFY changed)
    Q_PROPERTY(bool keychainAvailable READ keychainAvailable CONSTANT)
    Q_PROPERTY(bool remembered READ remembered NOTIFY changed)
    Q_PROPERTY(bool canResetSavedPreference READ canResetSavedPreference NOTIFY changed)
    Q_PROPERTY(bool autoReconnectEnabled READ autoReconnectEnabled NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY changed)
public:
    explicit AccountProfileSync(QObject *parent=nullptr);
    ~AccountProfileSync() override;
    bool available() const;
    bool active() const{return m_active;}
    bool busy() const{return m_phase!=Phase::Idle||m_stopping||m_credentialPending;}
    QString message() const{return m_message;}
    QVariantList profiles() const;
    static QString channelFor(const QString &name,const QByteArray &routingKey);
    Q_INVOKABLE QString newRecoveryPassphrase() const;
    Q_INVOKABLE bool start(TabModel *model,const QString &origin,const QString &account,const QString &token,const QString &passphrase,bool confirmed);
    bool keychainBusy() const{return m_credentialPending;}
    bool keychainAvailable() const;
    bool remembered() const;
    bool canResetSavedPreference() const{return m_removeFailed&&!busy()&&!active()&&remembered();}
    bool autoReconnectEnabled() const;
    Q_INVOKABLE bool connectAccount(TabModel *model,const QString &origin,const QString &account,const QString &token,const QString &passphrase,bool confirmed,bool remember);
    Q_INVOKABLE bool resumeRemembered(TabModel *model,bool confirmed);
    Q_INVOKABLE bool forgetRemembered(bool confirmed);
    Q_INVOKABLE bool resetSavedPreference(bool confirmed);
    Q_INVOKABLE void poll();
    Q_INVOKABLE bool choose(const QString &name,const QString &revision,bool confirmed);
    Q_INVOKABLE void stop();
Q_SIGNALS:
    void changed();
private:
    friend class ::TabModelTest;
    struct SavedAccount { QString origin,account; QByteArray token,pass; };
    static QByteArray encodeSavedAccount(const SavedAccount &record);
    static bool decodeSavedAccount(const QByteArray &bytes,SavedAccount &record);
    enum class CredentialMode {Store,Read,Remove};
    void credentialOperation(CredentialMode mode,QByteArray secret={});
    void credentialFinished();
    void saveRemembered();
    void disableAutostart();
    QFutureWatcher<CredentialVault::Result> m_credentialJob;
    QPointer<TabModel> m_resumeModel;
    CredentialMode m_credentialMode{CredentialMode::Read};
    bool m_credentialPending{},m_rememberAfterAuth{},m_resumeAfterAuth{},m_removeFailed{};
    QString m_origin,m_account;
    enum class Phase {Idle,Index,Download,Catalog,Profiles,Upload,Resolution};
    struct Entry {QString digest; qint64 size{};};
    struct Catalog {bool ok{};QString error;QMap<QString,QString> channels;QMap<QString,QMap<QString,ProfileSync::Node>> graphs;};
    static Catalog readCatalog(const QString &directory,QByteArray pass,QByteArray routingKey,Catalog previous);
    void request(Phase phase,const QString &name={},const QByteArray &payload={});
    void received(QNetworkReply *reply);
    void fetchNext();
    void scanCatalog();
    void catalogReady();
    void processNext();
    void childChanged(ProfileSync *child);
    void uploadNext();
    void failed(const QString &reason);
    void finishStop();
    bool saveReceipts();
    bool loadReceipts();
    QByteArray localBytes(const QString &name) const;
    QPointer<TabModel> m_model;
    QNetworkAccessManager *m_network{}; // allocated only for an explicitly started network request
    QPointer<QNetworkReply> m_reply;
    QTimer m_timer;
    QFutureWatcher<Catalog> m_scan;
    QMap<QString,ProfileSync*> m_children;
    QPointer<ProfileSync> m_current;
    QStringList m_pending;
    QMap<QString,Entry> m_remote;
    QMap<QString,QString> m_receipts;
    Catalog m_catalog;
    std::unique_ptr<QLockFile> m_lock;
    QUrl m_url;
    QByteArray m_token,m_pass,m_routingKey,m_body;
    QString m_directory,m_name,m_sentDigest,m_message;
    Phase m_phase{Phase::Idle};
    bool m_active{},m_stopping{},m_oversized{},m_catalogPending{};
};
}
