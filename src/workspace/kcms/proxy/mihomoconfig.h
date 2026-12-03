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

QString configDirectory();
QString dataDirectory();
QString rulesPath(const QString &profile);
bool validSource(const QUrl &url);
QByteArray readConfig(const QString &path, QString &error);
bool writePrivateFile(const QString &path, const QByteArray &data);
QByteArray combineConfig(const QByteArray &subscription,
                         const QByteArray &rules,
                         const QString &socket,
                         quint16 port,
                         const QString &mode,
                         bool tun,
                         const QString &underlyingInterface,
                         QString &error);
}
