// SPDX-License-Identifier: GPL-2.0-or-later

#include "../../settings/themepreviewstate.h"

#include <QCoreApplication>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QTemporaryDir profile;
    if (!profile.isValid()) {
        return 1;
    }
    qputenv("XDG_CONFIG_HOME", profile.path().toUtf8());
    QCoreApplication app(argc, argv);
    const QString file = QStringLiteral("plasmarc");
    const QString group = QStringLiteral("Theme");
    const QString original = QStringLiteral("chengyu-dark-glass");
    const QString preview = QStringLiteral("chengyu-light");
    const auto config = KSharedConfig::openConfig(file);
    config->group(group).writeEntry("name", original);
    if (!config->sync()) {
        return 2;
    }

    const auto watcher = KConfigWatcher::create(config);
    QString observed;
    QObject::connect(watcher.get(), &KConfigWatcher::configChanged, &app, [&](const KConfigGroup &changed, const QByteArrayList &keys) {
        if (changed.name() == group && keys.contains(QByteArrayLiteral("name"))) {
            observed = changed.readEntry("name");
        }
    });
    Chengyu::setLocalThemePreview(preview);
    if (observed != preview || config->group(group).readEntry("name") != preview) {
        return 3;
    }

    config->group(group).writeEntry("testOtherSetting", true);
    if (!config->sync() || KConfig(file, KConfig::SimpleConfig).group(group).readEntry("name") != original) {
        return 4;
    }

    // Apply may update the saved theme in a different process while preview is active.
    const QString committed = QStringLiteral("chengyu-light-glass");
    KConfig persisted(file, KConfig::SimpleConfig);
    persisted.group(group).writeEntry("name", committed);
    if (!persisted.sync()) {
        return 5;
    }
    Chengyu::setLocalThemePreview({});
    if (observed != committed || config->group(group).readEntry("name") != committed) {
        return 6;
    }
    return 0;
}
