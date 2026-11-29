// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "window.h"

namespace KWin
{

inline bool isTerminalGlassApplication(const Window &window)
{
    return window.resourceClass() == QStringLiteral("org.kde.konsole") || window.resourceClass() == QStringLiteral("konsole");
}

// The custom title-bar fill relies on Breeze's painting contract.
KWIN_EXPORT bool usesTerminalGlassDecoration(const Window &window);

}
