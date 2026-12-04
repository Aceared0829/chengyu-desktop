// SPDX-License-Identifier: GPL-2.0-or-later

#include "../../../common/settings/proxyconfig.h"
#include "mihomoconfig.h"
#include "tunsettings.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSet>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>
#include <array>
#include <csignal>
#include <functional>
#include <limits>
#include <memory>
#include <utility>

#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <unistd.h>
#endif

using namespace Qt::StringLiterals;
using namespace Chengyu::Mihomo;

namespace
{
const QByteArray emptyRules = "# Rules in this file are evaluated before subscription rules.\nrules: []\n";
const QByteArray emptyOverrides =
    "# Optional Mihomo top-level overrides. Chengyu watches this file and applies valid edits.\n"
    "# DNS and sniffer override individual fields. Other top-level values replace the subscription value.\n"
    "# Common examples:\n"
    "# unified-delay: true\n"
    "# tcp-concurrent: true\n"
    "# find-process-mode: off\n"
    "# global-client-fingerprint: chrome\n"
    "# dns:\n"
    "#   enable: true\n"
    "#   enhanced-mode: fake-ip\n"
    "#   nameserver: [https://1.1.1.1/dns-query]\n"
    "{}\n";
volatile std::sig_atomic_t quitRequested = 0;

QHostAddress listenerAddress(const RuntimeOptions &options)
{
    return options.allowLan ? QHostAddress(options.bindAddress) : QHostAddress(QHostAddress::LocalHost);
}

QHostAddress proxyAddress(const RuntimeOptions &options)
{
    const auto address = listenerAddress(options);
    if (address == QHostAddress::AnyIPv4) {
        return QHostAddress::LocalHost;
    }
    if (address == QHostAddress::AnyIPv6) {
        return QHostAddress::LocalHostIPv6;
    }
    return address;
}

QString json(const QJsonObject &object)
{
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QString manifestPath()
{
    return dataDirectory() + u"/subscriptions.json";
}

QString desktopProxyLeasePath()
{
    return dataDirectory() + u"/desktop-proxy-lease.json";
}

bool startsOnLogin(const QJsonObject &manifest)
{
    return manifest.value(u"startOnLogin"_s).toBool(manifest.value(u"systemProxyOnStartup"_s).toBool());
}

QString timestamp()
{
    return QDateTime::currentDateTime().toString(Qt::ISODate);
}

QString subscriptionTitle(const QNetworkReply *reply)
{
    auto title = reply->rawHeader("profile-title").trimmed();
    if (title.startsWith("base64:")) {
        title = QByteArray::fromBase64(title.mid(7), QByteArray::AbortOnBase64DecodingErrors);
    }
    return QString::fromUtf8(title.left(384)).simplified().left(96);
}

QJsonObject proxyHealth(const QJsonObject &proxy)
{
    QJsonObject health;
    if (proxy.contains(u"alive"_s)) {
        health.insert(u"alive"_s, proxy.value(u"alive"_s));
    }
    if (proxy.contains(u"udp"_s)) {
        health.insert(u"udp"_s, proxy.value(u"udp"_s));
    }
    if (proxy.contains(u"xudp"_s)) {
        health.insert(u"xudp"_s, proxy.value(u"xudp"_s));
    }
    const auto history = proxy.value(u"history"_s).toArray();
    if (!history.isEmpty()) {
        health.insert(u"history"_s, history);
        const auto latest = history.last().toObject();
        if (latest.contains(u"delay"_s)) {
            health.insert(u"latency"_s, latest.value(u"delay"_s));
        }
        if (latest.contains(u"time"_s)) {
            health.insert(u"latencyAt"_s, latest.value(u"time"_s));
        }
    }
    return health;
}

void mergePreviousHealth(QJsonObject &node, const QJsonObject &previous)
{
    if (!node.contains(u"alive"_s) && previous.contains(u"alive"_s)) {
        node.insert(u"alive"_s, previous.value(u"alive"_s));
    }
    if (node.contains(u"latencyAt"_s)) {
        return;
    }

    // Keep the most recent explicit latency test when Mihomo has a live
    // availability flag but has not populated its own history yet. Never let
    // an old result contradict availability reported by the current core.
    const bool sameAvailability =
        !node.contains(u"alive"_s) || !previous.contains(u"alive"_s)
        || node.value(u"alive"_s) == previous.value(u"alive"_s);
    if (!sameAvailability) {
        return;
    }
    for (const auto *key : {"latency", "latencyAt", "history"}) {
        const auto name = QString::fromLatin1(key);
        if (previous.contains(name)) {
            node.insert(name, previous.value(name));
        }
    }
}

bool isInformationalNode(const QString &name)
{
    static const QRegularExpression marker(
        uR"(^[\s\p{So}\p{Cf}]*(?:剩余流量|套餐到期|距离下次重置(?:剩余)?|到期时间|过期时间|官网|Traffic remaining|Remaining traffic|Expiry|Expires)(?:\s*[:：]|\s+|\b))"_s,
        QRegularExpression::CaseInsensitiveOption);
    return marker.match(name.trimmed()).hasMatch();
}

#ifdef Q_OS_LINUX
QJsonArray networkState(const QStringList &arguments)
{
    QProcess ip;
    ip.start(u"/usr/bin/ip"_s, arguments);
    if (!ip.waitForFinished(800)) {
        ip.kill();
        ip.waitForFinished(200);
        return {};
    }
    return ip.exitStatus() == QProcess::NormalExit && ip.exitCode() == 0 ? QJsonDocument::fromJson(ip.readAllStandardOutput()).array() : QJsonArray();
}

QString underlyingInterface()
{
    // Route lookups describe kernel policy without sending packets. A local
    // proxy layered over another TUN may be unable to reach its own nodes.
    for (const auto &[family, address] : {std::pair{u"-4"_s, u"1.1.1.1"_s}, std::pair{u"-6"_s, u"2606:4700:4700::1111"_s}}) {
        const auto probe = networkState({u"-j"_s, family, u"route"_s, u"get"_s, address}).at(0).toObject();
        const auto device = probe.value(u"dev"_s).toString();
        const QHostAddress gateway(probe.value(u"gateway"_s).toString());
        const bool proxyGateway = gateway.isInSubnet(QHostAddress(u"198.18.0.0"_s), 15)
            || gateway.isInSubnet(QHostAddress(u"fdfe:dcba:9876::"_s), 48);
        if (!proxyGateway || device.isEmpty() || device == QString::fromLatin1(Chengyu::Tun::device)) {
            continue;
        }
        const auto link = networkState({u"-j"_s, u"-details"_s, u"link"_s, u"show"_s, u"dev"_s, device});
        const auto kind = link.at(0).toObject().value(u"linkinfo"_s).toObject().value(u"info_kind"_s).toString();
        if (kind != u"tun") {
            continue;
        }
        const auto routes = networkState({u"-j"_s, family, u"route"_s, u"show"_s, u"table"_s, u"main"_s, u"default"_s});
        int bestMetric = std::numeric_limits<int>::max();
        QString best;
        for (const auto &value : routes) {
            const auto route = value.toObject();
            const auto candidate = route.value(u"dev"_s).toString();
            const auto metric = route.value(u"metric"_s).toInt();
            const auto interface = QNetworkInterface::interfaceFromName(candidate);
            const auto flags = interface.flags();
            if (candidate != device && metric < bestMetric && flags.testFlag(QNetworkInterface::IsUp) && flags.testFlag(QNetworkInterface::IsRunning)
                && (interface.type() == QNetworkInterface::Ethernet || interface.type() == QNetworkInterface::Wifi)) {
                bestMetric = metric;
                best = candidate;
            }
        }
        if (!best.isEmpty()) {
            return best;
        }
    }
    return {};
}
#endif

QDBusMessage tunCall(const char *method, int timeout = 5000)
{
    const auto name = QString::fromLatin1(Chengyu::Tun::service);
    auto message = QDBusMessage::createMethodCall(name, QString::fromLatin1(Chengyu::Tun::path), name, QString::fromLatin1(method));
    message.setInteractiveAuthorizationAllowed(true);
    return QDBusConnection::systemBus().call(message, QDBus::BlockWithGui, timeout);
}

QString tunOperation(const char *method)
{
    const QDBusReply<QString> reply(tunCall(method));
    return reply.isValid() ? reply.value() : reply.error().message();
}

QVariantMap selectedKeys(const QVariantMap &settings, const QVariantMap &keys)
{
    QVariantMap result;
    for (const auto &key : keys.keys()) {
        result.insert(key, settings.value(key));
    }
    return result;
}

// Persist the exact keys we own so a service restart can recover a dead proxy.
class DesktopProxy
{
public:
    static bool isLocalManualProxy(const QVariantMap &settings)
    {
        return !loopbackEndpoints(settings).isEmpty();
    }

    static bool clearStoppedLocalProxy()
    {
        const auto settings = Chengyu::readProxyConfig();
        if (!localProxyStopped(settings) || settings != Chengyu::readProxyConfig()) {
            return true;
        }
        return Chengyu::writeProxyConfig({{u"ProxyType"_s, 0}});
    }

    static QString takeoverError()
    {
        const auto settings = Chengyu::readProxyConfig();
        if (settings.value(u"ProxyType"_s).toInt() == 0 || localProxyStopped(settings)) {
            return {};
        }
        return u"A desktop proxy is already configured. Disable it before enabling the Mihomo system proxy."_s;
    }

    bool enabled() const
    {
        return enabled(Chengyu::readProxyConfig());
    }

    bool enabled(const QVariantMap &settings) const
    {
        return ownsEndpoints(settings);
    }

    bool recover()
    {
        QString error;
        const auto lease = QJsonDocument::fromJson(readConfig(path(), error)).object();
        m_ours = typed(lease.value(u"applied"_s).toObject());
        m_previous = typed(lease.value(u"previous"_s).toObject());
        m_previousWasStopped = lease.value(u"previousWasStopped"_s).toBool();
        return release();
    }

    bool acquire(const QHostAddress &host, quint16 port, const QString &bypass, QString &error)
    {
        const auto address = (host.protocol() == QAbstractSocket::IPv6Protocol ? u'[' + host.toString() + u']' : host.toString())
            + u' ' + QString::number(port);
        const QString http = u"http://"_s + address;
        const QString socks = u"socks://"_s + address;
        const auto current = Chengyu::readProxyConfig();
        if (enabled(current) && current.value(u"httpProxy"_s).toString() == http && current.value(u"NoProxyFor"_s).toString() == bypass) {
            return true;
        }
        if (enabled(current)) {
            error = u"Release the Chengyu system proxy before changing its endpoint or bypass list."_s;
            return false;
        }
        const bool takeOverStoppedProxy = current.value(u"ProxyType"_s).toInt() != 0;
        if (takeOverStoppedProxy && (!localProxyStopped(current) || current != Chengyu::readProxyConfig())) {
            error = u"A desktop proxy is already configured. Disable it before enabling the Mihomo system proxy."_s;
            return false;
        }
        m_ours = {{u"ProxyType"_s, 1},
                  {u"httpProxy"_s, http},
                  {u"httpsProxy"_s, http},
                  {u"ftpProxy"_s, QString()},
                  {u"socksProxy"_s, socks},
                  {u"ReversedException"_s, false},
                  {u"NoProxyFor"_s, bypass}};
        m_previous = selectedKeys(current, m_ours);
        m_previousWasStopped = takeOverStoppedProxy;
        const QJsonObject lease{{u"applied"_s, QJsonObject::fromVariantMap(m_ours)},
                                {u"previous"_s, QJsonObject::fromVariantMap(m_previous)},
                                {u"previousWasStopped"_s, m_previousWasStopped}};
        if (!writePrivateFile(path(), QJsonDocument(lease).toJson()) || !Chengyu::writeProxyConfig(m_ours)) {
            release();
            error = u"Could not write the KDE system proxy settings."_s;
            return false;
        }
        return true;
    }

    bool release()
    {
        if (!m_ours.isEmpty()) {
            const auto current = Chengyu::readProxyConfig();
            const bool owns = ownsEndpoints(current);
            QVariantMap restore;
            for (auto it = m_previous.cbegin(); it != m_previous.cend(); ++it) {
                const bool replace = owns || endpointKeys.contains(it.key());
                if (replace && current.value(it.key()) == m_ours.value(it.key())) {
                    restore.insert(it.key(), it.value());
                }
            }
            if (m_previousWasStopped && restore.contains(u"ProxyType"_s) && localProxyStopped(m_previous)) {
                restore.insert(u"ProxyType"_s, 0);
            }
            if (!restore.isEmpty() && !Chengyu::writeProxyConfig(restore)) {
                return false;
            }
        }
        m_ours.clear();
        m_previous.clear();
        m_previousWasStopped = false;
        return !QFile::exists(path()) || QFile::remove(path());
    }

    QJsonObject originalSettings() const
    {
        return enabled() ? QJsonObject::fromVariantMap(m_previous) : QJsonObject();
    }

private:
    inline static const QStringList endpointKeys{u"httpProxy"_s, u"httpsProxy"_s, u"socksProxy"_s, u"ftpProxy"_s};

    static QSet<QPair<QString, quint16>> loopbackEndpoints(const QVariantMap &settings)
    {
        if (settings.value(u"ProxyType"_s).toInt() != 1) {
            return {};
        }
        QSet<QPair<QString, quint16>> endpoints;
        for (const auto &key : endpointKeys) {
            const auto address = settings.value(key).toString();
            if (address.isEmpty()) {
                continue;
            }
            const QUrl endpoint(Chengyu::proxyEndpointUrl(address));
            const auto host = endpoint.host();
            if (!endpoint.isValid() || endpoint.port() <= 0 || (host != u"localhost" && !QHostAddress(host).isLoopback())) {
                return {};
            }
            endpoints.insert({host, static_cast<quint16>(endpoint.port())});
        }
        return endpoints;
    }

    static bool localProxyStopped(const QVariantMap &settings)
    {
        const auto endpoints = loopbackEndpoints(settings);
        if (endpoints.isEmpty()) {
            return false;
        }
        return std::ranges::all_of(endpoints, [](const auto &endpoint) {
            QTcpSocket socket;
            socket.setProxy(QNetworkProxy::NoProxy);
            socket.connectToHost(endpoint.first, endpoint.second);
            return !socket.waitForConnected(150) && socket.error() == QAbstractSocket::ConnectionRefusedError;
        });
    }

    bool ownsEndpoints(const QVariantMap &current) const
    {
        if (m_ours.isEmpty() || current.value(u"ProxyType"_s) != m_ours.value(u"ProxyType"_s)) {
            return false;
        }
        return std::ranges::all_of(endpointKeys, [&](const auto &key) {
            return current.value(key) == m_ours.value(key);
        });
    }

    static QString path()
    {
        return desktopProxyLeasePath();
    }

    static QVariantMap typed(const QJsonObject &object)
    {
        auto settings = object.toVariantMap();
        if (settings.contains(u"ProxyType"_s)) {
            settings.insert(u"ProxyType"_s, object.value(u"ProxyType"_s).toInt());
        }
        return settings;
    }

    QVariantMap m_ours;
    QVariantMap m_previous;
    bool m_previousWasStopped = false;
};
}

class MihomoService : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.chengyu.Proxy")

public:
    MihomoService()
        : m_socketDir(QDir(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)).filePath(u"cy-proxy-XXXXXX"_s))
    {
        QDir().mkpath(dataDirectory());
        m_api.setProxy(QNetworkProxy::NoProxy);
        m_download.setProxy(QNetworkProxy::NoProxy);
        m_manifest = QJsonDocument::fromJson(readConfig(manifestPath(), m_error)).object();
        m_error.clear();
        QDir().mkpath(configDirectory());
        const auto runtimePath = runtimeSettingsPath();
        if (QFileInfo::exists(runtimePath)) {
            QString runtimeError;
            const auto runtime = readConfig(runtimePath, runtimeError);
            if (runtimeError.isEmpty() && !parseRuntimeOptions(runtime, m_runtime, runtimeError)) {
                m_settingsError = runtimeError;
                m_error = m_settingsError;
            } else if (!runtimeError.isEmpty()) {
                m_settingsError = u"Could not read proxy-settings.yaml. "_s + runtimeError;
                m_error = m_settingsError;
            }
        } else if (!writePrivateFile(runtimePath, renderRuntimeOptions(m_runtime))) {
            m_error = u"Could not create proxy-settings.yaml."_s;
        }
        const auto overridesPath = runtimeOverridesPath();
        if (QFileInfo::exists(overridesPath)) {
            QString overridesError;
            const auto overrides = readConfig(overridesPath, overridesError);
            if (overridesError.isEmpty() && validateRuntimeOverrides(overrides, overridesError)) {
                m_overrides = overrides;
            } else {
                m_overrides = emptyOverrides;
                m_overridesError = overridesError;
                m_error = m_overridesError;
            }
        } else if (writePrivateFile(overridesPath, emptyOverrides)) {
            m_overrides = emptyOverrides;
        } else {
            m_error = u"Could not create proxy-overrides.yaml."_s;
        }
        m_current = m_manifest.value(u"current"_s).toString();
        m_mode = m_manifest.value(u"mode"_s).toString(u"rule"_s);
        const bool legacyStartup = m_manifest.value(u"systemProxyOnStartup"_s).toBool();
        m_startOnLogin = startsOnLogin(m_manifest);
        m_systemProxyEnabled = m_manifest.value(u"systemProxyEnabled"_s).toBool(legacyStartup);
        m_tunEnabled = m_manifest.value(u"tunEnabled"_s).toBool();
        m_profiles = m_manifest.value(u"profiles"_s).toObject();
        m_core.setProcessChannelMode(QProcess::MergedChannels);
        connect(&m_core, &QProcess::readyReadStandardOutput, this, &MihomoService::inspectCoreOutput);
#ifdef Q_OS_LINUX
        const auto bus = QDBusConnection::systemBus();
        const auto helper = QString::fromLatin1(Chengyu::Tun::service);
        if (auto *interface = bus.interface()) {
            m_tunAvailable = interface->activatableServiceNames().value().contains(helper) || interface->isServiceRegistered(helper).value();
        }
        m_tunWatcher.setConnection(bus);
        m_tunWatcher.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
        m_tunWatcher.addWatchedService(helper);
        connect(&m_tunWatcher, &QDBusServiceWatcher::serviceUnregistered, this, &MihomoService::tunHelperGone);
#endif
        m_ruleTimer.setSingleShot(true);
        m_ruleTimer.setInterval(300);
        connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] {
            m_ruleTimer.start();
        });
        connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
            m_ruleTimer.start();
        });
        connect(&m_ruleTimer, &QTimer::timeout, this, &MihomoService::reloadRules);
        m_settingsTimer.setSingleShot(true);
        m_settingsTimer.setInterval(250);
        m_settingsWatcher.addPath(configDirectory());
        if (QFileInfo::exists(runtimeSettingsPath())) {
            m_settingsWatcher.addPath(runtimeSettingsPath());
        }
        if (QFileInfo::exists(runtimeOverridesPath())) {
            m_settingsWatcher.addPath(runtimeOverridesPath());
        }
        connect(&m_settingsWatcher, &QFileSystemWatcher::fileChanged, this, [this] {
            m_settingsTimer.start();
        });
        connect(&m_settingsWatcher, &QFileSystemWatcher::directoryChanged, this, [this] {
            m_settingsTimer.start();
        });
        connect(&m_settingsTimer, &QTimer::timeout, this, &MihomoService::reloadRuntimeSettings);
        connect(&m_core, &QProcess::finished, this, [this] {
            const bool unexpected = std::exchange(m_ready, false);
            cancelNodeTest();
            m_metrics = {};
            m_groups = {};
            m_nodes = {};
            m_rules = {};
            if (unexpected) {
                closeTun();
                m_error = m_proxy.release() ? u"Mihomo stopped unexpectedly."_s : u"Mihomo stopped and the system proxy could not be restored."_s;
                Q_EMIT Changed();
            }
        });
        m_nodeTimer.setInterval(5000);
        connect(&m_nodeTimer, &QTimer::timeout, this, [this] {
            if (m_ready && !m_busy && !m_collecting) {
                const QScopedValueRollback collecting(m_collecting, true);
                if (collectGroups()) {
                    Q_EMIT Changed();
                }
            }
        });
        m_nodeTimer.start();
        m_subscriptionTimer.setInterval(60000);
        connect(&m_subscriptionTimer, &QTimer::timeout, this, &MihomoService::refreshCurrentSubscription);
        m_subscriptionTimer.start();
        if (!m_proxy.recover()) {
            m_error = u"Could not restore the previous system proxy settings."_s;
        }
        watchRules();
        QTimer::singleShot(0, this, [this] {
            if (m_startOnLogin && !m_current.isEmpty() && Chengyu::managedProxyMode()) {
                Start();
            }
        });
    }

    ~MihomoService() override
    {
        stopCore();
    }

