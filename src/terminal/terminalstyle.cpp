// SPDX-License-Identifier: GPL-2.0-or-later

#include "../common/glass/widgetframe.h"

#include <KWindowEffects>

#include <QDialog>
#include <QEvent>
#include <QMainWindow>
#include <QMenu>
#include <QProxyStyle>
#include <QStyleOption>
#include <QStylePlugin>
#include <QWindow>

#include <algorithm>

namespace
{
bool isPopup(const QWidget *widget)
{
    return widget && (widget->windowType() == Qt::Popup || widget->windowType() == Qt::ToolTip);
}

bool isGlassWindow(const QWidget *widget)
{
    return widget && widget->isWindow() && (isPopup(widget) || qobject_cast<const QMainWindow *>(widget) || qobject_cast<const QDialog *>(widget));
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
        if (isGlassWindow(widget) && !qobject_cast<QMainWindow *>(widget)) {
            if (auto *window = widget->windowHandle()) {
                KWindowEffects::enableBlurBehind(window, false);
            }
        }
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
            if (element != PE_Widget || isPopup(widget)) {
                Chengyu::drawGlassPopup(*painter, option->rect, option->palette.color(QPalette::WindowText));
            } else {
                painter->save();
                painter->setCompositionMode(QPainter::CompositionMode_Source);
                painter->fillRect(option->rect, Chengyu::glassWidgetTint());
                painter->restore();
            }
            return;
        }

        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() != QEvent::Show && event->type() != QEvent::Resize) {
            return false;
        }
        auto *window = qobject_cast<QWidget *>(object);
        auto *handle = window ? window->windowHandle() : nullptr;
        if (!handle || window->rect().isEmpty() || qobject_cast<QMainWindow *>(window)) {
            return false;
        }

        // Konsole's profile already drives blur on the main window.
        const auto region = isPopup(window) ? Chengyu::glassPopupRegion(window->rect()) : QRegion(window->rect());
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
