// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "ProfileSync.h"
#include "TabModel.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QTemporaryFile>
#include <QUrl>
#include <QUuid>
#include <QtConcurrentRun>
#include <cmath>
#ifdef KWI_HAVE_ENVELOPE
#include "SecureEnvelope.h"
#include <openssl/crypto.h>
#endif
namespace Kwi {
namespace {
constexpr qsizetype MaxNodes=128,MaxPlain=128*1024,MaxBox=MaxPlain+64;
bool validChannel(const QString &s){return QRegularExpression(QStringLiteral("^[a-z0-9][a-z0-9-]{0,39}$")).match(s).hasMatch();}
bool validId(const QString &s){return QRegularExpression(QStringLiteral("^[0-9a-f]{32}$")).match(s).hasMatch();}
bool validTabColor(const QString &s){return QRegularExpression(QStringLiteral("^(#[0-9a-fA-F]{3}|#[0-9a-fA-F]{6})?$")).match(s).hasMatch();}
bool validTabTitle(const QString &s){return s.size()<=128&&!s.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f-\\x9f]")));}
bool validIcon(const QString &s){
    if(s.size()>4096||s.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f-\\x9f]"))))return false;
    const bool windowsPath=s.size()>2&&s.at(1)==QLatin1Char(':')&&(s.at(2)==QLatin1Char('/')||s.at(2)==QLatin1Char('\\'));
    const auto scheme=QUrl(s).scheme().toLower();
    return windowsPath||scheme.isEmpty()||scheme==QLatin1String("file")||scheme==QLatin1String("ms-appdata");
}
bool validAcrylic(const QJsonValue &value){return value.isDouble()&&std::floor(value.toDouble())==value.toDouble()
    &&value.toInt()>=-1&&value.toInt()<=1;}
QByteArray bytes(const QJsonObject &obj){return QJsonDocument(obj).toJson(QJsonDocument::Indented);}
QString prefix(const QString &channel){return QStringLiteral("kwi-live-")+channel+QLatin1Char('-');}
bool canonicalDirectory(const QString &directory){const QFileInfo i(directory);return i.isDir()&&!i.isSymLink()&&i.canonicalFilePath()==directory;}
void wipe(QByteArray &b){b.fill('\0');b.clear();}
QSet<QString> ancestors(const QMap<QString,ProfileSync::Node> &graph,const QString &id){
    QSet<QString> seen;QStringList todo{id};
    while(!todo.isEmpty()){const auto one=todo.takeLast();if(seen.contains(one)||!graph.contains(one))continue;seen.insert(one);todo.append(graph.value(one).parents);}
    return seen;
}
bool validGraph(const QMap<QString,ProfileSync::Node> &graph){
    // A topological elimination also rejects missing parents and cycles.
    QSet<QString> placed;
    for(qsizetype i=0;i<graph.size();++i){
        bool progressed=false;
        for(const auto &node:graph)if(!placed.contains(node.id)){
            bool ready=true;for(const auto &p:node.parents)if(!placed.contains(p)){ready=false;break;}
            if(ready){placed.insert(node.id);progressed=true;}
        }
        if(!progressed)break;
    }
    return placed.size()==graph.size();
}
bool documentShape(const QJsonObject &obj,const QString &name){
    const int version=obj.value(QStringLiteral("version")).toInt();
    if(obj.value(QStringLiteral("format")).toString()!=QLatin1String("kwiNG-launch-preset")
        ||(version<1||version>18)||obj.value(QStringLiteral("name")).toString()!=name
        ||!obj.value(QStringLiteral("launch")).isObject())return false;
    if((version==1&&obj.size()!=4)||(version>=2&&version<=17&&(obj.size()!=5||!obj.value(QStringLiteral("appearance")).isObject()))
        ||(version==18&&(obj.size()!=6||!obj.value(QStringLiteral("appearance")).isObject()
                         ||!obj.value(QStringLiteral("profileKeyboardMappings")).isArray()
                         ||obj.value(QStringLiteral("profileKeyboardMappings")).toArray().size()>32)))return false;
    const auto launch=obj.value(QStringLiteral("launch")).toObject();
    if(launch.size()!=5||!launch.value(QStringLiteral("command")).isArray()||!launch.value(QStringLiteral("directoryMode")).isDouble()
        ||!launch.value(QStringLiteral("directory")).isString()||!launch.value(QStringLiteral("container")).isString()
        ||!launch.value(QStringLiteral("inheritContainerContext")).isBool())return false;
    if(version==1)return bytes(obj).size()<=MaxPlain;
    const auto appearance=obj.value(QStringLiteral("appearance")).toObject();
    const bool oldAppearance=version==2&&appearance.size()==3;
    const bool v3Appearance=version==3&&appearance.size()==4&&appearance.value(QStringLiteral("backgroundOpacity")).isDouble();
    const bool v4Appearance=version==4&&appearance.size()==6&&appearance.value(QStringLiteral("backgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("lightColorScheme")).isString()&&appearance.value(QStringLiteral("darkColorScheme")).isString();
    const bool v5Appearance=version==5&&appearance.size()==9&&appearance.value(QStringLiteral("backgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("lightColorScheme")).isString()&&appearance.value(QStringLiteral("darkColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedLightColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedDarkColorScheme")).isString();
    const bool v6Appearance=version==6&&appearance.size()==13&&appearance.value(QStringLiteral("backgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("lightColorScheme")).isString()&&appearance.value(QStringLiteral("darkColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedLightColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedDarkColorScheme")).isString()
        &&appearance.value(QStringLiteral("fontWeight")).isDouble()&&appearance.value(QStringLiteral("fontFeatures")).isObject()
        &&appearance.value(QStringLiteral("fontAxes")).isObject()&&appearance.value(QStringLiteral("unfocusedBackgroundOpacity")).isDouble();
    const bool v7Appearance=version==7&&appearance.size()==15&&appearance.value(QStringLiteral("backgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("lightColorScheme")).isString()&&appearance.value(QStringLiteral("darkColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedLightColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedDarkColorScheme")).isString()
        &&appearance.value(QStringLiteral("fontWeight")).isDouble()&&appearance.value(QStringLiteral("fontFeatures")).isObject()
        &&appearance.value(QStringLiteral("fontAxes")).isObject()&&appearance.value(QStringLiteral("unfocusedBackgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("padding")).isString()&&appearance.value(QStringLiteral("scrollbarState")).isString();
    const bool v8Appearance=version==8&&appearance.size()==19&&appearance.value(QStringLiteral("backgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("lightColorScheme")).isString()&&appearance.value(QStringLiteral("darkColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedLightColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedDarkColorScheme")).isString()
        &&appearance.value(QStringLiteral("fontWeight")).isDouble()&&appearance.value(QStringLiteral("fontFeatures")).isObject()
        &&appearance.value(QStringLiteral("fontAxes")).isObject()&&appearance.value(QStringLiteral("unfocusedBackgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("padding")).isString()&&appearance.value(QStringLiteral("scrollbarState")).isString()
        &&appearance.value(QStringLiteral("backgroundImageSource")).isString()&&appearance.value(QStringLiteral("backgroundImageOpacity")).isDouble()
        &&appearance.value(QStringLiteral("backgroundImageAlignment")).isString()
        &&appearance.value(QStringLiteral("backgroundImageStretchMode")).isString();
    const bool v9Appearance=version==9&&appearance.size()==24&&appearance.value(QStringLiteral("backgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("lightColorScheme")).isString()&&appearance.value(QStringLiteral("darkColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedLightColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedDarkColorScheme")).isString()
        &&appearance.value(QStringLiteral("fontWeight")).isDouble()&&appearance.value(QStringLiteral("fontFeatures")).isObject()
        &&appearance.value(QStringLiteral("fontAxes")).isObject()&&appearance.value(QStringLiteral("unfocusedBackgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("padding")).isString()&&appearance.value(QStringLiteral("scrollbarState")).isString()
        &&appearance.value(QStringLiteral("backgroundImageSource")).isString()&&appearance.value(QStringLiteral("backgroundImageOpacity")).isDouble()
        &&appearance.value(QStringLiteral("backgroundImageAlignment")).isString()
        &&appearance.value(QStringLiteral("backgroundImageStretchMode")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageOverride")).isBool()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageSource")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageOpacity")).isDouble()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageAlignment")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageStretchMode")).isString();
    const bool v10Appearance=version==10&&appearance.size()==25&&appearance.value(QStringLiteral("backgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("lightColorScheme")).isString()&&appearance.value(QStringLiteral("darkColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedLightColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedDarkColorScheme")).isString()
        &&appearance.value(QStringLiteral("fontWeight")).isDouble()&&appearance.value(QStringLiteral("fontFeatures")).isObject()
        &&appearance.value(QStringLiteral("fontAxes")).isObject()&&appearance.value(QStringLiteral("unfocusedBackgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("padding")).isString()&&appearance.value(QStringLiteral("scrollbarState")).isString()
        &&appearance.value(QStringLiteral("backgroundImageSource")).isString()&&appearance.value(QStringLiteral("backgroundImageOpacity")).isDouble()
        &&appearance.value(QStringLiteral("backgroundImageAlignment")).isString()
        &&appearance.value(QStringLiteral("backgroundImageStretchMode")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageOverride")).isBool()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageSource")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageOpacity")).isDouble()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageAlignment")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageStretchMode")).isString()
        &&appearance.value(QStringLiteral("intenseTextStyle")).isString();
    const bool v11Appearance=version==11&&appearance.size()==29&&appearance.value(QStringLiteral("backgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("lightColorScheme")).isString()&&appearance.value(QStringLiteral("darkColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedLightColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedDarkColorScheme")).isString()
        &&appearance.value(QStringLiteral("fontWeight")).isDouble()&&appearance.value(QStringLiteral("fontFeatures")).isObject()
        &&appearance.value(QStringLiteral("fontAxes")).isObject()&&appearance.value(QStringLiteral("unfocusedBackgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("padding")).isString()&&appearance.value(QStringLiteral("scrollbarState")).isString()
        &&appearance.value(QStringLiteral("backgroundImageSource")).isString()&&appearance.value(QStringLiteral("backgroundImageOpacity")).isDouble()
        &&appearance.value(QStringLiteral("backgroundImageAlignment")).isString()
        &&appearance.value(QStringLiteral("backgroundImageStretchMode")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageOverride")).isBool()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageSource")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageOpacity")).isDouble()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageAlignment")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageStretchMode")).isString()
        &&appearance.value(QStringLiteral("intenseTextStyle")).isString()
        &&appearance.value(QStringLiteral("cursorShape")).isString()
        &&appearance.value(QStringLiteral("cursorHeight")).isDouble()
        &&appearance.value(QStringLiteral("unfocusedCursorShape")).isString()
        &&appearance.value(QStringLiteral("unfocusedCursorHeight")).isDouble();
    const bool v12Appearance=version==12&&appearance.size()==30&&appearance.value(QStringLiteral("backgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("lightColorScheme")).isString()&&appearance.value(QStringLiteral("darkColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedLightColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedDarkColorScheme")).isString()
        &&appearance.value(QStringLiteral("fontWeight")).isDouble()&&appearance.value(QStringLiteral("fontFeatures")).isObject()
        &&appearance.value(QStringLiteral("fontAxes")).isObject()&&appearance.value(QStringLiteral("unfocusedBackgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("padding")).isString()&&appearance.value(QStringLiteral("scrollbarState")).isString()
        &&appearance.value(QStringLiteral("backgroundImageSource")).isString()&&appearance.value(QStringLiteral("backgroundImageOpacity")).isDouble()
        &&appearance.value(QStringLiteral("backgroundImageAlignment")).isString()
        &&appearance.value(QStringLiteral("backgroundImageStretchMode")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageOverride")).isBool()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageSource")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageOpacity")).isDouble()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageAlignment")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageStretchMode")).isString()
        &&appearance.value(QStringLiteral("intenseTextStyle")).isString()
        &&appearance.value(QStringLiteral("cursorShape")).isString()
        &&appearance.value(QStringLiteral("cursorHeight")).isDouble()
        &&appearance.value(QStringLiteral("unfocusedCursorShape")).isString()
        &&appearance.value(QStringLiteral("unfocusedCursorHeight")).isDouble()
        &&appearance.value(QStringLiteral("tabColor")).isString();
    const bool v13Appearance=((version==13&&appearance.size()==32)||(version==14&&appearance.size()==33)||(version==15&&appearance.size()==34)
        ||(version==16&&appearance.size()==36)||(version==17&&appearance.size()==38)||(version==18&&appearance.size()==38))
        &&appearance.value(QStringLiteral("backgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("lightColorScheme")).isString()&&appearance.value(QStringLiteral("darkColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedLightColorScheme")).isString()
        &&appearance.value(QStringLiteral("unfocusedDarkColorScheme")).isString()
        &&appearance.value(QStringLiteral("fontWeight")).isDouble()&&appearance.value(QStringLiteral("fontFeatures")).isObject()
        &&appearance.value(QStringLiteral("fontAxes")).isObject()&&appearance.value(QStringLiteral("unfocusedBackgroundOpacity")).isDouble()
        &&appearance.value(QStringLiteral("padding")).isString()&&appearance.value(QStringLiteral("scrollbarState")).isString()
        &&appearance.value(QStringLiteral("backgroundImageSource")).isString()&&appearance.value(QStringLiteral("backgroundImageOpacity")).isDouble()
        &&appearance.value(QStringLiteral("backgroundImageAlignment")).isString()
        &&appearance.value(QStringLiteral("backgroundImageStretchMode")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageOverride")).isBool()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageSource")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageOpacity")).isDouble()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageAlignment")).isString()
        &&appearance.value(QStringLiteral("unfocusedBackgroundImageStretchMode")).isString()
        &&appearance.value(QStringLiteral("intenseTextStyle")).isString()
        &&appearance.value(QStringLiteral("cursorShape")).isString()
        &&appearance.value(QStringLiteral("cursorHeight")).isDouble()
        &&appearance.value(QStringLiteral("unfocusedCursorShape")).isString()
        &&appearance.value(QStringLiteral("unfocusedCursorHeight")).isDouble()
        &&appearance.value(QStringLiteral("tabColor")).isString()
        &&appearance.value(QStringLiteral("tabTitle")).isString()
        &&appearance.value(QStringLiteral("suppressApplicationTitle")).isBool()
        &&(version<14||appearance.value(QStringLiteral("hidden")).isBool())
        &&(version<15||(appearance.value(QStringLiteral("icon")).isString()&&validIcon(appearance.value(QStringLiteral("icon")).toString())))
        &&(version<16||(validAcrylic(appearance.value(QStringLiteral("useAcrylic")))
            &&validAcrylic(appearance.value(QStringLiteral("unfocusedUseAcrylic")))))
        &&(version<17||(validAcrylic(appearance.value(QStringLiteral("retroTerminalEffect")))
            &&validAcrylic(appearance.value(QStringLiteral("unfocusedRetroTerminalEffect")))));
    return (oldAppearance||v3Appearance||v4Appearance||v5Appearance||v6Appearance||v7Appearance||v8Appearance||v9Appearance||v10Appearance||v11Appearance||v12Appearance||v13Appearance)
        &&appearance.value(QStringLiteral("colorScheme")).isString()
        &&appearance.value(QStringLiteral("fontFamily")).isString()&&appearance.value(QStringLiteral("fontPointSize")).isDouble()
        &&validTabColor(appearance.value(QStringLiteral("tabColor")).toString())
        &&validTabTitle(appearance.value(QStringLiteral("tabTitle")).toString())
        &&(version<14||appearance.value(QStringLiteral("hidden")).isBool())
        &&(version<15||(appearance.value(QStringLiteral("icon")).isString()&&validIcon(appearance.value(QStringLiteral("icon")).toString())))
        &&(version<16||(validAcrylic(appearance.value(QStringLiteral("useAcrylic")))
            &&validAcrylic(appearance.value(QStringLiteral("unfocusedUseAcrylic")))))
        &&(version<17||(validAcrylic(appearance.value(QStringLiteral("retroTerminalEffect")))
            &&validAcrylic(appearance.value(QStringLiteral("unfocusedRetroTerminalEffect")))))
        &&bytes(obj).size()<=MaxPlain;
}
QString keyboardMappingKey(const QJsonObject &mapping){
    if(mapping.value(QStringLiteral("matchMode")).toString()==QLatin1String("physical"))
        return QStringLiteral("physical:%1:%2").arg(mapping.value(QStringLiteral("nativeScanCode")).toVariant().toULongLong())
            .arg(mapping.value(QStringLiteral("modifiers")).toInt());
    return QStringLiteral("logical:")+mapping.value(QStringLiteral("shortcut")).toString();
}
QMap<QString,QJsonObject> keyboardMappingMap(const QJsonObject &document){
    QMap<QString,QJsonObject> result;
    if(document.value(QStringLiteral("version")).toInt()<18)return result;
    for(const auto &value:document.value(QStringLiteral("profileKeyboardMappings")).toArray())
        if(value.isObject())result.insert(keyboardMappingKey(value.toObject()),value.toObject());
    return result;
}
QJsonObject normalizeDocument(QJsonObject obj){
    const int version=obj.value(QStringLiteral("version")).toInt();
    if(version==1){
        obj.insert(QStringLiteral("appearance"),QJsonObject{{QStringLiteral("colorScheme"),QString{}},
            {QStringLiteral("fontFamily"),QString{}},{QStringLiteral("fontPointSize"),0.0},{QStringLiteral("backgroundOpacity"),-1.0},
            {QStringLiteral("lightColorScheme"),QString{}},{QStringLiteral("darkColorScheme"),QString{}},
            {QStringLiteral("unfocusedColorScheme"),QString{}},{QStringLiteral("unfocusedLightColorScheme"),QString{}},
            {QStringLiteral("unfocusedDarkColorScheme"),QString{}},{QStringLiteral("fontWeight"),0},
            {QStringLiteral("fontFeatures"),QJsonObject{}},{QStringLiteral("fontAxes"),QJsonObject{}},
            {QStringLiteral("unfocusedBackgroundOpacity"),-1.0},{QStringLiteral("padding"),QString{}},
            {QStringLiteral("scrollbarState"),QString{}},{QStringLiteral("backgroundImageSource"),QString{}},
            {QStringLiteral("backgroundImageOpacity"),1.0},{QStringLiteral("backgroundImageAlignment"),QStringLiteral("center")},
            {QStringLiteral("backgroundImageStretchMode"),QStringLiteral("uniformToFill")},
            {QStringLiteral("unfocusedBackgroundImageOverride"),false},{QStringLiteral("unfocusedBackgroundImageSource"),QString{}},
            {QStringLiteral("unfocusedBackgroundImageOpacity"),1.0},{QStringLiteral("unfocusedBackgroundImageAlignment"),QStringLiteral("center")},
            {QStringLiteral("unfocusedBackgroundImageStretchMode"),QStringLiteral("uniformToFill")},{QStringLiteral("intenseTextStyle"),QString{}},
            {QStringLiteral("cursorShape"),QString{}},{QStringLiteral("cursorHeight"),0},
            {QStringLiteral("unfocusedCursorShape"),QString{}},{QStringLiteral("unfocusedCursorHeight"),0},
            {QStringLiteral("tabColor"),QString{}},{QStringLiteral("tabTitle"),QString{}},
            {QStringLiteral("suppressApplicationTitle"),false},{QStringLiteral("hidden"),false},{QStringLiteral("icon"),QString{}},
            {QStringLiteral("useAcrylic"),-1},{QStringLiteral("unfocusedUseAcrylic"),-1},
            {QStringLiteral("retroTerminalEffect"),-1},{QStringLiteral("unfocusedRetroTerminalEffect"),-1}});
    }else{
        auto appearance=obj.value(QStringLiteral("appearance")).toObject();
        if(version==2)appearance.insert(QStringLiteral("backgroundOpacity"),-1.0);
        if(version<4){appearance.insert(QStringLiteral("lightColorScheme"),QString{});appearance.insert(QStringLiteral("darkColorScheme"),QString{});}
        if(version<5){appearance.insert(QStringLiteral("unfocusedColorScheme"),QString{});
            appearance.insert(QStringLiteral("unfocusedLightColorScheme"),QString{});appearance.insert(QStringLiteral("unfocusedDarkColorScheme"),QString{});}
        if(version<6){appearance.insert(QStringLiteral("fontWeight"),0);appearance.insert(QStringLiteral("fontFeatures"),QJsonObject{});
            appearance.insert(QStringLiteral("fontAxes"),QJsonObject{});appearance.insert(QStringLiteral("unfocusedBackgroundOpacity"),-1.0);}
        if(version<7){appearance.insert(QStringLiteral("padding"),QString{});appearance.insert(QStringLiteral("scrollbarState"),QString{});}
        if(version<8){appearance.insert(QStringLiteral("backgroundImageSource"),QString{});appearance.insert(QStringLiteral("backgroundImageOpacity"),1.0);
            appearance.insert(QStringLiteral("backgroundImageAlignment"),QStringLiteral("center"));
            appearance.insert(QStringLiteral("backgroundImageStretchMode"),QStringLiteral("uniformToFill"));}
        if(version<9){appearance.insert(QStringLiteral("unfocusedBackgroundImageOverride"),false);
            appearance.insert(QStringLiteral("unfocusedBackgroundImageSource"),QString{});
            appearance.insert(QStringLiteral("unfocusedBackgroundImageOpacity"),1.0);
            appearance.insert(QStringLiteral("unfocusedBackgroundImageAlignment"),QStringLiteral("center"));
            appearance.insert(QStringLiteral("unfocusedBackgroundImageStretchMode"),QStringLiteral("uniformToFill"));}
        if(version<10)appearance.insert(QStringLiteral("intenseTextStyle"),QString{});
        if(version<11){appearance.insert(QStringLiteral("cursorShape"),QString{});appearance.insert(QStringLiteral("cursorHeight"),0);
            appearance.insert(QStringLiteral("unfocusedCursorShape"),QString{});appearance.insert(QStringLiteral("unfocusedCursorHeight"),0);}
        if(version<12)appearance.insert(QStringLiteral("tabColor"),QString{});
        if(version<13){appearance.insert(QStringLiteral("tabTitle"),QString{});appearance.insert(QStringLiteral("suppressApplicationTitle"),false);}
        if(version<14)appearance.insert(QStringLiteral("hidden"),false);
        if(version<15)appearance.insert(QStringLiteral("icon"),QString{});
        if(version<16){appearance.insert(QStringLiteral("useAcrylic"),-1);appearance.insert(QStringLiteral("unfocusedUseAcrylic"),-1);}
        if(version<17){appearance.insert(QStringLiteral("retroTerminalEffect"),-1);appearance.insert(QStringLiteral("unfocusedRetroTerminalEffect"),-1);}
        obj.insert(QStringLiteral("appearance"),appearance);
    }
    if(version<17)obj.insert(QStringLiteral("version"),17);
    return obj;
}
QJsonObject subset(const QJsonObject &launch,const QStringList &keys){QJsonObject out;for(const auto &key:keys)out.insert(key,launch.value(key));return out;}
}
ProfileSync::ProfileSync(QObject *parent):QObject(parent){
    m_timer.setInterval(30000);connect(&m_timer,&QTimer::timeout,this,&ProfileSync::poll);
    connect(&m_scan,&QFutureWatcher<Scan>::finished,this,[this]{auto result=m_scan.future().takeResult();if(m_active)reviewGraph(std::move(result));m_scanPending=false;Q_EMIT changed();});
    connect(&m_write,&QFutureWatcher<bool>::finished,this,[this]{
        const bool ok=m_write.result();
        if(m_active){
            if(ok)commitLocal(m_publishing,m_expected,m_publishId);
            else m_message=i18n("Encrypted revision could not be written. The local profile was not changed.");
        }
        m_publishing={};m_expected.clear();m_publishId.clear();m_writePending=false;Q_EMIT changed();
    });
}
ProfileSync::~ProfileSync(){stop();m_scan.waitForFinished();m_write.waitForFinished();}
bool ProfileSync::available() const {
#ifdef KWI_HAVE_ENVELOPE
    return true;
#else
    return false;
#endif
}
ProfileSync::Merge ProfileSync::merge(const QJsonObject &sourceBase,const QList<QJsonObject> &sourceVersions){
    Merge result;
    const auto base=normalizeDocument(sourceBase);
    QList<QJsonObject> versions;
    for(const auto &version:sourceVersions)versions.append(normalizeDocument(version));
    const auto name=base.value(QStringLiteral("name")).toString();
    if(name.isEmpty()||!documentShape(base,name)||versions.isEmpty())return result;
    for(const auto &version:versions)if(!documentShape(version,name))return result;
    const QList<QStringList> launchGroups{{QStringLiteral("command")},{QStringLiteral("directoryMode"),QStringLiteral("directory")},
        {QStringLiteral("container"),QStringLiteral("inheritContainerContext")}};
    const QList<QStringList> appearanceGroups{{QStringLiteral("colorScheme")},{QStringLiteral("fontFamily"),QStringLiteral("fontPointSize")},
        {QStringLiteral("backgroundOpacity")},{QStringLiteral("lightColorScheme")},{QStringLiteral("darkColorScheme")},
        {QStringLiteral("unfocusedColorScheme")},{QStringLiteral("unfocusedLightColorScheme")},{QStringLiteral("unfocusedDarkColorScheme")},
        {QStringLiteral("fontWeight")},{QStringLiteral("fontFeatures")},{QStringLiteral("fontAxes")},{QStringLiteral("unfocusedBackgroundOpacity")},
        {QStringLiteral("padding")},{QStringLiteral("scrollbarState")},{QStringLiteral("backgroundImageSource")},
        {QStringLiteral("backgroundImageOpacity")},{QStringLiteral("backgroundImageAlignment")},{QStringLiteral("backgroundImageStretchMode")},
        {QStringLiteral("unfocusedBackgroundImageOverride"),QStringLiteral("unfocusedBackgroundImageSource"),
         QStringLiteral("unfocusedBackgroundImageOpacity"),QStringLiteral("unfocusedBackgroundImageAlignment"),
         QStringLiteral("unfocusedBackgroundImageStretchMode")},{QStringLiteral("intenseTextStyle")},
        {QStringLiteral("cursorShape"),QStringLiteral("cursorHeight")},
        {QStringLiteral("unfocusedCursorShape"),QStringLiteral("unfocusedCursorHeight")},
        {QStringLiteral("tabColor")},
        {QStringLiteral("tabTitle"),QStringLiteral("suppressApplicationTitle")},
        {QStringLiteral("hidden")},{QStringLiteral("icon")},{QStringLiteral("useAcrylic")},{QStringLiteral("unfocusedUseAcrylic")},
        {QStringLiteral("retroTerminalEffect")},{QStringLiteral("unfocusedRetroTerminalEffect")}};
    const auto mergeFields=[&](const QJsonObject &original,const QString &section,const QList<QStringList> &groups){
        auto merged=original;
        for(const auto &keys:groups){
            const auto start=subset(original,keys);QJsonObject chosen=start;bool changed=false,conflict=false;
            for(const auto &version:versions){
                const auto candidate=subset(version.value(section).toObject(),keys);
                if(candidate==start)continue;
                if(changed&&candidate!=chosen){conflict=true;break;}
                chosen=candidate;changed=true;
            }
            if(conflict)result.conflicts.append(section+QLatin1Char('/')+keys.join(QLatin1Char('/')));
            else for(auto it=chosen.begin();it!=chosen.end();++it)merged.insert(it.key(),it.value());
        }
        return merged;
    };
    const auto mergedLaunch=mergeFields(base.value(QStringLiteral("launch")).toObject(),QStringLiteral("launch"),launchGroups);
    const auto mergedAppearance=mergeFields(base.value(QStringLiteral("appearance")).toObject(),QStringLiteral("appearance"),appearanceGroups);
    result.document=base;result.document.insert(QStringLiteral("launch"),mergedLaunch);
    result.document.insert(QStringLiteral("appearance"),mergedAppearance);

    const auto baseMappings=keyboardMappingMap(base);
    QSet<QString> mappingKeys;
    for(auto it=baseMappings.cbegin();it!=baseMappings.cend();++it)mappingKeys.insert(it.key());
    for(const auto &version:versions){
        const auto candidate=keyboardMappingMap(version);
        for(auto it=candidate.cbegin();it!=candidate.cend();++it)mappingKeys.insert(it.key());
    }
    QMap<QString,QJsonObject> mergedMappings=baseMappings;
    for(const QString &key:mappingKeys){
        const bool baseHas=baseMappings.contains(key);
        const QJsonObject baseValue=baseMappings.value(key);
        bool changed=false,conflict=false,chosenExists=baseHas;
        QJsonObject chosen=baseValue;
        for(const auto &version:versions){
            if(version.value(QStringLiteral("version")).toInt()<18)continue;
            const auto candidateMappings=keyboardMappingMap(version);
            const bool candidateExists=candidateMappings.contains(key);
            const QJsonObject candidate=candidateMappings.value(key);
            if(candidateExists==baseHas&&(!candidateExists||candidate==baseValue))continue;
            if(changed&&(candidateExists!=chosenExists||(candidateExists&&candidate!=chosen))){conflict=true;break;}
            changed=true;chosenExists=candidateExists;chosen=candidate;
        }
        if(conflict){result.conflicts.append(QStringLiteral("profileKeyboardMappings/")+key);continue;}
        if(changed){
            if(chosenExists)mergedMappings.insert(key,chosen);
            else mergedMappings.remove(key);
        }
    }
    const bool hasKeyboardMappingState=base.value(QStringLiteral("version")).toInt()>=18
        ||std::any_of(versions.cbegin(),versions.cend(),[](const QJsonObject &version){return version.value(QStringLiteral("version")).toInt()>=18;});
    if(hasKeyboardMappingState){
        QJsonArray mappings;
        for(auto it=mergedMappings.cbegin();it!=mergedMappings.cend();++it)mappings.append(it.value());
        result.document.insert(QStringLiteral("version"),18);
        result.document.insert(QStringLiteral("profileKeyboardMappings"),mappings);
    }
    result.ok=result.conflicts.isEmpty();return result;
}
QStringList ProfileSync::heads(const QMap<QString,Node> &graph){
    QSet<QString> parents;for(const auto &node:graph)for(const auto &p:node.parents)parents.insert(p);
    QStringList out;for(auto it=graph.cbegin();it!=graph.cend();++it)if(!parents.contains(it.key()))out.append(it.key());return out;
}
QString ProfileSync::commonAncestor(const QMap<QString,Node> &graph,const QStringList &ids){
    if(ids.isEmpty())return {};
    auto common=ancestors(graph,ids.first());for(const auto &id:ids)common.intersect(ancestors(graph,id));
    // Multiple incomparable merge bases are ambiguous; never choose one by clock or device ID.
    auto maximal=common;
    for(const auto &id:common){auto older=ancestors(graph,id);older.remove(id);for(const auto &one:older)maximal.remove(one);}
    return maximal.size()==1?*maximal.begin():QString{};
}
ProfileSync::Scan ProfileSync::readGraph(const QString &directory,const QString &channel,const QString &name,QByteArray pass,QMap<QString,Node> cache){
    Scan result;
#ifdef KWI_HAVE_ENVELOPE
    if(!canonicalDirectory(directory)||!validChannel(channel)||!WorkflowStore::validName(name)){wipe(pass);result.error=QStringLiteral("Invalid sync directory or channel");return result;}
    const auto files=QDir(directory).entryInfoList({prefix(channel)+QStringLiteral("*.kwisync")},QDir::Files|QDir::Hidden|QDir::System,QDir::Name);
    if(files.size()>MaxNodes){wipe(pass);result.error=QStringLiteral("Revision history limit reached; archive to a new channel");return result;}
    for(const auto &file:files){
        const auto id=file.fileName().mid(prefix(channel).size()).chopped(8); // .kwisync
        if(!validId(id)||file.isSymLink()||!file.isFile()||file.size()<=0||file.size()>MaxBox){result.error=QStringLiteral("Invalid revision filename or size");break;}
        QFile source(file.absoluteFilePath());
        if(!source.open(QIODevice::ReadOnly)){result.error=QStringLiteral("Cannot read a revision");break;}
        const auto box=source.read(MaxBox+1);const auto digest=QCryptographicHash::hash(box,QCryptographicHash::Sha256);
        if(box.size()>MaxBox||source.error()!=QFileDevice::NoError){result.error=QStringLiteral("Unreadable revision");break;}
        if(cache.contains(id)&&cache.value(id).digest==digest){result.nodes.insert(id,cache.value(id));continue;}
        std::string plain;
        if(!Platform::unseal({box.constData(),static_cast<std::size_t>(box.size())},{pass.constData(),static_cast<std::size_t>(pass.size())},plain)){
            result.error=QStringLiteral("Revision authentication failed; wrong key or damaged revision");break;
        }
        const auto obj=QJsonDocument::fromJson(QByteArray(plain.data(),plain.size())).object();
        OPENSSL_cleanse(plain.data(),plain.size());
        Node node;node.id=id;node.digest=digest;node.document=obj.value(QStringLiteral("document")).toObject();
        const auto parents=obj.value(QStringLiteral("parents")).toArray();
        if(obj.value(QStringLiteral("format")).toString()!=QLatin1String("kwing-live-profile")||obj.value(QStringLiteral("version")).toInt()!=1
            ||obj.value(QStringLiteral("channel")).toString()!=channel||obj.value(QStringLiteral("id")).toString()!=id
            ||!obj.value(QStringLiteral("parents")).isArray()||parents.size()>MaxNodes||!documentShape(node.document,name)){
            result.error=QStringLiteral("Revision metadata or profile is invalid");break;
        }
        for(const auto &p:parents){
            const auto parent=p.toString();
            if(!validId(parent)||parent==id||node.parents.contains(parent)){result.error=QStringLiteral("Invalid revision ancestry");break;}
            node.parents.append(parent);
        }
        if(!result.error.isEmpty())break;
        result.nodes.insert(id,node);
    }
    if(result.error.isEmpty()&&!validGraph(result.nodes))result.error=QStringLiteral("Revision ancestry is incomplete or cyclic; wait for folder synchronization");
    // A previously observed immutable node disappearing or being replaced is a
    // rollback/conflict, not an instruction to overwrite the local profile.
    if(result.error.isEmpty())for(auto it=cache.cbegin();it!=cache.cend();++it){
        if(!result.nodes.contains(it.key())||result.nodes.value(it.key()).digest!=it->digest){result.error=QStringLiteral("Previously authenticated revision was removed or changed");break;}
    }
    result.ok=result.error.isEmpty();
#endif
    wipe(pass);return result;
}
bool ProfileSync::writeNode(const QString &directory,const QString &channel,const QString &name,const Node &node,QByteArray pass){
    bool ok=false;
#ifdef KWI_HAVE_ENVELOPE
    if(canonicalDirectory(directory)&&validChannel(channel)&&validId(node.id)&&documentShape(node.document,name)&&node.parents.size()<=MaxNodes){
        const auto target=QDir(directory).filePath(prefix(channel)+node.id+QStringLiteral(".kwisync"));
        const auto doc=QJsonDocument(QJsonObject{{QStringLiteral("format"),QStringLiteral("kwing-live-profile")},{QStringLiteral("version"),1},
            {QStringLiteral("channel"),channel},{QStringLiteral("id"),node.id},{QStringLiteral("parents"),QJsonArray::fromStringList(node.parents)},
            {QStringLiteral("document"),node.document}}).toJson(QJsonDocument::Compact);
        std::string box;
        if(doc.size()<=MaxPlain&&Platform::seal({doc.constData(),static_cast<std::size_t>(doc.size())},{pass.constData(),static_cast<std::size_t>(pass.size())},box)){
            QTemporaryFile file(QDir(directory).filePath(QStringLiteral(".kwi-live-XXXXXX")));
            if(file.open()&&file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)&&file.write(box.data(),box.size())==static_cast<qint64>(box.size())&&file.flush()){
                file.close();if(!QFileInfo::exists(target)&&!QFileInfo(target).isSymLink()&&file.rename(target)){file.setAutoRemove(false);ok=true;}
            }
        }
    }
#endif
    wipe(pass);return ok;
}
QString ProfileSync::markerKey() const{
    const QString key=m_directory+QLatin1Char('\n')+m_channel+QLatin1Char('\n')+m_name;
    return QStringLiteral("profileSync/")+QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(),QCryptographicHash::Sha256).toHex());
}
bool ProfileSync::start(TabModel *model,const QUrl &folder,const QString &channel,const QString &name,const QString &passphrase,bool confirmed){
    const auto pass=passphrase.toUtf8();
    if(!confirmed||m_active||busy()||!available()||!model||!folder.isLocalFile()||!folder.host().isEmpty()
        ||!validChannel(channel)||!model->syncableProfiles().contains(name)||!WorkflowStore::validName(name)||pass.size()<12||pass.size()>1024)return false;
    const QFileInfo info(folder.toLocalFile());
    if(!info.isDir()||info.isSymLink()||info.canonicalFilePath().isEmpty()||model->teamDocument(QStringLiteral("preset"),name,true,true,true,true).isEmpty())return false;
    m_directory=info.canonicalFilePath();m_channel=channel;m_name=name;m_model=model;m_pass=pass;m_graph.clear();
    m_base=QSettings().value(markerKey()).toString();m_active=true;m_conflict.clear();m_timer.start();poll();return true;
}
bool ProfileSync::startManaged(TabModel *model,const QUrl &folder,const QString &channel,const QString &name,const QString &passphrase){
    if(!start(model,folder,channel,name,passphrase,true))return false;
    m_timer.stop();return true;
}
void ProfileSync::poll(){
    if(!m_active||busy()||!m_model)return;
    m_scanPending=true;m_message=i18n("Authenticating encrypted revision history…");Q_EMIT changed();
    const auto directory=m_directory,channel=m_channel,name=m_name;const auto pass=m_pass;const auto cache=m_graph;
    m_scan.setFuture(QtConcurrent::run([directory,channel,name,pass,cache]{return readGraph(directory,channel,name,pass,cache);}));
}
void ProfileSync::markConflict(const QByteArray &local,const QString &reason,const QStringList &heads){
    m_conflictLocal=local;m_heads=heads;
    QJsonArray branches;for(const auto &id:heads)branches.append(QJsonObject{{QStringLiteral("id"),id},{QStringLiteral("preset"),m_graph.value(id).document}});
    m_conflict=QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("reason"),reason},{QStringLiteral("local"),QJsonDocument::fromJson(local).object()},
        {QStringLiteral("branches"),branches}}).toJson(QJsonDocument::Indented));
    m_message=i18n("Profile conflict. Choose a reviewed branch or keep the local version; no changes have been discarded.");
}
void ProfileSync::reviewGraph(Scan scan){
    if(!scan.ok){m_message=scan.error;return;}
    // Validate every authenticated document using the existing preset parser.
    if(!m_model)return;
    for(const auto &node:scan.nodes)if(!m_model->teamReview(QStringLiteral("preset"),m_name,bytes(node.document)).value(QStringLiteral("valid")).toBool()){
        m_message=i18n("An authenticated revision contains an invalid launch profile.");return;
    }
    m_graph=std::move(scan.nodes);
    const auto current=m_model->teamDocument(QStringLiteral("preset"),m_name,true,true,true,true);
    const auto local=QJsonDocument::fromJson(current).object();
    if(!documentShape(local,m_name)){m_message=i18n("The local profile is missing or invalid; synchronization paused.");return;}
    const auto branches=heads(m_graph);
    m_conflict.clear();m_heads.clear();m_conflictLocal.clear();
    if(branches.isEmpty()){
        if(!m_base.isEmpty()){m_message=i18n("Previously synchronized history is missing; refusing to initialize a replacement.");return;}
        publish(local,{},current);return;
    }
    if(!m_base.isEmpty()&&!m_graph.contains(m_base)){m_message=i18n("The saved base revision is missing; wait for synchronization or use a new channel.");return;}
    if(m_base.isEmpty()){
        // Joining a channel requires a known common state, or explicit resolution.
        for(const auto &id:branches)if(m_graph.value(id).document==local){m_base=id;break;}
        if(m_base.isEmpty()){markConflict(current,i18n("No known common local revision."),branches);return;}
    }
    QList<QJsonObject> versions;for(const auto &id:branches)versions.append(m_graph.value(id).document);
    QStringList candidates=branches;
    if(local!=m_graph.value(m_base).document){versions.append(local);candidates.append(m_base);}
    const auto base=commonAncestor(m_graph,candidates);
    if(base.isEmpty()){markConflict(current,i18n("No unique common ancestor."),branches);return;}
    const auto merged=merge(m_graph.value(base).document,versions);
    if(!merged.ok){markConflict(current,i18n("Conflicting field groups: %1",merged.conflicts.join(QStringLiteral(", "))),branches);return;}
    if(branches.size()==1&&m_graph.value(branches.first()).document==merged.document){
        commitLocal(merged.document,current,branches.first());return;
    }
    publish(merged.document,branches,current);
}
void ProfileSync::publish(const QJsonObject &document,const QStringList &parents,const QByteArray &expected){
    if(m_graph.size()>=MaxNodes){m_message=i18n("Revision limit reached. Start a new reviewed channel to archive old history.");return;}
    m_publishId=QUuid::createUuid().toString(QUuid::Id128);m_publishing=document;m_expected=expected;
    const Node node{m_publishId,parents,document,{}};
    const auto directory=m_directory,channel=m_channel,name=m_name;const auto pass=m_pass;
    m_writePending=true;m_message=i18n("Publishing authenticated merged revision…");
    m_write.setFuture(QtConcurrent::run([directory,channel,name,node,pass]{return writeNode(directory,channel,name,node,pass);}));
}
void ProfileSync::commitLocal(const QJsonObject &document,const QByteArray &expected,const QString &id){
    if(!m_model||m_model->teamDocument(QStringLiteral("preset"),m_name,true,true,true,true)!=expected){
        m_message=i18n("Local profile changed during synchronization. The immutable revision remains available; retrying next cycle.");return;
    }
    if(QJsonDocument::fromJson(expected).object()!=document&&!m_model->applySyncedPreset(m_name,expected,bytes(document))){
        m_message=i18n("Profile could not be applied without replacing a changed or non-editable preset.");return;
    }
    m_base=id;QSettings settings;settings.setValue(markerKey(),m_base);settings.sync();
    m_message=i18n("Profile synchronized. Environment variables remain local. No command was launched.");m_conflict.clear();m_heads.clear();m_conflictLocal.clear();
}
QVariantList ProfileSync::choices() const{
    QVariantList out;if(m_conflict.isEmpty())return out;
    out.append(QVariantMap{{QStringLiteral("id"),QStringLiteral("local")},{QStringLiteral("label"),i18n("Keep this device's current version")}});
    for(const auto &id:m_heads)out.append(QVariantMap{{QStringLiteral("id"),id},{QStringLiteral("label"),i18n("Use reviewed revision %1",id.left(10))}});
    return out;
}
bool ProfileSync::resolve(const QString &choice,bool confirmed){
    if(!confirmed||!m_active||busy()||!m_model||m_conflict.isEmpty()||
        m_model->teamDocument(QStringLiteral("preset"),m_name,true,true,true,true)!=m_conflictLocal)return false;
    QJsonObject doc;
    if(choice==QLatin1String("local"))doc=QJsonDocument::fromJson(m_conflictLocal).object();
    else if(m_heads.contains(choice))doc=m_graph.value(choice).document;
    else return false;
    publish(doc,m_heads,m_conflictLocal);Q_EMIT changed();return true;
}
void ProfileSync::stop(){
    m_active=false;m_timer.stop();wipe(m_pass);m_graph.clear();m_heads.clear();m_conflict.clear();m_conflictLocal.clear();m_model.clear();
    m_message=i18n("Continuous synchronization stopped. In-flight immutable writes may finish; nothing further will be applied.");Q_EMIT changed();
}
}
