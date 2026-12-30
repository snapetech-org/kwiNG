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
#include <QUuid>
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
    Q_PROPERTY(bool stacked READ stacked WRITE setStacked NOTIFY stackedChanged)
    Q_PROPERTY(int floatingPaneCount READ floatingPaneCount NOTIFY floatingPanesChanged)
    Q_PROPERTY(bool floatingPanesVisible READ floatingPanesVisible WRITE setFloatingPanesVisible NOTIFY floatingPanesChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString customTitle READ customTitle WRITE setCustomTitle NOTIFY titleChanged)
    Q_PROPERTY(bool pinned READ pinned NOTIFY organizationChanged)
    Q_PROPERTY(QString group READ group NOTIFY organizationChanged)
    Q_PROPERTY(bool attention READ attention NOTIFY attentionChanged)
    Q_PROPERTY(bool hasUnreadOutput READ hasUnreadOutput NOTIFY unreadOutputChanged)
    Q_PROPERTY(bool canUndoPaneLayout READ canUndoPaneLayout NOTIFY paneLayoutHistoryChanged)
    Q_PROPERTY(bool canRedoPaneLayout READ canRedoPaneLayout NOTIFY paneLayoutHistoryChanged)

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
    [[nodiscard]] bool stacked() const { return m_stacked; }
    Q_INVOKABLE void setStacked(bool enabled);
    [[nodiscard]] int floatingPaneCount() const { return m_floatingPaneGeometry.size(); }
    [[nodiscard]] bool floatingPanesVisible() const { return m_floatingPanesVisible; }
    Q_INVOKABLE bool isPaneFloating(Kwi::TerminalSession *session) const;
    [[nodiscard]] Q_INVOKABLE QRectF floatingPaneGeometry(Kwi::TerminalSession *session) const;
    [[nodiscard]] Q_INVOKABLE QString floatingPaneStackId(Kwi::TerminalSession *session) const;
    [[nodiscard]] Q_INVOKABLE bool isPaneInFloatingStack(Kwi::TerminalSession *session) const;
    Q_INVOKABLE bool setPaneFloating(Kwi::TerminalSession *session, bool floating);
    Q_INVOKABLE bool stackFloatingPane(Kwi::TerminalSession *session, Kwi::TerminalSession *target);
    Q_INVOKABLE bool unstackFloatingPane(Kwi::TerminalSession *session);
    Q_INVOKABLE bool setFloatingPaneGeometry(Kwi::TerminalSession *session, const QRectF &geometry);
    Q_INVOKABLE bool moveFloatingPane(Kwi::TerminalSession *session, Qt::Edge edge, qreal amount = 0.05);
    Q_INVOKABLE bool resizeFloatingPane(Kwi::TerminalSession *session, Qt::Edge edge, qreal amount = 0.05);
    [[nodiscard]] Q_INVOKABLE bool floatingPanePinned(Kwi::TerminalSession *session) const;
    Q_INVOKABLE bool setFloatingPanePinned(Kwi::TerminalSession *session, bool pinned);
    Q_INVOKABLE void setFloatingPanesVisible(bool visible);
    [[nodiscard]] QString title() const;
    [[nodiscard]] QString customTitle() const;
    void setCustomTitle(const QString &newTitle);
    [[nodiscard]] bool pinned() const { return m_pinned; }
    [[nodiscard]] QString group() const { return m_group; }
    void setPinned(bool pinned) { if (m_pinned != pinned) { m_pinned = pinned; Q_EMIT organizationChanged(); } }
    void setGroup(const QString &group) { if (m_group != group) { m_group = group; Q_EMIT organizationChanged(); } }
    [[nodiscard]] bool attention() const;
    [[nodiscard]] bool hasUnreadOutput() const;

    [[nodiscard]] QList<TerminalSession *> sessions() const;
    [[nodiscard]] Q_INVOKABLE TerminalSession *sessionAt(int index) const;
    [[nodiscard]] Q_INVOKABLE Kwi::PaneNode *paneForSession(Kwi::TerminalSession *session) const;
    [[nodiscard]] int indexOf(TerminalSession *session) const;
    [[nodiscard]] QRectF normalizedGeometry(const PaneNode *pane) const;

    bool splitPane(TerminalSession *target, TerminalSession *session, Qt::Edge edge);
    [[nodiscard]] PaneNode *takePane(TerminalSession *session);
    [[nodiscard]] PaneNode *takeRoot();
    bool insertPane(PaneNode *subtree, TerminalSession *target, Qt::Edge edge);
    bool movePane(TerminalSession *session, TerminalSession *target, Qt::Edge edge);

    Q_INVOKABLE void focusPane(Qt::Edge edge);
    Q_INVOKABLE void cyclePane(bool backwards = false);
    Q_INVOKABLE void resizePane(Qt::Edge edge, qreal amount = 0.05);
    Q_INVOKABLE void equalize();
    Q_INVOKABLE bool arrangePanes(const QString &layout);
    Q_INVOKABLE QString paneLayoutTemplate() const;
    Q_INVOKABLE bool applyPaneLayoutTemplate(const QString &layout);
    [[nodiscard]] bool canUndoPaneLayout() const { return !m_undoPaneLayouts.isEmpty(); }
    [[nodiscard]] bool canRedoPaneLayout() const { return !m_redoPaneLayouts.isEmpty(); }
    Q_INVOKABLE bool undoPaneLayout();
    Q_INVOKABLE bool redoPaneLayout();
    Q_INVOKABLE void beginPaneLayoutEdit();
    Q_INVOKABLE void endPaneLayoutEdit();

Q_SIGNALS:
    void rootChanged();
    void currentSessionChanged();
    void paneCountChanged();
    void maximizedChanged();
    void stackedChanged();
    void floatingPanesChanged();
    void titleChanged();
    void organizationChanged();
    void attentionChanged();
    void unreadOutputChanged();
    void paneLayoutHistoryChanged();

private:
    void connectSession(TerminalSession *session);
    [[nodiscard]] PaneNode *makePaneChain(const QList<PaneNode *> &panes, Qt::Orientation axis, qsizetype first = 0) const;
    [[nodiscard]] PaneNode *makePaneGrid(QList<PaneNode *> panes) const;
    [[nodiscard]] QByteArray paneLayoutSnapshot() const;
    bool restorePaneLayoutSnapshot(const QByteArray &snapshot);
    void recordPaneLayoutChange(const QByteArray &before);
    void clearPaneLayoutHistory();
    void removePaneFromFloatingStack(TerminalSession *session);
    void replaceNode(const PaneNode *node, PaneNode *replacement, PaneNode *parent);
    void detachNode(PaneNode *node);
    void splitNode(PaneNode *target, PaneNode *subtree, Qt::Edge edge);
    void insertSubtree(PaneNode *subtree, PaneNode *target, Qt::Edge edge);
    void notifyContentsChanged();

    PaneNode *m_root{nullptr};
    TerminalSession *m_currentSession{nullptr};
    QString m_customTitle;
    bool m_maximized{false};
    bool m_stacked{false};
    QHash<TerminalSession *, QRectF> m_floatingPaneGeometry;
    QHash<TerminalSession *, QUuid> m_floatingPaneStacks;
    QSet<TerminalSession *> m_pinnedFloatingPanes;
    bool m_floatingPanesVisible{true};
    bool m_pinned{false};
    QString m_group;
    QList<QByteArray> m_undoPaneLayouts;
    QList<QByteArray> m_redoPaneLayouts;
    QByteArray m_pendingPaneLayoutEdit;
};
}
