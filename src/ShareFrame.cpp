// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "ShareFrame.h"
#include "Frame.h"
#include <QBuffer>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QImageReader>
#include <QPainter>
#include <algorithm>
#include <array>
#include <optional>
namespace Kwi {
namespace {
constexpr int MaxWidth=1536,MaxHeight=1024,MaxPng=768*1024;
bool bounded(const QSize &size){return size.width()>0&&size.height()>0&&size.width()<=MaxWidth&&size.height()<=MaxHeight;}
}
QImage renderSharedFrame(const GhosttyQt::Frame &frame){
    using namespace GhosttyQt;
    if(frame.columns<1||frame.columns>300||frame.rows.isEmpty()||frame.rows.size()>200)return {};
    const int cols=frame.columns,rows=static_cast<int>(frame.rows.size());
    const double aspect=std::clamp(double(frame.cellPixels.width())/qMax(1,frame.cellPixels.height()),0.35,1.25);
    const double height=std::min({20.0,double(MaxHeight)/rows,double(MaxWidth)/(cols*aspect)});
    const double width=height*aspect;
    const QSize size(qMax(1,int(cols*width)),qMax(1,int(rows*height)));
    if(!bounded(size))return {};
    QImage image(size,QImage::Format_RGB32);
    image.fill(frame.background.isValid()?frame.background:QColor(Qt::black));
    QPainter p(&image);p.setRenderHint(QPainter::TextAntialiasing);p.setRenderHint(QPainter::SmoothPixmapTransform);
    auto font=QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPixelSize(qMax(1,int(height*.86)));font.setStyleHint(QFont::Monospace);
    const auto paintImages=[&](ImageLayer layer){
        // Limit placement traversal and image work; the renderer already bounds
        // decoded terminal images, but this share has its own fixed pixel budget.
        int count=0;
        for(const auto &placement:frame.images){
            if(placement.layer!=layer||placement.image.isNull()||++count>256)continue;
            const double sx=width/qMax(1,frame.cellPixels.width()),sy=height/qMax(1,frame.cellPixels.height());
            const QRectF dest(placement.cell.x()*width+placement.pixelOffset.x()*sx,
                placement.cell.y()*height+placement.pixelOffset.y()*sy,
                placement.pixelSize.isEmpty()?placement.gridSize.width()*width:placement.pixelSize.width()*sx,
                placement.pixelSize.isEmpty()?placement.gridSize.height()*height:placement.pixelSize.height()*sy);
            if(!dest.intersects(QRectF(image.rect())))continue;
            const QRectF source=placement.source.isEmpty()?QRectF(placement.image.rect()):QRectF(placement.source.intersected(placement.image.rect()));
            if(!source.isEmpty())p.drawImage(dest,placement.image,source);
        }
    };
    paintImages(ImageLayer::BelowBackground);
    for(int y=0;y<rows;++y){
        const auto &row=frame.rows[y];
        const int rowWidth=int(qMin<qsizetype>(cols,row.size()));
        for(int x=0;x<rowWidth;){
            const auto &cell=row[x];
            if(cell.defaultBackground&&!(cell.flags&Inverse)){++x;continue;}
            const auto color=cell.flags&Inverse?cell.foreground:cell.background;
            int end=x+1;
            while(end<rowWidth){
                const auto &next=row[end];
                if((next.defaultBackground&&!(next.flags&Inverse))||(next.flags&Inverse?next.foreground:next.background)!=color)break;
                ++end;
            }
            p.fillRect(QRectF(x*width,y*height,(end-x)*width,height),QColor::fromRgb(color));
            x=end;
        }
    }
    paintImages(ImageLayer::BelowText);
    // Many thousands of cells share one of 32 font combinations and a
    // foreground color. Preserve the per-glyph clip while avoiding redundant
    // QFont construction, font-engine switches and pen changes.
    std::array<std::optional<QFont>,32> styles;
    int currentStyle=-1;
    QRgb currentColor{};
    bool hasColor=false;
    for(int y=0;y<rows;++y){
        const auto &row=frame.rows[y];
        for(int x=0;x<qMin<qsizetype>(cols,row.size());++x){
            const auto &cell=row[x];
            if(cell.width==0||(cell.flags&(Invisible|ImagePlaceholder))||cell.text.isEmpty())continue;
            if(cell.text==QLatin1String(" ")&&!(cell.flags&(Underline|Strike|Overline)))continue;
            const int styleIndex=(cell.flags&(BoldFont|Italic|Underline|Strike))|((cell.flags&Overline)?16:0);
            if(currentStyle!=styleIndex){
                auto &style=styles[styleIndex];
                if(!style){
                    style=font;
                    style->setBold(cell.flags&BoldFont);style->setItalic(cell.flags&Italic);style->setUnderline(cell.flags&Underline);
                    style->setStrikeOut(cell.flags&Strike);style->setOverline(cell.flags&Overline);
                }
                p.setFont(*style);currentStyle=styleIndex;
            }
            const auto fg=cell.flags&Inverse?cell.background:cell.foreground;
            if(!hasColor||currentColor!=fg){p.setPen(QColor::fromRgb(fg));currentColor=fg;hasColor=true;}
            const QRectF rect(x*width,y*height,width*qBound(1,int(cell.width),2),height);
            p.save();p.setClipRect(rect);if(cell.flags&Faint)p.setOpacity(.6);
            p.drawText(rect,Qt::AlignLeft|Qt::AlignVCenter,cell.text.left(64));p.restore();
        }
    }
    paintImages(ImageLayer::AboveText);
    if(frame.cursorVisible&&frame.cursor.x()>=0&&frame.cursor.y()>=0&&frame.cursor.x()<cols&&frame.cursor.y()<rows){
        const QRectF rect(frame.cursor.x()*width,frame.cursor.y()*height,width,height);
        p.setPen(frame.cursorColor.isValid()?frame.cursorColor:QColor(Qt::white));
        if(frame.cursorStyle==CursorStyle::Beam)p.drawLine(rect.topLeft(),rect.bottomLeft());
        else if(frame.cursorStyle==CursorStyle::Underline)p.drawLine(rect.bottomLeft(),rect.bottomRight());
        else if(frame.cursorStyle==CursorStyle::DoubleUnderline){p.drawLine(rect.bottomLeft(),rect.bottomRight());p.drawLine(rect.left(),rect.bottom()-height*.25,rect.right(),rect.bottom()-height*.25);}
        else if(frame.cursorStyle==CursorStyle::Vintage){const qreal cursorHeight=height*qBound(1,frame.cursorHeight,100)/100.0;p.fillRect(QRectF(rect.left(),rect.bottom()-cursorHeight,width,cursorHeight),p.pen().color());}
        else p.drawRect(rect.adjusted(.5,.5,-.5,-.5));
    }
    return image;
}
QByteArray encodeSharedFrame(const QImage &original){
    if(original.isNull()||!bounded(original.size()))return {};
    QImage image=original;
    for(int i=0;i<5;++i){
        QByteArray result;QBuffer buffer(&result);buffer.open(QIODevice::WriteOnly);
        if(image.save(&buffer,"PNG")&&result.size()<=MaxPng)return result;
        if(image.width()<128||image.height()<80)break;
        image=image.scaled(image.size()*.8,Qt::KeepAspectRatio,Qt::SmoothTransformation);
    }
    return {};
}
QImage decodeSharedFrame(const QByteArray &png){
    if(png.isEmpty()||png.size()>MaxPng||!png.startsWith(QByteArray::fromHex("89504e470d0a1a0a")))return {};
    QBuffer buffer;buffer.setData(png);buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer,"png");reader.setAutoTransform(false);
    if(!bounded(reader.size()))return {};
    auto image=reader.read();
    return bounded(image.size())?image:QImage{};
}
}
