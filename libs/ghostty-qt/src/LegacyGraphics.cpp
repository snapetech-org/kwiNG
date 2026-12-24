// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "LegacyGraphics.h"

#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QSet>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace GhosttyQt {
namespace {
constexpr qsizetype MaxEncoded=2*1024*1024,MaxBitmapBytes=1024*1024,MaxGenerated=12*1024*1024;
constexpr int MaxDimension=2048,MaxPixels=2*1024*1024,MaxSixelOperations=4*1024*1024;
constexpr char Esc='\x1b',Bel='\x07',Can='\x18',Sub='\x1a';

bool validDimensions(int w,int h)
{
    return w>0&&h>0&&w<=MaxDimension&&h<=MaxDimension&&qint64(w)*h<=MaxPixels;
}
bool digit(char c){return c>='0'&&c<='9';}
bool readNumber(QByteArrayView input,qsizetype &i,int &number,int limit)
{
    if(i>=input.size()||!digit(input[i]))return false;
    number=0;
    while(i<input.size()&&digit(input[i])){
        const int next=input[i++]-'0';
        if(number>(limit-next)/10)return false;
        number=number*10+next;
        if(number>limit)return false;
    }
    return true;
}
bool decimal(QByteArrayView input,int &number,int limit)
{
    qsizetype index=0;
    return readNumber(input,index,number,limit)&&index==input.size();
}
struct Dimension {int amount{};enum Unit{Auto,Cells,Pixels,Percent} unit{Auto};};
bool parseDimension(const QByteArray &value,Dimension &result)
{
    if(value=="auto"){result={};return true;}
    QByteArrayView view(value);
    auto unit=Dimension::Cells;
    if(view.endsWith("px")){view=view.first(view.size()-2);unit=Dimension::Pixels;}
    else if(view.endsWith('%')){view=view.first(view.size()-1);unit=Dimension::Percent;}
    int n=0;
    if(!decimal(view,n,unit==Dimension::Percent?100:65535)||n<=0)return false;
    result={n,unit};return true;
}
struct ImageOptions {
    Dimension width,height;
    bool preserve{true},inlineImage{},stay{};
    int declaredSize{-1};
};
std::optional<ImageOptions> parseImageOptions(QByteArrayView header)
{
    if(header.size()>2048)return {};
    ImageOptions options;
    QSet<QByteArray> seen;
    const QByteArray data=header.toByteArray();
    for(const auto &field:data.split(';')){
        if(field.isEmpty())continue;
        const auto eq=field.indexOf('=');
        if(eq<=0)return {};
        const auto name=field.left(eq),value=field.mid(eq+1);
        if(seen.contains(name))return {};
        seen.insert(name);
        if(name=="inline"){
            if(value!="0"&&value!="1")return {};
            options.inlineImage=value=="1";
        }else if(name=="preserveAspectRatio"||name=="doNotMoveCursor"){
            if(value!="0"&&value!="1")return {};
            if(name=="preserveAspectRatio")options.preserve=value=="1";else options.stay=value=="1";
        }else if(name=="width"||name=="height"){
            if(!parseDimension(value,name=="width"?options.width:options.height))return {};
        }else if(name=="size"){
            if(!decimal(value,options.declaredSize,int(MaxBitmapBytes)))return {};
        }else if(name=="name"){
            // Filename metadata is never interpreted as a local path or used
            // to save anything; the length is already bounded by the header.
        }else return {}; // no text/Markdown/PDF/file transfer or unknown modes
    }
    if(!options.inlineImage)return {};
    return options;
}
QSize placement(QSize natural,const ImageOptions &options,QSize grid,QSize cell)
{
    if(grid.isEmpty()||cell.isEmpty())return {};
    const double maxW=double(grid.width())*cell.width(),maxH=double(grid.height())*cell.height();
    const auto pixels=[](Dimension d,double maximum,int c){
        if(d.unit==Dimension::Cells)return double(d.amount)*c;
        if(d.unit==Dimension::Pixels)return double(d.amount);
        if(d.unit==Dimension::Percent)return maximum*d.amount/100.0;
        return 0.0;
    };
    double w=pixels(options.width,maxW,cell.width()),h=pixels(options.height,maxH,cell.height());
    const double aspect=double(natural.width())/natural.height();
    if(w==0&&h==0){w=natural.width();h=natural.height();}
    else if(w==0)w=h*aspect;
    else if(h==0)h=w/aspect;
    else if(options.preserve){const auto scale=std::min(w/natural.width(),h/natural.height());w=natural.width()*scale;h=natural.height()*scale;}
    if(options.preserve){const auto scale=std::min({1.0,maxW/w,maxH/h});w*=scale;h*=scale;}
    else {w=std::min(w,maxW);h=std::min(h,maxH);}
    return {std::clamp(int(std::ceil(w/cell.width())),1,grid.width()),std::clamp(int(std::ceil(h/cell.height())),1,grid.height())};
}
void sendKitty(QByteArray &out,QByteArrayView bytes,int format,QSize natural,QSize cells,bool stay)
{
    if(bytes.isEmpty()||cells.isEmpty())return;
    // Refuse large expansion bursts per feed. Ordinary text remains intact.
    const auto encodedLength=((bytes.size()+2)/3)*4;
    if(encodedLength+encodedLength/100+256>MaxGenerated-out.size())return;
    const auto encoded=bytes.toByteArray().toBase64();
    QByteArray header="\x1b_Ga=T,t=d,q=2,f="+QByteArray::number(format);
    if(format==32)header+=",s="+QByteArray::number(natural.width())+",v="+QByteArray::number(natural.height());
    header+=",c="+QByteArray::number(cells.width())+",r="+QByteArray::number(cells.height());
    if(stay)header+=",C=1";
    for(qsizetype i=0;i<encoded.size();i+=4096){
        const auto count=std::min(qsizetype(4096),encoded.size()-i);
        if(i==0){out+=header;out+=",m=";}
        else out+="\x1b_Gm=";
        out+=(i+count<encoded.size()?'1':'0');
        out+=';';out.append(encoded.constData()+i,count);out+="\x1b\\";
    }
}
void sendRaster(QByteArray &out,const QImage &image,QSize cells,bool stay)
{
    if(image.isNull()||!validDimensions(image.width(),image.height()))return;
    const auto rgba=image.convertToFormat(QImage::Format_RGBA8888);
    if(rgba.isNull()||rgba.bytesPerLine()!=rgba.width()*4)return;
    sendKitty(out,QByteArrayView(reinterpret_cast<const char *>(rgba.constBits()),rgba.sizeInBytes()),32,rgba.size(),cells,stay);
}
void inlineBitmap(QByteArray &out,QByteArrayView header,const QByteArray &encoded,QSize grid,QSize cell,bool preserveCursor)
{
    const auto options=parseImageOptions(header);
    if(!options||encoded.isEmpty()||encoded.size()>((MaxBitmapBytes+2)/3)*4)return;
    const auto decoded=QByteArray::fromBase64Encoding(encoded,QByteArray::AbortOnBase64DecodingErrors);
    if(!decoded||decoded.decoded.isEmpty()||decoded.decoded.size()>MaxBitmapBytes||decoded.decoded.toBase64()!=encoded||
        (options->declaredSize>=0&&options->declaredSize!=decoded.decoded.size()))return;
    const auto &bytes=decoded.decoded;
    const QByteArrayView data(bytes);
    if(data.startsWith(QByteArrayView("\x89PNG\r\n\x1a\n",8))){
        if(data.size()<24||data.sliced(12,4)!=QByteArrayView("IHDR",4)||qFromBigEndian<quint32>(data.data()+8)!=13)return;
        const auto w=qFromBigEndian<quint32>(data.data()+16),h=qFromBigEndian<quint32>(data.data()+20);
        if(w>MaxDimension||h>MaxDimension||!validDimensions(int(w),int(h)))return;
        const QSize size{int(w),int(h)};
        sendKitty(out,data,100,size,placement(size,*options,grid,cell),options->stay||preserveCursor);
        return;
    }
    // Only common raster decoders, never arbitrary Qt image handlers (SVG,
    // PDF, linked files, plugins selected by an untrusted filename, etc.).
    QByteArray format;
    if(data.startsWith(QByteArrayView("\xff\xd8\xff",3)))format="jpeg";
    else if(data.startsWith("GIF87a")||data.startsWith("GIF89a"))format="gif";
    else if(data.size()>=12&&data.startsWith("RIFF")&&data.sliced(8,4)=="WEBP")format="webp";
    else return;
    QByteArray content=bytes;
    QBuffer device(&content);
    if(!device.open(QIODevice::ReadOnly))return;
    QImageReader reader(&device,format);
    reader.setAutoTransform(false);
    const auto size=reader.size();
    if(!validDimensions(size.width(),size.height()))return;
    const auto image=reader.read();
    if(image.isNull()||image.size()!=size)return;
    sendRaster(out,image,placement(size,*options,grid,cell),options->stay||preserveCursor);
}
struct SixelGeometry {int width{},height{},aspectV{1},aspectH{1};bool declaredHeight{};};
struct SixelNumbers {std::array<int,5> values{};int count{};};
bool sixelNumbers(QByteArrayView input,qsizetype &i,SixelNumbers &numbers)
{
    for(;;){
        if(numbers.count>=int(numbers.values.size())||!readNumber(input,i,numbers.values[numbers.count],65535))return false;
        ++numbers.count;
        if(i==input.size()||input[i]!=';')return true;
        ++i;
    }
}
std::array<QRgb,256> sixelPalette()
{
    std::array<QRgb,256> palette{};
    const std::array<QRgb,16> base{qRgb(0,0,0),qRgb(0,0,204),qRgb(204,0,0),qRgb(0,204,0),
        qRgb(204,0,204),qRgb(0,204,204),qRgb(204,204,0),qRgb(204,204,204),
        qRgb(85,85,85),qRgb(85,85,255),qRgb(255,85,85),qRgb(85,255,85),
        qRgb(255,85,255),qRgb(85,255,255),qRgb(255,255,85),qRgb(255,255,255)};
    std::copy(base.begin(),base.end(),palette.begin());
    for(int index=16;index<232;++index){
        const int n=index-16;
        const auto component=[](int v){return v?55+40*v:0;};
        palette[index]=qRgb(component(n/36),component((n/6)%6),component(n%6));
    }
    for(int index=232;index<256;++index)palette[index]=qRgb(8+(index-232)*10,8+(index-232)*10,8+(index-232)*10);
    return palette;
}
bool sixelPass(QByteArrayView body,SixelGeometry &geometry,std::array<QRgb,256> &palette,int registers,QImage *image=nullptr)
{
    int x=0,y=0,color=0,operationCount=0;
    for(qsizetype i=0;i<body.size();){
        char c=body[i++];
        if(c=='\r'||c=='\n')continue;
        if(c=='$'){x=0;continue;}
        if(c=='-'){x=0;y+=6;if(y>=MaxDimension)return false;continue;}
        if(c=='#'||c=='"'){
            SixelNumbers numbers;
            if(!sixelNumbers(body,i,numbers))return false;
            const auto &n=numbers.values;
            if(c=='#'){
                if((numbers.count!=1&&numbers.count!=5)||n[0]>=registers)return false;
                color=n[0];
                if(numbers.count==5){
                    if(n[1]==2&&n[2]<=100&&n[3]<=100&&n[4]<=100)
                        palette[color]=qRgb(n[2]*255/100,n[3]*255/100,n[4]*255/100);
                    else if(n[1]==1&&n[2]<=360&&n[3]<=100&&n[4]<=100){
                        // DEC hue zero is blue; Qt HSL hue zero is red.
                        palette[color]=QColor::fromHslF(((n[2]+240)%360)/360.0,n[4]/100.0,n[3]/100.0).rgb();
                    }else return false;
                }
            }else {
                if((numbers.count!=2&&numbers.count!=4)||n[0]<1||n[1]<1||n[0]>100||n[1]>100)return false;
                geometry.aspectV=n[0];geometry.aspectH=n[1];
                if(numbers.count==4){
                    if(n[2]>MaxDimension||n[3]>MaxDimension||qint64(n[2])*n[3]>MaxPixels)return false;
                    geometry.width=std::max(geometry.width,n[2]);geometry.height=std::max(geometry.height,n[3]);
                    geometry.declaredHeight=n[3]>0;
                }
            }
            continue;
        }
        int repeat=1;
        if(c=='!'){
            if(!readNumber(body,i,repeat,MaxDimension)||repeat<1||i>=body.size())return false;
            c=body[i++];
        }
        if(c<'?'||c>'~'||repeat>MaxDimension-x||y+6>MaxDimension||operationCount>MaxSixelOperations-repeat)return false;
        operationCount+=repeat;
        geometry.width=std::max(geometry.width,x+repeat);
        // The raster declaration may trim the last sixel row; set bits can
        // extend the image, while padding zero bits cannot extend it.
        const int mask=c-'?';
        if(!geometry.declaredHeight)geometry.height=std::max(geometry.height,y+6);
        for(int bit=0;bit<6;++bit)if(mask&(1<<bit)){
            geometry.height=std::max(geometry.height,y+bit+1);
            if(image){
                if(y+bit>=image->height()||x+repeat>image->width())return false;
                auto *line=reinterpret_cast<QRgb*>(image->scanLine(y+bit));
                std::fill(line+x,line+x+repeat,palette[color]);
            }
        }
        x+=repeat;
        if(qint64(geometry.width)*geometry.height>MaxPixels)return false;
    }
    return validDimensions(geometry.width,geometry.height);
}
bool sixelBitmap(QByteArray &out,QByteArrayView body,int mode,int aspect,QSize grid,QSize cell,QColor background,
                 std::array<QRgb,256> &palette,int registers,bool preserveCursor)
{
    SixelGeometry geometry;geometry.aspectV=aspect;
    auto finalPalette=palette;
    if(!sixelPass(body,geometry,finalPalette,registers))return false;
    QImage image(geometry.width,geometry.height,QImage::Format_ARGB32);
    if(image.isNull())return false;
    image.fill(mode==1?QColor(Qt::transparent):(background.isValid()?background:QColor(Qt::black)));
    SixelGeometry check;check.aspectV=aspect;
    auto drawPalette=palette;
    if(!sixelPass(body,check,drawPalette,registers,&image))return false;
    const auto scaledHeight=std::clamp(qint64(geometry.height)*geometry.aspectV/geometry.aspectH,qint64(1),qint64(MaxDimension));
    ImageOptions options;
    const QSize displaySize(geometry.width,int(scaledHeight));
    sendRaster(out,image,placement(displaySize,options,grid,cell),preserveCursor);
    palette=finalPalette;
    return true;
}
void appendReply(QList<LegacyGraphics::Reply> *replies,qsizetype offset,const QByteArray &bytes)
{
    // Bound per-feed adapter-generated replies on hostile query bursts.
    if(replies&&replies->size()<128)replies->append({offset,bytes});
}
int sixelAspect(int parameter)
{
    // DEC VT300 P1 macro aspect ratio is vertical:horizontal. Explicit
    // raster attributes override this initial ratio.
    constexpr std::array<int,10> ratios{2,2,5,3,3,2,2,1,1,1};
    return parameter>=0&&parameter<int(ratios.size())?ratios[parameter]:2;
}
bool needsScan(QByteArrayView input)
{
    for(qsizetype i=input.indexOf(Esc);i>=0;i=input.indexOf(Esc,i+1)){
        if(i+1==input.size())return true;
        const auto next=input[i+1];
        if(next==']'||next=='P'||next=='_'||next=='^'||next=='X'||next=='c'||
            (next=='['&&(i+2==input.size()||input[i+2]=='?')))return true;
    }
    return false;
}
}
void LegacyGraphics::reset()
{
    m_state=State::Ground;m_osc=m_discard=m_multipart=false;m_sixelBackground=0;m_sixelAspect=2;m_registerCount=256;m_privatePalette=true;m_sharedPalette.reset();
    m_probe.clear();m_payload.clear();m_multipartHeader.clear();m_multipartData.clear();
}
void LegacyGraphics::startGraphics(Kind kind,bool osc)
{
    m_kind=kind;m_osc=osc;m_discard=false;m_payload.clear();m_probe.clear();m_state=State::Graphics;
}
void LegacyGraphics::cancelGraphics()
{
    m_payload.clear();m_probe.clear();m_discard=false;m_multipart=false;
    m_multipartData.clear();m_multipartHeader.clear();m_state=State::Ground;
}
void LegacyGraphics::finishGraphics(QByteArray &out,QSize grid,QSize cell,QColor background,QList<Reply> *replies,bool preserveCursor,qreal cellScale)
{
    if(m_discard){cancelGraphics();return;}
    switch(m_kind){
    case Kind::Sixel:{
        auto palette=!m_privatePalette&&m_sharedPalette?*m_sharedPalette:sixelPalette();
        if(sixelBitmap(out,m_payload,m_sixelBackground,m_sixelAspect,grid,cell,background,palette,m_registerCount,preserveCursor)&&!m_privatePalette)
            m_sharedPalette=palette;
        break;
    }
    case Kind::Mark:
        // Wire-offset event: do not render text, move the cursor, or reply.
        if(m_payload.isEmpty()&&replies&&replies->size()<128
            &&std::count_if(replies->cbegin(),replies->cend(),[](const auto &event){return event.mark;})<8)
            replies->append({out.size(),{},true});
        break;
    case Kind::CellSize:
        if(m_payload.isEmpty()&&!cell.isEmpty()&&std::isfinite(cellScale)&&cellScale>=0.25&&cellScale<=16)
            appendReply(replies,out.size(),QByteArray("\x1b]1337;ReportCellSize=")+QByteArray::number(cell.height()/cellScale,'f',2)+';'+QByteArray::number(cell.width()/cellScale,'f',2)+';'+QByteArray::number(cellScale,'g',5)+"\x1b\\");
        break;
    case Kind::File:{
        const auto separator=m_payload.indexOf(':');
        if(separator>=0&&separator<=2048)inlineBitmap(out,QByteArrayView(m_payload).first(separator),m_payload.mid(separator+1),grid,cell,preserveCursor);
        break;
    }
    case Kind::Multipart:
        m_multipartData.clear();m_multipartHeader.clear();
        m_multipart=bool(parseImageOptions(m_payload));
        if(m_multipart)m_multipartHeader=m_payload;
        break;
    case Kind::Part:
        if(m_multipart){
            if(m_multipartData.size()+m_payload.size()>MaxEncoded){m_multipart=false;m_multipartData.clear();m_multipartHeader.clear();}
            else m_multipartData+=m_payload;
        }
        break;
    case Kind::End:
        if(m_multipart&&m_payload.isEmpty())inlineBitmap(out,m_multipartHeader,m_multipartData,grid,cell,preserveCursor);
        m_multipart=false;m_multipartHeader.clear();m_multipartData.clear();
        break;
    }
    m_payload.clear();m_discard=false;m_state=State::Ground;
}
void LegacyGraphics::finishCsi(QByteArray &output,QList<Reply> *replies,QSize grid,QSize cell)
{
    if(m_probe=="\x1b[?1070$p"){
        appendReply(replies,output.size(),m_privatePalette?QByteArray("\x1b[?1070;1$y"):QByteArray("\x1b[?1070;2$y"));
    }else if(m_probe.startsWith("\x1b[?")&&m_probe.endsWith('S')){
        // XTSMGRAPHICS: bounded Sixel capability discovery. Geometry is
        // read-only; never promise a raster outside our per-image area cap.
        const auto params=m_probe.mid(3,m_probe.size()-4).split(';');
        int item=0,action=0,value=0,extra=0;
        if(params.size()>=2&&params.size()<=4&&decimal(params[0],item,65535)&&decimal(params[1],action,65535)
            &&(params.size()<3||params[2].isEmpty()||decimal(params[2],value,65535))
            &&(params.size()<4||params[3].isEmpty()||decimal(params[3],extra,65535))){
            int status=0;QByteArray result;
            if(item!=1&&item!=2)status=1; // no ReGIS renderer
            else if(action<1||action>4)status=2;
            else if(item==1){
                if(action==2){m_registerCount=256;m_sharedPalette.reset();}
                else if(action==3){
                    if(params.size()!=3||value<1||value>256)status=3;
                    else m_registerCount=value;
                }
                if(!status)result=QByteArray::number(action==4?256:m_registerCount);
            }else if(action==2||action==3)status=3;
            else if(action==4)result=QByteArray::number(MaxDimension)+';'+QByteArray::number(MaxPixels/MaxDimension);
            else if(grid.isEmpty()||cell.isEmpty())status=3;
            else{
                const auto w=std::clamp(qint64(grid.width())*cell.width(),qint64(1),qint64(MaxDimension));
                const auto h=std::clamp(qint64(grid.height())*cell.height(),qint64(1),qMin(qint64(MaxDimension),qint64(MaxPixels)/w));
                result=QByteArray::number(w)+';'+QByteArray::number(h);
            }
            QByteArray reply="\x1b[?"+QByteArray::number(item)+';'+QByteArray::number(status);
            if(!result.isEmpty())reply+=';'+result;
            reply+='S';appendReply(replies,output.size(),reply);
        }else output+=m_probe;
    }else{
        // Preserve the original native CSI including unrelated modes in
        // combined set/reset commands. Only track exact numeric mode 1070.
        if(m_probe.startsWith("\x1b[?")&&(m_probe.endsWith('h')||m_probe.endsWith('l'))){
            const auto body=m_probe.mid(3,m_probe.size()-4);
            bool numeric=!body.isEmpty();
            for(const auto c:body)if(!digit(c)&&c!=';'){numeric=false;break;}
            if(numeric&&body.split(';').contains("1070")){
                m_privatePalette=m_probe.endsWith('h');
            }
        }
        output+=m_probe;
    }
    m_probe.clear();m_state=State::Ground;
}
std::optional<QByteArray> LegacyGraphics::translate(QByteArrayView input,QSize grid,QSize cell,QColor background,QList<Reply> *replies,bool preserveCursor,qreal cellScale)
{
    if(m_state==State::Ground&&!needsScan(input))return std::nullopt;
    QByteArray output;output.reserve(input.size());
    const auto stringByte=[this,&output](char byte){
        output+=byte;
        if(byte==Can||byte==Sub||(m_osc&&byte==Bel))m_state=State::Ground;
        else if(byte==Esc)m_state=State::StringEscape;
        else m_state=State::String;
    };
    const auto probeMismatch=[this,&output](char byte){
        output+=m_probe;m_probe.clear();
        if(byte==Can||byte==Sub||(m_osc&&byte==Bel))m_state=State::Ground;
        else if(byte==Esc)m_state=State::StringEscape;
        else m_state=State::String;
    };
    // Recognize exact top-level prefixes only. OSC 7/8/52/133, DECRQSS,
    // Kitty APC and all other VT byte streams retain their original bytes.
    for(qsizetype i=0;i<input.size();++i){
        const char byte=input[i];
        switch(m_state){
        case State::Ground:{
            if(byte==Esc){m_state=State::Escape;break;}
            const auto next=input.indexOf(Esc,i);
            const auto count=next<0?input.size()-i:next-i;
            output.append(input.data()+i,count);i+=count-1;
            break;
        }
        case State::Escape:
            if(byte=='['){m_probe=QByteArray(1,Esc)+byte;m_state=State::CsiProbe;}
            else if(byte==']'||byte=='P'){
                m_probe=QByteArray(1,Esc)+byte;m_osc=byte==']';
                m_state=m_osc?State::OscProbe:State::DcsProbe;
            }else {
                output+=Esc;
                if(byte==Esc)break;
                output+=byte;
                if(byte=='_'||byte=='^'||byte=='X'){m_osc=false;m_state=State::String;}
                else {m_state=State::Ground;if(byte=='c'){m_multipart=false;m_multipartData.clear();m_multipartHeader.clear();m_privatePalette=true;m_registerCount=256;m_sharedPalette.reset();}}
            }
            break;
        case State::CsiProbe:
            // Only private CSIs are candidates. Give ordinary SGR/navigation
            // bytes straight back to the native parser, including fragments.
            if(m_probe.size()==2&&byte!='?'){
                output+=m_probe;m_probe.clear();m_state=State::Ground;
                if(byte==Esc)m_state=State::Escape;
                else output+=byte;
            }else if(byte==Esc){output+=m_probe;m_probe.clear();m_state=State::Escape;}
            else{
                m_probe+=byte;
                if(byte>=0x40&&byte<=0x7e)finishCsi(output,replies,grid,cell);
                else if(m_probe.size()>128||byte==Can||byte==Sub){output+=m_probe;m_probe.clear();m_state=State::Ground;}
            }
            break;
        case State::OscProbe:{
            m_probe+=byte;
            struct Prefix{QByteArrayView bytes;Kind kind;};
            const std::array<Prefix,6> prefixes{{
                {"\x1b]1337;File=",Kind::File},{"\x1b]1337;MultipartFile=",Kind::Multipart},
                {"\x1b]1337;FilePart=",Kind::Part},{"\x1b]1337;FileEnd",Kind::End},
                {"\x1b]1337;ReportCellSize",Kind::CellSize},{"\x1b]1337;SetMark",Kind::Mark}}};
            bool possible=false;
            for(const auto &prefix:prefixes)if(prefix.bytes.startsWith(QByteArrayView(m_probe))){
                possible=true;
                if(prefix.bytes.size()==m_probe.size()){
                    if(prefix.kind==Kind::Mark&&!replies){
                        output+=m_probe;
                        m_probe.clear();
                        m_state=State::String;
                    }else startGraphics(prefix.kind,true);
                }
                break;
            }
            if(!possible)probeMismatch(byte);
            break;
        }
        case State::DcsProbe:
            if((digit(byte)||byte==';')&&m_probe.size()<34)m_probe+=byte;
            else if(byte=='q'){
                const auto params=m_probe.mid(2).split(';');
                int mode=0,aspect=0,gridParameter=0;
                if(params.size()<=3&&(params[0].isEmpty()||decimal(params[0],aspect,65535))&&
                    (params.size()<2||params[1].isEmpty()||decimal(params[1],mode,2))&&
                    (params.size()<3||params[2].isEmpty()||decimal(params[2],gridParameter,65535))){
                    m_sixelBackground=mode;m_sixelAspect=sixelAspect(aspect);startGraphics(Kind::Sixel,false);
                }else {m_probe+=byte;probeMismatch(byte);}
            }else {m_probe+=byte;probeMismatch(byte);}
            break;
        case State::String:stringByte(byte);break;
        case State::StringEscape:
            output+=byte;
            if(byte=='\\'||byte==Can||byte==Sub||(m_osc&&byte==Bel))m_state=State::Ground;
            else if(byte!=Esc)m_state=State::String;
            break;
        case State::Graphics:
            if(m_osc&&byte==Bel)finishGraphics(output,grid,cell,background,replies,preserveCursor,cellScale);
            else if(byte==Esc)m_state=State::GraphicsEscape;
            else if(byte==Can||byte==Sub)cancelGraphics();
            else if(!m_discard){
                if(m_payload.size()>=MaxEncoded){m_discard=true;m_payload.clear();}
                else m_payload+=byte;
            }
            break;
        case State::GraphicsEscape:
            if(byte=='\\'||(m_osc&&byte==Bel))finishGraphics(output,grid,cell,background,replies,preserveCursor,cellScale);
            else if(byte==Can||byte==Sub)cancelGraphics();
            else {m_discard=true;m_payload.clear();if(byte!=Esc)m_state=State::Graphics;}
            break;
        }
    }
    return output;
}
}
