// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QFutureWatcher>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>
Q_MOC_INCLUDE("TabModel.h")
namespace Kwi {
class TabModel;
class ProfileSync : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString profile READ profile NOTIFY changed)
    Q_PROPERTY(QString conflict READ conflict NOTIFY changed)
    Q_PROPERTY(QVariantList choices READ choices NOTIFY changed)
public:
    struct Node {QString id;QStringList parents;QJsonObject document;QByteArray digest;};
    struct Scan {bool ok{};QString error;QMap<QString,Node> nodes;};
    struct Merge {bool ok{};QJsonObject document;QStringList conflicts;};
    explicit ProfileSync(QObject *parent=nullptr);
    ~ProfileSync() override;
    bool available() const;
    bool active() const{return m_active;}
    bool busy() const{return m_scanPending||m_writePending;}
    QString message() const{return m_message;}
    QString profile() const{return m_name;}
    QString conflict() const{return m_conflict;}
    QVariantList choices() const;
    static Merge merge(const QJsonObject &base,const QList<QJsonObject> &versions);
    static QStringList heads(const QMap<QString,Node> &graph);
    static QString commonAncestor(const QMap<QString,Node> &graph,const QStringList &ids);
    static Scan readGraph(const QString &directory,const QString &channel,const QString &name,QByteArray pass,QMap<QString,Node> cache={});
    static bool writeNode(const QString &directory,const QString &channel,const QString &name,const Node &node,QByteArray pass);
    Q_INVOKABLE bool start(TabModel *model,const QUrl &folder,const QString &channel,const QString &name,const QString &passphrase,bool confirmed);
    bool startManaged(TabModel *model,const QUrl &folder,const QString &channel,const QString &name,const QString &passphrase);
    Q_INVOKABLE void poll();
    Q_INVOKABLE bool resolve(const QString &choice,bool confirmed);
    Q_INVOKABLE void stop();
Q_SIGNALS: void changed();
private:
    void reviewGraph(Scan scan);
    void publish(const QJsonObject &document,const QStringList &parents,const QByteArray &expected);
    void commitLocal(const QJsonObject &document,const QByteArray &expected,const QString &id);
    void markConflict(const QByteArray &local,const QString &reason,const QStringList &heads);
    QString markerKey() const;
    QPointer<TabModel> m_model;
    QFutureWatcher<Scan> m_scan;
    QFutureWatcher<bool> m_write;
    QTimer m_timer;
    QByteArray m_pass,m_expected,m_conflictLocal;
    QJsonObject m_publishing;
    QMap<QString,Node> m_graph;
    QStringList m_heads;
    QString m_directory,m_channel,m_name,m_base,m_message,m_conflict,m_publishId;
    bool m_active{},m_scanPending{},m_writePending{};
};
}
