// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "ReplayBuffer.h"
#include <Terminal.h>

namespace Kwi
{
ReplayBuffer::ReplayBuffer(int columns, int rows, size_t maxImageBytes)
    : m_terminal(std::make_unique<GhosttyQt::Terminal>(columns, rows, 256))
{
    // No clipboard write handler, PTY, notification forwarding or links.
    if(maxImageBytes&&m_terminal->isValid())m_terminal->setImageStorageLimit(maxImageBytes);
}

ReplayBuffer::~ReplayBuffer() = default;
bool ReplayBuffer::isValid() const { return m_terminal->isValid(); }
bool ReplayBuffer::feed(QByteArrayView bytes) { return m_terminal->feed(bytes); }
bool ReplayBuffer::resize(int columns, int rows) { return m_terminal->resize(columns, rows); }
void ReplayBuffer::reset() { m_terminal->reset(); }
QString ReplayBuffer::historyText() const { return m_terminal->historyText(); }
bool ReplayBuffer::snapshot(GhosttyQt::Frame &frame) { return m_terminal->snapshot(frame); }
}
