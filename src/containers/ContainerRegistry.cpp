// SPDX-FileCopyrightText: 2026 Christian McHugh
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "ContainerRegistry.h"

#include "ContainerDetector.h"
#include "ContainerInfo.h"
#include "DistroboxDetector.h"
#include "KapsuleDetector.h"
#include "ToolboxDetector.h"

#include <QVariantMap>

namespace Kwi
{
ContainerRegistry::ContainerRegistry(QObject *parent)
    : QObject{parent}
{
}

void ContainerRegistry::ensureDetectors()
{
    if (!m_detectors.isEmpty()) return;
    m_detectors = {new ToolboxDetector{this}, new DistroboxDetector{this}, new KapsuleDetector{this}};
    for (auto *detector : m_detectors) {
        connect(detector, &ContainerDetector::listContainersFinished, this, [this, detector](const QStringList &names) {
            m_names.insert(detector->typeId(), names);

            if (m_pendingRefreshes > 0) {
                --m_pendingRefreshes;
            }

            if (m_pendingRefreshes == 0) {
                rebuildEntries();
                Q_EMIT containersChanged();
            }
        });
    }

}

QVariantList ContainerRegistry::menuEntries() const
{
    return m_menuEntries;
}

QStringList ContainerRegistry::entryCommandForId(const QString &id)
{
    if (!isValidContainerId(id)) {
        return {};
    }
    const auto info{splitContainerId(id)};
    ensureDetectors();

    for (const auto *detector : m_detectors) {
        if (detector->typeId() == info->type) {
            return detector->entryCommand(info->name);
        }
    }

    return {};
}

void ContainerRegistry::refresh()
{
    if (m_pendingRefreshes > 0) {
        return;
    }

    ensureDetectors();
    m_pendingRefreshes = int(m_detectors.size());
    Q_EMIT containersChanged();

    for (auto *detector : m_detectors) {
        detector->startListContainers();
    }
}

void ContainerRegistry::rebuildEntries()
{
    QVariantList entries;

    for (const auto *detector : m_detectors) {
        QStringList names{m_names.value(detector->typeId())};
        names.removeIf([detector](const QString &name) {
            return !isValidContainerId(containerId(detector->typeId(), name));
        });

        if (names.isEmpty()) {
            continue;
        }

        entries.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("header")}, {QStringLiteral("label"), detector->displayName()}});

        for (const QString &name : names) {
            entries.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("container")},
                                       {QStringLiteral("label"), name},
                                       {QStringLiteral("type"), detector->typeId()},
                                       {QStringLiteral("name"), name},
                                       {QStringLiteral("iconName"), detector->iconName()}});
        }
    }

    m_menuEntries = entries;
}
}
