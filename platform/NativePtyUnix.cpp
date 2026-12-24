// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "NativePty.h"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#if defined(__APPLE__) || defined(__FreeBSD__)
#include <util.h>
#else
#include <pty.h>
#endif

namespace Kwi::Platform
{
namespace {
using Clock = std::chrono::steady_clock;
constexpr std::size_t MaxRead = 256 * 1024;
winsize sizeFor(int columns, int rows) {
    winsize size{};
    size.ws_col = static_cast<unsigned short>(std::clamp(columns, 1, 32767));
    size.ws_row = static_cast<unsigned short>(std::clamp(rows, 1, 32767));
    return size;
}
void closeFd(int &fd) { if (fd >= 0) { ::close(fd); fd = -1; } }
std::string detail(const char *action) { return std::string(action) + ": " + std::strerror(errno); }
bool nul(const std::string &s) { return s.find('\0') != std::string::npos; }
}
struct NativePty::Impl {
    int master{-1};
    pid_t child{-1}, foreground{-1};
    bool closing{}, reaped{}, eof{}, crashed{};
    int code{};
    Clock::time_point deadline{};
    void signal(int sig) const {
        if (foreground > 0 && foreground != child && foreground != getpgrp()
            && child > 0 && getsid(foreground) == child) ::kill(-foreground, sig);
        if (child > 0 && !reaped) {
            // The child owns a PTY session/process group. Never target our own group.
            if (getpgid(child) == child) ::kill(-child, sig);
            ::kill(child, sig);
        }
    }
    void reap() {
        if (child <= 0 || reaped) return;
        int value = 0;
        const auto result = waitpid(child, &value, WNOHANG);
        if (result == child) {
            reaped = true;
            crashed = WIFSIGNALED(value);
            code = crashed ? 128 + WTERMSIG(value) : WIFEXITED(value) ? WEXITSTATUS(value) : 1;
        } else if (result < 0 && errno == ECHILD) { reaped = true; crashed = true; code = 1; }
    }
    ~Impl() {
        if (!reaped && child > 0) {
            signal(SIGKILL);
            int value;
            while (waitpid(child, &value, 0) < 0 && errno == EINTR) {}
        }
        closeFd(master);
    }
};
NativePty::NativePty() : d(std::make_unique<Impl>()) {}
NativePty::~NativePty() = default;
bool NativePty::supported() { return true; }

bool NativePty::start(const Launch &launch, int columns, int rows, std::string &error)
{
    if (d->child > 0) { error = "A NativePty object owns one child."; return false; }
    if (launch.executable.empty() || launch.executable.front() != '/' || nul(launch.executable)
        || (!launch.directory.empty() && launch.directory.front() != '/') || nul(launch.directory)) {
        error = "Expected absolute executable and directory."; return false;
    }
    // Prepare all memory before fork. Child uses only async-signal-safe calls.
    std::vector<char *> argv{const_cast<char *>(launch.executable.c_str())}, env;
    for (auto &arg : launch.arguments) { if (nul(arg)) { error = "Invalid argument."; return false; } argv.push_back(const_cast<char *>(arg.c_str())); }
    for (auto &entry : launch.environment) {
        if (nul(entry) || entry.find('=') == std::string::npos || entry.front() == '=') { error = "Invalid environment."; return false; }
        env.push_back(const_cast<char *>(entry.c_str()));
    }
    argv.push_back(nullptr); env.push_back(nullptr);
    int execError[2]{-1,-1};
    if (pipe(execError) < 0) { error = detail("pipe"); return false; }
    if (fcntl(execError[0], F_SETFD, FD_CLOEXEC) < 0 || fcntl(execError[1], F_SETFD, FD_CLOEXEC) < 0) {
        error = detail("fcntl"); closeFd(execError[0]); closeFd(execError[1]); return false;
    }
    const auto size = sizeFor(columns, rows);
    const int maxFd = static_cast<int>(std::clamp<long>(sysconf(_SC_OPEN_MAX), 256, 1048576));
    d->child = forkpty(&d->master, nullptr, nullptr, &size);
    if (d->child == 0) {
        ::close(execError[0]);
        // Do not let the child inherit unrelated app credentials, files or sockets.
#if defined(__FreeBSD__)
        if (execError[1] != 3) { if (dup2(execError[1], 3) < 0) _exit(127); ::close(execError[1]); execError[1] = 3; }
        fcntl(3, F_SETFD, FD_CLOEXEC);
        closefrom(4);
#else
        for (int fd = 3; fd < maxFd; ++fd) if (fd != execError[1]) ::close(fd);
#endif
        // Reset dispositions inherited from the GUI/shell and unblock signals.
        struct sigaction action{};
        action.sa_handler = SIG_DFL;
        sigemptyset(&action.sa_mask);
        for (int sig : {SIGHUP, SIGINT, SIGQUIT, SIGPIPE, SIGTERM, SIGCHLD, SIGTSTP, SIGTTIN, SIGTTOU, SIGWINCH}) sigaction(sig, &action, nullptr);
        sigset_t empty;
        sigemptyset(&empty); sigprocmask(SIG_SETMASK, &empty, nullptr);
        if (launch.directory.empty() || chdir(launch.directory.c_str()) == 0) execve(launch.executable.c_str(), argv.data(), env.data());
        const int failure = errno;
        (void)::write(execError[1], &failure, sizeof(failure));
        _exit(127);
    }
    closeFd(execError[1]);
    if (d->child < 0) { error = detail("forkpty"); closeFd(execError[0]); closeFd(d->master); return false; }
    // The dedicated close-on-exec pipe distinguishes launch failure from exit 127.
    // Wait only for bounded child bootstrap, not terminal output or command completion.
    pollfd probe{execError[0], POLLIN | POLLHUP, 0};
    int rc;
    do { rc = poll(&probe, 1, 3000); } while (rc < 0 && errno == EINTR);
    int failure{};
    const ssize_t received = rc > 0 ? ::read(execError[0], &failure, sizeof(failure)) : -1;
    closeFd(execError[0]);
    if (received != 0) {
        error = received == sizeof(failure) ? std::string("exec: ") + std::strerror(failure) : "PTY child bootstrap failed or timed out.";
        d->signal(SIGKILL); return false;
    }
    if (fcntl(d->master, F_SETFL, O_NONBLOCK) < 0 || fcntl(d->master, F_SETFD, FD_CLOEXEC) < 0) {
        error = detail("configure PTY"); d->signal(SIGKILL); return false;
    }
    return true;
}
bool NativePty::resize(int columns, int rows, std::string &error)
{
    const auto size = sizeFor(columns, rows);
    if (d->master < 0 || ioctl(d->master, TIOCSWINSZ, &size) < 0) { error = detail("resize PTY"); return false; }
    return true;
}
std::size_t NativePty::write(const char *bytes, std::size_t length)
{
    if (d->master < 0 || d->closing || d->reaped || !length) return 0;
    const auto n = ::write(d->master, bytes, std::min(length, MaxRead));
    return n > 0 ? static_cast<std::size_t>(n) : 0;
}
std::string NativePty::read(std::size_t limit)
{
    if (d->master < 0 || !limit) return {};
    std::string bytes(std::min(limit, MaxRead), '\0');
    const auto received = ::read(d->master, bytes.data(), bytes.size());
    if (received > 0) { bytes.resize(static_cast<std::size_t>(received)); return bytes; }
    if (received == 0 || (received < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
        d->eof = true; closeFd(d->master);
    }
    return {};
}
Status NativePty::status()
{
    d->reap();
    if (d->closing && !d->reaped && Clock::now() >= d->deadline) d->signal(SIGKILL);
    // A child can exit before its final data is read. A hung-up master is drained
    // by the caller; descendants may keep it open, so do not claim completion early.
    return {d->child > 0 && !d->reaped, d->reaped && d->eof, d->crashed, d->code,
        d->child > 0 && !d->reaped ? static_cast<std::int64_t>(d->child) : -1};
}
void NativePty::close()
{
    if (d->closing) return;
    d->closing = true;
    if (d->master >= 0) d->foreground = tcgetpgrp(d->master);
    d->signal(SIGHUP);
    d->deadline = Clock::now() + std::chrono::milliseconds(750);
    closeFd(d->master); d->eof = true;
}
}
