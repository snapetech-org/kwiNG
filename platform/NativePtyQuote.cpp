// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "NativePty.h"

namespace Kwi::Platform
{
std::wstring NativePty::quoteWindowsArgument(const std::wstring &arg)
{
    // Microsoft CRT / CommandLineToArgvW-compatible quoting. Always quote,
    // doubling runs of backslashes only before a quote or the final delimiter.
    std::wstring result(1, L'"');
    std::size_t slashes = 0;
    for (const auto c : arg) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'"') result.append(slashes * 2 + 1, L'\\');
        else result.append(slashes, L'\\');
        slashes = 0;
        result += c;
    }
    result.append(slashes * 2, L'\\');
    result += L'"';
    return result;
}
}
