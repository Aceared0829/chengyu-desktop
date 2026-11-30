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

const QString &glassColorScheme()
{
    static const QString path = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("chengyu/appearance/settings-glass.colors"));
    return path;
}

class GlassStyle : public QProxyStyle
{
public:
    enum class Application { Terminal, Settings, Dolphin };

    explicit GlassStyle(Application application)
        : QProxyStyle(QStringLiteral("Breeze"))
        , m_application(application)
    {
        if (followsTheme()) {
            readMaterial();
            m_watcher = KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("plasmarc")));
            m_materialRefresh.setSingleShot(true);
            connect(m_watcher.get(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group) {
                if (group.name() == u"Theme") {
                    m_materialRefresh.start(0);
                }
            });
            connect(&m_materialRefresh, &QTimer::timeout, this, &GlassStyle::refreshMaterial);
            qApp->installEventFilter(this);
            m_materialRefresh.start(0);
        }
    }

    void polish(QPalette &palette) override
    {
        QProxyStyle::polish(palette);
        if (followsTheme()) {
            // Use the selected material before any queued refresh can run.
            const QString path = colorSchemePath();
            if (!path.isEmpty()) {
                palette = KColorScheme::createApplicationPalette(KSharedConfig::openConfig(path));
            }
        }
    }

    void polish(QWidget *widget) override
    {
        // Popups publish their own rounded blur region and draw their own frame.
        if (!isPopup(widget)) {
            QProxyStyle::polish(widget);
        }
        if (m_application == Application::Dolphin && widget->inherits("KItemListContainerViewport")) {
            updateFileViewMaterial(widget);
        }
        if (m_application == Application::Settings) {
            if (auto *quick = qobject_cast<QQuickWidget *>(widget)) {
                updateQuickSurface(quick);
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
        if (followsTheme()) {
            updateWindowMaterial(widget);
        } else {
            widget->installEventFilter(this);
        }
    }

    void unpolish(QWidget *widget) override
    {
        widget->removeEventFilter(this);
        if (isGlassWindow(widget) && (followsTheme() || !qobject_cast<QMainWindow *>(widget))) {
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

    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override
    {
        if (m_application == Application::Dolphin && m_glass && (element == CE_Header || element == CE_HeaderSection)) {
            if (const auto *header = qstyleoption_cast<const QStyleOptionHeader *>(option)) {
                auto glassHeader = *header;
                glassHeader.palette.setColor(QPalette::Button, Qt::transparent);
                QProxyStyle::drawControl(element, &glassHeader, painter, widget);
                return;
            }
        }
        QProxyStyle::drawControl(element, option, painter, widget);
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override
    {
        if (followsTheme() && !m_glass) {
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
        if (element == PE_Frame && m_application == Application::Dolphin && widget && widget->inherits("DolphinStatusBar")) {
            // The floating status pill is drawn over the item view in the same backing store.
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setCompositionMode(QPainter::CompositionMode_Source);
            painter->fillPath(Chengyu::glassPopupOutline(QRectF(option->rect)), widgetTint());
            painter->restore();
        }
        if (element == PE_PanelMenu || element == PE_PanelTipLabel || (element == PE_Widget && isGlassWindow(widget))) {
            if (element != PE_Widget || isPopup(widget)) {
                Chengyu::drawPopupSurface(*painter, option->rect, widgetTint(), option->palette.color(QPalette::WindowText));
            } else {
                painter->save();
                painter->setCompositionMode(QPainter::CompositionMode_Source);
                if (m_application == Application::Settings) {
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
                painter->fillRect(option->rect, widgetTint());
                painter->restore();
            }
            return;
        }

        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (followsTheme() && object == qApp && event->type() == QEvent::ApplicationPaletteChange && !m_refreshingMaterial) {
            m_materialRefresh.start(0);
        }
        if (m_application == Application::Dolphin && event->type() == QEvent::Create) {
            auto *widget = qobject_cast<QWidget *>(object);
            if (widget && (widget->windowType() == Qt::Window || widget->windowType() == Qt::Dialog)) {
                // The native surface can be created before QWidget style polish.
                // Reserve its alpha channel for theme changes as well as startup.
                widget->setAttribute(Qt::WA_TranslucentBackground);
                widget->setAttribute(Qt::WA_NoSystemBackground, false);
            }
        }
        if (m_application == Application::Dolphin && event->type() == QEvent::PaletteChange) {
            auto *widget = qobject_cast<QWidget *>(object);
            if (widget && widget->inherits("KItemListContainerViewport")) {
                updateFileViewMaterial(widget);
            }
        }
        if (event->type() != QEvent::Show && event->type() != QEvent::Resize) {
            return false;
        }
        auto *window = qobject_cast<QWidget *>(object);
        if (!isGlassWindow(window) || window->rect().isEmpty() || (!followsTheme() && qobject_cast<QMainWindow *>(window))) {
            return false;
        }
        auto *handle = window->windowHandle();
        if (!handle) {
            return false;
        }

        // Konsole's profile already drives blur on the main window.
        const auto region = isPopup(window) ? Chengyu::glassPopupRegion(window->rect()) : QRegion();
        KWindowEffects::enableBlurBehind(handle, !followsTheme() || m_glass, region);
        if (m_application == Application::Settings && event->type() == QEvent::Resize) {
            window->update();
        }
        return false;
    }

private:
    bool followsTheme() const
    {
        return m_application != Application::Terminal;
    }

    QString colorSchemePath() const
    {
        if (m_glass) {
            return glassColorScheme();
        }
        if (m_application == Application::Dolphin) {
            // The file manager can keep its previous palette while KDE reloads the system scheme.
            if (m_plasmaTheme == u"chengyu-light" || m_plasmaTheme == u"chengyu-dark") {
                return QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                              m_plasmaTheme == u"chengyu-light" ? QStringLiteral("color-schemes/ChengyuLight.colors")
                                                                               : QStringLiteral("color-schemes/ChengyuDark.colors"));
            }
        }
        return {};
    }

    void updateFileViewMaterial(QWidget *viewport)
    {
        if (!m_glass) {
            return;
        }

        // Dolphin gives the inactive split pane its own translucent background.
        const auto role = viewport->backgroundRole();
        QPalette palette = viewport->palette();
        for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
            QColor background = palette.color(group, role);
            background.setAlpha(0);
            palette.setColor(group, role, background);
        }
        if (palette != viewport->palette()) {
            viewport->setPalette(palette);
        }
    }

    void updateQuickSurface(QQuickWidget *quick)
    {
        auto *context = quick->rootContext();
        const QString propertyName = QStringLiteral("chengyuPlasmaTheme");
        if (context->contextProperty(propertyName).toString() != m_plasmaTheme) {
            context->setContextProperty(propertyName, m_plasmaTheme);
        }
        // The scene graph clears the texture directly and blends it as premultiplied alpha.
        const QColor tint = QColor::fromRgba(qPremultiply(widgetTint().rgba()));
        quick->setClearColor(m_glass ? tint : QApplication::palette().color(QPalette::Window));
    }

    void readMaterial()
    {
        m_plasmaTheme = Chengyu::plasmaTheme();
        const bool session = Chengyu::isSession();
        m_glass = !session || Chengyu::isGlass(m_plasmaTheme);
        if (session) {
            m_sessionTint = Chengyu::glassTint(m_plasmaTheme == u"chengyu-light-glass");
        }
    }

    QColor widgetTint() const
    {
        return m_sessionTint.isValid() ? m_sessionTint : Chengyu::glassWidgetTint();
    }

    void refreshMaterial()
    {
        QScopedValueRollback refreshing(m_refreshingMaterial, true);
        readMaterial();
        const QString path = colorSchemePath();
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
        if (m_application == Application::Settings && !isPopup(window)) {
            for (auto *quick : window->findChildren<QQuickWidget *>()) {
                updateQuickSurface(quick);
            }
        }
        if (auto *handle = window->windowHandle()) {
            const auto region = isPopup(window) ? Chengyu::glassPopupRegion(window->rect()) : QRegion();
            KWindowEffects::enableBlurBehind(handle, m_glass, region);
        }
        window->update();
    }

    const Application m_application;
    QString m_plasmaTheme;
    QColor m_sessionTint;
    bool m_glass = true;
    bool m_refreshingMaterial = false;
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
            return new GlassStyle(GlassStyle::Application::Terminal);
        }
        if (key.compare(QStringLiteral("ChengyuSettings"), Qt::CaseInsensitive) == 0) {
            return new GlassStyle(GlassStyle::Application::Settings);
        }
        if (key.compare(QStringLiteral("ChengyuDolphin"), Qt::CaseInsensitive) == 0) {
            return new GlassStyle(GlassStyle::Application::Dolphin);
        }
        return nullptr;
    }
};

#include "style.moc"
