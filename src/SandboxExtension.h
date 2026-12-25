// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QObject>
#include <QProcess>
#include <QPointer>
#include <QFutureWatcher>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <QVariantList>
#include <QStringList>
#include <QSet>
Q_MOC_INCLUDE("TabModel.h")
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>
namespace Kwi {
class TabModel;
class SandboxExtension : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString revision READ revision NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString draft READ draft NOTIFY changed)
    Q_PROPERTY(bool signedPackage READ signedPackage NOTIFY changed)
    Q_PROPERTY(bool publisherVerified READ publisherVerified NOTIFY changed)
    Q_PROPERTY(QString publisherFingerprint READ publisherFingerprint NOTIFY changed)
    Q_PROPERTY(QString packageTitle READ packageTitle NOTIFY changed)
    Q_PROPERTY(QString packageId READ packageId NOTIFY changed)
    Q_PROPERTY(bool actionProtocol READ actionProtocol NOTIFY changed)
    Q_PROPERTY(int protocolVersion READ protocolVersion NOTIFY changed)
    Q_PROPERTY(QString boundPane READ boundPane NOTIFY changed)
    Q_PROPERTY(QString resultRevision READ resultRevision NOTIFY changed)
    Q_PROPERTY(QVariantList proposals READ proposals NOTIFY changed)
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed)
    Q_PROPERTY(QStringList installedPackages READ installedPackages NOTIFY changed)
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    Q_PROPERTY(QVariantMap registryInfo READ registryInfo NOTIFY changed)
    Q_PROPERTY(bool reviewedEnabled READ reviewedEnabled NOTIFY changed)
    Q_PROPERTY(bool catalogBusy READ catalogBusy NOTIFY catalogChanged)
    Q_PROPERTY(QVariantList catalog READ catalog NOTIFY catalogChanged)
    Q_PROPERTY(QString catalogStatus READ catalogStatus NOTIFY catalogChanged)
public:
    explicit SandboxExtension(QObject *parent=nullptr);
    ~SandboxExtension() override;
    bool available() const;
    bool busy() const{return m_pending;}
    QString revision() const{return m_revision;}
    QString message() const{return m_message;}
    QString draft() const{return m_draft;}
    bool signedPackage() const{return !m_fingerprint.isEmpty();}
    bool publisherVerified() const{return !signedPackage()||m_publisherVerified;}
    QString publisherFingerprint() const{return m_fingerprint;}
    QString packageTitle() const{return m_packageTitle;}
    QString packageId() const{return m_packageId;}
    bool actionProtocol() const{return m_protocolVersion>=2;}
    int protocolVersion() const{return m_protocolVersion;}
    QString boundPane() const{return m_boundPane;}
    QString resultRevision() const{return m_resultRevision;}
    QVariantList proposals() const{return m_proposals;}
    QVariantList facts() const{return m_facts;}
    QStringList installedPackages() const;
    bool installed() const;
    QVariantMap registryInfo() const{return m_registryInfo;}
    bool reviewedEnabled() const;
    bool catalogBusy() const{return m_catalogPending;}
    QVariantList catalog() const{return m_catalog;}
    QString catalogStatus() const{return m_catalogStatus;}
    Q_INVOKABLE bool scanCatalog(const QUrl &directory);
    Q_INVOKABLE bool reviewCatalogEntry(const QString &path,const QString &revision);
    Q_INVOKABLE void clearCatalog();
    Q_INVOKABLE bool setInstalledEnabled(const QString &revision,bool enabled,bool confirmed);
    Q_INVOKABLE bool rollbackInstalled(const QString &revision,const QString &previousRevision,bool confirmed);
    Q_INVOKABLE bool copyResultDraft(TabModel *model,const QString &resultRevision,bool confirmed);
    Q_INVOKABLE bool installReviewed(const QString &revision,bool confirmed);
    Q_INVOKABLE bool loadInstalled(const QString &id);
    Q_INVOKABLE bool removeInstalled(const QString &revision,bool confirmed);
    Q_INVOKABLE bool removeDamagedInstalled(const QString &id,bool confirmed);
    Q_INVOKABLE QString previewPaneContext(TabModel *model,const QString &pane,bool confirmed);
    Q_INVOKABLE bool applyProposal(TabModel *model,const QString &id,const QString &resultRevision,
                                   const QString &pane,bool confirmed);
    Q_INVOKABLE bool review(const QUrl &file);
    Q_INVOKABLE bool verifyPublisher(const QString &fingerprint,bool confirmed);
    Q_INVOKABLE bool run(const QString &revision,const QString &context,bool confirmed);
    Q_INVOKABLE bool runWithGrants(const QString &revision,const QString &context,const QStringList &grants,bool confirmed);
    Q_INVOKABLE QVariantMap previewPaneMetadata(TabModel *model,const QString &pane,bool confirmed) const;
    Q_INVOKABLE bool runForPane(TabModel *model,const QString &revision,const QString &context,const QStringList &grants,
                               const QString &pane,const QVariantMap &reviewedMetadata,bool confirmed);
    Q_INVOKABLE QVariantMap previewSavedState(const QString &revision,bool confirmed) const;
    Q_INVOKABLE bool clearSavedState(const QString &revision,const QString &stateRevision,bool confirmed);
    Q_INVOKABLE bool runWithState(TabModel *model,const QString &revision,const QString &context,const QStringList &grants,
                                  const QString &pane,const QVariantMap &metadata,const QString &stateRevision,bool includeState,bool confirmed);
    Q_INVOKABLE void clear();
    static QVariantMap parseResult(const QByteArray &bytes,bool actionProtocol=false);
    static QVariantMap parseVersionedResult(const QByteArray &bytes,int protocol);
Q_SIGNALS:
    void changed();
    void catalogChanged();
private:
    void finish(bool success);
    bool runInternal(const QString &revision,const QString &context,const QStringList &grants,
                     TabModel *model,const QString &pane,const QVariantMap &metadata,bool confirmed,
                     const QString &stateRevision={},bool includeState=false);
    bool replaceSavedState(const QString &stateRevision,const QString &value,bool requireEnabled);
    bool replaceSavedStorage(const QString &stateRevision,const QString &key,const QString &value,bool requireEnabled);
    bool reviewPackage(const QByteArray &bytes);
    void resetResult();
    void rememberRegistry(bool bound);
    bool mayUseReviewedPackage() const;
    QFutureWatcher<QVariantMap> m_catalogJob;
    QVariantList m_catalog;
    QString m_catalogStatus;
    bool m_catalogPending{},m_catalogDiscard{};
    QProcess m_process;
    QTimer m_timeout;
    std::unique_ptr<QTemporaryDir> m_dir;
    QByteArray m_module,m_output,m_packageBytes;
    QString m_revision,m_message,m_draft,m_fingerprint,m_packageTitle,m_packageId,m_resultRevision;
    QVariantList m_proposals,m_facts;
    QSet<QString> m_grants;
    QPointer<TabModel> m_boundModel;
    QString m_boundPane;
    QVariantMap m_registryInfo;
    QString m_registryGeneration,m_stateRevision;
    bool m_registryBound{};
    int m_protocolVersion{1};
    bool m_publisherVerified{};
    bool m_pending{},m_failed{};
};
}
