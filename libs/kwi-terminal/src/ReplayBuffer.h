// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#pragma once
#include "kwiterminal_export.h"
#include <QByteArrayView>
#include <QString>
#include <memory>

namespace GhosttyQt { class Terminal; struct Frame; }
namespace Kwi
{
// Isolate replay from Session and its PTY, clipboard, notifications and host metadata.
class KWI_TERMINAL_EXPORT ReplayBuffer final
{
public:
    ReplayBuffer(int columns, int rows, size_t maxImageBytes=0);
    ~ReplayBuffer();
    [[nodiscard]] bool isValid() const;
    [[nodiscard]] bool feed(QByteArrayView bytes);
    [[nodiscard]] bool resize(int columns, int rows);
    void reset();
    [[nodiscard]] QString historyText() const;
    bool snapshot(GhosttyQt::Frame &frame);
private:
    std::unique_ptr<GhosttyQt::Terminal> m_terminal;
};
}