public Q_SLOTS:
    QString State() const
    {
        const auto desktopProxy = Chengyu::readProxyConfig();
        const bool systemProxy = m_proxy.enabled(desktopProxy);
        QJsonArray subscriptions;
        for (auto it = m_profiles.constBegin(); it != m_profiles.constEnd(); ++it) {
            auto details = it.value().toObject();
            const QUrl url(details.take(u"url"_s).toString());
            details.insert(u"id"_s, it.key());
            details.insert(u"source"_s, url.host());
            details.insert(u"hasUrl"_s, validSource(url));
            if (it.key() == m_current) {
                details.insert(u"nodeCount"_s, int(m_nodes.size()));
                details.insert(u"ruleCount"_s, int(m_rules.size()));
            }
            subscriptions.append(details);
        }
        return json({{u"profiles"_s, subscriptions},
                     {u"current"_s, m_current},
                     {u"mode"_s, m_mode},
                     {u"running"_s, m_ready},
                     {u"busy"_s, m_busy},
                     {u"program"_s, !executable().isEmpty()},
                     {u"startOnLogin"_s, m_startOnLogin},
                     {u"systemProxyEnabled"_s, m_systemProxyEnabled},
                     {u"tunEnabled"_s, m_tunEnabled},
                     {u"systemProxy"_s, systemProxy},
                     {u"desktopProxyInUse"_s, !systemProxy && desktopProxy.value(u"ProxyType"_s).toInt() != 0},
                     {u"desktopProxyLocal"_s, !systemProxy && DesktopProxy::isLocalManualProxy(desktopProxy)},
                     {u"proxyPort"_s, m_runtime.proxyPort},
                     {u"proxyHost"_s, proxyAddress(m_runtime).toString()},
                     {u"nodeTestRunning"_s, m_delayRemaining > 0},
                     {u"nodeTestCompleted"_s, m_delayCompleted},
                     {u"nodeTestTotal"_s, m_delayTotal},
                     {u"network"_s,
                      QJsonObject{{u"proxyPort"_s, m_runtime.proxyPort},
                                  {u"httpPort"_s, m_runtime.httpPort},
                                  {u"socksPort"_s, m_runtime.socksPort},
                                  {u"bindAddress"_s, m_runtime.bindAddress},
                                  {u"allowLan"_s, m_runtime.allowLan},
                                  {u"ipv6"_s, m_runtime.ipv6},
                                  {u"tunStack"_s, m_runtime.tunStack},
                                  {u"nodeTestUrl"_s, m_runtime.nodeTestUrl},
                                  {u"nodeTestTimeout"_s, m_runtime.nodeTestTimeout},
                                  {u"systemProxyBypass"_s, m_runtime.systemProxyBypass}}},
                     {u"settingsPath"_s, runtimeSettingsPath()},
                     {u"overridesPath"_s, runtimeOverridesPath()},
                     {u"tunAvailable"_s, m_tunAvailable},
                     {u"tun"_s, m_tunActive},
                     {u"previousProxy"_s, m_proxy.originalSettings()},
                     {u"port"_s, m_port},
                     {u"version"_s, m_version},
                     {u"groups"_s, m_groups},
                     {u"nodes"_s, m_nodes},
                     {u"rules"_s, m_rules},
                     {u"rulesPath"_s, m_current.isEmpty() ? QString() : rulesPath(m_current)},
                     {u"rulesStatus"_s, m_rulesStatus},
                     {u"error"_s, m_error}});
    }

    QString Import(const QString &name, const QString &source)
    {
        if (m_busy || m_collecting) {
            return busyError();
        }
        const QUrl url(source.trimmed(), QUrl::StrictMode);
        if (!validSource(url)) {
            return u"Enter an HTTP or HTTPS subscription URL."_s;
        }
        auto profile = newProfile(name.trimmed().isEmpty() ? url.host() : name.trimmed());
        profile.insert(u"autoName"_s, name.trimmed().isEmpty());
        profile.insert(u"url"_s, url.toString(QUrl::FullyEncoded));
        fetch({}, profile, url);
        return {};
    }

    QString ImportFile(const QString &path)
    {
        return change([this, &path] {
            QString error;
            const auto payload = readConfig(path, error);
            QString id;
            return error.isEmpty() ? storeSubscription(id, newProfile(QFileInfo(path).completeBaseName()), payload) : error;
        });
    }

    QString Refresh(const QString &id)
    {
        if (m_busy || m_collecting) {
            return busyError();
        }
        const auto profile = m_profiles.value(id).toObject();
        const QUrl url(profile.value(u"url"_s).toString());
        if (!validSource(url)) {
            return u"This profile has no subscription URL."_s;
        }
        fetch(id, profile, url);
        return {};
    }

    QString Activate(const QString &id)
    {
        return change([this, &id] {
            return activateProfile(id);
        });
    }

    QString Delete(const QString &id)
    {
        return change([this, &id] {
            if (!m_profiles.contains(id)) {
                return u"Profile not found."_s;
            }
            const bool active = id == m_current;
            const bool wasRunning = m_ready;
            const bool wasProxy = m_proxy.enabled();
            if (active) {
                if (const auto error = stopCore(); !error.isEmpty()) {
                    return error;
                }
            }

            const auto previousProfiles = m_profiles;
            const auto previousCurrent = m_current;
            m_profiles.remove(id);
            if (active) {
                m_current.clear();
                for (auto it = m_profiles.constBegin(); it != m_profiles.constEnd(); ++it) {
                    m_current = it.key();
                    break;
                }
            }
            if (!persist()) {
                m_profiles = previousProfiles;
                m_current = previousCurrent;
                auto error = u"Could not save the subscription list."_s;
                if (active && (wasRunning || wasProxy)) {
                    const auto restartError = startCore(m_runtime.proxyPort, wasProxy);
                    if (!restartError.isEmpty()) {
                        error += u" The previous subscription could not be restarted."_s;
                    } else if (wasProxy) {
                        QString proxyError;
                        if (!m_proxy.acquire(proxyAddress(m_runtime), m_port, m_runtime.systemProxyBypass, proxyError)) {
                            error += u' ' + proxyError;
                        }
                    }
                }
                return error;
            }

            if (m_autoRefreshProfile == id) {
                m_autoRefreshProfile.clear();
            }
            const bool dataRemoved = QDir(profileData(id)).removeRecursively();
            const bool rulesRemoved = QDir(QFileInfo(rulesPath(id)).absolutePath()).removeRecursively();
            watchRules();
            return dataRemoved && rulesRemoved ? QString() : u"The subscription was removed, but some private files could not be cleaned up."_s;
        });
    }

    QString Start()
    {
        return change([this] {
            if (m_ready) {
                return QString();
            }
            QString tunError;
            if (m_tunEnabled) {
                tunError = setTun(true);
            }
            if (const auto error = startCore(m_runtime.proxyPort, m_systemProxyEnabled); !error.isEmpty()) {
                return QString(tunError + u' ' + error).trimmed();
            }
            const auto proxyError = m_systemProxyEnabled ? setSystemProxy(true) : QString();
            return QString(tunError + u' ' + proxyError).trimmed();
        });
    }

    QString Stop()
    {
        return change([this] {
            return stopCore();
        });
    }

