// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "theme.h"

#include <KConfigGroup>
#include <KConfigWatcher>
#include <KSharedConfig>
#include <QColor>
#include <QFileInfo>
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

inline QString appearanceFile(QStringView name)
{
    const QString resource = QStringLiteral("chengyu/appearance/") + name;
    const QString prefix = qEnvironmentVariable("CHENGYU_PREFIX");
    if (isSession() && !prefix.isEmpty()) {
        // A Chengyu preset owns its material resources. Older user data may
        // contain files with the same names from a local build.
        const QString path = prefix + QStringLiteral("/share/") + resource;
        return QFileInfo(path).isFile() ? path : QString();
    }
    return QStandardPaths::locate(QStandardPaths::GenericDataLocation, resource);
}

inline QColor glassTint(bool light = false)
{
    const auto readTint = [](bool lighter) {
        const auto path = appearanceFile(u"glass.ini");
        const int alpha = 194;
        const QColor fallback = lighter ? QColor(247, 249, 252, alpha) : QColor(19, 29, 46, alpha);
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

inline QColor glassDialogTint(bool light)
{
    static const qreal opacity = [] {
        const auto path = appearanceFile(u"glass.ini");
        if (path.isEmpty()) {
            return qreal(0.84);
        }
        const QSettings material(path, QSettings::IniFormat);
        bool valid = false;
        const qreal value = material.value(QStringLiteral("Glass/DialogOpacity")).toDouble(&valid);
        return valid && value >= 0 && value <= 1 ? value : qreal(0.84);
    }();
    auto color = glassTint(light);
    color.setAlphaF(opacity);
    return color;
}

inline QColor glassForeground(bool light = false)
{
    const auto readForeground = [](bool lighter) {
        const auto path = appearanceFile(u"glass.ini");
        const QColor fallback = lighter ? QColor(35, 38, 41) : QColor(248, 250, 252);
        if (path.isEmpty()) {
            return fallback;
        }
        const QSettings material(path, QSettings::IniFormat);
        const auto key = lighter ? QStringLiteral("Glass/LightForeground") : QStringLiteral("Glass/Foreground");
        const auto color = QColor::fromString(u'#' + material.value(key).toString());
        return color.isValid() ? color : fallback;
    };
    static const QColor darkForeground = readForeground(false);
    static const QColor lightForeground = readForeground(true);
    return light ? lightForeground : darkForeground;
}

inline QColor surfaceEdge(const QColor &surface, bool divider = false)
{
    struct Edges {
        QColor onDark;
        QColor onLight;
        qreal outlineOpacity;
        qreal dividerOpacity;
    };
    static const auto edges = [] {
        Edges colors{QColor(216, 216, 216), QColor(48, 48, 48), 0.38, 0.24};
        const auto path = appearanceFile(u"glass.ini");
        if (path.isEmpty()) {
            return colors;
        }
        const QSettings material(path, QSettings::IniFormat);
        const auto readColor = [&material](const QString &key, const QColor &fallback) {
            const auto color = QColor::fromString(u'#' + material.value(key).toString());
            return color.isValid() ? color : fallback;
        };
        const auto readOpacity = [&material](const QString &key, qreal fallback) {
            bool ok = false;
            const qreal opacity = material.value(key).toDouble(&ok);
            return ok && opacity >= 0 && opacity <= 1 ? opacity : fallback;
        };
        colors.onDark = readColor(QStringLiteral("Glass/EdgeOnDark"), colors.onDark);
        colors.onLight = readColor(QStringLiteral("Glass/EdgeOnLight"), colors.onLight);
        colors.outlineOpacity = readOpacity(QStringLiteral("Glass/EdgeOpacity"), colors.outlineOpacity);
        colors.dividerOpacity = readOpacity(QStringLiteral("Glass/DividerOpacity"), colors.dividerOpacity);
        return colors;
    }();
    QColor edge = surface.lightnessF() > 0.5 ? edges.onLight : edges.onDark;
    edge.setAlphaF(divider ? edges.dividerOpacity : edges.outlineOpacity);
    return edge;
}

inline QColor solidTint(bool light)
{
    return light ? QColor(236, 241, 246) : QColor(26, 36, 42);
}

}
