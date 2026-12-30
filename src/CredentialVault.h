// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once

#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QtQmlIntegration/qqmlintegration.h>
#include <QByteArray>
Q_MOC_INCLUDE("TabModel.h")

class TabModelTest;
namespace Kwi
{
class TabModel;
class AccountProfileSync;
// Credentials are stored only in the selected OS keychain. The local index
// contains user-provided labels, never passwords or a duplicate secret store.
class CredentialVault : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString provider READ provider CONSTANT)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QStringList labels READ labels NOTIFY changed)
public:
    explicit CredentialVault(QObject *parent=nullptr);
    [[nodiscard]] bool available() const;
    [[nodiscard]] bool busy() const { return m_pending; }
    [[nodiscard]] QString provider() const;
    [[nodiscard]] QString message() const { return m_message; }
    [[nodiscard]] QStringList labels() const;
    static bool validLabel(const QString &name);
    static bool validSecret(const QString &secret);
    static bool eligible(TabModel *model,const QString &pane);
    Q_INVOKABLE bool store(const QString &label,const QString &secret,bool confirmed);
    Q_INVOKABLE bool remove(const QString &label,bool confirmed);
    Q_INVOKABLE bool paste(const QString &label,TabModel *model,const QString &pane,bool confirmed);
    Q_INVOKABLE bool loadForDraft(const QString &label,const QString &parameter,TabModel *model,const QString &pane,bool confirmed);
    Q_INVOKABLE void discardPaste();
Q_SIGNALS:
    void changed();
    void draftSecretReady(const QString &parameter,const QString &secret);
private:
    friend class ::TabModelTest;
    friend class AccountProfileSync;
    enum class Mode { Store, Remove, Read, DraftRead };
    enum class Failure { None, Missing, Denied, Cancelled, Locked, Unavailable, ProviderRejected, Failed };
    struct Result { bool ok{}; QByteArray secret; Failure failure{Failure::Failed}; };
    static QString failureMessage(Failure failure);
    static Result operate(Mode action,const QString &name,QByteArray secret);
    static Result operateScoped(Mode action,const QString &service,const QString &name,QByteArray secret,qsizetype maxBytes);
    bool begin(Mode action,const QString &name,QByteArray secret={});
    QFutureWatcher<Result> m_job;
    QString m_name,m_message,m_pane,m_parameter;
    QPointer<TabModel> m_model;
    Mode m_mode{Mode::Store};
    bool m_pending{};
};
}
