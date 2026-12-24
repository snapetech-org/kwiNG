// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Kwi::Platform
{
// UTF-8 paths, arguments and environment assignments. The caller resolves the
// executable to an absolute path. No shell expansion or inherited handles.
struct Launch {
    std::string executable, directory;
    std::vector<std::string> arguments, environment;
};
struct Status {
    bool running{}, exited{}, crashed{};
    int code{};
    std::int64_t pid{-1};
};

// Single-owner, nonblocking API. A write accepts zero or more bytes; preserve
// the unaccepted suffix in the caller. Read drains buffered PTY output. Only
// report exited after the child and transport finish. close() never waits on GUI.
class NativePty {
public:
    NativePty();
    ~NativePty();
    NativePty(const NativePty &) = delete;
    NativePty &operator=(const NativePty &) = delete;
    bool start(const Launch &launch, int columns, int rows, std::string &error);
    bool resize(int columns, int rows, std::string &error);
    std::size_t write(const char *bytes, std::size_t size);
    std::string read(std::size_t limit);
    Status status();
    void close();
    [[nodiscard]] static bool supported();
    [[nodiscard]] static std::wstring quoteWindowsArgument(const std::wstring &argument);
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
}
