// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "glass/theme.h"

#include <QKeySequence>
#include <KConfigGroup>
#include <KSharedConfig>

namespace Chengyu
{
inline QList<QKeySequence> defaultShortcuts(const QString &component, const QString &action, const QList<QKeySequence> &fallback)
{
    if (!isSession()) {
        return fallback;
    }

    static const auto config = KSharedConfig::openConfig(QStringLiteral("chengyu-shortcutsrc"), KConfig::NoGlobals);
    const auto group = config->group(component);
    if (!group.hasKey(action)) {
        return fallback;
    }

    QList<QKeySequence> shortcuts;
    const auto bindings = group.readEntry(action, QStringList());
    for (const auto &binding : bindings) {
        const auto shortcut = QKeySequence::fromString(binding, QKeySequence::PortableText);
        if (!shortcut.isEmpty()) {
            shortcuts.append(shortcut);
        }
    }
    return shortcuts;
}
}
