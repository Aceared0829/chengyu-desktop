// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "material.h"

#include <KWindowEffects>
#include <QPainter>
#include <QPainterPath>

namespace Chengyu
{

inline QPainterPath glassPopupOutline(const QRectF &bounds)
{
    constexpr qreal radius = 10;
    QPainterPath shape;
    shape.addRoundedRect(bounds, radius, radius);
    return shape;
}

inline QRegion glassPopupRegion(const QRect &bounds)
{
    return QRegion(glassPopupOutline(QRectF(bounds)).toFillPolygon().toPolygon());
}

inline QColor glassWidgetTint()
{
    // The Wayland blur capability may still be arriving when the first frame is drawn.
    if (isSession()) {
        return glassTint(plasmaTheme() == u"chengyu-light-glass");
    }

    auto tint = glassTint();
    if (!KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind)) {
        tint.setAlpha(255);
    }
    return tint;
}

inline void drawPopupSurface(QPainter &painter, const QRect &rect, const QColor &surface, QColor edgeColor)
{
    const QRectF bounds = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
    const auto shape = glassPopupOutline(bounds);
    QLinearGradient edge(bounds.topLeft(), bounds.bottomLeft());
    edgeColor.setAlphaF(0.30);
    edge.setColorAt(0, edgeColor);
    edgeColor.setAlphaF(0.12);
    edge.setColorAt(1, edgeColor);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillPath(shape, surface);
    painter.strokePath(shape, QPen(edge, 1));
    painter.restore();
}

inline void drawGlassPopup(QPainter &painter, const QRect &rect, const QColor &edgeColor)
{
    drawPopupSurface(painter, rect, glassWidgetTint(), edgeColor);
}

}
