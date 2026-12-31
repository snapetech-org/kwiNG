// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Kwi
{
// UAPI.15 metadata is supplied by arbitrary terminal output. Never use it to
// authorize, select a local path/PID, synthesize input or establish identity.
class TerminalContext
{
    struct Frame {
        std::string id, label;
        bool sensitive{}, command{};
    };
    std::vector<Frame> stack;

    static std::string name(std::string_view value)
    {
        // Keep labels short, plain, unambiguous and safe in every UI.
        if (value.empty() || value.size() > 64) return {};
        for (unsigned char c : value) {
            if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z')
                && !(c >= '0' && c <= '9') && c != '.' && c != '-' && c != '_' && c != '@') return {};
        }
        return std::string(value);
    }

public:
    std::uint64_t revision{};
    // A short-lived privilege context can start and finish in one PTY read.
    std::uint64_t privilegeEntries{};
    [[nodiscard]] bool sensitive() const
    {
        return std::any_of(stack.begin(), stack.end(), [](const Frame &f) { return f.sensitive; });
    }
    [[nodiscard]] std::string trail() const
    {
        std::string out;
        for (const auto &f : stack) {
            if (f.label.empty()) continue;
            if (!out.empty()) out += " / ";
            out += f.label;
        }
        return out;
    }
    [[nodiscard]] bool contains(std::string_view id) const
    {
        return std::any_of(stack.begin(), stack.end(), [id](const Frame &f) { return f.id == id; });
    }
    void clear() { stack.clear(); ++revision; }
    struct Event {
        std::string command;
        int status{-1};
    };
    Event consume(std::string_view token)
    {
        const bool start = token.starts_with("3008;start=");
        if (!start && !token.starts_with("3008;end=")) return {};
        token.remove_prefix(start ? 11 : 9);
        const auto id = token.substr(0, token.find(';'));
        if (id.empty() || id.size() > 64 || std::any_of(id.begin(), id.end(),
            [](unsigned char c) { return c < 32 || c > 126; })) return {};
        const auto pos = std::find_if(stack.begin(), stack.end(), [id](const Frame &f) { return f.id == id; });
        if (pos == stack.end() && (!start || stack.size() >= 32)) return {};
        std::string_view type, target, host, container, vm, user, status;
        token.remove_prefix(id.size());
        while (!token.empty()) {
            token.remove_prefix(1);
            const auto field = token.substr(0, token.find(';'));
            token.remove_prefix(field.size());
            const auto sep = field.find('=');
            if (sep == std::string_view::npos) continue;
            const auto key = field.substr(0, sep);
            const auto value = field.substr(sep + 1);
            if (key == "type") type = value;
            else if (key == "targetuser") target = value;
            else if (key == "user") user = value;
            else if (key == "targethost") host = value;
            else if (key == "container") container = value;
            else if (key == "vm") vm = value;
            else if (key == "status") status = value;
        }
        const bool endedCommand = !start && pos->command;
        const bool contextChanged = (start && type != "command")
            || std::any_of(pos, stack.end(), [](const Frame &f) { return !f.command; });
        stack.erase(pos, stack.end()); // Re-opening an ancestor replaces its descendants.
        if (contextChanged) ++revision;
        Event result;
        if (!start) {
            if (endedCommand && !status.empty() && status.size() <= 3
                && status.find_first_not_of("0123456789") == std::string_view::npos) {
                int code = 0;
                for (const char c : status) code = code * 10 + (c - '0');
                if (code <= 255) result.status = code;
            }
            return result;
        }
        Frame f{std::string(id), {}, false, type == "command"};
        if (f.command) result.command = f.id;
        if (type == "elevate" || type == "chpriv" || ((type == "shell" || type == "session") && user == "root")) {
            f.sensitive = true;
            f.label = type == "chpriv" ? "USER" : "ROOT";
            if (auto account = name(target); !account.empty() && (type == "chpriv" || account != "root"))
                f.label += " " + account;
        } else if (type == "remote") f.label = "SSH " + name(host);
        else if (type == "container") f.label = "container " + name(container);
        else if (type == "vm") f.label = "VM " + name(vm);
        else if (type == "session" && target == "root") { f.sensitive = true; f.label = "ROOT"; }
        if ((type == "remote" || type == "container" || type == "vm") && target == "root") {
            f.sensitive = true;
            f.label += " / ROOT";
        }
        if (f.sensitive) ++privilegeEntries;
        stack.push_back(std::move(f));
        return result;
    }
};
}
