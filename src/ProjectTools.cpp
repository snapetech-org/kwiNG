// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "ProjectTools.h"
#include "TabModel.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <QStandardPaths>
#include <QStringDecoder>
namespace Kwi {
namespace {
const auto Store=QStringLiteral("extensions/v1/");
constexpr qsizetype Limit=128*1024;
bool token(const QString &s,const QString &pattern){const auto m=QRegularExpression(pattern).match(s);return m.hasMatch()&&m.capturedLength()==s.size();}
bool safe(const QString &s,qsizetype max){return !s.isEmpty()&&s.size()<=max&&WorkflowStore::validText(s)&&!s.contains(QLatin1Char('\n'))&&!s.contains(QLatin1Char('\t'));}
QString canonical(const QString &path){const QFileInfo info(path);return info.isAbsolute()&&info.isDir()?info.canonicalFilePath():QString{};}
QString revision(const QByteArray &bytes){return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());}
QStringList cloudScopeFlags(const QString &provider,const QString &scope,const QString &group){
    if(provider==QLatin1String("aws")&&token(scope,QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.@-]{0,127}$"))
        &&token(group,QStringLiteral("^[a-z]{2}(-[a-z0-9]+){1,4}-[0-9]{1,2}$")))
        return {QStringLiteral("--profile"),scope,QStringLiteral("--region"),group};
    if(provider==QLatin1String("azure")&&token(scope,QStringLiteral("^[A-Fa-f0-9]{8}-[A-Fa-f0-9]{4}-[A-Fa-f0-9]{4}-[A-Fa-f0-9]{4}-[A-Fa-f0-9]{12}$"))
        &&token(group,QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,79}$")))
        return {QStringLiteral("--subscription"),scope};
    if(provider==QLatin1String("gcp")&&token(scope,QStringLiteral("^[a-z][a-z0-9-]{4,28}[a-z0-9]$"))
        &&token(group,QStringLiteral("^[a-z][a-z0-9-]{1,30}-[a-z]$")))
        return {QStringLiteral("--project"),scope};
    if(provider==QLatin1String("kube")&&token(scope,QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.:@/-]{0,255}$"))
        &&token(group,QStringLiteral("^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$")))
        return {QStringLiteral("--context"),scope};
    return {};
}
bool https(const QString &text){const QUrl url(text,QUrl::StrictMode);return url.isValid()&&url.scheme()==QLatin1String("https")&&!url.host().isEmpty()&&url.userInfo().isEmpty()&&text.size()<=2048&&safe(text,2048);}
}
ProjectTools::ProjectTools(QObject *parent):QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_process.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_timeout,&QTimer::timeout,this,[this]{m_aborted=true;m_message=i18n("Provider timed out.");m_process.kill();});
    connect(&m_process,&QProcess::readyReadStandardOutput,this,[this]{
        m_bytes+=m_process.readAllStandardOutput();
        if(m_bytes.size()>Limit){m_aborted=true;m_message=i18n("Provider output exceeded its limit.");m_process.kill();}
    });
    connect(&m_process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
        if(e==QProcess::FailedToStart){m_timeout.stop();reject(i18n("Provider could not start."));}
    });
    connect(&m_process,&QProcess::finished,this,[this](int code,QProcess::ExitStatus status){
        m_timeout.stop();m_bytes+=m_process.readAllStandardOutput();
        if(!m_aborted&&(code==0||(m_mode==QLatin1String("screen")&&code>=9&&code<=127))&&status==QProcess::NormalExit&&m_bytes.size()<=Limit){
            if(m_mode==QLatin1String("git"))m_rows=parseWorktrees(m_bytes);
            else if(m_mode==QLatin1String("tmux"))m_rows=parsePanes(m_bytes);
            else if(m_mode==QLatin1String("zellij")||m_mode==QLatin1String("screen"))m_rows=parseMuxSessions(m_bytes,m_mode);
            else if(m_mode.startsWith(QLatin1String("work/")))m_rows=parseWorkItems(m_bytes,m_mode.mid(5));
            else if(m_mode.startsWith(QLatin1String("cloud/"))){
                bool valid=false;m_rows=parseCloudInventory(m_bytes,m_mode.mid(6),&valid);
                if(!valid){m_message=i18n("Cloud provider returned malformed or unsupported inventory.");m_bytes.clear();Q_EMIT changed();return;}
            }
            else if(m_mode.startsWith(QLatin1String("accounts/"))||m_mode.startsWith(QLatin1String("details/"))||m_mode==QLatin1String("cloud-logs")){
                bool valid=false;
                if(m_mode.startsWith(QLatin1String("accounts/")))m_rows=parseCloudAccounts(m_bytes,m_mode.mid(9),&valid);
                else if(m_mode.startsWith(QLatin1String("details/")))m_rows=parseCloudDetail(m_bytes,m_mode.mid(8),m_cloudTarget,&valid);
                else {
                    // Logs are untrusted program text. Display plain text only,
                    // without control sequences or invisible direction changes.
                    QStringDecoder decoder(QStringDecoder::Utf8);const QString log=decoder(m_bytes);
                    if(!decoder.hasError()&&log.size()<=16384){
                        QString printable;printable.reserve(log.size());
                        for(const auto ch:log){const auto cp=ch.unicode();
                            if(cp=='\r')continue;
                            if((cp<32&&cp!='\n'&&cp!='\t')||(cp>=127&&cp<=159)||cp==0x061c||cp==0x200e||cp==0x200f
                                ||(cp>=0x202a&&cp<=0x202e)||(cp>=0x2066&&cp<=0x2069))printable.append(QChar(0xfffd));
                            else printable.append(ch);
                        }
                        m_rows.append(QVariantMap{{QStringLiteral("label"),i18n("Recent container logs")},{QStringLiteral("value"),printable}});valid=true;
                    }
                }
                if(!valid){m_rows.clear();m_message=i18n("Provider returned malformed, mismatched or oversized data.");m_bytes.clear();Q_EMIT changed();return;}
            }
            m_message=m_mode==QLatin1String("focus")?i18n("Pane focus requested. Existing clients may see the change."):
                m_mode.startsWith(QLatin1String("cloud/"))?i18n("%1 resources shown (at most 50). Review the scope and target before launching.",m_rows.size()):
                i18n("%1 reviewed entries.",m_rows.size());
        } else if(!m_aborted)m_message=i18n("Provider returned no usable result. Check installation, repository or server.");
        m_bytes.clear();Q_EMIT changed();
    });
}
bool ProjectTools::reject(const QString &message){m_message=message;Q_EMIT changed();return false;}
bool ProjectTools::start(const QString &binary,const QStringList &args,const QString &mode,const QString &cwd){
    if(busy())return false;
    m_rows.clear();m_bytes.clear();m_mode.clear();
    const auto path=QStandardPaths::findExecutable(binary);
    if(path.isEmpty())return reject(i18n("Install %1 to use this integration.",binary));
    m_mode=mode;m_bytes.clear();m_rows.clear();m_aborted=false;m_message=i18n("Requesting provider information…");
    auto env=QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"),QStringLiteral("C"));
    env.insert(QStringLiteral("GIT_OPTIONAL_LOCKS"),QStringLiteral("0"));
    env.remove(QStringLiteral("GIT_DIR"));env.remove(QStringLiteral("GIT_WORK_TREE"));env.remove(QStringLiteral("GIT_CONFIG_COUNT"));
    env.insert(QStringLiteral("GH_PROMPT_DISABLED"),QStringLiteral("1"));
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"),QStringLiteral("0"));
    env.insert(QStringLiteral("GLAB_NO_PROMPT"),QStringLiteral("1"));
    env.insert(QStringLiteral("AWS_PAGER"),QString{});
    env.insert(QStringLiteral("AWS_CLI_AUTO_PROMPT"),QStringLiteral("off"));
    env.insert(QStringLiteral("CLOUDSDK_CORE_DISABLE_PROMPTS"),QStringLiteral("1"));
    m_process.setProcessEnvironment(env);
    m_process.setWorkingDirectory(cwd);
    m_process.start(path,args,QIODevice::ReadOnly);m_timeout.start((mode.startsWith(QLatin1String("cloud"))||mode.startsWith(QLatin1String("accounts/"))||mode.startsWith(QLatin1String("details/")))?20000:mode.startsWith(QLatin1String("work/"))?15000:5000);Q_EMIT changed();return true;
}
QVariantList ProjectTools::parseWorktrees(const QByteArray &data){
    QVariantList rows;QVariantMap row;
    if(data.size()>Limit||!data.endsWith('\0'))return {};
    for(const auto &field:data.split('\0')){
        if(field.isEmpty()){
            if(row.contains(QStringLiteral("path"))){rows.append(row);if(rows.size()>128)return {};}
            row.clear();continue;
        }
        const auto line=QString::fromUtf8(field);
        if(line.startsWith(QLatin1String("worktree "))){
            const auto path=line.mid(9);
            if(!safe(path,4096)||!QFileInfo(path).isAbsolute()||!row.isEmpty())return {};
            row.insert(QStringLiteral("path"),path);
        }else if(line.startsWith(QLatin1String("branch "))&&safe(line.mid(7),512))row.insert(QStringLiteral("branch"),line.mid(7));
        else if(line==QLatin1String("detached"))row.insert(QStringLiteral("branch"),QStringLiteral("detached"));
        else if(line.startsWith(QLatin1String("locked")))row.insert(QStringLiteral("locked"),true);
        else if(line.startsWith(QLatin1String("prunable")))row.insert(QStringLiteral("prunable"),true);
    }
    return rows;
}
QVariantList ProjectTools::parseWorkItems(const QByteArray &data,const QString &provider){
    if(data.size()>Limit)return {};
    const bool gitlab=provider==QLatin1String("gitlab-issues");
    if(!gitlab&&provider!=QLatin1String("github-issues")&&provider!=QLatin1String("github-pulls"))return {};
    QJsonParseError error;
    const auto doc=QJsonDocument::fromJson(data,&error);
    if(error.error!=QJsonParseError::NoError||!doc.isArray()||doc.array().size()>50)return {};
    QVariantList rows;QSet<int> seen;
    for(const auto &entry:doc.array()){
        const auto obj=entry.toObject();
        const int number=obj.value(gitlab?QStringLiteral("iid"):QStringLiteral("number")).toInt(-1);
        const auto title=obj.value(QStringLiteral("title")).toString();
        const auto url=obj.value(gitlab?QStringLiteral("web_url"):QStringLiteral("url")).toString();
        const auto state=obj.value(QStringLiteral("state")).toString();
        if(number<1||seen.contains(number)||!safe(title,1024)||!https(url)||!safe(state,48))continue;
        seen.insert(number);rows.append(QVariantMap{{QStringLiteral("number"),number},{QStringLiteral("title"),title},
            {QStringLiteral("url"),url},{QStringLiteral("state"),state}});
    }
    return rows;
}
QVariantList ProjectTools::parsePanes(const QByteArray &data){
    QVariantList rows;
    if(data.size()>Limit)return rows;
    for(const auto &line:data.split('\n')){
        if(line.isEmpty())continue;
        const auto decoded=QString::fromUtf8(line);
        // tmux may normalize literal tab characters inside format strings.
        // Use printable separators and split only the fixed identity fields;
        // the command is display-only and may itself contain a pipe.
        auto parts=decoded.contains(QLatin1Char('|'))?decoded.split(QLatin1Char('|')):decoded.split(QLatin1Char('\t'));
        if(parts.size()>5){const auto command=parts.mid(4).join(QLatin1Char('|'));parts=parts.mid(0,4);parts.append(command);}
        if(parts.size()!=5||!token(parts[0],QStringLiteral("^\\$[0-9]{1,12}$"))||!token(parts[1],QStringLiteral("^@[0-9]{1,12}$"))
            ||!token(parts[2],QStringLiteral("^%[0-9]{1,12}$"))||!token(parts[3],QStringLiteral("^[01]$")))continue;
        if(parts[4].isEmpty())parts[4]=QStringLiteral("unknown");
        if(!safe(parts[4],256))continue;
        rows.append(QVariantMap{{QStringLiteral("session"),parts[0]},{QStringLiteral("window"),parts[1]},{QStringLiteral("pane"),parts[2]},
            {QStringLiteral("active"),parts[3]==QLatin1String("1")},{QStringLiteral("command"),parts[4]}});
        if(rows.size()>128)return {};
    }
    return rows;
}
bool ProjectTools::inspect(const QUrl &folder){
    const auto path=folder.isLocalFile()&&folder.host().isEmpty()?canonical(folder.toLocalFile()):QString{};
    return !path.isEmpty()&&start(QStringLiteral("git"),{QStringLiteral("-C"),path,QStringLiteral("worktree"),QStringLiteral("list"),QStringLiteral("--porcelain"),QStringLiteral("-z")},QStringLiteral("git"));
}
bool ProjectTools::listWorkItems(const QString &path,const QString &provider,bool confirmed){
    if(!confirmed||busy()||m_mode!=QLatin1String("git"))return false;
    bool found=false;
    for(const auto &row:m_rows)if(row.toMap().value(QStringLiteral("path")).toString()==path)found=true;
    const auto dir=canonical(path);
    if(!found||dir.isEmpty()||dir!=QDir::cleanPath(path))return reject(i18n("The reviewed worktree path changed."));
    QString binary;QStringList args;
    if(provider==QLatin1String("github-issues")||provider==QLatin1String("github-pulls")){
        binary=QStringLiteral("gh");args={provider==QLatin1String("github-issues")?QStringLiteral("issue"):QStringLiteral("pr"),
          QStringLiteral("list"),QStringLiteral("--state"),QStringLiteral("open"),QStringLiteral("--limit"),QStringLiteral("50"),
          QStringLiteral("--json"),QStringLiteral("number,title,url,state")};
    }else if(provider==QLatin1String("gitlab-issues")){
        binary=QStringLiteral("glab");args={QStringLiteral("issue"),QStringLiteral("list"),QStringLiteral("--output"),
          QStringLiteral("json"),QStringLiteral("--per-page"),QStringLiteral("50")};
    }else return false;
    m_project=dir;
    return start(binary,args,QStringLiteral("work/")+provider,dir);
}
bool ProjectTools::returnToProject(){return !busy()&&m_mode.startsWith(QLatin1String("work/"))&&inspect(QUrl::fromLocalFile(m_project));}
bool ProjectTools::openWorkItem(const QString &url,bool confirmed){
    if(!confirmed||busy()||!m_mode.startsWith(QLatin1String("work/"))||!https(url))return false;
    for(const auto &row:m_rows)if(row.toMap().value(QStringLiteral("url")).toString()==url)return QDesktopServices::openUrl(QUrl(url));
    return false;
}
bool ProjectTools::mux(){return start(QStringLiteral("tmux"),{QStringLiteral("list-panes"),QStringLiteral("-a"),QStringLiteral("-F"),
    QStringLiteral("#{session_id}|#{window_id}|#{pane_id}|#{pane_active}|#{pane_current_command}")},QStringLiteral("tmux"));}
