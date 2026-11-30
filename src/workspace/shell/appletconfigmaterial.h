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

    const auto update = [view] {
        const auto theme = plasmaTheme();
        const bool glass = isGlass(theme) && KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind);
        view->rootContext()->setContextProperty(QStringLiteral("chengyuPlasmaTheme"), glass ? theme : QString());
        const auto tint = glass ? glassTint(theme == u"chengyu-light-glass") : QColor(Qt::transparent);
        view->setColor(QColor::fromRgba(qPremultiply(tint.rgba())));
        KWindowEffects::enableBlurBehind(view, glass);
    };
    const auto watcher = KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("plasmarc")));
    QObject::connect(watcher.get(), &KConfigWatcher::configChanged, view, [watcher, update] { update(); });
    QObject::connect(view, &QWindow::visibleChanged, view, [update](bool visible) {
        if (visible) {
            update();
        }
    });
    update();
}
}
