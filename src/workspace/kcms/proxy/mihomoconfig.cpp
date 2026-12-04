// SPDX-License-Identifier: GPL-2.0-or-later

#include "mihomoconfig.h"
#include "tunsettings.h"

#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

#include <yaml.h>

#include <algorithm>
#include <set>
#include <utility>

using namespace Qt::StringLiterals;

namespace Chengyu::Mihomo
{
namespace
{
class Document
{
public:
    explicit Document(const QByteArray &input)
    {
        yaml_parser_initialize(&parser);
        yaml_parser_set_input_string(&parser, reinterpret_cast<const unsigned char *>(input.constData()), input.size());
        loaded = yaml_parser_load(&parser, &value);
        if (!loaded) {
            problem = QString::number(parser.problem_mark.line + 1);
        } else {
            yaml_document_t trailing;
            if (!yaml_parser_load(&parser, &trailing)) {
                problem = QString::number(parser.problem_mark.line + 1);
            } else {
                if (yaml_document_get_root_node(&trailing)) {
                    problem = QString::number(yaml_document_get_root_node(&trailing)->start_mark.line + 1);
                }
                yaml_document_delete(&trailing);
            }
        }
        yaml_parser_delete(&parser);
    }

    ~Document()
    {
        if (loaded) {
            yaml_document_delete(&value);
        }
    }

