// SPDX-License-Identifier: GPL-2.0-or-later

#include "desktopmenustyle.h"
#include "desktopview.h"
#include "../../common/glassmaterial.h"

#include <KWindowEffects>
#include <QEvent>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOption>
#include <QWindow>

#include <algorithm>

namespace
{
constexpr int cornerRadius = 10;

QPainterPath menuOutline(const QRectF &bounds)
{
    QPainterPath path;
    path.addRoundedRect(bounds, cornerRadius, cornerRadius);
    return path;
}

bool belongsToDesktop(const QMenu *menu)
{
    const QWindow *window = menu->windowHandle();
    for (window = window ? window->transientParent() : nullptr; window; window = window->transientParent()) {
        if (qobject_cast<const DesktopView *>(window)) {
            return true;
        }
    }
    return false;
}
}

void DesktopMenuStyle::polish(QWidget *widget)
{
    // The desktop menu defines its own blur region, so bypass the base style's blur registration.
    widget->setAttribute(Qt::WA_TranslucentBackground);
}

int DesktopMenuStyle::pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const
{
    const int value = QProxyStyle::pixelMetric(metric, option, widget);
    return metric == PM_MenuVMargin ? std::max(value, 6) : value;
}

void DesktopMenuStyle::drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const
{
    if (element == PE_FrameMenu) {
        return;
    }
    if (element != PE_PanelMenu) {
        QProxyStyle::drawPrimitive(element, option, painter, widget);
        return;
    }

    const QRectF bounds = QRectF(option->rect).adjusted(0.5, 0.5, -0.5, -0.5);
    const auto path = menuOutline(bounds);

    auto background = Chengyu::glassTint();
    if (!KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind)) {
        background.setAlpha(255);
    }

    QLinearGradient tint(bounds.topLeft(), bounds.bottomLeft());
    tint.setColorAt(0, background.lighter(110));
    tint.setColorAt(1, background);

    auto highlight = option->palette.color(QPalette::WindowText);
    auto shadowEdge = highlight;
    highlight.setAlphaF(0.30);
    shadowEdge.setAlphaF(0.12);
    QLinearGradient edge(bounds.topLeft(), bounds.bottomLeft());
    edge.setColorAt(0, highlight);
    edge.setColorAt(1, shadowEdge);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->fillPath(path, tint);
    painter->strokePath(path, QPen(edge, 1));
    painter->restore();
}

bool DesktopMenuStyle::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() != QEvent::Show && event->type() != QEvent::Resize) {
        return false;
    }

    auto *menu = qobject_cast<QMenu *>(object);
    if (!menu || !menu->isWindow() || !belongsToDesktop(menu)) {
        return false;
    }

    if (menu->style() != this) {
        menu->setStyle(this);
    }
    if (!menu->rect().isEmpty()) {
        const auto region = QRegion(menuOutline(QRectF(menu->rect())).toFillPolygon().toPolygon());
        KWindowEffects::enableBlurBehind(menu->windowHandle(), true, region);
    }
    return false;
}
