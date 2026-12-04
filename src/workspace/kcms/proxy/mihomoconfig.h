// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QString>

class QUrl;

namespace Chengyu::Mihomo
{
inline constexpr auto serviceName = "org.chengyu.Proxy";
inline constexpr auto objectPath = "/org/chengyu/Proxy";
inline constexpr auto interfaceName = "org.chengyu.Proxy";
inline constexpr auto configLimit = 8 * 1024 * 1024;

struct RuntimeOptions {
    quint16 proxyPort = 7897;
    quint16 httpPort = 0;
    quint16 socksPort = 0;
    QString bindAddress = QStringLiteral("127.0.0.1");
    bool allowLan = false;
    bool ipv6 = false;
    QString tunStack = QStringLiteral("gvisor");
    QString nodeTestUrl = QStringLiteral("https://www.gstatic.com/generate_204");
    int nodeTestTimeout = 5000;
    QString systemProxyBypass = QStringLiteral("localhost,127.0.0.1,::1");
};

QString configDirectory();
QString dataDirectory();
QString rulesPath(const QString &profile);
QString runtimeSettingsPath();
QString runtimeOverridesPath();
bool validSource(const QUrl &url);
bool seedDefaultGeoData(const QByteArray &subscription, const QString &profileDirectory);
QByteArray readConfig(const QString &path, QString &error);
bool writePrivateFile(const QString &path, const QByteArray &data);
QByteArray renderRuntimeOptions(const RuntimeOptions &options);
bool parseRuntimeOptions(const QByteArray &data, RuntimeOptions &options, QString &error);
bool validateRuntimeOverrides(const QByteArray &data, QString &error);
QByteArray combineConfig(const QByteArray &subscription,
                         const QByteArray &rules,
                         const QByteArray &overrides,
                         const QString &socket,
                         const QString &mode,
                         bool tun,
                         const QString &underlyingInterface,
                         const RuntimeOptions &runtime,
                         QString &error);
}
