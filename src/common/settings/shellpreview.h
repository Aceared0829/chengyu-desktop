// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <utility>

namespace Chengyu
{
class ShellPreview
{
    Q_DISABLE_COPY_MOVE(ShellPreview)

public:
    ShellPreview(const QString &method, const QVariantList &resetArguments)
        : m_method(method)
        , m_resetArguments(resetArguments)
    {
    }

    ~ShellPreview()
    {
        reset();
    }

    void update(const QVariantList &arguments)
    {
        m_active = send(arguments) || m_active;
    }

    void reset()
    {
        if (std::exchange(m_active, false)) {
            send(m_resetArguments);
        }
    }

private:
    bool send(const QVariantList &arguments) const
    {
        auto request = QDBusMessage::createMethodCall(QStringLiteral("org.kde.plasmashell"),
                                                      QStringLiteral("/PlasmaShell"),
                                                      QStringLiteral("org.kde.PlasmaShell"),
                                                      m_method);
        request.setAutoStartService(false);
        request.setArguments(arguments);
        return QDBusConnection::sessionBus().send(request);
    }

    const QString m_method;
    const QVariantList m_resetArguments;
    bool m_active = false;
};
}
