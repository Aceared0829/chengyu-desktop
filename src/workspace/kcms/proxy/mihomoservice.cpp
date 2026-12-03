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
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QProcess>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSet>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>

#include <algorithm>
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
volatile std::sig_atomic_t quitRequested = 0;

QString json(const QJsonObject &object)
{
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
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
        return release();
    }

    bool acquire(quint16 port, QString &error)
    {
        if (enabled()) {
            return true;
        }
        const auto current = Chengyu::readProxyConfig();
        if (current.value(u"ProxyType"_s).toInt() != 0) {
            error = u"A desktop proxy is already configured. Disable it before enabling the Mihomo system proxy."_s;
            return false;
        }
        const QString address = u"127.0.0.1 "_s + QString::number(port);
        const QString http = u"http://"_s + address;
        const QString socks = u"socks://"_s + address;
        m_ours = {{u"ProxyType"_s, 1},
                  {u"httpProxy"_s, http},
                  {u"httpsProxy"_s, http},
                  {u"ftpProxy"_s, QString()},
                  {u"socksProxy"_s, socks},
                  {u"ReversedException"_s, false},
                  {u"NoProxyFor"_s, u"localhost,127.0.0.1,::1"_s}};
        m_previous = selectedKeys(current, m_ours);
        const QJsonObject lease{{u"applied"_s, QJsonObject::fromVariantMap(m_ours)}, {u"previous"_s, QJsonObject::fromVariantMap(m_previous)}};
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
            if (!restore.isEmpty() && !Chengyu::writeProxyConfig(restore)) {
                return false;
            }
        }
        m_ours.clear();
        m_previous.clear();
        return !QFile::exists(path()) || QFile::remove(path());
    }

    QJsonObject originalSettings() const
    {
        return enabled() ? QJsonObject::fromVariantMap(m_previous) : QJsonObject();
    }

