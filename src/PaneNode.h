// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QList>
#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

Q_MOC_INCLUDE("TerminalSession.h")

namespace Kwi
{
class TerminalSession;
class TerminalTab;

class PaneNode final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Pane nodes are owned by their tab.")
    Q_PROPERTY(Kwi::PaneNode *first READ first NOTIFY childrenChanged)
    Q_PROPERTY(Kwi::PaneNode *second READ second NOTIFY childrenChanged)
    Q_PROPERTY(Qt::Orientation orientation READ orientation CONSTANT)
    Q_PROPERTY(qreal ratio READ ratio WRITE setRatio NOTIFY ratioChanged)
    Q_PROPERTY(Kwi::TerminalSession *session READ session CONSTANT)

public:
    [[nodiscard]] PaneNode *parentNode() const;
    [[nodiscard]] QString bellLocation() const;
    [[nodiscard]] PaneNode *first() const;
    [[nodiscard]] PaneNode *second() const;
    [[nodiscard]] Qt::Orientation orientation() const;
    [[nodiscard]] qreal ratio() const;
    void setRatio(qreal newRatio);
    [[nodiscard]] TerminalSession *session() const;
    [[nodiscard]] QList<TerminalSession *> sessions() const;

Q_SIGNALS:
    void childrenChanged();
    void ratioChanged();

private:
    friend class TerminalTab;

    explicit PaneNode(TerminalSession *session);
    PaneNode(Qt::Orientation orientation, PaneNode *first, PaneNode *second);

    PaneNode *m_first{nullptr};
    PaneNode *m_second{nullptr};
    TerminalSession *m_session{nullptr};
    Qt::Orientation m_orientation{Qt::Horizontal};
    qreal m_ratio{0.5};
};
}
