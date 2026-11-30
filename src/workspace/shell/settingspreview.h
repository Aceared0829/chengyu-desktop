// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>

#include <functional>
#include <utility>

namespace Chengyu
{
// Keep a preview tied to the editor that started it. Losing the D-Bus
// connection has the same effect as closing the editor without applying.
class SettingsPreview
{
public:
    SettingsPreview()
        : m_watcher({}, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForUnregistration)
    {
        QObject::connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, &m_watcher, [this](const QString &owner) {
            if (owns(owner)) {
                reset();
            }
        });
    }

    ~SettingsPreview()
    {
        reset();
    }

    bool owns(const QString &owner) const
    {
        return !owner.isEmpty() && m_owner == owner;
    }

    void begin(const QString &owner, std::function<void()> rollback)
    {
        reset();
        m_owner = owner;
        m_rollback = std::move(rollback);
        if (owner.startsWith(u':')) {
            m_watcher.addWatchedService(owner);
        }
    }

    void reset()
    {
        auto rollback = std::exchange(m_rollback, {});
        commit();
        if (rollback) {
            rollback();
        }
    }

    void commit()
    {
        const auto owner = std::exchange(m_owner, {});
        if (owner.startsWith(u':')) {
            m_watcher.removeWatchedService(owner);
        }
        m_rollback = {};
    }

private:
    QDBusServiceWatcher m_watcher;
    QString m_owner;
    std::function<void()> m_rollback;
};
}
