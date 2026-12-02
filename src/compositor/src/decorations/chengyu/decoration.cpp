// SPDX-License-Identifier: GPL-2.0-or-later

#include "../../../../common/glass/material.h"

#include <KConfigWatcher>
#include <KDecoration3/DecoratedWindow>
#include <KDecoration3/Decoration>
#include <KDecoration3/DecorationButton>
#include <KDecoration3/DecorationButtonGroup>
#include <KDecoration3/DecorationSettings>
#include <KPluginFactory>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>

namespace
{
using namespace KDecoration3;
constexpr qreal windowRadius = 10;

class TrafficLight : public DecorationButton
{
public:
    TrafficLight(DecorationButtonType type, Decoration *decoration)
        : DecorationButton(type, decoration, decoration)
    {
        connect(this, &DecorationButton::hoveredChanged, this, [this] { update(); });
        connect(this, &DecorationButton::pressedChanged, this, [this] { update(); });
        connect(this, &DecorationButton::enabledChanged, this, [this] { update(); });
        connect(this, &DecorationButton::checkedChanged, this, [this] { update(); });
    }

    void paint(QPainter *painter, const QRectF &) override
    {
        QColor color;
        switch (type()) {
        case DecorationButtonType::Close:
            color = QColor(235, 81, 76);
            break;
        case DecorationButtonType::Minimize:
            color = QColor(246, 176, 34);
            break;
        case DecorationButtonType::Maximize:
            color = QColor(86, 194, 65);
            break;
        default:
            return;
        }
        if (!isEnabled()) {
            color = QColor(128, 135, 143);
        } else if (isPressed()) {
            color = color.darker(125);
        }
        const QPointF center = geometry().center();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        painter->drawEllipse(center, 6, 6);
        if (isHovered() && isEnabled()) {
            painter->setPen(QPen(color.darker(300), 1.1, Qt::SolidLine, Qt::RoundCap));
            if (type() == DecorationButtonType::Close) {
                painter->drawLine(center + QPointF(-2, -2), center + QPointF(2, 2));
                painter->drawLine(center + QPointF(-2, 2), center + QPointF(2, -2));
            } else {
                painter->drawLine(center + QPointF(-2.5, 0), center + QPointF(2.5, 0));
                if (type() == DecorationButtonType::Maximize && !isChecked()) {
                    painter->drawLine(center + QPointF(0, -2.5), center + QPointF(0, 2.5));
                }
            }
        }
        painter->restore();
    }
};

class ChengyuDecoration : public Decoration
{
    Q_OBJECT

public:
    ChengyuDecoration(QObject *parent, const QVariantList &args)
        : Decoration(parent, args)
    {
        setProperty("chengyuInsetOutline", true);
    }

    bool init() override
    {
        m_buttons = new DecorationButtonGroup(this);
        for (const auto type : {DecorationButtonType::Close, DecorationButtonType::Minimize, DecorationButtonType::Maximize}) {
            auto *button = new TrafficLight(type, this);
            button->setGeometry(QRectF(0, 0, 22, 30));
            m_buttons->addButton(button);
        }
        m_buttons->setPos(QPointF(7, 0));
        setResizeOnlyBorders(QMarginsF(5, 5, 5, 5));
        connect(window(), &DecoratedWindow::sizeChanged, this, &ChengyuDecoration::updateGeometry);
        connect(window(), &DecoratedWindow::adjacentScreenEdgesChanged, this, &ChengyuDecoration::updateGeometry);
        connect(window(), &DecoratedWindow::scaleChanged, this, &ChengyuDecoration::updateGeometry);
        connect(window(), &DecoratedWindow::maximizedChanged, this, &ChengyuDecoration::updateGeometry);
        connect(window(), &DecoratedWindow::captionChanged, this, [this] { update(); });
        connect(settings().get(), &DecorationSettings::fontChanged, this, [this] { update(); });
        m_themeWatcher = KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("plasmarc")));
        connect(m_themeWatcher.get(), &KConfigWatcher::configChanged, this, &ChengyuDecoration::updateMaterial);
        updateMaterial();
        return true;
    }

    void paint(QPainter *painter, const QRectF &repaintArea) override
    {
        const QRectF bar = titleBar();
        if (window()->adjacentScreenEdges() || window()->isMaximized()) {
            painter->fillRect(repaintArea, m_tint);
        } else {
            QPainterPath shape;
            shape.addRoundedRect(bar.adjusted(0, 0, 0, windowRadius), windowRadius, windowRadius);
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setClipRect(bar, Qt::IntersectClip);
            painter->fillPath(shape, m_tint);
            painter->restore();
        }
        const QRectF bounds = titleBar().adjusted(m_buttons->geometry().right() + 8, 0, -12, 0);
        if (bounds.width() > 0) {
            painter->setPen(m_foreground);
            painter->setFont(settings()->font());
            const QFontMetricsF metrics(painter->font());
            painter->drawText(bounds, Qt::AlignCenter, metrics.elidedText(window()->caption(), Qt::ElideRight, bounds.width()));
        }
        m_buttons->paint(painter, repaintArea);
    }

private:
    void updateMaterial()
    {
        const auto theme = Chengyu::plasmaTheme();
        m_glass = Chengyu::isGlass(theme);
        const bool light = theme == u"chengyu-light";
        const bool lightGlass = theme == u"chengyu-light-glass";
        m_tint = m_glass ? Chengyu::glassTint(lightGlass) : Chengyu::solidTint(light);
        m_foreground = light ? QColor(25, 35, 48) : Chengyu::glassForeground(lightGlass);
        updateGeometry();
    }

    void updateGeometry()
    {
        const auto edges = window()->adjacentScreenEdges();
        const BorderRadius radius(edges || window()->isMaximized() ? 0 : windowRadius);
        const BorderOutline outline = window()->isMaximized() ? BorderOutline()
            : BorderOutline(1.0 / window()->scale(), Chengyu::surfaceEdge(m_tint), radius);
        setState([&](DecorationState *state) {
            state->setBorders(QMarginsF(0, 30, 0, 0));
            state->setBorderRadius(radius);
            state->setBorderOutline(outline);
        });
        const QRectF bar(0, 0, window()->size().width(), 30);
        setTitleBar(bar);
        setBlurRegion(m_glass ? QRegion(bar.toRect()) : QRegion());
        update();
    }

    DecorationButtonGroup *m_buttons = nullptr;
    KConfigWatcher::Ptr m_themeWatcher;
    QColor m_tint;
    QColor m_foreground;
    bool m_glass = false;
};
}

K_PLUGIN_FACTORY_WITH_JSON(ChengyuDecorationFactory, "metadata.json", registerPlugin<ChengyuDecoration>();)

#include "decoration.moc"
