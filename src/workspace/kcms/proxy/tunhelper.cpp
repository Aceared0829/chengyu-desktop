// SPDX-License-Identifier: GPL-2.0-or-later

#include "tunsettings.h"

#include <PolkitQt1/Authority>
#include <PolkitQt1/Subject>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QTextStream>
#include <QTimer>

#include <algorithm>
#include <csignal>
#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <unistd.h>

using namespace Qt::StringLiterals;
using namespace Chengyu::Tun;

namespace
{
const auto ip = u"/usr/bin/ip"_s;
const auto nft = u"/usr/bin/nft"_s;
const auto deviceName = QString::fromLatin1(device);
const auto tableNumber = u"14518"_s;
const auto rulePriority = u"11518"_s;
const auto mark = u"0x20000000"_s;
const auto markMask = u"0x20000000/0x20000000"_s;
const auto tableName = u"chengyu_proxy_tun"_s;
const auto journal = u"/run/chengyu-tun/lease"_s;
const auto action = u"org.chengyu.proxy.tun.enable"_s;
volatile std::sig_atomic_t quitting = 0;

struct Output {
    bool ok;
    QByteArray data;
};

Output run(const QString &program, const QStringList &arguments, const QByteArray &input = {})
{
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(program, arguments);
    if (process.waitForStarted(1500)) {
        if (!input.isEmpty()) {
            process.write(input);
        }
        process.closeWriteChannel();
        if (process.waitForFinished(2500)) {
            return {process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0, process.readAllStandardOutput()};
        }
    }
    process.kill();
    process.waitForFinished(500);
    return {false, {}};
}

QStringList routeRule(const QString &family, const QString &operation)
{
    return {family, u"rule"_s, operation, u"priority"_s, rulePriority, u"fwmark"_s, markMask, u"lookup"_s, tableNumber};
}

QStringList defaultRoute(const QString &family, const QString &operation)
{
    return {family, u"route"_s, operation, u"default"_s, u"dev"_s, deviceName, u"table"_s, tableNumber};
}

bool ownsFirewallName(const QByteArray &tables)
{
    const QByteArray ipv4Table = "table ip " + tableName.toLatin1() + '\n';
    const QByteArray ipv6Table = "table ip6 " + tableName.toLatin1() + '\n';
    return tables.contains(ipv4Table) || tables.contains(ipv6Table);
}

// These resources belong to us only after preflight recorded a lease. Always
// remove the packet marks first so a partially stopped tunnel cannot attract traffic.
bool removeRoutes()
{
    run(nft, {u"delete"_s, u"table"_s, u"ip"_s, tableName});
    run(nft, {u"delete"_s, u"table"_s, u"ip6"_s, tableName});
    for (const auto &family : {u"-4"_s, u"-6"_s}) {
        run(ip, routeRule(family, u"del"_s));
        run(ip, defaultRoute(family, u"del"_s));
    }
    for (const auto &family : {u"-4"_s, u"-6"_s}) {
        const auto rules = run(ip, {u"-j"_s, family, u"rule"_s, u"show"_s});
        const auto routes = run(ip, {u"-j"_s, family, u"route"_s, u"show"_s, u"table"_s, u"all"_s});
        if (!rules.ok || !routes.ok) {
            return false;
        }
        for (const auto &entry : QJsonDocument::fromJson(rules.data).array()) {
            const auto rule = entry.toObject();
            if (rule.value(u"priority"_s).toVariant().toString() == rulePriority && rule.value(u"table"_s).toVariant().toString() == tableNumber) {
                return false;
            }
        }
        for (const auto &entry : QJsonDocument::fromJson(routes.data).array()) {
            const auto route = entry.toObject();
            if (route.value(u"dev"_s).toString() == deviceName && route.value(u"table"_s).toVariant().toString() == tableNumber) {
                return false;
            }
        }
    }
    const auto tables = run(nft, {u"list"_s, u"tables"_s});
    return tables.ok && !ownsFirewallName(tables.data);
}

bool cleanup()
{
    if (!QFile::exists(journal)) {
        return true;
    }
    return removeRoutes() && QFile::remove(journal);
}

QString routingConflicts(bool allowOwnedInterface = false)
{
    const auto links = run(ip, {u"-j"_s, u"-d"_s, u"link"_s, u"show"_s});
    if (!links.ok) {
        return u"Could not inspect network interfaces. Check iproute2."_s;
    }
    QStringList tunnels;
    for (const auto &entry : QJsonDocument::fromJson(links.data).array()) {
        const auto link = entry.toObject();
        const auto name = link.value(u"ifname"_s).toString();
        const auto kind = link.value(u"linkinfo"_s).toObject().value(u"info_kind"_s).toString();
        if (name == deviceName) {
            if (allowOwnedInterface) {
                continue;
            }
            return u"The Chengyu TUN interface name is already in use."_s;
        }
        if ((kind == u"tun" || kind == u"wireguard") && link.value(u"flags"_s).toArray().contains(u"UP"_s)) {
            tunnels.append(name);
        }
    }
    for (const auto &family : {u"-4"_s, u"-6"_s}) {
        const auto routes = run(ip, {u"-j"_s, family, u"route"_s, u"show"_s, u"table"_s, u"all"_s});
        const auto rules = run(ip, {u"-j"_s, family, u"rule"_s, u"show"_s});
        if (!routes.ok || !rules.ok) {
            return u"Could not inspect the current routing policy."_s;
        }
        for (const auto &entry : QJsonDocument::fromJson(routes.data).array()) {
            const auto route = entry.toObject();
            const auto target = route.value(u"dst"_s).toString();
            const auto name = route.value(u"dev"_s).toString();
            if (route.value(u"table"_s).toVariant().toString() == tableNumber) {
                return u"The Chengyu TUN route table is already in use."_s;
            }
            if (tunnels.contains(name) && (target == u"default" || target.endsWith(u"/1"))) {
                return u"Another tunnel (%1) is already managing a default route. Disable it before enabling Chengyu TUN."_s.arg(name);
            }
        }
        for (const auto &entry : QJsonDocument::fromJson(rules.data).array()) {
            const auto rule = entry.toObject();
            const auto value = rule.value(u"fwmark"_s).toVariant().toString().toUInt(nullptr, 0);
            if (rule.value(u"priority"_s).toVariant().toString() == rulePriority || rule.value(u"table"_s).toVariant().toString() == tableNumber
                || (value & 0x20000000u)) {
                return u"The Chengyu TUN routing priority or mark is already in use."_s;
            }
        }
    }
    return {};
}

QString preflight()
{
    if (QFile::exists(journal)) {
        return u"A previous Chengyu TUN lease has not been released."_s;
    }
    if (const auto error = routingConflicts(); !error.isEmpty()) {
        return error;
    }
    const auto tables = run(nft, {u"list"_s, u"tables"_s});
    if (!tables.ok) {
        return u"Could not inspect nftables. Check that nftables is installed."_s;
    }
    return ownsFirewallName(tables.data) ? u"The Chengyu TUN firewall table is already in use."_s : QString();
}

QByteArray marks(uint uid, const QString &cgroup)
{
    const auto path = cgroup.mid(1);
    const auto level = path.count(u'/') + 1;
    QByteArray transaction;
    for (const auto &family : {u"ip"_s, u"ip6"_s}) {
        const auto exclusions = family == u"ip"
            ? u"0.0.0.0/8, 10.0.0.0/8, 127.0.0.0/8, 169.254.0.0/16, 172.16.0.0/12, 192.168.0.0/16, 224.0.0.0/4, 240.0.0.0/4"_s
            : u"::/128, ::1/128, fc00::/7, fe80::/10, ff00::/8"_s;
        transaction +=
            u"table %1 %2 {\n chain output {\n"
            u"  type route hook output priority mangle; policy accept;\n"
            u"  meta skuid != %3 return\n"
            u"  socket cgroupv2 level %4 \"%5\" return\n"
            u"  oifname \"lo\" return\n"
            u"  %1 daddr { %6 } return\n"
            u"  meta mark 0 meta mark set %7\n"
            u" }\n}\n"_s.arg(family, tableName, QString::number(uid), QString::number(level), path, exclusions, mark)
                .toUtf8();
    }
    return transaction;
}

QString callerCgroup(uint uid, uint pid)
{
    if (uid == 0 || pid == 0) {
        return {};
    }
    QFile file(u"/proc/%1/cgroup"_s.arg(pid));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    static const QRegularExpression allowed(u"^/user\\.slice/user-([0-9]+)\\.slice/user@\\1\\.service/(?:[a-zA-Z0-9_.@-]+/)*chengyu-proxy\\.service$"_s);
    for (const auto &entry : file.readAll().split('\n')) {
        if (entry.startsWith("0::")) {
            const auto group = QString::fromLatin1(entry.sliced(3));
            const auto match = allowed.match(group);
            if (match.hasMatch() && match.captured(1).toUInt() == uid) {
                return group;
            }
        }
    }
    return {};
}
}

