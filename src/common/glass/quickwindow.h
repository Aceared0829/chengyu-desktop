// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "material.h"

#include <KWindowEffects>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQuickWindow>

namespace Chengyu
{
// A Quick window either draws its own background in QML or uses the scene clear color.
inline void setupQuickWindowMaterial(QQuickWindow *window, QQmlContext *context, bool useClearColor = false)
{
    if (!window || !isSession()) {
        return;
    }

    if (!window->handle()) {
        auto format = window->format();
        format.setAlphaBufferSize(8);
        window->setFormat(format);
    }

    const auto update = [window, context, useClearColor] {
        const QString theme = plasmaTheme();
        const bool light = theme == u"chengyu-light" || theme == u"chengyu-light-glass";
        const bool glass = isGlass(theme)
            && (QGuiApplication::platformName().startsWith(u"wayland") || KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind));
        const QColor surface = glass ? glassTint(light) : solidTint(light);
        context->setContextProperties({
            {QStringLiteral("chengyuPlasmaTheme"), glass ? theme : QString()},
            {QStringLiteral("chengyuWindowTint"), surface},
            {QStringLiteral("chengyuWindowForeground"), glassForeground(light)},
            {QStringLiteral("chengyuSectionDivider"), surfaceEdge(surface, true)},
        });
        if (useClearColor) {
            window->setColor(glass ? QColor::fromRgba(qPremultiply(surface.rgba())) : QColor(Qt::transparent));
        }
        KWindowEffects::enableBlurBehind(window, glass);
    };
    const auto watcher = KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("plasmarc")));
    QObject::connect(watcher.get(), &KConfigWatcher::configChanged, window, [watcher, update](const KConfigGroup &group) {
        if (group.name() == u"Theme") {
            update();
        }
    });
    update();
}
}
