// SPDX-License-Identifier: GPL-2.0-or-later

#include "../glass/widgetframe.h"
#include "../settings/themepreviewwatcher.h"
#include "style.h"
#include "sidebar.h"

#include <KWindowEffects>
#include <KColorScheme>
#include <KConfigWatcher>

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDialog>
#include <QDockWidget>
#include <QDynamicPropertyChangeEvent>
#include <QEvent>
#include <QGraphicsView>
#include <QHeaderView>
#include <QMainWindow>
#include <QMenu>
#include <QPlainTextEdit>
#include <QProxyStyle>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QQmlContext>
#include <QScopedValueRollback>
#include <QStyleOption>
#include <QTabBar>
#include <QTabWidget>
#include <QTextEdit>
#include <QTimer>
#include <QWindow>
#include <QXmlStreamReader>

#include <algorithm>

namespace
{
using Chengyu::Application;

bool isPopup(const QWidget *widget)
{
    return widget && (widget->windowType() == Qt::Popup || widget->windowType() == Qt::ToolTip);
}

bool isGlassWindow(const QWidget *widget)
{
    return widget && widget->isWindow() && (isPopup(widget) || qobject_cast<const QMainWindow *>(widget) || qobject_cast<const QDialog *>(widget));
}

const QString &glassColorScheme(bool light)
{
    static const QString darkPath = Chengyu::appearanceFile(u"settings-glass.colors");
    static const QString lightPath = Chengyu::appearanceFile(u"settings-light-glass.colors");
    return light ? lightPath : darkPath;
}

class GlassStyle : public QProxyStyle
{
public:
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
            if (Chengyu::isSession()) {
                new Chengyu::ThemePreviewWatcher(this);
            }
        }
    }

    void polish(QPalette &palette) override
    {
        QProxyStyle::polish(palette);
        if (followsTheme()) {
            // Use the selected material before any queued refresh can run.
            const QString path = colorSchemePath();
            if (!path.isEmpty()) {
                qApp->setProperty("KDE_COLOR_SCHEME_PATH", path);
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
            updateViewportBackground(widget);
        }
        if (isFileDialogContent(widget)) {
            if (auto *view = qobject_cast<QAbstractItemView *>(widget)) {
                updateViewportBackground(view->viewport());
            }
        }
        if (m_application == Application::Settings) {
            if (auto *header = qobject_cast<QHeaderView *>(widget)) {
                updateViewportBackground(header->viewport());
            }
            if (auto *quick = qobject_cast<QQuickWidget *>(widget)) {
                auto format = quick->format();
                if (format.alphaBufferSize() < 8 && !quick->quickWindow()->isSceneGraphInitialized()) {
                    format.setAlphaBufferSize(8);
                    quick->setFormat(format);
                }
                updateQuickSurface(quick);
            }
        }
        updateTerminalGlass(widget);
        updateSidebarWidget(widget);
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
        updateTerminalGlass(widget, false);
        restoreSidebarWidget(widget);
        if (isGlassWindow(widget) && !usesProfileBlur(widget)) {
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
        if (m_application == Application::Settings && widget && widget->window()->inherits("KMessageDialog")) {
            switch (metric) {
            case PM_MessageBoxIconSize:
                return std::min(32, value);
            case PM_LayoutLeftMargin:
            case PM_LayoutTopMargin:
            case PM_LayoutRightMargin:
            case PM_LayoutBottomMargin:
                return std::max(16, value);
            default:
                break;
            }
        }
        return metric == PM_MenuVMargin ? std::max(6, value) : value;
    }

    QRect subElementRect(SubElement element, const QStyleOption *option, const QWidget *widget) const override
    {
        if (m_application == Application::Suite && widget && widget->inherits("Gwenview::SideBar") && isSidebar(widget)) {
            switch (element) {
            case SE_TabWidgetTabBar:
            case SE_TabWidgetTabContents:
            case SE_TabWidgetTabPane:
                if (const auto *tabs = qstyleoption_cast<const QStyleOptionTabWidgetFrame *>(option)) {
                    auto insetTabs = *tabs;
                    const auto &metrics = Chengyu::sidebarMetrics();
                    insetTabs.rect.adjust(metrics.inset, metrics.inset, -metrics.inset, -metrics.bottomInset);
                    return QProxyStyle::subElementRect(element, &insetTabs, widget);
                }
                break;
            default:
                break;
            }
        }
        return QProxyStyle::subElementRect(element, option, widget);
    }

    QSize sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &contentsSize, const QWidget *widget) const override
    {
        auto size = QProxyStyle::sizeFromContents(type, option, contentsSize, widget);
        if (type == CT_ToolButton && glassControls()) {
            if (const auto *button = qstyleoption_cast<const QStyleOptionToolButton *>(option); button && hasDelayedMenu(*button)) {
                size.rwidth() += delayedMenuWidth(*button, widget);
            }
        }
        return size;
    }

    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override
    {
        if (element == CE_ShapedFrame && qobject_cast<const QAbstractItemView *>(widget) && sidebarFor(widget)) {
            return;
        }
        if (element == CE_ItemViewItem) {
            const auto *item = qstyleoption_cast<const QStyleOptionViewItem *>(option);
            if (item && sidebarFor(itemWidget(*item, painter, widget)) && drawSidebarRow(*painter, *item)) {
                auto label = *item;
                if (item->state.testFlag(State_Selected)) {
                    for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
                        label.palette.setBrush(group, QPalette::Text, item->palette.brush(group, QPalette::HighlightedText));
                    }
                }
                label.state &= ~(State_Selected | State_MouseOver | State_HasFocus);
                label.features.setFlag(QStyleOptionViewItem::Alternate, false);
                label.backgroundBrush = Qt::NoBrush;
                QProxyStyle::drawControl(element, &label, painter, widget);
                return;
            }
        }
        if (element == CE_DockWidgetTitle && sidebarFor(widget)) {
            if (const auto *dock = qstyleoption_cast<const QStyleOptionDockWidget *>(option)) {
                auto title = *dock;
                const int inset = Chengyu::sidebarMetrics().inset;
                title.rect.adjust(inset, 0, -inset, 0);
                QProxyStyle::drawControl(element, &title, painter, widget);
                return;
            }
        }
        if ((element == CE_TabBarTab || element == CE_TabBarTabShape)
            && (sidebarFor(widget) || (glassControls() && (isFileDialogContent(widget) || settingsGlass() || isTerminalControl(widget))))) {
            if (const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option)) {
                auto face = *tab;
                face.state.setFlag(State_On, tab->state.testFlag(State_Selected));
                Chengyu::drawGlassControl(*painter, face, widgetTint());
                if (element == CE_TabBarTab) {
                    QProxyStyle::drawControl(CE_TabBarTabLabel, tab, painter, widget);
                }
                return;
            }
        }
        if (glassControls() && (element == CE_PushButton || element == CE_PushButtonBevel)) {
            if (const auto *button = qstyleoption_cast<const QStyleOptionButton *>(option)) {
                if (!(button->features & QStyleOptionButton::Flat) || button->state & (State_MouseOver | State_Sunken | State_On | State_HasFocus)) {
                    Chengyu::drawGlassControl(*painter, *button, widgetTint());
                }
                if (element == CE_PushButton) {
                    auto label = *button;
                    label.rect = subElementRect(SE_PushButtonContents, button, widget);
                    QProxyStyle::drawControl(CE_PushButtonLabel, &label, painter, widget);
                }
                return;
            }
        }
        if (Chengyu::isSession() && element == CE_Splitter) {
            const QRect rect = option->rect;
            const bool vertical = option->state & State_Horizontal;
            drawDivider(*painter, vertical ? rect.topLeft() + QPoint(rect.width() / 2, 0) : rect.topLeft() + QPoint(0, rect.height() / 2),
                        vertical ? rect.height() : rect.width(), vertical, surface(option));
            return;
        }
        if (Chengyu::isSession() && element == CE_ToolBar) {
            if (const auto *toolbar = qstyleoption_cast<const QStyleOptionToolBar *>(option)) {
                if (!glassActive()) {
                    QProxyStyle::drawControl(element, option, painter, widget);
                }
                const QRect rect = toolbar->rect;
                const QColor background = surface(toolbar);
                switch (toolbar->toolBarArea) {
                case Qt::TopToolBarArea:
                    drawDivider(*painter, rect.bottomLeft(), rect.width(), false, background);
                    break;
                case Qt::BottomToolBarArea:
                    drawDivider(*painter, rect.topLeft(), rect.width(), false, background);
                    break;
                case Qt::LeftToolBarArea:
                    drawDivider(*painter, rect.topRight(), rect.height(), true, background);
                    break;
                case Qt::RightToolBarArea:
                    drawDivider(*painter, rect.topLeft(), rect.height(), true, background);
                    break;
                default:
                    break;
                }
                return;
            }
        }
        if (glassControls() && element == CE_ShapedFrame && isTerminalControl(widget)) {
            if (const auto *frame = qstyleoption_cast<const QStyleOptionFrame *>(option);
                frame && frame->frameShape != QFrame::NoFrame && isTerminalView(widget)) {
                auto face = *frame;
                face.state.setFlag(State_HasFocus, widget->hasFocus());
                Chengyu::drawGlassControl(*painter, face, widgetTint(), Chengyu::GlassControlSurface::Section);
                return;
            }
        }
        if (glassControls() && element == CE_DockWidgetTitle && isTerminalControl(widget)) {
            QProxyStyle::drawControl(element, option, painter, widget);
            drawDivider(*painter, QPoint(option->rect.left(), option->rect.bottom()), option->rect.width(), false, widgetTint());
            return;
        }
        if ((settingsGlass() || (m_application == Application::Suite && m_glass))
            && (element == CE_Header || element == CE_HeaderSection || element == CE_HeaderEmptyArea)) {
            const QRect rect = option->rect;
            drawDivider(*painter, rect.bottomLeft(), rect.width(), false, widgetTint());
            if (const auto *header = qstyleoption_cast<const QStyleOptionHeader *>(option)) {
                if (header->position != QStyleOptionHeader::End && header->position != QStyleOptionHeader::OnlyOneSection) {
                    const QPoint edge = option->direction == Qt::RightToLeft ? rect.topLeft() : rect.topRight();
                    drawDivider(*painter, edge, rect.height() - 1, true, widgetTint());
                }
                if (element == CE_Header) {
                    auto part = *header;
                    part.rect = subElementRect(SE_HeaderLabel, header, widget);
                    QProxyStyle::drawControl(CE_HeaderLabel, &part, painter, widget);
                    if (header->sortIndicator != QStyleOptionHeader::None) {
                        part.rect = subElementRect(SE_HeaderArrow, header, widget);
                        QProxyStyle::drawPrimitive(PE_IndicatorHeaderArrow, &part, painter, widget);
                    }
                }
            }
            return;
        }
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

    void drawComplexControl(ComplexControl control, const QStyleOptionComplex *option, QPainter *painter, const QWidget *widget) const override
    {
        if (glassControls() && control == CC_ComboBox) {
            if (const auto *combo = qstyleoption_cast<const QStyleOptionComboBox *>(option)) {
                if (combo->frame && (combo->subControls & SC_ComboBoxFrame)) {
                    const auto type = combo->editable ? Chengyu::GlassControlSurface::Input : Chengyu::GlassControlSurface::Button;
                    Chengyu::drawGlassControl(*painter, *combo, widgetTint(), type);
                }
                if (combo->subControls & SC_ComboBoxArrow) {
                    auto arrow = *combo;
                    arrow.rect = subControlRect(CC_ComboBox, combo, SC_ComboBoxArrow, widget);
                    QProxyStyle::drawPrimitive(PE_IndicatorArrowDown, &arrow, painter, widget);
                }
                return;
            }
        }
        if (glassControls() && control == CC_SpinBox) {
            if (const auto *spin = qstyleoption_cast<const QStyleOptionSpinBox *>(option)) {
                if (spin->frame && (spin->subControls & SC_SpinBoxFrame)) {
                    Chengyu::drawGlassControl(*painter, *spin, widgetTint(), Chengyu::GlassControlSurface::Input);
                }
                auto arrows = *spin;
                arrows.frame = false;
                arrows.subControls &= SC_SpinBoxUp | SC_SpinBoxDown;
                QProxyStyle::drawComplexControl(control, &arrows, painter, widget);
                return;
            }
        }
        if (glassControls() && control == CC_ToolButton) {
            if (const auto *button = qstyleoption_cast<const QStyleOptionToolButton *>(option)) {
                if ((button->subControls & SC_ToolButton)
                    && (button->state & (State_MouseOver | State_Sunken | State_On | State_HasFocus) || !(button->state & State_AutoRaise))) {
                    Chengyu::drawGlassControl(*painter, *button, widgetTint());
                }

                const bool delayed = hasDelayedMenu(*button);
                const auto bounds = button->rect;
                const int menuWidth = delayed ? delayedMenuWidth(*button, widget) : 0;
                if (delayed && bounds.width() > button->iconSize.width() + menuWidth) {
                    // A long-press hint needs its own space next to the main icon.
                    auto label = *button;
                    label.rect = visualRect(button->direction, bounds, bounds.adjusted(0, 0, -menuWidth, 0));
                    painter->save();
                    painter->setClipRect(label.rect, Qt::IntersectClip);
                    QProxyStyle::drawControl(CE_ToolButtonLabel, &label, painter, widget);
                    painter->restore();

                    auto arrow = *button;
                    arrow.rect = visualRect(button->direction, bounds, QRect(bounds.right() - menuWidth + 1, bounds.top(), menuWidth, bounds.height()));
                    arrow.state &= ~(State_MouseOver | State_Sunken | State_On);
                    QProxyStyle::drawPrimitive(PE_IndicatorArrowDown, &arrow, painter, widget);
                } else if (button->features.testFlag(QStyleOptionToolButton::MenuButtonPopup)) {
                    auto label = *button;
                    label.rect = subControlRect(CC_ToolButton, button, SC_ToolButton, widget);
                    QProxyStyle::drawControl(CE_ToolButtonLabel, &label, painter, widget);

                    auto arrow = *button;
                    arrow.rect = subControlRect(CC_ToolButton, button, SC_ToolButtonMenu, widget);
                    if (arrow.rect.isValid()) {
                        const bool rtl = button->direction == Qt::RightToLeft;
                        drawDivider(*painter, rtl ? arrow.rect.topRight() : arrow.rect.topLeft(), arrow.rect.height(), true, widgetTint());
                        arrow.state &= ~(State_MouseOver | State_Sunken | State_On);
                        QProxyStyle::drawPrimitive(PE_IndicatorArrowDown, &arrow, painter, widget);
                    }
                } else {
                    // Breeze places an inline arrow only when the label has room for it.
                    // Leave label and icon placement to Breeze while keeping our glass frame.
                    auto foreground = *button;
                    foreground.subControls.setFlag(SC_ToolButton, false);
                    if (delayed) {
                        foreground.features.setFlag(QStyleOptionToolButton::HasMenu, false);
                    }
                    QProxyStyle::drawComplexControl(control, &foreground, painter, widget);
                }
                return;
            }
        }
        QProxyStyle::drawComplexControl(control, option, painter, widget);
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override
    {
        if (element == PE_Widget && isSidebar(widget)) {
            drawSidebarSurface(*painter, *option);
            return;
        }
        if (element == PE_PanelItemViewItem) {
            if (const auto *item = qstyleoption_cast<const QStyleOptionViewItem *>(option);
                item && sidebarFor(itemWidget(*item, painter, widget)) && drawSidebarRow(*painter, *item)) {
                return;
            }
        }
        if ((element == PE_FrameDockWidget || element == PE_FrameTabWidget
             || (element == PE_Frame && qobject_cast<const QAbstractScrollArea *>(widget)))
            && sidebarFor(widget)) {
            return;
        }
        if (element == PE_FrameMenu) {
            return;
        }
        if (glassControls() && element == PE_PanelLineEdit) {
            Chengyu::drawGlassControl(*painter, *option, widgetTint(), Chengyu::GlassControlSurface::Input);
            return;
        }
        if (glassControls() && (element == PE_IndicatorCheckBox || element == PE_IndicatorRadioButton)) {
            const bool radio = element == PE_IndicatorRadioButton;
            auto indicator = *option;
            indicator.state.setFlag(State_HasFocus, false);
            Chengyu::drawGlassControl(*painter, indicator, widgetTint(), Chengyu::GlassControlSurface::Input, radio ? option->rect.height() / 2.0 : 4);
            if (option->state & (State_On | State_NoChange)) {
                const QRectF rect(option->rect);
                const auto center = rect.center();
                const QColor mark = option->palette.color(QPalette::Text);
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                if (radio) {
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(mark);
                    painter->drawEllipse(center, rect.width() * 0.23, rect.height() * 0.23);
                } else {
                    painter->setPen(QPen(mark, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    const qreal x = rect.width() * 0.25;
                    const qreal y = rect.height() * 0.23;
                    if (option->state.testFlag(State_NoChange)) {
                        painter->drawLine(center - QPointF(x, 0), center + QPointF(x, 0));
                    } else {
                        painter->drawPolyline(QPolygonF{center + QPointF(-x, 0), center + QPointF(-x / 3, y), center + QPointF(x, -y)});
                    }
                }
                painter->restore();
            }
            return;
        }
        if (glassControls() && element == PE_Widget && isSearchBar(widget)) {
            const auto tint = Chengyu::glassDialogTint(m_plasmaTheme == u"chengyu-light-glass");
            Chengyu::drawGlassControl(*painter, *option, tint, Chengyu::GlassControlSurface::Overlay, 8);
            return;
        }
        if (glassControls() && element == PE_FrameTabWidget && isTerminalControl(widget)) {
            const auto *tabs = qobject_cast<const QTabWidget *>(widget);
            const auto *page = tabs ? tabs->currentWidget() : nullptr;
            // The Quick Commands tab already has a framed editor over nearly the whole pane.
            if (!page || (!page->findChild<QPlainTextEdit *>(QStringLiteral("command"))
                          && !page->findChild<QPlainTextEdit *>(QStringLiteral("warning")))) {
                Chengyu::drawGlassControl(*painter, *option, widgetTint(), Chengyu::GlassControlSurface::Section);
            }
            return;
        }
        if (glassControls() && element == PE_Frame && isFileDialogContent(widget) && qobject_cast<const QAbstractItemView *>(widget)) {
            if (const auto *frame = qstyleoption_cast<const QStyleOptionFrame *>(option)) {
                // Breeze paints the frame's interior separately from the scrolling viewport.
                auto glassFrame = *frame;
                glassFrame.palette.setColor(QPalette::Base, Qt::transparent);
                QProxyStyle::drawPrimitive(element, &glassFrame, painter, widget);
                return;
            }
        }
        if (element == PE_FrameTabBarBase && ((m_application == Application::Terminal && Chengyu::isSession())
                                           || (glassControls() && isFileDialogContent(widget)))) {
            if (const auto *tabs = qstyleoption_cast<const QStyleOptionTabBarBase *>(option)) {
                const QRect rect = tabs->rect;
                switch (tabs->shape) {
                case QTabBar::RoundedNorth:
                case QTabBar::TriangularNorth:
                    drawDivider(*painter, rect.bottomLeft(), rect.width(), false, surface(tabs));
                    break;
                case QTabBar::RoundedSouth:
                case QTabBar::TriangularSouth:
                    drawDivider(*painter, rect.topLeft(), rect.width(), false, surface(tabs));
                    break;
                case QTabBar::RoundedWest:
                case QTabBar::TriangularWest:
                    drawDivider(*painter, rect.topRight(), rect.height(), true, surface(tabs));
                    break;
                case QTabBar::RoundedEast:
                case QTabBar::TriangularEast:
                    drawDivider(*painter, rect.topLeft(), rect.height(), true, surface(tabs));
                    break;
                }
                return;
            }
        }
        if (element == PE_Frame && m_application == Application::Dolphin && widget && widget->inherits("DolphinStatusBar")) {
            // The floating status pill is drawn over the item view in the same backing store.
            painter->save();
            painter->setCompositionMode(QPainter::CompositionMode_Source);
            Chengyu::drawPopupSurface(*painter, option->rect, surface(option));
            painter->restore();
            return;
        }
        if (element == PE_PanelMenu || element == PE_PanelTipLabel) {
            Chengyu::drawPopupSurface(*painter, option->rect, surface(option));
            return;
        }
        if (element == PE_Widget && isGlassWindow(widget)) {
            if (isPopup(widget)) {
                Chengyu::drawPopupSurface(*painter, option->rect, surface(option));
                return;
            }
            if (!glassActive()) {
                painter->fillRect(option->rect, QApplication::palette().color(QPalette::Window));
                return;
            }
            painter->save();
            painter->setCompositionMode(QPainter::CompositionMode_Source);
            if (m_application == Application::Settings) {
                // Quick widgets supply their own tint when composing into the window.
                QRegion background(option->rect);
                for (const auto *quick : widget->findChildren<QQuickWidget *>()) {
                    if (quick->isVisible() && quick->window() == widget) {
                        background -= quick->visibleRegion().translated(quick->mapTo(widget, QPoint()));
                    }
                }
                painter->fillRect(option->rect, Qt::transparent);
                painter->setClipRegion(background, Qt::IntersectClip);
            }
            const auto tint = m_application == Application::Settings && widget->inherits("KMessageDialog")
                ? Chengyu::glassDialogTint(m_plasmaTheme == u"chengyu-light-glass")
                : widgetTint();
            painter->fillRect(option->rect, tint);
            painter->restore();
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
        if (m_application == Application::Suite) {
            if (object == qApp && event->type() == QEvent::DynamicPropertyChange
                && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "_chengyuPreservePalette") {
                m_materialRefresh.start(0);
            }
            const bool glassRequestChanged = event->type() == QEvent::DynamicPropertyChange
                && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "_chengyuGlassWindow";
            if (event->type() == QEvent::Show || glassRequestChanged) {
                if (auto *quick = qobject_cast<QQuickWindow *>(object); isSuiteQuickWindow(quick)) {
                    updateSuiteQuickWindow(quick);
                }
            }
        }
        if (m_application != Application::Terminal && event->type() == QEvent::Create) {
            auto *widget = qobject_cast<QWidget *>(object);
            if (widget && (widget->windowType() == Qt::Window || widget->windowType() == Qt::Dialog)) {
                // The native surface can be created before QWidget style polish.
                // Reserve its alpha channel for theme changes as well as startup.
                widget->setAttribute(Qt::WA_TranslucentBackground);
                widget->setAttribute(Qt::WA_NoSystemBackground, false);
            }
        }
        if (settingsGlass() && (event->type() == QEvent::Show || event->type() == QEvent::Hide
                               || event->type() == QEvent::Move || event->type() == QEvent::Resize)) {
            if (auto *quick = qobject_cast<QQuickWidget *>(object)) {
                quick->window()->update();
            }
        }
        if (m_application == Application::Terminal && event->type() == QEvent::Show && object->inherits("Konsole::TerminalDisplay")) {
            updateTerminalColorScheme();
        }
        if (event->type() == QEvent::PaletteChange) {
            if (auto *view = qobject_cast<QAbstractItemView *>(object); isFileDialogContent(view)) {
                updateViewportBackground(view->viewport());
            }
            if (m_application == Application::Dolphin) {
                auto *widget = qobject_cast<QWidget *>(object);
                if (widget && widget->inherits("KItemListContainerViewport")) {
                    updateViewportBackground(widget);
                }
            } else if (m_application == Application::Settings) {
                if (auto *header = qobject_cast<QHeaderView *>(object)) {
                    updateViewportBackground(header->viewport());
                }
            }
        }
        if (event->type() != QEvent::Show && event->type() != QEvent::Resize) {
            return false;
        }
        auto *window = qobject_cast<QWidget *>(object);
        if (event->type() == QEvent::Show && window) {
            updateSidebarWidget(window);
        }
        if (!isGlassWindow(window) || window->rect().isEmpty() || usesProfileBlur(window)) {
            return false;
        }
        // The whole-window blur follows the surface size. Only rounded popup
        // regions need to be recalculated on a resize.
        if (event->type() == QEvent::Show || isPopup(window)) {
            updateBlur(window);
        }
        if (m_application == Application::Settings && event->type() == QEvent::Resize) {
            window->update();
        }
        return false;
    }

private:
    bool isSidebar(const QWidget *widget) const
    {
        if (!widget || !Chengyu::isSession()) {
            return false;
        }
        if (m_application == Application::Dolphin && widget->inherits("DolphinDockWidget")) {
            const auto &name = widget->objectName();
            return name == u"placesDock" || name == u"foldersDock" || name == u"infoDock";
        }
        if (m_application == Application::Terminal && qobject_cast<const QDockWidget *>(widget)) {
            const auto &name = widget->objectName();
            return name == u"QuickCommandsDock" || name == u"SSHManagerDock";
        }
        return m_application == Application::Suite
            && (widget->inherits("Gwenview::SideBar") || (widget->objectName() == u"okular_sidebar" && qobject_cast<const QDockWidget *>(widget)));
    }

    const QWidget *sidebarFor(const QWidget *widget) const
    {
        for (auto *parent = widget; parent; parent = parent->parentWidget()) {
            if (isSidebar(parent)) {
                return parent;
            }
            if (parent->isWindow()) {
                break;
            }
        }
        return nullptr;
    }

    static const QWidget *itemWidget(const QStyleOptionViewItem &item, const QPainter *painter, const QWidget *widget)
    {
        if (widget) {
            return widget;
        }
        // Some delegates, including KFilePlacesView, call the application style
        // without its QWidget argument.
        return item.widget ? item.widget : dynamic_cast<const QWidget *>(painter->device());
    }

    void updateSidebarWidget(QWidget *widget) const
    {
        const auto *sidebar = sidebarFor(widget);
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
            const int inset = Chengyu::sidebarMetrics().inset;
            widget->setContentsMargins(original + QMargins(2 * inset, inset, 2 * inset, Chengyu::sidebarMetrics().bottomInset));
        }
        if (auto *view = qobject_cast<QAbstractScrollArea *>(widget); view && !view->property("_chengyuSavedSidebarViewport").isValid()) {
            view->setProperty("_chengyuSavedSidebarViewport", view->viewport()->autoFillBackground());
            view->viewport()->setAutoFillBackground(false);
            if (view->inherits("KFilePlacesView")) {
                // The dock's contents margins do not move QListView's viewport.
                view->setProperty("_chengyuSavedSidebarFrame", view->frameStyle());
                view->setProperty("_chengyuSavedSidebarFrameWidth", view->lineWidth());
                view->setFrameStyle(QFrame::Box | QFrame::Plain);
                view->setLineWidth(2 * Chengyu::sidebarMetrics().inset);
            }
        }
    }

    static void restoreSidebarWidget(QWidget *widget)
    {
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

    void drawSidebarSurface(QPainter &painter, const QStyleOption &option) const
    {
        const auto &metrics = Chengyu::sidebarMetrics();
        const QRectF rect = QRectF(option.rect).adjusted(metrics.inset, metrics.inset, -metrics.inset, -metrics.bottomInset);
        if (rect.isEmpty()) {
            return;
        }
        QColor fill = glassActive() ? QColor(Qt::white) : option.palette.color(QPalette::AlternateBase);
        if (glassActive()) {
            fill.setAlphaF(metrics.surfaceOpacity);
        }
        QColor edge = Chengyu::surfaceEdge(surface(&option));
        edge.setAlphaF(metrics.edgeOpacity);
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(fill);
        painter.setPen(QPen(edge, 0));
        painter.drawRoundedRect(rect, metrics.radius, metrics.radius);
        painter.restore();
    }

    static bool drawSidebarRow(QPainter &painter, const QStyleOptionViewItem &item)
    {
        const bool selected = item.state.testFlag(State_Selected);
        const bool hovered = item.state.testFlag(State_MouseOver);
        const bool focused = item.state.testFlag(State_HasFocus);
        if (!(selected || hovered || focused) || !item.state.testFlag(State_Enabled)) {
            return false;
        }
        const auto &metrics = Chengyu::sidebarMetrics();
        QColor background = item.palette.color(selected ? QPalette::Highlight : QPalette::Text);
        background.setAlphaF(selected ? (item.state.testFlag(State_Sunken) ? metrics.pressedOpacity : metrics.rowOpacity) : metrics.hoverOpacity);
        const QRectF rect = QRectF(item.rect).adjusted(metrics.inset, 1, -metrics.inset, -1);
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(background);
        painter.setPen(focused ? QPen(item.palette.color(selected ? QPalette::HighlightedText : QPalette::Highlight), 0) : QPen(Qt::NoPen));
        painter.drawRoundedRect(rect, metrics.rowRadius, metrics.rowRadius);
        painter.restore();
        return true;
    }

    bool isFileDialogContent(const QWidget *widget) const
    {
        return (m_application == Application::Shell || m_application == Application::Dolphin || m_application == Application::Suite)
            && widget && qobject_cast<const QDialog *>(widget->window());
    }

    static bool hasDelayedMenu(const QStyleOptionToolButton &button)
    {
        using ToolButton = QStyleOptionToolButton;
        return button.features.testFlag(ToolButton::HasMenu)
            && button.features.testFlag(ToolButton::PopupDelay)
            && !button.features.testFlag(ToolButton::MenuButtonPopup);
    }

    int delayedMenuWidth(const QStyleOptionToolButton &button, const QWidget *widget) const
    {
        return pixelMetric(PM_MenuButtonIndicator, &button, widget);
    }

    bool glassControls() const
    {
        return (m_application != Application::Terminal || Chengyu::isSession()) && glassActive();
    }

    bool isTerminalControl(const QWidget *widget) const
    {
        return m_application == Application::Terminal && Chengyu::isSession() && widget;
    }

    bool isSearchBar(const QWidget *widget) const
    {
        return isTerminalControl(widget) && widget->inherits("Konsole::IncrementalSearchBar");
    }

    bool isTerminalView(const QWidget *widget) const
    {
        return isTerminalControl(widget)
            && (qobject_cast<const QAbstractItemView *>(widget) || qobject_cast<const QTextEdit *>(widget) || qobject_cast<const QPlainTextEdit *>(widget));
    }

    void updateTerminalGlass(QWidget *widget, bool styled = true) const
    {
        const bool searchBar = isSearchBar(widget);
        auto *view = isTerminalView(widget) ? qobject_cast<QAbstractScrollArea *>(widget) : nullptr;
        if (searchBar || view) {
            QWidget *background = searchBar ? widget : view->viewport();
            const bool enabled = styled && glassActive() && (searchBar || view->frameShape() != QFrame::NoFrame);
            const auto previous = background->property("_chengyuOriginalAutoFillBackground");
            if (enabled && !previous.isValid()) {
                background->setProperty("_chengyuOriginalAutoFillBackground", background->autoFillBackground());
                background->setAutoFillBackground(false);
                if (searchBar) {
                    background->setProperty("_chengyuOriginalStyledBackground", background->testAttribute(Qt::WA_StyledBackground));
                    background->setAttribute(Qt::WA_StyledBackground);
                }
            } else if (!enabled && previous.isValid()) {
                background->setAutoFillBackground(previous.toBool());
                background->setProperty("_chengyuOriginalAutoFillBackground", {});
                if (searchBar) {
                    background->setAttribute(Qt::WA_StyledBackground, background->property("_chengyuOriginalStyledBackground").toBool());
                    background->setProperty("_chengyuOriginalStyledBackground", {});
                }
            }
            if (enabled || previous.isValid()) {
                background->update();
                widget->update();
            }
        }
    }

    bool settingsGlass() const
    {
        return m_application == Application::Settings && glassActive();
    }

    void updateBlur(QWidget *window)
    {
        auto *handle = window->windowHandle();
        if (!handle || !handle->handle() || usesProfileBlur(window)) {
            return;
        }
        const bool enabled = glassActive();
        const QRegion region = enabled && isPopup(window) ? Chengyu::glassPopupRegion(window->rect()) : QRegion();
        KWindowEffects::enableBlurBehind(handle, enabled, region);
    }

    bool glassActive() const
    {
        if (m_application == Application::Suite && qApp->property("_chengyuPreservePalette").toBool()) {
            return false;
        }
        return followsTheme() ? m_glass : Chengyu::glassEnabled();
    }

    QColor surface(const QStyleOption *option) const
    {
        return glassActive() ? widgetTint() : option->palette.color(QPalette::Window);
    }

    static void drawDivider(QPainter &painter, const QPoint &start, int length, bool vertical, const QColor &surface)
    {
        const qreal thickness = 1 / painter.device()->devicePixelRatioF();
        const QSizeF size(vertical ? thickness : length, vertical ? length : thickness);
        painter.fillRect(QRectF(start, size), Chengyu::surfaceEdge(surface, true));
    }

    bool followsTheme() const
    {
        return m_application != Application::Terminal || Chengyu::isSession();
    }

    bool usesProfileBlur(const QWidget *window) const
    {
        // Konsole's profile drives blur for the terminal scene.
        return m_application == Application::Terminal && qobject_cast<const QMainWindow *>(window);
    }

    QString colorSchemePath() const
    {
        if (m_application == Application::Shell) {
            if (!m_plasmaTheme.startsWith(u"chengyu-")) {
                return {};
            }
            return QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                          QStringLiteral("plasma/desktoptheme/") + m_plasmaTheme + QStringLiteral("/colors"));
        }
        if (m_glass) {
            return glassColorScheme(m_plasmaTheme == u"chengyu-light-glass");
        }
        if (m_plasmaTheme == u"chengyu-light" || m_plasmaTheme == u"chengyu-dark") {
            // The application can keep its previous palette while KDE reloads the system scheme.
            return QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                          m_plasmaTheme == u"chengyu-light" ? QStringLiteral("color-schemes/ChengyuLight.colors")
                                                                           : QStringLiteral("color-schemes/ChengyuDark.colors"));
        }
        return {};
    }

    void updateViewportBackground(QWidget *viewport)
    {
        // Table headers and file views fill their viewports separately from the frame.
        const auto role = viewport->backgroundRole();
        QPalette palette = viewport->palette();
        for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
            QColor background = QApplication::palette().color(group, role);
            if (m_glass) {
                background.setAlpha(0);
            }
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
            context->setContextProperties({
                {propertyName, m_plasmaTheme},
                {QStringLiteral("chengyuDialogTint"), Chengyu::glassDialogTint(m_plasmaTheme == u"chengyu-light-glass")},
            });
        }
        // The scene graph clears the texture directly and blends it as premultiplied alpha.
        const QColor tint = QColor::fromRgba(qPremultiply(widgetTint().rgba()));
        const auto color = m_glass ? tint : QApplication::palette().color(QPalette::Window);
        if (quick->quickWindow()->color() != color) {
            quick->setClearColor(color);
        }
    }

    bool isSuiteQuickWindow(const QQuickWindow *window) const
    {
        if (!window) {
            return false;
        }
        if (window->property("_chengyuGlassWindow").toBool()) {
            return true;
        }
        return qApp->property("_chengyuGlassQuickWindows").toBool()
            && (window->type() == Qt::Window || window->type() == Qt::Dialog);
    }

    void updateSuiteQuickWindow(QQuickWindow *window) const
    {
        const bool glass = m_glass
            && (QGuiApplication::platformName().startsWith(u"wayland") || KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind));
        window->setProperty("_chengyuGlassActive", glass);
        const auto fallbackRole = window->property("_chengyuSolidColorRole");
        const auto role = fallbackRole.isValid() ? static_cast<QPalette::ColorRole>(fallbackRole.toInt()) : QPalette::Window;
        window->setColor(glass ? QColor::fromRgba(qPremultiply(widgetTint().rgba())) : QApplication::palette().color(role));
        KWindowEffects::enableBlurBehind(window, glass);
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

    void updateTerminalColorScheme()
    {
        if (!Chengyu::isSession() || !Chengyu::isPanelTheme(m_plasmaTheme) || m_terminalSchemePending) {
            return;
        }
        const auto bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            return;
        }

        // Discover only the Konsole session objects in this process. A profile
        // property update changes their display without restarting the shells.
        const auto request = QDBusMessage::createMethodCall(bus.baseService(),
                                                           QStringLiteral("/Sessions"),
                                                           QStringLiteral("org.freedesktop.DBus.Introspectable"),
                                                           QStringLiteral("Introspect"));
        auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(request), this);
        m_terminalSchemePending = true;
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, bus](QDBusPendingCallWatcher *pending) {
            const QDBusPendingReply<QString> reply = *pending;
            pending->deleteLater();
            m_terminalSchemePending = false;
            if (reply.isError() || !Chengyu::isPanelTheme(m_plasmaTheme)) {
                return;
            }

            QXmlStreamReader sessions(reply.value());
            const QString schemeCommand = QStringLiteral("ColorScheme=") + m_plasmaTheme;
            while (!sessions.atEnd()) {
                sessions.readNext();
                if (!sessions.isStartElement() || sessions.name() != u"node") {
                    continue;
                }
                const auto name = sessions.attributes().value(u"name");
                if (name.isEmpty()) {
                    continue;
                }
                auto *session = bus.objectRegisteredAt(QStringLiteral("/Sessions/") + name.toString());
                if (session && session->inherits("Konsole::Session")
                    && session->property("_chengyuColorScheme").toString() != m_plasmaTheme) {
                    session->setProperty("_chengyuColorScheme", m_plasmaTheme);
                    QMetaObject::invokeMethod(session, "profileChangeCommandReceived", Qt::DirectConnection, Q_ARG(QString, schemeCommand));
                }
            }
        });
    }

    void refreshMaterial()
    {
        if (m_application == Application::Suite && qApp->property("_chengyuPreservePalette").toBool()) {
            return;
        }
        QScopedValueRollback refreshing(m_refreshingMaterial, true);
        const QString previousTheme = m_plasmaTheme;
        readMaterial();
        const QString path = colorSchemePath();
        auto config = KSharedConfig::openConfig(path.isEmpty() ? QStringLiteral("kdeglobals") : path);
        if (qApp->property("KDE_COLOR_SCHEME_PATH").toString() != path) {
            qApp->setProperty("KDE_COLOR_SCHEME_PATH", path);
        }
        const auto palette = KColorScheme::createApplicationPalette(config);
        if (palette != QApplication::palette()) {
            QApplication::setPalette(palette);
        }
        if (m_application == Application::Terminal && Chengyu::isSession()) {
            if (m_plasmaTheme != previousTheme) {
                updateTerminalColorScheme();
            }
            for (auto *widget : QApplication::allWidgets()) {
                updateTerminalGlass(widget);
            }
        }
        for (auto *window : QApplication::topLevelWidgets()) {
            if (isGlassWindow(window)) {
                updateWindowMaterial(window);
            }
        }
        if (m_application == Application::Suite) {
            for (auto *window : QGuiApplication::topLevelWindows()) {
                if (auto *quick = qobject_cast<QQuickWindow *>(window); isSuiteQuickWindow(quick)) {
                    updateSuiteQuickWindow(quick);
                }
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
        updateBlur(window);
        window->update();
    }

    const Application m_application;
    QString m_plasmaTheme;
    QColor m_sessionTint;
    bool m_glass = true;
    bool m_refreshingMaterial = false;
    bool m_terminalSchemePending = false;
    KConfigWatcher::Ptr m_watcher;
    QTimer m_materialRefresh;
};
}

QStyle *Chengyu::createAppearanceStyle(Application application)
{
    return new GlassStyle(application);
}