private:
    QString activateProfile(const QString &id, bool startWhenStopped = false)
    {
        if (!m_profiles.contains(id)) {
            return u"Profile not found."_s;
        }
        if (id == m_current) {
            return startWhenStopped ? startCore() : QString();
        }
        const auto previous = m_current;
        const auto previousRuleStatus = m_rulesStatus;
        const auto previousRules = m_lastRules;
        const bool wasRunning = m_ready;
        const bool wasProxy = m_proxy.enabled();
        if (const auto error = stopCore(true); !error.isEmpty()) {
            return error;
        }
        m_current = id;
        m_rulesStatus.clear();
        m_lastRules.clear();
        auto error = wasRunning || startWhenStopped ? startCore() : QString();
        if (error.isEmpty() && !persist()) {
            error = u"Could not save the current subscription."_s;
        }
        if (!error.isEmpty()) {
            stopCore(true);
            m_current = previous;
            m_rulesStatus = previousRuleStatus;
            m_lastRules = previousRules;
            if (wasRunning && !startCore().isEmpty()) {
                error += u" The previous profile could not be restarted."_s;
            }
        }
        if (wasProxy && m_ready) {
            QString proxyError;
            if (!m_proxy.acquire(proxyAddress(m_runtime), m_port, m_runtime.systemProxyBypass, proxyError)) {
                error += u' ' + proxyError;
            }
        }
        watchRules();
        return error.trimmed();
    }

