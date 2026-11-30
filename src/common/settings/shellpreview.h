// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>

namespace Chengyu
{
inline bool shellPreview(const QString &method, const QVariantList &arguments)
{
    auto request = QDBusMessage::createMethodCall(QStringLiteral("org.kde.plasmashell"),
                                                  QStringLiteral("/PlasmaShell"),
                                                  QStringLiteral("org.kde.PlasmaShell"),
                                                  method);
    request.setArguments(arguments);
    const QDBusReply<bool> reply = QDBusConnection::sessionBus().call(request, QDBus::Block, 1500);
    return reply.isValid() && reply.value();
}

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

    bool update(const QVariantList &arguments)
    {
        const bool accepted = shellPreview(m_method, arguments);
        m_active = m_active || accepted;
        return accepted;
    }

    bool commit(const QVariantList &arguments)
    {
        const bool accepted = shellPreview(m_method, arguments);
        if (accepted) {
            m_active = false;
        }
        return accepted;
    }

    void reset()
    {
        if (m_active) {
            shellPreview(m_method, m_resetArguments);
            m_active = false;
        }
    }

private:
    const QString m_method;
    const QVariantList m_resetArguments;
    bool m_active = false;
};
}
