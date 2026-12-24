// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>
namespace Kwi
{
class SshAgent : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantList identities READ identities NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    explicit SshAgent(QObject *parent = nullptr);
    ~SshAgent() override;
    [[nodiscard]] bool available() const;
    [[nodiscard]] bool busy() const { return m_process.state() != QProcess::NotRunning; }
    [[nodiscard]] QVariantList identities() const { return m_identities; }
    [[nodiscard]] QString message() const { return m_message; }
    [[nodiscard]] static QVariantList parse(const QByteArray &bytes);
    [[nodiscard]] static QStringList command(const QString &mode, const QUrl &file, int lifetime, bool confirmEach, bool confirmed);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void cancel();
Q_SIGNALS:
    void changed();
private:
    QProcess m_process;
    QTimer m_timeout;
    QByteArray m_bytes;
    QVariantList m_identities;
    QString m_message;
    bool m_aborted{};
};
}
