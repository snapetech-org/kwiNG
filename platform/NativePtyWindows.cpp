// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include "NativePty.h"
#include <algorithm>
#include <atomic>
#include <climits>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace Kwi::Platform
{
namespace {
constexpr std::size_t QueueLimit = 4 * 1024 * 1024;
constexpr DWORD Chunk = 32768;
using CreateConsole = HRESULT(WINAPI *)(COORD,HANDLE,HANDLE,DWORD,HPCON *);
using ResizeConsole = HRESULT(WINAPI *)(HPCON,COORD);
using CloseConsole = void(WINAPI *)(HPCON);
struct Api {
    CreateConsole create{};
    ResizeConsole resize{};
    CloseConsole close{};
    Api() {
        auto kernel = GetModuleHandleW(L"kernel32.dll");
        create = reinterpret_cast<CreateConsole>(GetProcAddress(kernel, "CreatePseudoConsole"));
        resize = reinterpret_cast<ResizeConsole>(GetProcAddress(kernel, "ResizePseudoConsole"));
        close = reinterpret_cast<CloseConsole>(GetProcAddress(kernel, "ClosePseudoConsole"));
    }
    bool valid() const { return create && resize && close; }
};
const Api &api() { static const Api value; return value; }
void release(HANDLE &handle) { if (handle && handle != INVALID_HANDLE_VALUE) CloseHandle(handle); handle = nullptr; }
COORD grid(int columns, int rows) { return {static_cast<SHORT>(std::clamp(columns,1,32767)), static_cast<SHORT>(std::clamp(rows,1,32767))}; }
std::string errorCode(const char *action, DWORD code = GetLastError()) { return std::string(action) + " (Windows error " + std::to_string(code) + ")"; }
bool wide(const std::string &text, std::wstring &out) {
    if (text.find('\0') != std::string::npos || text.size() > INT_MAX) return false;
    if (text.empty()) { out.clear(); return true; }
    const auto size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (!size) return false;
    out.resize(size);
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), out.data(), size) == size;
}
bool absolute(const std::wstring &s) {
    return s.size() >= 3 && ((s[1] == L':' && (s[2] == L'\\' || s[2] == L'/'))
        || (s[0] == L'\\' && s[1] == L'\\'));
}
}
struct NativePty::Impl {
    HANDLE input{}, output{}, process{}, job{};
    HPCON console{};
    DWORD pid{};
    std::mutex mutex;
    std::condition_variable cv;
    std::string pending, received;
    std::thread reader, writer, cleanup;
    std::atomic_bool stopping{}, discard{}, readerDone{}, writerDone{}, cleanupDone{};
    bool observedExit{}, forced{}, failed{}, started{};
    DWORD code{};
    void readLoop() {
        char buffer[Chunk];
        for (;;) {
            DWORD count{};
            if (!ReadFile(output, buffer, sizeof(buffer), &count, nullptr) || !count) break;
            std::unique_lock lock(mutex);
            cv.wait(lock, [&] { return discard || received.size() + count <= QueueLimit; });
            if (!discard) received.append(buffer, count);
        }
        readerDone = true; cv.notify_all();
    }
    void writeLoop() {
        for (;;) {
            std::string chunk;
            {
                std::unique_lock lock(mutex);
                cv.wait(lock, [&] { return stopping || !pending.empty(); });
                if (stopping) break;
                const auto count = std::min<std::size_t>(pending.size(), Chunk);
                chunk = pending.substr(0, count);
                pending.erase(0, count);
            }
            std::size_t offset = 0;
            while (!stopping && offset < chunk.size()) {
                DWORD written{};
                if (!WriteFile(input, chunk.data()+offset, static_cast<DWORD>(chunk.size()-offset), &written, nullptr) || !written) {
                    writerDone = true; return;
                }
                offset += written;
            }
        }
        writerDone = true;
    }
    void shutdown(bool force) {
        if (force) {
            forced = true; discard = true;
            { std::lock_guard lock(mutex); received.clear(); }
        }
        cv.notify_all();
        if (stopping.exchange(true)) return;
        cv.notify_all();
        if (writer.joinable()) CancelSynchronousIo(writer.native_handle());
        // Kill only the owned process tree. On ordinary child exit, also release
        // descendants before closing the pseudoconsole. Keep the reader draining
        // while ClosePseudoConsole runs (required by older Windows versions).
        if (job) TerminateJobObject(job, force ? 1 : 0);
        const auto handle = console; console = nullptr;
        cleanup = std::thread([this, handle] {
            if (handle) api().close(handle);
            if (writer.joinable()) writer.join();
            release(input);
            cleanupDone = true;
        });
    }
    ~Impl() {
        if (started) {
            shutdown(true);
            if (cleanup.joinable()) cleanup.join();
            if (reader.joinable()) {
                CancelSynchronousIo(reader.native_handle());
                reader.join();
            }
        } else {
            // Failed setup: no reader exists yet; close the output end first.
            release(output);
            if (console) api().close(console);
        }
        release(input); release(output); release(process); release(job);
    }
};
NativePty::NativePty() : d(std::make_unique<Impl>()) {}
NativePty::~NativePty() = default;
bool NativePty::supported() { return api().valid(); }
bool NativePty::start(const Launch &launch, int columns, int rows, std::string &error)
{
    if (!supported()) { error = "ConPTY requires Windows 10 version 1809 or later."; return false; }
    if (d->started || d->console || d->job) { error = "A NativePty object owns one child."; return false; }
    std::wstring executable, directory;
    if (!wide(launch.executable, executable) || !absolute(executable)
        || !wide(launch.directory, directory) || (!directory.empty() && !absolute(directory))) {
        error = "Expected valid absolute UTF-8 executable and directory."; return false;
    }
    auto line = quoteWindowsArgument(executable);
    for (const auto &arg : launch.arguments) {
        std::wstring value;
        if (!wide(arg,value)) { error = "Invalid UTF-8 argument."; return false; }
        line += L" " + quoteWindowsArgument(value);
    }
    if (line.size() > 32766) { error = "Command line is too long."; return false; }
    std::vector<std::wstring> assignments;
    for (const auto &assignment : launch.environment) {
        std::wstring value;
        if (!wide(assignment,value) || value.empty() || value[0] == L'=' || value.find(L'=') == value.npos) {
            error = "Invalid UTF-8 environment."; return false;
        }
        assignments.push_back(std::move(value));
    }
    std::sort(assignments.begin(),assignments.end(),[](const auto &a,const auto &b){ return _wcsicmp(a.c_str(),b.c_str()) < 0; });
    std::wstring env;
    for (const auto &item : assignments) { env += item; env += L'\0'; }
    if (env.empty()) env += L'\0';
    env += L'\0';
    HANDLE consoleIn{}, consoleOut{};
    if (!CreatePipe(&consoleIn, &d->input, nullptr, 0) || !CreatePipe(&d->output, &consoleOut, nullptr, 0)) {
        error = errorCode("CreatePipe"); release(consoleIn); release(consoleOut); return false;
    }
    const auto result = api().create(grid(columns,rows), consoleIn, consoleOut, 0, &d->console);
    release(consoleIn); release(consoleOut);
    if (FAILED(result)) { error = errorCode("CreatePseudoConsole",static_cast<DWORD>(result)); return false; }
    d->job = CreateJobObjectW(nullptr,nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!d->job || !SetInformationJobObject(d->job,JobObjectExtendedLimitInformation,&limits,sizeof(limits))) {
        error = errorCode("Create owned job"); return false;
    }
    SIZE_T size{};
    InitializeProcThreadAttributeList(nullptr,1,0,&size);
    std::vector<unsigned char> attributes(size);
    auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    if (!size || !InitializeProcThreadAttributeList(list,1,0,&size)) { error = errorCode("Initialize process attributes"); return false; }
    if (!UpdateProcThreadAttribute(list,0,PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,d->console,sizeof(HPCON),nullptr,nullptr)) {
        error = errorCode("Set pseudoconsole attribute"); DeleteProcThreadAttributeList(list); return false;
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    // Explicit null standard handles make Windows connect the new process to
    // ConPTY instead of duplicating redirected parent handles (e.g. under CTest,
    // a launcher or IDE). No process-wide SetStdHandle mutation is needed.
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.lpAttributeList = list;
    PROCESS_INFORMATION child{};
    const BOOL created = CreateProcessW(executable.c_str(),line.data(),nullptr,nullptr,FALSE,
        CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED,
        env.data(),directory.empty()?nullptr:directory.c_str(),&startup.StartupInfo,&child);
    DeleteProcThreadAttributeList(list);
    if (!created) { error = errorCode("CreateProcessW"); return false; }
    d->process = child.hProcess;
    d->pid = child.dwProcessId;
    if (!AssignProcessToJobObject(d->job,d->process)) {
        error = errorCode("Assign owned process tree"); TerminateProcess(d->process,1); release(child.hThread); return false;
    }
    // I/O threads are separate from GUI and from pseudoconsole shutdown.
    d->started = true;
    d->reader = std::thread([this]{ d->readLoop(); });
    d->writer = std::thread([this]{ d->writeLoop(); });
    if (ResumeThread(child.hThread) == static_cast<DWORD>(-1)) {
        error = errorCode("ResumeThread"); release(child.hThread); d->shutdown(true); return false;
    }
    release(child.hThread);
    return true;
}
bool NativePty::resize(int columns,int rows,std::string &error)
{
    if (!d->console || d->stopping) { error = "PTY is not running."; return false; }
    const auto rc = api().resize(d->console,grid(columns,rows));
    if (FAILED(rc)) { error = errorCode("ResizePseudoConsole",static_cast<DWORD>(rc)); return false; }
    return true;
}
std::size_t NativePty::write(const char *bytes,std::size_t size)
{
    if (!d->started || d->stopping || d->writerDone) return 0;
    std::lock_guard lock(d->mutex);
    const auto accepted = std::min(size, QueueLimit-d->pending.size());
    d->pending.append(bytes,accepted);
    d->cv.notify_all();
    return accepted;
}
std::string NativePty::read(std::size_t size)
{
    std::lock_guard lock(d->mutex);
    const auto count = std::min(size,d->received.size());
    auto result = d->received.substr(0,count); d->received.erase(0,count);
    d->cv.notify_all(); return result;
}
Status NativePty::status()
{
    if (!d->started) return {};
    if (!d->observedExit && WaitForSingleObject(d->process,0) == WAIT_OBJECT_0) {
        d->observedExit = true;
        if (!GetExitCodeProcess(d->process,&d->code)) { d->failed=true; d->code=1; }
        d->shutdown(false);
    }
    std::lock_guard lock(d->mutex);
    return {!d->observedExit,d->observedExit && d->readerDone && d->cleanupDone && d->received.empty(),
        d->forced || d->failed || d->code >= 0xC0000000u,static_cast<int>(d->code),
        d->observedExit ? -1 : static_cast<std::int64_t>(d->pid)};
}
void NativePty::close() { if (d->started) d->shutdown(true); }
}
