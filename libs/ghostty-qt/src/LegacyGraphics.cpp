// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "LegacyGraphics.h"

#include <QBuffer>
#include <QFont>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QSet>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextCursor>
#include <QTextList>
#include <QTextListFormat>
#include <QTextTable>
#include <QUrl>
#include <QVector>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace GhosttyQt {
namespace {
constexpr qsizetype MaxDownloadBytes=16*1024*1024;
constexpr qsizetype MaxLegacyPayload=2*1024*1024;
constexpr qsizetype MaxFileTransferEncoded=((MaxDownloadBytes+2)/3)*4;
constexpr qsizetype MaxInlineDocumentBytes=256*1024,MaxInlineDocumentOutputBytes=2*1024*1024;
constexpr qsizetype MaxInlineDocumentLines=16*1024;
constexpr qsizetype MaxBitmapBytes=1024*1024,MaxGenerated=12*1024*1024;
constexpr qsizetype MaxAnimationDecodedBytes=8*1024*1024,MaxAnimationEncodedBytes=11*1024*1024;
constexpr qsizetype MaxIndexedSixelBytes=32*1024*1024;
constexpr qsizetype MaxIndexedSixelImages=1024;
constexpr qsizetype MaxAccessibleImageNames=256,MaxAccessibleFileNameBytes=512,MaxAccessibleFileNameCharacters=128;
constexpr int MaxAnimationFrames=32;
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
QString safeAccessibleFileName(QByteArrayView bytes)
{
    if(bytes.isEmpty()||bytes.size()>1024)return {};
    QString name=QString::fromUtf8(bytes.data(),bytes.size()).normalized(QString::NormalizationForm_C);
    name=name.mid(std::max(name.lastIndexOf(QLatin1Char('/')),name.lastIndexOf(QLatin1Char('\\')))+1);
    QString safe;
    safe.reserve(name.size());
    for(const QChar character:name){
        const ushort code=character.unicode();
        const bool bidiControl=(code>=0x202a&&code<=0x202e)||(code>=0x2066&&code<=0x2069)||code==0x200e||code==0x200f;
        if(character.category()==QChar::Other_Control||bidiControl){
            if(!safe.isEmpty()&&!safe.endsWith(QLatin1Char(' ')))safe.append(QLatin1Char(' '));
        }else safe.append(character);
    }
    safe=safe.simplified();
    if(safe.size()>MaxAccessibleFileNameCharacters){
        safe.truncate(MaxAccessibleFileNameCharacters);
        if(!safe.isEmpty()&&safe.back().isHighSurrogate())safe.chop(1);
        safe.append(QChar(0x2026));
    }
    return safe;
}
struct ImageOptions {
    Dimension width,height;
    bool preserve{true},inlineImage{},stay{};
    int advertisedSize{};
    QString accessibleFileName;
    QString inlineDocumentSourcePath;
    QString type,mode;
};
std::optional<ImageOptions> parseFileOptions(QByteArrayView header,bool allowDownload=false)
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
            int advertisedSize=0;
            if(!decimal(value,advertisedSize,std::numeric_limits<int>::max()))return {};
            options.advertisedSize=advertisedSize;
        }else if(name=="name"){
            const auto decoded=QByteArray::fromBase64Encoding(value,QByteArray::AbortOnBase64DecodingErrors);
            if(decoded&&decoded.decoded.size()<=1024&&decoded.decoded.toBase64()==value){
                options.accessibleFileName=safeAccessibleFileName(decoded.decoded);
                QStringDecoder decoder{QStringDecoder::Utf8};
                const QString sourcePath=decoder(decoded.decoded);
                bool safePath=!decoder.hasError()&&!sourcePath.contains(QChar::Null);
                for(const QChar character:sourcePath){
                    const ushort code=character.unicode();
                    const bool bidi=(code>=0x202a&&code<=0x202e)||(code>=0x2066&&code<=0x2069)||code==0x200e||code==0x200f;
                    if(character.category()==QChar::Other_Control||bidi){safePath=false;break;}
                }
                if(safePath)options.inlineDocumentSourcePath=sourcePath;
            }
        }else if(name=="type"||name=="mode"){
            if(value.size()>128)return {};
            if(name=="type")options.type=QString::fromLatin1(value);
            else{
                if(value!="regular"&&value!="wide")return {};
                options.mode=QString::fromLatin1(value);
            }
        }else return {};
    }
    if(!options.inlineImage&&!allowDownload)return {};
    return options;
}
quint32 allocateImageNumber(quint32 &nextImageNumber,const LegacyGraphics::ImageIdAllocator &allocateImageId)
{
    if(allocateImageId){
        const auto imageId=allocateImageId();
        if(imageId){
            nextImageNumber=imageId==std::numeric_limits<quint32>::max()?1:imageId+1;
            return imageId;
        }
        return 0;
    }
    const auto imageId=nextImageNumber?nextImageNumber:1;
    nextImageNumber=imageId==std::numeric_limits<quint32>::max()?1:imageId+1;
    return imageId;
}
void appendAccessibleFileNameReply(QList<LegacyGraphics::Reply> *replies,qsizetype offset,quint32 imageId,const QString &fileName)
{
    if(!replies||replies->size()>=128||!imageId||fileName.isEmpty())return;
    LegacyGraphics::Reply reply;
    reply.offset=offset;
    reply.accessibleImageId=imageId;
    reply.accessibleFileName=fileName;
    replies->append(std::move(reply));
}
quint32 nextFileTransferId(quint32 &next)
{
    if(!next)next=1;
    const auto id=next++;
    if(!next)next=1;
    return id;
}
int decodedProgressBytes(QByteArrayView encoded)
{
    if(encoded.isEmpty())return 0;
    auto decoded=(encoded.size()/4)*3;
    if(encoded.size()%4==0&&encoded.endsWith("=="))decoded-=2;
    else if(encoded.size()%4==0&&encoded.endsWith('='))--decoded;
    return int(std::clamp(decoded,qsizetype(0),MaxDownloadBytes));
}
void appendFileTransferProgressReply(QList<LegacyGraphics::Reply> *replies,qsizetype offset,quint32 id,
                                     const QString &name,int receivedBytes,int advertisedSize,bool active)
{
    if(!replies||replies->size()>=128||!id)return;
    LegacyGraphics::Reply reply;
    reply.offset=offset;
    reply.fileTransferProgress=true;
    reply.fileTransferActive=active;
    reply.fileTransferId=id;
    reply.fileTransferName=name;
    reply.fileTransferReceivedBytes=receivedBytes;
    reply.fileTransferSize=advertisedSize;
    replies->append(std::move(reply));
}
bool appendFileTransferReply(QList<LegacyGraphics::Reply> *replies,qsizetype offset,const ImageOptions &options,
                             quint32 transferId,QByteArrayView encoded)
{
    if(!replies||replies->size()>=128||encoded.size()>MaxFileTransferEncoded||!transferId)return false;
    const auto encodedBytes=encoded.toByteArray();
    const auto decoded=QByteArray::fromBase64Encoding(encodedBytes,QByteArray::AbortOnBase64DecodingErrors);
    if(!decoded||decoded.decoded.size()>MaxDownloadBytes||decoded.decoded.toBase64()!=encodedBytes)return false;
    LegacyGraphics::Reply reply;
    reply.offset=offset;
    reply.fileTransfer=true;
    reply.fileTransferId=transferId;
    reply.fileTransferName=options.accessibleFileName.isEmpty()?QStringLiteral("Unnamed file"):options.accessibleFileName;
    reply.fileTransferContents=decoded.decoded;
    replies->append(std::move(reply));
    return true;
}
QString sanitizeInlineText(QString text)
{
    QString safe;
    safe.reserve(text.size());
    for(qsizetype index=0;index<text.size();++index){
        const QChar character=text.at(index);
        if(character==QLatin1Char('\r')){
            safe.append(QLatin1Char('\n'));
            if(index+1<text.size()&&text.at(index+1)==QLatin1Char('\n'))++index;
        }else if(character==QLatin1Char('\n')){
            safe.append(QLatin1Char('\n'));
        }else if(character==QLatin1Char('\t')){
            safe.append(QStringLiteral("    "));
        }else{
            const ushort code=character.unicode();
            const bool bidiControl=(code>=0x202a&&code<=0x202e)||(code>=0x2066&&code<=0x2069)
                ||code==0x200e||code==0x200f||code==0x061c;
            if(character.category()!=QChar::Other_Control&&!bidiControl)safe.append(character);
        }
    }
    return safe;
}
QString prepareInlineMarkdown(QString source)
{
    const auto lines=source.split(QLatin1Char('\n'));
    QStringList body;
    QHash<QString,QString> definitions;
    QHash<QString,int> numbers;
    QStringList order;
    QString activeDefinition;
    const QRegularExpression definition(QStringLiteral("^ {0,3}\\[\\^([^]\\r\\n]+)\\]:[ \\t]*(.*)$"));
    const QRegularExpression fence(QStringLiteral("^ {0,3}(`{3,}|~{3,})"));
    bool inFence=false;
    QChar fenceCharacter;
    int fenceLength=0;
    for(const auto &line:lines){
        const auto fenceMatch=fence.match(line);
        if(fenceMatch.hasMatch()){
            const auto token=fenceMatch.captured(1);
            if(!inFence){inFence=true;fenceCharacter=token.front();fenceLength=token.size();}
            else if(token.front()==fenceCharacter&&token.size()>=fenceLength){inFence=false;fenceLength=0;}
            body.append(line);
            continue;
        }
        if(!inFence){
            const auto footnote=definition.match(line);
            if(footnote.hasMatch()){
                activeDefinition=footnote.captured(1).toCaseFolded();
                definitions.insert(activeDefinition,footnote.captured(2));
                continue;
            }
            if(!activeDefinition.isEmpty()&&line.startsWith(QStringLiteral("    "))){
                definitions[activeDefinition]+=QLatin1Char(' ')+line.mid(4).trimmed();
                continue;
            }
            activeDefinition.clear();
            static const QRegularExpression quote(QStringLiteral("^([ \\t]*)(?:>[ \\t]?)+"));
            const auto quoted=quote.match(line);
            QString prepared=line;
            if(quoted.hasMatch()){
                QString prefix=quoted.captured(1);
                for(qsizetype depth=0;depth<quoted.captured(0).count(QLatin1Char('>'));++depth)prefix+=QStringLiteral("│ ");
                prepared=prefix+line.mid(quoted.capturedLength());
            }
            static const QRegularExpression task(QStringLiteral("^([ \\t]*(?:[-+*]|[0-9]+[.)])[ \\t]+)\\[([ xX])\\][ \\t]*"));
            const auto taskMatch=task.match(prepared);
            if(taskMatch.hasMatch()){
                const auto checkbox=taskMatch.captured(2).trimmed().isEmpty()?QStringLiteral("☐ "):QStringLiteral("☑ ");
                prepared.replace(0,taskMatch.capturedLength(),taskMatch.captured(1)+checkbox);
            }
            body.append(std::move(prepared));
        }else body.append(line);
    }
    if(definitions.isEmpty())return body.join(QLatin1Char('\n'));

    inFence=false;
    QStringList resolved;
    for(const auto &line:body){
        const auto fenceMatch=fence.match(line);
        if(fenceMatch.hasMatch()){
            const auto token=fenceMatch.captured(1);
            if(!inFence){inFence=true;fenceCharacter=token.front();fenceLength=token.size();}
            else if(token.front()==fenceCharacter&&token.size()>=fenceLength){inFence=false;fenceLength=0;}
            resolved.append(line);
            continue;
        }
        if(inFence){resolved.append(line);continue;}
        static const QRegularExpression reference(QStringLiteral("\\[\\^([^]\\r\\n]+)\\]"));
        QString prepared=line;
        auto iterator=reference.globalMatch(line);
        qsizetype shifted=0;
        while(iterator.hasNext()){
            const auto match=iterator.next();
            const auto key=match.captured(1).toCaseFolded();
            if(!definitions.contains(key))continue;
            if(!numbers.contains(key)){
                numbers.insert(key,order.size()+1);
                order.append(key);
            }
            const auto replacement=QStringLiteral("[")+QString::number(numbers.value(key))+QLatin1Char(']');
            prepared.replace(match.capturedStart()+shifted,match.capturedLength(),replacement);
            shifted+=replacement.size()-match.capturedLength();
        }
        resolved.append(std::move(prepared));
    }
    if(order.isEmpty())return source;
    resolved.append(QString());
    resolved.append(QStringLiteral("---"));
    resolved.append(QString());
    resolved.append(QStringLiteral("### Footnotes"));
    resolved.append(QString());
    for(const auto &key:order)resolved.append(QString::number(numbers.value(key))+QStringLiteral(". ")+definitions.value(key));
    return resolved.join(QLatin1Char('\n'));
}
QString linkifyMarkdownAutoLinks(QString source)
{
    const QRegularExpression fence(QStringLiteral("^ {0,3}(`{3,}|~{3,})"));
    const QRegularExpression link(QStringLiteral("^(https?://[^\\s<>]+|www\\.[^\\s<>]+|[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\\.[A-Za-z]{2,})"),QRegularExpression::CaseInsensitiveOption);
    const auto lines=source.split(QLatin1Char('\n'));
    QStringList result;
    bool inFence=false;
    QChar fenceCharacter;
    int fenceLength=0;
    for(const auto &line:lines){
        const auto fenceMatch=fence.match(line);
        if(fenceMatch.hasMatch()){
            const auto token=fenceMatch.captured(1);
            if(!inFence){inFence=true;fenceCharacter=token.front();fenceLength=token.size();}
            else if(token.front()==fenceCharacter&&token.size()>=fenceLength){inFence=false;fenceLength=0;}
            result.append(line);
            continue;
        }
        if(inFence){result.append(line);continue;}
        QString safeLine;
        QString transformed;
        for(qsizetype index=0;index<line.size();){
            if(line.at(index)==QLatin1Char('`')){
                qsizetype end=index;
                while(end<line.size()&&line.at(end)==QLatin1Char('`'))++end;
                const auto delimiter=line.mid(index,end-index);
                const auto close=line.indexOf(delimiter,end);
                if(close>=0){
                    safeLine+=line.mid(index,close+delimiter.size()-index);
                    index=close+delimiter.size();
                    continue;
                }
            }
            if(line.at(index)==QLatin1Char('<')){
                const auto close=line.indexOf(QLatin1Char('>'),index+1);
                if(close>index&&close-index<=2048){
                    const auto tag=line.mid(index+1,close-index-1).trimmed();
                    const auto first=tag.isEmpty()?QChar{}:tag.front();
                    const bool htmlTag=!tag.contains(QLatin1Char('<'))&&!tag.contains(QLatin1Char('@'))
                        &&(first==QLatin1Char('/')||first==QLatin1Char('!')||first.isLetter())
                        &&!tag.startsWith(QStringLiteral("http"),Qt::CaseInsensitive)
                        &&!tag.startsWith(QStringLiteral("mailto:"),Qt::CaseInsensitive);
                    if(htmlTag){index=close+1;continue;}
                }
            }
            safeLine.append(line.at(index));
            ++index;
        }
        for(qsizetype index=0;index<safeLine.size();){
            if(safeLine.mid(index).startsWith(QStringLiteral("]("))){
                const auto close=safeLine.indexOf(QLatin1Char(')'),index+2);
                if(close>=0){transformed+=safeLine.mid(index,close-index+1);index=close+1;continue;}
            }
            const auto previous=index?safeLine.at(index-1):QChar{};
            const bool validBoundary=index==0||previous.isSpace()||QStringLiteral("([{\"'=,:;").contains(previous);
            if(validBoundary){
                const auto match=link.matchView(QStringView(safeLine).mid(index));
                if(match.hasMatch()){
                    auto display=match.captured(1);
                    while(!display.isEmpty()&&QStringLiteral(".,;:!?)]}").contains(display.back()))display.chop(1);
                    if(!display.isEmpty()){
                        auto destination=display;
                        if(display.startsWith(QStringLiteral("www."),Qt::CaseInsensitive))destination=QStringLiteral("https://")+display;
                        else if(!display.contains(QLatin1Char(':'))&&display.contains(QLatin1Char('@')))destination=QStringLiteral("mailto:")+display;
                        transformed+=QStringLiteral("[")+display+QStringLiteral("](<")+destination+QStringLiteral(">)");
                        index+=display.size();
                        continue;
                    }
                }
            }
            transformed.append(safeLine.at(index++));
        }
        result.append(std::move(transformed));
    }
    return result.join(QLatin1Char('\n'));
}
QString tableCellText(const QTextTableCell &cell)
{
    auto cursor=cell.firstCursorPosition();
    cursor.setPosition(cell.lastCursorPosition().position(),QTextCursor::KeepAnchor);
    auto text=cursor.selectedText();
    text.replace(QChar::ParagraphSeparator,QLatin1Char(' '));
    text.replace(QChar::LineSeparator,QLatin1Char(' '));
    return text.simplified();
}
QByteArray renderMarkdownTable(const QTextTable &table,int columns,bool wide)
{
    const int rowCount=table.rows(),columnCount=table.columns();
    if(rowCount<=0||columnCount<=0||rowCount>MaxInlineDocumentLines||columnCount>128)return {};
    QVector<QStringList> cells(rowCount,QStringList(columnCount));
    QVector<int> widths(columnCount,1);
    int total=3*(columnCount-1);
    for(int row=0;row<rowCount;++row){
        for(int column=0;column<columnCount;++column){
            auto text=tableCellText(table.cellAt(row,column));
            text.replace(QChar::ObjectReplacementCharacter,QStringLiteral("image omitted"));
            cells[row][column]=text;
            widths[column]=qMax(widths[column],qMin(64,text.size()));
        }
    }
    for(const int width:widths)total+=width;
    if(!wide&&columns>0&&total>columns){
        QByteArray output;
        for(int row=1;row<rowCount;++row){
            if(row>1)output+="\r\n";
            for(int column=0;column<columnCount;++column){
                if(column>0)output+="\r\n";
                const auto label=cells[0][column].isEmpty()?QStringLiteral("Column ")+QString::number(column+1):cells[0][column];
                output+=label.toUtf8()+QByteArray(": ")+cells[row][column].toUtf8();
            }
        }
        if(rowCount==1){
            for(int column=0;column<columnCount;++column){if(column)output+=" │ ";output+=cells[0][column].toUtf8();}
        }
        return output;
    }
    QByteArray output;
    for(int row=0;row<rowCount;++row){
        if(row)output+="\r\n";
        if(row==1){
            for(int column=0;column<columnCount;++column){
                if(column)output+="─┼─";
                for(int cell=0;cell<widths[column];++cell)output+="─";
            }
            output+="\r\n";
        }
        for(int column=0;column<columnCount;++column){
            if(column)output+=" │ ";
            const auto value=cells[row][column];
            output+=value.toUtf8();
            output+=QByteArray(qMax(0,widths[column]-value.size()),' ');
        }
    }
    return output;
}
QString documentLanguage(QString type,QString fileName)
{
    type=type.trimmed().toLower();
    fileName=fileName.toLower();
    const auto slash=type.lastIndexOf(QLatin1Char('/'));
    if(slash>=0)type=type.mid(slash+1);
    const auto dot=fileName.lastIndexOf(QLatin1Char('.'));
    if(type.isEmpty()&&dot>=0)type=fileName.mid(dot+1);
    if(type==QLatin1String("x-c++src")||type==QLatin1String("x-c++hdr"))return QStringLiteral("cpp");
    if(type==QLatin1String("x-python"))return QStringLiteral("python");
    if(type==QLatin1String("x-shellscript"))return QStringLiteral("shell");
    if(type==QLatin1String("x-yaml"))return QStringLiteral("yaml");
    if(type==QLatin1String("x-javascript"))return QStringLiteral("javascript");
    if(type==QLatin1String("json")||type==QLatin1String("python")||type==QLatin1String("py")
        ||type==QLatin1String("cpp")||type==QLatin1String("c++")||type==QLatin1String("c")
        ||type==QLatin1String("h")||type==QLatin1String("hpp")||type==QLatin1String("js")
        ||type==QLatin1String("javascript")||type==QLatin1String("ts")||type==QLatin1String("typescript")
        ||type==QLatin1String("rs")||type==QLatin1String("rust")||type==QLatin1String("go")
        ||type==QLatin1String("sh")||type==QLatin1String("bash")||type==QLatin1String("shell")
        ||type==QLatin1String("yaml")||type==QLatin1String("yml"))return type;
    return {};
}
QByteArray highlightCode(QStringView text,QString language)
{
    language=language.toLower();
    const bool hashComments=language==QLatin1String("python")||language==QLatin1String("shell")
        ||language==QLatin1String("bash")||language==QLatin1String("yaml")||language==QLatin1String("yml");
    const bool slashComments=!hashComments&&language!=QLatin1String("json");
    const QStringList keywords=language==QLatin1String("python")
        ?QStringList{QStringLiteral("and"),QStringLiteral("as"),QStringLiteral("assert"),QStringLiteral("async"),QStringLiteral("await"),QStringLiteral("break"),QStringLiteral("class"),QStringLiteral("continue"),QStringLiteral("def"),QStringLiteral("del"),QStringLiteral("elif"),QStringLiteral("else"),QStringLiteral("except"),QStringLiteral("False"),QStringLiteral("finally"),QStringLiteral("for"),QStringLiteral("from"),QStringLiteral("global"),QStringLiteral("if"),QStringLiteral("import"),QStringLiteral("in"),QStringLiteral("is"),QStringLiteral("lambda"),QStringLiteral("None"),QStringLiteral("not"),QStringLiteral("or"),QStringLiteral("pass"),QStringLiteral("raise"),QStringLiteral("return"),QStringLiteral("True"),QStringLiteral("try"),QStringLiteral("while"),QStringLiteral("with"),QStringLiteral("yield")}
        :language==QLatin1String("json")?QStringList{QStringLiteral("true"),QStringLiteral("false"),QStringLiteral("null")}
        :language==QLatin1String("yaml")||language==QLatin1String("yml")?QStringList{QStringLiteral("true"),QStringLiteral("false"),QStringLiteral("null"),QStringLiteral("yes"),QStringLiteral("no")}
        :QStringList{QStringLiteral("async"),QStringLiteral("await"),QStringLiteral("auto"),QStringLiteral("bool"),QStringLiteral("break"),QStringLiteral("case"),QStringLiteral("catch"),QStringLiteral("char"),QStringLiteral("class"),QStringLiteral("const"),QStringLiteral("constexpr"),QStringLiteral("continue"),QStringLiteral("def"),QStringLiteral("double"),QStringLiteral("else"),QStringLiteral("enum"),QStringLiteral("export"),QStringLiteral("extern"),QStringLiteral("false"),QStringLiteral("float"),QStringLiteral("fn"),QStringLiteral("for"),QStringLiteral("func"),QStringLiteral("function"),QStringLiteral("if"),QStringLiteral("impl"),QStringLiteral("import"),QStringLiteral("in"),QStringLiteral("inline"),QStringLiteral("int"),QStringLiteral("let"),QStringLiteral("long"),QStringLiteral("match"),QStringLiteral("mut"),QStringLiteral("namespace"),QStringLiteral("new"),QStringLiteral("null"),QStringLiteral("package"),QStringLiteral("private"),QStringLiteral("public"),QStringLiteral("return"),QStringLiteral("self"),QStringLiteral("short"),QStringLiteral("signed"),QStringLiteral("sizeof"),QStringLiteral("static"),QStringLiteral("struct"),QStringLiteral("switch"),QStringLiteral("template"),QStringLiteral("this"),QStringLiteral("throw"),QStringLiteral("true"),QStringLiteral("try"),QStringLiteral("type"),QStringLiteral("typename"),QStringLiteral("undefined"),QStringLiteral("unsigned"),QStringLiteral("using"),QStringLiteral("var"),QStringLiteral("void"),QStringLiteral("volatile"),QStringLiteral("while"),QStringLiteral("yield")};
    QByteArray output;
    const auto append=[&](QByteArrayView style,QStringView token){
        if(!style.isEmpty())output.append(style.data(),style.size());
        output+=token.toString().toUtf8();
        if(!style.isEmpty())output+="\x1b[0m\x1b[38;5;81;48;5;236m";
    };
    for(qsizetype index=0;index<text.size();){
        const qsizetype start=index;
        QByteArrayView style;
        const auto current=text.at(index);
        if((hashComments&&current==QLatin1Char('#'))
            ||(slashComments&&index+1<text.size()&&current==QLatin1Char('/')&&text.at(index+1)==QLatin1Char('/'))){
            index=text.size();style="\x1b[38;5;244;3m";
        }else if(slashComments&&index+1<text.size()&&current==QLatin1Char('/')&&text.at(index+1)==QLatin1Char('*')){
            index+=2;
            while(index+1<text.size()&&!(text.at(index)==QLatin1Char('*')&&text.at(index+1)==QLatin1Char('/')))++index;
            index=qMin(text.size(),index+2);style="\x1b[38;5;244;3m";
        }else if(current==QLatin1Char('"')||current==QLatin1Char('\'')
                 ||(language!=QLatin1String("python")&&current==QLatin1Char('`'))){
            const auto quote=current;++index;
            while(index<text.size()){
                if(text.at(index)==QLatin1Char('\\')){index=qMin(text.size(),index+2);continue;}
                if(text.at(index++)==quote)break;
            }
            style="\x1b[38;5;114m";
        }else if(current.isDigit()){
            while(index<text.size()&&(text.at(index).isLetterOrNumber()||text.at(index)==QLatin1Char('.')||text.at(index)==QLatin1Char('_')))++index;
            style="\x1b[38;5;215m";
        }else if(current.isLetter()||current==QLatin1Char('_')||current==QLatin1Char('$')){
            ++index;
            while(index<text.size()&&(text.at(index).isLetterOrNumber()||text.at(index)==QLatin1Char('_')||text.at(index)==QLatin1Char('$')))++index;
            const auto token=text.mid(start,index-start).toString();
            if(keywords.contains(token))style="\x1b[38;5;213m";
        }else ++index;
        append(style,text.sliced(start,index-start));
    }
    return output;
}
QByteArray renderInlineDocument(QByteArrayView data,const ImageOptions &options,int gridWidth,QString *documentSource)
{
    if(data.isEmpty())return {};
    if(data.size()>MaxInlineDocumentBytes)
        return QByteArray("Inline document omitted: exceeds kwiNG's 256 KiB render limit.\r\n");
    QStringDecoder decoder{QStringDecoder::Utf8};
    QString source=decoder(data);
    if(decoder.hasError())return QByteArray("Inline document omitted: content is not valid UTF-8.\r\n");
    source=sanitizeInlineText(std::move(source));
    if(source.isEmpty())return {};

    const auto type=options.type.trimmed().toLower();
    const auto fileName=options.accessibleFileName.toLower();
    const bool markdown=type==QLatin1String("md")||type==QLatin1String(".md")
        ||type.contains(QLatin1String("markdown"))||fileName.endsWith(QLatin1String(".md"))
        ||fileName.endsWith(QLatin1String(".markdown"));
    const auto inferredLanguage=documentLanguage(options.type,options.accessibleFileName);
    if(!markdown){
        if(documentSource)*documentSource=source;
        auto bytes=inferredLanguage.isEmpty()?source.toUtf8():QByteArray{};
        if(!inferredLanguage.isEmpty()){
            const auto lines=source.split(QLatin1Char('\n'));
            for(qsizetype line=0;line<lines.size();++line){
                bytes+=highlightCode(QStringView(lines.at(line)),inferredLanguage);
                if(line+1<lines.size())bytes+="\r\n";
            }
        }
        bytes.replace("\n","\r\n");
        if(bytes.size()>MaxInlineDocumentOutputBytes)return {};
        return bytes+QByteArray("\r\n");
    }

    // Image destinations become ordinary links before parsing. QTextDocument
    // therefore never receives an image resource to load, remotely or locally.
    source=prepareInlineMarkdown(std::move(source));
    source=linkifyMarkdownAutoLinks(std::move(source));
    if(source.count(QLatin1Char('\n'))>=MaxInlineDocumentLines)
        return QByteArray("Inline document omitted: exceeds kwiNG's 16,384 line render limit.\r\n");
    if(documentSource)*documentSource=source;
    source.replace(QStringLiteral("!["),QStringLiteral("["));

    QTextDocument document;
    document.setUndoRedoEnabled(false);
    document.setDefaultFont(QFont(QStringLiteral("monospace"),10));
    document.setMarkdown(source,QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub)|QTextDocument::MarkdownNoHTML);
    QByteArray output;
    output.reserve(qMin(qsizetype(source.size()*2),MaxInlineDocumentOutputBytes));
    const auto append=[&output](QByteArrayView value){
        if(output.size()+value.size()>MaxInlineDocumentOutputBytes)return false;
        output.append(value.data(),value.size());
        return true;
    };
    const auto safeLink=[](const QString &href)->QByteArray{
        auto decodedHref=href;
        decodedHref.replace(QStringLiteral("&amp;"),QStringLiteral("&"),Qt::CaseInsensitive);
        decodedHref.replace(QStringLiteral("&quot;"),QStringLiteral("\""),Qt::CaseInsensitive);
        decodedHref.replace(QStringLiteral("&apos;"),QStringLiteral("'"),Qt::CaseInsensitive);
        decodedHref.replace(QStringLiteral("&lt;"),QStringLiteral("<"),Qt::CaseInsensitive);
        decodedHref.replace(QStringLiteral("&gt;"),QStringLiteral(">"),Qt::CaseInsensitive);
        const QUrl url{decodedHref,QUrl::StrictMode};
        const auto scheme=url.scheme().toLower();
        if(!url.isValid()||url.isEmpty()||(scheme!=QLatin1String("http")&&scheme!=QLatin1String("https")
            &&scheme!=QLatin1String("mailto")))return {};
        return url.toString(QUrl::FullyEncoded).toUtf8();
    };

    QSet<const QTextTable*> renderedTables;
    for(QTextBlock block=document.begin();block.isValid();block=block.next()){
        QTextCursor blockCursor(block);
        if(const auto *table=blockCursor.currentTable()){
            if(!renderedTables.contains(table)){
                renderedTables.insert(table);
                const auto tableBytes=renderMarkdownTable(*table,gridWidth,options.mode==QLatin1String("wide"));
                if(!append(tableBytes))return {};
                if(!tableBytes.isEmpty()&&block.next().isValid()&&!append("\r\n"))return {};
            }
            continue;
        }
        const auto blockFormat=block.blockFormat();
        const auto blockLanguage=blockFormat.property(QTextFormat::BlockCodeLanguage).toString().toLower();
        const int headingLevel=blockFormat.headingLevel();
        if(headingLevel>0&&!append("\x1b[1;36m"))return {};
        if(const auto *list=block.textList()){
            const auto format=list->format();
            const int itemNumber=list->itemNumber(block)+1;
            const bool numbered=format.style()==QTextListFormat::ListDecimal
                ||format.style()==QTextListFormat::ListLowerAlpha||format.style()==QTextListFormat::ListUpperAlpha
                ||format.style()==QTextListFormat::ListLowerRoman||format.style()==QTextListFormat::ListUpperRoman;
            const auto depth=qBound(1,format.indent(),8);
            if(depth>1&&!append(QByteArray((depth-1)*2,' ')))return {};
            const auto prefix=numbered?QByteArray::number(itemNumber)+format.numberSuffix().toUtf8()+QByteArray(" "):QByteArray("• ");
            if(!append(prefix))return {};
        }else if(blockFormat.indent()>0){
            if(!append("│ "))return {};
        }

        for(auto iterator=block.begin();!iterator.atEnd();++iterator){
            const auto fragment=iterator.fragment();
            if(!fragment.isValid())continue;
            const auto format=fragment.charFormat();
            if(format.isImageFormat()){
                auto alt=format.property(QTextFormat::ImageAltText).toString();
                if(alt.isEmpty())alt=QStringLiteral("image omitted");
                QByteArray imagePlaceholder{"["};
                imagePlaceholder+=sanitizeInlineText(alt).toUtf8();
                imagePlaceholder+=']';
                if(!append(imagePlaceholder))return {};
                continue;
            }

            QByteArray style;
            if(headingLevel>0)style+="\x1b[1;36m";
            else if(format.fontFamilies().toStringList().join(QLatin1Char(' ')).contains(QLatin1String("mono"),Qt::CaseInsensitive))style+="\x1b[38;5;81;48;5;236m";
            if(format.fontWeight()>=QFont::Bold)style+="\x1b[1m";
            if(format.fontItalic())style+="\x1b[3m";
            if(format.fontUnderline())style+="\x1b[4m";
            if(format.fontStrikeOut())style+="\x1b[9m";
            const auto link=format.isAnchor()?safeLink(format.anchorHref()):QByteArray{};
            if(!link.isEmpty())style+="\x1b]8;;"+link+"\x1b\\";
            if(!style.isEmpty()&&!append(style))return {};
            const auto safeText=sanitizeInlineText(fragment.text());
            const auto text=blockLanguage.isEmpty()?safeText.toUtf8():highlightCode(QStringView(safeText),blockLanguage);
            if(!append(text))return {};
            if(!link.isEmpty()&&!append("\x1b]8;;\x1b\\"))return {};
            if(!style.isEmpty()&&!append("\x1b[0m"))return {};
        }
        if(headingLevel>0&&!append("\x1b[0m"))return {};
        if(block.next().isValid()&&!append("\r\n"))return {};
    }
    if(output.isEmpty())return {};
    if(!output.endsWith("\n"))output+="\r\n";
    return output;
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
bool sendKittyPayload(QByteArray &out,QByteArrayView bytes,const QByteArray &header,QByteArrayView continuation,
                      qsizetype priorOutput)
{
    if(bytes.isEmpty())return false;
    // Refuse large expansion bursts per feed. Ordinary text remains intact.
    const auto encodedLength=((bytes.size()+2)/3)*4;
    const auto used=std::min(qsizetype(MaxGenerated),priorOutput+out.size());
    if(encodedLength+encodedLength/100+256>MaxGenerated-used)return false;
    const auto encoded=bytes.toByteArray().toBase64();
    for(qsizetype i=0;i<encoded.size();i+=4096){
        const auto count=std::min(qsizetype(4096),encoded.size()-i);
        if(i==0)out+=header;
        else out+=continuation;
        out+=(i+count<encoded.size()?'1':'0');
        out+=';';out.append(encoded.constData()+i,count);out+="\x1b\\";
    }
    return true;
}
bool sendKitty(QByteArray &out,QByteArrayView bytes,int format,QSize natural,QSize cells,bool stay,
               qsizetype priorOutput=0,quint32 imageNumber=0)
{
    if(bytes.isEmpty()||cells.isEmpty())return false;
    QByteArray header="\x1b_Ga=T,t=d,q=2,f="+QByteArray::number(format);
    if(format==32)header+=",s="+QByteArray::number(natural.width())+",v="+QByteArray::number(natural.height());
    header+=",c="+QByteArray::number(cells.width())+",r="+QByteArray::number(cells.height());
    if(stay)header+=",C=1";
    if(imageNumber)header+=",i="+QByteArray::number(imageNumber);
    header+=",m=";
    return sendKittyPayload(out,bytes,header,QByteArrayView("\x1b_Gm="),priorOutput);
}
bool sendKittyFrame(QByteArray &out,QByteArrayView bytes,QSize natural,quint32 imageNumber,int delay,
                    qsizetype priorOutput)
{
    if(bytes.isEmpty()||natural.isEmpty()||!imageNumber)return false;
    QByteArray header="\x1b_Ga=f,t=d,q=2,f=32,s="+QByteArray::number(natural.width())+",v="+QByteArray::number(natural.height())
        +",i="+QByteArray::number(imageNumber)+",c=1,X=1,z="+QByteArray::number(delay)+",m=";
    return sendKittyPayload(out,bytes,header,QByteArrayView("\x1b_Ga=f,m="),priorOutput);
}
bool sendRaster(QByteArray &out,const QImage &image,QSize cells,bool stay,qsizetype priorOutput=0,quint32 imageNumber=0)
{
    if(image.isNull()||!validDimensions(image.width(),image.height()))return false;
    const auto rgba=image.convertToFormat(QImage::Format_RGBA8888);
    if(rgba.isNull()||rgba.bytesPerLine()!=rgba.width()*4)return false;
    return sendKitty(out,QByteArrayView(reinterpret_cast<const char *>(rgba.constBits()),rgba.sizeInBytes()),32,rgba.size(),cells,stay,priorOutput,imageNumber);
}
QByteArray imageReaderFormat(QByteArrayView data)
{
    if(data.startsWith(QByteArrayView("\xff\xd8\xff",3)))return "jpeg";
    if(data.startsWith("GIF87a")||data.startsWith("GIF89a"))return "gif";
    if(data.size()>=12&&data.startsWith("RIFF")&&data.sliced(8,4)=="WEBP")return "webp";
    if(data.size()>=12&&data.startsWith("RIFF")&&data.sliced(8,4)=="ACON")return "ani";
    if(data.startsWith("BM"))return "bmp";
    if(data.startsWith(QByteArrayView("II*\0",4))||data.startsWith(QByteArrayView("MM\0*",4)))return "tiff";
    if(data.size()>=4&&data[0]=='\0'&&data[1]=='\0'&&data[3]=='\0'&&(data[2]==1||data[2]==2))
        return data[2]==1?QByteArray("ico"):QByteArray("cur");
    if(data.startsWith("icns"))return "icns";
    if(data.startsWith("qoif"))return "qoi";
    if(data.size()>=4&&data.startsWith("DDS "))return "dds";
    if(data.size()>=6&&data.startsWith("8BPS")&&data[4]==0&&(data[5]==1||data[5]==2))return "psd";
    if(data.size()>=128&&quint8(data[0])==0x0a&&quint8(data[2])==1
        &&(data[3]==1||data[3]==2||data[3]==4||data[3]==8))return "pcx";
    if(data.size()>=4&&quint8(data[0])==0x01&&quint8(data[1])==0xda)return "sgi";
    if(data.startsWith(QByteArrayView("\x59\xa6\x6a\x95",4)))return "ras";
    if(data.startsWith(QByteArrayView("\x76\x2f\x31\x01",4)))return "exr";
    if(data.startsWith("#?RADIANCE")||data.startsWith("#?RGBE"))return "hdr";
    if(data.startsWith(QByteArrayView("\xff\x4f\xff\x51",4)))return "j2k";
    if(data.size()>=12&&data.startsWith(QByteArrayView("\0\0\0\x0cjP  \r\n\x87\n",12)))return "jp2";
    if(data.startsWith(QByteArrayView("\xff\x0a",2))
        ||(data.size()>=12&&data.startsWith(QByteArrayView("\0\0\0\x0cJXL \r\n\x87\n",12))))return "jxl";
    if(data.startsWith("%PDF-"))return "pdf";
    if(data.size()>=3&&data[0]=='P'&&data[1]>='1'&&data[1]<='6'
        &&(data[2]==' '||data[2]=='\t'||data[2]=='\r'||data[2]=='\n'))
        return data[1]=='1'||data[1]=='4'?QByteArray("pbm"):data[1]=='2'||data[1]=='5'?QByteArray("pgm"):QByteArray("ppm");
    if(data.startsWith("/* XPM */")||data.startsWith("! XPM2"))return "xpm";

    // ISO-BMFF image containers share a header. Accept only still-image
    // brands and look at the bounded brand table, never an arbitrary suffix.
    if(data.size()>=16&&data.sliced(4,4)=="ftyp"){
        bool avif=false,heif=false;
        const auto inspectBrand=[&](QByteArrayView brand){
            avif|=brand=="avif"||brand=="avis";
            heif|=brand=="heic"||brand=="heix"||brand=="hevc"||brand=="hevx"||brand=="mif1"||brand=="msf1";
        };
        inspectBrand(data.sliced(8,4));
        const auto end=std::min(data.size(),qsizetype(128));
        for(qsizetype offset=16;offset+4<=end;offset+=4)inspectBrand(data.sliced(offset,4));
        if(avif)return "avif";
        if(heif)return "heif";
    }
    return {};
}
QSize icnsImageSize(QByteArrayView data)
{
    if(data.size()<8||!data.startsWith("icns"))return {};
    const auto declared=qFromBigEndian<quint32>(data.data()+4);
    if(declared<8||declared>quint32(data.size()))return {};
    QSize largest;
    for(quint32 offset=8;offset+8<=declared;){
        const auto length=qFromBigEndian<quint32>(data.data()+offset+4);
        if(length<8||length>declared-offset)return {};
        const auto type=data.sliced(offset,4);
        int dimension=0;
        if(type=="ics#"||type=="ics4"||type=="ics8"||type=="icp4"||type=="is32")dimension=16;
        else if(type=="icl4"||type=="icl8"||type=="icp5"||type=="il32")dimension=32;
        else if(type=="ich4"||type=="ich8"||type=="icp6"||type=="ih32")dimension=48;
        else if(type=="it32")dimension=128;
        else if(type=="ic07")dimension=128;
        else if(type=="ic08"||type=="ic13")dimension=256;
        else if(type=="ic09"||type=="ic14")dimension=512;
        else if(type=="ic10")dimension=1024;
        else if(type=="ic11")dimension=32;
        else if(type=="ic12")dimension=64;
        QSize chunkSize{dimension,dimension};
        const auto payload=data.sliced(offset+8,length-8);
        if(dimension&&payload.startsWith(QByteArrayView("\x89PNG\r\n\x1a\n",8))){
            if(payload.size()<24||payload.sliced(12,4)!=QByteArrayView("IHDR",4))return {};
            const auto width=qFromBigEndian<quint32>(payload.data()+16);
            const auto height=qFromBigEndian<quint32>(payload.data()+20);
            if(width>quint32(dimension)||height>quint32(dimension)||!validDimensions(int(width),int(height)))return {};
            chunkSize=QSize(int(width),int(height));
        }
        if(chunkSize.width()>largest.width())largest=chunkSize;
        offset+=length;
    }
    return largest;
}
struct AnimatedRaster {QVector<QImage> frames;QVector<int> delays;int loopCount{-1};};
std::optional<AnimatedRaster> readAnimation(QImageReader &reader,const QImage &first)
{
    if(!reader.supportsAnimation())return {};
    const int declaredFrames=reader.imageCount();
    if(declaredFrames==1||declaredFrames>MaxAnimationFrames)return {};

    AnimatedRaster animation;
    qint64 decodedBytes=0,encodedBytes=0;
    const QRect fullCanvas(QPoint(0,0),first.size());
    const auto addFrame=[&animation,&decodedBytes,&encodedBytes](QImage image,int delay){
        if(image.isNull()||delay<0||!validDimensions(image.width(),image.height()))return false;
        image=image.convertToFormat(QImage::Format_RGBA8888);
        if(image.isNull()||image.bytesPerLine()!=image.width()*4)return false;
        const auto size=image.sizeInBytes();
        const auto encoded=((size+2)/3)*4;
        if(size<=0||size>MaxAnimationDecodedBytes-decodedBytes||encoded>MaxAnimationEncodedBytes-encodedBytes)return false;
        if(!animation.frames.isEmpty()&&image.size()!=animation.frames.first().size())return false;
        decodedBytes+=size;encodedBytes+=encoded;
        animation.frames.append(std::move(image));
        animation.delays.append(std::clamp(delay,10,10000));
        return true;
    };
    if(reader.currentImageRect()!=fullCanvas||!addFrame(first,reader.nextImageDelay()))return {};
    while(reader.canRead()){
        if(animation.frames.size()>=MaxAnimationFrames)return {};
        const auto next=reader.read();
        if(next.isNull())break;
        if(reader.currentImageRect()!=fullCanvas||!addFrame(next,reader.nextImageDelay()))return {};
    }
    // QImageReader also uses loopCount == -1 for an error. Check the final
    // reader state before accepting it as an infinite-loop request.
    if(reader.error()!=QImageReader::UnknownError||(declaredFrames>0&&animation.frames.size()!=declaredFrames)
        ||animation.frames.size()<2)return {};
    animation.loopCount=reader.loopCount();
    if(animation.loopCount==-1&&reader.error()!=QImageReader::UnknownError)return {};
    if(animation.loopCount< -1)return {};
    return animation;
}
bool appendAnimationControl(QByteArray &out,quint32 imageNumber,QByteArrayView settings,qsizetype priorOutput)
{
    const auto control=QByteArray("\x1b_Ga=a,q=2,i=")+QByteArray::number(imageNumber)+','+settings.toByteArray()+"\x1b\\";
    if(priorOutput+out.size()+control.size()>MaxGenerated)return false;
    out+=control;
    return true;
}
bool sendAnimatedRaster(QByteArray &out,const AnimatedRaster &animation,QSize cells,bool stay,qsizetype priorOutput,quint32 imageNumber)
{
    if(animation.frames.size()<2||animation.frames.size()>MaxAnimationFrames||animation.frames.size()!=animation.delays.size()||!imageNumber)return false;
    QByteArray payload;
    const auto &root=animation.frames.first();
    if(!sendRaster(payload,root,cells,stay,priorOutput,imageNumber))return false;
    for(qsizetype i=1;i<animation.frames.size();++i){
        const auto &frame=animation.frames[i];
        if(!sendKittyFrame(payload,QByteArrayView(reinterpret_cast<const char *>(frame.constBits()),frame.sizeInBytes()),frame.size(),
                           imageNumber,animation.delays[i],priorOutput))return false;
    }
    const QByteArray play=animation.loopCount==0?QByteArray("s=2")
        :QByteArray("s=3,v=")+QByteArray::number(animation.loopCount<0?1:qMin(qint64(animation.loopCount)+1,qint64(std::numeric_limits<quint32>::max())));
    const QByteArray restart=QByteArray("r=1,z=")+QByteArray::number(animation.delays.first());
    if(!appendAnimationControl(payload,imageNumber,restart,priorOutput)
        ||!appendAnimationControl(payload,imageNumber,play,priorOutput))return false;
    out+=payload;
    return true;
}
void inlineBitmap(QByteArray &out,QByteArrayView header,const QByteArray &encoded,QSize grid,QSize cell,bool preserveCursor,
                  quint32 &nextImageNumber,QList<LegacyGraphics::Reply> *replies,
                  const LegacyGraphics::ImageIdAllocator &allocateImageId)
{
    const auto options=parseFileOptions(header);
    if(!options||encoded.isEmpty()||encoded.size()>((MaxBitmapBytes+2)/3)*4)return;
    const auto decoded=QByteArray::fromBase64Encoding(encoded,QByteArray::AbortOnBase64DecodingErrors);
    if(!decoded||decoded.decoded.isEmpty()||decoded.decoded.size()>MaxBitmapBytes||decoded.decoded.toBase64()!=encoded)return;
    const auto &bytes=decoded.decoded;
    const QByteArrayView data(bytes);
    if(data.startsWith(QByteArrayView("\x89PNG\r\n\x1a\n",8))){
        if(data.size()<24||data.sliced(12,4)!=QByteArrayView("IHDR",4)||qFromBigEndian<quint32>(data.data()+8)!=13)return;
        const auto w=qFromBigEndian<quint32>(data.data()+16),h=qFromBigEndian<quint32>(data.data()+20);
        if(w>MaxDimension||h>MaxDimension||!validDimensions(int(w),int(h)))return;
        const QSize size{int(w),int(h)};
        const auto imageId=options->accessibleFileName.isEmpty()?0:allocateImageNumber(nextImageNumber,allocateImageId);
        if(sendKitty(out,data,100,size,placement(size,*options,grid,cell),options->stay||preserveCursor,out.size(),imageId))
            appendAccessibleFileNameReply(replies,out.size(),imageId,options->accessibleFileName);
        return;
    }
    // Select a bounded set of known raster/document handlers from content
    // signatures only. User supplied filenames never choose a Qt plugin.
    const auto format=imageReaderFormat(data);
    if(format.isEmpty()){
        QString documentSource;
        const auto rendered=renderInlineDocument(data,*options,grid.width(),&documentSource);
        out+=rendered;
        if(replies&&!rendered.isEmpty()&&!documentSource.isEmpty()){
            LegacyGraphics::Reply reply;
            reply.offset=out.size();
            reply.inlineDocument=true;
            reply.inlineDocumentMarkdown=options->type.trimmed().toLower().contains(QLatin1String("markdown"))
                ||options->type.trimmed().compare(QLatin1String("md"),Qt::CaseInsensitive)==0
                ||options->type.trimmed().compare(QLatin1String(".md"),Qt::CaseInsensitive)==0
                ||options->accessibleFileName.endsWith(QLatin1String(".md"),Qt::CaseInsensitive)
                ||options->accessibleFileName.endsWith(QLatin1String(".markdown"),Qt::CaseInsensitive);
            reply.inlineDocumentName=options->accessibleFileName;
            reply.inlineDocumentSourcePath=options->inlineDocumentSourcePath;
            reply.inlineDocumentMode=options->mode;
            reply.inlineDocumentText=std::move(documentSource);
            replies->append(std::move(reply));
        }
        return;
    }
    QByteArray content=bytes;
    QBuffer device(&content);
    if(!device.open(QIODevice::ReadOnly))return;
    QImageReader reader(&device,format);
    reader.setAutoTransform(false);
    auto size=reader.size();
    const bool iconSizeFallback=!size.isValid()&&format=="icns";
    if(iconSizeFallback)size=icnsImageSize(data);
    if(!validDimensions(size.width(),size.height()))return;
    const auto image=reader.read();
    if(image.isNull()||!validDimensions(image.width(),image.height()))return;
    if(iconSizeFallback){
        if(image.width()>size.width()||image.height()>size.height())return;
    }else if(image.size()!=size)return;
    const auto cells=placement(size,*options,grid,cell);
    const bool animatedFormat=(format=="gif"||format=="webp")&&reader.supportsAnimation();
    const auto imageNumber=options->accessibleFileName.isEmpty()&&!animatedFormat
        ?quint32(0):allocateImageNumber(nextImageNumber,allocateImageId);
    if((format=="gif"||format=="webp")&&reader.supportsAnimation()){
        if(const auto animation=readAnimation(reader,image)){
            if(imageNumber&&sendAnimatedRaster(out,*animation,cells,options->stay||preserveCursor,out.size(),imageNumber)){
                appendAccessibleFileNameReply(replies,out.size(),imageNumber,options->accessibleFileName);
                return;
            }
        }
    }
    if(sendRaster(out,image,cells,options->stay||preserveCursor,out.size(),imageNumber))
        appendAccessibleFileNameReply(replies,out.size(),imageNumber,options->accessibleFileName);
}
struct SixelGeometry {int width{},height{},aspectV{1},aspectH{1};bool declaredHeight{};};
struct SixelNumbers {std::array<int,5> values{};int count{};};
bool sixelNumbers(QByteArrayView input,qsizetype &i,SixelNumbers &numbers)
{
    for(;;){
        if(numbers.count>=int(numbers.values.size()))return false;
        int value=0;
        if(i<input.size()&&digit(input[i])&&!readNumber(input,i,value,65535))return false;
        numbers.values[numbers.count++]=value;
        if(i==input.size()||input[i]!=';')return true;
        ++i;
    }
}
std::array<QRgb,256> sixelPalette()
{
    std::array<QRgb,256> palette{};
    // VT340's documented 16-register default map, in percent RGB. Extended
    // registers start black until a Sixel color-definition command sets them.
    palette.fill(qRgb(0,0,0));
    constexpr std::array<std::array<int,3>,16> base{{
        {0,0,0},{20,20,80},{80,13,13},{20,80,20},
        {80,20,80},{20,80,80},{80,80,20},{53,53,53},
        {26,26,26},{33,33,60},{60,26,26},{33,60,33},
        {60,33,60},{33,60,60},{60,60,33},{80,80,80}
    }};
    for(qsizetype index=0;index<qsizetype(base.size());++index){
        const auto &color=base[size_t(index)];
        palette[size_t(index)]=qRgb(color[0]*255/100,color[1]*255/100,color[2]*255/100);
    }
    return palette;
}
bool sixelPass(QByteArrayView body,SixelGeometry &geometry,std::array<QRgb,256> &palette,int registers,QImage *registersImage=nullptr)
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
                if((numbers.count<1||numbers.count>5)||n[0]>=registers)return false;
                color=n[0];
                if(numbers.count>1){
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
            if(registersImage){
                if(y+bit>=registersImage->height()||x+repeat>registersImage->width())return false;
                auto *line=reinterpret_cast<QRgb*>(registersImage->scanLine(y+bit));
                std::fill(line+x,line+x+repeat,qRgba(color,0,0,255));
            }
        }
        x+=repeat;
        if(qint64(geometry.width)*geometry.height>MaxPixels)return false;
    }
    return true;
}
bool sixelBitmap(QByteArray &out,QByteArrayView body,int mode,int aspect,QSize grid,QSize cell,QColor background,
                 std::array<QRgb,256> &palette,int registers,bool displayMode,bool cursorRight,bool preserveCursor,
                 QList<LegacyGraphics::Reply> *replies)
{
    if(grid.isEmpty()||cell.isEmpty())return false;
    SixelGeometry geometry;geometry.aspectV=aspect;
    auto finalPalette=palette;
    if(!sixelPass(body,geometry,finalPalette,registers))return false;
    // A valid register-definition-only DCS updates VT340 shared registers
    // without creating a zero-sized image. Private registers remain local to
    // this DCS and are discarded by the caller as usual.
    if(!validDimensions(geometry.width,geometry.height)){
        palette=finalPalette;
        return true;
    }
    QImage registerPixels(geometry.width,geometry.height,QImage::Format_ARGB32);
    if(registerPixels.isNull())return false;
    registerPixels.fill(Qt::transparent);
    SixelGeometry check;check.aspectV=aspect;
    auto drawPalette=palette;
    if(!sixelPass(body,check,drawPalette,registers,&registerPixels))return false;
    QImage image(geometry.width,geometry.height,QImage::Format_ARGB32);
    if(image.isNull())return false;
    const QColor rasterBackground=mode==1?QColor(0,0,0,0):(background.isValid()?background:QColor(Qt::black));
    image.fill(rasterBackground);
    // Resolve the palette after decoding the complete graphic. VT340-style
    // registers are indexed storage: redefining a register later in a DCS
    // changes pixels already written with that register earlier in the DCS.
    for(int y=0;y<geometry.height;++y){
        const auto *source=reinterpret_cast<const QRgb*>(registerPixels.constScanLine(y));
        auto *destination=reinterpret_cast<QRgb*>(image.scanLine(y));
        for(int x=0;x<geometry.width;++x)
            if(qAlpha(source[x]))destination[x]=finalPalette[size_t(qRed(source[x]))];
    }
    const auto scaledHeight=std::clamp(qint64(geometry.height)*geometry.aspectV/geometry.aspectH,qint64(1),qint64(MaxDimension));
    const QSize natural{geometry.width,int(scaledHeight)};
    const auto fitted=placement(natural,ImageOptions{},grid,cell);
    auto cells=fitted;
    const bool scrolling=!displayMode&&!preserveCursor;
    if(scrolling){
        cells.setWidth(int(std::clamp((qint64(geometry.width)+cell.width()-1)/cell.width(),qint64(1),qint64(grid.width()))));
        cells.setHeight(int(std::max(qint64(1),(scaledHeight+cell.height()-1)/cell.height())));
    }
    QByteArray raster;
    qsizetype priorOutput=out.size();
    if(replies)for(const auto &reply:*replies)if(reply.terminalInput)priorOutput+=reply.bytes.size();
    // Sixel owns cursor placement. The Kitty adapter only paints the raster;
    // Terminal::feedImpl performs the DEC cursor action at this exact stream
    // offset after all preceding bytes have reached the native parser.
    sendRaster(raster,image,cells,true,priorOutput);
    if(!raster.isEmpty()){
        const int advanceLines=scrolling&&!preserveCursor?cells.height()-(cursorRight?1:0):0;
        const int advanceColumns=scrolling&&!preserveCursor&&cursorRight?cells.width():0;
        if(replies){
            if(replies->size()<128){
                replies->append({out.size(),std::move(raster),false,true,displayMode&&!preserveCursor,advanceLines,advanceColumns});
                auto &reply=replies->last();
                reply.sixelRegisterPixels=registerPixels;
                reply.sixelBackground=rasterBackground;
                reply.sixelPalette=finalPalette;
            }
        }else{
            out+=raster;
            if(advanceLines)out+=QByteArray("\x1b" "D").repeated(advanceLines);
            if(advanceColumns)out+=QByteArray("\x1b[")+QByteArray::number(advanceColumns)+'C';
        }
    }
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
QImage renderIndexedSixel(const QImage &registerPixels,QColor background,const std::array<QRgb,256> &palette)
{
    if(registerPixels.isNull()||registerPixels.format()!=QImage::Format_ARGB32)return {};
    QImage image(registerPixels.size(),QImage::Format_ARGB32);
    if(image.isNull())return {};
    image.fill(background.rgba());
    for(int y=0;y<registerPixels.height();++y){
        const auto *source=reinterpret_cast<const QRgb*>(registerPixels.constScanLine(y));
        auto *destination=reinterpret_cast<QRgb*>(image.scanLine(y));
        for(int x=0;x<registerPixels.width();++x)
            if(qAlpha(source[x]))destination[x]=palette[size_t(qRed(source[x]))];
    }
    return image;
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
void LegacyGraphics::reset(QList<Reply> *replies,qsizetype offset)
{
    if(m_activeFileTransferId)
        appendFileTransferProgressReply(replies,offset,m_activeFileTransferId,m_activeFileTransferName,0,m_activeFileTransferSize,false);
    if(m_multipartFileTransferId)
        appendFileTransferProgressReply(replies,offset,m_multipartFileTransferId,m_multipartFileTransferName,0,m_multipartFileTransferSize,false);
    m_state=State::Ground;m_osc=m_discard=m_multipart=m_multipartInline=false;m_sixelBackground=0;m_sixelAspect=2;m_registerCount=256;m_privatePalette=true;m_sixelDisplayMode=false;m_sixelCursorRight=m_sixelScrollsRight;m_sixelCursorRightOverridden=false;m_nextImageNumber=1;m_sharedPalette.reset();
    m_indexedSixelImages.clear();m_indexedSixelBytes=0;++m_imageGeneration;
    m_probe.clear();m_payload.clear();m_multipartHeader.clear();m_multipartData.clear();m_accessibleImageNames.clear();
    m_nextFileTransferId=1;m_activeFileTransferId=0;m_multipartFileTransferId=0;
    m_activeFileTransferName.clear();m_multipartFileTransferName.clear();
    m_activeFileTransferSize=0;m_multipartFileTransferSize=0;m_lastFileTransferProgressBytes=0;
}
void LegacyGraphics::setSixelScrollsRight(bool enabled)
{
    m_sixelScrollsRight=enabled;
    if(!m_sixelCursorRightOverridden)m_sixelCursorRight=enabled;
}
void LegacyGraphics::setAccessibleFileName(quint32 imageId,quint64 imageGeneration,QString fileName)
{
    fileName=safeAccessibleFileName(fileName.toUtf8());
    if(!imageId||!imageGeneration||fileName.isEmpty())return;
    if(!m_accessibleImageNames.contains(imageId)&&m_accessibleImageNames.size()>=MaxAccessibleImageNames)
        m_accessibleImageNames.erase(m_accessibleImageNames.begin());
    m_accessibleImageNames.insert(imageId,{imageGeneration,std::move(fileName)});
}
QString LegacyGraphics::accessibleFileName(quint32 imageId,quint64 imageGeneration) const
{
    const auto it=m_accessibleImageNames.constFind(imageId);
    return it!=m_accessibleImageNames.cend()&&it->imageGeneration==imageGeneration?it->fileName:QString{};
}
QHash<quint32,QString> LegacyGraphics::accessibleFileNames() const
{
    QHash<quint32,QString> names;
    names.reserve(m_accessibleImageNames.size());
    for(auto it=m_accessibleImageNames.cbegin();it!=m_accessibleImageNames.cend();++it)
        names.insert(it.key(),it->fileName);
    return names;
}
void LegacyGraphics::forgetAccessibleFileName(quint32 imageId)
{
    m_accessibleImageNames.remove(imageId);
}
void LegacyGraphics::registerSixelImage(quint32 imageId,QImage registerPixels,QColor background,
                                        std::array<QRgb,256> palette,bool sharedPalette)
{
    if(!imageId||registerPixels.isNull()||registerPixels.format()!=QImage::Format_ARGB32)return;
    forgetSixelImage(imageId);
    const auto bytes=qsizetype(registerPixels.sizeInBytes());
    if(bytes<=0||bytes>MaxIndexedSixelBytes)return;
    while(!m_indexedSixelImages.isEmpty()
          &&(m_indexedSixelBytes+bytes>MaxIndexedSixelBytes||m_indexedSixelImages.size()>=MaxIndexedSixelImages)){
        m_indexedSixelBytes-=qsizetype(m_indexedSixelImages.first().registerPixels.sizeInBytes());
        m_indexedSixelImages.removeFirst();
        ++m_imageGeneration;
    }
    if(sharedPalette&&m_sharedPalette)palette=*m_sharedPalette;
    auto rendered=renderIndexedSixel(registerPixels,background,palette);
    if(rendered.isNull())return;
    m_indexedSixelBytes+=bytes;
    m_indexedSixelImages.append({imageId,std::move(registerPixels),std::move(rendered),background,palette,sharedPalette});
    ++m_imageGeneration;
}
QImage LegacyGraphics::recoloredSixelImage(quint32 imageId) const
{
    const auto it=std::find_if(m_indexedSixelImages.cbegin(),m_indexedSixelImages.cend(),[imageId](const auto &image){return image.imageId==imageId;});
    return it==m_indexedSixelImages.cend()?QImage{}:it->rendered;
}
QVector<quint32> LegacyGraphics::indexedSixelImageIds() const
{
    QVector<quint32> ids;
    ids.reserve(m_indexedSixelImages.size());
    for(const auto &image:m_indexedSixelImages)ids.append(image.imageId);
    return ids;
}
void LegacyGraphics::forgetSixelImage(quint32 imageId)
{
    const auto it=std::find_if(m_indexedSixelImages.begin(),m_indexedSixelImages.end(),[imageId](const auto &image){return image.imageId==imageId;});
    if(it==m_indexedSixelImages.end())return;
    m_indexedSixelBytes-=qsizetype(it->registerPixels.sizeInBytes());
    m_indexedSixelImages.erase(it);
    ++m_imageGeneration;
}
quint64 LegacyGraphics::imageGeneration() const{return m_imageGeneration;}
bool LegacyGraphics::recolorSharedSixelImages(const std::array<QRgb,256> &palette)
{
    bool changed=false;
    for(auto &image:m_indexedSixelImages){
        if(!image.sharedPalette||image.palette==palette)continue;
        auto rendered=renderIndexedSixel(image.registerPixels,image.background,palette);
        if(rendered.isNull())continue;
        image.palette=palette;
        image.rendered=std::move(rendered);
        changed=true;
    }
    if(changed)++m_imageGeneration;
    return changed;
}
QByteArray LegacyGraphics::checkpoint() const
{
    // The adapter may hold an incomplete DCS or iTerm multipart file outside
    // libghostty-vt's parser. Such a state cannot be represented by a native
    // terminal snapshot, so let playback continue until the protocol is idle.
    if(m_state!=State::Ground||m_multipart||m_discard||!m_probe.isEmpty()||!m_payload.isEmpty())return {};
    QByteArray data{"LGCP\x03",5};
    const auto flag=[&data](bool value){data.append(value?char(1):char(0));};
    flag(m_privatePalette);
    flag(m_sixelDisplayMode);
    flag(m_sixelCursorRight);
    flag(m_sixelScrollsRight);
    flag(m_sixelCursorRightOverridden);
    flag(m_sharedPalette.has_value());
    const auto append16=[&data](quint16 value){
        data.append(char(value>>8));data.append(char(value));
    };
    const auto append32=[&data](quint32 value){
        data.append(char(value>>24));data.append(char(value>>16));data.append(char(value>>8));data.append(char(value));
    };
    const auto append64=[&data](quint64 value){
        for(int shift=56;shift>=0;shift-=8)data.append(char(value>>shift));
    };
    append16(quint16(m_registerCount));
    append32(m_nextImageNumber);
    if(m_sharedPalette){
        for(const auto color:*m_sharedPalette){
            data.append(char(qRed(color)));
            data.append(char(qGreen(color)));
            data.append(char(qBlue(color)));
        }
    }
    append16(quint16(m_indexedSixelImages.size()));
    for(const auto &image:m_indexedSixelImages){
        if(image.registerPixels.isNull()||image.registerPixels.format()!=QImage::Format_ARGB32)return {};
        const auto pixelCount=qsizetype(image.registerPixels.width())*image.registerPixels.height();
        if(pixelCount<=0||pixelCount>MaxPixels)return {};
        QByteArray raw(pixelCount+(pixelCount+7)/8,char(0));
        auto *indices=raw.data();
        auto *opacity=raw.data()+pixelCount;
        for(int y=0;y<image.registerPixels.height();++y){
            const auto *line=reinterpret_cast<const QRgb*>(image.registerPixels.constScanLine(y));
            for(int x=0;x<image.registerPixels.width();++x){
                const auto index=qsizetype(y)*image.registerPixels.width()+x;
                if(qAlpha(line[x])){
                    indices[index]=char(qRed(line[x]));
                    opacity[index/8]=char(quint8(opacity[index/8])|(1u<<(index%8)));
                }
            }
        }
        const auto compressed=qCompress(raw,1);
        append32(image.imageId);
        append16(quint16(image.registerPixels.width()));
        append16(quint16(image.registerPixels.height()));
        flag(image.sharedPalette);
        append32(image.background.rgba());
        for(const auto color:image.palette){
            data.append(char(qRed(color)));
            data.append(char(qGreen(color)));
            data.append(char(qBlue(color)));
        }
        append32(quint32(compressed.size()));
        data+=compressed;
    }
    if(m_accessibleImageNames.size()>MaxAccessibleImageNames)return {};
    append16(quint16(m_accessibleImageNames.size()));
    auto imageIds=m_accessibleImageNames.keys();
    std::sort(imageIds.begin(),imageIds.end());
    for(const auto imageId:imageIds){
        const auto &record=m_accessibleImageNames.value(imageId);
        const auto fileName=record.fileName.toUtf8();
        if(!imageId||!record.imageGeneration||fileName.isEmpty()||fileName.size()>MaxAccessibleFileNameBytes
            ||safeAccessibleFileName(fileName)!=record.fileName)return {};
        append32(imageId);
        append64(record.imageGeneration);
        append16(quint16(fileName.size()));
        data+=fileName;
    }
    return data;
}
bool LegacyGraphics::restoreCheckpoint(QByteArrayView data)
{
    constexpr qsizetype headerSize=5+6+2+4;
    if(data.size()<headerSize||data.first(4)!=QByteArrayView("LGCP",4)||(data[4]!=1&&data[4]!=2&&data[4]!=3))return false;
    const bool hasIndexedImages=data[4]>=2;
    const bool hasAccessibleImageNames=data[4]>=3;
    for(qsizetype i=5;i<11;++i)if(data[i]!=0&&data[i]!=1)return false;
    const bool hasSharedPalette=data[10]!=0;
    if(data.size()<headerSize+(hasSharedPalette?768:0))return false;
    const auto read16=[data](qsizetype offset){
        return quint16((quint16(quint8(data[offset]))<<8)|quint8(data[offset+1]));
    };
    const auto read32=[data](qsizetype offset){
        return (quint32(quint8(data[offset]))<<24)|(quint32(quint8(data[offset+1]))<<16)
            |(quint32(quint8(data[offset+2]))<<8)|quint8(data[offset+3]);
    };
    const auto read64=[data](qsizetype offset){
        quint64 result{};
        for(qsizetype index=0;index<8;++index)result=(result<<8)|quint8(data[offset+index]);
        return result;
    };
    const int registerCount=read16(11);
    const quint32 imageNumber=read32(13);
    if(registerCount<1||registerCount>256||imageNumber==0)return false;
    qsizetype offset=headerSize;
    std::optional<std::array<QRgb,256>> sharedPalette;
    if(hasSharedPalette){
        std::array<QRgb,256> colors{};
        for(auto &color:colors){
            color=qRgb(quint8(data[offset]),quint8(data[offset+1]),quint8(data[offset+2]));
            offset+=3;
        }
        sharedPalette=colors;
    }
    QVector<IndexedSixelImage> indexedImages;
    qsizetype indexedBytes=0;
    if(hasIndexedImages){
        if(data.size()-offset<2)return false;
        const int imageCount=int((quint16(quint8(data[offset]))<<8)|quint8(data[offset+1]));
        offset+=2;
        if(imageCount>MaxIndexedSixelImages)return false;
        indexedImages.reserve(imageCount);
        for(int imageIndex=0;imageIndex<imageCount;++imageIndex){
            constexpr qsizetype recordFixed=4+2+2+1+4+768+4;
            if(data.size()-offset<recordFixed)return false;
            const auto imageId=read32(offset);offset+=4;
            const int width=read16(offset);offset+=2;
            const int height=read16(offset);offset+=2;
            if(data[offset]!=0&&data[offset]!=1)return false;
            const bool shared=data[offset++]!=0;
            const auto backgroundColor=QColor::fromRgba(read32(offset));offset+=4;
            if(!imageId||!validDimensions(width,height))return false;
            if(std::any_of(indexedImages.cbegin(),indexedImages.cend(),[imageId](const auto &image){return image.imageId==imageId;}))return false;
            std::array<QRgb,256> imagePalette{};
            for(auto &color:imagePalette){
                color=qRgb(quint8(data[offset]),quint8(data[offset+1]),quint8(data[offset+2]));
                offset+=3;
            }
            const auto compressedSize=read32(offset);offset+=4;
            if(compressedSize==0||compressedSize>quint32(data.size()-offset))return false;
            const auto compressed=data.sliced(offset,qsizetype(compressedSize)).toByteArray();
            offset+=compressedSize;
            const qsizetype pixelCount=qsizetype(width)*height;
            const qsizetype opacitySize=(pixelCount+7)/8;
            if(compressed.size()<4||qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(compressed.constData()))
                !=quint32(pixelCount+opacitySize))return false;
            const auto raw=qUncompress(compressed);
            if(raw.size()!=pixelCount+opacitySize||indexedBytes+pixelCount*4>MaxIndexedSixelBytes)return false;
            QImage registerPixels(width,height,QImage::Format_ARGB32);
            if(registerPixels.isNull())return false;
            for(int y=0;y<height;++y){
                auto *line=reinterpret_cast<QRgb*>(registerPixels.scanLine(y));
                for(int x=0;x<width;++x){
                    const auto index=qsizetype(y)*width+x;
                    const bool opaque=(quint8(raw[pixelCount+index/8])&(1u<<(index%8)))!=0;
                    line[x]=qRgba(quint8(raw[index]),0,0,opaque?255:0);
                }
            }
            if(shared&&sharedPalette)imagePalette=*sharedPalette;
            auto rendered=renderIndexedSixel(registerPixels,backgroundColor,imagePalette);
            if(rendered.isNull())return false;
            indexedBytes+=qsizetype(registerPixels.sizeInBytes());
            indexedImages.append({imageId,std::move(registerPixels),std::move(rendered),backgroundColor,imagePalette,shared});
        }
    }else if(data.size()!=headerSize+(hasSharedPalette?768:0))return false;
    QHash<quint32,AccessibleImageName> accessibleImageNames;
    if(hasAccessibleImageNames){
        if(data.size()-offset<2)return false;
        const auto imageCount=read16(offset);offset+=2;
        if(imageCount>MaxAccessibleImageNames)return false;
        for(quint16 index=0;index<imageCount;++index){
            constexpr qsizetype fixedRecordSize=4+8+2;
            if(data.size()-offset<fixedRecordSize)return false;
            const auto imageId=read32(offset);offset+=4;
            const auto imageGeneration=read64(offset);offset+=8;
            const auto nameSize=read16(offset);offset+=2;
            if(!imageId||!imageGeneration||nameSize==0||nameSize>MaxAccessibleFileNameBytes
                ||nameSize>data.size()-offset||accessibleImageNames.contains(imageId))return false;
            const auto bytes=data.sliced(offset,nameSize).toByteArray();
            offset+=nameSize;
            const auto fileName=safeAccessibleFileName(bytes);
            if(fileName.isEmpty()||fileName.toUtf8()!=bytes)return false;
            accessibleImageNames.insert(imageId,{imageGeneration,fileName});
        }
    }
    if(offset!=data.size())return false;
    m_state=State::Ground;m_osc=m_discard=m_multipart=m_multipartInline=false;
    m_privatePalette=data[5]!=0;
    m_sixelDisplayMode=data[6]!=0;
    m_sixelCursorRight=data[7]!=0;
    m_sixelScrollsRight=data[8]!=0;
    m_sixelCursorRightOverridden=data[9]!=0;
    m_registerCount=registerCount;
    m_nextImageNumber=imageNumber;
    m_sharedPalette=std::move(sharedPalette);
    m_indexedSixelImages=std::move(indexedImages);
    m_indexedSixelBytes=indexedBytes;
    m_accessibleImageNames=std::move(accessibleImageNames);
    ++m_imageGeneration;
    m_sixelBackground=0;m_sixelAspect=2;
    m_probe.clear();m_payload.clear();m_multipartHeader.clear();m_multipartData.clear();
    m_activeFileTransferId=0;m_multipartFileTransferId=0;m_activeFileTransferName.clear();m_multipartFileTransferName.clear();
    m_activeFileTransferSize=0;m_multipartFileTransferSize=0;m_lastFileTransferProgressBytes=0;
    return true;
}
void LegacyGraphics::startGraphics(Kind kind,bool osc)
{
    m_kind=kind;m_osc=osc;m_discard=false;m_payload.clear();m_probe.clear();m_state=State::Graphics;
}
void LegacyGraphics::cancelGraphics(QList<Reply> *replies,qsizetype offset)
{
    if(m_activeFileTransferId)
        appendFileTransferProgressReply(replies,offset,m_activeFileTransferId,m_activeFileTransferName,0,m_activeFileTransferSize,false);
    if(m_multipartFileTransferId)
        appendFileTransferProgressReply(replies,offset,m_multipartFileTransferId,m_multipartFileTransferName,0,m_multipartFileTransferSize,false);
    m_activeFileTransferId=0;m_multipartFileTransferId=0;
    m_activeFileTransferName.clear();m_multipartFileTransferName.clear();
    m_activeFileTransferSize=0;m_multipartFileTransferSize=0;m_lastFileTransferProgressBytes=0;
    m_payload.clear();m_probe.clear();m_discard=false;m_multipart=false;m_multipartInline=false;
    m_multipartData.clear();m_multipartHeader.clear();m_state=State::Ground;
}
void LegacyGraphics::finishGraphics(QByteArray &out,QSize grid,QSize cell,QColor background,QList<Reply> *replies,bool preserveCursor,
                                    qreal cellScale,const ImageIdAllocator &allocateImageId)
{
    if(m_discard){cancelGraphics(replies,out.size());return;}
    switch(m_kind){
    case Kind::Sixel:{
        auto palette=!m_privatePalette&&m_sharedPalette?*m_sharedPalette:sixelPalette();
        const bool sharedPalette=!m_privatePalette;
        if(sixelBitmap(out,m_payload,m_sixelBackground,m_sixelAspect,grid,cell,background,palette,m_registerCount,
                       m_sixelDisplayMode,m_sixelCursorRight,preserveCursor,replies)&&sharedPalette){
            const bool changed=!m_sharedPalette||*m_sharedPalette!=palette;
            m_sharedPalette=palette;
            if(changed)recolorSharedSixelImages(palette);
            if(replies)for(auto it=replies->rbegin();it!=replies->rend();++it){
                if(it->terminalInput&&!it->sixelRegisterPixels.isNull()){
                    it->sixelSharedPalette=true;
                    it->sixelPalette=palette;
                    break;
                }
            }
        }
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
        if(separator>=0&&separator<=2048){
            const auto header=QByteArrayView(m_payload).first(separator);
            const auto options=parseFileOptions(header,true);
            const auto encoded=QByteArrayView(m_payload).sliced(separator+1);
            if(options&&options->inlineImage)
                inlineBitmap(out,header,encoded.toByteArray(),grid,cell,preserveCursor,m_nextImageNumber,replies,allocateImageId);
            else if(options){
                const auto transferId=m_activeFileTransferId?m_activeFileTransferId:nextFileTransferId(m_nextFileTransferId);
                if(!appendFileTransferReply(replies,out.size(),*options,transferId,encoded))
                    appendFileTransferProgressReply(replies,out.size(),transferId,
                        options->accessibleFileName.isEmpty()?QStringLiteral("Unnamed file"):options->accessibleFileName,
                        0,options->advertisedSize,false);
                m_activeFileTransferId=0;m_activeFileTransferName.clear();m_activeFileTransferSize=0;m_lastFileTransferProgressBytes=0;
            }else if(m_activeFileTransferId){
                appendFileTransferProgressReply(replies,out.size(),m_activeFileTransferId,m_activeFileTransferName,0,m_activeFileTransferSize,false);
                m_activeFileTransferId=0;m_activeFileTransferName.clear();m_activeFileTransferSize=0;m_lastFileTransferProgressBytes=0;
            }
        }
        break;
    }
    case Kind::Multipart:{
        if(m_multipartFileTransferId)
            appendFileTransferProgressReply(replies,out.size(),m_multipartFileTransferId,m_multipartFileTransferName,0,m_multipartFileTransferSize,false);
        m_multipartFileTransferId=0;m_multipartFileTransferName.clear();m_multipartFileTransferSize=0;m_lastFileTransferProgressBytes=0;
        m_multipartData.clear();m_multipartHeader.clear();
        const auto options=parseFileOptions(m_payload,true);
        m_multipart=bool(options);
        m_multipartInline=options&&options->inlineImage;
        if(m_multipart)m_multipartHeader=m_payload;
        if(m_multipart&&!m_multipartInline){
            m_multipartFileTransferId=nextFileTransferId(m_nextFileTransferId);
            m_multipartFileTransferName=options->accessibleFileName.isEmpty()?QStringLiteral("Unnamed file"):options->accessibleFileName;
            m_multipartFileTransferSize=options->advertisedSize;
            m_lastFileTransferProgressBytes=0;
            appendFileTransferProgressReply(replies,out.size(),m_multipartFileTransferId,m_multipartFileTransferName,0,m_multipartFileTransferSize,true);
        }
        break;
    }
    case Kind::Part:
        if(m_multipart){
            if(m_multipartData.size()+m_payload.size()>MaxFileTransferEncoded){
                if(m_multipartFileTransferId)
                    appendFileTransferProgressReply(replies,out.size(),m_multipartFileTransferId,m_multipartFileTransferName,0,m_multipartFileTransferSize,false);
                m_multipartFileTransferId=0;m_multipartFileTransferName.clear();m_multipartFileTransferSize=0;
                m_multipart=false;m_multipartInline=false;m_multipartData.clear();m_multipartHeader.clear();
            }else{
                m_multipartData+=m_payload;
                if(m_multipartFileTransferId){
                    const int received=decodedProgressBytes(m_multipartData);
                    if(received-m_lastFileTransferProgressBytes>=4*1024){
                        appendFileTransferProgressReply(replies,out.size(),m_multipartFileTransferId,m_multipartFileTransferName,
                                                        received,m_multipartFileTransferSize,true);
                        m_lastFileTransferProgressBytes=received;
                    }
                }
            }
        }
        break;
    case Kind::End:
        if(m_multipart&&m_payload.isEmpty()){
            const auto options=parseFileOptions(m_multipartHeader,true);
            if(options&&m_multipartInline)
                inlineBitmap(out,m_multipartHeader,m_multipartData,grid,cell,preserveCursor,m_nextImageNumber,replies,allocateImageId);
            else if(options){
                const auto transferId=m_multipartFileTransferId?m_multipartFileTransferId:nextFileTransferId(m_nextFileTransferId);
                if(!appendFileTransferReply(replies,out.size(),*options,transferId,m_multipartData))
                    appendFileTransferProgressReply(replies,out.size(),transferId,
                        options->accessibleFileName.isEmpty()?QStringLiteral("Unnamed file"):options->accessibleFileName,
                        0,options->advertisedSize,false);
            }
        }else if(m_multipartFileTransferId){
            appendFileTransferProgressReply(replies,out.size(),m_multipartFileTransferId,m_multipartFileTransferName,0,m_multipartFileTransferSize,false);
        }
        m_multipart=false;m_multipartInline=false;m_multipartHeader.clear();m_multipartData.clear();
        m_multipartFileTransferId=0;m_multipartFileTransferName.clear();m_multipartFileTransferSize=0;m_lastFileTransferProgressBytes=0;
        break;
    }
    m_payload.clear();m_discard=false;m_state=State::Ground;
}
void LegacyGraphics::finishCsi(QByteArray &output,QList<Reply> *replies,QSize grid,QSize cell)
{
    if(m_probe=="\x1b[?1070$p"){
        appendReply(replies,output.size(),m_privatePalette?QByteArray("\x1b[?1070;1$y"):QByteArray("\x1b[?1070;2$y"));
    }else if(m_probe=="\x1b[?80$p"){
        appendReply(replies,output.size(),m_sixelDisplayMode?QByteArray("\x1b[?80;1$y"):QByteArray("\x1b[?80;2$y"));
    }else if(m_probe=="\x1b[?8452$p"){
        appendReply(replies,output.size(),m_sixelCursorRight?QByteArray("\x1b[?8452;1$y"):QByteArray("\x1b[?8452;2$y"));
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
        // combined set/reset commands. Track only the exact numeric modes
        // implemented by this adapter.
        if(m_probe.startsWith("\x1b[?")&&(m_probe.endsWith('h')||m_probe.endsWith('l'))){
            const auto body=m_probe.mid(3,m_probe.size()-4);
            bool numeric=!body.isEmpty();
            for(const auto c:body)if(!digit(c)&&c!=';'){numeric=false;break;}
            if(numeric){
                const auto modes=body.split(';');
                if(modes.contains("1070"))m_privatePalette=m_probe.endsWith('h');
                if(modes.contains("80"))m_sixelDisplayMode=m_probe.endsWith('h');
                if(modes.contains("8452")){m_sixelCursorRight=m_probe.endsWith('h');m_sixelCursorRightOverridden=true;}
            }
        }
        output+=m_probe;
    }
    m_probe.clear();m_state=State::Ground;
}
std::optional<QByteArray> LegacyGraphics::translate(QByteArrayView input,QSize grid,QSize cell,QColor background,QList<Reply> *replies,
                                                     bool preserveCursor,qreal cellScale,const ImageIdAllocator &allocateImageId)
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
                else {m_state=State::Ground;if(byte=='c'){cancelGraphics(replies,output.size());m_privatePalette=true;m_sixelDisplayMode=false;m_sixelCursorRight=m_sixelScrollsRight;m_sixelCursorRightOverridden=false;m_nextImageNumber=1;m_registerCount=256;m_sharedPalette.reset();m_accessibleImageNames.clear();}}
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
            if(m_osc&&byte==Bel)finishGraphics(output,grid,cell,background,replies,preserveCursor,cellScale,allocateImageId);
            else if(byte==Esc)m_state=State::GraphicsEscape;
            else if(byte==Can||byte==Sub)cancelGraphics(replies,output.size());
            else if(!m_discard){
                const auto payloadLimit=m_kind==Kind::File||m_kind==Kind::Part?MaxFileTransferEncoded:MaxLegacyPayload;
                if(m_payload.size()>=payloadLimit){m_discard=true;m_payload.clear();}
                else m_payload+=byte;
            }
            break;
        case State::GraphicsEscape:
            if(byte=='\\'||(m_osc&&byte==Bel))finishGraphics(output,grid,cell,background,replies,preserveCursor,cellScale,allocateImageId);
            else if(byte==Can||byte==Sub)cancelGraphics(replies,output.size());
            else {m_discard=true;m_payload.clear();if(byte!=Esc)m_state=State::Graphics;}
            break;
        }
    }
    if((m_state==State::Graphics||m_state==State::GraphicsEscape)&&m_kind==Kind::File&&m_osc&&!m_discard){
        const auto separator=m_payload.indexOf(':');
        if(separator>=0&&separator<=2048){
            const auto options=parseFileOptions(QByteArrayView(m_payload).first(separator),true);
            if(options&&!options->inlineImage){
                const auto name=options->accessibleFileName.isEmpty()?QStringLiteral("Unnamed file"):options->accessibleFileName;
                const auto encoded=QByteArrayView(m_payload).sliced(separator+1);
                const int received=decodedProgressBytes(encoded);
                if(!m_activeFileTransferId){
                    m_activeFileTransferId=nextFileTransferId(m_nextFileTransferId);
                    m_activeFileTransferName=name;
                    m_activeFileTransferSize=options->advertisedSize;
                    appendFileTransferProgressReply(replies,output.size(),m_activeFileTransferId,name,received,
                                                    options->advertisedSize,true);
                    m_lastFileTransferProgressBytes=received;
                }else if(received-m_lastFileTransferProgressBytes>=4*1024){
                    appendFileTransferProgressReply(replies,output.size(),m_activeFileTransferId,m_activeFileTransferName,
                                                    received,m_activeFileTransferSize,true);
                    m_lastFileTransferProgressBytes=received;
                }
            }
        }
    }
    return output;
}
}
