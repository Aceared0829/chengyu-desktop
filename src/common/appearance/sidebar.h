// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "../glass/material.h"

namespace Chengyu
{
struct SidebarMetrics {
    int radius;
    int rowRadius;
    int inset;
    int bottomInset;
    qreal surfaceOpacity;
    qreal edgeOpacity;
    qreal rowOpacity;
    qreal hoverOpacity;
    qreal pressedOpacity;
};

inline const SidebarMetrics &sidebarMetrics()
{
    static const SidebarMetrics metrics = [] {
        const QSettings config(appearanceFile(u"glass.ini"), QSettings::IniFormat);
        const auto spacing = [&config](const char *key, int defaultValue) {
            bool valid = false;
            const int value = config.value(QString::fromLatin1(key), defaultValue).toInt(&valid);
            return valid && value >= 0 && value <= 32 ? value : defaultValue;
        };
        const auto opacity = [&config](const char *key, qreal defaultValue) {
            bool valid = false;
            const auto value = config.value(QString::fromLatin1(key), defaultValue).toDouble(&valid);
            return valid && value >= 0 && value <= 1 ? value : defaultValue;
        };
        return SidebarMetrics{
            spacing("Glass/SidebarRadius", 12),
            spacing("Glass/SidebarRowRadius", 8),
            spacing("Glass/SidebarInset", 4),
            spacing("Glass/SidebarBottomInset", 8),
            opacity("Glass/SidebarSurfaceOpacity", 0.05),
            opacity("Glass/SidebarEdgeOpacity", 0.22),
            opacity("Glass/SidebarRowOpacity", 0.86),
            opacity("Glass/SidebarHoverOpacity", 0.08),
            opacity("Glass/SidebarPressedOpacity", 0.95),
        };
    }();
    return metrics;
}
}