    yaml_document_t value;
    QString problem;
    bool loaded = false;

private:
    yaml_parser_t parser;
};

QByteArray scalar(const yaml_node_t *node)
{
    if (!node || node->type != YAML_SCALAR_NODE) {
        return {};
    }
    return QByteArray(reinterpret_cast<const char *>(node->data.scalar.value), node->data.scalar.length);
}

int field(yaml_document_t &doc, int mapping, const QByteArray &name)
{
    const auto *node = yaml_document_get_node(&doc, mapping);
    if (!node || node->type != YAML_MAPPING_NODE) {
        return 0;
    }
    for (auto pair = node->data.mapping.pairs.start; pair != node->data.mapping.pairs.top; ++pair) {
        if (scalar(yaml_document_get_node(&doc, pair->key)) == name) {
            return pair->value;
        }
    }
    return 0;
}

int addScalar(yaml_document_t &doc, const QByteArray &value, yaml_scalar_style_t style = YAML_PLAIN_SCALAR_STYLE)
{
    return yaml_document_add_scalar(&doc, nullptr, reinterpret_cast<const unsigned char *>(value.constData()), value.size(), style);
}

int cloneNode(yaml_document_t &target, yaml_document_t &source, int id)
{
    const auto *node = yaml_document_get_node(&source, id);
    if (!node) {
        return 0;
    }
    switch (node->type) {
    case YAML_SCALAR_NODE:
        return addScalar(target, scalar(node), node->data.scalar.style);
    case YAML_SEQUENCE_NODE: {
        const int copy = yaml_document_add_sequence(&target, nullptr, node->data.sequence.style);
        for (auto item = node->data.sequence.items.start; item != node->data.sequence.items.top; ++item) {
            const int child = cloneNode(target, source, *item);
            if (!child || !yaml_document_append_sequence_item(&target, copy, child)) {
                return 0;
            }
        }
        return copy;
    }
    case YAML_MAPPING_NODE: {
        const int copy = yaml_document_add_mapping(&target, nullptr, node->data.mapping.style);
        for (auto pair = node->data.mapping.pairs.start; pair != node->data.mapping.pairs.top; ++pair) {
            const int key = cloneNode(target, source, pair->key);
            const int value = cloneNode(target, source, pair->value);
            if (!key || !value || !yaml_document_append_mapping_pair(&target, copy, key, value)) {
                return 0;
            }
        }
        return copy;
    }
    default:
        // Aliases and custom YAML tags make configuration ownership and
        // diagnostics ambiguous. An explicit mapping is easier to audit.
        return 0;
    }
}

bool cloneableNode(yaml_document_t &source, int id, QSet<int> &visited, int depth = 0)
{
    const auto *node = yaml_document_get_node(&source, id);
    if (!node || depth > 64 || visited.contains(id)) {
        return false;
    }
    visited.insert(id);
    if (node->type == YAML_SCALAR_NODE) {
        return qstrcmp(reinterpret_cast<const char *>(node->tag), YAML_DEFAULT_SCALAR_TAG) == 0;
    }
    if (node->type == YAML_SEQUENCE_NODE) {
        return std::ranges::all_of(node->data.sequence.items.start, node->data.sequence.items.top, [&](auto item) {
            return cloneableNode(source, item, visited, depth + 1);
        });
    }
    if (node->type == YAML_MAPPING_NODE) {
        QSet<QByteArray> keys;
        return std::ranges::all_of(node->data.mapping.pairs.start, node->data.mapping.pairs.top, [&](auto pair) {
            const auto key = scalar(yaml_document_get_node(&source, pair.key));
            if (key.isEmpty() || key == "<<" || keys.contains(key)) {
                return false;
            }
            keys.insert(key);
            return cloneableNode(source, pair.key, visited, depth + 1) && cloneableNode(source, pair.value, visited, depth + 1);
        });
    }
    return false;
}

void drop(yaml_document_t &doc, int mapping, const QByteArray &name)
{
    auto *node = yaml_document_get_node(&doc, mapping);
    if (!node || node->type != YAML_MAPPING_NODE) {
        return;
    }
    auto &pairs = node->data.mapping.pairs;
    pairs.top = std::remove_if(pairs.start, pairs.top, [&](auto pair) {
        return scalar(yaml_document_get_node(&doc, pair.key)) == name;
    });
}

void put(yaml_document_t &doc, int mapping, const QByteArray &name, int value)
{
    drop(doc, mapping, name);
    const int key = addScalar(doc, name);
    yaml_document_append_mapping_pair(&doc, mapping, key, value);
}

bool uniqueRootKeys(yaml_document_t &doc, yaml_node_t *root)
{
    std::set<QByteArray> keys;
    for (auto pair = root->data.mapping.pairs.start; pair != root->data.mapping.pairs.top; ++pair) {
        const auto name = scalar(yaml_document_get_node(&doc, pair->key));
        if (name.isEmpty() || name == "<<" || !keys.insert(name).second) {
            return false;
        }
    }
    return true;
}

bool protectedOverrideKey(const QByteArray &key)
{
    static const QSet<QByteArray> protectedKeys{
        "port",
        "socks-port",
        "mixed-port",
        "redir-port",
        "tproxy-port",
        "listeners",
        "tun",
        "ebpf",
        "iptables",
        "routing-mark",
        "external-controller",
        "external-controller-tls",
        "external-controller-unix",
        "external-controller-pipe",
        "external-controller-cors",
        "external-controller-routing-mark",
        "external-doh-server",
        "external-ui",
        "external-ui-name",
        "external-ui-url",
        "secret",
        "authentication",
        "inbound-tfo",
        "bind-address",
        "allow-lan",
        "ipv6",
        "mode",
        "profile",
        "rules",
    };
    return protectedKeys.contains(key);
}

QSet<QByteArray> loopbackProxyNames(yaml_document_t &doc)
{
    QSet<QByteArray> names;
    const int proxies = field(doc, 1, "proxies");
    const auto *sequence = proxies ? yaml_document_get_node(&doc, proxies) : nullptr;
    if (!sequence || sequence->type != YAML_SEQUENCE_NODE) {
        return names;
    }
    for (auto item = sequence->data.sequence.items.start; item != sequence->data.sequence.items.top; ++item) {
        const auto name = scalar(yaml_document_get_node(&doc, field(doc, *item, "name")));
        const auto server = scalar(yaml_document_get_node(&doc, field(doc, *item, "server")));
        if (!name.isEmpty() && QHostAddress(QString::fromUtf8(server)).isLoopback()) {
            names.insert(name);
        }
    }
    return names;
}

void dropLoopbackGroupChoices(yaml_document_t &doc)
{
    const auto loopback = loopbackProxyNames(doc);
    if (loopback.isEmpty()) {
        return;
    }
    const int proxyGroups = field(doc, 1, "proxy-groups");
    const auto *groups = proxyGroups ? yaml_document_get_node(&doc, proxyGroups) : nullptr;
    if (!groups || groups->type != YAML_SEQUENCE_NODE) {
        return;
    }
    for (auto item = groups->data.sequence.items.start; item != groups->data.sequence.items.top; ++item) {
        const int choices = field(doc, *item, "proxies");
        auto *sequence = choices ? yaml_document_get_node(&doc, choices) : nullptr;
        if (!sequence || sequence->type != YAML_SEQUENCE_NODE) {
            continue;
        }
        auto &items = sequence->data.sequence.items;
        const auto remaining = std::count_if(items.start, items.top, [&](auto node) {
            return !loopback.contains(scalar(yaml_document_get_node(&doc, node)));
        });
        if (remaining == 0) {
            continue;
        }
        items.top = std::remove_if(items.start, items.top, [&](auto node) {
            return loopback.contains(scalar(yaml_document_get_node(&doc, node)));
        });
    }
}

bool addLocalRules(yaml_document_t &doc, yaml_document_t &local, QString &error)
{
    const int localRules = field(local, 1, "rules");
    auto *localRoot = yaml_document_get_root_node(&local);
    auto *input = yaml_document_get_node(&local, localRules);
    if (localRoot->data.mapping.pairs.top - localRoot->data.mapping.pairs.start != 1 || !input || input->type != YAML_SEQUENCE_NODE) {
        error = QStringLiteral("rules.yaml must contain a Mihomo rules list.");
        return false;
    }
    const int original = field(doc, 1, "rules");
    if (original && yaml_document_get_node(&doc, original)->type != YAML_SEQUENCE_NODE) {
        error = QStringLiteral("The subscription rules must be a list.");
        return false;
    }
    const int merged = yaml_document_add_sequence(&doc, nullptr, YAML_BLOCK_SEQUENCE_STYLE);
    for (auto item = input->data.sequence.items.start; item != input->data.sequence.items.top; ++item) {
        const auto *node = yaml_document_get_node(&local, *item);
        if (!node || node->type != YAML_SCALAR_NODE || node->data.scalar.length == 0) {
            error = QStringLiteral("rules.yaml line %1 must contain a rule.").arg(node ? node->start_mark.line + 1 : 1);
            return false;
        }
        const auto rule = scalar(yaml_document_get_node(&local, *item));
        yaml_document_append_sequence_item(&doc, merged, addScalar(doc, rule, node->data.scalar.style));
    }
    if (original) {
        const auto *subscription = yaml_document_get_node(&doc, original);
        for (auto item = subscription->data.sequence.items.start; item != subscription->data.sequence.items.top; ++item) {
            yaml_document_append_sequence_item(&doc, merged, *item);
        }
    } else {
        const int globals = field(doc, 1, "proxy-groups");
        const int group = yaml_document_add_mapping(&doc, nullptr, YAML_BLOCK_MAPPING_STYLE);
        put(doc, group, "name", addScalar(doc, "Chengyu"));
        put(doc, group, "type", addScalar(doc, "select"));
        put(doc, group, "include-all", addScalar(doc, "true"));
        const int groups = globals ? globals : yaml_document_add_sequence(&doc, nullptr, YAML_BLOCK_SEQUENCE_STYLE);
        if (!yaml_document_append_sequence_item(&doc, groups, group)) {
            error = QStringLiteral("The subscription proxy groups must be a list.");
            return false;
        }
        if (!globals) {
            put(doc, 1, "proxy-groups", groups);
        }
        yaml_document_append_sequence_item(&doc, merged, addScalar(doc, "MATCH,Chengyu"));
    }
    put(doc, 1, "rules", merged);
    return true;
}

QByteArray yamlQuoted(const QString &value)
{
    const auto json = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return json.mid(1, json.size() - 2);
}

bool parseInteger(const QByteArray &value, int &result)
{
    bool ok = false;
    result = value.toInt(&ok);
    return ok;
}

bool parseBoolean(const QByteArray &value, bool &result)
{
    if (value == "true" || value == "yes" || value == "on" || value == "1") {
        result = true;
        return true;
    }
    if (value == "false" || value == "no" || value == "off" || value == "0") {
        result = false;
        return true;
    }
    return false;
}
}

QString configDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/chengyu/proxy";
}

