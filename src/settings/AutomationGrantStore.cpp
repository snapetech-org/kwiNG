// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "AutomationGrantStore.h"
#include "ConfigSync_p.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QUuid>

#include <algorithm>

namespace Kwi
{
namespace
{
QStringList supportedOperations()
{
    return {QStringLiteral("focusSession")};
}

QByteArray randomBytes(qsizetype count)
{
    QByteArray bytes(count, Qt::Uninitialized);
    auto *generator = QRandomGenerator::system();
    for (qsizetype offset = 0; offset < count; offset += qsizetype(sizeof(quint32))) {
        const quint32 value = generator->generate();
        const auto remaining = std::min<qsizetype>(sizeof(value), count - offset);
        std::copy_n(reinterpret_cast<const char *>(&value), remaining, bytes.data() + offset);
    }
    return bytes;
}

QByteArray tokenDigest(const QByteArray &salt, const QByteArray &token)
{
    QByteArray input{salt};
    input.append(token);
    return QCryptographicHash::hash(input, QCryptographicHash::Sha256);
}

bool constantTimeEqual(const QByteArray &left, const QByteArray &right)
{
    if (left.size() != right.size()) {
        return false;
    }
    unsigned char difference = 0;
    for (qsizetype i = 0; i < left.size(); ++i) {
        difference |= static_cast<unsigned char>(left.at(i) ^ right.at(i));
    }
    return difference == 0;
}
}

AutomationGrantStore::AutomationGrantStore(const QString &configFile, QObject *parent)
    : QObject{parent}
    , m_config{KSharedConfig::openConfig(configFile, KConfig::NoGlobals)}
    , m_watcher{KConfigWatcher::create(m_config)}
{
    connect(m_watcher.data(), &KConfigWatcher::configChanged, this, &AutomationGrantStore::grantsChanged);
}

QVariantList AutomationGrantStore::grants() const
{
    QVariantList result;
    const KConfigGroup root{m_config, QStringLiteral("AutomationGrants")};
    for (const auto &id : root.groupList()) {
        const KConfigGroup group{&root, id};
        result.append(QVariantMap{{QStringLiteral("id"), id},
                                  {QStringLiteral("name"), group.readEntry(QStringLiteral("Name"), QString{})},
                                  {QStringLiteral("operations"), group.readEntry(QStringLiteral("Operations"), QStringList{})}});
    }
    std::sort(result.begin(), result.end(), [](const QVariant &left, const QVariant &right) {
        return left.toMap().value(QStringLiteral("name")).toString().localeAwareCompare(right.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    return result;
}

QVariantMap AutomationGrantStore::createGrant(const QString &name, const QStringList &operations)
{
    const QString trimmedName = name.trimmed();
    if (trimmedName.isEmpty() || trimmedName.size() > 80) {
        return {{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("invalid_name")}};
    }
    if (operations.isEmpty() || operations.size() > 8) {
        return {{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("invalid_operations")}};
    }

    QStringList uniqueOperations;
    for (const auto &operation : operations) {
        if (!supportedOperations().contains(operation) || uniqueOperations.contains(operation)) {
            return {{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("invalid_operations")}};
        }
        uniqueOperations.append(operation);
    }
    uniqueOperations.sort();

    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QByteArray salt = randomBytes(16);
    const QString token = QStringLiteral("kwng_") + QString::fromLatin1(randomBytes(32).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    const KConfigGroup root{m_config, QStringLiteral("AutomationGrants")};
    KConfigGroup group{&root, id};
    constexpr auto notify = KConfig::Persistent | KConfig::Notify;
    group.writeEntry(QStringLiteral("Name"), trimmedName, notify);
    group.writeEntry(QStringLiteral("Operations"), uniqueOperations, notify);
    group.writeEntry(QStringLiteral("Salt"), QString::fromLatin1(salt.toHex()), notify);
    group.writeEntry(QStringLiteral("TokenHash"), QString::fromLatin1(tokenDigest(salt, token.toUtf8()).toHex()), notify);
    if (!syncConfig(*m_config)) {
        KConfigGroup{&root, id}.deleteGroup();
        const bool cleanupSucceeded = syncConfig(*m_config);
        Q_UNUSED(cleanupSucceeded);
        return {{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("storage_error")}};
    }

    Q_EMIT grantsChanged();
    return {{QStringLiteral("ok"), true}, {QStringLiteral("id"), id}, {QStringLiteral("token"), token}};
}

bool AutomationGrantStore::revokeGrant(const QString &id)
{
    if (QUuid{id}.isNull()) {
        return false;
    }
    const KConfigGroup root{m_config, QStringLiteral("AutomationGrants")};
    if (!root.hasGroup(id)) {
        return false;
    }
    KConfigGroup group{&root, id};
    const auto name = group.readEntry(QStringLiteral("Name"), QString{});
    const auto operations = group.readEntry(QStringLiteral("Operations"), QStringList{});
    const auto salt = group.readEntry(QStringLiteral("Salt"), QString{});
    const auto tokenHash = group.readEntry(QStringLiteral("TokenHash"), QString{});
    group.deleteGroup();
    if (!syncConfig(*m_config)) {
        KConfigGroup restored{&root, id};
        constexpr auto notify = KConfig::Persistent | KConfig::Notify;
        restored.writeEntry(QStringLiteral("Name"), name, notify);
        restored.writeEntry(QStringLiteral("Operations"), operations, notify);
        restored.writeEntry(QStringLiteral("Salt"), salt, notify);
        restored.writeEntry(QStringLiteral("TokenHash"), tokenHash, notify);
        const bool restoreSucceeded = syncConfig(*m_config);
        Q_UNUSED(restoreSucceeded);
        return false;
    }
    Q_EMIT grantsChanged();
    return true;
}

bool AutomationGrantStore::allows(const QString &token, const QString &operation) const
{
    if (token.size() < 16 || token.size() > 128 || !supportedOperations().contains(operation)) {
        return false;
    }
    const QByteArray tokenBytes = token.toUtf8();
    const KConfigGroup root{m_config, QStringLiteral("AutomationGrants")};
    for (const auto &id : root.groupList()) {
        const KConfigGroup group{&root, id};
        if (!group.readEntry(QStringLiteral("Operations"), QStringList{}).contains(operation)) {
            continue;
        }
        const QByteArray salt = QByteArray::fromHex(group.readEntry(QStringLiteral("Salt"), QString{}).toLatin1());
        const QByteArray expected = QByteArray::fromHex(group.readEntry(QStringLiteral("TokenHash"), QString{}).toLatin1());
        if (salt.size() == 16 && expected.size() == 32 && constantTimeEqual(expected, tokenDigest(salt, tokenBytes))) {
            return true;
        }
    }
    return false;
}

}
