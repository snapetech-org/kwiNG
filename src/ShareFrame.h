// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QByteArray>
#include <QImage>
namespace GhosttyQt { struct Frame; }
namespace Kwi {
QImage renderSharedFrame(const GhosttyQt::Frame &frame);
QByteArray encodeSharedFrame(const QImage &image);
QImage decodeSharedFrame(const QByteArray &png);
}
