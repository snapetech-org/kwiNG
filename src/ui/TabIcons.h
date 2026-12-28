// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.0-or-later

#pragma once

#include <QIcon>
#include <QObject>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace Kwi
{
class TabIcons final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    Q_INVOKABLE static QVariantList choices();
    Q_INVOKABLE static QIcon bell();
    Q_INVOKABLE static QIcon pin();
    Q_INVOKABLE static QIcon terminal(const QString &status, const QString &customIcon = {});
};
}
