// SPDX-License-Identifier: GPL-2.0-or-later

#include "../common/glassmaterial.h"

#include <KWindowEffects>

#include <QDialog>
#include <QEvent>
#include <QMainWindow>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QProxyStyle>
#include <QStyleOption>
#include <QStylePlugin>
#include <QWindow>

#include <algorithm>

namespace
{
constexpr int popupRadius = 10;

bool isPopup(const QWidget *widget)
{
    return widget && (widget->windowType() == Qt::Popup || widget->windowType() == Qt::ToolTip);
}

bool isGlassWindow(const QWidget *widget)
{
    return widget && widget->isWindow() && (isPopup(widget) || qobject_cast<const QMainWindow *>(widget) || qobject_cast<const QDialog *>(widget));
}

QPainterPath popupOutline(const QRectF &bounds)
{
    QPainterPath shape;
    shape.addRoundedRect(bounds, popupRadius, popupRadius);
    return shape;
}

class TerminalStyle : public QProxyStyle
{
public:
    TerminalStyle()
        : QProxyStyle(QStringLiteral("Breeze"))
    {
    }

    void polish(QWidget *widget) override
    {
        // Popups publish their own rounded blur region and draw their own frame.
        if (!isPopup(widget)) {
            QProxyStyle::polish(widget);
        }
        if (!isGlassWindow(widget)) {
            return;
        }

        widget->setAttribute(Qt::WA_TranslucentBackground);
        if (!qobject_cast<QMenu *>(widget) && widget->windowType() != Qt::ToolTip) {
            widget->setAttribute(Qt::WA_NoSystemBackground, false);
            widget->setAttribute(Qt::WA_StyledBackground);
        }
        widget->installEventFilter(this);
    }

    void unpolish(QWidget *widget) override
    {
        widget->removeEventFilter(this);
        if (!isPopup(widget)) {
            QProxyStyle::unpolish(widget);
        }
    }

    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override
    {
        const int value = QProxyStyle::pixelMetric(metric, option, widget);
        return metric == PM_MenuVMargin ? std::max(6, value) : value;
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override
    {
        if (element == PE_FrameMenu) {
            return;
        }
        if (element == PE_PanelMenu || element == PE_PanelTipLabel || (element == PE_Widget && isGlassWindow(widget))) {
            const bool popup = element != PE_Widget || isPopup(widget);
            const bool blurAvailable = KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind);
            auto surface = Chengyu::glassTint();
            if (!blurAvailable) {
                surface.setAlpha(255);
            }

            painter->save();
            if (popup) {
                painter->setRenderHint(QPainter::Antialiasing);
                const QRectF bounds = QRectF(option->rect).adjusted(0.5, 0.5, -0.5, -0.5);
                const auto shape = popupOutline(bounds);
                QLinearGradient tint(bounds.topLeft(), bounds.bottomLeft());
                tint.setColorAt(0, surface.lighter(110));
                tint.setColorAt(1, surface);
                painter->fillPath(shape, tint);
                auto highlight = option->palette.color(QPalette::WindowText);
                highlight.setAlphaF(0.22);
                painter->strokePath(shape, QPen(highlight));
            } else {
                painter->setCompositionMode(QPainter::CompositionMode_Source);
                painter->fillRect(option->rect, surface);
            }
            painter->restore();
            return;
        }

        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() != QEvent::Show && event->type() != QEvent::Resize && event->type() != QEvent::PlatformSurface) {
            return false;
        }
        auto *window = qobject_cast<QWidget *>(object);
        auto *handle = window ? window->windowHandle() : nullptr;
        if (!handle || window->rect().isEmpty() || qobject_cast<QMainWindow *>(window)) {
            return false;
        }

        // Konsole's profile already drives blur on the main window.
        const auto region = isPopup(window) ? QRegion(popupOutline(QRectF(window->rect())).toFillPolygon().toPolygon()) : QRegion(window->rect());
        KWindowEffects::enableBlurBehind(handle, true, region);
        return false;
    }
};
}

class TerminalStylePlugin : public QStylePlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QStyleFactoryInterface_iid FILE "terminalstyle.json")

public:
    QStyle *create(const QString &key) override
    {
        return key.compare(QStringLiteral("ChengyuTerminal"), Qt::CaseInsensitive) == 0 ? new TerminalStyle : nullptr;
    }
};

#include "terminalstyle.moc"
