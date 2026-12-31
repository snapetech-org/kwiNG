// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QColor>
#include <QHash>
#include <QImage>
#include <QList>
#include <QSize>
#include <QString>
#include <array>
#include <functional>
#include <optional>
#include <utility>

namespace GhosttyQt
{
// Bounded, incremental 7-bit legacy inline graphics adapter. Ordinary VT
// data is passed through unchanged, including OSC/DCS/APC strings we do not
// own. nullopt means the caller can feed its original view without copying.
class LegacyGraphics
{
public:
    struct Reply {
        Reply()=default;
        Reply(qsizetype byteOffset,QByteArray replyBytes,bool isMark=false,bool writesTerminalInput=false,
              bool fixedPosition=false,int advanceLines=0,int advanceColumns=0)
            :offset(byteOffset),bytes(std::move(replyBytes)),mark(isMark),terminalInput(writesTerminalInput),
             fixedSixelPosition(fixedPosition),sixelAdvanceLines(advanceLines),sixelAdvanceColumns(advanceColumns){}
        qsizetype offset{};
        QByteArray bytes;
        bool mark{};
        bool terminalInput{};
        bool fixedSixelPosition{};
        int sixelAdvanceLines{};
        int sixelAdvanceColumns{};
        QImage sixelRegisterPixels;
        QColor sixelBackground;
        std::array<QRgb,256> sixelPalette{};
        bool sixelSharedPalette{};
        bool fileTransfer{};
        bool fileTransferProgress{};
        bool fileTransferActive{};
        quint32 fileTransferId{};
        int fileTransferReceivedBytes{};
        int fileTransferSize{};
        QString fileTransferName;
        QByteArray fileTransferContents;
        bool inlineDocument{};
        bool inlineDocumentMarkdown{};
        QString inlineDocumentName;
        QString inlineDocumentSourcePath;
        QString inlineDocumentMode;
        QString inlineDocumentText;
        quint32 accessibleImageId{};
        QString accessibleFileName;
    };
    using ImageIdAllocator = std::function<quint32()>;
    std::optional<QByteArray> translate(QByteArrayView input,QSize grid,QSize cellPixels,QColor background,
                                        QList<Reply> *replies=nullptr,bool preserveCursor=false,qreal cellScale=1.0,
                                        const ImageIdAllocator &allocateImageId={});
    void setAccessibleFileName(quint32 imageId,quint64 imageGeneration,QString fileName);
    [[nodiscard]] QString accessibleFileName(quint32 imageId,quint64 imageGeneration) const;
    [[nodiscard]] QHash<quint32,QString> accessibleFileNames() const;
    void forgetAccessibleFileName(quint32 imageId);
    void setSixelScrollsRight(bool enabled);
    void registerSixelImage(quint32 imageId,QImage registerPixels,QColor background,
                            std::array<QRgb,256> palette,bool sharedPalette);
    [[nodiscard]] QImage recoloredSixelImage(quint32 imageId) const;
    [[nodiscard]] QVector<quint32> indexedSixelImageIds() const;
    void forgetSixelImage(quint32 imageId);
    [[nodiscard]] quint64 imageGeneration() const;
    [[nodiscard]] QByteArray checkpoint() const;
    bool restoreCheckpoint(QByteArrayView data);
    void reset(QList<Reply> *replies=nullptr,qsizetype offset=0);
private:
    enum class State { Ground,Escape,CsiProbe,OscProbe,DcsProbe,String,StringEscape,Graphics,GraphicsEscape };
    enum class Kind { File,Multipart,Part,End,Sixel,CellSize,Mark };
    void startGraphics(Kind kind,bool osc);
    void finishGraphics(QByteArray &output,QSize grid,QSize cellPixels,QColor background,QList<Reply> *replies,bool preserveCursor,
                        qreal cellScale,const ImageIdAllocator &allocateImageId);
    void finishCsi(QByteArray &output,QList<Reply> *replies,QSize grid,QSize cell);
    void cancelGraphics(QList<Reply> *replies,qsizetype offset);
    bool recolorSharedSixelImages(const std::array<QRgb,256> &palette);
    State m_state{State::Ground};
    Kind m_kind{Kind::File};
    bool m_osc{},m_discard{},m_multipart{},m_multipartInline{};
    int m_sixelBackground{},m_sixelAspect{2},m_registerCount{256};
    bool m_sixelDisplayMode{false},m_sixelCursorRight{false},m_sixelScrollsRight{false},m_sixelCursorRightOverridden{false};
    bool m_privatePalette{true};
    quint32 m_nextImageNumber{1};
    quint32 m_nextFileTransferId{1},m_activeFileTransferId{},m_multipartFileTransferId{};
    int m_activeFileTransferSize{},m_multipartFileTransferSize{},m_lastFileTransferProgressBytes{};
    QString m_activeFileTransferName,m_multipartFileTransferName;
    std::optional<std::array<QRgb,256>> m_sharedPalette;
    struct IndexedSixelImage {
        quint32 imageId{};
        QImage registerPixels;
        QImage rendered;
        QColor background;
        std::array<QRgb,256> palette{};
        bool sharedPalette{};
    };
    struct AccessibleImageName {
        quint64 imageGeneration{};
        QString fileName;
    };
    QHash<quint32,AccessibleImageName> m_accessibleImageNames;
    QVector<IndexedSixelImage> m_indexedSixelImages;
    qsizetype m_indexedSixelBytes{};
    quint64 m_imageGeneration{1};
    QByteArray m_probe,m_payload,m_multipartHeader,m_multipartData;
};
}