QString dataDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/chengyu/proxy";
}

QString rulesPath(const QString &profile)
{
    return configDirectory() + u"/profiles/" + profile + u"/rules.yaml";
}

QString runtimeSettingsPath()
{
    return configDirectory() + u"/proxy-settings.yaml";
}

QString runtimeOverridesPath()
{
    return configDirectory() + u"/proxy-overrides.yaml";
}

bool validSource(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && (url.scheme() == u"https" || url.scheme() == u"http") && url.userInfo().isEmpty();
}

bool seedDefaultGeoData(const QByteArray &subscription, const QString &profileDirectory)
{
    const auto installed = QStandardPaths::locate(QStandardPaths::GenericDataLocation, u"chengyu/proxy-geodata"_s, QStandardPaths::LocateDirectory);
    if (installed.isEmpty()) {
        return true;
    }
    Document source(subscription);
    if (!source.loaded || !source.problem.isEmpty()) {
        return false;
    }
    const int custom = field(source.value, 1, "geox-url");
    if (custom && (yaml_document_get_node(&source.value, custom)->type != YAML_MAPPING_NODE || field(source.value, custom, "<<"))) {
        return true;
    }
    const QDir profile(profileDirectory);
    const auto present = profile.entryList(QDir::Files | QDir::System);
    for (const auto &[key, name] : {std::pair{"mmdb", u"geoip.metadb"_s}, std::pair{"geoip", u"GeoIP.dat"_s},
                                   std::pair{"geosite", u"GeoSite.dat"_s}, std::pair{"asn", u"ASN.mmdb"_s}}) {
        if (field(source.value, custom, key) || present.contains(name, Qt::CaseInsensitive)
            || (name == u"geoip.metadb" && (present.contains(u"Country.mmdb"_s, Qt::CaseInsensitive)
                                           || present.contains(u"geoip.db"_s, Qt::CaseInsensitive)))) {
            continue;
        }
        QFile input(QDir(installed).filePath(name));
        if (!input.exists()) {
            continue;
        }
        QSaveFile output(profile.filePath(name));
        if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)
            || !output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
            return false;
        }
        while (!input.atEnd()) {
            const auto chunk = input.read(256 * 1024);
            if (chunk.isEmpty() || output.write(chunk) != chunk.size()) {
                return false;
            }
        }
        if (input.error() != QFileDevice::NoError || !output.commit()) {
            return false;
        }
    }
    return true;
}