public Q_SLOTS:
    QString SetTun(bool enabled)
    {
        return change([this, enabled] {
            return changeRoutingPreference(m_tunEnabled, enabled, &MihomoService::setTun, m_tunActive);
        });
    }

    QString SetSystemProxy(bool enabled)
    {
        return change([this, enabled] {
            return changeRoutingPreference(m_systemProxyEnabled, enabled, &MihomoService::setSystemProxy, m_proxy.enabled());
        });
    }

    QString SetStartOnLogin(bool enabled)
    {
        return change([this, enabled] {
            return savePreference(m_startOnLogin, enabled);
        });
    }

    QString SetProxyPort(int port)
    {
        return SetPorts(port, m_runtime.httpPort, m_runtime.socksPort);
    }

    QString SetPorts(int mixedPort, int httpPort, int socksPort)
    {
        return change([this, mixedPort, httpPort, socksPort]() -> QString {
            QString error;
            const auto original = readConfig(runtimeSettingsPath(), error);
            if (!error.isEmpty()) {
                return u"Could not read proxy-settings.yaml. "_s + error;
            }
            RuntimeOptions requested;
            if (!parseRuntimeOptions(original, requested, error)) {
                return error;
            }
            if (const auto invalidPorts = setListenerPorts(requested, mixedPort, httpPort, socksPort); !invalidPorts.isEmpty()) {
                return invalidPorts;
            }
            return applyRuntimeOptions(requested, true, &original);
        });
    }

    QString SetNetworkOptions(const QString &payload)
    {
        QJsonParseError parseError;
        const auto input = QJsonDocument::fromJson(payload.toUtf8(), &parseError).object();
        if (parseError.error != QJsonParseError::NoError || input.isEmpty()) {
            return u"The network settings request is invalid."_s;
        }
        if (!input.value(u"proxyPort"_s).isDouble() || !input.value(u"httpPort"_s).isDouble()
            || !input.value(u"socksPort"_s).isDouble() || !input.value(u"allowLan"_s).isBool()
            || !input.value(u"ipv6"_s).isBool() || !input.value(u"bindAddress"_s).isString()
            || !input.value(u"tunStack"_s).isString() || !input.value(u"nodeTestUrl"_s).isString()
            || !input.value(u"nodeTestTimeout"_s).isDouble()
            || !input.value(u"systemProxyBypass"_s).isString()) {
            return u"The network settings request is incomplete."_s;
        }
        RuntimeOptions requested = m_runtime;
        if (const auto error = setListenerPorts(requested, input.value(u"proxyPort"_s).toInt(-1), input.value(u"httpPort"_s).toInt(-1),
                                                input.value(u"socksPort"_s).toInt(-1)); !error.isEmpty()) {
            return error;
        }
        requested.bindAddress = input.value(u"bindAddress"_s).toString();
        requested.allowLan = input.value(u"allowLan"_s).toBool();
        requested.ipv6 = input.value(u"ipv6"_s).toBool();
        requested.tunStack = input.value(u"tunStack"_s).toString();
        requested.nodeTestUrl = input.value(u"nodeTestUrl"_s).toString();
        requested.nodeTestTimeout = input.value(u"nodeTestTimeout"_s).toInt();
        requested.systemProxyBypass = input.value(u"systemProxyBypass"_s).toString();
        QString error;
        RuntimeOptions normalized;
        if (!parseRuntimeOptions(renderRuntimeOptions(requested), normalized, error)) {
            return error;
        }
        return change([this, normalized] {
            return applyRuntimeOptions(normalized, true);
        });
    }

    QString TestNodes(const QString &target)
    {
        if (m_busy || m_collecting || m_delayRemaining > 0) {
            return busyError();
        }
        if (!m_ready) {
            return u"Start Mihomo before testing node latency."_s;
        }
        const QUrl url(target, QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty() || url.userInfo().size() || (url.scheme() != u"http" && url.scheme() != u"https")) {
            return u"Enter a valid HTTP or HTTPS latency test URL."_s;
        }

        QStringList names;
        for (const auto &entry : std::as_const(m_nodes)) {
            const auto name = entry.toObject().value(u"name"_s).toString();
            if (!name.isEmpty()) {
                names.append(name);
            }
        }
        if (names.isEmpty()) {
            return u"No nodes are available to test."_s;
        }

        m_busy = true;
        m_error.clear();
        m_delayRemaining = names.size();
        m_delayTotal = names.size();
        m_delayCompleted = 0;
        m_delaySucceeded = 0;
        Q_EMIT Changed();
        for (const auto &name : std::as_const(names)) {
            const auto encodedName = QUrl::toPercentEncoding(name);
            const auto endpointBytes = "unix+http://localhost/proxies/"_ba + encodedName + "/delay"_ba;
            QUrl endpoint = QUrl::fromEncoded(QByteArray(endpointBytes), QUrl::StrictMode);
            QUrlQuery query;
            query.addQueryItem(u"url"_s, url.toString(QUrl::FullyEncoded));
            query.addQueryItem(u"timeout"_s, QString::number(m_runtime.nodeTestTimeout));
            endpoint.setQuery(query);
            QNetworkRequest request(endpoint);
            request.setAttribute(QNetworkRequest::FullLocalServerNameAttribute, socketPath());
            auto *reply = m_api.get(request);
            m_delayReplies.insert(reply);
            connect(reply, &QNetworkReply::finished, this, [this, reply, name] {
                if (!m_delayReplies.remove(reply)) {
                    reply->deleteLater();
                    return;
                }
                const auto payload = reply->readAll();
                const auto object = QJsonDocument::fromJson(payload).object();
                const bool ok = reply->error() == QNetworkReply::NoError && object.value(u"delay"_s).isDouble();
                setNodeLatency(name, ok ? object.value(u"delay"_s).toInt() : 0, ok);
                if (ok) {
                    ++m_delaySucceeded;
                }
                ++m_delayCompleted;
                reply->deleteLater();
                if (--m_delayRemaining == 0) {
                    finishNodeTest();
                } else {
                    Q_EMIT Changed();
                }
            });
        }
        return {};
    }

    QString SetMode(const QString &mode)
    {
        return change([this, &mode] {
            if (mode != u"rule" && mode != u"global" && mode != u"direct") {
                return u"Unknown routing mode."_s;
            }
            if (mode == m_mode) {
                return QString();
            }
            const auto previous = m_mode;
            if (m_ready && !request("PATCH", u"/configs"_s, {{u"mode"_s, mode}}).ok) {
                return u"Mihomo could not change its routing mode."_s;
            }
            m_mode = mode;
            if (!persist()) {
                m_mode = previous;
                if (m_ready) {
                    request("PATCH", u"/configs"_s, {{u"mode"_s, previous}});
                }
                return u"Could not save the routing mode."_s;
            }
            return QString();
        });
    }

    QString Select(const QString &group, const QString &node)
    {
        return change([&] {
            if (!m_ready || !request("PUT", u"/proxies/"_s + QString::fromLatin1(QUrl::toPercentEncoding(group)), {{u"name"_s, node}}).ok) {
                return u"Mihomo could not select this node."_s;
            }
            collectGroups();
            return QString();
        });
    }

    QString SaveRules(const QString &id, const QString &text, const QString &expected)
    {
        return change([&] {
            if (id.isEmpty() || id != m_current) {
                return u"The active subscription changed. Open its rule file again."_s;
            }
            QString error;
            const auto current = readConfig(rulesPath(id), error);
            if (!error.isEmpty() || current != expected.toUtf8()) {
                return u"The rule file changed on disk. Reload it before saving your changes."_s;
            }
            if (text.toUtf8().size() > configLimit || !writePrivateFile(rulesPath(id), text.toUtf8())) {
                return u"Could not save rules.yaml."_s;
            }
            updateRules();
            return QString();
        });
    }

    QString Metrics()
    {
        if (m_ready && !m_busy && !m_collecting) {
            const QScopedValueRollback collecting(m_collecting, true);
            const auto reply = request("GET", u"/connections"_s);
            if (reply.ok && m_ready) {
                const auto connections = reply.object.value(u"connections"_s).toArray();
                QJsonArray rows;
                for (const auto &connection : connections) {
                    if (rows.size() >= 100) {
                        break;
                    }
                    rows.append(connection);
                }
                const auto up = reply.object.value(u"uploadTotal"_s).toInteger();
                const auto down = reply.object.value(u"downloadTotal"_s).toInteger();
                const auto now = m_speedClock.elapsed();
                const auto duration = now - m_lastSample;
                QJsonObject data{{u"upload"_s, up},
                                 {u"download"_s, down},
                                 {u"count"_s, connections.size()},
                                 {u"rows"_s, rows},
                                 {u"memory"_s, reply.object.value(u"memory"_s)}};
                addProcessMetrics(data, duration);
                if (m_lastSample >= 0 && duration > 0 && up >= m_lastUpload && down >= m_lastDownload) {
                    data.insert(u"upRate"_s, (up - m_lastUpload) * 1000 / duration);
                    data.insert(u"downRate"_s, (down - m_lastDownload) * 1000 / duration);
                }
                m_lastSample = now;
                m_lastUpload = up;
                m_lastDownload = down;
                m_metrics = data;
            } else {
                m_metrics = {};
            }
        }
        return json(m_metrics);
    }

Q_SIGNALS:
    Q_SCRIPTABLE void Changed();

