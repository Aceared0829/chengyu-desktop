// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArrayView>
#include <QStringView>
#include <QtGlobal>

#include <array>

namespace Chengyu
{
inline constexpr std::array<QStringView, 4> themes{
    u"org.chengyu.light", u"org.chengyu.dark", u"org.chengyu.light-glass", u"org.chengyu.desktop"
};

inline bool isSession()
{
    static const bool enabled = qgetenv("CHENGYU_SESSION") == QByteArrayView("1");
    return enabled;
}

inline bool isTheme(QStringView id)
{
    for (const auto theme : themes) {
        if (theme == id) {
            return true;
        }
    }
    return false;
}

inline bool isGlass(QStringView plasmaTheme)
{
    return plasmaTheme == u"chengyu-light-glass" || plasmaTheme == u"chengyu-dark-glass";
}
}