private:
    const QStringList endpointKeys{u"httpProxy"_s, u"httpsProxy"_s, u"socksProxy"_s};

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
        return dataDirectory() + u"/desktop-proxy-lease.json";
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
        m_current = m_manifest.value(u"current"_s).toString();
        m_mode = m_manifest.value(u"mode"_s).toString(u"rule"_s);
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
        connect(&m_core, &QProcess::finished, this, [this] {
            const bool unexpected = std::exchange(m_ready, false);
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
            subscriptions.append(details);
        }
        return json({{u"profiles"_s, subscriptions},
                     {u"current"_s, m_current},
                     {u"mode"_s, m_mode},
                     {u"running"_s, m_ready},
                     {u"busy"_s, m_busy},
                     {u"program"_s, !executable().isEmpty()},
                     {u"systemProxy"_s, systemProxy},
                     {u"desktopProxyInUse"_s, !systemProxy && desktopProxy.value(u"ProxyType"_s).toInt() != 0},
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

    QString Start()
    {
        return change([this] {
            return startCore();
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
            if (!m_proxy.acquire(m_port, proxyError)) {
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
            if (const auto error = stopCore(); !error.isEmpty()) {
                if (descriptor.isValid()) {
                    tunOperation("Close");
                }
                return error;
            }
            m_tunDescriptor = descriptor;
            auto error = (enabled || wasRunning) ? startCore() : QString();
            if (!error.isEmpty() && enabled) {
                const auto closeError = stopCore();
                if (!closeError.isEmpty()) {
                    error += u' ' + closeError;
                }
                if (wasRunning && !startCore().isEmpty()) {
                    error += u" The previous proxy could not be restarted.";
                }
            }
            if (wasProxy && m_ready) {
                QString proxyError;
                if (!m_proxy.acquire(m_port, proxyError)) {
                    error += u' ' + proxyError;
                }
            }
            return error.trimmed();
        });
    }

    QString SetSystemProxy(bool enabled)
    {
        return change([this, enabled] {
            if (!enabled) {
                return m_proxy.release() ? QString() : u"Could not restore the previous system proxy settings."_s;
            }
            auto error = startCore();
            if (error.isEmpty()) {
                m_proxy.acquire(m_port, error);
            }
            return error;
        });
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
        return QStandardPaths::findExecutable(u"mihomo"_s);
    }

    static QString manifestPath()
    {
        return dataDirectory() + u"/subscriptions.json";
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

    static QJsonObject newProfile(const QString &name)
    {
        return {{u"name"_s, name}, {u"updated"_s, timestamp()}};
    }

    bool persist()
    {
        m_manifest.insert(u"profiles"_s, m_profiles);
        m_manifest.insert(u"mode"_s, m_mode);
        m_manifest.insert(u"current"_s, m_current);
        return writePrivateFile(manifestPath(), QJsonDocument(m_manifest).toJson());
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
        m_error = result;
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
            m_busy = false;
            Q_EMIT Changed();
        });
    }

    void refreshCurrentSubscription()
    {
        if (!m_ready || m_busy || m_collecting) {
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
        const auto payload = combineConfig(source, rules, socketPath(), m_port, m_mode, m_tunDescriptor.isValid(), {}, error);
        if (!error.isEmpty()) {
            return false;
        }
        const auto program = executable();
        if (program.isEmpty()) {
            error = u"Mihomo is not installed. Install the mihomo executable to validate configurations."_s;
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
        const auto runtime = outbound.isEmpty() ? payload : combineConfig(source, rules, socketPath(), m_port, m_mode, false, outbound, error);
        if (!error.isEmpty() || !writePrivateFile(candidatePath(id), runtime)) {
            error = u"Could not save the generated Mihomo configuration."_s;
            return false;
        }
        return true;
    }

    QString startCore()
    {
        if (m_ready) {
            return {};
        }
        if (m_current.isEmpty()) {
            return u"Import a subscription before starting Mihomo."_s;
        }
        QTcpServer port;
        if (!m_socketDir.isValid() || !port.listen(QHostAddress::LocalHost)) {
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
                QTcpSocket proxy;
                proxy.setProxy(QNetworkProxy::NoProxy);
                proxy.connectToHost(QHostAddress::LocalHost, m_port);
                inspectCoreOutput();
                if (version.ok && proxy.waitForConnected(100) && (!m_tunDescriptor.isValid() || m_tunListening)) {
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
        if (!m_proxy.release()) {
            return u"Could not restore the previous system proxy settings."_s;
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
                m_proxy.acquire(m_port, error);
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

    bool collectGroups()
    {
        const auto result = request("GET", u"/proxies"_s);
        if (!result.ok) {
            return false;
        }
        const auto proxies = result.object.value(u"proxies"_s).toObject();
        QJsonArray groups;
        QJsonArray nodes;
        const QSet<QString> builtins{u"DIRECT"_s, u"REJECT"_s, u"REJECT-DROP"_s, u"PASS"_s, u"PASS-RULE"_s, u"COMPATIBLE"_s};
        for (auto it = proxies.constBegin(); it != proxies.constEnd(); ++it) {
            const auto object = it.value().toObject();
            if (object.contains(u"all"_s)) {
                groups.append(QJsonObject{{u"name"_s, it.key()},
                                          {u"now"_s, object.value(u"now"_s)},
                                          {u"type"_s, object.value(u"type"_s)},
                                          {u"all"_s, object.value(u"all"_s)}});
            } else if (!builtins.contains(it.key())) {
                nodes.append(QJsonObject{{u"name"_s, it.key()}, {u"type"_s, object.value(u"type"_s)}});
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
                    if (!name.isEmpty()) {
                        nodes.append(QJsonObject{{u"name"_s, name}, {u"type"_s, proxy.value(u"type"_s)}, {u"provider"_s, it.key()}});
                    }
                }
            }
        } else {
            for (const auto &entry : std::as_const(m_nodes)) {
                if (entry.toObject().contains(u"provider"_s)) {
                    nodes.append(entry);
                }
            }
        }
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
    QTemporaryDir m_socketDir;
    QNetworkAccessManager m_api;
    QNetworkAccessManager m_download;
    QProcess m_core;
    QFileSystemWatcher m_watcher;
    QTimer m_ruleTimer;
    QTimer m_nodeTimer;
    QTimer m_subscriptionTimer;
    QDateTime m_autoRefreshAttempt;
    QString m_autoRefreshProfile;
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
    QString m_error;
    QString m_version;
    QString m_rulesStatus;
    QByteArray m_lastRules;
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
