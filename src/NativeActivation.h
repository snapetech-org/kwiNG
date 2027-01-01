// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QJsonObject>
#include <QList>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QObject>
#include <QStringList>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
namespace Kwi {
// Single-user native launch forwarding without requiring a desktop D-Bus daemon.
class NativeActivation : public QObject {
public:
    enum class Role { Primary, Secondary, Unavailable };
    explicit NativeActivation(QObject *parent=nullptr);
    Role prepare();
    int forward(const QStringList &arguments,const QString &directory);
    void setHandler(std::function<int(const QStringList &,const QString &)> handler){m_handler=std::move(handler);}
    [[nodiscard]] std::optional<QJsonObject> forwardAutomation(const QString &operation, const QString &sessionId = {},
                                                               const QString &type = {}, const QString &title = {}, const QString &detail = {},
                                                               const QString &clippingId = {});
    [[nodiscard]] std::optional<QJsonObject> subscribeAutomationSessions(QLocalSocket &socket);
    void publishAutomationEvent(const QJsonObject &event);
    void setAutomationHandler(std::function<QJsonObject(const QString &, const QString &, const QString &, const QString &,
                                                        const QString &, const QString &)> handler)
    {
        m_automationHandler = std::move(handler);
    }

private:
    void accept();
    QString m_name;
    std::unique_ptr<QLockFile> m_lock;
    QLocalServer m_server;
    std::function<int(const QStringList &,const QString &)> m_handler;
    std::function<QJsonObject(const QString &, const QString &, const QString &, const QString &, const QString &, const QString &)> m_automationHandler;
    QList<QLocalSocket *> m_sessionSubscribers;
};
}
