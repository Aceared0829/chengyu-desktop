// SPDX-License-Identifier: GPL-2.0-or-later

#include "desktopmenustyle.h"
#include "desktopview.h"
#include "panelview.h"
#include "../../common/glass/widgetframe.h"

#include <KWindowEffects>
#include <QEvent>
#include <QMenu>
#include <QStyleOption>
#include <QWindow>

#include <algorithm>

namespace
{
bool belongsToShell(const QMenu *menu)
{
    const QWindow *window = menu->windowHandle();
    for (window = window ? window->transientParent() : nullptr; window; window = window->transientParent()) {
        if (qobject_cast<const DesktopView *>(window)
            || (Chengyu::isSession() && qobject_cast<const PanelView *>(window))) {
            return true;
        }
    }
    return false;
}
}

void DesktopMenuStyle::polish(QWidget *widget)
{
    if (!qobject_cast<QMenu *>(widget)) {
        QProxyStyle::polish(widget);
        return;
    }
    // The desktop menu defines its own blur region, so bypass the base style's blur registration.
    widget->setAttribute(Qt::WA_TranslucentBackground);
}

void DesktopMenuStyle::unpolish(QWidget *widget)
{
    if (!qobject_cast<QMenu *>(widget)) {
        QProxyStyle::unpolish(widget);
        return;
    }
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

    const auto surface = Chengyu::glassEnabled() ? Chengyu::glassWidgetTint() : option->palette.color(QPalette::Window);
    Chengyu::drawPopupSurface(*painter, option->rect, surface);
}

void DesktopMenuStyle::drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const
{
    if (element == CE_MenuItem && Chengyu::glassEnabled()) {
        if (const auto *menu = qstyleoption_cast<const QStyleOptionMenuItem *>(option)) {
            auto item = *menu;
            const auto foreground = Chengyu::glassForeground(Chengyu::plasmaTheme() == u"chengyu-light-glass");
            for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
                item.palette.setColor(QPalette::Active, role, foreground);
                item.palette.setColor(QPalette::Inactive, role, foreground);
            }
            QProxyStyle::drawControl(element, &item, painter, widget);
            return;
        }
    }
    QProxyStyle::drawControl(element, option, painter, widget);
}

bool DesktopMenuStyle::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() != QEvent::Show && event->type() != QEvent::Resize) {
        return false;
    }

    auto *menu = qobject_cast<QMenu *>(object);
    if (!menu || !menu->isWindow() || !belongsToShell(menu)) {
        return false;
    }

    if (menu->style() != this) {
        menu->setStyle(this);
    }
    if (!menu->rect().isEmpty()) {
        KWindowEffects::enableBlurBehind(menu->windowHandle(), Chengyu::glassEnabled(), Chengyu::glassPopupRegion(menu->rect()));
    }
    return false;
}
