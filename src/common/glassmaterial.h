// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QColor>
#include <QSettings>
#include <QStandardPaths>

namespace Chengyu
{

// Konsole, Qt widgets, and the notification frame use the same shipped color scheme.
inline QColor glassTint()
{
    static const QColor tint = [] {
        const auto path = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("konsole/ChengyuGlass.colorscheme"));
        const QColor fallback(19, 29, 46, 166);
        if (path.isEmpty()) {
            return fallback;
        }

        const QSettings scheme(path, QSettings::IniFormat);
        const auto rgb = scheme.value(QStringLiteral("Background/Color")).toStringList();
        const qreal opacity = scheme.value(QStringLiteral("General/Opacity"), fallback.alphaF()).toDouble();
        if (rgb.size() != 3 || opacity < 0 || opacity > 1) {
            return fallback;
        }
        QColor color(rgb.at(0).toInt(), rgb.at(1).toInt(), rgb.at(2).toInt());
        color.setAlphaF(opacity);
        return color.isValid() ? color : fallback;
    }();
    return tint;
}

}
