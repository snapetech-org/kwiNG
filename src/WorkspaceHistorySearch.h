// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>
#include <vector>

Q_MOC_INCLUDE("WindowManager.h")
Q_MOC_INCLUDE("TabModel.h")

namespace Kwi {
class WindowManager;
class TabModel;
class TerminalSession;

// Independent, cancellable live search for each dialog. The native search
// owns the match anchors; no copied scrollback, disk index or persistent query.
class WorkspaceHistorySearch : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool started READ started NOTIFY changed)
    Q_PROPERTY(int completed READ completed NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
    Q_PROPERTY(int excluded READ excluded NOTIFY changed)
    Q_PROPERTY(int failed READ failed NOTIFY changed)
    Q_PROPERTY(int limited READ limited NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantList hits READ hits NOTIFY changed)
public:
    explicit WorkspaceHistorySearch(QObject *parent = nullptr);
    ~WorkspaceHistorySearch() override;
    bool busy() const;
    bool started() const { return m_started; }
    int completed() const;
    int total() const;
    int excluded() const;
    int failed() const;
    int limited() const;
    QVariantList hits() const;
    QString error() const { return m_error; }

    Q_INVOKABLE bool start(Kwi::WindowManager *manager, Kwi::TabModel *scope, bool allWindows, const QString &query);
    Q_INVOKABLE bool startFiltered(Kwi::WindowManager *manager, Kwi::TabModel *scope, bool allWindows, const QString &query, bool regex, bool caseSensitive, bool wholeWord);
    Q_INVOKABLE bool startCommandFiltered(Kwi::WindowManager *manager, Kwi::TabModel *scope, bool allWindows, const QString &query, bool regex, bool caseSensitive, bool wholeWord);
    Q_INVOKABLE bool startCommandRangeFiltered(Kwi::WindowManager *manager, Kwi::TabModel *scope, bool allWindows, const QString &query, bool regex, bool caseSensitive, bool wholeWord, int commandOrdinal);
    Q_INVOKABLE QString preview(const QString &id, int index) const;
    Q_INVOKABLE bool selectIndex(const QString &id, int index);
    Q_INVOKABLE void cancel();
    // Select the exact newest/oldest native match. A dirty, removed, private
    // or alternate-screen pane is refused, not navigated to an approximate hit.
    Q_INVOKABLE bool selectMatch(const QString &id, bool newest);
Q_SIGNALS:
    void changed();
private:
    struct Entry;
    bool begin(WindowManager *manager, TabModel *scope, bool allWindows, const QString &query);
    void advance();
    void discard(Entry &entry);
    void schedule();
    QTimer m_timer;
    QPointer<WindowManager> m_manager;
    QString m_query, m_error;
    bool m_mapped{}, m_regex{}, m_case{}, m_word{};
    int m_commandOrdinal{};
    std::vector<std::unique_ptr<Entry>> m_entries;
    std::vector<QMetaObject::Connection> m_connections;
    size_t m_cursor{};
    int m_initialExcluded{};
    bool m_started{};
};
}
