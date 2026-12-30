// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "ClipboardHistoryStore.h"
#include "ConfigSync_p.h"

#include <KConfigGroup>
#include <QFile>

namespace Kwi
{
namespace
{
constexpr qsizetype maximumEntries = 20;
constexpr qsizetype maximumEntryLength = 32768;

KConfigGroup historyGroup(const KSharedConfigPtr &config)
{
    return KConfigGroup{config, QStringLiteral("ClipboardHistory")};
}

void restrictConfigPermissions(const KSharedConfigPtr &config)
{
    if (config && !config->name().isEmpty()) {
        QFile::setPermissions(config->name(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
}

QStringList boundedEntries(const QStringList &entries)
{
    QStringList result;
    for (const auto &entry : entries) {
        if (entry.isEmpty() || entry.size() > maximumEntryLength || result.contains(entry)) {
            continue;
        }
        result.append(entry);
        if (result.size() == maximumEntries) {
            break;
        }
    }
    return result;
}
}

ClipboardHistoryStore::ClipboardHistoryStore(QObject *parent)
    : ClipboardHistoryStore{QStringLiteral("kwingclipboardhistoryrc"), parent}
{
}

ClipboardHistoryStore::ClipboardHistoryStore(const QString &configFile, QObject *parent)
    : QObject{parent}
    , m_config{KSharedConfig::openConfig(configFile, KConfig::NoGlobals)}
{
    auto group = historyGroup(m_config);
    const QStringList storedEntries = group.readEntry(QStringLiteral("Entries"), QStringList{});
    const QStringList safeEntries = persistentEnabled() ? boundedEntries(storedEntries) : QStringList{};
    if (storedEntries != safeEntries) {
        if (safeEntries.isEmpty()) {
            group.deleteEntry(QStringLiteral("Entries"));
        } else {
            group.writeEntry(QStringLiteral("Entries"), safeEntries);
        }
        const bool removed = syncConfig(*m_config);
        Q_UNUSED(removed);
    }
    if (persistentEnabled() && !safeEntries.isEmpty()) {
        restrictConfigPermissions(m_config);
    }
}

bool ClipboardHistoryStore::persistentEnabled() const
{
    return historyGroup(m_config).readEntry(QStringLiteral("SaveToDisk"), false);
}

void ClipboardHistoryStore::setPersistentEnabled(bool enabled)
{
    const bool previousEnabled = persistentEnabled();
    if (previousEnabled == enabled) {
        return;
    }

    auto group = historyGroup(m_config);
    const QStringList previousEntries = group.readEntry(QStringLiteral("Entries"), QStringList{});
    group.writeEntry(QStringLiteral("SaveToDisk"), enabled);
    if (!enabled) {
        group.deleteEntry(QStringLiteral("Entries"));
    }
    if (!syncConfig(*m_config)) {
        group.writeEntry(QStringLiteral("SaveToDisk"), previousEnabled);
        if (previousEntries.isEmpty()) {
            group.deleteEntry(QStringLiteral("Entries"));
        } else {
            group.writeEntry(QStringLiteral("Entries"), previousEntries);
        }
        const bool restored = syncConfig(*m_config);
        Q_UNUSED(restored);
        return;
    }

    restrictConfigPermissions(m_config);
    Q_EMIT persistentEnabledChanged();
    if (!enabled && !previousEntries.isEmpty()) {
        Q_EMIT entriesChanged();
    }
}

QStringList ClipboardHistoryStore::entries() const
{
    if (!persistentEnabled()) {
        return {};
    }
    return boundedEntries(historyGroup(m_config).readEntry(QStringLiteral("Entries"), QStringList{}));
}

void ClipboardHistoryStore::addEntry(const QString &text)
{
    if (!persistentEnabled() || text.isEmpty() || text.size() > maximumEntryLength) {
        return;
    }

    auto group = historyGroup(m_config);
    const QStringList previousEntries = entries();
    QStringList updatedEntries = previousEntries;
    updatedEntries.removeAll(text);
    updatedEntries.prepend(text);
    while (updatedEntries.size() > maximumEntries) {
        updatedEntries.removeLast();
    }
    if (updatedEntries == previousEntries) {
        return;
    }

    group.writeEntry(QStringLiteral("Entries"), updatedEntries);
    if (!syncConfig(*m_config)) {
        if (previousEntries.isEmpty()) {
            group.deleteEntry(QStringLiteral("Entries"));
        } else {
            group.writeEntry(QStringLiteral("Entries"), previousEntries);
        }
        const bool restored = syncConfig(*m_config);
        Q_UNUSED(restored);
        return;
    }

    restrictConfigPermissions(m_config);
    Q_EMIT entriesChanged();
}

void ClipboardHistoryStore::clear()
{
    auto group = historyGroup(m_config);
    const QStringList previousEntries = group.readEntry(QStringLiteral("Entries"), QStringList{});
    if (previousEntries.isEmpty()) {
        return;
    }

    group.deleteEntry(QStringLiteral("Entries"));
    if (!syncConfig(*m_config)) {
        group.writeEntry(QStringLiteral("Entries"), previousEntries);
        const bool restored = syncConfig(*m_config);
        Q_UNUSED(restored);
        return;
    }

    Q_EMIT entriesChanged();
}

}
