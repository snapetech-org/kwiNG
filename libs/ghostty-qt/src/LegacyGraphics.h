// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QColor>
#include <QSize>
#include <optional>

namespace GhosttyQt
{
// Bounded, incremental 7-bit legacy inline graphics adapter. Ordinary VT
// data is passed through unchanged, including OSC/DCS/APC strings we do not
// own. nullopt means the caller can feed its original view without copying.
class LegacyGraphics
{
public:
    std::optional<QByteArray> translate(QByteArrayView input,QSize grid,QSize cellPixels,QColor background);
    void reset();
private:
    enum class State { Ground,Escape,OscProbe,DcsProbe,String,StringEscape,Graphics,GraphicsEscape };
    enum class Kind { File,Multipart,Part,End,Sixel };
    void startGraphics(Kind kind,bool osc);
    void finishGraphics(QByteArray &output,QSize grid,QSize cellPixels,QColor background);
    void cancelGraphics();
    State m_state{State::Ground};
    Kind m_kind{Kind::File};
    bool m_osc{},m_discard{},m_multipart{};
    int m_sixelBackground{};
    QByteArray m_probe,m_payload,m_multipartHeader,m_multipartData;
};
}
