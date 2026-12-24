// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "settings/TerminalSettings.h"

inline void resetSettingsDefaults(Kwi::TerminalSettings &settings)
{
    settings.resetAppearanceDefaults();
    settings.resetTerminalDefaults();
    settings.resetBehaviorDefaults();
    settings.setGettingStartedTourSeen(true);
}