private:
    struct Reply {
        bool ok = false;
        QJsonObject object;
    };

    static QString executable()
    {
#ifdef CHENGYU_MIHOMO_PATH
        const auto bundled = QString::fromUtf8(CHENGYU_MIHOMO_PATH);
        if (QFileInfo(bundled).isExecutable()) {
            return bundled;
        }
#endif
        return QStandardPaths::findExecutable(u"mihomo"_s);
    }

    static QString profileData(const QString &id)
    {
        return dataDirectory() + u"/profiles/" + id;
    }

    static QString sourcePath(const QString &id)
    {
        return profileData(id) + u"/subscription.yaml";
    }

    static QString lastGoodRulesPath(const QString &id)
    {
        return profileData(id) + u"/last-good-rules.yaml";
    }

    static QJsonObject networkOptions(const RuntimeOptions &options)
    {
        return {{u"proxyPort"_s, options.proxyPort},
                {u"httpPort"_s, options.httpPort},
                {u"socksPort"_s, options.socksPort},
                {u"bindAddress"_s, options.bindAddress},
                {u"allowLan"_s, options.allowLan},
                {u"ipv6"_s, options.ipv6},
                {u"tunStack"_s, options.tunStack},
                {u"nodeTestUrl"_s, options.nodeTestUrl},
                {u"nodeTestTimeout"_s, options.nodeTestTimeout},
                {u"systemProxyBypass"_s, options.systemProxyBypass}};
    }

    static bool coreOptionsChanged(const RuntimeOptions &left, const RuntimeOptions &right)
    {
        return left.proxyPort != right.proxyPort || left.httpPort != right.httpPort || left.socksPort != right.socksPort
            || left.bindAddress != right.bindAddress || left.allowLan != right.allowLan
            || left.ipv6 != right.ipv6 || left.tunStack != right.tunStack;
    }

    static QString setListenerPorts(RuntimeOptions &options, int mixed, int http, int socks)
    {
        if (mixed < 1024 || mixed > 65535) {
            return u"Choose a proxy port between 1024 and 65535."_s;
        }
        for (const auto port : {http, socks}) {
            if (port != 0 && (port < 1024 || port > 65535)) {
                return u"Optional listener ports must be 0 to disable them, or between 1024 and 65535."_s;
            }
        }
        if (mixed == http || mixed == socks || (http != 0 && http == socks)) {
            return u"Enabled listener ports must be unique."_s;
        }
        options.proxyPort = static_cast<quint16>(mixed);
        options.httpPort = static_cast<quint16>(http);
        options.socksPort = static_cast<quint16>(socks);
        return {};
    }

    static QJsonObject newProfile(const QString &name)
    {
        return {{u"name"_s, name}, {u"updated"_s, timestamp()}};
    }

    bool persist()
    {
        m_manifest.insert(u"profiles"_s, m_profiles);
        m_manifest.insert(u"mode"_s, m_mode);
        m_manifest.insert(u"current"_s, m_current);
        m_manifest.remove(u"systemProxyOnStartup"_s);
        m_manifest.insert(u"startOnLogin"_s, m_startOnLogin);
        m_manifest.insert(u"systemProxyEnabled"_s, m_systemProxyEnabled);
        m_manifest.insert(u"tunEnabled"_s, m_tunEnabled);
        return writePrivateFile(manifestPath(), QJsonDocument(m_manifest).toJson());
    }

    bool networkPortAvailable(const RuntimeOptions &options, const RuntimeOptions &previous, QString &error) const
    {
        const auto address = listenerAddress(options);
        if (address.isNull()) {
            error = u"Choose a valid local listen address."_s;
            return false;
        }
        for (const auto port : {options.proxyPort, options.httpPort, options.socksPort}) {
            if (port == 0 || (m_ready && (port == m_port || port == previous.httpPort || port == previous.socksPort))) {
                continue;
            }
            QTcpServer listener;
            if (!listener.listen(address, port)) {
                error = u"Proxy port %1 cannot be bound to %2. Choose another port or address."_s
                            .arg(port)
                            .arg(options.bindAddress);
                return false;
            }
            listener.close();
        }
        return true;
    }

    QString restoreRuntime(const RuntimeOptions &previous, bool restart, bool systemProxy, QString error)
    {
        if (m_ready) {
            const auto stopError = stopCore(true);
            if (!stopError.isEmpty()) {
                error += u' ' + stopError;
            }
        }
        m_runtime = previous;
        if (restart) {
            const auto startError = startCore(previous.proxyPort, true);
            if (!startError.isEmpty()) {
                return error + u" The previous network settings could not be restarted. "_s + startError;
            }
            if (systemProxy) {
                QString proxyError;
                if (!m_proxy.acquire(proxyAddress(previous), m_port, previous.systemProxyBypass, proxyError)) {
                    error += u' ' + proxyError;
                }
            }
        }
        return error;
    }

    QString applyRuntimeOptions(const RuntimeOptions &requested, bool persistFile, const QByteArray *expectedFile = nullptr)
    {
        const auto saveSettings = [&requested, persistFile, expectedFile]() -> QString {
            if (!persistFile) {
                return {};
            }
            const auto path = runtimeSettingsPath();
            QString error;
            if (expectedFile && (readConfig(path, error) != *expectedFile || !error.isEmpty())) {
                return u"The network settings changed on disk. Apply the ports again after they reload."_s;
            }
            return writePrivateFile(path, renderRuntimeOptions(requested)) ? QString() : u"Could not save proxy-settings.yaml."_s;
        };
        const auto previous = m_runtime;
        if (requested.proxyPort != previous.proxyPort || requested.httpPort != previous.httpPort
            || requested.socksPort != previous.socksPort || !m_ready) {
            QString portError;
            if (!networkPortAvailable(requested, previous, portError)) {
                return portError;
            }
        }

        const bool restart = coreOptionsChanged(previous, requested);
        const bool bypassChanged = previous.systemProxyBypass != requested.systemProxyBypass;
        const bool wasRunning = m_ready;
        const bool wasProxy = m_proxy.enabled();
        if (!restart && !bypassChanged) {
            if (const auto error = saveSettings(); !error.isEmpty()) {
                return error;
            }
            m_runtime = requested;
            if (persistFile) {
                m_settingsError.clear();
            }
            return {};
        }

        if (restart) {
            if (wasRunning) {
                if (const auto error = stopCore(true); !error.isEmpty()) {
                    return error;
                }
            }
            m_runtime = requested;
            if (wasRunning) {
                const auto startError = startCore(m_runtime.proxyPort, true);
                if (!startError.isEmpty()) {
                    return restoreRuntime(previous, wasRunning, wasProxy, startError);
                }
            }
        } else {
            m_runtime = requested;
        }

        QString error;
        if (wasProxy && (restart || bypassChanged)) {
            if (!m_proxy.release()) {
                error = u"Could not release the previous system proxy settings."_s;
            }
            if (error.isEmpty() && !m_proxy.acquire(proxyAddress(requested), m_port, requested.systemProxyBypass, error)) {
                error = error.isEmpty() ? u"Could not update the system proxy."_s : error;
            }
        }
        if (error.isEmpty()) {
            error = saveSettings();
        }
        if (!error.isEmpty()) {
            return restoreRuntime(previous, wasRunning, wasProxy, error);
        }
        if (persistFile) {
            m_settingsError.clear();
        }
        return {};
    }

    void reloadAdvancedOverrides()
    {
        const auto path = runtimeOverridesPath();
        if (!m_settingsWatcher.files().contains(path) && QFileInfo::exists(path)) {
            m_settingsWatcher.addPath(path);
        }
        QString error;
        const auto data = QFileInfo::exists(path) ? readConfig(path, error) : emptyOverrides;
        if (!error.isEmpty() || !validateRuntimeOverrides(data, error)) {
            m_overridesError = error;
            m_error = error;
            Q_EMIT Changed();
            return;
        }
        if (data == m_overrides) {
            if (!m_overridesError.isEmpty()) {
                if (m_error == m_overridesError) {
                    m_error = m_settingsError;
                }
                m_overridesError.clear();
                Q_EMIT Changed();
            }
            return;
        }

        // Validation succeeded, so a previous startup or live-reload error no
        // longer describes the file being applied. Clear it before change()
        // computes the aggregate status; otherwise the stale error remains
        // visible after an otherwise successful hot reload.
        m_overridesError.clear();
        const auto result = change([this, data] {
            const auto previous = m_overrides;
            m_overrides = data;
            if (m_current.isEmpty()) {
                return QString();
            }
            QString reloadError;
            const auto source = readConfig(sourcePath(m_current), reloadError);
            const auto rules = readConfig(rulesPath(m_current), reloadError);
            if (!reloadError.isEmpty() || !prepare(m_current, source, rules, reloadError)
                || (m_ready && !reloadCore(reloadError))) {
                m_overrides = previous;
                return reloadError;
            }
            m_rulesStatus = m_ready ? u"Advanced overrides loaded."_s : u"Advanced overrides validated."_s;
            return QString();
        });
        if (!result.isEmpty()) {
            m_overridesError = result;
        }
    }

    void reloadRuntimeSettings()
    {
        if (m_busy || m_collecting) {
            m_settingsTimer.start();
            return;
        }
        reloadAdvancedOverrides();
        const auto path = runtimeSettingsPath();
        if (!m_settingsWatcher.files().contains(path) && QFileInfo::exists(path)) {
            m_settingsWatcher.addPath(path);
        }
        QString error;
        const auto data = readConfig(path, error);
        RuntimeOptions requested;
        if (error.isEmpty() && !parseRuntimeOptions(data, requested, error)) {
            m_settingsError = error;
            m_error = m_settingsError;
            Q_EMIT Changed();
            return;
        }
        if (!error.isEmpty()) {
            m_settingsError = u"Could not reload proxy-settings.yaml. "_s + error;
            m_error = m_settingsError;
            Q_EMIT Changed();
            return;
        }
        if (networkOptions(requested) == networkOptions(m_runtime)) {
            if (!m_settingsError.isEmpty()) {
                if (m_error == m_settingsError) {
                    m_error = m_overridesError;
                }
                m_settingsError.clear();
                Q_EMIT Changed();
            }
            return;
        }
        m_settingsError.clear();
        const auto result = change([this, requested] {
            return applyRuntimeOptions(requested, false);
        });
        m_settingsError = result;
    }

    QString setTun(bool enabled)
    {
        if (enabled == m_tunActive) {
            return QString();
        }
        if (!m_tunAvailable || m_current.isEmpty() || executable().isEmpty()) {
            return u"Install the Chengyu TUN service and import a Mihomo subscription first."_s;
        }
        QDBusUnixFileDescriptor descriptor;
        if (enabled) {
            const QDBusReply<QDBusUnixFileDescriptor> response(tunCall("Open", 120000));
            if (!response.isValid()) {
                return response.error().message();
            }
            descriptor = response.value();
            if (!descriptor.isValid()) {
                tunOperation("Close");
                return u"The TUN service did not return a network device."_s;
            }
        }
        const bool wasRunning = m_ready;
        const bool wasProxy = m_proxy.enabled();
        const auto previousDescriptor = m_tunDescriptor;
        if (const auto error = stopCore(!enabled); !error.isEmpty()) {
            if (descriptor.isValid()) {
                tunOperation("Close");
            }
            QString proxyError;
            if (wasProxy && m_ready) {
                m_proxy.acquire(proxyAddress(m_runtime), m_port, m_runtime.systemProxyBypass, proxyError);
            }
            return QString(error + u' ' + proxyError).trimmed();
        }
        m_tunDescriptor = descriptor;
        auto error = (enabled || wasRunning) ? startCore(m_runtime.proxyPort, wasProxy || m_systemProxyEnabled) : QString();
        if (error.isEmpty() && enabled && !wasProxy && !DesktopProxy::clearStoppedLocalProxy()) {
            error = u"Could not clear the stopped local desktop proxy."_s;
        }
        if (!error.isEmpty()) {
            const auto closeError = stopCore();
            if (!closeError.isEmpty()) {
                error += u' ' + closeError;
            }
            m_tunDescriptor = previousDescriptor;
            if (wasRunning && !startCore(m_runtime.proxyPort, wasProxy).isEmpty()) {
                error += u" The previous proxy could not be restarted.";
            }
        } else if (!enabled && previousDescriptor.isValid()) {
            error = tunOperation("Close");
        }
        if (wasProxy && m_ready) {
            QString proxyError;
            if (!m_proxy.acquire(proxyAddress(m_runtime), m_port, m_runtime.systemProxyBypass, proxyError)) {
                error += u' ' + proxyError;
            }
        }
        return error.trimmed();
    }

    QString setSystemProxy(bool enabled)
    {
        if (!enabled) {
            return m_proxy.release() ? QString() : u"Could not restore the previous system proxy settings."_s;
        }
        if (m_proxy.enabled()) {
            return QString();
        }
        if (const auto error = DesktopProxy::takeoverError(); !error.isEmpty()) {
            return error;
        }
        if (!m_ready || m_port != m_runtime.proxyPort) {
            QTcpServer preferredPort;
            if (!preferredPort.listen(listenerAddress(m_runtime), m_runtime.proxyPort)) {
                return u"Local proxy port %1 is already in use. Stop the other proxy before enabling the Chengyu system proxy."_s.arg(m_runtime.proxyPort);
            }
            preferredPort.close();
        }
        if (m_ready && m_port != m_runtime.proxyPort) {
            if (const auto error = stopCore(true); !error.isEmpty()) {
                return error;
            }
        }
        auto error = m_ready ? QString() : startCore(m_runtime.proxyPort, true);
        if (!error.isEmpty()) {
            return error;
        }
        m_proxy.acquire(proxyAddress(m_runtime), m_port, m_runtime.systemProxyBypass, error);
        return error;
    }

    QString savePreference(bool &preference, bool enabled)
    {
        if (preference == enabled) {
            return {};
        }
        preference = enabled;
        if (persist()) {
            return {};
        }
        preference = !enabled;
        return u"Could not save the proxy preference."_s;
    }

    QString changeRoutingPreference(bool &preference, bool enabled, QString (MihomoService::*apply)(bool), bool wasActive)
    {
        if (const auto error = (this->*apply)(enabled); !error.isEmpty()) {
            return error;
        }
        const auto error = savePreference(preference, enabled);
        if (!error.isEmpty() && enabled != wasActive) {
            const auto restoreError = (this->*apply)(wasActive);
            return QString(error + u' ' + restoreError).trimmed();
        }
        return error;
    }

    QString busyError() const
    {
        return u"Mihomo is handling another change. Try again when it finishes."_s;
    }

    QString change(const std::function<QString()> &operation)
    {
        if (m_busy || m_collecting) {
            return busyError();
        }
        m_busy = true;
        Q_EMIT Changed();
        const auto result = operation();
        m_error = result.isEmpty() ? (!m_overridesError.isEmpty() ? m_overridesError : m_settingsError) : result;
        m_busy = false;
        Q_EMIT Changed();
        return result;
    }

    void fetch(const QString &id, QJsonObject profile, const QUrl &url)
    {
        m_busy = true;
        m_error.clear();
        Q_EMIT Changed();
        QNetworkRequest request(url);
        // Subscription servers use this identifier to return a Clash YAML profile.
        request.setHeader(QNetworkRequest::UserAgentHeader, u"ClashMeta"_s);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(16000);
        auto *reply = m_download.get(request);
        auto content = std::make_shared<QByteArray>();
        connect(reply, &QIODevice::readyRead, this, [reply, content] {
            content->append(reply->read(configLimit + 1 - content->size()));
            if (content->size() > configLimit) {
                reply->abort();
            }
        });
        connect(reply, &QNetworkReply::finished, this, [this, id, profile, reply, content]() mutable {
            content->append(reply->read(configLimit + 1 - content->size()));
            if (content->size() > configLimit) {
                m_error = u"The subscription exceeds the download size limit."_s;
            } else if (reply->error() != QNetworkReply::NoError) {
                const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                m_error = status ? u"The subscription returned HTTP %1."_s.arg(status)
                                 : u"Could not download the subscription. Check the network or TLS certificate."_s;
                if (reply->error() == QNetworkReply::SslHandshakeFailedError) {
                    m_error = u"The subscription TLS certificate could not be verified."_s;
                }
            } else {
                const auto quota = reply->rawHeader("Subscription-Userinfo");
                if (!quota.isEmpty()) {
                    QJsonObject usage;
                    for (const auto &pair : quota.split(';')) {
                        const auto parts = pair.trimmed().split('=');
                        bool valid = false;
                        const auto value = parts.size() == 2 ? parts[1].trimmed().toLongLong(&valid) : 0;
                        if (valid && value >= 0 && (parts[0] == "upload" || parts[0] == "download" || parts[0] == "total" || parts[0] == "expire")) {
                            usage.insert(QString::fromLatin1(parts[0]), value);
                        }
                    }
                    profile.insert(u"usage"_s, usage);
                } else {
                    profile.remove(u"usage"_s);
                }
                if (profile.value(u"autoName"_s).toBool()) {
                    const auto title = subscriptionTitle(reply);
                    if (!title.isEmpty()) {
                        profile.insert(u"name"_s, title);
                    }
                }
                profile.insert(u"updated"_s, timestamp());
                QString savedId = id;
                m_error = storeSubscription(savedId, profile, *content);
                if (id.isEmpty() && m_error.isEmpty()) {
                    const auto activationError = activateProfile(savedId, true);
                    if (!activationError.isEmpty()) {
                        m_error = u"Subscription saved, but Mihomo could not activate it: "_s + activationError;
                    }
                }
            }
            reply->deleteLater();
            if (m_error.isEmpty()) {
                m_error = !m_overridesError.isEmpty() ? m_overridesError : m_settingsError;
            }
            m_busy = false;
            Q_EMIT Changed();
        });
    }

    void refreshCurrentSubscription()
    {
        if (!m_ready) {
            return;
        }
        const auto profile = m_profiles.value(m_current).toObject();
        const auto updated = QDateTime::fromString(profile.value(u"updated"_s).toString(), Qt::ISODate);
        const auto now = QDateTime::currentDateTime();
        if ((updated.isValid() && updated.secsTo(now) < 24 * 60 * 60)
            || (m_autoRefreshProfile == m_current && m_autoRefreshAttempt.secsTo(now) < 15 * 60)) {
            return;
        }
        const QUrl url(profile.value(u"url"_s).toString());
        if (validSource(url)) {
            if (m_busy || m_collecting) {
                QTimer::singleShot(250, this, &MihomoService::refreshCurrentSubscription);
                return;
            }
            m_autoRefreshProfile = m_current;
            m_autoRefreshAttempt = now;
            fetch(m_current, profile, url);
        }
    }

    QString storeSubscription(QString &id, const QJsonObject &profile, const QByteArray &payload)
    {
        const bool existing = !id.isEmpty();
        if (!existing) {
            id = QUuid::createUuid().toString(QUuid::Id128);
        }
        auto discardNewProfile = qScopeGuard([&] {
            if (!existing) {
                QDir(profileData(id)).removeRecursively();
                QFileInfo(rulesPath(id)).dir().removeRecursively();
            }
        });
        QString error;
        if (!QDir().mkpath(profileData(id)) || !QDir().mkpath(QFileInfo(rulesPath(id)).absolutePath())) {
            return u"Could not create the subscription directories."_s;
        }
        if (!existing && !writePrivateFile(rulesPath(id), emptyRules)) {
            return u"Could not create rules.yaml."_s;
        }
        const auto rules = readConfig(rulesPath(id), error);
        if (!error.isEmpty()) {
            return u"Could not read rules.yaml."_s;
        }
        if (!prepare(id, payload, rules, error)) {
            return error;
        }
        const bool active = m_ready && id == m_current;
        const auto before = existing ? readConfig(sourcePath(id), error) : QByteArray();
        if (!error.isEmpty() || !writePrivateFile(sourcePath(id), payload)) {
            return u"Could not save the subscription."_s;
        }
        if (active && !reloadCore(error)) {
            writePrivateFile(sourcePath(id), before);
            return error;
        }
        const auto previous = m_profiles.value(id);
        const auto previousCurrent = m_current;
        m_profiles.insert(id, profile);
        if (m_current.isEmpty()) {
            m_current = id;
        }
        if (!persist()) {
            if (existing) {
                writePrivateFile(sourcePath(id), before);
                m_profiles.insert(id, previous);
            } else {
                m_profiles.remove(id);
            }
            m_current = previousCurrent;
            if (active && prepare(id, before, rules, error)) {
                reloadCore(error);
            }
            return u"Could not save subscription metadata."_s;
        }
        discardNewProfile.dismiss();
        if (m_current == id) {
            m_lastRules = rules;
            m_rulesStatus = active ? u"Rules loaded."_s : u"Rules validated."_s;
            watchRules();
        }
        writePrivateFile(lastGoodRulesPath(id), rules);
        return {};
    }

    QString socketPath() const
    {
        return m_socketDir.filePath(u"control.sock"_s);
    }

    static QString candidatePath(const QString &id)
    {
        return profileData(id) + u"/candidate.yaml";
    }

    bool prepare(const QString &id, const QByteArray &source, const QByteArray &rules, QString &error)
    {
        QString outbound;
#ifdef Q_OS_LINUX
        if (!m_tunDescriptor.isValid()) {
            outbound = underlyingInterface();
        }
#endif
        auto runtime = m_runtime;
        runtime.proxyPort = m_port ? m_port : m_runtime.proxyPort;
        const auto payload = combineConfig(source, rules, m_overrides, socketPath(), m_mode, m_tunDescriptor.isValid(), {}, runtime, error);
        if (!error.isEmpty()) {
            return false;
        }
        const auto program = executable();
        if (program.isEmpty()) {
            error = u"Mihomo is not installed. Install the mihomo executable to validate configurations."_s;
            return false;
        }
        if (!seedDefaultGeoData(source, profileData(id))) {
            error = u"Could not prepare the bundled Mihomo GeoIP and GeoSite data."_s;
            return false;
        }
        const auto path = profileData(id) + u"/validation.yaml";
        if (!writePrivateFile(path, payload)) {
            error = u"Could not save the generated Mihomo configuration."_s;
            return false;
        }
        const auto cleanup = qScopeGuard([&path] { QFile::remove(path); });
        QProcess test;
        test.setStandardOutputFile(QProcess::nullDevice());
        test.setStandardErrorFile(QProcess::nullDevice());
        QEventLoop validation;
        QTimer deadline;
        deadline.setSingleShot(true);
        connect(&test, &QProcess::finished, &validation, &QEventLoop::quit);
        connect(&test, &QProcess::errorOccurred, &validation, [&validation](QProcess::ProcessError reason) {
            if (reason == QProcess::FailedToStart) {
                validation.quit();
            }
        });
        connect(&deadline, &QTimer::timeout, &validation, &QEventLoop::quit);
        test.start(program, {u"-t"_s, u"-d"_s, profileData(id), u"-f"_s, path});
        // On a new profile Mihomo can fetch GeoIP and GeoSite data during -t.
        if (test.state() != QProcess::NotRunning) {
            deadline.start(45000);
            validation.exec(QEventLoop::ExcludeUserInputEvents);
        }
        if (test.state() != QProcess::NotRunning) {
            test.kill();
            test.waitForFinished(1000);
            error = u"Mihomo timed out while checking the configuration. Check connectivity to its GeoIP and GeoSite download sources."_s;
            return false;
        }
        if (test.error() == QProcess::FailedToStart || test.exitStatus() != QProcess::NormalExit || test.exitCode() != 0) {
            error = u"Mihomo rejected the configuration. Check the subscription format and names used in rules.yaml."_s;
            return false;
        }
        // Metadata downloads during validation use the existing system route;
        // only the serving instance needs a separate exit from a proxy TUN.
        const auto runtimePayload = outbound.isEmpty()
            ? payload
            : combineConfig(source, rules, m_overrides, socketPath(), m_mode, false, outbound, runtime, error);
        if (!error.isEmpty() || !writePrivateFile(candidatePath(id), runtimePayload)) {
            error = u"Could not save the generated Mihomo configuration."_s;
            return false;
        }
        return true;
    }

    QString startCore(quint16 preferredPort = 0, bool requirePreferredPort = false)
    {
        if (m_ready) {
            return {};
        }
        if (preferredPort == 0) {
            preferredPort = m_runtime.proxyPort;
        }
        if (m_current.isEmpty()) {
            return u"Import a subscription before starting Mihomo."_s;
        }
        QTcpServer port;
        if (!m_socketDir.isValid()) {
            return u"Could not allocate a private Mihomo controller and local proxy port."_s;
        }
        const auto address = listenerAddress(m_runtime);
        if (!port.listen(address, preferredPort) && (requirePreferredPort || !port.listen(address))) {
            return u"Could not allocate a private Mihomo controller and local proxy port."_s;
        }
        m_port = port.serverPort();
        port.close();
        QString error;
        const auto source = readConfig(sourcePath(m_current), error);
        if (!error.isEmpty()) {
            return error;
        }
        auto rules = readConfig(rulesPath(m_current), error);
        QString rejectedRules;
        if (!error.isEmpty() || !prepare(m_current, source, rules, error)) {
            rejectedRules = error;
            error.clear();
            const auto previous = readConfig(lastGoodRulesPath(m_current), error);
            if (!error.isEmpty() || previous == rules || !prepare(m_current, source, previous, error)) {
                return rejectedRules;
            }
            rules = previous;
        }
        QFile::remove(socketPath());
        m_tunListening = false;
        m_tunOutput.clear();
#ifdef Q_OS_LINUX
        if (m_tunDescriptor.isValid()) {
            const int fd = m_tunDescriptor.fileDescriptor();
            m_core.setChildProcessModifier([fd] {
                const int target = Chengyu::Tun::childDescriptor;
                if (dup2(fd, target) < 0 || fcntl(target, F_SETFD, 0) < 0) {
                    _exit(126);
                }
            });
        } else {
            m_core.setChildProcessModifier({});
        }
#endif
        m_core.start(executable(), {u"-d"_s, profileData(m_current), u"-f"_s, candidatePath(m_current)});
        if (!m_core.waitForStarted(2500)) {
            return u"Could not start Mihomo."_s;
        }
        for (int attempt = 0; attempt < 28 && m_core.state() != QProcess::NotRunning; ++attempt) {
            if (QFile::exists(socketPath())) {
                const auto version = request("GET", u"/version"_s, {}, 400);
                const auto host = proxyAddress(m_runtime);
                const auto canConnect = [&host](quint16 port) {
                    if (port == 0) {
                        return true;
                    }
                    QTcpSocket proxy;
                    proxy.setProxy(QNetworkProxy::NoProxy);
                    proxy.connectToHost(host, port);
                    return proxy.waitForConnected(100);
                };
                inspectCoreOutput();
                if (version.ok && canConnect(m_port) && canConnect(m_runtime.httpPort) && canConnect(m_runtime.socksPort)
                    && (!m_tunDescriptor.isValid() || m_tunListening)) {
                    if (m_tunDescriptor.isValid()) {
                        if (const auto error = tunOperation("Enable"); !error.isEmpty()) {
                            stopCore();
                            return error;
                        }
                        m_tunActive = true;
                    }
                    m_version = version.object.value(u"version"_s).toString();
                    m_ready = true;
                    m_speedClock.restart();
                    m_lastSample = -1;
                    m_lastCpuTicks = -1;
                    m_lastRules = rules;
                    m_rulesStatus = rejectedRules.isEmpty() ? u"Rules loaded."_s : u"Running the last working rules. %1"_s.arg(rejectedRules);
                    writePrivateFile(lastGoodRulesPath(m_current), rules);
                    collectGroups();
                    collectRules();
                    QTimer::singleShot(0, this, &MihomoService::refreshCurrentSubscription);
                    return {};
                }
            }
            m_core.waitForFinished(100);
        }
        const bool tun = m_tunDescriptor.isValid();
        stopCore(true);
        return tun ? u"Mihomo did not start the TUN listener."_s : u"Mihomo did not open its local controller and proxy port."_s;
    }

    QString stopCore(bool keepTun = false)
    {
        cancelNodeTest();
        if (!m_proxy.release()) {
            const auto tunError = keepTun ? QString() : closeTun();
            const auto proxyError = u"Could not restore the previous system proxy settings."_s;
            return tunError.isEmpty() ? proxyError : proxyError + u' ' + tunError;
        }
        if (keepTun && m_tunDescriptor.isValid() && m_tunActive) {
            if (const auto error = tunOperation("Pause"); !error.isEmpty()) {
                return error;
            }
            m_tunActive = false;
        }
        const auto tunError = keepTun ? QString() : closeTun();
        m_ready = false;
        m_metrics = {};
        m_groups = {};
        m_nodes = {};
        m_rules = {};
        if (m_core.state() != QProcess::NotRunning) {
            m_core.terminate();
            if (!m_core.waitForFinished(1000)) {
                m_core.kill();
                m_core.waitForFinished(1000);
            }
        }
        m_port = 0;
        m_version.clear();
        return tunError;
    }

    QString closeTun()
    {
        m_tunActive = false;
        if (!m_tunDescriptor.isValid()) {
            return {};
        }
        m_tunDescriptor = {};
        return tunOperation("Close");
    }

    void inspectCoreOutput()
    {
        const auto data = m_core.readAllStandardOutput();
        if (!m_tunDescriptor.isValid() || m_tunListening || data.isEmpty()) {
            return;
        }
        m_tunOutput += data;
        m_tunListening = m_tunOutput.contains("Tun[chengyu-tun0] proxy listening at:");
        m_tunOutput = m_tunListening ? QByteArray() : m_tunOutput.right(96);
    }

    void tunHelperGone()
    {
        if (!m_tunDescriptor.isValid()) {
            return;
        }
        if (m_busy || m_collecting) {
            QTimer::singleShot(200, this, &MihomoService::tunHelperGone);
            return;
        }
        m_tunDescriptor = {};
        m_tunActive = false;
        change([this] {
            const bool wasProxy = m_proxy.enabled();
            auto error = stopCore();
            if (error.isEmpty()) {
                error = startCore();
            }
            if (error.isEmpty() && wasProxy) {
                m_proxy.acquire(proxyAddress(m_runtime), m_port, m_runtime.systemProxyBypass, error);
            }
            return error.isEmpty() ? u"The TUN service stopped. Mihomo is running with its local proxy port."_s : error;
        });
    }

    bool reloadCore(QString &error)
    {
        if (!request("PUT", u"/configs?force=true"_s, {{u"path"_s, candidatePath(m_current)}}).ok) {
            error = u"Mihomo could not reload the configuration. The previous configuration is still selected."_s;
            return false;
        }
        collectGroups();
        collectRules();
        return true;
    }

    void watchRules()
    {
        if (!m_watcher.files().isEmpty()) {
            m_watcher.removePaths(m_watcher.files());
        }
        if (!m_watcher.directories().isEmpty()) {
            m_watcher.removePaths(m_watcher.directories());
        }
        if (!m_current.isEmpty()) {
            const auto path = rulesPath(m_current);
            m_watcher.addPath(QFileInfo(path).absolutePath());
            if (QFile::exists(path)) {
                m_watcher.addPath(path);
            }
        }
    }

    void reloadRules()
    {
        if (m_busy || m_collecting) {
            m_ruleTimer.start();
            return;
        }
        if (!m_current.isEmpty()) {
            change([this] {
                updateRules();
                return QString();
            });
        }
    }

    void updateRules()
    {
        watchRules();
        QString error;
        const auto rules = readConfig(rulesPath(m_current), error);
        if (!error.isEmpty()) {
            m_rulesStatus = u"Could not read rules.yaml. The active rules have not changed."_s;
            return;
        }
        if (rules == m_lastRules) {
            m_rulesStatus = m_ready ? u"Rules loaded."_s : u"Rules saved."_s;
            return;
        }
        const auto source = readConfig(sourcePath(m_current), error);
        if (error.isEmpty() && prepare(m_current, source, rules, error) && (!m_ready || reloadCore(error))) {
            m_lastRules = rules;
            m_rulesStatus = m_ready ? u"Rules loaded."_s : u"Rules validated. Start Mihomo to use them."_s;
            writePrivateFile(lastGoodRulesPath(m_current), rules);
        } else {
            m_rulesStatus = m_ready ? u"Running the last working rules. %1"_s.arg(error) : error;
        }
    }

    void addProcessMetrics(QJsonObject &sample, qint64 duration)
    {
#ifdef Q_OS_LINUX
        const auto process = u"/proc/%1/"_s.arg(m_core.processId());
        QString error;
        const auto stat = readConfig(process + u"stat", error);
        const auto commandEnd = stat.lastIndexOf(')');
        if (commandEnd < 0) {
            return;
        }
        const auto fields = stat.sliced(commandEnd + 1).trimmed().split(' ');
        if (fields.size() <= 21) {
            return;
        }
        const long pageSize = sysconf(_SC_PAGESIZE);
        const long ticksPerSecond = sysconf(_SC_CLK_TCK);
        const auto ticks = fields[11].toLongLong() + fields[12].toLongLong();
        if (pageSize > 0) {
            sample.insert(u"memory"_s, fields[21].toLongLong() * pageSize);
        }
        if (ticksPerSecond > 0 && m_lastCpuTicks >= 0 && ticks >= m_lastCpuTicks && duration > 0) {
            sample.insert(u"cpu"_s, double(ticks - m_lastCpuTicks) * 100000.0 / (double(ticksPerSecond) * double(duration)));
        }
        m_lastCpuTicks = ticks;
#else
        Q_UNUSED(sample);
        Q_UNUSED(duration);
#endif
    }

    static int nodeSortRank(const QJsonObject &node)
    {
        if (!node.contains(u"latencyAt"_s)) {
            return 4;
        }
        if (!node.value(u"alive"_s).toBool()) {
            return 3;
        }
        return node.value(u"latency"_s).toInt() > 0 ? 0 : 2;
    }

    static void sortNodes(QJsonArray &nodes)
    {
        QList<QJsonObject> values;
        values.reserve(nodes.size());
        for (const auto &value : std::as_const(nodes)) {
            values.append(value.toObject());
        }
        std::stable_sort(values.begin(), values.end(), [](const auto &left, const auto &right) {
            const auto leftRank = nodeSortRank(left);
            const auto rightRank = nodeSortRank(right);
            if (leftRank != rightRank) {
                return leftRank < rightRank;
            }
            if (leftRank == 0) {
                const auto latency = left.value(u"latency"_s).toInt() - right.value(u"latency"_s).toInt();
                if (latency != 0) {
                    return latency < 0;
                }
            }
            return left.value(u"name"_s).toString().localeAwareCompare(right.value(u"name"_s).toString()) < 0;
        });
        nodes = {};
        for (const auto &node : std::as_const(values)) {
            nodes.append(node);
        }
    }

    void setNodeLatency(const QString &name, int latency, bool alive)
    {
        const auto measuredAt = QDateTime::currentMSecsSinceEpoch();
        for (qsizetype index = 0; index < m_nodes.size(); ++index) {
            auto node = m_nodes.at(index).toObject();
            if (node.value(u"name"_s).toString() != name) {
                continue;
            }
            node.insert(u"alive"_s, alive);
            node.insert(u"latency"_s, alive ? latency : 0);
            node.insert(u"latencyAt"_s, measuredAt);
            QJsonArray history = node.value(u"history"_s).toArray();
            history.append(QJsonObject{{u"time"_s, measuredAt}, {u"delay"_s, alive ? latency : 0}});
            while (history.size() > 10) {
                history.removeFirst();
            }
            node.insert(u"history"_s, history);
            m_nodes.replace(index, node);
            return;
        }
    }

    void cancelNodeTest()
    {
        const auto replies = std::exchange(m_delayReplies, {});
        const bool wasTesting = m_delayRemaining > 0;
        m_delayRemaining = 0;
        m_delayTotal = 0;
        m_delayCompleted = 0;
        m_delaySucceeded = 0;
        for (auto *reply : replies) {
            reply->abort();
        }
        if (wasTesting) {
            m_busy = false;
        }
    }

    void finishNodeTest()
    {
        m_delayRemaining = 0;
        m_busy = false;
        sortNodes(m_nodes);
        if (m_delaySucceeded == 0 && m_delayTotal > 0) {
            m_error = u"Every node failed the latency test."_s;
        }
        Q_EMIT Changed();
    }

    bool collectGroups()
    {
        const auto result = request("GET", u"/proxies"_s);
        if (!result.ok) {
            return false;
        }
        const auto proxies = result.object.value(u"proxies"_s).toObject();
        QJsonArray groups;
        QHash<QString, QJsonObject> nodeObjects;
        QHash<QString, QString> nodeProviders;
        QHash<QString, QSet<QString>> nodeGroups;
        QHash<QString, QJsonObject> previousNodes;
        for (const auto &entry : std::as_const(m_nodes)) {
            const auto node = entry.toObject();
            previousNodes.insert(node.value(u"name"_s).toString(), node);
        }
        const QSet<QString> builtins{u"DIRECT"_s, u"REJECT"_s, u"REJECT-DROP"_s, u"PASS"_s, u"PASS-RULE"_s, u"COMPATIBLE"_s};
        for (auto it = proxies.constBegin(); it != proxies.constEnd(); ++it) {
            const auto object = it.value().toObject();
            if (object.contains(u"all"_s)) {
                QJsonArray members;
                for (const auto &member : object.value(u"all"_s).toArray()) {
                    if (!isInformationalNode(member.toString())) {
                        members.append(member);
                    }
                }
                auto group = QJsonObject{{u"name"_s, it.key()},
                                         {u"now"_s, object.value(u"now"_s)},
                                         {u"type"_s, object.value(u"type"_s)},
                                         {u"all"_s, members}};
                const auto health = proxyHealth(object);
                for (auto healthIt = health.constBegin(); healthIt != health.constEnd(); ++healthIt) {
                    group.insert(healthIt.key(), healthIt.value());
                }
                groups.append(group);
                for (const auto &member : std::as_const(members)) {
                    nodeGroups[member.toString()].insert(it.key());
                }
            } else if (!builtins.contains(it.key()) && !isInformationalNode(it.key())) {
                auto node = QJsonObject{{u"name"_s, it.key()}, {u"type"_s, object.value(u"type"_s)}};
                const auto health = proxyHealth(object);
                for (auto healthIt = health.constBegin(); healthIt != health.constEnd(); ++healthIt) {
                    node.insert(healthIt.key(), healthIt.value());
                }
                mergePreviousHealth(node, previousNodes.value(it.key()));
                nodeObjects.insert(it.key(), node);
            }
        }
        const auto providers = request("GET", u"/providers/proxies"_s);
        if (providers.ok) {
            const auto inventory = providers.object.value(u"providers"_s).toObject();
            for (auto it = inventory.constBegin(); it != inventory.constEnd(); ++it) {
                const auto provider = it.value().toObject();
                if (provider.value(u"vehicleType"_s).toString() == u"Compatible") {
                    continue;
                }
                for (const auto &entry : provider.value(u"proxies"_s).toArray()) {
                    const auto proxy = entry.toObject();
                    const auto name = proxy.value(u"name"_s).toString();
                    if (!name.isEmpty() && !isInformationalNode(name)) {
                        auto node = nodeObjects.value(name);
                        node.insert(u"name"_s, name);
                        if (!node.contains(u"type"_s)) {
                            node.insert(u"type"_s, proxy.value(u"type"_s));
                        }
                        const auto health = proxyHealth(proxy);
                        for (auto healthIt = health.constBegin(); healthIt != health.constEnd(); ++healthIt) {
                            node.insert(healthIt.key(), healthIt.value());
                        }
                        mergePreviousHealth(node, previousNodes.value(name));
                        nodeProviders.insert(name, it.key());
                        nodeObjects.insert(name, node);
                    }
                }
            }
        } else {
            for (const auto &entry : std::as_const(m_nodes)) {
                const auto node = entry.toObject();
                if (node.contains(u"provider"_s)) {
                    nodeObjects.insert(node.value(u"name"_s).toString(), node);
                }
            }
        }
        QStringList nodeNames = nodeObjects.keys();
        nodeNames.sort(Qt::CaseInsensitive);
        QJsonArray nodes;
        for (const auto &name : std::as_const(nodeNames)) {
            auto node = nodeObjects.value(name);
            if (const auto provider = nodeProviders.value(name); !provider.isEmpty()) {
                node.insert(u"provider"_s, provider);
            }
            auto memberships = nodeGroups.value(name).values();
            memberships.sort(Qt::CaseInsensitive);
            node.insert(u"groups"_s, QJsonArray::fromStringList(memberships));
            nodes.append(node);
        }
        sortNodes(nodes);
        if (m_groups == groups && m_nodes == nodes) {
            return false;
        }
        m_groups = std::move(groups);
        m_nodes = std::move(nodes);
        return true;
    }

    void collectRules()
    {
        const auto result = request("GET", u"/rules"_s);
        if (result.ok) {
            m_rules = result.object.value(u"rules"_s).toArray();
        }
    }

    Reply request(const QByteArray &method, const QString &path, const QJsonObject &data = {}, int timeout = 1800)
    {
        QNetworkRequest spec(QUrl(u"unix+http://localhost"_s + path));
        spec.setAttribute(QNetworkRequest::FullLocalServerNameAttribute, socketPath());
        spec.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
        auto *reply = m_api.sendCustomRequest(spec, method, data.isEmpty() ? QByteArray() : QJsonDocument(data).toJson(QJsonDocument::Compact));
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        timer.start(timeout);
        if (!reply->isFinished()) {
            loop.exec(QEventLoop::ExcludeUserInputEvents);
        }
        const bool ok = reply->isFinished() && reply->error() == QNetworkReply::NoError;
        const Reply result{ok, ok ? QJsonDocument::fromJson(reply->readAll()).object() : QJsonObject()};
        reply->abort();
        reply->deleteLater();
        return result;
    }

    QJsonObject m_manifest;
    QJsonObject m_profiles;
    QString m_current;
    QString m_mode;
    RuntimeOptions m_runtime;
    QString m_settingsError;
    QString m_overridesError;
    QTemporaryDir m_socketDir;
    QNetworkAccessManager m_api;
    QNetworkAccessManager m_download;
    QProcess m_core;
    QFileSystemWatcher m_watcher;
    QFileSystemWatcher m_settingsWatcher;
    QTimer m_ruleTimer;
    QTimer m_settingsTimer;
    QTimer m_nodeTimer;
    QTimer m_subscriptionTimer;
    QDateTime m_autoRefreshAttempt;
    QString m_autoRefreshProfile;
    bool m_startOnLogin = false;
    bool m_systemProxyEnabled = false;
    bool m_tunEnabled = false;
    DesktopProxy m_proxy;
    QDBusUnixFileDescriptor m_tunDescriptor;
    QDBusServiceWatcher m_tunWatcher;
    QByteArray m_tunOutput;
    bool m_tunAvailable = false;
    bool m_tunActive = false;
    bool m_tunListening = false;
    quint16 m_port = 0;
    bool m_busy = false;
    bool m_ready = false;
    bool m_collecting = false;
    int m_delayRemaining = 0;
    int m_delayCompleted = 0;
    int m_delayTotal = 0;
    int m_delaySucceeded = 0;
    QSet<QNetworkReply *> m_delayReplies;
    QString m_error;
    QString m_version;
    QString m_rulesStatus;
    QByteArray m_lastRules;
    QByteArray m_overrides;
    QJsonObject m_metrics;
    QJsonArray m_groups;
    QJsonArray m_nodes;
    QJsonArray m_rules;
    QElapsedTimer m_speedClock;
    qint64 m_lastSample = -1;
    qint64 m_lastUpload = 0;
    qint64 m_lastDownload = 0;
    qint64 m_lastCpuTicks = -1;
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(u"chengyu-proxy-service"_s);
    if (app.arguments().contains(u"--login"_s)) {
        QString error;
        const auto manifest = QJsonDocument::fromJson(readConfig(manifestPath(), error)).object();
        const bool start = startsOnLogin(manifest) && !manifest.value(u"current"_s).toString().isEmpty() && Chengyu::managedProxyMode();
        // An unclean shutdown may have left KDE pointing at a stopped listener.
        if (!start && !QFileInfo::exists(desktopProxyLeasePath())) {
            return 0;
        }
        return QProcess::execute(u"/usr/bin/systemctl"_s, {u"--user"_s, u"start"_s, u"chengyu-proxy.service"_s});
    }
    auto bus = QDBusConnection::sessionBus();
    if (!bus.registerService(QString::fromLatin1(serviceName))) {
        return 1;
    }
    MihomoService service;
    if (!bus.registerObject(QString::fromLatin1(objectPath), &service, QDBusConnection::ExportAllSlots | QDBusConnection::ExportScriptableSignals)) {
        return 1;
    }
    std::signal(SIGTERM, [](int) {
        quitRequested = 1;
    });
    std::signal(SIGINT, [](int) {
        quitRequested = 1;
    });
    QTimer shutdown;
    QObject::connect(&shutdown, &QTimer::timeout, &app, [&app] {
        if (quitRequested) {
            app.quit();
        }
    });
    shutdown.start(150);
    return app.exec();
}

#include "mihomoservice.moc"