QByteArray readConfig(const QString &path, QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return {};
    }
    const auto data = file.read(configLimit + 1);
    if (data.size() > configLimit || file.error() != QFile::NoError) {
        error = QStringLiteral("The configuration is unreadable or too large.");
        return {};
    }
    return data;
}

bool writePrivateFile(const QString &path, const QByteArray &data)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) && file.write(data) == data.size()
        && file.commit();
}

QByteArray renderRuntimeOptions(const RuntimeOptions &options)
{
    return "# Chengyu Mihomo runtime settings. External edits are watched and applied.\n"
           "# Keep the YAML keys stable. Rules remain in each profile's rules.yaml.\n"
           "mixed-port: "
        + QByteArray::number(options.proxyPort)
        + "\nhttp-port: " + QByteArray::number(options.httpPort)
        + "\nsocks-port: " + QByteArray::number(options.socksPort)
        + "\nbind-address: " + yamlQuoted(options.bindAddress)
        + "\nallow-lan: " + (options.allowLan ? "true" : "false")
        + "\nipv6: " + (options.ipv6 ? "true" : "false")
        + "\ntun-stack: " + yamlQuoted(options.tunStack)
        + "\nnode-test-url: " + yamlQuoted(options.nodeTestUrl)
        + "\nnode-test-timeout: " + QByteArray::number(options.nodeTestTimeout)
        + "\nsystem-proxy-bypass: " + yamlQuoted(options.systemProxyBypass) + "\n";
}

