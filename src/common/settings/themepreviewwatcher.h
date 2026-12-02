// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "themepreviewstate.h"
#include "../glass/theme.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QObject>

namespace Chengyu
{
class ThemePreviewWatcher : public QObject
{
    Q_OBJECT

public:
    explicit ThemePreviewWatcher(QObject *parent)
        : QObject(parent)
        , m_service(QStringLiteral("org.kde.plasmashell"))
        , m_path(QStringLiteral("/PlasmaShell"))
        , m_interface(QStringLiteral("org.kde.PlasmaShell"))
    {
        auto bus = QDBusConnection::sessionBus();
        bus.connect(m_service, m_path, m_interface, QStringLiteral("chengyuThemePreviewChanged"), this, SLOT(setPreview(QString)));
        auto *watcher = new QDBusServiceWatcher(m_service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &owner) {
            setPreview({});
            if (!owner.isEmpty()) {
                fetchPreview();
            }
        });
        fetchPreview();
    }

private Q_SLOTS:
    void setPreview(const QString &theme)
    {
        ++m_revision;
        if (theme != m_theme && (theme.isEmpty() || isPanelTheme(theme))) {
            m_theme = theme;
            setLocalThemePreview(theme);
        }
    }

private:
    void fetchPreview()
    {
        auto request = QDBusMessage::createMethodCall(m_service, m_path, m_interface, QStringLiteral("chengyuThemePreview"));
        request.setAutoStartService(false);
        auto *call = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, 1500), this);
        connect(call, &QDBusPendingCallWatcher::finished, this, [this, revision = m_revision](QDBusPendingCallWatcher *finished) {
            const QDBusPendingReply<QString> reply = *finished;
            finished->deleteLater();
            if (revision == m_revision && !reply.isError()) {
                setPreview(reply.value());
            }
        });
    }

    const QString m_service;
    const QString m_path;
    const QString m_interface;
    QString m_theme;
    quint64 m_revision = 0;
};
}
