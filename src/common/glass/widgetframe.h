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

enum class GlassControlSurface {
    Button,
    Input,
    Section,
    Overlay,
};

inline void drawGlassControl(QPainter &painter,
                             const QStyleOption &option,
                             const QColor &surface,
                             GlassControlSurface type = GlassControlSurface::Button,
                             qreal radius = 5)
{
    const bool pressed = option.state & (QStyle::State_Sunken | QStyle::State_On);
    const bool hovered = option.state & QStyle::State_MouseOver;
    const bool enabled = option.state & QStyle::State_Enabled;
    const bool focused = option.state & QStyle::State_HasFocus;
    const bool selected = enabled && pressed && type == GlassControlSurface::Button;
    const bool passive = type == GlassControlSurface::Section || type == GlassControlSurface::Overlay;
    QColor tint = surface;
    switch (type) {
    case GlassControlSurface::Button:
        tint.setAlphaF(0.32);
        break;
    case GlassControlSurface::Input:
        tint.setAlphaF(0.52);
        break;
    case GlassControlSurface::Section:
        tint.setAlphaF(0.30);
        break;
    case GlassControlSurface::Overlay:
        break;
    }
    QColor sheen = selected ? option.palette.color(QPalette::Highlight) : glassForeground();
    sheen.setAlphaF(selected ? 0.30 : !enabled ? 0.035 : hovered && !passive ? 0.16 : passive ? 0.05 : 0.10);
    const QColor edge = focused && enabled && !passive ? option.palette.color(QPalette::Highlight) : surfaceEdge(surface, passive || !enabled);

    const qreal inset = 0.5 / painter.device()->devicePixelRatioF();
    const QRectF bounds(option.rect);
    const QRectF outline = bounds.adjusted(inset, inset, -inset, -inset);
    QLinearGradient fill(bounds.topLeft(), bounds.bottomLeft());
    fill.setColorAt(0, sheen);
    sheen.setAlphaF(sheen.alphaF() * 0.45);
    fill.setColorAt(1, sheen);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath shape;
    shape.addRoundedRect(bounds, radius, radius);
    painter.fillPath(shape, tint);
    painter.fillPath(shape, fill);
    shape = QPainterPath();
    shape.addRoundedRect(outline, qMax<qreal>(0, radius - inset), qMax<qreal>(0, radius - inset));
    painter.strokePath(shape, QPen(edge, 0));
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
