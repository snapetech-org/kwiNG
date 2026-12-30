// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <KSharedConfig>
#include <QObject>
#include <QStringList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace Kwi
{

class ClipboardHistoryStore final : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ClipboardHistoryStore)
    QML_UNCREATABLE("Clipboard history is managed by the application.")
    Q_PROPERTY(bool persistentEnabled READ persistentEnabled WRITE setPersistentEnabled NOTIFY persistentEnabledChanged)
    Q_PROPERTY(QStringList entries READ entries NOTIFY entriesChanged)

public:
    explicit ClipboardHistoryStore(QObject *parent = nullptr);
    explicit ClipboardHistoryStore(const QString &configFile, QObject *parent = nullptr);

    [[nodiscard]] bool persistentEnabled() const;
    void setPersistentEnabled(bool enabled);
    [[nodiscard]] QStringList entries() const;
    Q_INVOKABLE void addEntry(const QString &text);
    Q_INVOKABLE void clear();

Q_SIGNALS:
    void persistentEnabledChanged();
    void entriesChanged();

private:
    KSharedConfigPtr m_config;
};

}
