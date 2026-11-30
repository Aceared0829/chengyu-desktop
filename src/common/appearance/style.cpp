// SPDX-License-Identifier: GPL-2.0-or-later

#include "../glass/widgetframe.h"

#include <KWindowEffects>
#include <KColorScheme>
#include <KConfigWatcher>

#include <QApplication>
#include <QDialog>
#include <QEvent>
#include <QMainWindow>
#include <QMenu>
#include <QProxyStyle>
#include <QQuickWidget>
#include <QQmlContext>
#include <QScopedValueRollback>
#include <QStyleOption>
#include <QStylePlugin>
#include <QTimer>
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

class GlassStyle : public QProxyStyle
{
public:
    explicit GlassStyle(bool settings = false)
        : QProxyStyle(QStringLiteral("Breeze"))
        , m_settings(settings)
    {
        if (m_settings) {
            m_watcher = KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("plasmarc")));
            m_materialRefresh.setSingleShot(true);
            connect(m_watcher.get(), &KConfigWatcher::configChanged, this, [this] {
                m_materialRefresh.start(0);
            });
            connect(&m_materialRefresh, &QTimer::timeout, this, &GlassStyle::refreshSettingsMaterial);
            qApp->installEventFilter(this);
            m_materialRefresh.start(0);
        }
    }

    void polish(QWidget *widget) override
    {
        // Popups publish their own rounded blur region and draw their own frame.
        if (!isPopup(widget)) {
            QProxyStyle::polish(widget);
        }
        if (m_settings) {
            if (auto *quick = qobject_cast<QQuickWidget *>(widget)) {
                updateQuickSurface(quick, m_glassSettings);
            }
        }
        if (!isGlassWindow(widget)) {
            return;
        }

        widget->setAttribute(Qt::WA_TranslucentBackground);
        if (!qobject_cast<QMenu *>(widget) && widget->windowType() != Qt::ToolTip) {
            widget->setAttribute(Qt::WA_NoSystemBackground, false);
            widget->setAttribute(Qt::WA_StyledBackground);
        }
        if (m_settings) {
            updateWindowMaterial(widget);
        } else {
            widget->installEventFilter(this);
        }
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
        if (m_settings && !m_glassSettings) {
            if (element == PE_FrameMenu) {
                return;
            }
            if (element == PE_PanelMenu || element == PE_PanelTipLabel) {
                Chengyu::drawPopupSurface(*painter, option->rect,
                                          option->palette.color(QPalette::Window),
                                          option->palette.color(QPalette::WindowText));
                return;
            }
            QProxyStyle::drawPrimitive(element, option, painter, widget);
            return;
        }
        if (element == PE_FrameMenu) {
            return;
        }
        if (element == PE_PanelMenu || element == PE_PanelTipLabel || (element == PE_Widget && isGlassWindow(widget))) {
            if (element != PE_Widget || isPopup(widget)) {
                Chengyu::drawGlassPopup(*painter, option->rect, option->palette.color(QPalette::WindowText));
            } else {
                painter->save();
                painter->setCompositionMode(QPainter::CompositionMode_Source);
                if (m_settings) {
                    // Quick widgets supply their own tint when composing into the window.
                    QRegion background(option->rect);
                    for (const auto *quick : widget->findChildren<QQuickWidget *>()) {
                        if (quick->isVisible()) {
                            background -= QRect(quick->mapTo(widget, QPoint()), quick->size());
                        }
                    }
                    painter->fillRect(option->rect, Qt::transparent);
                    painter->setClipRegion(background, Qt::IntersectClip);
                }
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
        if (m_settings && object == qApp && event->type() == QEvent::ApplicationPaletteChange && !m_refreshingSettingsMaterial) {
            m_materialRefresh.start(0);
        }
        if (event->type() != QEvent::Show && event->type() != QEvent::Resize) {
            return false;
        }
        auto *window = qobject_cast<QWidget *>(object);
        if (!isGlassWindow(window) || window->rect().isEmpty() || (!m_settings && qobject_cast<QMainWindow *>(window))) {
            return false;
        }
        auto *handle = window->windowHandle();
        if (!handle) {
            return false;
        }

        // Konsole's profile already drives blur on the main window.
        const auto region = isPopup(window) ? Chengyu::glassPopupRegion(window->rect()) : QRegion();
        KWindowEffects::enableBlurBehind(handle, !m_settings || m_glassSettings, region);
        if (m_settings && event->type() == QEvent::Resize) {
            window->update();
        }
        return false;
    }

private:
    void updateQuickSurface(QQuickWidget *quick, bool glass)
    {
        quick->rootContext()->setContextProperty(QStringLiteral("chengyuPlasmaTheme"), Chengyu::plasmaTheme());
        // The scene graph clears the texture directly and blends it as premultiplied alpha.
        const QColor tint = QColor::fromRgba(qPremultiply(Chengyu::glassWidgetTint().rgba()));
        quick->setClearColor(glass ? tint : QApplication::palette().color(QPalette::Window));
    }

    void refreshSettingsMaterial()
    {
        QScopedValueRollback refreshing(m_refreshingSettingsMaterial, true);
        m_glassSettings = Chengyu::glassEnabled();
        const QString path = m_glassSettings
            ? QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("chengyu/appearance/settings-glass.colors"))
            : QString();
        auto config = KSharedConfig::openConfig(path.isEmpty() ? QStringLiteral("kdeglobals") : path);
        qApp->setProperty("KDE_COLOR_SCHEME_PATH", path);
        QApplication::setPalette(KColorScheme::createApplicationPalette(config));
        for (auto *window : QApplication::topLevelWidgets()) {
            if (isGlassWindow(window)) {
                updateWindowMaterial(window);
            }
        }
    }

    void updateWindowMaterial(QWidget *window)
    {
        if (!isPopup(window)) {
            for (auto *quick : window->findChildren<QQuickWidget *>()) {
                updateQuickSurface(quick, m_glassSettings);
            }
        }
        if (auto *handle = window->windowHandle()) {
            const auto region = isPopup(window) ? Chengyu::glassPopupRegion(window->rect()) : QRegion();
            KWindowEffects::enableBlurBehind(handle, m_glassSettings, region);
        }
        window->update();
    }

    bool m_settings;
    bool m_glassSettings = Chengyu::glassEnabled();
    bool m_refreshingSettingsMaterial = false;
    KConfigWatcher::Ptr m_watcher;
    QTimer m_materialRefresh;
};
}

class ChengyuStylePlugin : public QStylePlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QStyleFactoryInterface_iid FILE "style.json")

public:
    QStyle *create(const QString &key) override
    {
        if (key.compare(QStringLiteral("ChengyuTerminal"), Qt::CaseInsensitive) == 0) {
            return new GlassStyle;
        }
        if (key.compare(QStringLiteral("ChengyuSettings"), Qt::CaseInsensitive) == 0) {
            return new GlassStyle(true);
        }
        return nullptr;
    }
};

#include "style.moc"