bool parseRuntimeOptions(const QByteArray &data, RuntimeOptions &parsed, QString &error)
{
    Document source(data);
    auto *root = source.loaded ? yaml_document_get_root_node(&source.value) : nullptr;
    if (!source.problem.isEmpty()) {
        error = QStringLiteral("proxy-settings.yaml has invalid YAML at line %1.").arg(source.problem);
        return false;
    }
    if (!root || root->type != YAML_MAPPING_NODE || !uniqueRootKeys(source.value, root)) {
        error = QStringLiteral("proxy-settings.yaml must contain one mapping with unique keys.");
        return false;
    }

    RuntimeOptions options;
    for (auto pair = root->data.mapping.pairs.start; pair != root->data.mapping.pairs.top; ++pair) {
        const auto key = scalar(yaml_document_get_node(&source.value, pair->key));
        const auto value = scalar(yaml_document_get_node(&source.value, pair->value));
        if (key == "mixed-port" || key == "http-port" || key == "socks-port") {
            int port = 0;
            if (!parseInteger(value, port) || (port != 0 && (port < 1024 || port > 65535))) {
                error = QStringLiteral("%1 must be 0 to disable it, or an integer between 1024 and 65535.")
                            .arg(QString::fromUtf8(key));
                return false;
            }
            if (key == "mixed-port") {
                if (port == 0) {
                    error = QStringLiteral("mixed-port cannot be disabled.");
                    return false;
                }
                options.proxyPort = static_cast<quint16>(port);
            } else if (key == "http-port") {
                options.httpPort = static_cast<quint16>(port);
            } else {
                options.socksPort = static_cast<quint16>(port);
            }
        } else if (key == "bind-address") {
            const QHostAddress address(QString::fromUtf8(value));
            if (address.isNull()) {
                error = QStringLiteral("bind-address must be an IPv4 or IPv6 address.");
                return false;
            }
            options.bindAddress = QString::fromUtf8(value);
        } else if (key == "allow-lan") {
            if (!parseBoolean(value, options.allowLan)) {
                error = QStringLiteral("allow-lan must be true or false.");
                return false;
            }
        } else if (key == "ipv6") {
            if (!parseBoolean(value, options.ipv6)) {
                error = QStringLiteral("ipv6 must be true or false.");
                return false;
            }
        } else if (key == "tun-stack") {
            const auto stack = QString::fromUtf8(value);
            if (stack != u"gvisor" && stack != u"system") {
                error = QStringLiteral("tun-stack must be gvisor or system.");
                return false;
            }
            options.tunStack = stack;
        } else if (key == "node-test-url") {
            const QUrl url(QString::fromUtf8(value), QUrl::StrictMode);
            if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()
                || (url.scheme() != u"http" && url.scheme() != u"https")) {
                error = QStringLiteral("node-test-url must be an HTTP or HTTPS URL.");
                return false;
            }
            options.nodeTestUrl = url.toString(QUrl::FullyEncoded);
        } else if (key == "node-test-timeout") {
            int timeout = 0;
            if (!parseInteger(value, timeout) || timeout < 1000 || timeout > 60000) {
                error = QStringLiteral("node-test-timeout must be an integer between 1000 and 60000 milliseconds.");
                return false;
            }
            options.nodeTestTimeout = timeout;
        } else if (key == "system-proxy-bypass") {
            const auto bypass = QString::fromUtf8(value).trimmed();
            if (bypass.size() > 4096 || bypass.contains(u'\n') || bypass.contains(u'\r') || bypass.contains(QChar::Null)) {
                error = QStringLiteral("system-proxy-bypass must be one comma-separated line under 4096 characters.");
                return false;
            }
            options.systemProxyBypass = bypass;
        } else {
            error = QStringLiteral("Unknown proxy-settings.yaml key: %1").arg(QString::fromUtf8(key));
            return false;
        }
    }
    QSet<quint16> enabledPorts{options.proxyPort};
    for (const auto port : {options.httpPort, options.socksPort}) {
        if (port > 0) {
            if (enabledPorts.contains(port)) {
                error = QStringLiteral("Enabled listener ports must be unique.");
                return false;
            }
            enabledPorts.insert(port);
        }
    }
    parsed = options;
    return true;
}

bool validateRuntimeOverrides(const QByteArray &data, QString &error)
{
    Document source(data);
    auto *root = source.loaded ? yaml_document_get_root_node(&source.value) : nullptr;
    if (!source.problem.isEmpty()) {
        error = QStringLiteral("proxy-overrides.yaml has invalid YAML at line %1.").arg(source.problem);
        return false;
    }
    if (!root || root->type != YAML_MAPPING_NODE || !uniqueRootKeys(source.value, root)) {
        error = QStringLiteral("proxy-overrides.yaml must contain one mapping with unique keys.");
        return false;
    }
    QSet<int> visited{1};
    for (auto pair = root->data.mapping.pairs.start; pair != root->data.mapping.pairs.top; ++pair) {
        const auto key = scalar(yaml_document_get_node(&source.value, pair->key));
        if (protectedOverrideKey(key)) {
            error = QStringLiteral("proxy-overrides.yaml key %1 is managed by Chengyu. Use proxy-settings.yaml, rules.yaml, or the TUN controls instead.")
                        .arg(QString::fromUtf8(key));
            return false;
        }
        if (!cloneableNode(source.value, pair->key, visited) || !cloneableNode(source.value, pair->value, visited)) {
            error = QStringLiteral("proxy-overrides.yaml key %1 must use explicit YAML with unique keys and at most 64 levels of nesting.").arg(QString::fromUtf8(key));
            return false;
        }
    }
    return true;
}

