// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "../glass/material.h"

#include <QVariantMap>

namespace Chengyu
{
inline QVariantMap themePreview(QStringView id)
{
    const bool light = id == u"org.chengyu.light" || id == u"org.chengyu.light-glass";
    const auto tint = isGlass(plasmaThemeForPreset(id)) ? glassTint(light) : solidTint(light);
    return {
        {QStringLiteral("light"), light},
        {QStringLiteral("surface"), tint},
        {QStringLiteral("edge"), surfaceEdge(tint)},
    };
}
}
