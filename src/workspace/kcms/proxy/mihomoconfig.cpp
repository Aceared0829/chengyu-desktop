// SPDX-License-Identifier: GPL-2.0-or-later

#include "mihomoconfig.h"
#include "tunsettings.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>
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

QByteArray scalar(yaml_node_t *node)
{
    if (!node || node->type != YAML_SCALAR_NODE) {
        return {};
    }
    return QByteArray(reinterpret_cast<char *>(node->data.scalar.value), node->data.scalar.length);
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

bool validSource(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && (url.scheme() == u"https" || url.scheme() == u"http") && url.userInfo().isEmpty();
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

QByteArray combineConfig(const QByteArray &subscription,
                         const QByteArray &rules,
                         const QString &socket,
                         quint16 port,
                         const QString &mode,
                         bool tun,
                         const QString &underlyingInterface,
                         QString &error)
{
    Document source(subscription);
    Document local(rules);
    for (const auto &[document, name] : {std::pair{&source, QStringLiteral("Subscription")}, std::pair{&local, QStringLiteral("rules.yaml")}}) {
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
    put(doc, 1, "mixed-port", addScalar(doc, QByteArray::number(port)));
    put(doc, 1, "bind-address", addScalar(doc, "127.0.0.1"));
    put(doc, 1, "allow-lan", addScalar(doc, "false"));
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
        put(doc, network, "stack", addScalar(doc, "gvisor"));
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
