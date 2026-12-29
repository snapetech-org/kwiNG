// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once

#include <QMap>
#include <iterator>
#include <utility>
#include <QVariantMap>

namespace Kwi
{
// A strict, locale-independent cursor keeps page boundaries stable even when
// the filesystem or SFTP server streams entries in a different order.
class DirectoryPage
{
public:
    static constexpr int Capacity = 250;
    DirectoryPage(QString filter = {}, bool hidden = false, QString cursor = {}, bool previous = false)
        : m_filter(std::move(filter)), m_hidden(hidden), m_cursor(std::move(cursor)), m_previous(previous) {}

    void clear()
    {
        m_rows.clear();
        m_before = m_after = 0;
    }

    void add(const QString &name, bool directory, const QVariantMap &record)
    {
        if ((!m_hidden && name.startsWith(QLatin1Char('.'))) || !name.contains(m_filter, Qt::CaseInsensitive)) return;
        const QString key = (directory ? QStringLiteral("0") : QStringLiteral("1")) + name;
        if (!m_cursor.isEmpty() && (m_previous ? key >= m_cursor : key <= m_cursor)) {
            if (m_previous) ++m_after;
            else ++m_before;
            return;
        }
        m_rows.insert(key, record);
        if (m_rows.size() > Capacity) {
            if (m_previous) {
                m_rows.erase(m_rows.begin());
                ++m_before;
            } else {
                m_rows.erase(std::prev(m_rows.end()));
                ++m_after;
            }
        }
    }

    QVariantMap info() const
    {
        const auto first = m_rows.isEmpty() ? m_cursor : m_rows.firstKey();
        const auto last = m_rows.isEmpty() ? m_cursor : m_rows.lastKey();
        return {{QStringLiteral("first"), first}, {QStringLiteral("last"), last},
                {QStringLiteral("before"), m_before}, {QStringLiteral("after"), m_after},
                {QStringLiteral("total"), m_before + m_rows.size() + m_after},
                {QStringLiteral("filter"), m_filter}, {QStringLiteral("hidden"), m_hidden},
                {QStringLiteral("cursor"), m_cursor}, {QStringLiteral("previous"), m_previous}};
    }

    QVariantList entries() const
    {
        QVariantList list;
        list.reserve(m_rows.size());
        for (const auto &row : m_rows) list.append(row);
        return list;
    }
private:
    QString m_filter;
    bool m_hidden;
    QString m_cursor;
    bool m_previous;
    int m_before{}, m_after{};
    QMap<QString, QVariantMap> m_rows;
};
}
