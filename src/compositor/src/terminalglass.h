// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "window.h"

namespace KWin
{

inline bool usesTerminalGlass(const Window &window)
{
    return window.resourceClass() == QStringLiteral("org.kde.konsole") || window.resourceClass() == QStringLiteral("konsole");
}

}
