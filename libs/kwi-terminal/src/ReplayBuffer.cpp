// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "ReplayBuffer.h"
#include <Terminal.h>
#include <QSet>
#include <algorithm>

namespace Kwi
{
namespace {
constexpr qsizetype MaxTmuxGraphicPacket=1024*1024;
const QByteArray TmuxPrefix("\x1bPtmux;");

// The control workspace cannot authorize clipboard, file, or arbitrary
// passthrough escapes. Accept exactly one inline Kitty APC packet, never
// a wrapped chain of controls, and keep tmux's authoritative cursor intact.
QByteArray directGraphic(const QByteArray &payload)
{
    if(!payload.startsWith("\x1b_G")||!payload.endsWith("\x1b\\")||payload.size()<5)return {};
    const auto body=payload.mid(3,payload.size()-5);
    const auto separator=body.indexOf(';');
    const auto header=separator<0?body:body.left(separator);
    const auto data=separator<0?QByteArray{}:body.mid(separator+1);
    if(header.size()>1024||std::any_of(data.cbegin(),data.cend(),[](char c){
        return !((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='+'||c=='/'||c=='=');
    }))return {};
    QList<QByteArray> fields;
    QSet<char> keys;
    bool place=false;
    if(!header.isEmpty())for(const auto &field:header.split(',')){
        if(field.size()<3||field[1]!='='||!((field[0]>='A'&&field[0]<='Z')||(field[0]>='a'&&field[0]<='z'))||
            keys.contains(field[0])||std::any_of(field.cbegin()+2,field.cend(),[](char c){
                return !((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='+');
            }))return {};
        keys.insert(field[0]);
        if(field[0]=='t'&&field!="t=d")return {}; // no file, temporary file or shared memory transport
        if(field=="a=T"||field=="a=p")place=true;
        fields.append(field);
    }
    if(place){
        fields.removeIf([](const QByteArray &field){return field.startsWith("C=");});
        fields.append(QByteArray("C=1"));
    }
    // A payload without ';' is a valid command-only APC (e.g. deletion).
    QByteArray result("\x1b_G");
    for(const auto &field:fields){
        if(result.size()>3)result+=',';
        result+=field;
    }
    if(separator>=0)result+=';'+data;
    return result+"\x1b\\";
}
}

ReplayBuffer::ReplayBuffer(int columns, int rows, size_t maxImageBytes)
    : m_terminal(std::make_unique<GhosttyQt::Terminal>(columns, rows, 256))
{
    // No clipboard write handler, PTY, notification forwarding or links.
    if(maxImageBytes&&m_terminal->isValid())m_terminal->setImageStorageLimit(maxImageBytes);
}

ReplayBuffer::~ReplayBuffer() = default;
bool ReplayBuffer::isValid() const { return m_terminal->isValid(); }
bool ReplayBuffer::feed(QByteArrayView bytes) { return m_terminal->feed(bytes); }
bool ReplayBuffer::feedTmux(QByteArrayView bytes,bool allowGraphics)
{
    // Most text/SGR streams contain no DCS candidate. Avoid a second
    // byte-by-byte copy on that hot path, holding at most one trailing ESC.
    if(!m_tmuxWrapped&&m_tmuxCandidate.isEmpty()&&!bytes.contains(QByteArrayView("\x1bP",2))){
        if(bytes.endsWith('\x1b')){
            m_tmuxCandidate="\x1b";
            bytes=bytes.first(bytes.size()-1);
        }
        return bytes.isEmpty()||m_terminal->feed(bytes);
    }
    if(m_tmuxWrapped&&!allowGraphics){m_tmuxInvalid=true;m_tmuxPayload.clear();}
    QByteArray output;output.reserve(bytes.size());
    const auto appendPayload=[this](char byte){
        if(m_tmuxInvalid)return;
        if(m_tmuxPayload.size()>=MaxTmuxGraphicPacket){m_tmuxInvalid=true;m_tmuxPayload.clear();return;}
        m_tmuxPayload+=byte;
    };
    for(const char byte:bytes){
        if(m_tmuxWrapped){
            if(m_tmuxEscaped){
                m_tmuxEscaped=false;
                if(byte=='\x1b')appendPayload(byte);
                else if(byte=='\\'){
                    if(!m_tmuxInvalid)output+=directGraphic(m_tmuxPayload);
                    m_tmuxPayload.clear();m_tmuxWrapped=false;m_tmuxInvalid=false;
                }else {m_tmuxInvalid=true;m_tmuxPayload.clear();}
            }else if(byte=='\x1b')m_tmuxEscaped=true;
            else appendPayload(byte);
            continue;
        }
        if(!m_tmuxCandidate.isEmpty()){
            if(byte==TmuxPrefix[m_tmuxCandidate.size()]){
                m_tmuxCandidate+=byte;
                if(m_tmuxCandidate==TmuxPrefix){m_tmuxCandidate.clear();m_tmuxWrapped=true;m_tmuxInvalid=!allowGraphics;}
                continue;
            }
            output+=m_tmuxCandidate;m_tmuxCandidate.clear();
        }
        if(byte=='\x1b')m_tmuxCandidate+=byte;
        else output+=byte;
    }
    return output.isEmpty()||m_terminal->feed(output);
}
bool ReplayBuffer::resize(int columns, int rows) { return m_terminal->resize(columns, rows); }
void ReplayBuffer::reset() { m_tmuxCandidate.clear();m_tmuxPayload.clear();m_tmuxWrapped=m_tmuxEscaped=m_tmuxInvalid=false;m_terminal->reset(); }
QString ReplayBuffer::historyText() const { return m_terminal->historyText(); }
bool ReplayBuffer::snapshot(GhosttyQt::Frame &frame) { return m_terminal->snapshot(frame); }
}
