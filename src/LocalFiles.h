// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once

#include <QString>
#include <atomic>
#include <QVariantMap>

namespace Kwi::LocalFiles
{
constexpr qsizetype MaxPreviewBytes = 128 * 1024;
[[nodiscard]] QVariantMap list(const QString &directory, bool hidden, const QString &filter = {},
                               const QString &cursor = {}, bool previous = false, const std::atomic_bool *cancel = nullptr);
[[nodiscard]] QVariantMap preview(const QString &path);
[[nodiscard]] QVariantMap saveCopy(const QString &source, const QString &name, const QString &text, bool crlf, bool bom);
// Editing is optimistic: fail if the current bytes differ from the reviewed revision.
[[nodiscard]] QVariantMap save(const QString &path, const QString &revision, const QString &text);
}
