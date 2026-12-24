// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "RunbookRunner.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "WorkflowStore.h"
#include "settings/TerminalPresets.h"
#include <KLocalizedString>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <optional>
#include <algorithm>
#include <climits>

namespace Kwi {
namespace {
constexpr int MaxSteps=16,MaxJournal=64*1024;
QString digest(const QByteArray &bytes){return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());}
QString journalPath(const QString &name)
{
    if(!WorkflowStore::validName(name))return {};
    const auto root=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if(root.isEmpty())return {};
    const auto folder=QDir(root).filePath(QStringLiteral("runbook-progress"));
    if(QFileInfo(folder).isSymLink())return {};
    return QDir(folder).filePath(digest(name.toUtf8())+QStringLiteral(".json"));
}
bool validHash(const QString &s)
{
    return s.size()==64&&std::all_of(s.cbegin(),s.cend(),[](QChar c){return (c>=u'0'&&c<=u'9')||(c>=u'a'&&c<=u'f');});
}
bool isTerminalState(const QString &state){return state==QStringLiteral("done")||state==QStringLiteral("skipped");}
bool validState(const QJsonObject &s)
{
    const auto state=s.value(QStringLiteral("state")).toString();
    const auto attempts=s.value(QStringLiteral("attempts")).toInt(-1);
    const auto exit=s.value(QStringLiteral("exitCode")).toInt(-2);
    return s.size()==3 && attempts>=0 && attempts<=1000 && exit>=-1 && exit<=INT_MAX
        && (state==QStringLiteral("pending")||state==QStringLiteral("running")||state==QStringLiteral("awaiting")||
            state==QStringLiteral("done")||state==QStringLiteral("failed")||state==QStringLiteral("uncertain")||state==QStringLiteral("skipped"));
}
struct Journal{QJsonObject object;QByteArray bytes;};
std::optional<QByteArray> journalBytes(const QString &path)
{
    const QFileInfo info(path);
    QFile file(path);
    if(path.isEmpty()||info.isSymLink()||!info.isFile()||info.size()>MaxJournal||!file.open(QIODevice::ReadOnly))return {};
    const auto bytes=file.read(MaxJournal+1);
    if(bytes.size()>MaxJournal||file.error()!=QFileDevice::NoError)return {};
    return bytes;
}
std::optional<Journal> readJournal(const QString &path,const QString &name)
{
    const auto raw=journalBytes(path);
    if(!raw)return {};
    const auto &bytes=*raw;
    const auto object=QJsonDocument::fromJson(bytes).object();
    const auto states=object.value(QStringLiteral("states")).toArray();
    const auto directory=object.value(QStringLiteral("directory")).toString();
    const auto shell=object.value(QStringLiteral("shell")).toString();
    const auto runId=object.value(QStringLiteral("runId")).toString();
    const auto version=object.value(QStringLiteral("version")).toInt();
    if((version!=1&&version!=2)||object.size()!=(version==2?10:9)||object.value(QStringLiteral("format")).toString()!=QStringLiteral("kwing-runbook-progress")||
        object.value(QStringLiteral("name")).toString()!=name||
        !validHash(object.value(QStringLiteral("revision")).toString())||QUuid(runId).isNull()||
        shell.isEmpty()||!QDir::isAbsolutePath(shell)||!WorkflowStore::validText(shell)||
        directory.isEmpty()||!QDir::isAbsolutePath(directory)||!WorkflowStore::validText(directory)||
        !object.value(QStringLiteral("updated")).isString()||states.isEmpty()||states.size()>MaxSteps)return {};
    const auto validProgress=[](const QJsonArray &progress){
    if(progress.isEmpty()||progress.size()>MaxSteps)return false;
    bool unresolved=false;
    for(const auto &entry:progress) {
        const auto state=entry.toObject();
        if(!validState(state))return false;
        const auto label=state.value(QStringLiteral("state")).toString();
        if(unresolved && label!=QStringLiteral("pending"))return false; // no completed side effect after an unresolved step
        unresolved|=!isTerminalState(label);
    }
    return true;
    };
    if(!validProgress(states))return {};
    if(version==2){
        const auto forward=object.value(QStringLiteral("forwardStates")).toArray();
        if(!validProgress(forward))return {};
        for(const auto &entry:forward){
            const auto state=entry.toObject().value(QStringLiteral("state")).toString();
            if(!isTerminalState(state)&&state!=QStringLiteral("pending"))return {};
        }
    }
    return Journal{object,bytes};
}
QVariantMap recipe(const QString &name,const QString &revision)
{
    for(const auto &entry:WorkflowStore::macroRecipes()){
        const auto row=entry.toMap();
        if(row.value(QStringLiteral("name")).toString()==name&&row.value(QStringLiteral("revision")).toString()==revision)return row;
    }
    return {};
}
QString shellProgram()
{
#ifdef Q_OS_WIN
    auto path=QStandardPaths::findExecutable(QStringLiteral("powershell.exe"));
    if(path.isEmpty())path=QStandardPaths::findExecutable(QStringLiteral("pwsh.exe"));
#else
    auto path=QStandardPaths::findExecutable(QStringLiteral("sh"));
#endif
    return QFileInfo(path).canonicalFilePath();
}
QString canonicalDirectory(const QString &directory)
{
    const QFileInfo info(directory);
    return info.isAbsolute()&&info.isDir()&&WorkflowStore::validText(directory)?info.canonicalFilePath():QString{};
}
// Only real successful command exits qualify, never manually resolved or
// uncertain operations. The exact saved revision provides the compensation.
QVariantList compensationSteps(const QVariantList &steps,const QJsonArray &states)
{
    if(steps.size()!=states.size())return {};
    QVariantList out;
    for(int i=int(steps.size())-1;i>=0;--i){
        const auto row=steps[i].toMap();
        const auto state=states[i].toObject();
        const auto label=state.value(QStringLiteral("state")).toString();
        if(!isTerminalState(label)&&label!=QStringLiteral("pending"))return {};
        const auto undo=row.value(QStringLiteral("rollback")).toString();
        if(row.value(QStringLiteral("kind")).toString()!=QStringLiteral("command")||undo.isEmpty()||
            label!=QStringLiteral("done")||state.value(QStringLiteral("exitCode")).toInt(-1)!=0)continue;
        QVariantMap compensation{{QStringLiteral("label"),row.value(QStringLiteral("label"))},
            {QStringLiteral("kind"),QStringLiteral("command")},{QStringLiteral("text"),undo}};
        if(row.contains(QStringLiteral("rollbackTimeoutSeconds")))
            compensation.insert(QStringLiteral("timeoutSeconds"),row.value(QStringLiteral("rollbackTimeoutSeconds")));
        out.append(compensation);
    }
    return out;
}
QJsonObject pending(){return {{QStringLiteral("state"),QStringLiteral("pending")},{QStringLiteral("attempts"),0},{QStringLiteral("exitCode"),-1}};}
}
RunbookRunner::RunbookRunner(QObject *parent):QObject(parent)
{
    m_delay.setSingleShot(true);
    connect(&m_delay,&QTimer::timeout,this,[this]{finish(QStringLiteral("done"));});
    m_timeout.setSingleShot(true);
    connect(&m_timeout,&QTimer::timeout,this,[this]{
        // Timeout is part of the reviewed command, not an instruction to
        // another pane. It cannot establish whether side effects happened.
        if(!running()||!m_process)return;
        m_timedOut=true;m_stopping=true;pauseSequence();
        m_status=i18n("Reviewed command timeout reached. Stopping its owned terminal; inspect any effects.");
        Q_EMIT changed();
        if(m_process)m_process->close();
    });
}
RunbookRunner::~RunbookRunner()
{
    // An owned terminal may still be working. Do not mark it successful or
    // replay/kill it implicitly when UI/window ownership disappears.
    disconnectProcess();
}
TabModel *RunbookRunner::model() const{return m_model;}
void RunbookRunner::setModel(TabModel *model)
{
    if(m_model==model||opened()||running())return;
    if(m_model)disconnect(m_model.data(),nullptr,this,nullptr);
    m_model=model;
    if(m_model)connect(m_model.data(),&TabModel::currentSessionChanged,this,&RunbookRunner::contextChanged);
    contextChanged();
}
bool RunbookRunner::eligible() const
{
    const auto *session=m_model?m_model->currentSession():nullptr;
    return session&&!session->privatePane()&&!session->alternateScreen();
}
void RunbookRunner::contextChanged()
{
    disconnect(m_privateConnection);disconnect(m_alternateConnection);
    m_context=m_model?m_model->currentSession():nullptr;
    if(m_context){
        m_privateConnection=connect(m_context.data(),&TerminalSession::privatePaneChanged,this,&RunbookRunner::contextChanged);
        m_alternateConnection=connect(m_context.data(),&TerminalSession::alternateScreenChanged,this,&RunbookRunner::contextChanged);
    }
    if(m_sequence&&!m_launching&&(!eligible()||m_model->currentPaneId()!=m_sequencePane)){
        m_sequence=false;m_status=i18n("Sequence paused because the active pane or privacy context changed.");
    }
    Q_EMIT changed();
}
bool RunbookRunner::reject(const QString &message){m_status=message;Q_EMIT changed();return false;}
QString RunbookRunner::shell() const{return eligible()?(opened()?m_shell:shellProgram()):QString{};}
QString RunbookRunner::paneId() const{return eligible()?m_lastPane:QString{};}
int RunbookRunner::nextIndex() const
{
    if(!eligible()||!opened())return -1;
    for(int i=0;i<m_states.size();++i)if(!isTerminalState(m_states[i].toObject().value(QStringLiteral("state")).toString()))return i;
    return -1;
}
QStringList RunbookRunner::blockedBy(int index) const
{
    QStringList blocked;
    if(index<0||index>=m_steps.size())return blocked;
    const auto required=m_steps[index].toMap().value(QStringLiteral("requires")).toList();
    for(const auto &dependency:required){
        for(int i=0;i<index;++i){
            const auto step=m_steps[i].toMap();
            if(step.value(QStringLiteral("id")).toString()==dependency.toString()&&
                m_states[i].toObject().value(QStringLiteral("state")).toString()!=QStringLiteral("done"))
                blocked.append(step.value(QStringLiteral("label")).toString());
        }
    }
    return blocked;
}
QVariantList RunbookRunner::rollbackPreview() const
{
    if(!eligible()||!opened()||running()||!m_healthy||rollingBack()||!freshRecipe())return {};
    return compensationSteps(m_steps,m_states);
}
QVariantList RunbookRunner::steps() const
{
    if(!eligible()||!opened())return {};
    QVariantList out;
    for(int i=0;i<m_steps.size();++i){
        auto row=m_steps[i].toMap();
        const auto state=m_states[i].toObject().toVariantMap();
        for(auto it=state.cbegin();it!=state.cend();++it)row.insert(it.key(),it.value());
        QStringList dependencies;
        const auto required=row.value(QStringLiteral("requires")).toList();
        for(const auto &dependency:required)for(int j=0;j<i;++j){
            const auto prior=m_steps[j].toMap();
            if(prior.value(QStringLiteral("id")).toString()==dependency.toString())
                dependencies.append(prior.value(QStringLiteral("label")).toString());
        }
        const auto blocked=blockedBy(i);
        row.insert(QStringLiteral("dependencies"),dependencies);
        row.insert(QStringLiteral("blockedBy"),blocked);
        if(i==nextIndex()&&!blocked.isEmpty()&&row.value(QStringLiteral("state")).toString()==QStringLiteral("pending"))
            row.insert(QStringLiteral("state"),QStringLiteral("blocked"));
        out.append(row);
    }
    return out;
}
QUrl RunbookRunner::directoryUrl(const QString &directory) const
{
    const auto local=eligible()?canonicalDirectory(directory):QString{};
    return local.isEmpty()?QUrl{}:QUrl::fromLocalFile(local);
}
QString RunbookRunner::directoryFromUrl(const QUrl &url) const
{
    return eligible()&&url.isLocalFile()?canonicalDirectory(url.toLocalFile()):QString{};
}
QVariantMap RunbookRunner::checkpoint(const QString &name) const
{
    if(!eligible())return {};
    const auto path=journalPath(name);
    if(path.isEmpty())return {};
    const QFileInfo info(path);
    if(!info.exists()&&!info.isSymLink())return {{QStringLiteral("exists"),false}};
    const auto record=readJournal(path,name);
    if(!record){
        QVariantMap result{{QStringLiteral("exists"),true},{QStringLiteral("valid"),false}};
        if(const auto raw=journalBytes(path))result.insert(QStringLiteral("token"),digest(*raw));
        return result;
    }
    auto result=record->object.toVariantMap();
    result.insert(QStringLiteral("exists"),true);result.insert(QStringLiteral("valid"),true);
    result.insert(QStringLiteral("token"),digest(record->bytes));
    return result;
}
bool RunbookRunner::open(const QString &name,const QString &revision,const QString &directory,bool confirmed)
{
    if(!confirmed||!eligible()||opened())return false;
    const auto reviewed=recipe(name,revision);
    const auto dir=canonicalDirectory(directory),file=journalPath(name),program=shellProgram();
    if(reviewed.isEmpty()||dir.isEmpty()||file.isEmpty()||program.isEmpty())
        return reject(i18n("Review the saved recipe, an existing local directory and the available local shell."));
    if(!QDir().mkpath(QFileInfo(file).absolutePath())||QFileInfo(QFileInfo(file).absolutePath()).isSymLink())
        return reject(i18n("Cannot create the private runbook journal directory."));
    auto lock=std::make_unique<QLockFile>(file+QStringLiteral(".lock"));
    lock->setStaleLockTime(0); // long-lived checkpoint, never expire an active owner by age
    if(!lock->tryLock(0))return reject(i18n("This runbook is already open in another window or process."));
    auto all=WorkflowStore::orderedMacroSteps(reviewed.value(QStringLiteral("steps")).toList());
    if(all.isEmpty())return reject(i18n("Invalid runbook dependency graph."));
    QJsonArray states,forwardStates;
    QString id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool recovered=false;
    if(QFileInfo::exists(file)||QFileInfo(file).isSymLink()){
        const auto previous=readJournal(file,name);
        if(!previous||previous->object.value(QStringLiteral("revision")).toString()!=revision||
           previous->object.value(QStringLiteral("directory")).toString()!=dir||
           previous->object.value(QStringLiteral("shell")).toString()!=program)
            return reject(i18n("Existing checkpoint is invalid or belongs to a different recipe revision, directory or shell. Review it before discarding."));
        states=previous->object.value(QStringLiteral("states")).toArray();
        if(previous->object.value(QStringLiteral("version")).toInt()==2){
            forwardStates=previous->object.value(QStringLiteral("forwardStates")).toArray();
            all=compensationSteps(all,forwardStates);
        }
        if(all.isEmpty()||states.size()!=all.size())return reject(i18n("Checkpoint step count or rollback plan does not match the reviewed recipe."));
        id=previous->object.value(QStringLiteral("runId")).toString();
        for(int i=0;i<states.size();++i){
            auto state=states[i].toObject();
            const auto value=state.value(QStringLiteral("state")).toString();
            if(value==QStringLiteral("running")||value==QStringLiteral("awaiting")){
                state.insert(QStringLiteral("state"),QStringLiteral("uncertain"));states[i]=state;recovered=true;
            }
        }
    }else for(int i=0;i<all.size();++i)states.append(pending());
    m_lock=std::move(lock);m_steps=all;m_states=states;m_forwardStates=forwardStates;m_file=file;m_name=name;m_revision=revision;m_directory=dir;m_shell=program;m_runId=id;
    m_healthy=true;m_sequence=false;m_lastPane.clear();
    if(!save()){release();return false;}
    m_status=recovered?i18n("Recovered an interrupted step. Inspect its effects before retrying, marking complete or skipping.")
        :i18n("Runbook ready. No pending step was automatically performed.");
    Q_EMIT changed();return true;
}
bool RunbookRunner::release()
{
    if(running())return reject(i18n("A step is running. Stop or let it finish before opening another runbook."));
    pauseSequence();
    m_lock.reset();m_steps.clear();m_states=QJsonArray{};m_forwardStates=QJsonArray{};m_file.clear();m_name.clear();m_revision.clear();m_directory.clear();m_shell.clear();m_runId.clear();m_lastPane.clear();m_healthy=false;
    Q_EMIT changed();return true;
}
bool RunbookRunner::discard(const QString &name,const QString &token,bool confirmed)
{
    if(!confirmed||!eligible()||opened()||token.isEmpty())return false;
    const auto file=journalPath(name);
    if(file.isEmpty()||QFileInfo(file).isSymLink())return false;
    QLockFile lock(file+QStringLiteral(".lock"));
    lock.setStaleLockTime(0);
    if(!lock.tryLock(0))return false;
    const auto raw=journalBytes(file);
    if(!raw||digest(*raw)!=token)return reject(i18n("Checkpoint changed or could not be read. Review it again."));
    if(!readJournal(file,name)){
        // Keep unreadable evidence instead of deleting it or permitting a
        // stale review to overwrite the source. No symlinks or large files.
        const auto archive=file+QStringLiteral(".unreadable-")+QUuid::createUuid().toString(QUuid::WithoutBraces);
        if(!QFile::rename(file,archive))return reject(i18n("Unreadable checkpoint could not be archived."));
        m_status=i18n("Unreadable checkpoint archived locally. Inspect its effects before starting another run.");
    }else{
        if(!QFile::remove(file))return reject(i18n("Checkpoint could not be discarded."));
        m_status=i18n("Checkpoint discarded. No terminal work was undone.");
    }
    Q_EMIT changed();return true;
}
bool RunbookRunner::freshRecipe() const{return !recipe(m_name,m_revision).isEmpty();}
bool RunbookRunner::save()
{
    if(!m_lock||!m_healthy)return false;
    QJsonObject record{
        {QStringLiteral("format"),QStringLiteral("kwing-runbook-progress")},{QStringLiteral("version"),rollingBack()?2:1},
        {QStringLiteral("name"),m_name},{QStringLiteral("revision"),m_revision},{QStringLiteral("directory"),m_directory},
        {QStringLiteral("shell"),m_shell},{QStringLiteral("runId"),m_runId},{QStringLiteral("updated"),QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {QStringLiteral("states"),m_states}};
    if(rollingBack())record.insert(QStringLiteral("forwardStates"),m_forwardStates);
    const auto bytes=QJsonDocument(record).toJson(QJsonDocument::Compact);
    QSaveFile file(m_file);file.setDirectWriteFallback(false);
    if(bytes.size()>MaxJournal||QFileInfo(m_file).isSymLink()||!file.open(QIODevice::WriteOnly)||
       !file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)||file.write(bytes)!=bytes.size()||!file.commit()){
        m_healthy=false;m_sequence=false;
        return reject(i18n("Could not update the private checkpoint. Further execution is blocked; inspect the last step before recovery."));
    }
    return true;
}
bool RunbookRunner::changeState(int index,const QString &state,int exitCode,bool attempt)
{
    if(index<0||index>=m_states.size())return false;
    auto row=m_states[index].toObject();
    const auto attempts=row.value(QStringLiteral("attempts")).toInt();
    if(attempt&&attempts>=1000)return reject(i18n("Runbook step attempt limit reached."));
    row.insert(QStringLiteral("state"),state);row.insert(QStringLiteral("exitCode"),exitCode);
    if(attempt)row.insert(QStringLiteral("attempts"),attempts+1);
    const auto old=m_states;
    m_states[index]=row;
    if(!save()){m_states=old;Q_EMIT changed();return false;}
    Q_EMIT changed();return true;
}
bool RunbookRunner::beginRollback(bool confirmed)
{
    if(!confirmed)return false;
    const auto plan=rollbackPreview();
    if(plan.isEmpty())return reject(i18n("No reviewed compensation is available. Resolve interrupted or failed effects first."));
    pauseSequence();
    const auto oldSteps=m_steps;
    m_forwardStates=m_states;
    m_steps=plan;m_states=QJsonArray{};
    for(int i=0;i<m_steps.size();++i)m_states.append(pending());
    if(!save()){m_steps=oldSteps;m_states=m_forwardStates;m_forwardStates=QJsonArray{};Q_EMIT changed();return false;}
    m_status=i18n("Rollback checkpoint created. Review and run the compensating commands. No command has run yet.");
    Q_EMIT changed();return true;
}
bool RunbookRunner::perform(bool confirmed)
{
    if(!confirmed)return false;
    pauseSequence();
    return performInternal();
}
bool RunbookRunner::runSequence(bool confirmed)
{
    if(!confirmed||!eligible()||!opened()||running()||!m_healthy||!freshRecipe())return false;
    const auto index=nextIndex();
    if(index<0)return false;
    const auto kind=m_steps[index].toMap().value(QStringLiteral("kind")).toString();
    if(kind!=QStringLiteral("command")&&kind!=QStringLiteral("wait"))return reject(i18n("The next step requires individual review."));
    m_sequence=true;m_sequencePane=m_model->currentPaneId();
    if(!performInternal()){pauseSequence();return false;}
    return true;
}
void RunbookRunner::pauseSequence(){if(m_sequence){m_sequence=false;Q_EMIT changed();}}
bool RunbookRunner::performInternal()
{
    if(!eligible()||!opened()||running()||!m_healthy||!freshRecipe())
        return reject(i18n("The runbook or pane context changed. Review the current recipe before proceeding."));
    const int index=nextIndex();
    if(index<0)return reject(i18n("Runbook completed."));
    if(m_states[index].toObject().value(QStringLiteral("state")).toString()!=QStringLiteral("pending"))
        return reject(i18n("Resolve the interrupted, failed or awaiting-review step before proceeding."));
    if(!blockedBy(index).isEmpty())return reject(i18n("A prerequisite was skipped. This step cannot run; review and skip the blocked step."));
    const auto step=m_steps[index].toMap();
    const auto kind=step.value(QStringLiteral("kind")).toString(),text=step.value(QStringLiteral("text")).toString();
    if(kind==QStringLiteral("note"))return changeState(index,QStringLiteral("done"),-1,true);
    if(kind==QStringLiteral("draft")){
        if(!changeState(index,QStringLiteral("awaiting"),-1,true))return false;
        m_status=i18n("Draft loaded for review. Confirm completion only after you have independently verified the work.");
        Q_EMIT draftRequested(text);Q_EMIT changed();return true;
    }
    if(kind==QStringLiteral("copy")){
        if(!changeState(index,QStringLiteral("running"),-1,true))return false;
        const bool copied=m_model->copyDraft(text);
        if(!changeState(index,copied?QStringLiteral("done"):QStringLiteral("failed")))return false;
        m_status=copied?i18n("Reviewed text copied. No terminal input was sent."):i18n("Clipboard operation failed.");
        Q_EMIT changed();return copied;
    }
    if(kind==QStringLiteral("wait")){
        bool ok=false;const int seconds=text.toInt(&ok);
        if(!ok||seconds<1||seconds>3600)return false;
        m_active=index;
        if(!changeState(index,QStringLiteral("running"),-1,true)){m_active=-1;return false;}
        m_delay.start(seconds*1000);m_status=i18n("Timer running for %1 seconds.",seconds);Q_EMIT changed();return true;
    }
    if(kind!=QStringLiteral("command")||canonicalDirectory(m_directory)!=m_directory||shellProgram()!=m_shell)
        return reject(i18n("The reviewed local directory or shell changed. No command was launched."));
    // Commit intent before creating the tab. A crash in either direction
    // leaves an uncertain step rather than authorizing another launch.
    m_active=index;
    if(!changeState(index,QStringLiteral("running"),-1,true)){m_active=-1;return false;}
    m_started=false;m_stopping=false;m_timedOut=false;m_launching=true;
#ifdef Q_OS_WIN
    const QStringList args{m_shell,QStringLiteral("-NoLogo"),QStringLiteral("-NoProfile"),QStringLiteral("-Command"),text};
#else
    const QStringList args{m_shell,QStringLiteral("-c"),text};
#endif
    const auto previous=m_model->currentPaneId();
    const bool launched=m_model->launchTab({.command=args,.directory=m_directory,.container=QString{}},
        TerminalPresets::builtinPresetName(),true,i18n("Runbook: %1",step.value(QStringLiteral("label")).toString()));
    m_launching=false;
    m_process=launched?m_model->currentSession():nullptr;
    if(!m_process||m_model->currentPaneId()==previous){finish(QStringLiteral("failed"));return false;}
    m_lastPane=m_model->currentPaneId();m_sequencePane=m_lastPane;
    auto *process=m_process.data();
    m_processConnections.append(connect(process,&Session::started,this,[this]{m_started=true;Q_EMIT changed();}));
    m_processConnections.append(connect(process,&Session::stateChanged,this,[this]{
        if(m_process&&m_process->state()==Session::State::Closing){m_stopping=true;pauseSequence();}
    }));
    m_processConnections.append(connect(process,&TerminalSession::privatePaneChanged,this,[this]{
        if(m_process&&m_process->privatePane()){pauseSequence();disconnectProcess();finish(QStringLiteral("uncertain"));}
    }));
    m_processConnections.append(connect(process,&Session::exited,this,[this](int code){
        const bool success=m_process&&m_started&&!m_stopping&&m_process->state()==Session::State::Exited&&code==0;
        const auto state=m_stopping?QStringLiteral("uncertain"):success?QStringLiteral("done"):QStringLiteral("failed");
        disconnectProcess();finish(state,qMax(-1,code));
    }));
    m_processConnections.append(connect(process,&QObject::destroyed,this,[this]{
        disconnectProcess();if(running())finish(QStringLiteral("uncertain"));
    }));
    QTimer::singleShot(10000,this,[this,guard=QPointer<TerminalSession>(process)]{
        if(guard&&m_process==guard&&!m_started&&running()){
            pauseSequence();disconnectProcess();finish(QStringLiteral("uncertain"));
        }
    });
    const int timeout=step.value(QStringLiteral("timeoutSeconds")).toInt();
    if(timeout>0)m_timeout.start(timeout*1000);
    m_status=i18n("Command launched in a separate terminal. Waiting for its actual process result.");
    Q_EMIT changed();return true;
}
void RunbookRunner::disconnectProcess()
{
    for(const auto &connection:m_processConnections)disconnect(connection);
    m_processConnections.clear();m_process.clear();
}
void RunbookRunner::finish(const QString &state,int code)
{
    if(m_active<0)return;
    const int index=m_active;m_active=-1;m_delay.stop();m_timeout.stop();m_started=m_stopping=false;
    const bool timedOut=m_timedOut;m_timedOut=false;
    if(!changeState(index,state,code)){pauseSequence();return;}
    if(state!=QStringLiteral("done")){
        m_sequence=false;m_status=timedOut?i18n("Step reached its reviewed timeout. Inspect its effects before retrying, marking complete or skipping."):i18n("Step did not complete successfully. Inspect the result before deciding whether to retry.");
    }else m_status=i18n("Step completed.");
    Q_EMIT changed();
    maybeNext();
}
void RunbookRunner::maybeNext()
{
    if(!m_sequence)return;
    QTimer::singleShot(0,this,[this]{
        if(!m_sequence||running())return;
        if(!eligible()||!freshRecipe()||m_model->currentPaneId()!=m_sequencePane){pauseSequence();return;}
        const int index=nextIndex();
        const auto kind=index>=0?m_steps[index].toMap().value(QStringLiteral("kind")).toString():QString{};
        if(kind!=QStringLiteral("command")&&kind!=QStringLiteral("wait")){pauseSequence();return;}
        if(!performInternal())pauseSequence();
    });
}
bool RunbookRunner::stop(bool confirmed)
{
    if(!confirmed||!eligible()||!running())return false;
    pauseSequence();m_timeout.stop();m_stopping=true;
    if(m_process){
        m_process->close(); // terminate only this runner-owned terminal, not the original shell
    } else {m_delay.stop();finish(QStringLiteral("uncertain"));}
    return true;
}
bool RunbookRunner::resolve(const QString &decision,bool confirmed)
{
    if(!confirmed||!eligible()||!opened()||running()||!freshRecipe()||!m_healthy)return false;
    const int index=nextIndex();
    if(index<0)return false;
    const auto state=m_states[index].toObject().value(QStringLiteral("state")).toString();
    const bool blocked=state==QStringLiteral("pending")&&!blockedBy(index).isEmpty();
    if(blocked&&decision!=QStringLiteral("skip"))return false;
    if(!blocked&&state!=QStringLiteral("failed")&&state!=QStringLiteral("uncertain")&&state!=QStringLiteral("awaiting"))return false;
    const auto target=decision==QStringLiteral("retry")?QStringLiteral("pending"):
        decision==QStringLiteral("done")?QStringLiteral("done"):decision==QStringLiteral("skip")?QStringLiteral("skipped"):QString{};
    const auto previousCode=m_states[index].toObject().value(QStringLiteral("exitCode")).toInt(-1);
    if(target.isEmpty()||!changeState(index,target,target==QStringLiteral("done")?-1:previousCode))return false;
    m_status=i18n("Resolution recorded. No additional step was run.");
    Q_EMIT changed();return true;
}
bool RunbookRunner::showTerminal()
{
    return eligible()&&!m_lastPane.isEmpty()&&m_model->activatePaneId(m_lastPane);
}
}