QByteArray combineConfig(const QByteArray &subscription,
                         const QByteArray &rules,
                         const QByteArray &overrides,
                         const QString &socket,
                         const QString &mode,
                         bool tun,
                         const QString &underlyingInterface,
                         const RuntimeOptions &runtime,
                         QString &error)
{
    Document source(subscription);
    Document local(rules);
    Document advanced(overrides);
    for (const auto &[document, name] :
         {std::pair{&source, QStringLiteral("Subscription")},
          std::pair{&local, QStringLiteral("rules.yaml")},
          std::pair{&advanced, QStringLiteral("proxy-overrides.yaml")}}) {
        auto *root = document->loaded ? yaml_document_get_root_node(&document->value) : nullptr;
        if (!document->problem.isEmpty()) {
            error = QStringLiteral("%1 has invalid YAML at line %2.").arg(name, document->problem);
            return {};
        }
        if (!root || root->type != YAML_MAPPING_NODE || !uniqueRootKeys(document->value, root)) {
            error = QStringLiteral("%1 must contain a single mapping with unique keys.").arg(name);
            return {};
        }
    }
    auto &doc = source.value;
    if (!field(doc, 1, "proxies") && !field(doc, 1, "proxy-providers")) {
        error = QStringLiteral("The subscription must contain proxies or proxy-providers.");
        return {};
    }
    dropLoopbackGroupChoices(doc);
    auto *advancedRoot = yaml_document_get_root_node(&advanced.value);
    for (auto pair = advancedRoot->data.mapping.pairs.start; pair != advancedRoot->data.mapping.pairs.top; ++pair) {
        const auto key = scalar(yaml_document_get_node(&advanced.value, pair->key));
        if (protectedOverrideKey(key)) {
            error = QStringLiteral("proxy-overrides.yaml key %1 is managed by Chengyu.").arg(QString::fromUtf8(key));
            return {};
        }
        const int existing = field(doc, 1, key);
        const auto *base = yaml_document_get_node(&doc, existing);
        const auto *overlay = yaml_document_get_node(&advanced.value, pair->value);
        if ((key == "dns" || key == "sniffer") && base && base->type == YAML_MAPPING_NODE && overlay->type == YAML_MAPPING_NODE) {
            for (auto item = overlay->data.mapping.pairs.start; item != overlay->data.mapping.pairs.top; ++item) {
                const auto name = scalar(yaml_document_get_node(&advanced.value, item->key));
                const int value = cloneNode(doc, advanced.value, item->value);
                if (!value) {
                    error = QStringLiteral("Could not merge proxy-overrides.yaml key %1.%2.").arg(QString::fromUtf8(key), QString::fromUtf8(name));
                    return {};
                }
                put(doc, existing, name, value);
            }
            continue;
        }
        drop(doc, 1, key);
        const int copiedKey = cloneNode(doc, advanced.value, pair->key);
        const int copiedValue = cloneNode(doc, advanced.value, pair->value);
        if (!copiedKey || !copiedValue || !yaml_document_append_mapping_pair(&doc, 1, copiedKey, copiedValue)) {
            error = QStringLiteral("Could not merge proxy-overrides.yaml key %1.").arg(QString::fromUtf8(key));
            return {};
        }
    }
    if (!addLocalRules(doc, local.value, error)) {
        return {};
    }
    for (const auto *key : {"port",
                            "socks-port",
                            "redir-port",
                            "tproxy-port",
                            "listeners",
                            "tun",
                            "ebpf",
                            "iptables",
                            "routing-mark",
                            "external-controller",
                            "external-controller-tls",
                            "external-controller-unix",
                            "external-controller-pipe",
                            "external-controller-cors",
                            "external-controller-routing-mark",
                            "external-doh-server",
                            "external-ui",
                            "external-ui-name",
                            "external-ui-url",
                            "secret",
                            "authentication",
                            "inbound-tfo",
                            "bind-address",
                            "allow-lan",
                            "profile",
                            "mode"}) {
        drop(doc, 1, key);
    }
    const auto dns = field(doc, 1, "dns");
    if (dns && yaml_document_get_node(&doc, dns)->type == YAML_MAPPING_NODE) {
        drop(doc, dns, "listen");
    }
    const int profile = yaml_document_add_mapping(&doc, nullptr, YAML_BLOCK_MAPPING_STYLE);
    put(doc, profile, "store-selected", addScalar(doc, "true"));
    put(doc, 1, "profile", profile);
    put(doc, 1, "mixed-port", addScalar(doc, QByteArray::number(runtime.proxyPort)));
    if (runtime.httpPort > 0) {
        put(doc, 1, "port", addScalar(doc, QByteArray::number(runtime.httpPort)));
    }
    if (runtime.socksPort > 0) {
        put(doc, 1, "socks-port", addScalar(doc, QByteArray::number(runtime.socksPort)));
    }
    auto bindAddress = runtime.bindAddress.toUtf8();
    if (QHostAddress(runtime.bindAddress).protocol() == QAbstractSocket::IPv6Protocol) {
        bindAddress = '[' + bindAddress + ']';
    }
    put(doc, 1, "bind-address", addScalar(doc, bindAddress, YAML_DOUBLE_QUOTED_SCALAR_STYLE));
    put(doc, 1, "allow-lan", addScalar(doc, runtime.allowLan ? "true" : "false"));
    put(doc, 1, "ipv6", addScalar(doc, runtime.ipv6 ? "true" : "false"));
    put(doc, 1, "mode", addScalar(doc, mode.toUtf8()));
    put(doc, 1, "external-controller-unix", addScalar(doc, socket.toUtf8(), YAML_DOUBLE_QUOTED_SCALAR_STYLE));
    if (!underlyingInterface.isEmpty() && !field(doc, 1, "interface-name")) {
        put(doc, 1, "interface-name", addScalar(doc, underlyingInterface.toUtf8(), YAML_DOUBLE_QUOTED_SCALAR_STYLE));
    }
    if (tun) {
        put(doc, 1, "log-level", addScalar(doc, "info"));
        const auto network = yaml_document_add_mapping(&doc, nullptr, YAML_BLOCK_MAPPING_STYLE);
        put(doc, network, "name", addScalar(doc, Chengyu::Tun::device));
        put(doc, network, "type", addScalar(doc, "tun"));
        put(doc, network, "stack", addScalar(doc, runtime.tunStack.toUtf8()));
        put(doc, network, "device", addScalar(doc, Chengyu::Tun::device));
        put(doc, network, "mtu", addScalar(doc, QByteArray::number(Chengyu::Tun::mtu)));
        put(doc, network, "file-descriptor", addScalar(doc, QByteArray::number(Chengyu::Tun::childDescriptor)));
        put(doc, network, "auto-route", addScalar(doc, "false"));
        put(doc, network, "auto-redirect", addScalar(doc, "false"));
        put(doc, network, "auto-detect-interface", addScalar(doc, "false"));
        put(doc, network, "dns-mode", addScalar(doc, "disabled"));
        put(doc, network, "dns-hijack", yaml_document_add_sequence(&doc, nullptr, YAML_FLOW_SEQUENCE_STYLE));
        for (const auto &[key, address] : {std::pair{"inet4-address", Chengyu::Tun::ipv4}, std::pair{"inet6-address", Chengyu::Tun::ipv6}}) {
            const auto addresses = yaml_document_add_sequence(&doc, nullptr, YAML_FLOW_SEQUENCE_STYLE);
            yaml_document_append_sequence_item(&doc, addresses, addScalar(doc, address));
            put(doc, network, key, addresses);
        }
        const auto listeners = yaml_document_add_sequence(&doc, nullptr, YAML_BLOCK_SEQUENCE_STYLE);
        yaml_document_append_sequence_item(&doc, listeners, network);
        put(doc, 1, "listeners", listeners);
    }

    QByteArray result;
    yaml_emitter_t emitter;
    yaml_emitter_initialize(&emitter);
    yaml_emitter_set_unicode(&emitter, 1);
    yaml_emitter_set_output(
        &emitter,
        [](void *output, unsigned char *buffer, size_t length) {
            static_cast<QByteArray *>(output)->append(reinterpret_cast<const char *>(buffer), length);
            return 1;
        },
        &result);
    const bool emitted = yaml_emitter_dump(&emitter, &doc);
    source.loaded = false; // The emitter owns the document, including on failure.
    yaml_emitter_delete(&emitter);
    if (!emitted) {
        error = QStringLiteral("Could not build the Mihomo configuration.");
        return {};
    }
    return result;
}
}
