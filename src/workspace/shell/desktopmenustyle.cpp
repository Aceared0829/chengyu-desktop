// SPDX-License-Identifier: GPL-2.0-or-later

#include "desktopmenustyle.h"
#include "desktopview.h"
#include "../../common/glass/widgetframe.h"

#include <KWindowEffects>
#include <QEvent>
#include <QMenu>
#include <QStyleOption>
#include <QWindow>

#include <algorithm>

namespace
{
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

void DesktopMenuStyle::unpolish(QWidget *widget)
{
    if (auto *window = widget->windowHandle()) {
        KWindowEffects::enableBlurBehind(window, false);
    }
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

    Chengyu::drawGlassPopup(*painter, option->rect, option->palette.color(QPalette::WindowText));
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
        KWindowEffects::enableBlurBehind(menu->windowHandle(), true, Chengyu::glassPopupRegion(menu->rect()));
    }
    return false;
}
