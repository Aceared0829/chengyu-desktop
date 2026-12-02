// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "effect/animationeffect.h"

#include <QHash>
#include <QVariant>

namespace KWin
{

class Window;

class QuickTileTransition final : public AnimationEffect
{
public:
    static constexpr auto name = "chengyu-quick-tile";

    QuickTileTransition();
    ~QuickTileTransition() override;

    static void apply(Window *window, QuickTileMode mode);
    int requestedEffectChainPosition() const override;

protected:
    void animationEnded(EffectWindow *window, Attribute attribute, uint meta) override;

private:
    struct Pending {
        RectF from;
        QuickTileMode mode;
    };

    struct Motion {
        RectF from;
        RectF to;
        quint64 size;
        quint64 translation;
        QVariant previousBlur;
    };

    void manage(EffectWindow *window);
    void tile(Window *window, QuickTileMode mode);
    void start(EffectWindow *window, const RectF &from);
    RectF visibleGeometry(EffectWindow *window, const RectF &fallback) const;
    void stop(EffectWindow *window);

    QHash<EffectWindow *, Pending> m_pending;
    QHash<EffectWindow *, Motion> m_motion;
};

}
