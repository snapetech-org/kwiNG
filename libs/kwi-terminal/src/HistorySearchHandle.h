// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#pragma once
#include "kwiterminal_export.h"
#include <QString>
#include <memory>

namespace Kwi {
class Session;
// Exported C++ facade keeps Ghostty's private implementation in kwi-terminal,
// including when the desktop is linked against a Windows shared library.
class KWI_TERMINAL_EXPORT HistorySearchHandle final {
public:
    enum class Status { Running, FeedRequired, Complete, Error };
    explicit HistorySearchHandle(Session *session, const QString &query);
    HistorySearchHandle(Session *session, const QString &query, bool regex, bool caseSensitive, bool wholeWord, bool latestCommand = false);
    ~HistorySearchHandle();
    static QString patternError(const QString &query, bool regex, bool caseSensitive, bool wholeWord);
    [[nodiscard]] bool limited() const;
    [[nodiscard]] QString preview(qsizetype index) const;
    [[nodiscard]] bool selectIndex(qsizetype index);
    [[nodiscard]] bool isValid() const;
    [[nodiscard]] Status status() const;
    [[nodiscard]] qsizetype count() const;
    [[nodiscard]] Status feed();
    [[nodiscard]] Status tick();
    [[nodiscard]] bool select(bool newest);
    [[nodiscard]] bool applySelection();
private:
    class Private;
    std::unique_ptr<Private> d;
};
}
