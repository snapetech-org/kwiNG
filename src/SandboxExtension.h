// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>
namespace Kwi {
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
    Q_INVOKABLE bool review(const QUrl &file);
    Q_INVOKABLE bool verifyPublisher(const QString &fingerprint,bool confirmed);
    Q_INVOKABLE bool run(const QString &revision,const QString &context,bool confirmed);
    Q_INVOKABLE void clear();
    static QVariantMap parseResult(const QByteArray &bytes);
Q_SIGNALS:
    void changed();
private:
    void finish(bool success);
    QProcess m_process;
    QTimer m_timeout;
    std::unique_ptr<QTemporaryDir> m_dir;
    QByteArray m_module,m_output;
    QString m_revision,m_message,m_draft,m_fingerprint,m_packageTitle;
    bool m_publisherVerified{};
    bool m_pending{},m_failed{};
};
}
