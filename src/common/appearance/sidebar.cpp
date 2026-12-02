// SPDX-License-Identifier: GPL-2.0-or-later

#include "sidebar.h"

#include "../glass/widgetframe.h"

#include <QAbstractScrollArea>
#include <QDockWidget>

namespace
{
struct SidebarMetrics {
    int radius;
    int rowRadius;
    int inset;
    int bottomInset;
    qreal surfaceOpacity;
    qreal edgeOpacity;
    qreal rowOpacity;
    qreal hoverOpacity;
    qreal pressedOpacity;
};

const SidebarMetrics &sidebarMetrics()
{
    static const SidebarMetrics metrics = [] {
        const QSettings config(Chengyu::appearanceFile(u"glass.ini"), QSettings::IniFormat);
        const auto spacing = [&config](const char *key, int defaultValue) {
            bool valid = false;
            const int value = config.value(QString::fromLatin1(key), defaultValue).toInt(&valid);
            return valid && value >= 0 && value <= 32 ? value : defaultValue;
        };
        const auto opacity = [&config](const char *key, qreal defaultValue) {
            bool valid = false;
            const auto value = config.value(QString::fromLatin1(key), defaultValue).toDouble(&valid);
            return valid && value >= 0 && value <= 1 ? value : defaultValue;
        };
        return SidebarMetrics{
            spacing("Glass/SidebarRadius", 12),
            spacing("Glass/SidebarRowRadius", 8),
            spacing("Glass/SidebarInset", 4),
            spacing("Glass/SidebarBottomInset", 8),
            opacity("Glass/SidebarSurfaceOpacity", 0.05),
            opacity("Glass/SidebarEdgeOpacity", 0.22),
            opacity("Glass/SidebarRowOpacity", 0.86),
            opacity("Glass/SidebarHoverOpacity", 0.08),
            opacity("Glass/SidebarPressedOpacity", 0.95),
        };
    }();
    return metrics;
}
}

Chengyu::SidebarStyle::SidebarStyle(Application application)
    : m_application(application)
    , m_enabled(isSession() && application != Application::Shell)
{
}

bool Chengyu::SidebarStyle::isRoot(const QWidget *widget) const
{
    if (!m_enabled || !widget) {
        return false;
    }
    const auto &name = widget->objectName();
    switch (m_application) {
    case Application::Dolphin:
        return (name == u"placesDock" || name == u"foldersDock" || name == u"infoDock" || name == u"terminalDock") && widget->inherits("DolphinDockWidget");
    case Application::Terminal:
        return (name == u"QuickCommandsDock" || name == u"SSHManagerDock") && qobject_cast<const QDockWidget *>(widget);
    case Application::Suite:
        if (widget->inherits("Gwenview::SideBar")
            || ((name == u"okular_sidebar" || name == u"m_DockDevices" || name == u"m_DockInformation"
                 || name == u"m_DockOperations" || name == u"m_DockLog")
                && qobject_cast<const QDockWidget *>(widget))) {
            return true;
        }
        [[fallthrough]];
    case Application::Settings:
        return widget->inherits("KDEPrivate::KPageListView") || widget->inherits("KDEPrivate::KPageTreeView");
    default:
        return false;
    }
}

const QWidget *Chengyu::SidebarStyle::rootFor(const QWidget *widget) const
{
    if (!m_enabled) {
        return nullptr;
    }
    for (auto *parent = widget; parent; parent = parent->parentWidget()) {
        if (isRoot(parent)) {
            return parent;
        }
        if (parent->isWindow()) {
            break;
        }
    }
    return nullptr;
}

bool Chengyu::SidebarStyle::usesInsetTabs(const QWidget *widget) const
{
    return m_enabled && m_application == Application::Suite && widget && widget->inherits("Gwenview::SideBar");
}

int Chengyu::SidebarStyle::inset() const
{
    return sidebarMetrics().inset;
}

QRect Chengyu::SidebarStyle::insetRect(const QRect &rect) const
{
    const auto &metrics = sidebarMetrics();
    return rect.adjusted(metrics.inset, metrics.inset, -metrics.inset, -metrics.bottomInset);
}

void Chengyu::SidebarStyle::saveAutoFillBackground(QWidget *widget) const
{
    const auto *sidebar = rootFor(widget);
    const auto *dock = qobject_cast<const QDockWidget *>(sidebar);
    if (sidebar && (widget == sidebar || (dock && widget == dock->widget()))
        && !widget->property("_chengyuSavedSidebarAutoFill").isValid()) {
        widget->setProperty("_chengyuSavedSidebarAutoFill", widget->autoFillBackground());
    }
}

