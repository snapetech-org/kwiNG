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
#include <QRegularExpression>
#include <QProcessEnvironment>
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
    if((version!=1&&version!=2&&version!=3)||object.size()!=(version==3?12:version==2?10:9)||object.value(QStringLiteral("format")).toString()!=QStringLiteral("kwing-runbook-progress")||
        object.value(QStringLiteral("name")).toString()!=name||
        !validHash(object.value(QStringLiteral("revision")).toString())||QUuid(runId).isNull()||
        shell.isEmpty()||!QDir::isAbsolutePath(shell)||!WorkflowStore::validText(shell)||
        directory.isEmpty()||!QDir::isAbsolutePath(directory)||!WorkflowStore::validText(directory)||
        !object.value(QStringLiteral("updated")).isString()||states.isEmpty()||states.size()>MaxSteps)return {};
    const auto inputDigest=object.value(QStringLiteral("inputDigest"));
    const auto parallel=object.value(QStringLiteral("parallel"));
    if(version==3&&(!inputDigest.isString()||(!inputDigest.toString().isEmpty()&&!validHash(inputDigest.toString()))||!parallel.isBool()||
        !object.value(QStringLiteral("forwardStates")).isArray()||(inputDigest.toString().isEmpty()&&!parallel.toBool())))return {};
    const auto validProgress=[](const QJsonArray &progress,bool sparse=false){
    if(progress.isEmpty()||progress.size()>MaxSteps)return false;
    bool unresolved=false;
    for(const auto &entry:progress) {
        const auto state=entry.toObject();
        if(!validState(state))return false;
        const auto label=state.value(QStringLiteral("state")).toString();
        if(!sparse && unresolved && label!=QStringLiteral("pending"))return false; // no completed side effect after an unresolved step
        unresolved|=!isTerminalState(label);
    }
    return true;
    };
    const auto forward=object.value(QStringLiteral("forwardStates")).toArray();
    if(!validProgress(states,version==3&&parallel.toBool()&&forward.isEmpty()))return {};
    if(version==2||(version==3&&!forward.isEmpty())){
        if(!validProgress(forward,version==3&&parallel.toBool()))return {};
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
std::optional<QVariantMap> validatedInputs(const QVariantMap &schema,const QVariantMap &values)
{
    if(schema.keys()!=values.keys())return {};
    QVariantMap validated;
    const QRegularExpression integer(QStringLiteral("^-?(0|[1-9][0-9]{0,15})$"));
    for(auto it=schema.cbegin();it!=schema.cend();++it){
        const auto value=values.value(it.key());
        if(value.metaType().id()!=QMetaType::QString)return {};
        QString text=value.toString();
        if(text.isEmpty()||text.size()>1024||!WorkflowStore::validText(text)||
            std::any_of(text.cbegin(),text.cend(),[](QChar c){return c.category()==QChar::Other_Control;}))return {};
        const auto type=it.value().toString();
        if(type==QStringLiteral("integer")){
            bool ok=false;const auto number=text.toLongLong(&ok);
            if(!ok||!integer.match(text).hasMatch()||QString::number(number)!=text)return {};
        }else if(type==QStringLiteral("boolean")){
            if(text!=QStringLiteral("true")&&text!=QStringLiteral("false"))return {};
        }else if(type==QStringLiteral("path")){
            if(!QDir::isAbsolutePath(text)||text.startsWith(u':'))return {};
            // Preserve the reviewed spelling: normalizing ".." can change a symlink traversal.
        }
        validated.insert(it.key(),text);
    }
    return validated;
}
QString bindingDigest(const QVariantMap &values,const QString &runId)
{
    if(values.isEmpty())return {};
    return digest(runId.toUtf8()+QJsonDocument(QJsonObject::fromVariantMap(values)).toJson(QJsonDocument::Compact));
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
        if(row.contains(QStringLiteral("inputs")))compensation.insert(QStringLiteral("inputs"),row.value(QStringLiteral("inputs")));
        if(row.contains(QStringLiteral("rollbackTimeoutSeconds")))
            compensation.insert(QStringLiteral("timeoutSeconds"),row.value(QStringLiteral("rollbackTimeoutSeconds")));
        out.append(compensation);
    }
    return out;
}
QJsonObject pending(){return {{QStringLiteral("state"),QStringLiteral("pending")},{QStringLiteral("attempts"),0},{QStringLiteral("exitCode"),-1}};}
}
RunbookRunner::RunbookRunner(QObject *parent):QObject(parent){}
RunbookRunner::~RunbookRunner()
{
    // Leave owned processes alone on destruction; their persisted intent
    // becomes uncertain on recovery.
    for(auto *active:m_active)disconnectProcess(active);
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
    return session&&!session->privatePane()&&!session->alternateScreen()&&!session->privilegeBoundary();
}
void RunbookRunner::contextChanged()
{
    disconnect(m_privilegeConnection);disconnect(m_privateConnection);disconnect(m_alternateConnection);
    m_context=m_model?m_model->currentSession():nullptr;
    if(m_context){
        m_privilegeConnection=connect(m_context.data(), &TerminalSession::privilegeChanged, this, [this] {
            if (m_sequence && !m_launching && m_context && m_context->privilegeBoundary())
                pauseSequence();
            Q_EMIT changed();
        });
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
bool RunbookRunner::parallelAvailable() const
{
    return eligible()&&opened()&&!rollingBack()&&!m_steps.isEmpty()&&m_steps.first().toMap().contains(QStringLiteral("id"));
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
        row.insert(QStringLiteral("hasTerminal"),m_stepPanes.contains(i));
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
    return openWithInputs(name,revision,directory,{},confirmed);
}
QVariantMap RunbookRunner::inputs(const QString &name,const QString &revision) const
{
    if(!eligible())return {};
    const auto schema=WorkflowStore::macroInputs(recipe(name,revision).value(QStringLiteral("steps")).toList());
    return schema.value_or(QVariantMap{});
}
bool RunbookRunner::openWithInputs(const QString &name,const QString &revision,const QString &directory,const QVariantMap &values,bool confirmed)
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
    const auto schema=WorkflowStore::macroInputs(all);
    const auto bindings=schema?validatedInputs(*schema,values):std::nullopt;
    if(!bindings)return reject(i18n("Enter every declared non-secret input with its required type. No command was launched."));
    QJsonArray states,forwardStates;
    bool parallelJournal=false;
    QString id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool recovered=false;
    if(QFileInfo::exists(file)||QFileInfo(file).isSymLink()){
        const auto previous=readJournal(file,name);
        if(!previous||previous->object.value(QStringLiteral("revision")).toString()!=revision||
           previous->object.value(QStringLiteral("directory")).toString()!=dir||
           previous->object.value(QStringLiteral("shell")).toString()!=program)
            return reject(i18n("Existing checkpoint is invalid or belongs to a different recipe revision, directory or shell. Review it before discarding."));
        states=previous->object.value(QStringLiteral("states")).toArray();
        id=previous->object.value(QStringLiteral("runId")).toString();
        if(previous->object.value(QStringLiteral("inputDigest")).toString()!=bindingDigest(*bindings,id))
            return reject(i18n("Checkpoint requires the original input values. Enter them again or review and discard the checkpoint."));
        parallelJournal=previous->object.value(QStringLiteral("parallel")).toBool();
        if(parallelJournal&&!all.first().toMap().contains(QStringLiteral("id")))return reject(i18n("Parallel checkpoint requires an explicit dependency graph."));
        forwardStates=previous->object.value(QStringLiteral("forwardStates")).toArray();
        if(parallelJournal){
            const auto graphStates=forwardStates.isEmpty()?states:forwardStates;
            if(graphStates.size()!=all.size())return reject(i18n("Parallel checkpoint does not match the reviewed graph."));
            QHash<QString,QString> prior;
            for(int i=0;i<all.size();++i){
                const auto step=all[i].toMap();
                const auto row=graphStates[i].toObject();
                const auto state=row.value(QStringLiteral("state")).toString();
                if(state!=QStringLiteral("pending")&&state!=QStringLiteral("skipped")){
                    for(const auto &requirement:step.value(QStringLiteral("requires")).toList())
                        if(prior.value(requirement.toString())!=QStringLiteral("done"))return reject(i18n("Parallel checkpoint has an unresolved prerequisite."));
                }
                prior.insert(step.value(QStringLiteral("id")).toString(),state);
            }
        }
        if(!forwardStates.isEmpty())all=compensationSteps(all,forwardStates);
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
    m_inputs=*bindings;m_inputDigest=bindingDigest(m_inputs,id);m_parallelJournal=parallelJournal;
    m_healthy=true;m_sequence=false;m_parallelLimit=1;m_lastPane.clear();m_stepPanes.clear();
    if(!save()){release();return false;}
    m_status=recovered?i18n("Recovered an interrupted step. Inspect its effects before retrying, marking complete or skipping.")
        :i18n("Runbook ready. No pending step was automatically performed.");
    Q_EMIT changed();return true;
}
bool RunbookRunner::release()
{
    if(running())return reject(i18n("A step is running. Stop or let it finish before opening another runbook."));
    pauseSequence();
    m_inputs.clear();m_inputDigest.clear();m_parallelJournal=false;m_parallelLimit=1;m_stepPanes.clear();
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
        {QStringLiteral("format"),QStringLiteral("kwing-runbook-progress")},{QStringLiteral("version"),(!m_inputDigest.isEmpty()||m_parallelJournal)?3:rollingBack()?2:1},
        {QStringLiteral("name"),m_name},{QStringLiteral("revision"),m_revision},{QStringLiteral("directory"),m_directory},
        {QStringLiteral("shell"),m_shell},{QStringLiteral("runId"),m_runId},{QStringLiteral("updated"),QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {QStringLiteral("states"),m_states}};
    if(!m_inputDigest.isEmpty()||m_parallelJournal){
        record.insert(QStringLiteral("inputDigest"),m_inputDigest);
        record.insert(QStringLiteral("parallel"),m_parallelJournal);
        record.insert(QStringLiteral("forwardStates"),m_forwardStates);
    }else if(rollingBack())record.insert(QStringLiteral("forwardStates"),m_forwardStates);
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
    m_stepPanes.clear();m_lastPane.clear();m_parallelLimit=1;
    m_status=i18n("Rollback checkpoint created. Review and run the compensating commands. No command has run yet.");
    Q_EMIT changed();return true;
}
bool RunbookRunner::perform(bool confirmed)
{
    if(!confirmed)return false;
    pauseSequence();m_parallelLimit=1;
    return performInternal();
}
bool RunbookRunner::runSequence(bool confirmed)
{
    if(!confirmed||!eligible()||!opened()||running()||!m_healthy||!freshRecipe())return false;
    const auto index=nextIndex();
    if(index<0)return false;
    const auto kind=m_steps[index].toMap().value(QStringLiteral("kind")).toString();
    if(kind!=QStringLiteral("command")&&kind!=QStringLiteral("wait"))return reject(i18n("The next step requires individual review."));
    m_parallelLimit=1;m_sequence=true;m_sequencePane=m_model->currentPaneId();
    if(!performInternal()){pauseSequence();return false;}
    return true;
}
bool RunbookRunner::runParallel(int limit,bool confirmed)
{
    if(!confirmed||!parallelAvailable()||running()||!m_healthy||!freshRecipe()||limit<2||limit>4)return false;
    m_parallelLimit=limit;m_sequence=true;m_sequencePane=m_model->currentPaneId();
    m_parallelJournal=true;
    if(!save()||!launchWave()){pauseSequence();return false;}
    return true;
}
bool RunbookRunner::launchWave()
{
    if(!m_sequence||running()||!eligible()||!freshRecipe()||!m_healthy)return false;
    // Gather a bounded wave before launching any command. Dependencies
    // within this wave cannot be satisfied until a later wave.
    QList<int> ready;
    const int next=nextIndex();
    for(int i=next;i>=0&&i<m_steps.size()&&ready.size()<m_parallelLimit;++i){
        const auto state=m_states[i].toObject().value(QStringLiteral("state")).toString();
        if(isTerminalState(state))continue;
        const auto kind=m_steps[i].toMap().value(QStringLiteral("kind")).toString();
        if(state!=QStringLiteral("pending")||!blockedBy(i).isEmpty()||
            (kind!=QStringLiteral("command")&&kind!=QStringLiteral("wait")))break;
        ready.append(i);
    }
    if(ready.isEmpty())return reject(i18n("Parallel sequence paused for prerequisite completion or individual review."));
    for(const int index:ready){
        if(!m_sequence||!performInternal(index)){pauseSequence();break;}
    }
    return running()||m_sequence;
}
void RunbookRunner::pauseSequence(){if(m_sequence){m_sequence=false;Q_EMIT changed();}}
bool RunbookRunner::performInternal(int index)
{
    if(!eligible()||!opened()||(running()&&(index<0||!m_sequence||m_parallelLimit<2))||!m_healthy||!freshRecipe())
        return reject(i18n("The runbook or pane context changed. Review the current recipe before proceeding."));
    if(index<0)index=nextIndex();
    if(index<0||index>=m_steps.size()||m_active.contains(index))return reject(i18n("Runbook completed."));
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
        auto *active=new Active(this);
        m_active.insert(index,active);
        if(!changeState(index,QStringLiteral("running"),-1,true)){m_active.remove(index);active->deleteLater();return false;}
        connect(&active->delay,&QTimer::timeout,this,[this,index]{finish(index,QStringLiteral("done"));});
        active->delay.start(seconds*1000);m_status=i18n("Timer running for %1 seconds.",seconds);Q_EMIT changed();return true;
    }
    if(kind!=QStringLiteral("command")||canonicalDirectory(m_directory)!=m_directory||shellProgram()!=m_shell)
        return reject(i18n("The reviewed local directory or shell changed. No command was launched."));
    // Commit intent before creating the tab. A crash in either direction
    // leaves an uncertain step rather than authorizing another launch.
    auto *active=new Active(this);
    m_active.insert(index,active);
    if(!changeState(index,QStringLiteral("running"),-1,true)){m_active.remove(index);active->deleteLater();return false;}
    m_launching=true;
#ifdef Q_OS_WIN
    const QStringList args{m_shell,QStringLiteral("-NoLogo"),QStringLiteral("-NoProfile"),QStringLiteral("-Command"),text};
#else
    const QStringList args{m_shell,QStringLiteral("-c"),text};
#endif
    const auto previous=m_model->currentPaneId();
    QMap<QString,std::optional<QString>> environment;
    // Reserve the runbook input namespace. An earlier parent shell or desktop
    // launcher may have exported stale values, including names not declared
    // by this recipe. Remove those before applying the reviewed bindings.
    for(auto name:QProcessEnvironment::systemEnvironment().keys()){
#ifdef Q_OS_WIN
        name=name.toUpper(); // Native environment names are case-insensitive.
#endif
        if(name.startsWith(QStringLiteral("KWI_INPUT_")))environment.insert(name,std::nullopt);
    }
    // Do not interpolate values into executable text. Shell scripts explicitly
    // reference the variables as data (e.g. "$KWI_INPUT_TARGET").
    const auto declared=step.value(QStringLiteral("inputs")).toMap();
    for(auto it=m_inputs.cbegin();it!=m_inputs.cend();++it)
        environment.insert(QStringLiteral("KWI_INPUT_")+it.key(),declared.contains(it.key())?std::optional<QString>{it.value().toString()}:std::nullopt);
    const bool launched=m_model->launchTab({.command=args,.directory=m_directory,.container=QString{},.environmentChanges=environment},
        TerminalPresets::builtinPresetName(),true,i18n("Runbook: %1",step.value(QStringLiteral("label")).toString()));
    m_launching=false;
    active->process=launched?m_model->currentSession():nullptr;
    if(!active->process||m_model->currentPaneId()==previous){finish(index,QStringLiteral("failed"));return false;}
    m_lastPane=m_model->currentPaneId();m_sequencePane=m_lastPane;m_stepPanes.insert(index,m_lastPane);
    auto *process=active->process.data();
    active->connections.append(connect(process, &TerminalSession::privilegeEntered, this, &RunbookRunner::pauseSequence));
    active->connections.append(connect(process, &TerminalSession::privilegeChanged, this, [this, active] {
        if (active->process && active->process->privilegeBoundary()) pauseSequence();
    }));
    if (process->privilegeBoundary()) pauseSequence();
    active->connections.append(connect(process,&Session::started,this,[this,active]{active->started=true;Q_EMIT changed();}));
    active->connections.append(connect(process,&Session::stateChanged,this,[this,active]{
        if(active->process&&active->process->state()==Session::State::Closing){active->stopping=true;pauseSequence();}
    }));
    active->connections.append(connect(process,&TerminalSession::privatePaneChanged,this,[this,index,active]{
        if(active->process&&active->process->privatePane()){
            pauseSequence();if(m_lastPane==m_stepPanes.value(index))m_lastPane.clear();
            m_stepPanes.remove(index);finish(index,QStringLiteral("uncertain"));
        }
    }));
    const auto allowed=step.value(QStringLiteral("successExitCodes"),QVariantList{0}).toList();
    active->connections.append(connect(process,&Session::exited,this,[this,index,active,allowed](int code){
        const bool accepted=std::any_of(allowed.cbegin(),allowed.cend(),[code](const QVariant &entry){return entry.toInt()==code;});
        const bool success=active->process&&active->started&&!active->stopping&&active->process->state()==Session::State::Exited&&accepted;
        const auto state=active->stopping?QStringLiteral("uncertain"):success?QStringLiteral("done"):QStringLiteral("failed");
        finish(index,state,qMax(-1,code));
    }));
    active->connections.append(connect(process,&QObject::destroyed,this,[this,index]{
        m_stepPanes.remove(index);finish(index,QStringLiteral("uncertain"));
    }));
    QTimer::singleShot(10000,this,[this,index,guard=QPointer<Active>(active)]{
        if(guard&&m_active.value(index)==guard.data()&&!guard->started){
            pauseSequence();finish(index,QStringLiteral("uncertain"));
        }
    });
    connect(&active->timeout,&QTimer::timeout,this,[this,active]{
        if(!active->process)return;
        active->timedOut=true;active->stopping=true;pauseSequence();
        m_status=i18n("Reviewed command timeout reached. Stopping its owned terminal; inspect any effects.");
        Q_EMIT changed();
        if(active->process)active->process->close();
    });
    const int timeout=step.value(QStringLiteral("timeoutSeconds")).toInt();
    if(timeout>0)active->timeout.start(timeout*1000);
    m_status=i18n("Command launched in a separate terminal. Waiting for its actual process result.");
    Q_EMIT changed();return true;
}
void RunbookRunner::disconnectProcess(Active *active)
{
    for(const auto &connection:active->connections)disconnect(connection);
    active->connections.clear();active->process.clear();
    active->delay.stop();active->timeout.stop();
}
void RunbookRunner::finish(int index,const QString &state,int code)
{
    auto *active=m_active.take(index);
    if(!active)return;
    const bool timedOut=active->timedOut;
    disconnectProcess(active);active->deleteLater();
    if(!changeState(index,state,code)){pauseSequence();return;}
    if(state!=QStringLiteral("done")){
        m_sequence=false;m_status=timedOut?i18n("Step reached its reviewed timeout. Inspect its effects before retrying, marking complete or skipping."):i18n("Step did not complete successfully. Inspect the result before deciding whether to retry. Other running steps may still finish.");
    }else if(std::none_of(m_states.constBegin(),m_states.constEnd(),[](const QJsonValue &entry){
        const auto state=entry.toObject().value(QStringLiteral("state")).toString();
        return state==QStringLiteral("failed")||state==QStringLiteral("uncertain");
    }))m_status=i18n("Step completed.");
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
        if(m_parallelLimit>1){if(!launchWave())pauseSequence();}
        else if(!performInternal())pauseSequence();
    });
}
bool RunbookRunner::stop(bool confirmed)
{
    if(!confirmed||!running())return false;
    pauseSequence();
    const auto indices=m_active.keys();
    for(const int index:indices){
        auto *active=m_active.value(index);
        if(!active)continue;
        active->timeout.stop();active->stopping=true;
        if(active->process)active->process->close(); // only runner-owned terminals
        else finish(index,QStringLiteral("uncertain"));
    }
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
    if(!eligible()||m_lastPane.isEmpty())return false;
    for(const auto &session:m_model->sessionSnapshot())
        if(session&&session->id()==QUuid(m_lastPane)&&!session->privatePane())return m_model->activatePaneId(m_lastPane);
    return reject(i18n("The command terminal is closed or private."));
}
bool RunbookRunner::showStepTerminal(int index)
{
    const auto pane=m_stepPanes.value(index);
    if(!eligible()||pane.isEmpty())return false;
    for(const auto &session:m_model->sessionSnapshot())
        if(session&&session->id()==QUuid(pane)&&!session->privatePane())return m_model->activatePaneId(pane);
    return reject(i18n("The command terminal is closed or private."));
}
}
