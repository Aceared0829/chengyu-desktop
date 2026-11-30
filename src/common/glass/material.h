// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "theme.h"

#include <KConfigGroup>
#include <KConfigWatcher>
#include <KSharedConfig>
#include <QColor>
#include <QSettings>
#include <QStandardPaths>

namespace Chengyu
{

inline QString plasmaTheme()
{
    static const auto config = KSharedConfig::openConfig(QStringLiteral("plasmarc"));
    static const auto watcher = KConfigWatcher::create(config);
    return config->group(QStringLiteral("Theme")).readEntry("name", QString());
}

inline bool glassEnabled()
{
    return !isSession() || isGlass(plasmaTheme());
}

inline QColor glassTint(bool light = false)
{
    const auto readTint = [](bool lighter) {
        const auto path = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("chengyu/appearance/glass.ini"));
        const int alpha = 166;
        const QColor fallback = lighter ? QColor(43, 54, 70, alpha) : QColor(19, 29, 46, alpha);
        if (path.isEmpty()) {
            return fallback;
        }

        const QSettings material(path, QSettings::IniFormat);
        const auto rgb = material.value(lighter ? QStringLiteral("Glass/LightTint") : QStringLiteral("Glass/Tint")).toStringList();
        bool validOpacity = false;
        const qreal opacity = material.value(QStringLiteral("Glass/Opacity")).toDouble(&validOpacity);
        if (rgb.size() != 3 || !validOpacity || !(opacity >= 0 && opacity <= 1)) {
            return fallback;
        }
        int channels[3];
        for (int i = 0; i < 3; ++i) {
            bool valid = false;
            channels[i] = rgb.at(i).toInt(&valid);
            if (!valid || channels[i] < 0 || channels[i] > 255) {
                return fallback;
            }
        }
        QColor color(channels[0], channels[1], channels[2]);
        color.setAlphaF(opacity);
        return color;
    };
    static const QColor darkTint = readTint(false);
    static const QColor lightTint = readTint(true);
    return light ? lightTint : darkTint;
}

}
