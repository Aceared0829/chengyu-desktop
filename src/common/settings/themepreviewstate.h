// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <KConfigGroup>
#include <KConfigWatcher>
#include <KSharedConfig>

namespace Chengyu
{
inline void setLocalThemePreview(const QString &theme)
{
    const auto config = KSharedConfig::openConfig(QStringLiteral("plasmarc"));
    const auto watcher = KConfigWatcher::create(config);
    config->reparseConfiguration();
    auto group = config->group(QStringLiteral("Theme"));
    if (!theme.isEmpty()) {
        // The shared libplasma watcher reads this process-local entry. Empty write
        // flags keep it out of sync(), even when another plasmarc key is saved.
        group.writeEntry("name", theme, KConfig::WriteConfigFlags{});
    }
    Q_EMIT watcher->configChanged(group, {QByteArrayLiteral("name")});
}
}
