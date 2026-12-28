// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "TmuxControl.h"
#include "ShareFrame.h"
#include <Frame.h>
#include <ReplayBuffer.h>
#include <KLocalizedString>
#include <QRegularExpression>
#include <QSet>
#include <QKeyEvent>
#include <QElapsedTimer>
#include <QCryptographicHash>
#include <QRect>
#include <utility>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

namespace Kwi {
namespace {
constexpr qsizetype MaxReply = 1024 * 1024;
constexpr int MaxPanes = 64, MaxWindowCells = 60000, MaxDimension = 300;
constexpr size_t ControlPaneImageBudget=4*1024*1024;
constexpr auto LayoutFormat = "#{session_id}|#{window_id}|#{pane_id}|#{pane_left}|#{pane_top}|#{pane_width}|#{pane_height}|#{window_width}|#{window_height}|#{pane_active}|#{window_active}|#{cursor_x}|#{cursor_y}|#{cursor_flag}|#{window_zoomed_flag}|#{pane_in_mode}|#{mouse_standard_flag}|#{mouse_button_flag}|#{mouse_all_flag}|#{mouse_sgr_flag}|#{pane_mode}|#{mouse_utf8_flag}|#{copy_cursor_x}|#{copy_cursor_y}|#{scroll_position}|#{search_count}|#{search_count_current}|#{selection_present}|#{selection_active}|#{pane_key_mode}|#{extended-keys-format}|#{pane_input_off}|#{allow-passthrough}|#{bracket_paste_flag}";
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
    m_process.setReadChannel(QProcess::StandardOutput);
    m_watchdog.setSingleShot(true);
    m_watchdog.setInterval(5000);
    m_poll.setSingleShot(true);
    m_poll.setInterval(350);
    connect(&m_watchdog, &QTimer::timeout, this, [this] { fail(i18n("The tmux control client did not respond.")); });
    connect(&m_poll, &QTimer::timeout, this, &TmuxControl::refresh);
    m_repaint.setSingleShot(true);
    m_repaint.setInterval(33);
    connect(&m_repaint, &QTimer::timeout, this, &TmuxControl::repaintStreams);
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
    // Raw pane notifications are isolated in per-pane replay buffers. The
    // bounded, authoritative captures still establish and reconcile state.
    const auto flags = writable ? QStringLiteral("ignore-size,pause-after=2") : QStringLiteral("read-only,ignore-size,pause-after=2");
    m_process.start(binary, {QStringLiteral("-N"), QStringLiteral("-C"), QStringLiteral("attach-session"),
        QStringLiteral("-E"), QStringLiteral("-f"), flags, QStringLiteral("-t"), sessionId});
    m_watchdog.start();
    Q_EMIT changed();
    return true;
}
void TmuxControl::clear()
{
    m_watchdog.stop(); m_poll.stop(); m_repaint.stop();
    m_directPane.clear(); m_inputQueue.clear();
    m_buffer.clear(); m_guard.clear(); m_reply.clear();
    m_panes.clear(); m_windows.clear(); m_order.clear(); m_captureQueue.clear(); m_pausedPanes.clear();
    m_session.clear(); m_selectedWindow.clear(); m_selectedPane.clear(); m_capturePane.clear(); m_cycleWindow.clear();
    m_pending = Command::None;
    m_active = m_writable = m_attached = m_inputReady = m_layoutDirty = m_conditionalChild = false;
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
    m_conditionalChild=false;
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
    // Drain bounded chunks and compact the byte buffer once per chunk,
    // instead of reallocating and shifting it for every output notification.
    // Yield under sustained terminal output so input and layout stay responsive.
    QElapsedTimer budget;
    budget.start();
    for(int chunks=0;chunks<8 && (chunks==0||budget.elapsed()<5);++chunks) {
        const auto bytes=m_process.read(64*1024);
        if(bytes.isEmpty())break;
        if(m_buffer.size()+bytes.size()>MaxReply){
            fail(i18n("The tmux response exceeded the control protocol limit."));return;
        }
        m_buffer+=bytes;
        qsizetype offset=0;
        while(m_active){
            const auto end=m_buffer.indexOf('\n',offset);
            if(end<0)break;
            auto data=m_buffer.mid(offset,end-offset);
            offset=end+1;
            if(data.endsWith('\r'))data.chop(1);
            line(data);
        }
        if(!m_active)return;
        if(offset)m_buffer.remove(0,offset);
    }
    if(m_process.bytesAvailable()>0 && !m_receiveScheduled){
        m_receiveScheduled=true;
        QTimer::singleShot(0,this,[this]{m_receiveScheduled=false;if(m_active)receive();});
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
    } else if (data.startsWith("%output ")) {
        streamOutput(data.mid(8));
    } else if (data.startsWith("%extended-output ")) {
        const auto record = extendedOutput(data.mid(17));
        if (record.isEmpty()) { fail(i18n("Invalid extended tmux output framing.")); return; }
        streamOutput(record);
    } else if (data.startsWith("%pause ") || data.startsWith("%continue ")) {
        const bool paused = data.startsWith("%pause ");
        const auto id = QString::fromLatin1(data.mid(paused ? 7 : 10));
        if (!validId(id,u'%')) { fail(i18n("Invalid tmux stream recovery notification.")); return; }
        if (paused && !m_pausedPanes.contains(id)) {
            if (m_pausedPanes.size() >= MaxPanes) { fail(i18n("Too many paused tmux streams.")); return; }
            m_pausedPanes.append(id);
        }
        invalidateStream(id);
        if (!busy()) QTimer::singleShot(0,this,[this]{if(!busy())refresh();});
    } else if (data == "%exit" || data.startsWith("%exit ")) {
        fail(i18n("The tmux session disconnected."));
    } else if (data.startsWith("%session-changed ")) {
        const auto id = data.mid(17).split(' ').value(0);
        if (QString::fromLatin1(id) != m_session) fail(i18n("tmux changed sessions. Reconnect to a reviewed session."));
    } else if (data.startsWith("%layout-change ") || data.startsWith("%window-close ") ||
               data.startsWith("%unlinked-window-close ") || data.startsWith("%window-add ") || data.startsWith("%pane-mode-changed ") || data.startsWith("%window-pane-changed ") || data.startsWith("%session-window-changed ") || data.startsWith("%sessions-changed")) {
        m_inputReady=false; m_layoutDirty=true;
        disarmDirect();
        Q_EMIT changed();
    } else if (!data.startsWith('%') && !data.isEmpty()) {
        fail(i18n("Unexpected data outside a tmux control response."));
    }
    // Command reply bodies never enter the unsolicited output parser.
}
void TmuxControl::reply(bool success, QByteArray result)
{
    m_watchdog.stop();
    const auto command = std::exchange(m_pending, Command::None);
    if (command==Command::ConditionalInput && success && !m_conditionalChild) {
        // if-shell -F inserts exactly one command from the chosen branch.
        // tmux emits the child's independent %begin/%end after the parent.
        m_conditionalChild=true;
        m_pending=Command::ConditionalInput;
        m_watchdog.start();
        return;
    }
    if (!success) {
        if (command == Command::Resume) {
            fail(i18n("tmux refused stream recovery. Reconnect to obtain a new screen."));
            return;
        }
        if (command == Command::Capture && m_panes.contains(m_capturePane) && flag(m_panes.value(m_capturePane).info,"copyMode")) {
            auto &pane = m_panes[m_capturePane];
            const int offset = field(pane.info,"copyScroll");
            if (offset >= 0 && offset <= 1000000) {
                pane.historyFallback = true;
                const int end = field(pane.info,"height") - 1 - offset;
                if (submit(Command::CaptureHistory, "capture-pane -p -e -S "+QByteArray::number(-offset)
                    +" -E "+QByteArray::number(end)+" -t "+scopedTarget(m_capturePane))) return;
            }
        }
        if((command==Command::Capture || command==Command::CaptureHistory) && m_panes.contains(m_capturePane) && flag(m_panes.value(m_capturePane).info,"copyMode")){
            // Older providers may not support mode-screen capture. Keep copy
            // mode navigation/cancel available without presenting a false grid.
            auto &pane=m_panes[m_capturePane];
            pane.valid=false;pane.image={};pane.text.clear();pane.replay.reset();pane.capture.clear();pane.historyReplayAvailable=false;
            Q_EMIT changed();
            nextCapture();
            return;
        }
        if (command == Command::Capture || command == Command::Input || command == Command::ConditionalInput) {
            if (command == Command::Capture && m_panes.contains(m_capturePane)) {
                auto &pane = m_panes[m_capturePane]; pane.valid = false; pane.image = {}; pane.text.clear(); pane.replay.reset(); pane.capture.clear(); pane.historyReplayAvailable=false;
            }
            // A closed pane or denied input is normal during a topology change.
            m_inputReady = false;
            disarmDirect();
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
    case Command::CaptureHistory:
        if (!applyCapture(result)) {
            if (m_panes.contains(m_capturePane)) {
                auto &pane = m_panes[m_capturePane]; pane.valid = false; pane.image = {}; pane.text.clear(); pane.replay.reset(); pane.capture.clear(); pane.historyReplayAvailable=false;
            }
        }
        nextCapture();
        break;
    case Command::Resume:
        refresh();
        break;
    case Command::ConditionalInput:
        if(result.trimmed()=="KWI_COPY_MODE_CHANGED"||result.trimmed()=="KWI_MOUSE_MODE_CHANGED"||result.trimmed()=="KWI_INPUT_MODE_CHANGED"||result.trimmed()=="KWI_KEY_MODE_CHANGED"||result.trimmed()=="KWI_PASTE_MODE_CHANGED"){
            m_inputReady=false;
            disarmDirect();
            m_status=result.trimmed()=="KWI_COPY_MODE_CHANGED"
                ?i18n("Copy mode changed before dispatch. Review the current pane.")
                :result.trimmed()=="KWI_PASTE_MODE_CHANGED" ? i18n("The foreground program stopped requesting bracketed paste. No paste was sent.")
                :result.trimmed()=="KWI_KEY_MODE_CHANGED" ? i18n("Keyboard reporting mode changed before dispatch. Unsent input was discarded.")
                :result.trimmed()=="KWI_INPUT_MODE_CHANGED" ? i18n("The pane entered another mode or disabled input before dispatch. Unsent input was discarded.")
                :i18n("The foreground program stopped requesting mouse reports. Unsent input was discarded.");
            Q_EMIT changed();
            refresh();break;
        }
        [[fallthrough]];
    case Command::Input:
        if (drainInput()) break;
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
    if (recoverStreams()) return;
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
        if ((f.size() != 16 && f.size() != 20 && f.size() != 21 && f.size() != 28 && f.size() != 29 && f.size() != 32 && f.size() != 33 && f.size() != 34) || QString::fromLatin1(f[0]) != session) return {};
        const auto window = QString::fromLatin1(f[1]), pane = QString::fromLatin1(f[2]);
        if (!validId(window,u'@') || !validId(pane,u'%') || seen.contains(pane)) return {};
        bool ok = true;
        const auto left = number(f[3],MaxDimension,ok), top = number(f[4],MaxDimension,ok);
        const auto w = number(f[5],MaxDimension,ok), h = number(f[6],200,ok);
        const auto ww = number(f[7],MaxDimension,ok), wh = number(f[8],200,ok);
        const auto active = number(f[9],1,ok), windowActive = number(f[10],1,ok);
        const auto cx = number(f[11],MaxDimension,ok), cy = number(f[12],200,ok);
        const auto cursor = number(f[13],1,ok), zoom = number(f[14],1,ok), mode = number(f[15],16,ok);
        const bool mouseStandard = f.size() >= 20 && number(f[16],1,ok);
        const bool mouseButton = f.size() >= 20 && number(f[17],1,ok);
        const bool mouseAll = f.size() >= 20 && number(f[18],1,ok);
        const bool mouseSgr = f.size() >= 20 && number(f[19],1,ok);
        const bool copyMode=f.size()>=21 && f[20]=="copy-mode";
        if(f.size()>=21 && (f[20].size()>32 || std::any_of(f[20].cbegin(),f[20].cend(),[](char c){return !(c>='a'&&c<='z') && c!='-';})))return {};
        const auto optionalNumber = [&](int index, int maximum) {
            bool valid = true;
            const auto n=number(f.value(index),maximum,valid);
            return valid?n:-1;
        };
        const bool mouseUtf8=f.size()>=28 && optionalNumber(21,1)==1;
        const int copyX=copyMode?optionalNumber(22,MaxDimension):-1;
        const int copyY=copyMode?optionalNumber(23,200):-1;
        const int copyScroll=copyMode?optionalNumber(24,1000000):-1;
        const int searchCount=copyMode?optionalNumber(25,1000000):-1;
        const int searchCurrent=copyMode?optionalNumber(26,1000000):-1;
        const int selection=copyMode?optionalNumber(27,1):-1;
        const int selectionActive=copyMode?optionalNumber(28,1):-1;
        const auto keyMode=f.value(29);
        const auto keyFormat=f.value(30);
        const auto knownMode=keyMode=="VT10x"||keyMode=="Ext 1"||keyMode=="Ext 2";
        const auto knownFormat=keyFormat=="xterm"||keyFormat=="csi-u";
        const bool inputOff=optionalNumber(31,1)==1;
        const bool graphicsPassthrough=f.value(32)=="on"||f.value(32)=="all";
        const bool bracketedPaste=optionalNumber(33,1)==1;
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
            {QStringLiteral("cursorVisible"),bool(cursor)},{QStringLiteral("inMode"),bool(mode)},
            {QStringLiteral("mouseStandard"),mouseStandard},{QStringLiteral("mouseButton"),mouseButton},
            {QStringLiteral("mouseAll"),mouseAll},{QStringLiteral("mouseSgr"),mouseSgr},{QStringLiteral("mouseUtf8"),mouseUtf8},
            {QStringLiteral("copyMode"),copyMode},{QStringLiteral("copyX"),copyX},{QStringLiteral("copyY"),copyY},
            {QStringLiteral("copyScroll"),copyScroll},{QStringLiteral("searchCount"),searchCount},{QStringLiteral("searchCurrent"),searchCurrent},
            {QStringLiteral("selection"),selection},{QStringLiteral("selectionActive"),selectionActive},
            {QStringLiteral("keyMode"),knownMode?QString::fromLatin1(keyMode):QString{}},
            {QStringLiteral("keyFormat"),knownFormat?QString::fromLatin1(keyFormat):QString{}},
            {QStringLiteral("inputOff"),inputOff},{QStringLiteral("graphicsPassthrough"),graphicsPassthrough},{QStringLiteral("bracketedPaste"),bracketedPaste}});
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
            pane.replay=previous->replay; pane.capture=previous->capture; pane.imageCount=previous->imageCount; pane.streamDirty=previous->streamDirty; pane.streamSinceCapture=previous->streamSinceCapture; pane.historyFallback=previous->historyFallback; pane.reconcileDeferred=previous->reconcileDeferred; pane.historyReplayAvailable=previous->historyReplayAvailable;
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
    if(oldWindows!=m_windows||oldPanes!=panes()) { disarmDirect(); Q_EMIT layoutChanged(); }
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
    result+="\x1b[?7h";
    return result;
}
bool TmuxControl::sameCaptureCells(const GhosttyQt::Frame &capture,const GhosttyQt::Frame &live)
{
    if(capture.rows.size()!=live.rows.size())return false;
    for(qsizetype y=0;y<capture.rows.size();++y){
        if(capture.rows[y].size()!=live.rows[y].size())return false;
        for(qsizetype x=0;x<capture.rows[y].size();++x){
            const auto &left=capture.rows[y][x],&right=live.rows[y][x];
            if(left==right)continue;
            auto normalized=right;
            // Prompt tags and whether a visually blank cell was emitted
            // as an explicit space are not represented reliably by captures.
            normalized.prompt=left.prompt;
            if(left.width==1&&right.width==1&&(left.text.isEmpty()||left.text==QLatin1String(" "))&&
                (right.text.isEmpty()||right.text==QLatin1String(" ")))normalized.text=left.text;
            if(normalized!=left)return false;
        }
    }
    return true;
}
bool TmuxControl::applyCapture(const QByteArray &data)
{
    auto it=m_panes.find(m_capturePane);
    if(it==m_panes.end())return false;
    const auto info=it->info;
    const int columns=field(info,"width"),rows=field(info,"height");
    const bool copy=flag(info,"copyMode");
    const int copyX=field(info,"copyX"),copyY=field(info,"copyY");
    const bool nativeCursor=copy && copyX>=0 && copyX<columns && copyY>=0 && copyY<rows;
    const auto bytes=styledGrid(data,columns,rows,nativeCursor?copyX:field(info,"cursorX"),
        nativeCursor?copyY:field(info,"cursorY"),copy?nativeCursor:flag(info,"cursorVisible"));
    if(bytes.isEmpty())return false;
    const auto signature=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
    auto terminal=std::make_shared<ReplayBuffer>(columns,rows,ControlPaneImageBudget);
    GhosttyQt::Frame frame, live;
    if(!terminal->isValid()||!terminal->feed(bytes)||!terminal->snapshot(frame))return false;
    const auto capturedText=terminal->historyText();
    if(copy&&it->historyReplayAvailable&&it->replay){
        GhosttyQt::Frame history;
        const int scroll=field(info,"copyScroll");
        const bool matches=scroll>=0&&it->replay->scrollFromBottom(quint64(scroll))
            &&it->replay->snapshot(history)&&sameCaptureCells(frame,history);
        if(matches)frame.images=history.images;
        const bool rendered=renderPane(*it,&frame);
        it->text=capturedText;
        it->capture=signature;
        it->streamSinceCapture=false;
        it->reconcileDeferred=false;
        it->historyFallback=!matches;
        if(rendered)Q_EMIT changed();
        return rendered;
    }
    if(!copy&&it->replay)it->replay->scrollBottom();
    if(it->valid && it->capture==signature && it->replay && !it->streamSinceCapture) return true;
    // Layout cursor metadata and capture-pane are distinct provider queries.
    // They can describe different instants while an application is writing.
    // A live image cannot be recovered from a text capture, so do not erase
    // it because that earlier cursor sample differs from an otherwise equal
    // live grid. Copy mode must always honor its authoritative capture.
    const bool hasLive=it->replay&&!flag(info,"inMode")&&it->replay->snapshot(live);
    const bool graphicState=hasLive&&(!live.images.isEmpty()||it->replay->pendingTmuxGraphic());
    const bool cellsMatch=hasLive&&sameCaptureCells(frame,live);
    const bool keepStream=it->historyReplayAvailable&&cellsMatch
        &&(graphicState||(frame.cursor==live.cursor&&frame.cursorVisible==live.cursorVisible));
    // A capture can also race a fragmented passthrough packet or fresh output.
    // Defer at most one reconciliation cycle, then recover from a persistent
    // mismatch. Never invent image pixels or carry them onto a changed grid.
    if(!keepStream&&graphicState&&!it->reconcileDeferred&&
        (it->streamSinceCapture||it->replay->pendingTmuxGraphic())){
        it->reconcileDeferred=true;
        const bool rendered=renderPane(*it,&live);
        if(rendered)Q_EMIT changed();
        return rendered;
    }
    it->reconcileDeferred=false;
    if(!keepStream){it->replay=std::move(terminal);it->historyReplayAvailable=!copy&&!flag(info,"inMode");}
    it->capture=signature;
    it->streamSinceCapture=false;
    // Reuse the inspected frame; snapshot() itself traverses the viewport.
    const bool rendered=renderPane(*it,keepStream?&live:&frame);
    if(rendered)Q_EMIT changed();
    return rendered;
}
bool TmuxControl::renderPane(Pane &pane,const GhosttyQt::Frame *captured)
{
    GhosttyQt::Frame frame;
    if(!pane.replay||(!captured&&!pane.replay->snapshot(frame)))return false;
    const auto &rendered=captured?*captured:frame;
    auto image=renderSharedFrame(rendered);
    if(image.isNull())return false;
    pane.image=std::move(image);pane.imageCount=int(rendered.images.size());
    pane.text=pane.replay->historyText().right(65536);
    pane.valid=true;
    pane.streamDirty=false;
    return true;
}
QByteArray TmuxControl::decodeOutput(const QByteArray &escaped,bool *ok)
{
    *ok=false;
    if(escaped.size()>MaxReply)return {};
    QByteArray bytes;
    bytes.reserve(escaped.size());
    for(qsizetype i=0;i<escaped.size();++i){
        const auto c=static_cast<unsigned char>(escaped[i]);
        if(c=='\\'){
            if(i+3>=escaped.size())return {};
            int value=0;
            for(int j=1;j<=3;++j){
                const auto digit=escaped[i+j];
                if(digit<'0'||digit>'7')return {};
                value=value*8+digit-'0';
            }
            if(value>255)return {};
            bytes.append(char(value));i+=3;
        }else{
            if(c<32)return {};
            bytes.append(char(c));
        }
    }
    *ok=true;
    return bytes;
}
QByteArray TmuxControl::extendedOutput(const QByteArray &record)
{
    if(record.size()>MaxReply)return {};
    const auto split=record.indexOf(" : ");
    if(split<0)return {};
    const auto fields=record.left(split).split(' ');
    if(fields.size()<2 || fields.size()>32 || !validId(QString::fromLatin1(fields[0]),u'%'))return {};
    bool ageOk=false;
    const auto age=fields[1].toULongLong(&ageOk);
    if(!ageOk || fields[1].isEmpty() || fields[1].size()>20 || age>86400000ULL)return {};
    return fields[0]+" "+record.mid(split+3);
}
void TmuxControl::invalidateStream(const QString &id)
{
    auto it=m_panes.find(id);
    if(it!=m_panes.end()){
        it->valid=false;it->image={};it->text.clear();it->replay.reset();it->capture.clear();
        it->streamDirty=false;it->streamSinceCapture=false;it->reconcileDeferred=false;it->historyReplayAvailable=false;
    }
    m_layoutDirty=true;m_inputReady=false;disarmDirect();
    m_status=i18n("Recovering a paused tmux stream. Input is disabled until a fresh capture.");
    Q_EMIT changed();
}
bool TmuxControl::recoverStreams()
{
    if(m_pausedPanes.isEmpty())return false;
    const auto id=m_pausedPanes.takeFirst();
    return submit(Command::Resume,"refresh-client -A '"+id.toLatin1()+":continue'");
}
void TmuxControl::streamOutput(const QByteArray &data)
{
    const auto space=data.indexOf(' ');
    if(space<0)return;
    const auto id=QString::fromLatin1(data.left(space));
    if(!validId(id,u'%'))return;
    auto it=m_panes.find(id);
    if(it==m_panes.end() || itemId(it->info,"window")!=m_selectedWindow || !it->replay || !it->valid)return;
    bool ok=false;
    const auto bytes=decodeOutput(data.mid(space+1),&ok);
    if(!ok || !it->replay->feedTmux(bytes,flag(it->info,"graphicsPassthrough"))){
        it->replay.reset();it->capture.clear();it->valid=false;it->image={};it->text.clear();it->historyReplayAvailable=false;
        disarmDirect();
        Q_EMIT changed();
        return;
    }
    it->streamDirty=true;it->streamSinceCapture=true;
    if(!m_repaint.isActive())m_repaint.start();
}
void TmuxControl::repaintStreams()
{
    bool repainted=false;
    for(auto &pane:m_panes){
        if(!pane.streamDirty)continue;
        if(flag(pane.info,"inMode"))continue;
        repainted=true;
        if(!renderPane(pane)){pane.valid=false;pane.replay.reset();pane.capture.clear();pane.image={};pane.text.clear();pane.streamDirty=false;pane.historyReplayAvailable=false;}
    }
    // Each view reads the pane image on changed(); coalesce notifications
    // across the selected window rather than re-running every binding per pane.
    if(repainted)Q_EMIT changed();
}

void TmuxControl::nextCapture()
{
    if(m_captureQueue.isEmpty()){finishCycle();return;}
    m_capturePane=m_captureQueue.takeFirst();
    if(!m_panes.contains(m_capturePane)||!validId(m_capturePane,u'%')){finishCycle();return;}
    auto &pane=m_panes[m_capturePane];
    const bool copy=flag(pane.info,"copyMode");
    pane.historyFallback=false;
    submit(Command::Capture,QByteArray(copy?"capture-pane -p -e -M -t ":"capture-pane -p -e -t ")+scopedTarget(m_capturePane));
}
void TmuxControl::finishCycle()
{
    m_capturePane.clear();
    if (m_cycleWindow != m_selectedWindow || m_layoutDirty || !m_pausedPanes.isEmpty()) { refresh(); return; }
    m_inputReady=true;
    if (drainInput()) return;
    m_status=i18n("Connected. Live pane output is reconciled with tmux screen captures; other clients are not resized.");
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
        info.remove(QStringLiteral("mouseStandard"));info.remove(QStringLiteral("mouseButton"));info.remove(QStringLiteral("mouseAll"));info.remove(QStringLiteral("mouseSgr"));info.remove(QStringLiteral("mouseUtf8"));
        for (const auto *key : {"copyX","copyY","copyScroll","searchCount","searchCurrent","selection","selectionActive","keyMode","keyFormat","inputOff","graphicsPassthrough","bracketedPaste"})
            info.remove(QString::fromLatin1(key));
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
        disarmDirect();
        m_selectedWindow=id;m_selectedPane.clear();m_inputReady=false;
        for(auto &pane:m_panes){pane.image={};pane.text.clear();pane.valid=false;pane.replay.reset();pane.capture.clear();pane.historyReplayAvailable=false;}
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
    disarmDirect();
    m_selectedPane=id;Q_EMIT selectionChanged();Q_EMIT changed();return true;
}
bool TmuxControl::targetValid(const QString &id) const
{
    const auto it=m_panes.constFind(id);
    return m_active&&m_attached&&m_writable&&m_inputReady&&!busy()&&validId(id,u'%')&&id==m_selectedPane&&
        it!=m_panes.cend()&&it->valid&&!flag(it->info,"inMode")&&!flag(it->info,"inputOff")&&itemId(it->info,"window")==m_selectedWindow;
}
bool TmuxControl::copyMode() const {return flag(m_panes.value(m_selectedPane).info,"copyMode");}
QVariantMap TmuxControl::copyState() const
{
    const auto it=m_panes.constFind(m_selectedPane);
    if(it==m_panes.cend()||!flag(it->info,"copyMode"))return {};
    QVariantMap state;
    for(const auto *key:{"copyX","copyY","copyScroll","searchCount","searchCurrent","selection","selectionActive"})
        state.insert(QString::fromLatin1(key),field(it->info,key));
    state.insert(QStringLiteral("historyFallback"),it->historyFallback);
    state.insert(QStringLiteral("screenAvailable"),it->valid);
    return state;
}
QVariantMap TmuxControl::inputCapabilities() const
{
    const auto it=m_panes.constFind(m_selectedPane);
    if(it==m_panes.cend())return {};
    return {{QStringLiteral("keyMode"),it->info.value(QStringLiteral("keyMode"))},
        {QStringLiteral("keyFormat"),it->info.value(QStringLiteral("keyFormat"))},
        {QStringLiteral("inputOff"),flag(it->info,"inputOff")},
        {QStringLiteral("graphicsPassthrough"),flag(it->info,"graphicsPassthrough")},
        {QStringLiteral("bracketedPaste"),flag(it->info,"bracketedPaste")},
        {QStringLiteral("imageCount"),it->valid?it->imageCount:0}};
}
bool TmuxControl::submitCopyAction(QByteArray command,bool enter)
{
    if(command.isEmpty())return false;
    const auto predicate=enter?"#{==:#{pane_in_mode},0}":"#{==:#{pane_mode},copy-mode}";
    m_inputReady=false;m_poll.stop();
    return submit(Command::ConditionalInput,"if-shell -F -t "+scopedTarget(m_selectedPane)+" '"+predicate
        +"' { "+command+" } { display-message -p KWI_COPY_MODE_CHANGED }");
}
bool TmuxControl::copyModeAction(const QString &action,bool confirmed)
{
    if(!confirmed || !m_active || !m_writable || !m_inputReady || busy() || directInput() ||
       !validId(m_selectedPane,u'%') || !m_panes.contains(m_selectedPane))return false;
    const auto &pane=m_panes[m_selectedPane];
    if((!pane.valid&&!copyMode()) || itemId(pane.info,"window")!=m_selectedWindow)return false;
    if(action==QStringLiteral("enter")&&!flag(pane.info,"inMode"))
        return submitCopyAction("copy-mode -t "+scopedTarget(m_selectedPane),true);
    if(!copyMode())return false;
    static const QSet<QString> actions{QStringLiteral("page-up"),QStringLiteral("page-down"),QStringLiteral("cursor-up"),
        QStringLiteral("cursor-down"),QStringLiteral("cursor-left"),QStringLiteral("cursor-right"),QStringLiteral("history-top"),
        QStringLiteral("history-bottom"),QStringLiteral("cancel"),QStringLiteral("search-again"),QStringLiteral("search-reverse"),
        QStringLiteral("begin-selection"),QStringLiteral("clear-selection"),QStringLiteral("rectangle-toggle"),
        QStringLiteral("start-of-line"),QStringLiteral("end-of-line")};
    if (action==QStringLiteral("copy-selection")) {
        if(field(pane.info,"selection")!=1)return false;
        // User reviewed a server-side paste buffer; never set the system clipboard.
        return submitCopyAction("send-keys -X -t "+scopedTarget(m_selectedPane)+" copy-selection-no-clear -C");
    }
    return actions.contains(action) && submitCopyAction("send-keys -X -t "+scopedTarget(m_selectedPane)+" "+action.toLatin1());
}
bool TmuxControl::copyModeSearch(const QString &query,bool backwards,bool regularExpression,bool confirmed)
{
    if(!confirmed || !copyMode() || !m_active || !m_writable || !m_inputReady || busy() || directInput())return false;
    auto command=searchInputCommand(m_selectedPane,query,backwards,regularExpression);
    if(command.isEmpty())return false;
    command.replace(QByteArray("-t "+m_selectedPane.toLatin1()+" "),QByteArray("-t "+scopedTarget(m_selectedPane)+" "));
    return submitCopyAction(command);
}
bool TmuxControl::canSend() const{return !directInput() && targetValid(m_selectedPane);}
bool TmuxControl::armDirect(bool confirmed)
{
    if(!confirmed || !targetValid(m_selectedPane))return false;
    m_directPane=m_selectedPane;
    Q_EMIT changed();
    return true;
}
void TmuxControl::disarmDirect()
{
    if(m_directPane.isEmpty() && m_inputQueue.isEmpty())return;
    m_directPane.clear();
    m_inputQueue.clear();
    Q_EMIT changed();
}
bool TmuxControl::directTarget(const QString &id) const
{
    const auto it=m_panes.constFind(id);
    return m_active && m_attached && m_writable && !m_layoutDirty && id==m_directPane && id==m_selectedPane
        && validId(id,u'%') && it!=m_panes.cend() && it->valid && !flag(it->info,"inMode") && !flag(it->info,"inputOff") && itemId(it->info,"window")==m_selectedWindow;
}
bool TmuxControl::queueInput(const QString &id,QByteArray command)
{
    if(!directTarget(id)||command.isEmpty())return false;
    if(m_inputQueue.size()>=128){
        disarmDirect();m_status=i18n("Input queue filled. Unsent input was discarded; review the pane before resuming.");Q_EMIT changed();return false;
    }
    const QByteArray original=QByteArray("-t ")+id.toLatin1()+" ";
    const QByteArray scoped=QByteArray("-t ")+scopedTarget(id)+" ";
    command.replace(original,scoped);
    if(!command.startsWith("if-shell -F "))command=guardedInput(id,command);
    m_inputQueue.enqueue(std::move(command));
    if(!busy())drainInput();
    return true;
}
QByteArray TmuxControl::guardedInput(const QString &id,const QByteArray &command) const
{
    // Polls can become stale between UI review and actual server dispatch.
    // A key or literal paste must never turn into a copy-mode action.
    return "if-shell -F -t "+scopedTarget(id)+" '#{&&:#{==:#{pane_in_mode},0},#{!=:#{pane_input_off},1}}' { "+command+
        " } { display-message -p KWI_INPUT_MODE_CHANGED }";
}
bool TmuxControl::drainInput()
{
    if(m_inputQueue.isEmpty())return false;
    if(!directTarget(m_directPane)){disarmDirect();return false;}
    if(busy())return false;
    m_poll.stop();
    const auto command=m_inputQueue.dequeue();
    return submit(command.startsWith("if-shell -F ")?Command::ConditionalInput:Command::Input,command);
}
bool TmuxControl::directText(const QString &id,const QString &text)
{
    return queueInput(id,literalInputCommand(id,text));
}
QByteArray TmuxControl::extendedKeyReport(int scalar,Qt::KeyboardModifiers modifiers,const QString &format)
{
    if(scalar<32||scalar>126||modifiers.testFlag(Qt::MetaModifier)||modifiers.testFlag(Qt::KeypadModifier))return {};
    const int code=1+(modifiers.testFlag(Qt::ShiftModifier)?1:0)+(modifiers.testFlag(Qt::AltModifier)?2:0)+(modifiers.testFlag(Qt::ControlModifier)?4:0);
    if(code==1)return {};
    if(format==QStringLiteral("csi-u"))return "\x1b["+QByteArray::number(scalar)+";"+QByteArray::number(code)+"u";
    if(format==QStringLiteral("xterm"))return "\x1b[27;"+QByteArray::number(code)+";"+QByteArray::number(scalar)+"~";
    return {};
}
bool TmuxControl::directKey(const QString &id,const QKeyEvent &event)
{
    if(!directTarget(id))return false;
    const auto modifiers=event.modifiers();
    // Reject before the literal/IME path; do not leak Meta-modified text.
    if(modifiers.testFlag(Qt::MetaModifier))return false;
    QByteArray key;
    if(modifiers.testFlag(Qt::GroupSwitchModifier) ||
       ((modifiers&(Qt::ControlModifier|Qt::AltModifier))==(Qt::ControlModifier|Qt::AltModifier)
        && !event.text().isEmpty() && event.text().front().unicode()>=0x80))
        return directText(id,event.text());
    const auto info=m_panes.value(id).info;
    const auto mode=itemId(info,"keyMode");
    const auto format=itemId(info,"keyFormat");
    const auto target=scopedTarget(id);
    const auto guardedRaw=[&](QByteArray bytes,const QByteArray &predicate){
        if(bytes.isEmpty())return false;
        QByteArray command="send-keys -H -t "+target;
        for(const auto byte:bytes)command+=' '+QByteArray::number(static_cast<unsigned char>(byte),16).rightJustified(2,'0');
        return queueInput(id,"if-shell -F -t "+target+" '#{&&:#{&&:#{==:#{pane_in_mode},0},#{!=:#{pane_input_off},1}},"+
            predicate+"}' { "+command+" } { display-message -p KWI_KEY_MODE_CHANGED }");
    };
    if(mode==QStringLiteral("Ext 2")&&!modifiers.testFlag(Qt::KeypadModifier)&&
       event.key()>=Qt::Key_Space&&event.key()<=Qt::Key_AsciiTilde&&
       bool(modifiers&(Qt::ControlModifier|Qt::AltModifier|Qt::ShiftModifier))){
        // Qt reports letter enums in upper case even for an unshifted key.
        // tmux named-key parsing does not necessarily apply the physical
        // shifted character transformation. Encode the reviewed printable
        // key directly, using the foreground application's negotiated mode.
        int scalar=event.key();
        if(scalar>=Qt::Key_A&&scalar<=Qt::Key_Z&&!modifiers.testFlag(Qt::ShiftModifier))scalar+='a'-'A';
        if(event.text().size()==1&&event.text().front().unicode()>=32&&event.text().front().unicode()<=126)
            scalar=event.text().front().unicode();
        const auto bytes=extendedKeyReport(scalar,modifiers,format);
        const QByteArray predicate="#{&&:#{==:#{pane_key_mode},Ext 2},#{==:#{extended-keys-format},"+format.toLatin1()+"}}";
        return guardedRaw(bytes,predicate);
    }
    if(modifiers.testFlag(Qt::KeypadModifier)){
        if(event.key()>=Qt::Key_0&&event.key()<=Qt::Key_9)key="KP"+QByteArray::number(event.key()-Qt::Key_0);
        else if(event.key()==Qt::Key_Enter||event.key()==Qt::Key_Return)key="KPEnter";
        else if(event.key()==Qt::Key_Plus)key="KP+";
        else if(event.key()==Qt::Key_Minus)key="KP-";
        else if(event.key()==Qt::Key_Asterisk)key="KP*";
        else if(event.key()==Qt::Key_Slash)key="KP/";
        else if(event.key()==Qt::Key_Period)key="KP.";
    }
    if(key.isEmpty())switch(event.key()){
    case Qt::Key_Enter: case Qt::Key_Return:key="Enter";break;
    case Qt::Key_Escape:key="Escape";break;
    case Qt::Key_Tab:case Qt::Key_Backtab:key="Tab";break;
    case Qt::Key_Backspace:key="BSpace";break;
    case Qt::Key_Delete:key="DC";break;
    case Qt::Key_Insert:key="IC";break;
    case Qt::Key_Up:key="Up";break;
    case Qt::Key_Down:key="Down";break;
    case Qt::Key_Left:key="Left";break;
    case Qt::Key_Right:key="Right";break;
    case Qt::Key_Home:key="Home";break;
    case Qt::Key_End:key="End";break;
    case Qt::Key_PageUp:key="PageUp";break;
    case Qt::Key_PageDown:key="PageDown";break;
    default:
        if(event.key()>=Qt::Key_F1 && event.key()<=Qt::Key_F12)
            key="F"+QByteArray::number(event.key()-Qt::Key_F1+1);
        else if(event.key()>=Qt::Key_F13&&event.key()<=Qt::Key_F24)
            key="S-F"+QByteArray::number(event.key()-Qt::Key_F13+1);
        else if(modifiers.testFlag(Qt::ControlModifier)||modifiers.testFlag(Qt::AltModifier)){
            if(event.key()>=Qt::Key_A&&event.key()<=Qt::Key_Z)
                key=QByteArray(1,char('a'+event.key()-Qt::Key_A));
            else if(event.key()>=Qt::Key_0&&event.key()<=Qt::Key_9)key=QByteArray(1,char(event.key()));
            else if(event.key()==Qt::Key_Space)key="Space";
            else if(event.key()>=Qt::Key_Exclam&&event.key()<=Qt::Key_AsciiTilde)
                key=QByteArray(1,char(event.key()));
        }else return directText(id,event.text());
    }
    if(key.isEmpty() || modifiers.testFlag(Qt::MetaModifier))return false;
    // Names are generated solely from Qt's finite key enum, never typed
    // strings. Quote backslash specially as a tmux octal escape.
    if(key=="\\"&&modifiers==Qt::ControlModifier)
        return guardedRaw(QByteArray(1,char(0x1c)),"#{!=:#{pane_key_mode},Ext 2}");
    if((modifiers.testFlag(Qt::ShiftModifier)||event.key()==Qt::Key_Backtab)&&!key.startsWith("S-"))key="S-"+key;
    if(modifiers.testFlag(Qt::AltModifier))key="M-"+key;
    if(modifiers.testFlag(Qt::ControlModifier))key="C-"+key;
    // Encode the complete generated key name as one octal-quoted
    // argument. Punctuation such as ;, $, # and quotes must never become
    // control-mode syntax, including inside the guarded command block.
    QByteArray quoted="\"";
    for(const auto byte:key)quoted+='\\'+QByteArray::number(static_cast<unsigned char>(byte),8).rightJustified(3,'0');
    quoted+='\"';
    return queueInput(id,"send-keys -t "+id.toLatin1()+" -- "+quoted);
}
bool TmuxControl::directMouse(const QString &id,QPointF position,Qt::MouseButton button,Qt::MouseButtons buttons,
    Qt::KeyboardModifiers modifiers,int action,int wheel,bool horizontal)
{
    if(!directTarget(id)||!std::isfinite(position.x())||!std::isfinite(position.y())||action<0||action>2)return false;
    const auto info=m_panes.value(id).info;
    const bool sgr=flag(info,"mouseSgr"),utf8=flag(info,"mouseUtf8");
    if(flag(info,"inMode") || !(flag(info,"mouseStandard")||flag(info,"mouseButton")||flag(info,"mouseAll")))return false;
    if(action==2 && !(flag(info,"mouseAll")||(flag(info,"mouseButton")&&buttons!=Qt::NoButton)))return false;
    if(action==2)button=buttons.testFlag(Qt::LeftButton)?Qt::LeftButton:buttons.testFlag(Qt::MiddleButton)?Qt::MiddleButton:
                           buttons.testFlag(Qt::RightButton)?Qt::RightButton:Qt::NoButton;
    int code=button==Qt::LeftButton?0:button==Qt::MiddleButton?1:button==Qt::RightButton?2:3;
    if(wheel)code=wheelButton(wheel,horizontal);
    else if(action==2)code+=32;
    if(modifiers.testFlag(Qt::ShiftModifier))code+=4;
    if(modifiers.testFlag(Qt::AltModifier))code+=8;
    if(modifiers.testFlag(Qt::ControlModifier))code+=16;
    const int x=qBound(1,int(qBound(0.0,position.x(),1.0)*field(info,"width"))+1,field(info,"width"));
    const int y=qBound(1,int(qBound(0.0,position.y(),1.0)*field(info,"height"))+1,field(info,"height"));
    const auto report=mouseReport(code,x,y,action==1,sgr,utf8);
    if(report.isEmpty())return false;
    QByteArray command="send-keys -H -t "+id.toLatin1()+" ";
    for(const auto c:report)command+=QByteArray::number(static_cast<unsigned char>(c),16)+" ";
    // Re-check server mode atomically with dispatch, not just the last UI
    // poll; a program may have exited or disabled tracking in the meantime.
    command=command.trimmed();
    const QByteArray protocol=sgr?"#{mouse_sgr_flag}":utf8?"#{&&:#{==:#{mouse_sgr_flag},0},#{mouse_utf8_flag}}"
        :"#{&&:#{==:#{mouse_sgr_flag},0},#{==:#{mouse_utf8_flag},0}}";
    const QByteArray motion=action==2?(buttons!=Qt::NoButton?"#{||:#{mouse_all_flag},#{mouse_button_flag}}":"#{mouse_all_flag}"):"#{mouse_any_flag}";
    return queueInput(id,"if-shell -F -t "+id.toLatin1()+" '#{&&:#{&&:#{==:#{pane_in_mode},0},#{!=:#{pane_input_off},1}},#{&&:"+protocol+","+motion+"}}' { "+command+" } { display-message -p KWI_MOUSE_MODE_CHANGED }");
}
int TmuxControl::wheelButton(int delta,bool horizontal)
{
    return delta==0?-1:(horizontal?(delta>0?66:67):(delta>0?64:65));
}
QByteArray TmuxControl::mouseReport(int code,int x,int y,bool release,bool sgr,bool utf8)
{
    if(code<0||code>127||x<1||y<1||x>MaxDimension||y>200)return {};
    if(sgr)return "\x1b[<"+QByteArray::number(code)+";"+QByteArray::number(x)+";"+QByteArray::number(y)+(release?"m":"M");
    if(release)code=(code&~3)|3;
    if(!utf8 && (x>223||y>223))return {}; // classic single-byte coordinates cannot wrap
    if(!utf8)return QByteArray("\x1b[M")+char(code+32)+char(x+32)+char(y+32);
    const char32_t scalars[]{char32_t(code+32),char32_t(x+32),char32_t(y+32)};
    return QByteArray("\x1b[M")+QString::fromUcs4(scalars,3).toUtf8();
}
QByteArray TmuxControl::searchInputCommand(const QString &paneId,const QString &query,bool backwards,bool regularExpression)
{
    // Reuse the literal argument encoder; no tmux format expansion (-F)
    // or user-entered command names are enabled for search text.
    if (query.size()>256 || (regularExpression && query.size()>128))return {};
    const auto literal=literalInputCommand(paneId,query);
    if(literal.isEmpty())return {};
    const auto offset=literal.indexOf(" -- ");
    if(offset<0)return {};
    const QByteArray action=backwards?(regularExpression?"search-backward":"search-backward-text")
        :(regularExpression?"search-forward":"search-forward-text");
    return "send-keys -X -t "+paneId.toLatin1()+" "+action+" "+literal.mid(offset+4);
}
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
namespace {
QByteArray checkedPaste(const QString &text)
{
    // Preserve exact LF/TAB text. Reject ESC, CR, C1, NUL and format/bidi
    // controls, so the payload cannot terminate its own bracketed paste.
    if(text.isEmpty()||text.size()>2048||std::any_of(text.cbegin(),text.cend(),[](QChar c){
        return (c.category()==QChar::Other_Control&&c!=u'\n'&&c!=u'\t')||c.category()==QChar::Other_Format||
            c.category()==QChar::Separator_Line||c.category()==QChar::Separator_Paragraph;
    }))return {};
    const auto bytes=text.toUtf8();
    if(bytes.size()>2048||QString::fromUtf8(bytes)!=text)return {};
    return bytes;
}
}
int TmuxControl::pasteByteCount(const QString &text) const
{
    return int(checkedPaste(text).size());
}
QByteArray TmuxControl::pasteInputCommand(const QString &paneId,const QString &text)
{
    if(!validId(paneId,u'%'))return {};
    const auto payload=checkedPaste(text);
    if(payload.isEmpty())return {};
    // Do not use the server-global paste buffer or quote shell input.
    // Hex octets are finite, validated arguments to one local tmux command.
    const QByteArray bytes=QByteArray("\x1b[200~")+payload+"\x1b[201~";
    QByteArray command="send-keys -H -t "+paneId.toLatin1()+" ";
    command.reserve(command.size()+3*bytes.size());
    for(const auto byte:bytes)command+=QByteArray::number(static_cast<unsigned char>(byte),16).rightJustified(2,'0')+' ';
    command.chop(1);
    return command;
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
    if(!confirmed||directInput()||!targetValid(paneId))return false;
    auto command=literalInputCommand(paneId,text);
    if(command.isEmpty())return false;
    const QByteArray original = QByteArray("-t ")+paneId.toLatin1()+" ";
    const QByteArray scoped = QByteArray("-t ")+scopedTarget(paneId)+" ";
    command.replace(original, scoped);
    m_inputReady=false;m_poll.stop();return submit(Command::ConditionalInput,guardedInput(paneId,command));
}
bool TmuxControl::pasteText(const QString &paneId,const QString &text,bool confirmed)
{
    if(!confirmed||directInput()||!targetValid(paneId)||!flag(m_panes.value(paneId).info,"bracketedPaste"))return false;
    auto command=pasteInputCommand(paneId,text);
    if(command.isEmpty())return false;
    const auto target=scopedTarget(paneId);
    const QByteArray original=QByteArray("-t ")+paneId.toLatin1()+" ";
    const QByteArray scoped=QByteArray("-t ")+target+" ";
    command.replace(original,scoped);
    m_inputReady=false;m_poll.stop();
    // Recheck the live server mode at dispatch. Never degrade a multiline
    // paste into unbracketed typing or an implicit Enter.
    return submit(Command::ConditionalInput,"if-shell -F -t "+target+
        " '#{&&:#{&&:#{==:#{pane_in_mode},0},#{!=:#{pane_input_off},1}},#{bracket_paste_flag}}' { "+
        command+" } { display-message -p KWI_PASTE_MODE_CHANGED }");
}
bool TmuxControl::sendKey(const QString &paneId,const QString &key,bool confirmed)
{
    if(!confirmed||directInput()||!targetValid(paneId))return false;
    auto command=keyInputCommand(paneId,key);
    if(command.isEmpty())return false;
    const QByteArray original = QByteArray("-t ")+paneId.toLatin1()+" ";
    const QByteArray scoped = QByteArray("-t ")+scopedTarget(paneId)+" ";
    command.replace(original, scoped);
    m_inputReady=false;m_poll.stop();return submit(Command::ConditionalInput,guardedInput(paneId,command));
}
}
