// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "TmuxControl.h"
#include "ShareFrame.h"
#include <Frame.h>
#include <ReplayBuffer.h>
#include <KLocalizedString>
#include <QRegularExpression>
#include <QSet>
#include <QRect>
#include <utility>
#include <QStandardPaths>
#include <algorithm>

namespace Kwi {
namespace {
constexpr qsizetype MaxReply = 1024 * 1024;
constexpr int MaxPanes = 64, MaxWindowCells = 60000, MaxDimension = 300;
constexpr auto LayoutFormat = "#{session_id}|#{window_id}|#{pane_id}|#{pane_left}|#{pane_top}|#{pane_width}|#{pane_height}|#{window_width}|#{window_height}|#{pane_active}|#{window_active}|#{cursor_x}|#{cursor_y}|#{cursor_flag}|#{window_zoomed_flag}|#{pane_in_mode}";
int number(const QByteArray &value, int max, bool &ok)
{
    if (value.isEmpty() || value.size() > 6 ||
        std::any_of(value.cbegin(), value.cend(), [](char c) { return c < '0' || c > '9'; })) { ok = false; return 0; }
    bool parsed = false;
    const int n = value.toInt(&parsed);
    if (!parsed || n < 0 || n > max) ok = false;
    return n;
}
int field(const QVariantMap &map, const char *name) { return map.value(QString::fromLatin1(name)).toInt(); }
QString itemId(const QVariantMap &map, const char *name) { return map.value(QString::fromLatin1(name)).toString(); }
bool flag(const QVariantMap &map, const char *name) { return map.value(QString::fromLatin1(name)).toBool(); }
}

TmuxControl::TmuxControl(QObject *parent) : QObject(parent)
{
    m_process.setProcessChannelMode(QProcess::SeparateChannels);
    m_watchdog.setSingleShot(true);
    m_watchdog.setInterval(5000);
    m_poll.setSingleShot(true);
    m_poll.setInterval(350);
    connect(&m_watchdog, &QTimer::timeout, this, [this] { fail(i18n("The tmux control client did not respond.")); });
    connect(&m_poll, &QTimer::timeout, this, &TmuxControl::refresh);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &TmuxControl::receive);
    connect(&m_process, &QProcess::readyReadStandardError, this, [this] { (void)m_process.readAllStandardError(); });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (m_active) fail(i18n("Could not connect to the local tmux control client."));
    });
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this](int, QProcess::ExitStatus) {
        if (m_active) fail(i18n("The tmux control connection ended. The session may still be running."));
    });
}
TmuxControl::~TmuxControl()
{
    stop();
    if (m_process.state() != QProcess::NotRunning) m_process.waitForFinished(1000);
}
bool TmuxControl::validId(const QString &id, QChar prefix)
{
    return id.size() >= 2 && id.size() <= 13 && id.at(0) == prefix &&
        std::all_of(id.cbegin()+1, id.cend(), [](QChar c) { return c >= u'0' && c <= u'9'; });
}
bool TmuxControl::start(const QString &sessionId, bool writable, bool confirmed)
{
    if (!confirmed || !validId(sessionId, u'$') || m_active || m_process.state() != QProcess::NotRunning) return false;
    const auto binary = QStandardPaths::findExecutable(QStringLiteral("tmux"));
    if (binary.isEmpty()) { m_status = i18n("Install tmux to use control mode."); Q_EMIT changed(); return false; }
    clear();
    m_session = sessionId;
    m_writable = writable;
    m_active = true;
    m_pending = Command::Attach;
    m_status = i18n("Connecting to the reviewed tmux session…");
    // Never resize, create a new session or update its environment (-E).
    // no-output prevents
    // redundant unbounded streams; captures are requested through control
    // mode in a bounded refresh cycle.
    const auto flags = writable ? QStringLiteral("ignore-size,no-output") : QStringLiteral("read-only,ignore-size,no-output");
    m_process.start(binary, {QStringLiteral("-N"), QStringLiteral("-C"), QStringLiteral("attach-session"),
        QStringLiteral("-E"), QStringLiteral("-f"), flags, QStringLiteral("-t"), sessionId});
    m_watchdog.start();
    Q_EMIT changed();
    return true;
}
void TmuxControl::clear()
{
    m_watchdog.stop(); m_poll.stop();
    m_buffer.clear(); m_guard.clear(); m_reply.clear();
    m_panes.clear(); m_windows.clear(); m_order.clear(); m_captureQueue.clear();
    m_session.clear(); m_selectedWindow.clear(); m_selectedPane.clear(); m_capturePane.clear(); m_cycleWindow.clear();
    m_pending = Command::None;
    m_active = m_writable = m_attached = m_inputReady = m_layoutDirty = false;
    Q_EMIT layoutChanged(); Q_EMIT selectionChanged();
}
void TmuxControl::stop()
{
    clear();
    m_status = i18n("Disconnected. No tmux session was terminated.");
    if (m_process.state() != QProcess::NotRunning) m_process.kill();
    Q_EMIT changed();
}
void TmuxControl::fail(const QString &reason)
{
    clear();
    m_status = reason;
    if (m_process.state() != QProcess::NotRunning) m_process.kill();
    Q_EMIT changed();
}
bool TmuxControl::submit(Command kind, const QByteArray &command)
{
    if (!m_active || !m_attached || m_pending != Command::None || command.isEmpty() ||
        command.size() > 8192 || command.contains('\n') || command.contains('\r')) return false;
    m_pending = kind;
    m_watchdog.start();
    const auto data = command + '\n';
    if (m_process.write(data) != data.size()) {
        fail(i18n("Could not send a command to the tmux control client."));
        return false;
    }
    Q_EMIT changed();
    return true;
}
void TmuxControl::receive()
{
    if (!m_active) { (void)m_process.readAllStandardOutput(); return; }
    const auto bytes = m_process.readAllStandardOutput();
    if (bytes.size() > MaxReply || m_buffer.size() + bytes.size() > MaxReply) {
        fail(i18n("The tmux response exceeded the control protocol limit.")); return;
    }
    m_buffer += bytes;
    while (m_active) {
        const auto end = m_buffer.indexOf('\n');
        if (end < 0) break;
        auto data = m_buffer.left(end);
        m_buffer.remove(0, end+1);
        if (data.endsWith('\r')) data.chop(1);
        line(data);
    }
}
void TmuxControl::line(const QByteArray &data)
{
    if (!m_guard.isEmpty()) {
        if (data == "%end " + m_guard || data == "%error " + m_guard) {
            const bool success = data.startsWith("%end ");
            m_guard.clear();
            auto result = std::move(m_reply);
            m_reply.clear();
            reply(success, std::move(result));
            return;
        }
        if (m_reply.size() + data.size() + 1 > MaxReply) { fail(i18n("The tmux command response was too large.")); return; }
        m_reply += data + '\n';
        return;
    }
    if (data.startsWith("%begin ")) {
        const auto guard = data.mid(7);
        static const QRegularExpression pattern(QStringLiteral("^[0-9]{1,20} [0-9]{1,20} [0-9]{1,10}$"));
        if (m_pending == Command::None || !pattern.match(QString::fromLatin1(guard)).hasMatch()) {
            fail(i18n("Invalid tmux control command framing.")); return;
        }
        m_guard = guard;
        m_reply.clear();
    } else if (data == "%exit" || data.startsWith("%exit ")) {
        fail(i18n("The tmux session disconnected."));
    } else if (data.startsWith("%session-changed ")) {
        const auto id = data.mid(17).split(' ').value(0);
        if (QString::fromLatin1(id) != m_session) fail(i18n("tmux changed sessions. Reconnect to a reviewed session."));
    } else if (data.startsWith("%layout-change ") || data.startsWith("%window-close ") ||
               data.startsWith("%unlinked-window-close ") || data.startsWith("%window-add ") || data.startsWith("%sessions-changed")) {
        m_inputReady=false; m_layoutDirty=true;
        Q_EMIT changed();
    } else if (!data.startsWith('%') && !data.isEmpty()) {
        fail(i18n("Unexpected data outside a tmux control response."));
    }
    // Unsolicited pane bytes/notifications are not parsed as commands. The
    // next capture is authoritative, even after a resize or a repaint.
}
void TmuxControl::reply(bool success, QByteArray result)
{
    m_watchdog.stop();
    const auto command = std::exchange(m_pending, Command::None);
    if (!success) {
        if (command == Command::Capture || command == Command::Input) {
            if (command == Command::Capture && m_panes.contains(m_capturePane)) {
                auto &pane = m_panes[m_capturePane]; pane.valid = false; pane.image = {}; pane.text.clear();
            }
            // A closed pane or denied input is normal during a topology change.
            m_inputReady = false;
            m_status = i18n("The pane changed or tmux refused the request. Refreshing the layout.");
            m_captureQueue.clear();
            m_capturePane.clear();
            Q_EMIT changed();
            m_poll.start();
            return;
        }
        fail(i18n("tmux refused the control connection or layout query.")); return;
    }
    switch (command) {
    case Command::Attach:
        m_attached = true;
        refresh();
        break;
    case Command::Layout:
        if (!applyLayout(result)) { fail(i18n("The tmux pane layout was invalid or exceeds the supported screen budget.")); return; }
        nextCapture();
        break;
    case Command::Capture:
        if (!applyCapture(result)) {
            if (m_panes.contains(m_capturePane)) {
                auto &pane = m_panes[m_capturePane]; pane.valid = false; pane.image = {}; pane.text.clear();
            }
        }
        nextCapture();
        break;
    case Command::Input:
        m_inputReady = false;
        m_status = i18n("tmux accepted the input request. Refreshing the pane.");
        refresh();
        break;
    case Command::None:
        fail(i18n("Unexpected tmux response."));
        break;
    }
}
void TmuxControl::refresh()
{
    if (!m_attached || busy()) return;
    m_poll.stop();
    m_inputReady = false;
    m_layoutDirty = false;
    submit(Command::Layout, "list-panes -s -t '" + m_session.toLatin1() + "' -F '" + LayoutFormat + "'");
}
QVariantList TmuxControl::parseLayout(const QByteArray &data, const QString &session)
{
    if (!validId(session, u'$') || data.size() > MaxReply) return {};
    QVariantList result;
    QSet<QString> seen;
    QHash<QString, QSize> dimensions;
    QHash<QString, int> cells;
    for (const auto &line : data.split('\n')) {
        if (line.isEmpty()) continue;
        const auto f = line.split('|');
        if (f.size() != 16 || QString::fromLatin1(f[0]) != session) return {};
        const auto window = QString::fromLatin1(f[1]), pane = QString::fromLatin1(f[2]);
        if (!validId(window,u'@') || !validId(pane,u'%') || seen.contains(pane)) return {};
        bool ok = true;
        const auto left = number(f[3],MaxDimension,ok), top = number(f[4],MaxDimension,ok);
        const auto w = number(f[5],MaxDimension,ok), h = number(f[6],200,ok);
        const auto ww = number(f[7],MaxDimension,ok), wh = number(f[8],200,ok);
        const auto active = number(f[9],1,ok), windowActive = number(f[10],1,ok);
        const auto cx = number(f[11],MaxDimension,ok), cy = number(f[12],200,ok);
        const auto cursor = number(f[13],1,ok), zoom = number(f[14],1,ok), mode = number(f[15],16,ok);
        if (!ok || w<1 || h<1 || ww<1 || wh<1 || cx>w || cy>=h || ww*wh>MaxWindowCells) return {};
        seen.insert(pane);
        if (seen.size()>MaxPanes) return {};
        if (zoom && !active) continue; // hidden panes preserve their unzoomed geometry
        if (left+w>ww || top+h>wh || (dimensions.contains(window) && dimensions.value(window)!=QSize(ww,wh))) return {};
        dimensions.insert(window,QSize(ww,wh));
        cells[window] += w*h;
        if (cells.value(window)>MaxWindowCells) return {};
        result.append(QVariantMap{{QStringLiteral("id"),pane},{QStringLiteral("window"),window},
            {QStringLiteral("left"),left},{QStringLiteral("top"),top},{QStringLiteral("width"),w},{QStringLiteral("height"),h},
            {QStringLiteral("windowWidth"),ww},{QStringLiteral("windowHeight"),wh},{QStringLiteral("active"),bool(active)},
            {QStringLiteral("windowActive"),bool(windowActive)},{QStringLiteral("cursorX"),qMin(cx,w-1)},{QStringLiteral("cursorY"),cy},
            {QStringLiteral("cursorVisible"),bool(cursor)},{QStringLiteral("inMode"),bool(mode)}});
    }
    // Reject overlapping visible panes (a malformed layout must not route
    // input to a visually occluded, different identity).
    for (qsizetype i=0;i<result.size();++i) for(qsizetype j=i+1;j<result.size();++j) {
        const auto a=result[i].toMap(), b=result[j].toMap();
        if(itemId(a,"window")==itemId(b,"window") &&
            QRect(field(a,"left"),field(a,"top"),field(a,"width"),field(a,"height")).intersects(
            QRect(field(b,"left"),field(b,"top"),field(b,"width"),field(b,"height")))) return {};
    }
    return result;
}
bool TmuxControl::applyLayout(const QByteArray &data)
{
    const auto parsed = parseLayout(data,m_session);
    if(parsed.isEmpty()) return false;
    const auto oldWindows=m_windows, oldPanes=panes();
    const auto oldWindow=m_selectedWindow, oldPane=m_selectedPane;
    QHash<QString,Pane> next;
    QStringList order;
    QVariantList windows;
    QSet<QString> windowIds;
    QString currentWindow;
    for(const auto &row : parsed) {
        const auto info=row.toMap();
        const auto id=itemId(info,"id"), window=itemId(info,"window");
        order.append(id);
        Pane pane;
        pane.info=info;
        const auto previous=m_panes.constFind(id);
        if(previous!=m_panes.cend() && itemId(previous->info,"window")==window &&
            field(previous->info,"width")==field(info,"width") && field(previous->info,"height")==field(info,"height")) {
            pane.image=previous->image; pane.text=previous->text; pane.valid=previous->valid;
        }
        next.insert(id,std::move(pane));
        if(flag(info,"windowActive")) currentWindow=window;
        if(!windowIds.contains(window)) {
            windowIds.insert(window);
            windows.append(QVariantMap{{QStringLiteral("id"),window},{QStringLiteral("label"),i18n("Window %1",window)}});
        }
    }
    const bool changedWindow=!windowIds.contains(m_selectedWindow);
    if(changedWindow) m_selectedWindow=currentWindow.isEmpty()?itemId(windows.first().toMap(),"id"):currentWindow;
    if(!next.contains(m_selectedPane) || itemId(next.value(m_selectedPane).info,"window")!=m_selectedWindow) {
        m_selectedPane.clear();
        for(const auto &id:order) if(itemId(next.value(id).info,"window")==m_selectedWindow) {
            if(m_selectedPane.isEmpty() || flag(next.value(id).info,"active")) m_selectedPane=id;
        }
    }
    m_panes=std::move(next);m_order=std::move(order);m_windows=std::move(windows);
    m_captureQueue.clear();
    m_cycleWindow=m_selectedWindow;
    for(const auto &id:m_order) if(itemId(m_panes.value(id).info,"window")==m_selectedWindow) m_captureQueue.append(id);
    if(oldWindows!=m_windows||oldPanes!=panes()) Q_EMIT layoutChanged();
    if(oldWindow!=m_selectedWindow||oldPane!=m_selectedPane) Q_EMIT selectionChanged();
    Q_EMIT changed();
    return true;
}
QByteArray TmuxControl::styledGrid(const QByteArray &capture, int columns, int rows, int cursorX, int cursorY, bool cursorVisible)
{
    if(columns<1||columns>MaxDimension||rows<1||rows>200||cursorX<0||cursorX>=columns||cursorY<0||cursorY>=rows||capture.size()>MaxReply)return {};
    auto lines=capture.split('\n');
    if(!lines.isEmpty()&&lines.last().isEmpty())lines.removeLast();
    if(lines.size()>rows)return {};
    QByteArray result("\x1b[2J\x1b[?7l\x1b[?25l");
    for(qsizetype row=0;row<lines.size();++row) {
        const auto &line=lines[row];
        result+="\x1b["+QByteArray::number(row+1)+";1H";
        for(qsizetype i=0;i<line.size();++i) {
            const auto byte=static_cast<unsigned char>(line[i]);
            if(byte==27) {
                if(i+2>=line.size()||line[i+1]!='[')return {};
                qsizetype end=i+2;
                while(end<line.size()&&end-i<=128&&((line[end]>='0'&&line[end]<='9')||line[end]==';'||line[end]==':'))++end;
                if(end>=line.size()||line[end]!='m')return {};
                result+=line.mid(i,end-i+1);
                i=end;
            } else if(byte<32||byte==127) {
                return {}; // Never feed OSC, DCS, cursor controls or invalid data from captures.
            } else result+=line[i];
        }
    }
    result+="\x1b[0m\x1b["+QByteArray::number(cursorY+1)+";"+QByteArray::number(cursorX+1)+"H";
    if(cursorVisible)result+="\x1b[?25h";
    return result;
}
bool TmuxControl::applyCapture(const QByteArray &data)
{
    auto it=m_panes.find(m_capturePane);
    if(it==m_panes.end())return false;
    const auto info=it->info;
    const int columns=field(info,"width"),rows=field(info,"height");
    const auto bytes=styledGrid(data,columns,rows,field(info,"cursorX"),field(info,"cursorY"),flag(info,"cursorVisible"));
    if(bytes.isEmpty())return false;
    ReplayBuffer terminal(columns,rows);
    GhosttyQt::Frame frame;
    if(!terminal.isValid()||!terminal.feed(bytes)||!terminal.snapshot(frame))return false;
    auto image=renderSharedFrame(frame);
    if(image.isNull())return false;
    it->image=std::move(image);it->text=terminal.historyText().left(65536);it->valid=true;
    Q_EMIT changed();
    return true;
}
void TmuxControl::nextCapture()
{
    if(m_captureQueue.isEmpty()){finishCycle();return;}
    m_capturePane=m_captureQueue.takeFirst();
    if(!m_panes.contains(m_capturePane)||!validId(m_capturePane,u'%')){finishCycle();return;}
    submit(Command::Capture,"capture-pane -p -e -t "+scopedTarget(m_capturePane));
}
void TmuxControl::finishCycle()
{
    m_capturePane.clear();
    if (m_cycleWindow != m_selectedWindow || m_layoutDirty) { refresh(); return; }
    m_inputReady=true;
    m_status=i18n("Connected. Screens refresh from the tmux server; other clients are not resized.");
    Q_EMIT changed();
    m_poll.start();
}
QVariantList TmuxControl::panes() const
{
    QVariantList result;
    for(const auto &id:m_order)if(m_panes.contains(id)){
        auto info=m_panes.value(id).info;
        if(itemId(info,"window")!=m_selectedWindow)continue;
        // Dynamic cursor/capture state is not part of the topology model.
        info.remove(QStringLiteral("cursorX")); info.remove(QStringLiteral("cursorY")); info.remove(QStringLiteral("cursorVisible"));
        result.append(info);
    }
    return result;
}
int TmuxControl::gridWidth() const
{
    return m_panes.contains(m_selectedPane)?field(m_panes.value(m_selectedPane).info,"windowWidth"):0;
}
int TmuxControl::gridHeight() const
{
    return m_panes.contains(m_selectedPane)?field(m_panes.value(m_selectedPane).info,"windowHeight"):0;
}
QString TmuxControl::selectedText() const { return m_panes.value(m_selectedPane).text; }
QImage TmuxControl::image(const QString &pane) const
{
    const auto it=m_panes.constFind(pane);
    return it!=m_panes.cend()&&it->valid&&itemId(it->info,"window")==m_selectedWindow?it->image:QImage{};
}
bool TmuxControl::selectWindow(const QString &id)
{
    if(!m_active||!validId(id,u'@'))return false;
    for(const auto &row:m_windows)if(itemId(row.toMap(),"id")==id){
        if(m_selectedWindow==id)return true;
        m_selectedWindow=id;m_selectedPane.clear();m_inputReady=false;
        for(auto &pane:m_panes){pane.image={};pane.text.clear();pane.valid=false;}
        for(const auto &pane:m_order)if(itemId(m_panes.value(pane).info,"window")==id){
            if(m_selectedPane.isEmpty()||flag(m_panes.value(pane).info,"active"))m_selectedPane=pane;
        }
        m_captureQueue.clear();Q_EMIT layoutChanged();Q_EMIT selectionChanged();Q_EMIT changed();
        if(!busy())refresh();
        return true;
    }
    return false;
}
bool TmuxControl::selectPane(const QString &id)
{
    if(!m_active||!m_panes.contains(id)||itemId(m_panes.value(id).info,"window")!=m_selectedWindow)return false;
    if(m_selectedPane==id)return true;
    m_selectedPane=id;Q_EMIT selectionChanged();Q_EMIT changed();return true;
}
bool TmuxControl::targetValid(const QString &id) const
{
    const auto it=m_panes.constFind(id);
    return m_active&&m_attached&&m_writable&&m_inputReady&&!busy()&&validId(id,u'%')&&id==m_selectedPane&&
        it!=m_panes.cend()&&it->valid&&!flag(it->info,"inMode")&&itemId(it->info,"window")==m_selectedWindow;
}
bool TmuxControl::canSend() const{return targetValid(m_selectedPane);}
QByteArray TmuxControl::scopedTarget(const QString &id) const
{
    return "'" + m_session.toLatin1() + ":" + itemId(m_panes.value(id).info,"window").toLatin1() + "." + id.toLatin1() + "'";
}
QByteArray TmuxControl::literalInputCommand(const QString &paneId,const QString &text)
{
    if(!validId(paneId,u'%')||text.isEmpty()||text.size()>512||
        std::any_of(text.cbegin(),text.cend(),[](QChar c){return c.category()==QChar::Other_Control||c.category()==QChar::Other_Format||
            c.category()==QChar::Separator_Line||c.category()==QChar::Separator_Paragraph;}))return {};
    const auto bytes=text.toUtf8();
    if(bytes.size()>1536||QString::fromUtf8(bytes)!=text)return {};
    // All UTF-8 bytes become exactly three-digit octal escapes in one quoted
    // literal argument. No user-controlled tmux syntax or key names.
    QByteArray command="send-keys -l -t "+paneId.toLatin1()+" -- \"";
    for(const auto byte:bytes)command+='\\'+QByteArray::number(static_cast<unsigned char>(byte),8).rightJustified(3,'0');
    return command+'"';
}
QByteArray TmuxControl::keyInputCommand(const QString &paneId,const QString &key)
{
    static const QSet<QString> keys{QStringLiteral("Enter"),QStringLiteral("Escape"),QStringLiteral("Tab"),QStringLiteral("BSpace"),
        QStringLiteral("Up"),QStringLiteral("Down"),QStringLiteral("Left"),QStringLiteral("Right"),QStringLiteral("Home"),QStringLiteral("End"),
        QStringLiteral("PageUp"),QStringLiteral("PageDown"),QStringLiteral("C-c"),QStringLiteral("C-d"),QStringLiteral("C-l")};
    return validId(paneId,u'%')&&keys.contains(key)?"send-keys -t "+paneId.toLatin1()+" "+key.toLatin1():QByteArray{};
}
bool TmuxControl::sendText(const QString &paneId,const QString &text,bool confirmed)
{
    if(!confirmed||!targetValid(paneId))return false;
    auto command=literalInputCommand(paneId,text);
    if(command.isEmpty())return false;
    const QByteArray original = QByteArray("-t ")+paneId.toLatin1()+" ";
    const QByteArray scoped = QByteArray("-t ")+scopedTarget(paneId)+" ";
    command.replace(original, scoped);
    m_inputReady=false;m_poll.stop();return submit(Command::Input,command);
}
bool TmuxControl::sendKey(const QString &paneId,const QString &key,bool confirmed)
{
    if(!confirmed||!targetValid(paneId))return false;
    auto command=keyInputCommand(paneId,key);
    if(command.isEmpty())return false;
    const QByteArray original = QByteArray("-t ")+paneId.toLatin1()+" ";
    const QByteArray scoped = QByteArray("-t ")+scopedTarget(paneId)+" ";
    command.replace(original, scoped);
    m_inputReady=false;m_poll.stop();return submit(Command::Input,command);
}
}
