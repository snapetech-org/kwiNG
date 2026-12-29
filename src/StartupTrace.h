// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>
#include <QtGlobal>

#include <cstdio>

namespace Kwi::StartupTrace
{
[[nodiscard]] inline bool enabled()
{
    const QByteArray setting{qgetenv("KWI_STARTUP_TRACE")};
    return !setting.isEmpty() && setting != "0";
}

inline void elapsed(const char *phase, qint64 elapsedNanoseconds)
{
    if (!enabled()) {
        return;
    }

    const double elapsedMs{static_cast<double>(elapsedNanoseconds) / 1'000'000.0};
    std::fprintf(stderr, "kwing-startup phase=%s elapsed_ms=%.3f\n", phase, elapsedMs);
    std::fflush(stderr);
}

inline void duration(const char *phase, qint64 durationNanoseconds)
{
    if (!enabled()) {
        return;
    }

    const double durationMs{static_cast<double>(durationNanoseconds) / 1'000'000.0};
    std::fprintf(stderr, "kwing-startup phase=%s duration_ms=%.3f\n", phase, durationMs);
    std::fflush(stderr);
}

inline void timestamp(const char *phase, qint64 unixMicroseconds)
{
    if (!enabled()) {
        return;
    }

    std::fprintf(stderr, "kwing-startup timestamp phase=%s unix_us=%lld\n", phase, static_cast<long long>(unixMicroseconds));
    std::fflush(stderr);
}
}
