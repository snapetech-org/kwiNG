// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace Kwi
{
class ConsoleProbe : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY changed)
    Q_PROPERTY(QVariantList zellijSessions READ zellijSessions NOTIFY changed)
    Q_PROPERTY(bool previewReady READ previewReady NOTIFY changed)
    Q_PROPERTY(QString previewText READ previewText NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    explicit ConsoleProbe(QObject *parent = nullptr);
    [[nodiscard]] bool busy() const { return m_busy; }
    [[nodiscard]] QVariantList sessions() const { return m_sessions; }
    [[nodiscard]] QVariantList zellijSessions() const { return m_zellijSessions; }
    [[nodiscard]] bool previewReady() const { return m_previewReady; }
    [[nodiscard]] QString previewText() const { return m_previewText; }
    [[nodiscard]] QString message() const { return m_message; }
    Q_INVOKABLE void discoverTmux();
    Q_INVOKABLE void discoverZellij();
    Q_INVOKABLE void previewTmuxSession(const QString &name);
    Q_INVOKABLE void previewZellijSession(const QString &name);
    Q_INVOKABLE void clearPreview();
    Q_INVOKABLE void cancel();
Q_SIGNALS:
    void changed();
private:
    QProcess m_process;
    QTimer m_timeout;
    QByteArray m_bytes;
    QVariantList m_sessions;
    QVariantList m_zellijSessions;
    QString m_previewText;
    QString m_message;
    bool m_busy{};
    bool m_aborted{};
    bool m_zellijProbe{};
    bool m_tmuxPreviewProbe{};
    bool m_zellijPreviewProbe{};
    bool m_previewReady{};
};
}
