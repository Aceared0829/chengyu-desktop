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
    , m_enabled(isSession() && (application == Application::Dolphin || application == Application::Terminal || application == Application::Suite))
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
        return (name == u"placesDock" || name == u"foldersDock" || name == u"infoDock") && widget->inherits("DolphinDockWidget");
    case Application::Terminal:
        return (name == u"QuickCommandsDock" || name == u"SSHManagerDock") && qobject_cast<const QDockWidget *>(widget);
    case Application::Suite:
        return (name == u"okular_sidebar" && qobject_cast<const QDockWidget *>(widget)) || widget->inherits("Gwenview::SideBar");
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
    if (const auto *dock = qobject_cast<const QDockWidget *>(sidebar); dock && widget == dock->widget()
        && !widget->property("_chengyuSavedSidebarMargins").isValid()) {
        const auto original = widget->contentsMargins();
        widget->setProperty("_chengyuSavedSidebarMargins", QVariant::fromValue(original));
        const auto &metrics = sidebarMetrics();
        widget->setContentsMargins(original + QMargins(2 * metrics.inset, metrics.inset, 2 * metrics.inset, metrics.bottomInset));
    }
    if (auto *view = qobject_cast<QAbstractScrollArea *>(widget); view && !view->property("_chengyuSavedSidebarViewport").isValid()) {
        view->setProperty("_chengyuSavedSidebarViewport", view->viewport()->autoFillBackground());
        view->viewport()->setAutoFillBackground(false);
        if (view->inherits("KFilePlacesView")) {
            // The dock's contents margins do not move QListView's viewport.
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
    QColor fill = glass ? QColor(Qt::white) : option.palette.color(QPalette::AlternateBase);
    if (glass) {
        fill.setAlphaF(metrics.surfaceOpacity);
    }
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
    const bool selected = item.state.testFlag(QStyle::State_Selected);
    const bool focused = item.state.testFlag(QStyle::State_HasFocus);
    const auto &metrics = sidebarMetrics();
    QColor background = item.palette.color(selected ? QPalette::Highlight : QPalette::Text);
    background.setAlphaF(selected ? (item.state.testFlag(QStyle::State_Sunken) ? metrics.pressedOpacity : metrics.rowOpacity) : metrics.hoverOpacity);
    const QRectF rect = QRectF(item.rect).adjusted(metrics.inset, 1, -metrics.inset, -1);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(background);
    painter.setPen(focused ? QPen(item.palette.color(selected ? QPalette::HighlightedText : QPalette::Highlight), 0) : QPen(Qt::NoPen));
    painter.drawRoundedRect(rect, metrics.rowRadius, metrics.rowRadius);
    painter.restore();
    return true;
}
