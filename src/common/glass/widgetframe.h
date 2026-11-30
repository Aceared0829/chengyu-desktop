// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "material.h"

#include <KWindowEffects>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOption>

namespace Chengyu
{

inline QPainterPath glassPopupOutline(const QRectF &bounds, qreal inset = 0)
{
    const qreal radius = 10 - inset;
    QPainterPath shape;
    shape.addRoundedRect(bounds.adjusted(inset, inset, -inset, -inset), radius, radius);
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

inline void drawGlassControl(QPainter &painter, const QStyleOption &option, const QColor &surface)
{
    const bool pressed = option.state & (QStyle::State_Sunken | QStyle::State_On);
    const bool hovered = option.state & QStyle::State_MouseOver;
    const bool enabled = option.state & QStyle::State_Enabled;
    const bool focused = option.state & QStyle::State_HasFocus;
    QColor sheen = pressed ? option.palette.color(QPalette::Highlight) : glassForeground();
    sheen.setAlphaF(pressed ? 0.31 : !enabled ? 0.07 : hovered ? 0.19 : 0.13);
    QColor edge = focused ? option.palette.color(QPalette::Highlight) : surfaceEdge(surface, true);

    const qreal inset = 0.5 / painter.device()->devicePixelRatioF();
    const auto rect = QRectF(option.rect).adjusted(inset, inset, -inset, -inset);
    QLinearGradient fill(rect.topLeft(), rect.bottomLeft());
    fill.setColorAt(0, sheen);
    sheen.setAlphaF(sheen.alphaF() * 0.5);
    fill.setColorAt(1, sheen);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    painter.setPen(QPen(edge, 0));
    painter.drawRoundedRect(rect, 5, 5);
    painter.restore();
}

inline void drawPopupSurface(QPainter &painter, const QRect &rect, const QColor &surface)
{
    const auto shape = glassPopupOutline(rect);
    const qreal inset = 0.5 / painter.device()->devicePixelRatioF();
    const auto outline = glassPopupOutline(rect, inset);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillPath(shape, surface);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    painter.strokePath(outline, QPen(surfaceEdge(surface), 0));
    painter.restore();
}

}
