// SPDX-License-Identifier: GPL-2.0-or-later

#include "effect/quicktiletransition.h"

#include "effect/anidata_p.h"
#include "effect/effecthandler.h"
#include "window.h"

#include <cmath>

namespace KWin
{

using namespace std::chrono_literals;

QuickTileTransition::QuickTileTransition()
{
    connect(effects, &EffectsHandler::windowAdded, this, &QuickTileTransition::manage);
    for (auto *window : effects->stackingOrder()) {
        manage(window);
    }
    connect(effects, &EffectsHandler::windowClosed, this, [this](EffectWindow *window) {
        m_pending.remove(window);
        stop(window);
    });
}

QuickTileTransition::~QuickTileTransition()
{
    for (auto *window : m_motion.keys()) {
        stop(window);
    }
}

void QuickTileTransition::apply(Window *window, QuickTileMode mode)
{
    auto *transition = effects ? static_cast<QuickTileTransition *>(effects->findEffect(QString::fromLatin1(name))) : nullptr;
    if (transition) {
        transition->tile(window, mode);
    } else {
        window->handleQuickTileShortcut(mode);
    }
}

void QuickTileTransition::tile(Window *window, QuickTileMode mode)
{
    auto *effectWindow = window->effectWindow();
    const bool maximizing = window->maximizeMode() != MaximizeRestore && effects->isEffectLoaded(QStringLiteral("maximize"));
    if (!effectWindow || !effectWindow->isVisible() || effects->animationTimeFactor() <= 0
        || effects->activeFullScreenEffect() || maximizing) {
        window->handleQuickTileShortcut(mode);
        return;
    }

    const RectF before = window->frameGeometry();
    const RectF visible = visibleGeometry(effectWindow, before);
    const auto previousRequest = window->requestedTile();
    window->handleQuickTileShortcut(mode);
    if (previousRequest == window->requestedTile()) {
        return;
    }

    if (window->tile() == window->requestedTile()) {
        m_pending.remove(effectWindow);
        if (before != window->frameGeometry()) {
            start(effectWindow, visible);
        }
    } else {
        // Wayland clients commit the new frame after acknowledging the tile.
        m_pending.insert(effectWindow, {before, window->requestedQuickTileMode()});
    }
}

void QuickTileTransition::manage(EffectWindow *window)
{
    connect(window->window(), &Window::tileChanged, this, [this, window] {
        const auto pending = m_pending.constFind(window);
        if (pending == m_pending.cend()) {
            return;
        }
        if (pending->mode != window->window()->requestedQuickTileMode()) {
            m_pending.remove(window);
            return;
        }
        if (window->window()->tile() != window->window()->requestedTile()) {
            return;
        }
        const RectF from = visibleGeometry(window, m_pending.take(window).from);
        start(window, from);
    });
    connect(window, &EffectWindow::windowFrameGeometryChanged, this, [this](EffectWindow *window, const RectF &) {
        if (!m_pending.contains(window)) {
            stop(window);
        }
    });
    const auto interrupt = [this](EffectWindow *window) {
        m_pending.remove(window);
        stop(window);
    };
    connect(window, &EffectWindow::windowStartUserMovedResized, this, interrupt);
    connect(window, &EffectWindow::windowMaximizedStateAboutToChange, this, interrupt);
    connect(window, &EffectWindow::windowFullScreenChanged, this, interrupt);
}

void QuickTileTransition::start(EffectWindow *window, const RectF &from)
{
    stop(window);
    const RectF to = window->frameGeometry();
    if (from == to || from.isEmpty() || to.isEmpty() || !window->isVisible()
        || effects->animationTimeFactor() <= 0 || effects->activeFullScreenEffect()) {
        return;
    }

    const auto duration = animationTime(200ms);
    const QEasingCurve easing(QEasingCurve::OutCubic);
    const auto previousBlur = window->data(WindowForceBlurRole);
    window->setData(WindowForceBlurRole, true);
    // Size is anchored at the centre. Translate the centre in the same timeline.
    const auto size = animate(window, Size, 0, duration, FPx2(to.size()), easing, 0, FPx2(from.size()), false, false);
    const auto translation = animate(window, Translation, 0, duration, FPx2(0), easing, 0,
                                     FPx2(from.center() - to.center()), false, false);
    m_motion.insert(window, {from, to, size, translation, previousBlur});
}

RectF QuickTileTransition::visibleGeometry(EffectWindow *window, const RectF &fallback) const
{
    const auto motion = m_motion.constFind(window);
    const auto running = state().find(window);
    if (motion == m_motion.cend() || running == state().end()) {
        return fallback;
    }
    const qreal progress = running->second.first.front().timeLine.value();
    return RectF(std::lerp(motion->from.x(), motion->to.x(), progress),
                 std::lerp(motion->from.y(), motion->to.y(), progress),
                 std::lerp(motion->from.width(), motion->to.width(), progress),
                 std::lerp(motion->from.height(), motion->to.height(), progress));
}

void QuickTileTransition::stop(EffectWindow *window)
{
    const auto it = m_motion.constFind(window);
    if (it == m_motion.cend()) {
        return;
    }
    const auto motion = *it;
    m_motion.remove(window);
    cancel(motion.size);
    cancel(motion.translation);
    window->setData(WindowForceBlurRole, motion.previousBlur);
    window->addLayerRepaint(motion.from.united(motion.to).toAlignedRect());
}

void QuickTileTransition::animationEnded(EffectWindow *window, Attribute attribute, uint)
{
    if (attribute == Translation && m_motion.contains(window)) {
        window->setData(WindowForceBlurRole, m_motion.take(window).previousBlur);
    }
}

int QuickTileTransition::requestedEffectChainPosition() const
{
    return 15;
}

}
