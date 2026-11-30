// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "../../common/glass/material.h"
#include <KWindowEffects>
#include <PlasmaQuick/ConfigView>
#include <QQmlContext>

namespace Chengyu
{
inline void setupAppletConfigMaterial(PlasmaQuick::ConfigView *view)
{
    if (!isSession()) {
        return;
    }

    auto format = view->format();
    format.setAlphaBufferSize(8);
    view->setFormat(format);
    view->rootContext()->setContextProperty(QStringLiteral("chengyuWallpaperCatalog"), true);

    const auto update = [view] {
        const auto theme = plasmaTheme();
        const bool glass = isGlass(theme);
        view->rootContext()->setContextProperty(QStringLiteral("chengyuPlasmaTheme"), glass ? theme : QString());
        const auto tint = glass ? glassTint(theme == u"chengyu-light-glass") : QColor(Qt::transparent);
        const auto surface = glass ? tint : solidTint(theme == u"chengyu-light");
        view->rootContext()->setContextProperty(QStringLiteral("chengyuSectionDivider"), surfaceEdge(surface, true));
        view->setColor(QColor::fromRgba(qPremultiply(tint.rgba())));
        KWindowEffects::enableBlurBehind(view, glass);
    };
    const auto watcher = KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("plasmarc")));
    QObject::connect(watcher.get(), &KConfigWatcher::configChanged, view, [watcher, update](const KConfigGroup &group) {
        if (group.name() == u"Theme") {
            update();
        }
    });
    update();
}
}
