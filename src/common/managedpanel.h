// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "glass/theme.h"

#include <KConfigGroup>
#include <Plasma/Containment>

namespace Chengyu
{
enum class PanelRole { None, TopBar, Dock };

inline PanelRole panelRole(const Plasma::Containment *containment)
{
    if (!isSession() || !containment) {
        return PanelRole::None;
    }
    const auto role = containment->config().readEntry("ChengyuPanelRole", QString());
    if (role == u"topBar") {
        return PanelRole::TopBar;
    }
    if (role == u"dock") {
        return PanelRole::Dock;
    }
    return PanelRole::None;
}

inline bool isProtectedPanelApplet(PanelRole role, QStringView plugin)
{
    return role != PanelRole::None
        && (plugin == u"org.kde.plasma.kicker" || plugin == u"org.kde.plasma.icontasks"
            || plugin == u"org.kde.plasma.marginsseparator" || plugin == u"org.kde.plasma.panelspacer"
            || (role == PanelRole::TopBar && plugin == u"org.kde.plasma.systemtray"));
}
}