class TunHelper : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.chengyu.ProxyTun")

public:
    TunHelper()
    {
        m_watcher.setConnection(QDBusConnection::systemBus());
        m_watcher.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
        connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
            closeLease();
        });
        m_openDeadline.setSingleShot(true);
        // A new or fallback configuration can spend up to two 45-second
        // validation passes before Mihomo is ready to accept the descriptor.
        m_openDeadline.setInterval(120000);
        connect(&m_openDeadline, &QTimer::timeout, this, [this] {
            closeLease();
        });
    }

    ~TunHelper() override
    {
        closeLease();
    }

public Q_SLOTS:
    QDBusUnixFileDescriptor Open()
    {
        if (!calledFromDBus()) {
            return {};
        }
        const auto sender = message().service();
        if (m_opening || !m_owner.isEmpty()) {
            return deny(u"Another TUN lease is already open."_s);
        }
        const QScopedValueRollback opening(m_opening, true);
        auto *bus = connection().interface();
        const auto uid = bus->serviceUid(sender).value();
        const auto pid = bus->servicePid(sender).value();
        const auto group = callerCgroup(uid, pid);
        if (group.isEmpty()) {
            return deny(u"Enable TUN from the Chengyu desktop proxy user service."_s);
        }
        if (const auto conflict = preflight(); !conflict.isEmpty()) {
            return deny(conflict);
        }
        const auto result = PolkitQt1::Authority::instance()->checkAuthorizationSync(action,
                                                                                     PolkitQt1::SystemBusNameSubject(sender),
                                                                                     PolkitQt1::Authority::None);
        if (result != PolkitQt1::Authority::Result::Yes || !bus->isServiceRegistered(sender).value()) {
            return deny(u"Authorization to enable TUN was denied or cancelled."_s);
        }
        if (const auto conflict = preflight(); !conflict.isEmpty()) {
            return deny(conflict);
        }
        QFile lease(journal);
        if (!lease.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            return deny(u"Could not record the TUN route ownership."_s);
        }
        if (lease.write("owned\n") != 6 || !lease.flush()) {
            lease.remove();
            return deny(u"Could not record the TUN route ownership."_s);
        }
        m_owner = sender;
        m_uid = uid;
        m_cgroup = group;
        m_watcher.addWatchedService(sender);
        const int fd = open("/dev/net/tun", O_RDWR | O_CLOEXEC);
        if (fd < 0) {
            return fail(u"Could not open /dev/net/tun."_s);
        }
        m_tun.giveFileDescriptor(fd);
        ifreq request{};
        qstrncpy(request.ifr_name, device, IFNAMSIZ);
        request.ifr_flags = static_cast<short>(IFF_TUN | IFF_NO_PI | IFF_TUN_EXCL);
        if (ioctl(fd, TUNSETIFF, &request) < 0 || !run(ip, {u"address"_s, u"add"_s, QString::fromLatin1(ipv4), u"dev"_s, deviceName}).ok
            || !run(ip, {u"-6"_s, u"address"_s, u"add"_s, QString::fromLatin1(ipv6), u"dev"_s, deviceName, u"nodad"_s}).ok
            || !run(ip, {u"link"_s, u"set"_s, u"dev"_s, deviceName, u"mtu"_s, QString::number(mtu), u"up"_s}).ok) {
            return fail(u"Could not configure the Chengyu TUN interface."_s);
        }
        m_openDeadline.start();
        return m_tun;
    }

    QString Enable()
    {
        if (!ownsLease()) {
            return u"The caller does not own the TUN lease."_s;
        }
        if (m_active) {
            return {};
        }
        if (const auto conflict = routingConflicts(true); !conflict.isEmpty()) {
            return conflict;
        }
        for (const auto &family : {u"-4"_s, u"-6"_s}) {
            if (!run(ip, defaultRoute(family, u"add"_s)).ok || !run(ip, routeRule(family, u"add"_s)).ok) {
                removeRoutes();
                return u"Could not install the TUN policy routes."_s;
            }
        }
        if (!run(nft, {u"-f"_s, u"-"_s}, marks(m_uid, m_cgroup)).ok) {
            removeRoutes();
            return u"Could not install TUN routing rules. The kernel must support nftables socket cgroup matching."_s;
        }
        m_active = true;
        m_openDeadline.stop();
        return {};
    }

    QString Close()
    {
        if (!ownsLease()) {
            return u"The caller does not own the TUN lease."_s;
        }
        return closeLease() ? QString() : u"Could not verify that all Chengyu TUN routes were removed."_s;
    }

    QString Pause()
    {
        if (!ownsLease()) {
            return u"The caller does not own the TUN lease."_s;
        }
        if (m_active) {
            if (!removeRoutes()) {
                return u"Could not suspend the Chengyu TUN routes."_s;
            }
            m_active = false;
            m_openDeadline.start();
        }
        return {};
    }

