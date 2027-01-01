// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

Q_MOC_INCLUDE("PaneNode.h")
Q_MOC_INCLUDE("TerminalSession.h")

namespace Kwi
{
class PaneNode;
class TerminalSession;

class TerminalTab final : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Tabs are owned by their tab model.")
    Q_PROPERTY(Kwi::PaneNode *root READ root NOTIFY rootChanged)
    Q_PROPERTY(Kwi::TerminalSession *currentSession READ currentSession WRITE setCurrentSession NOTIFY currentSessionChanged)
    Q_PROPERTY(int paneCount READ paneCount NOTIFY paneCountChanged)
    Q_PROPERTY(bool maximized READ maximized WRITE setMaximized NOTIFY maximizedChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString customTitle READ customTitle WRITE setCustomTitle NOTIFY titleChanged)
    Q_PROPERTY(QString launchTitle READ launchTitle NOTIFY titleChanged)
    Q_PROPERTY(QString tabColor READ tabColor WRITE setTabColor NOTIFY appearanceChanged)
    Q_PROPERTY(QString customIcon READ customIcon WRITE setCustomIcon NOTIFY appearanceChanged)
    Q_PROPERTY(bool pinned READ pinned NOTIFY organizationChanged)
    Q_PROPERTY(QString group READ group NOTIFY organizationChanged)
    Q_PROPERTY(bool attention READ attention NOTIFY attentionChanged)
    Q_PROPERTY(bool bellPending READ bellPending NOTIFY attentionChanged)
    Q_PROPERTY(bool hasUnreadOutput READ hasUnreadOutput NOTIFY unreadOutputChanged)
    Q_PROPERTY(bool privilegeBoundary READ privilegeBoundary NOTIFY paneStatusChanged)
    Q_PROPERTY(QString paneStatus READ paneStatus NOTIFY paneStatusChanged)

public:
    enum Roles {
        PaneRole = Qt::UserRole + 1,
        SessionRole
    };

    explicit TerminalTab(TerminalSession *session, QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] PaneNode *root() const;
    [[nodiscard]] TerminalSession *currentSession() const;
    void setCurrentSession(TerminalSession *session);
    [[nodiscard]] int paneCount() const;
    [[nodiscard]] bool maximized() const;
    void setMaximized(bool enabled);
    [[nodiscard]] QString title() const;
    [[nodiscard]] QString customTitle() const;
    void setCustomTitle(const QString &newTitle);
    [[nodiscard]] QString launchTitle() const { return m_launchTitle; }
    void setLaunchTitle(const QString &title);
    [[nodiscard]] QString tabColor() const { return m_tabColor; }
    [[nodiscard]] QString customIcon() const { return m_customIcon; }
    void setTabColor(const QString &color);
    void setCustomIcon(const QString &icon);
    static bool validTabColor(const QString &color);
    static bool validTabIcon(const QString &icon);
    [[nodiscard]] bool pinned() const { return m_pinned; }
    [[nodiscard]] QString group() const { return m_group; }
    void setPinned(bool pinned) { if (m_pinned != pinned) { m_pinned = pinned; Q_EMIT organizationChanged(); } }
    void setGroup(const QString &group) { if (m_group != group) { m_group = group; Q_EMIT organizationChanged(); } }
    [[nodiscard]] bool attention() const;
    [[nodiscard]] bool bellPending() const;
    [[nodiscard]] bool hasUnreadOutput() const;
    [[nodiscard]] bool privilegeBoundary() const;
    [[nodiscard]] QString paneStatus() const;

    [[nodiscard]] QList<TerminalSession *> sessions() const;
    [[nodiscard]] QList<TerminalSession *> allSessions() const;
    [[nodiscard]] Q_INVOKABLE Kwi::TerminalSession *sessionAt(int index) const;
    [[nodiscard]] Q_INVOKABLE Kwi::PaneNode *paneForSession(Kwi::TerminalSession *session) const;
    [[nodiscard]] int indexOf(TerminalSession *session) const;
    [[nodiscard]] QRectF normalizedGeometry(const PaneNode *pane) const;

    [[nodiscard]] bool containsNode(PaneNode *node) const;
    bool restoreSplit(PaneNode *sibling, TerminalSession *session, Qt::Edge edge, qreal ratio);
    bool splitPane(TerminalSession *target, TerminalSession *session, Qt::Edge edge);
    [[nodiscard]] PaneNode *takePane(TerminalSession *session);
    [[nodiscard]] PaneNode *takeRoot();
    bool insertPane(PaneNode *subtree, TerminalSession *target, Qt::Edge edge);
    bool movePane(TerminalSession *session, TerminalSession *target, Qt::Edge edge);
    bool addPeer(TerminalSession *target, TerminalSession *peer);
    bool removePeer(TerminalSession *peer);

    Q_INVOKABLE void focusPane(Qt::Edge edge);
    Q_INVOKABLE void cyclePane(bool backwards = false);
    Q_INVOKABLE bool activatePeer(int index);
    Q_INVOKABLE bool cyclePeer(bool backwards = false);
    Q_INVOKABLE void resizePane(Qt::Edge edge, qreal amount = 0.05);
    Q_INVOKABLE void equalize();

Q_SIGNALS:
    void rootChanged();
    void currentSessionChanged();
    void paneCountChanged();
    void maximizedChanged();
    void titleChanged();
    void appearanceChanged();
    void organizationChanged();
    void attentionChanged();
    void unreadOutputChanged();
    void paneStatusChanged();

private:
    void connectSession(TerminalSession *session);
    void applyOutputWatchTabColor(TerminalSession *session, const QString &color);
    void clearOutputWatchTabColor(TerminalSession *session);
    void replaceNode(const PaneNode *node, PaneNode *replacement, PaneNode *parent);
    void detachNode(PaneNode *node);
    void splitNode(PaneNode *target, PaneNode *subtree, Qt::Edge edge);
    void insertSubtree(PaneNode *subtree, PaneNode *target, Qt::Edge edge);
    void notifyContentsChanged();
    void connectPane(PaneNode *pane);
    void disconnectPane(PaneNode *pane);

    PaneNode *m_root{nullptr};
    TerminalSession *m_currentSession{nullptr};
    QString m_launchTitle;
    QString m_tabColor;
    QHash<TerminalSession *, QString> m_outputWatchTabColors;
    QList<TerminalSession *> m_outputWatchTabColorOrder;
    QSet<PaneNode *> m_connectedPanes;
    QString m_outputWatchBaseColor;
    bool m_outputWatchBaseColorCaptured{};
    QString m_customIcon;
    QString m_customTitle;
    bool m_maximized{false};
    bool m_pinned{false};
    QString m_group;
};
}
