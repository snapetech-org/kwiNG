// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>
Q_MOC_INCLUDE("TabModel.h")
namespace Kwi {
class TabModel;
class ProjectTools : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString mode READ mode NOTIFY changed)
    Q_PROPERTY(QVariantList extensions READ extensions NOTIFY changed)
    Q_PROPERTY(bool embeddedWebAvailable READ embeddedWebAvailable CONSTANT)
public:
    explicit ProjectTools(QObject *parent=nullptr);
    bool busy() const { return m_process.state()!=QProcess::NotRunning; }
    QVariantList rows() const { return m_rows; }
    QString message() const { return m_message; }
    QString mode() const { return m_mode; }
    QVariantList extensions() const;
    static QVariantList parseWorktrees(const QByteArray &data);
    static QVariantList parseWorkItems(const QByteArray &data,const QString &provider);
    static QVariantList parsePanes(const QByteArray &data);
    static QVariantList parseMuxSessions(const QByteArray &data,const QString &provider);
    static QVariantList parseExtension(const QByteArray &data);
    static QStringList cloudCommand(const QString &provider,const QString &target,const QString &group);
    static QStringList cloudInventoryCommand(const QString &provider,const QString &scope,const QString &group);
    static QStringList scopedCloudCommand(const QString &provider,const QString &scope,const QString &target,const QString &group);
    static QVariantList parseCloudInventory(const QByteArray &data,const QString &provider,bool *valid=nullptr);
    static QStringList cloudAccountsCommand(const QString &provider);
    static QStringList cloudDetailCommand(const QString &provider,const QString &scope,const QString &target,const QString &group);
    static QStringList kubeContainerCommand(const QString &scope,const QString &target,const QString &group,const QString &container,bool logs);
    static QVariantList parseCloudAccounts(const QByteArray &data,const QString &provider,bool *valid=nullptr);
    static QVariantList parseCloudDetail(const QByteArray &data,const QString &provider,const QString &target,bool *valid=nullptr);
    Q_INVOKABLE bool listCloudAccounts(const QString &provider,bool confirmed);
    Q_INVOKABLE bool inspectCloud(const QString &provider,const QString &scope,const QString &target,const QString &group,bool confirmed);
    Q_INVOKABLE bool readKubeLogs(const QString &scope,const QString &target,const QString &group,const QString &container,bool confirmed);
    Q_INVOKABLE QStringList previewKubeContainer(const QString &scope,const QString &target,const QString &group,const QString &container) const {
        return kubeContainerCommand(scope,target,group,container,false);
    }
    Q_INVOKABLE bool openKubeContainer(TabModel *model,const QString &scope,const QString &target,const QString &group,const QString &container,bool confirmed);
    Q_INVOKABLE QStringList previewCloud(const QString &provider,const QString &scope,const QString &target,const QString &group) const {
        return scopedCloudCommand(provider,scope,target,group);
    }
    Q_INVOKABLE bool listCloud(const QString &provider,const QString &scope,const QString &group,bool confirmed);
    Q_INVOKABLE bool openScopedCloud(TabModel *model,const QString &provider,const QString &scope,const QString &target,const QString &group,bool confirmed);
    Q_INVOKABLE bool inspect(const QUrl &folder);
    Q_INVOKABLE bool listWorkItems(const QString &path,const QString &provider,bool confirmed);
    Q_INVOKABLE bool returnToProject();
    Q_INVOKABLE bool openWorkItem(const QString &url,bool confirmed);
    Q_INVOKABLE bool mux();
    Q_INVOKABLE bool discoverMux(const QString &provider);
    Q_INVOKABLE bool focusMux(const QString &pane,bool confirmed);
    Q_INVOKABLE bool attachMux(TabModel *model,const QString &session,bool confirmed);
    Q_INVOKABLE bool openProject(TabModel *model,const QString &path,const QString &editor,bool confirmed);
    Q_INVOKABLE bool openCloud(TabModel *model,const QString &provider,const QString &target,const QString &group,bool confirmed);
    bool embeddedWebAvailable() const;
    Q_INVOKABLE QUrl cloudWebUrl(const QString &provider) const;
    Q_INVOKABLE QString cloudWebOrigin(const QString &provider,const QUrl &url) const;
    Q_INVOKABLE bool cloudWebNavigationAllowed(const QString &provider,const QUrl &url,bool mainFrame) const;
    Q_INVOKABLE bool openCloudWeb(const QString &provider,bool confirmed);
    Q_INVOKABLE QVariantList reviewExtension(const QUrl &file);
    Q_INVOKABLE bool installExtension(const QString &revision,bool confirmed);
    Q_INVOKABLE bool removeExtension(const QString &id,bool confirmed);
    Q_INVOKABLE bool invokeExtension(TabModel *model,const QString &extension,const QString &action,const QString &revision,bool confirmed);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearResults();
Q_SIGNALS: void changed();
private:
    bool start(const QString &binary,const QStringList &args,const QString &mode,const QString &cwd = {});
    bool reject(const QString &message);
    QProcess m_process;
    QTimer m_timeout;
    QByteArray m_bytes,m_review;
    QVariantList m_rows;
    QString m_message,m_mode,m_project,m_cloudTarget;
    bool m_aborted{};
};
}
