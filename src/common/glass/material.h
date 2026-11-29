// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QColor>
#include <QSettings>
#include <QStandardPaths>

namespace Chengyu
{

inline QColor glassTint()
{
    static const QColor tint = [] {
        const auto path = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("chengyu/appearance/glass.ini"));
        const QColor fallback(19, 29, 46, 166);
        if (path.isEmpty()) {
            return fallback;
        }

        const QSettings material(path, QSettings::IniFormat);
        const auto rgb = material.value(QStringLiteral("Glass/Tint")).toStringList();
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
    }();
    return tint;
}

}
