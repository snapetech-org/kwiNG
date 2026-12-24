// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#pragma once

#include "ProcessInfo_p.h"
#include "kwiterminal_export.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <optional>

class KProcess;

namespace Kwi
{
class HostCommandQuery;

struct SshMetadata {
    QString userName;
    QString hostName;
    QString originalHostName;
    int port{0};
    QString remoteCommand;

    bool operator==(const SshMetadata &) const = default;
};

struct SshConfigurationQuery {
    QStringList arguments;
    QString remoteCommand;
};

[[nodiscard]] KWI_TERMINAL_EXPORT std::optional<SshConfigurationQuery> sshConfigurationQuery(const QStringList &arguments);
[[nodiscard]] KWI_TERMINAL_EXPORT std::optional<SshMetadata> sshMetadata(const QByteArray &configuration, const QString &command);

class KWI_TERMINAL_EXPORT SshMetadataResolver final : public QObject
{
    Q_OBJECT

public:
    explicit SshMetadataResolver(QObject *parent = nullptr);
    ~SshMetadataResolver() override;

    void setProcess(const SshProcessInfo &process);
    [[nodiscard]] bool available() const;
    [[nodiscard]] const SshMetadata &info() const;

Q_SIGNALS:
    void changed();

private:
    void startQuery(const SshConfigurationQuery &command);
    void cancel();
    void readOutput(bool standardError);
    void complete(bool success, const QByteArray &output);

    SshProcessInfo m_process;
    SshMetadata m_info;
    QString m_remoteCommand;
    QPointer<KProcess> m_nativeQuery;
#ifndef KWI_NATIVE_PORTABLE_PTY
    QPointer<HostCommandQuery> m_hostQuery;
#endif
    QTimer m_deadline;
    QByteArray m_output;
    qsizetype m_errorBytes{0};
};
}