void Chengyu::SidebarStyle::polish(QWidget *widget) const
{
    const auto *sidebar = rootFor(widget);
    if (!sidebar) {
        return;
    }
    if (widget == sidebar && !widget->property("_chengyuSavedSidebarBackground").isValid()) {
        widget->setProperty("_chengyuSavedSidebarBackground", widget->testAttribute(Qt::WA_StyledBackground));
        widget->setAttribute(Qt::WA_StyledBackground);
    }
    const auto *dock = qobject_cast<const QDockWidget *>(sidebar);
    if (widget == sidebar || (dock && widget == dock->widget())) {
        if (!widget->property("_chengyuSavedSidebarAutoFill").isValid()) {
            widget->setProperty("_chengyuSavedSidebarAutoFill", widget->autoFillBackground());
        }
        widget->setAutoFillBackground(false);
    }
    if (dock && widget == dock->widget() && !widget->property("_chengyuSavedSidebarMargins").isValid()) {
        const auto original = widget->contentsMargins();
        widget->setProperty("_chengyuSavedSidebarMargins", QVariant::fromValue(original));
        const auto &metrics = sidebarMetrics();
        widget->setContentsMargins(original + QMargins(2 * metrics.inset, metrics.inset, 2 * metrics.inset, metrics.bottomInset));
    }
    if (auto *view = qobject_cast<QAbstractScrollArea *>(widget); view && !view->property("_chengyuSavedSidebarViewport").isValid()) {
        view->setProperty("_chengyuSavedSidebarViewport", view->viewport()->autoFillBackground());
        view->viewport()->setAutoFillBackground(false);
        if (view == sidebar || view->inherits("KFilePlacesView")) {
            // The frame width insets the viewport independently of the contents margins.
            view->setProperty("_chengyuSavedSidebarFrame", view->frameStyle());
            view->setProperty("_chengyuSavedSidebarFrameWidth", view->lineWidth());
            view->setFrameStyle(QFrame::Box | QFrame::Plain);
            view->setLineWidth(2 * sidebarMetrics().inset);
        }
    }
}

void Chengyu::SidebarStyle::unpolish(QWidget *widget) const
{
    if (!m_enabled) {
        return;
    }
    if (const auto state = widget->property("_chengyuSavedSidebarBackground"); state.isValid()) {
        widget->setAttribute(Qt::WA_StyledBackground, state.toBool());
        widget->setProperty("_chengyuSavedSidebarBackground", {});
    }
    if (const auto state = widget->property("_chengyuSavedSidebarAutoFill"); state.isValid()) {
        widget->setAutoFillBackground(state.toBool());
        widget->setProperty("_chengyuSavedSidebarAutoFill", {});
    }
    if (const auto margins = widget->property("_chengyuSavedSidebarMargins"); margins.isValid()) {
        widget->setContentsMargins(margins.value<QMargins>());
        widget->setProperty("_chengyuSavedSidebarMargins", {});
    }
    if (auto *view = qobject_cast<QAbstractScrollArea *>(widget)) {
        const auto state = view->property("_chengyuSavedSidebarViewport");
        if (state.isValid()) {
            view->viewport()->setAutoFillBackground(state.toBool());
            view->setProperty("_chengyuSavedSidebarViewport", {});
        }
        if (const auto frame = view->property("_chengyuSavedSidebarFrame"); frame.isValid()) {
            view->setLineWidth(view->property("_chengyuSavedSidebarFrameWidth").toInt());
            view->setFrameStyle(frame.toInt());
            view->setProperty("_chengyuSavedSidebarFrame", {});
            view->setProperty("_chengyuSavedSidebarFrameWidth", {});
        }
    }
}

void Chengyu::SidebarStyle::drawSurface(QPainter &painter, const QStyleOption &option, const QColor &tint, bool glass) const
{
    const auto &metrics = sidebarMetrics();
    const QRectF rect = insetRect(option.rect);
    if (rect.isEmpty()) {
        return;
    }
    const qreal overlay = !glass && tint.lightnessF() > 0.5 ? 0 : 1;
    const auto channel = [opacity = metrics.surfaceOpacity, overlay](qreal value) {
        return (1 - opacity) * value + opacity * overlay;
    };
    const QColor fill = glass ? QColor::fromRgbF(1, 1, 1, metrics.surfaceOpacity)
                              : QColor::fromRgbF(channel(tint.redF()), channel(tint.greenF()), channel(tint.blueF()));
    QColor edge = surfaceEdge(tint);
    edge.setAlphaF(metrics.edgeOpacity);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    painter.setPen(QPen(edge, 0));
    painter.drawRoundedRect(rect, metrics.radius, metrics.radius);
    painter.restore();
}

bool Chengyu::SidebarStyle::drawRow(QPainter &painter, const QStyleOptionViewItem &item, const QWidget *widget) const
{
    if (!(item.state & (QStyle::State_Selected | QStyle::State_MouseOver | QStyle::State_HasFocus)) || !item.state.testFlag(QStyle::State_Enabled)) {
        return false;
    }
    // KFilePlacesView can call the application style without a widget argument.
    if (!widget) {
        widget = item.widget ? item.widget : dynamic_cast<const QWidget *>(painter.device());
    }
    if (!rootFor(widget)) {
        return false;
    }
    return drawItemBackground(painter, item);
}

bool Chengyu::SidebarStyle::drawItemBackground(QPainter &painter, const QStyleOption &item) const
{
    if (!(item.state & (QStyle::State_Selected | QStyle::State_MouseOver | QStyle::State_HasFocus)) || !item.state.testFlag(QStyle::State_Enabled)) {
        return false;
    }
    const bool selected = item.state.testFlag(QStyle::State_Selected);
    const bool focused = item.state.testFlag(QStyle::State_HasFocus);
    const auto &metrics = sidebarMetrics();
    QColor background = selected ? item.palette.color(QPalette::Active, QPalette::Highlight) : item.palette.color(QPalette::Text);
    background.setAlphaF(selected ? (item.state.testFlag(QStyle::State_Sunken) ? metrics.pressedOpacity : metrics.rowOpacity) : metrics.hoverOpacity);
    const QRectF rect = QRectF(item.rect).adjusted(metrics.inset, 1, -metrics.inset, -1);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(background);
    const auto focusColor = item.palette.color(QPalette::Active, selected ? QPalette::HighlightedText : QPalette::Highlight);
    painter.setPen(focused ? QPen(focusColor, 0) : QPen(Qt::NoPen));
    painter.drawRoundedRect(rect, metrics.rowRadius, metrics.rowRadius);
    painter.restore();
    return true;
}