private:
    bool ownsLease() const
    {
        return !m_owner.isEmpty() && calledFromDBus() && message().service() == m_owner;
    }

    QDBusUnixFileDescriptor deny(const QString &error)
    {
        sendErrorReply(QDBusError::Failed, error);
        return {};
    }

    QDBusUnixFileDescriptor fail(const QString &error)
    {
        closeLease();
        return deny(error);
    }

    bool closeLease()
    {
        if (m_owner.isEmpty()) {
            return true;
        }
        const bool released = cleanup();
        m_openDeadline.stop();
        m_tun = {};
        m_active = false;
        m_watcher.removeWatchedService(m_owner);
        m_owner.clear();
        return released;
    }

    QDBusServiceWatcher m_watcher;
    QTimer m_openDeadline;
    QDBusUnixFileDescriptor m_tun;
    QString m_owner;
    QString m_cgroup;
    uint m_uid = 0;
    bool m_active = false;
    bool m_opening = false;
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().size() == 2 && app.arguments().at(1) == u"--check") {
        const auto conflict = routingConflicts();
        QTextStream(stdout) << (conflict.isEmpty() ? u"No conflicting route or interface found."_s : conflict) << '\n';
        return conflict.isEmpty() ? 0 : 2;
    }
    if (getuid() != 0) {
        return 1;
    }
    if (app.arguments().size() == 2 && app.arguments().at(1) == u"--cleanup") {
        return cleanup() ? 0 : 1;
    }
    auto bus = QDBusConnection::systemBus();
    if (!bus.registerService(QString::fromLatin1(service)) || !cleanup()) {
        return 1;
    }
    TunHelper helper;
    if (!bus.registerObject(QString::fromLatin1(path), &helper, QDBusConnection::ExportAllSlots)) {
        return 1;
    }
    std::signal(SIGTERM, [](int) {
        quitting = 1;
    });
    QTimer shutdown;
    QObject::connect(&shutdown, &QTimer::timeout, &app, [&app] {
        if (quitting) {
            app.quit();
        }
    });
    shutdown.start(150);
    return app.exec();
}

#include "tunhelper.moc"
