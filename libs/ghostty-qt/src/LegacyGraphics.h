// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QColor>
#include <QSize>
#include <QList>
#include <array>
#include <optional>

namespace GhosttyQt
{
// Bounded, incremental 7-bit legacy inline graphics adapter. Ordinary VT
// data is passed through unchanged, including OSC/DCS/APC strings we do not
// own. nullopt means the caller can feed its original view without copying.
class LegacyGraphics
{
public:
    using SixelPalette = std::array<QRgb,1024>;
    struct Reply {
        qsizetype offset{};
        QByteArray bytes;
        bool mark{};
        bool terminalInput{};
        bool fixedSixelPosition{};
        int sixelAdvanceLines{};
        int sixelAdvanceColumns{};
        bool paletteChanged{};
        QSize sixelPixelSize;
        QByteArray sharedSixelPalettePixels; // Register index and drawn mask per source pixel.
    };
    std::optional<QByteArray> translate(QByteArrayView input,QSize grid,QSize cellPixels,QColor background,
                                        QList<Reply> *replies=nullptr,bool preserveCursor=false,qreal cellScale=1.0);
    [[nodiscard]] std::optional<SixelPalette> sharedSixelPalette() const;
    void setSixelScrollsRight(bool enabled);
    void reset();
private:
    enum class State { Ground,Escape,CsiProbe,OscProbe,DcsProbe,String,StringEscape,Graphics,GraphicsEscape };
    enum class Kind { File,Multipart,Part,End,Sixel,CellSize,Mark };
    void startGraphics(Kind kind,bool osc);
    void finishGraphics(QByteArray &output,QSize grid,QSize cellPixels,QColor background,QList<Reply> *replies,bool preserveCursor,qreal cellScale);
    void finishCsi(QByteArray &output,QList<Reply> *replies,QSize grid,QSize cell);
    void cancelGraphics();
    State m_state{State::Ground};
    Kind m_kind{Kind::File};
    bool m_osc{},m_discard{},m_multipart{};
    int m_sixelBackground{},m_sixelAspect{2},m_registerCount{1024};
    bool m_sixelDisplayMode{false},m_sixelCursorRight{false},m_sixelScrollsRight{false},m_sixelCursorRightOverridden{false};
    bool m_privatePalette{true};
    quint32 m_nextImageNumber{1};
    std::optional<SixelPalette> m_sharedPalette;
    QByteArray m_probe,m_payload,m_multipartHeader,m_multipartData;
};
}
