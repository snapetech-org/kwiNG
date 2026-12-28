// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QPointer>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>
Q_MOC_INCLUDE("TabModel.h")
namespace Kwi {
class TabModel;
class TeamTransfer : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString preview READ preview NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString kind READ kind NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(bool incoming READ incoming NOTIFY changed)
    Q_PROPERTY(bool conflict READ conflict NOTIFY changed)
    Q_PROPERTY(QVariantList packages READ packages NOTIFY changed)
    Q_PROPERTY(QString folder READ folder NOTIFY changed)
public:
    explicit TeamTransfer(QObject *parent=nullptr);
    bool available() const;
    bool busy() const {return m_busy;}
    QString preview() const {return m_preview;}
    QString message() const {return m_message;}
    QString kind() const {return m_kind;}
    QString name() const {return m_name;}
    bool incoming() const {return m_incoming;}
    bool conflict() const {return m_review.value(QStringLiteral("conflict")).toBool();}
    QString folder() const {return m_folder;}
    QVariantList packages() const;
    Q_INVOKABLE bool watchFolder(const QUrl &folder);
    Q_INVOKABLE bool prepare(TabModel *model,const QString &kind,const QString &name,bool command,bool directory,bool container,bool appearance);
    Q_INVOKABLE bool exportEncrypted(const QUrl &file,const QString &passphrase,bool confirmed);
    Q_INVOKABLE bool openEncrypted(TabModel *model,const QUrl &file,const QString &passphrase);
    Q_INVOKABLE bool apply(bool replace,bool command,bool directory,bool container,bool appearance,bool confirmed);
    Q_INVOKABLE void clear();
Q_SIGNALS: void changed();
private:
    struct Result {bool ok{};QByteArray bytes;};
    static Result encrypt(const QByteArray &bytes,QByteArray passphrase,const QUrl &file);
    static Result decrypt(const QUrl &file,QByteArray passphrase);
    void unpack(QByteArray bytes);
    QFutureWatcher<Result> m_job;
    QFileSystemWatcher m_watch;
    QPointer<TabModel> m_model;
    QByteArray m_document,m_payload;
    QVariantMap m_review;
    QString m_preview,m_message,m_kind,m_name,m_folder;
    bool m_busy{},m_incoming{},m_discard{};
};
}
