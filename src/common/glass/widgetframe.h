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
    auto tint = glassTint();
    if (!KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind)) {
        tint.setAlpha(255);
    }
    return tint;
}

inline void drawGlassPopup(QPainter &painter, const QRect &rect, QColor edgeColor)
{
    const QRectF bounds = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
    const auto shape = glassPopupOutline(bounds);
    const auto surface = glassWidgetTint();

    QLinearGradient tint(bounds.topLeft(), bounds.bottomLeft());
    tint.setColorAt(0, surface.lighter(110));
    tint.setColorAt(1, surface);

    QLinearGradient edge(bounds.topLeft(), bounds.bottomLeft());
    edgeColor.setAlphaF(0.30);
    edge.setColorAt(0, edgeColor);
    edgeColor.setAlphaF(0.12);
    edge.setColorAt(1, edgeColor);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillPath(shape, tint);
    painter.strokePath(shape, QPen(edge, 1));
    painter.restore();
}

}
