// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <KConfig>
#include <KConfigGroup>
#include <KProtocolManager>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QRegularExpression>
#include <QVariantMap>

namespace Chengyu
{
inline const QString proxyConfigFile = QStringLiteral("kioslaverc");
inline const QString proxyConfigGroup = QStringLiteral("Proxy Settings");

inline bool managedProxyMode()
{
    const KConfig config(QStringLiteral("chengyuproxyrc"), KConfig::NoGlobals);
    return config.group(QStringLiteral("Proxy")).readEntry(QStringLiteral("Managed"), false);
}

inline QString proxyEndpointUrl(QString stored)
{
    static const QRegularExpression port(QStringLiteral(" (\\d+)$"));
    return stored.replace(port, QStringLiteral(":\\1"));
}

inline const QVariantMap proxyDefaults{
    {QStringLiteral("ProxyType"), 0},
    {QStringLiteral("Proxy Config Script"), QString()},
    {QStringLiteral("httpProxy"), QString()},
    {QStringLiteral("httpsProxy"), QString()},
    {QStringLiteral("ftpProxy"), QString()},
    {QStringLiteral("socksProxy"), QString()},
    {QStringLiteral("NoProxyFor"), QString()},
    {QStringLiteral("ReversedException"), false},
    {QStringLiteral("ChengyuEnvHttp"), QString()},
    {QStringLiteral("ChengyuEnvHttps"), QString()},
    {QStringLiteral("ChengyuEnvFtp"), QString()},
    {QStringLiteral("ChengyuEnvSocks"), QString()},
    {QStringLiteral("ChengyuEnvExceptions"), QString()},
};

inline void reloadProxyConfig()
{
    KProtocolManager::reparseConfiguration();
    auto message = QDBusMessage::createSignal(QStringLiteral("/KIO/Scheduler"),
                                              QStringLiteral("org.kde.KIO.Scheduler"),
                                              QStringLiteral("reparseSlaveConfiguration"));
    message << QString();
    QDBusConnection::sessionBus().send(message);
}

inline QVariantMap readProxyConfig()
{
    const KConfig config(proxyConfigFile, KConfig::NoGlobals);
    const auto group = config.group(proxyConfigGroup);
    QVariantMap settings;
    for (auto it = proxyDefaults.cbegin(); it != proxyDefaults.cend(); ++it) {
        settings.insert(it.key(), group.readEntry(it.key(), it.value()));
    }
    return settings;
}

inline void writeProxyEntry(KConfigGroup &group, const QString &key, const QVariant &value)
{
    // libproxy parses this legacy boolean as a number.
    group.writeEntry(key, key == u"ReversedException" ? QVariant(int(value.toBool())) : value);
}

inline bool writeProxyConfig(const QVariantMap &settings)
{
    KConfig config(proxyConfigFile, KConfig::NoGlobals);
    auto group = config.group(proxyConfigGroup);
    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        if (!proxyDefaults.contains(it.key()) || it->metaType() != proxyDefaults.value(it.key()).metaType()
            || group.isEntryImmutable(it.key())) {
            return false;
        }
    }
    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        writeProxyEntry(group, it.key(), it.value());
    }
    if (!group.sync()) {
        return false;
    }
    reloadProxyConfig();
    return true;
}
}