bool ProjectTools::discoverMux(const QString &provider)
{
    if(provider==QLatin1String("tmux"))return mux();
    if(provider==QLatin1String("zellij"))return start(provider,{QStringLiteral("list-sessions"),QStringLiteral("--short"),QStringLiteral("--no-formatting")},provider);
    if(provider==QLatin1String("screen"))return start(provider,{QStringLiteral("-ls")},provider);
    return false;
}
QVariantList ProjectTools::parseMuxSessions(const QByteArray &data,const QString &provider)
{
    if(data.size()>Limit)return {};
    QVariantList rows;QSet<QString> seen;
    static const QRegularExpression screen(QStringLiteral("^\\s*([0-9]{1,12}\\.[A-Za-z0-9_.-]{1,128})\\s+.*\\(Detached\\)\\s*$"));
    for(const auto &line:data.split('\n')){
        QString id;
        if(provider==QLatin1String("zellij")){
            id=QString::fromUtf8(line).trimmed();
            if(!token(id,QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9_.-]{0,127}$")))continue;
        }else if(provider==QLatin1String("screen")){
            auto match=screen.match(QString::fromUtf8(line));
            if(!match.hasMatch())continue;
            id=match.captured(1);
        }else return {};
        if(seen.contains(id))continue;
        seen.insert(id);rows.append(QVariantMap{{QStringLiteral("session"),id},{QStringLiteral("command"),provider}});
        if(rows.size()>128)return {};
    }
    return rows;
}
bool ProjectTools::focusMux(const QString &pane,bool confirmed){
    if(!confirmed||m_mode!=QLatin1String("tmux"))return false;
    for(const auto &row:m_rows)if(row.toMap().value(QStringLiteral("pane")).toString()==pane)
        return start(QStringLiteral("tmux"),{QStringLiteral("select-pane"),QStringLiteral("-t"),pane},QStringLiteral("focus"));
    return false;
}
bool ProjectTools::attachMux(TabModel *model,const QString &session,bool confirmed){
    if(!model||!confirmed||busy())return false;
    for(const auto &row:m_rows)if(row.toMap().value(QStringLiteral("session")).toString()==session){
        if(m_mode==QLatin1String("tmux"))return model->launchReviewedProvider({QStringLiteral("tmux"),QStringLiteral("attach-session"),QStringLiteral("-t"),session},i18n("tmux %1",session));
        if(m_mode==QLatin1String("zellij"))return model->launchReviewedProvider({QStringLiteral("zellij"),QStringLiteral("attach"),session},i18n("Zellij %1",session));
        if(m_mode==QLatin1String("screen"))return model->launchReviewedProvider({QStringLiteral("screen"),QStringLiteral("-r"),session},i18n("GNU Screen %1",session));
    }
    return false;
}
bool ProjectTools::openProject(TabModel *model,const QString &path,const QString &editor,bool confirmed){
    if(!confirmed||!model||m_mode!=QLatin1String("git"))return false;
    bool found=false;
    for(const auto &row:m_rows)if(row.toMap().value(QStringLiteral("path")).toString()==path)found=true;
    const auto dir=canonical(path);
    if(!found||dir.isEmpty()||dir!=QDir::cleanPath(path))return reject(i18n("The reviewed worktree path changed."));
    if(editor==QLatin1String("shell"))return model->openLocalShell(dir);
    if(editor==QLatin1String("files"))return QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    if(!QStringList{QStringLiteral("code"),QStringLiteral("codium"),QStringLiteral("kate"),QStringLiteral("idea")}.contains(editor))return false;
    const auto binary=QStandardPaths::findExecutable(editor);
    return binary.isEmpty()?reject(i18n("The selected editor is not installed or not on PATH.")):QProcess::startDetached(binary,{dir},dir);
}
QStringList ProjectTools::cloudCommand(const QString &provider,const QString &target,const QString &group){
    if(provider==QLatin1String("aws")&&token(target,QStringLiteral("^(i|mi)-[a-f0-9]{8,32}$")))
        return {QStringLiteral("aws"),QStringLiteral("ssm"),QStringLiteral("start-session"),QStringLiteral("--target"),target};
    const auto valid=[](const QString &v){return token(v,QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,79}$"));};
    if(provider==QLatin1String("kube")){
        if(target.size()>253||!token(target,QStringLiteral("^[a-z0-9]([a-z0-9.-]*[a-z0-9])?$"))
            ||!token(group,QStringLiteral("^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$")))return {};
        for(const auto &part:target.split(QLatin1Char('.')))
            if(!token(part,QStringLiteral("^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$")))return {};
        return {QStringLiteral("kubectl"),QStringLiteral("exec"),QStringLiteral("-it"),QStringLiteral("-n"),group,target,QStringLiteral("--"),QStringLiteral("sh")};
    }
    if(!valid(target)||!valid(group))return {};
    if(provider==QLatin1String("azure"))return {QStringLiteral("az"),QStringLiteral("ssh"),QStringLiteral("vm"),QStringLiteral("--resource-group"),group,QStringLiteral("--name"),target};
    if(provider==QLatin1String("gcp"))return {QStringLiteral("gcloud"),QStringLiteral("compute"),QStringLiteral("ssh"),target,QStringLiteral("--zone"),group};
    return {};
}
QStringList ProjectTools::cloudInventoryCommand(const QString &provider,const QString &scope,const QString &group){
    const auto flags=cloudScopeFlags(provider,scope,group);
    if(flags.isEmpty())return {};
    QStringList args;
    if(provider==QLatin1String("aws"))args={QStringLiteral("aws"),QStringLiteral("ssm"),QStringLiteral("describe-instance-information"),
        QStringLiteral("--max-items"),QStringLiteral("50"),QStringLiteral("--query"),QStringLiteral("InstanceInformationList[].{target:InstanceId,status:PingStatus}"),QStringLiteral("--output"),QStringLiteral("json")};
    else if(provider==QLatin1String("azure"))args={QStringLiteral("az"),QStringLiteral("vm"),QStringLiteral("list"),
        QStringLiteral("--resource-group"),group,QStringLiteral("--query"),QStringLiteral("[0:50].{target:name,status:provisioningState}"),QStringLiteral("--output"),QStringLiteral("json"),QStringLiteral("--only-show-errors")};
    else if(provider==QLatin1String("gcp"))args={QStringLiteral("gcloud"),QStringLiteral("compute"),QStringLiteral("instances"),QStringLiteral("list"),
        QStringLiteral("--zones"),group,QStringLiteral("--limit"),QStringLiteral("50"),QStringLiteral("--format=json(name,status)"),QStringLiteral("--quiet")};
    else if(provider==QLatin1String("kube"))args={QStringLiteral("kubectl"),QStringLiteral("get"),QStringLiteral("pods"),QStringLiteral("--namespace"),group,
        QStringLiteral("--field-selector=status.phase=Running"),QStringLiteral("--request-timeout=15s"),
        QStringLiteral("--output=custom-columns=TARGET:.metadata.name,STATUS:.status.phase"),QStringLiteral("--no-headers")};
    if(args.isEmpty())return {};
    return provider==QLatin1String("azure")||provider==QLatin1String("gcp")?args+flags:QStringList{args.first()}+flags+args.mid(1);
}
QStringList ProjectTools::scopedCloudCommand(const QString &provider,const QString &scope,const QString &target,const QString &group){
    const auto flags=cloudScopeFlags(provider,scope,group);
    const auto args=cloudCommand(provider,target,group);
    if(args.isEmpty()||flags.isEmpty())return {};
    return provider==QLatin1String("azure")||provider==QLatin1String("gcp")?args+flags:QStringList{args.first()}+flags+args.mid(1);
}
QVariantList ProjectTools::parseCloudInventory(const QByteArray &data,const QString &provider,bool *valid){
    if(valid)*valid=false;
    if(data.size()>Limit||!QStringList{QStringLiteral("aws"),QStringLiteral("azure"),QStringLiteral("gcp"),QStringLiteral("kube")}.contains(provider))return {};
    QVariantList rows;QSet<QString> seen;
    auto append=[&](const QString &target,const QString &status){
        if(rows.size()>=50||seen.contains(target)||!token(status,QStringLiteral("^[A-Za-z0-9][A-Za-z0-9 _.-]{0,79}$")))return;
        if(cloudCommand(provider,target,QStringLiteral("fixture")).isEmpty())return;
        seen.insert(target);rows.append(QVariantMap{{QStringLiteral("target"),target},{QStringLiteral("status"),status}});
    };
    if(provider==QLatin1String("kube")){
        for(const auto &line:data.split('\n')){
            if(line.trimmed().isEmpty())continue;
            const auto fields=QString::fromUtf8(line).simplified().split(QLatin1Char(' '));
            if(fields.size()!=2||fields[1]!=QLatin1String("Running"))return {};
            append(fields[0],fields[1]);
        }
    }else{
        QJsonParseError error;const auto doc=QJsonDocument::fromJson(data,&error);
        if(error.error!=QJsonParseError::NoError||!doc.isArray())return {};
        for(const auto &entry:doc.array()){
            if(!entry.isObject())return {};
            const auto obj=entry.toObject();
            const auto key=provider==QLatin1String("gcp")?QStringLiteral("name"):QStringLiteral("target");
            if(!obj.value(key).isString()||!obj.value(QStringLiteral("status")).isString())return {};
            append(obj.value(key).toString(),obj.value(QStringLiteral("status")).toString());
        }
    }
    if (valid) {
        *valid = true;
    }
    return rows;
}
QStringList ProjectTools::cloudAccountsCommand(const QString &provider){
    if(provider==QLatin1String("aws"))return {QStringLiteral("aws"),QStringLiteral("configure"),QStringLiteral("list-profiles")};
    if(provider==QLatin1String("azure"))return {QStringLiteral("az"),QStringLiteral("account"),QStringLiteral("list"),
        QStringLiteral("--query"),QStringLiteral("[0:50].{id:id,name:name}"),QStringLiteral("--output"),QStringLiteral("json"),QStringLiteral("--only-show-errors")};
    if(provider==QLatin1String("gcp"))return {QStringLiteral("gcloud"),QStringLiteral("projects"),QStringLiteral("list"),QStringLiteral("--limit"),QStringLiteral("50"),
        QStringLiteral("--format=json(projectId,name)"),QStringLiteral("--quiet")};
    if(provider==QLatin1String("kube"))return {QStringLiteral("kubectl"),QStringLiteral("config"),QStringLiteral("get-contexts"),QStringLiteral("-o"),QStringLiteral("name")};
    return {};
}
QVariantList ProjectTools::parseCloudAccounts(const QByteArray &data,const QString &provider,bool *valid){
    if(valid)*valid=false;
    if(data.size()>Limit||cloudAccountsCommand(provider).isEmpty())return {};
    QStringDecoder decoder(QStringDecoder::Utf8);const QString decoded=decoder(data);if(decoder.hasError())return {};
    QVariantList results;QSet<QString> seen;
    const auto group=provider==QLatin1String("aws")?QStringLiteral("ca-central-1"):provider==QLatin1String("gcp")?QStringLiteral("northamerica-northeast1-a"):QStringLiteral("fixture");
    auto append=[&](const QString &id,const QString &name){
        if(results.size()>=50||seen.contains(id)||cloudScopeFlags(provider,id,group).isEmpty()||!safe(name,256))return;
        seen.insert(id);results.append(QVariantMap{{QStringLiteral("id"),id},{QStringLiteral("name"),name}});
    };
    if(provider==QLatin1String("aws")||provider==QLatin1String("kube")){
        for(const auto &line:decoded.split(QLatin1Char('\n'))){const auto id=line.trimmed();append(id,id);}
    }else{
        QJsonParseError error;const auto doc=QJsonDocument::fromJson(data,&error);
        if(error.error!=QJsonParseError::NoError||!doc.isArray())return {};
        for(const auto &item:doc.array()){
            const auto obj=item.toObject();const auto key=provider==QLatin1String("gcp")?QStringLiteral("projectId"):QStringLiteral("id");
            if(!obj.value(key).isString()||!obj.value(QStringLiteral("name")).isString())return {};
            append(obj.value(key).toString(),obj.value(QStringLiteral("name")).toString());
        }
    }
    if (valid) {
        *valid = true;
    }
    return results;
}
QStringList ProjectTools::cloudDetailCommand(const QString &provider,const QString &scope,const QString &target,const QString &group){
    if(scopedCloudCommand(provider,scope,target,group).isEmpty())return {};
    const auto flags=cloudScopeFlags(provider,scope,group);
    QStringList args;
    if(provider==QLatin1String("aws"))args={QStringLiteral("aws"),QStringLiteral("ssm"),QStringLiteral("describe-instance-information"),
        QStringLiteral("--filters"),QStringLiteral("Key=InstanceIds,Values=")+target,QStringLiteral("--query"),
        QStringLiteral("InstanceInformationList[0].{target:InstanceId,status:PingStatus,platform:PlatformName,version:PlatformVersion,agent:AgentVersion,lastPing:LastPingDateTime}"),QStringLiteral("--output"),QStringLiteral("json")};
    else if(provider==QLatin1String("azure"))args={QStringLiteral("az"),QStringLiteral("vm"),QStringLiteral("show"),
        QStringLiteral("--resource-group"),group,QStringLiteral("--name"),target,QStringLiteral("--query"),
        QStringLiteral("{target:name,status:provisioningState,location:location,size:hardwareProfile.vmSize,os:storageProfile.osDisk.osType}"),
        QStringLiteral("--output"),QStringLiteral("json"),QStringLiteral("--only-show-errors")};
    else if(provider==QLatin1String("gcp"))args={QStringLiteral("gcloud"),QStringLiteral("compute"),QStringLiteral("instances"),QStringLiteral("describe"),target,QStringLiteral("--zone"),group,
        QStringLiteral("--format=json(name,status,zone,machineType,creationTimestamp)"),QStringLiteral("--quiet")};
    else if(provider==QLatin1String("kube"))args={QStringLiteral("kubectl"),QStringLiteral("get"),QStringLiteral("pod"),target,
        QStringLiteral("--namespace"),group,QStringLiteral("--request-timeout=15s"),
        QStringLiteral("--output=jsonpath={.metadata.name}{\"\\n\"}{.status.phase}{\"\\n\"}{.metadata.creationTimestamp}{\"\\n\"}{range .spec.containers[*]}{.name}{\"\\n\"}{end}")};
    if(args.isEmpty())return {};
    return provider==QLatin1String("azure")||provider==QLatin1String("gcp")?args+flags:QStringList{args.first()}+flags+args.mid(1);
}
QVariantList ProjectTools::parseCloudDetail(const QByteArray &data,const QString &provider,const QString &target,bool *valid){
    if(valid)*valid=false;
    if(data.isEmpty()||data.size()>Limit||cloudCommand(provider,target,QStringLiteral("fixture")).isEmpty())return {};
    QStringDecoder decoder(QStringDecoder::Utf8);const QString decoded=decoder(data);if(decoder.hasError())return {};
    QVariantList rows;
    auto append=[&](const QString &label,const QString &value,bool container=false){
        if(!safe(value,1024))return false;
        rows.append(QVariantMap{{QStringLiteral("label"),label},{QStringLiteral("value"),value},{QStringLiteral("container"),container}});return true;
    };
    if(provider==QLatin1String("kube")){
        auto lines=decoded.split(QLatin1Char('\n'));if(!lines.isEmpty()&&lines.last().isEmpty())lines.removeLast();
        if(lines.size()<4||lines.size()>35||lines.first()!=target||!append(i18n("Pod"),target)||!append(i18n("Phase"),lines[1])||!append(i18n("Created"),lines[2]))return {};
        QSet<QString> names;
        for(const auto &name:lines.mid(3)){
            if(names.contains(name)||!token(name,QStringLiteral("^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$"))||!append(i18n("Container"),name,true))return {};
            names.insert(name);
        }
    }else{
        QJsonParseError error;const auto doc=QJsonDocument::fromJson(data,&error);
        if(error.error!=QJsonParseError::NoError||!doc.isObject())return {};
        const auto object=doc.object();
        const auto key=provider==QLatin1String("gcp")?QStringLiteral("name"):QStringLiteral("target");
        if(object.value(key).toString()!=target||!append(i18n("Resource"),target)||!append(i18n("Status"),object.value(QStringLiteral("status")).toString()))return {};
        const QList<QPair<QString,QString>> fields=provider==QLatin1String("aws")?QList<QPair<QString,QString>>{
            {QStringLiteral("platform"),i18n("Platform")},{QStringLiteral("version"),i18n("Platform version")},{QStringLiteral("agent"),i18n("Agent version")},{QStringLiteral("lastPing"),i18n("Last ping")}}
            :provider==QLatin1String("azure")?QList<QPair<QString,QString>>{
            {QStringLiteral("location"),i18n("Location")},{QStringLiteral("size"),i18n("VM size")},{QStringLiteral("os"),i18n("Operating system")}}
            :QList<QPair<QString,QString>>{{QStringLiteral("zone"),i18n("Zone")},{QStringLiteral("machineType"),i18n("Machine type")},{QStringLiteral("creationTimestamp"),i18n("Created")}};
        for(const auto &field:fields){
            const auto value=object.value(field.first);
            if(value.isNull()||value.isUndefined())continue;
            if(!value.isString()||!append(field.second,value.toString()))return {};
        }
    }
    if (valid) {
        *valid = true;
    }
    return rows;
}
QStringList ProjectTools::kubeContainerCommand(const QString &scope,const QString &target,const QString &group,const QString &container,bool logs){
    if(scopedCloudCommand(QStringLiteral("kube"),scope,target,group).isEmpty()||!token(container,QStringLiteral("^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$")))return {};
    QStringList args{QStringLiteral("kubectl"),QStringLiteral("--context"),scope,QStringLiteral("--namespace"),group};
    if(logs)return args+QStringList{QStringLiteral("logs"),target,QStringLiteral("--container"),container,QStringLiteral("--tail=100"),
        QStringLiteral("--limit-bytes=16384"),QStringLiteral("--timestamps"),QStringLiteral("--request-timeout=15s")};
    return args+QStringList{QStringLiteral("exec"),QStringLiteral("-it"),target,QStringLiteral("--container"),container,QStringLiteral("--"),QStringLiteral("sh")};
}
bool ProjectTools::listCloudAccounts(const QString &provider,bool confirmed){
    if(!confirmed||busy())return false;
    const auto args=cloudAccountsCommand(provider);return !args.isEmpty()&&start(args.first(),args.mid(1),QStringLiteral("accounts/")+provider);
}
bool ProjectTools::inspectCloud(const QString &provider,const QString &scope,const QString &target,const QString &group,bool confirmed){
    if(!confirmed||busy())return false;
    const auto args=cloudDetailCommand(provider,scope,target,group);if(args.isEmpty())return false;
    m_cloudTarget=target;return start(args.first(),args.mid(1),QStringLiteral("details/")+provider);
}
bool ProjectTools::readKubeLogs(const QString &scope,const QString &target,const QString &group,const QString &container,bool confirmed){
    if(!confirmed||busy())return false;
    const auto args=kubeContainerCommand(scope,target,group,container,true);
    return !args.isEmpty()&&start(args.first(),args.mid(1),QStringLiteral("cloud-logs"));
}
bool ProjectTools::openKubeContainer(TabModel *model,const QString &scope,const QString &target,const QString &group,const QString &container,bool confirmed){
    if(!confirmed||!model||busy())return false;
    const auto args=kubeContainerCommand(scope,target,group,container,false);
    return !args.isEmpty()&&model->launchReviewedProvider(args,i18n("Container: %1 / %2",target,container));
}
bool ProjectTools::listCloud(const QString &provider,const QString &scope,const QString &group,bool confirmed){
    if(!confirmed||busy())return false;
    const auto args=cloudInventoryCommand(provider,scope,group);
    if(args.isEmpty())return reject(i18n("Enter a valid explicit provider account or context and region, group, zone or namespace."));
    return start(args.first(),args.mid(1),QStringLiteral("cloud/")+provider);
}
bool ProjectTools::openScopedCloud(TabModel *model,const QString &provider,const QString &scope,const QString &target,const QString &group,bool confirmed){
    if(!model||!confirmed||busy())return false;
    const auto args=scopedCloudCommand(provider,scope,target,group);
    return !args.isEmpty()&&model->launchReviewedProvider(args,i18n("Cloud console: %1",target));
}
bool ProjectTools::openCloud(TabModel *model,const QString &provider,const QString &target,const QString &group,bool confirmed){
    if(!confirmed||!model)return false;
    const auto args=cloudCommand(provider,target,group);
    return !args.isEmpty()&&model->launchReviewedProvider(args,i18n("Cloud console: %1",target));
}
bool ProjectTools::embeddedWebAvailable() const{
#ifdef KWI_EMBEDDED_CLOUD_WEB
    return true;
#else
    return false;
#endif
}
QUrl ProjectTools::cloudWebUrl(const QString &provider) const{
    const QHash<QString,QUrl> urls{{QStringLiteral("aws"),QUrl(QStringLiteral("https://console.aws.amazon.com/cloudshell/home"))},
        {QStringLiteral("azure"),QUrl(QStringLiteral("https://shell.azure.com/"))},{QStringLiteral("gcp"),QUrl(QStringLiteral("https://shell.cloud.google.com/"))}};
    return urls.value(provider);
}
bool ProjectTools::cloudWebNavigationAllowed(const QString &provider,const QUrl &url,bool mainFrame) const{
    if(cloudWebUrl(provider).isEmpty()||!url.isValid())return false;
    if(!mainFrame&&url==QUrl(QStringLiteral("about:blank")))return true;
    if(url.scheme()!=QLatin1String("https")||!url.userInfo().isEmpty()||url.port(443)!=443||url.host().isEmpty())return false;
    const auto host=url.host().toLower();
    auto suffix=[&](const QString &domain){const QString nested=QStringLiteral(".")+domain;return host==domain||host.endsWith(nested);};
    if(provider==QLatin1String("aws"))return suffix(QStringLiteral("console.aws.amazon.com"))||suffix(QStringLiteral("signin.aws.amazon.com"));
    if(provider==QLatin1String("azure"))return suffix(QStringLiteral("shell.azure.com"))||host==QLatin1String("portal.azure.com")
        ||host==QLatin1String("login.microsoftonline.com")||host==QLatin1String("login.live.com");
    if(provider==QLatin1String("gcp"))return host==QLatin1String("shell.cloud.google.com")||host==QLatin1String("console.cloud.google.com")||host==QLatin1String("accounts.google.com");
    return false;
}
QString ProjectTools::cloudWebOrigin(const QString &provider,const QUrl &url) const{
    if(!cloudWebNavigationAllowed(provider,url,true))return {};
    return QStringLiteral("https://")+url.host();
}
bool ProjectTools::openCloudWeb(const QString &provider,bool confirmed){
    const auto url=cloudWebUrl(provider);
    return confirmed&&!url.isEmpty()&&QDesktopServices::openUrl(url);
}
QVariantList ProjectTools::parseExtension(const QByteArray &data){
    if(data.isEmpty()||data.size()>Limit)return {};
    const auto doc=QJsonDocument::fromJson(data).object();
    const auto id=doc.value(QStringLiteral("id")).toString(), name=doc.value(QStringLiteral("name")).toString();
    const auto actions=doc.value(QStringLiteral("actions")).toArray();
    if(doc.value(QStringLiteral("version")).toInt()!=1||!token(id,QStringLiteral("^[a-z0-9][a-z0-9.-]{0,63}$"))
        ||!safe(name,80)||actions.isEmpty()||actions.size()>24)return {};
    QVariantList result;QStringList seen;
    for(const auto &entry:actions){
        const auto row=entry.toObject();const auto action=row.value(QStringLiteral("id")).toString(),label=row.value(QStringLiteral("label")).toString(),
            type=row.value(QStringLiteral("type")).toString(),value=row.value(QStringLiteral("value")).toString();
        if(!token(action,QStringLiteral("^[a-z0-9][a-z0-9.-]{0,63}$"))||seen.contains(action)||!safe(label,120)
            ||(type==QLatin1String("draft")?!safe(value,2048):type==QLatin1String("https")?!https(value):true))return {};
        seen.append(action);result.append(QVariantMap{{QStringLiteral("extension"),id},{QStringLiteral("name"),name},{QStringLiteral("id"),action},
            {QStringLiteral("label"),label},{QStringLiteral("type"),type},{QStringLiteral("value"),value},{QStringLiteral("revision"),revision(data)}});
    }
    return result;
}
QVariantList ProjectTools::extensions() const{
    QSettings settings;settings.beginGroup(Store);QVariantList out;int count=0;
    for(const auto &key:settings.childKeys()){
        if(++count>64)break;
        const auto rows=parseExtension(settings.value(key).toByteArray());
        if(!rows.isEmpty()&&rows.first().toMap().value(QStringLiteral("extension")).toString()==key)out.append(rows);
    }
    return out;
}
QVariantList ProjectTools::reviewExtension(const QUrl &url){
    m_review.clear();const QFileInfo info(url.toLocalFile());
    if(!url.isLocalFile()||!url.host().isEmpty()||!info.isFile()||info.isSymLink()||info.size()>Limit)return {};
    QFile file(info.absoluteFilePath());if(!file.open(QIODevice::ReadOnly))return {};
    const auto data=file.read(Limit+1);const auto rows=parseExtension(data);
    if (!rows.isEmpty()) {
        m_review = data;
    }
    return rows;
}
bool ProjectTools::installExtension(const QString &rev,bool confirmed){
    const auto rows=parseExtension(m_review);
    if(!confirmed||rows.isEmpty()||revision(m_review)!=rev)return false;
    QSettings settings;settings.beginGroup(Store);
    const auto id=rows.first().toMap().value(QStringLiteral("extension")).toString();
    if(settings.childKeys().size()>=64&&!settings.contains(id))return false;
    settings.setValue(id,m_review);settings.sync();m_review.clear();Q_EMIT changed();return settings.status()==QSettings::NoError;
}
bool ProjectTools::removeExtension(const QString &id,bool confirmed){
    if(!confirmed||!token(id,QStringLiteral("^[a-z0-9][a-z0-9.-]{0,63}$")))return false;
    QSettings settings;settings.beginGroup(Store);settings.remove(id);settings.sync();Q_EMIT changed();return settings.status()==QSettings::NoError;
}
bool ProjectTools::invokeExtension(TabModel *model,const QString &ext,const QString &action,const QString &rev,bool confirmed){
    if(!confirmed||!model)return false;
    for(const auto &entry:extensions()){
        const auto row=entry.toMap();
        if(row.value(QStringLiteral("extension")).toString()!=ext||row.value(QStringLiteral("id")).toString()!=action||row.value(QStringLiteral("revision")).toString()!=rev)continue;
        const auto value=row.value(QStringLiteral("value")).toString();
        if(row.value(QStringLiteral("type")).toString()==QLatin1String("https"))return QDesktopServices::openUrl(QUrl(value));
        // Explicitly copy the reviewed single-line draft rather than executing or injecting terminal input.
        return model->copyDraft(value);
    }
    return false;
}
void ProjectTools::cancel(){if(busy()){m_aborted=true;m_process.kill();}m_review.clear();}
void ProjectTools::clearResults(){cancel();m_rows.clear();m_bytes.clear();m_message.clear();m_mode.clear();m_cloudTarget.clear();Q_EMIT changed();}
}
