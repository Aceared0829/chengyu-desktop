// SPDX-License-Identifier: GPL-2.0-or-later

#include "../../../common/settings/proxyconfig.h"
#include "mihomopage.h"

#include <KCModule>
#include <KLocalizedString>
#include <KPluginFactory>

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QStackedWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <array>
#include <optional>

using namespace Qt::StringLiterals;

namespace
{
enum ProxyMode { Direct, Manual, Script, Discover, Environment, Mihomo };
const auto modeKey = u"ProxyType"_s;
const auto scriptKey = u"Proxy Config Script"_s;
const auto reverseKey = u"ReversedException"_s;
const std::array<QString, 5> proxyKeys{u"httpProxy"_s, u"httpsProxy"_s, u"ftpProxy"_s, u"socksProxy"_s, u"NoProxyFor"_s};
const std::array<QString, 5> environmentKeys{
    u"ChengyuEnvHttp"_s, u"ChengyuEnvHttps"_s, u"ChengyuEnvFtp"_s, u"ChengyuEnvSocks"_s, u"ChengyuEnvExceptions"_s};
const QRegularExpression environmentVariable(u"^[a-zA-Z_][a-zA-Z_0-9]*$"_s);

bool saveManagedMode(bool enabled)
{
    KConfig config(u"chengyuproxyrc"_s, KConfig::NoGlobals);
    auto group = config.group(u"Proxy"_s);
    if (group.isEntryImmutable(u"Managed"_s)) {
        return false;
    }
    group.writeEntry(u"Managed"_s, enabled);
    return group.sync();
}

QString configuredEnvironmentVariable(const QVariantMap &values, std::size_t index)
{
    auto name = values.value(environmentKeys[index]).toString();
    if (!name.isEmpty() || values.value(modeKey).toInt() != Environment) {
        return name;
    }
    // Older versions stored variable names in the address fields.
    name = values.value(proxyKeys[index]).toString();
    return environmentVariable.match(name).hasMatch() ? name : QString();
}

QString displayUrl(const QString &stored)
{
    const auto result = Chengyu::proxyEndpointUrl(stored);
    const QUrl url(result);
    if (url.isValid() && !url.userInfo().isEmpty()) {
        return url.toString(QUrl::RemoveUserInfo | QUrl::FullyEncoded);
    }
    return result;
}

QString storedProxy(const QString &input, const QString &oldValue, bool socks)
{
    if (input == displayUrl(oldValue)) {
        return oldValue;
    }
    if (input.isEmpty()) {
        return {};
    }
    const QUrl url(input.contains(u"://") ? input : (socks ? u"socks://"_s : u"http://"_s) + input, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || (!url.path().isEmpty() && url.path() != u"/") || url.hasQuery() || url.hasFragment()) {
        return {};
    }
    auto base = url;
    base.setPort(-1);
    base.setPath(QString());
    return url.port() < 0 ? base.toString(QUrl::FullyEncoded)
                          : base.toString(QUrl::FullyEncoded) + u' ' + QString::number(url.port());
}
}

class ProxyModule : public KCModule
{
    Q_OBJECT
    Q_PROPERTY(bool chengyuCanApply READ canApply NOTIFY canApplyChanged)

public:
    ProxyModule(QObject *parent, const KPluginMetaData &data)
        : KCModule(parent, data)
    {
        setButtons(Apply | Default);
        auto *layout = new QVBoxLayout(widget());
        layout->setContentsMargins(13, 11, 13, 11);
        auto *form = new QFormLayout;
        layout->addLayout(form);
        m_mode = new QComboBox(widget());
        m_mode->setObjectName(u"proxyMode"_s);
        m_mode->addItem(i18nd("chengyu_proxy", "No proxy"), Direct);
        m_mode->addItem(i18nd("chengyu_proxy", "Use Mihomo"), Mihomo);
        m_mode->addItem(i18nd("chengyu_proxy", "Manual proxy"), Manual);
        form->addRow(i18nd("chengyu_proxy", "Configuration method:"), m_mode);
        m_manualMode = new QComboBox(widget());
        m_manualMode->addItem(i18nd("chengyu_proxy", "Proxy server addresses"), Manual);
        m_manualMode->addItem(i18nd("chengyu_proxy", "Proxy auto-configuration URL"), Script);
        m_manualMode->addItem(i18nd("chengyu_proxy", "Auto-detect proxy settings"), Discover);
        m_manualMode->addItem(i18nd("chengyu_proxy", "Use proxy environment variables"), Environment);
        form->addRow(i18nd("chengyu_proxy", "Manual configuration:"), m_manualMode);
        m_manualModeLabel = form->labelForField(m_manualMode);

        m_pages = new QStackedWidget(widget());
        m_pages->addWidget(new QWidget(m_pages));
        m_pages->addWidget(proxyFields(m_manual, false));

        auto *scriptPage = new QWidget(m_pages);
        auto *scriptForm = new QFormLayout(scriptPage);
        m_script = makeField(scriptPage, scriptKey);
        m_script->setPlaceholderText(u"https://example.org/proxy.pac"_s);
        scriptForm->addRow(i18nd("chengyu_proxy", "Proxy auto-configuration URL:"), m_script);
        m_pages->addWidget(scriptPage);
        m_pages->addWidget(new QWidget(m_pages));
        m_pages->addWidget(proxyFields(m_environment, true));
        m_mihomo = new MihomoPage(m_pages);
        m_pages->addWidget(m_mihomo);

        m_status = new QLabel(widget());
        m_status->setWordWrap(true);
        layout->addWidget(m_status);
        layout->addWidget(m_pages, 1);
        m_test = new QPushButton(i18nd("chengyu_proxy", "Test HTTPS Connection"), widget());
        layout->addWidget(m_test, 0, Qt::AlignLeft);

        connect(m_test, &QPushButton::clicked, this, &ProxyModule::testConnection);

        connect(m_mode, &QComboBox::currentIndexChanged, this, &ProxyModule::update);
        connect(m_manualMode, &QComboBox::currentIndexChanged, this, &ProxyModule::update);
        connect(m_mihomo, &MihomoPage::portStateChanged, this, &ProxyModule::updateSaveState);
    }

    void load() override
    {
        m_mihomo->resetPortDraft();
        m_saved = Chengyu::readProxyConfig();
        m_savedManaged = Chengyu::managedProxyMode();
        if (m_savedManaged) {
            const auto previous = MihomoPage::previousDesktopProxy();
            for (auto it = previous.cbegin(); it != previous.cend(); ++it) {
                m_saved.insert(it.key(), it.value());
            }
        }
        populate(m_saved, m_savedManaged);
    }

    void save() override
    {
        const auto settings = candidate();
        if (!m_valid) {
            return;
        }
        if (currentMode() == Mihomo) {
            if (m_savedManaged) {
                if (const auto error = m_mihomo->applyPorts(); !error.isEmpty()) {
                    m_status->setText(error);
                    m_status->show();
                    return;
                }
            }
            if (!m_savedManaged && !saveManagedMode(true)) {
                m_status->setText(i18nd("chengyu_proxy", "The proxy settings could not be saved."));
                m_status->show();
                return;
            }
            m_savedManaged = true;
            update();
            return;
        }
        bool wasRunning = false;
        if (m_savedManaged) {
            if (!saveManagedMode(false)) {
                m_status->setText(i18nd("chengyu_proxy", "The proxy settings could not be saved."));
                m_status->show();
                return;
            }
            if (auto error = m_mihomo->stopForModeChange(wasRunning); !error.isEmpty()) {
                if (!saveManagedMode(true)) {
                    error += u' ' + i18nd("chengyu_proxy", "The previous configuration method could not be restored.");
                }
                m_status->setText(error);
                m_status->show();
                return;
            }
        } else if (settings == m_saved) {
            return;
        }
        if (!Chengyu::writeProxyConfig(settings)) {
            auto error = i18nd("chengyu_proxy", "The proxy settings could not be saved.");
            if (m_savedManaged) {
                if (!saveManagedMode(true)) {
                    error += u' ' + i18nd("chengyu_proxy", "The previous configuration method could not be restored.");
                }
                if (wasRunning) {
                    const auto restartError = m_mihomo->restartAfterFailedModeChange();
                    if (!restartError.isEmpty()) {
                        error += u' ' + restartError;
                    }
                }
            }
            m_status->setText(error);
            m_status->show();
            return;
        }
        m_savedManaged = false;
        m_saved = settings;
        m_mihomo->resetPortDraft();
        update();
    }

    bool canApply() const
    {
        return m_valid && (currentMode() != Mihomo || !m_mihomo->hasPortChanges() || m_mihomo->canApplyPorts());
    }

    Q_SIGNAL void canApplyChanged();

    void defaults() override
    {
        m_mihomo->resetPortDraft();
        populate(Chengyu::proxyDefaults);
        update();
    }

private:
    QLineEdit *makeField(QWidget *parent, const QString &key)
    {
        auto *field = new QLineEdit(parent);
        field->setObjectName(key);
        connect(field, &QLineEdit::textChanged, this, [this] {
            update();
        });
        return field;
    }

    QWidget *proxyFields(std::array<QLineEdit *, 5> &fields, bool environment)
    {
        auto *page = new QWidget(m_pages);
        auto *form = new QFormLayout(page);
        const std::array<QString, 5> labels{i18nd("chengyu_proxy", "HTTP proxy:"), i18nd("chengyu_proxy", "HTTPS proxy:"),
                                            i18nd("chengyu_proxy", "FTP proxy:"), i18nd("chengyu_proxy", "SOCKS proxy:"),
                                            i18nd("chengyu_proxy", "Exceptions:")};
        const std::array<QString, 5> envNames{u"http_proxy"_s, u"https_proxy"_s, u"ftp_proxy"_s, u"all_proxy"_s, u"no_proxy"_s};
        for (std::size_t i = 0; i < fields.size(); ++i) {
            fields[i] = makeField(page, proxyKeys[i] + (environment ? u"Env"_s : QString()));
            if (environment) {
                fields[i]->setPlaceholderText(envNames[i]);
            } else if (i < 4) {
                fields[i]->setPlaceholderText(i == 3 ? u"socks5://127.0.0.1:1080"_s : u"http://127.0.0.1:7890"_s);
            }
            form->addRow(labels[i], fields[i]);
        }
        if (environment) {
            auto *detect = new QPushButton(i18nd("chengyu_proxy", "Auto Detect"), page);
            form->addRow(detect);
            connect(detect, &QPushButton::clicked, this, [this, envNames] {
                for (std::size_t i = 0; i < envNames.size(); ++i) {
                    const auto name = envNames[i].toLatin1();
                    const auto upper = name.toUpper();
                    if (qEnvironmentVariableIsSet(name.constData())) {
                        m_environment[i]->setText(envNames[i]);
                    } else if (qEnvironmentVariableIsSet(upper.constData())) {
                        m_environment[i]->setText(QString::fromLatin1(upper));
                    }
                }
                update();
            });
        } else {
            m_sameProxy = new QCheckBox(i18nd("chengyu_proxy", "Use the HTTP proxy for all protocols"), page);
            form->addRow(m_sameProxy);
            connect(m_sameProxy, &QCheckBox::toggled, this, [this](bool same) {
                for (std::size_t i = 1; i < 4; ++i) {
                    m_manual[i]->setDisabled(same);
                }
                update();
            });
            m_reverse = new QCheckBox(i18nd("chengyu_proxy", "Use proxy settings only for addresses in the exceptions list"), page);
            form->addRow(m_reverse);
            connect(m_reverse, &QCheckBox::toggled, this, [this] {
                update();
            });
        }
        return page;
    }

    int currentMode() const
    {
        const int method = m_mode->currentData().toInt();
        return method == Manual ? m_manualMode->currentData().toInt() : method;
    }

    void populate(const QVariantMap &values, bool managed = false)
    {
        m_loading = true;
        const int mode = values.value(modeKey).toInt();
        const int method = managed ? Mihomo : (mode >= Manual && mode <= Environment ? Manual : Direct);
        m_mode->setCurrentIndex(m_mode->findData(method));
        m_manualMode->setCurrentIndex(qMax(0, m_manualMode->findData(mode)));
        m_script->setText(values.value(scriptKey).toString());
        m_reverse->setChecked(values.value(reverseKey).toBool());
        m_sameProxy->setChecked(false);
        for (std::size_t i = 0; i < proxyKeys.size(); ++i) {
            const auto stored = values.value(proxyKeys[i]).toString();
            m_manual[i]->setText(mode == Environment ? QString() : (i < 4 ? displayUrl(stored) : stored));
            m_environment[i]->setText(configuredEnvironmentVariable(values, i));
        }
        m_loading = false;
        update();
    }

    QVariantMap candidate()
    {
        auto values = m_saved;
        m_valid = true;
        const int mode = currentMode();
        if (mode == Mihomo) {
            return values;
        }
        values.insert(modeKey, mode);
        if (mode == Manual || mode == Environment) {
            const auto &fields = mode == Manual ? m_manual : m_environment;
            bool hasProxy = false;
            for (std::size_t i = 0; i < fields.size(); ++i) {
                const auto key = proxyKeys[i];
                const bool address = i < 4;
                if (mode == Environment) {
                    const auto name = fields[i]->text().trimmed();
                    hasProxy = hasProxy || (address && !name.isEmpty());
                    if (m_saved.value(modeKey).toInt() == Environment && name == configuredEnvironmentVariable(m_saved, i)) {
                        continue;
                    }
                    m_valid = m_valid && (name.isEmpty() || environmentVariable.match(name).hasMatch());
                    const auto resolved = name.isEmpty() ? QString() : qEnvironmentVariable(name.toLatin1().constData()).trimmed();
                    const auto value = address ? storedProxy(resolved, {}, i == 3) : resolved;
                    m_valid = m_valid && (resolved.isEmpty() || !value.isEmpty());
                    values.insert(environmentKeys[i], name);
                    values.insert(key, value);
                    continue;
                }

                const bool useHttp = address && m_sameProxy->isChecked();
                const auto input = fields[useHttp ? 0 : i]->text().trimmed();
                const auto value = address ? storedProxy(input, m_saved.value(useHttp ? proxyKeys[0] : key).toString(), i == 3 && !useHttp) : input;
                m_valid = m_valid && (input.isEmpty() || !value.isEmpty());
                hasProxy = hasProxy || (address && !value.isEmpty());
                values.insert(key, value);
            }
            m_valid = m_valid && hasProxy;
            if (mode == Manual) {
                values.insert(reverseKey, m_reverse->isChecked());
            } else if (m_saved.value(modeKey).toInt() != Environment) {
                values.insert(reverseKey, false);
            }
        } else if (mode == Script) {
            const auto input = m_script->text().trimmed();
            const QUrl url = input.startsWith(u'/') ? QUrl::fromLocalFile(input) : QUrl(input, QUrl::StrictMode);
            m_valid = url.isValid() && (url.isLocalFile() || (!url.host().isEmpty() && (url.scheme() == u"http" || url.scheme() == u"https")));
            values.insert(scriptKey, input);
        }
        return values;
    }

    static std::optional<QNetworkProxy> testProxy(const QVariantMap &settings)
    {
        const int mode = settings.value(modeKey).toInt();
        if (mode == Direct) {
            return QNetworkProxy(QNetworkProxy::NoProxy);
        }
        if (mode != Manual && mode != Environment) {
            return std::nullopt;
        }

        const auto https = settings.value(proxyKeys[1]).toString();
        const auto socks = settings.value(proxyKeys[3]).toString();
        const bool useSocks = https.isEmpty() && !socks.isEmpty();
        const QUrl url(displayUrl(useSocks ? socks : https));
        if (url.host().isEmpty()) {
            return std::nullopt;
        }
        const auto scheme = url.scheme();
        if ((!useSocks && scheme != u"http") || (useSocks && scheme != u"socks" && scheme != u"socks5")) {
            return std::nullopt;
        }

        // The display form deliberately omits credentials. Decode them only for the test request.
        const auto stored = useSocks ? socks : https;
        const auto credentials = QUrl(stored.section(u' ', 0, 0));
        return QNetworkProxy(useSocks ? QNetworkProxy::Socks5Proxy : QNetworkProxy::HttpProxy,
                             url.host(),
                             url.port(useSocks ? 1080 : 80),
                             credentials.userName(),
                             credentials.password());
    }

    void testConnection()
    {
        const auto proxy = testProxy(candidate());
        if (!m_valid || !proxy) {
            return;
        }
        // Use a fresh manager so connection pools cannot reuse a connection from another draft.
        auto *network = new QNetworkAccessManager(this);
        network->setProxy(*proxy);
        QNetworkRequest request(QUrl(u"https://example.com/"_s));
        request.setTransferTimeout(8000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        auto *reply = network->head(request);
        m_testReply = reply;
        m_test->setEnabled(false);
        m_status->setText(i18nd("chengyu_proxy", "Testing the HTTPS connection…"));
        QTimer::singleShot(8000, reply, [reply] {
            if (!reply->isFinished()) {
                reply->abort();
            }
        });
        connect(reply, &QNetworkReply::finished, this, [this, network, reply] {
            if (m_testReply == reply) {
                m_testReply.clear();
                m_test->setEnabled(true);
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                m_status->setText(reply->error() == QNetworkReply::NoError && status >= 200 && status < 400
                                      ? i18nd("chengyu_proxy", "The HTTPS connection succeeded.")
                                      : i18nd("chengyu_proxy", "The HTTPS connection failed."));
            }
            network->deleteLater();
        });
    }

    void update()
    {
        if (m_loading) {
            return;
        }
        if (m_testReply) {
            auto *reply = m_testReply.data();
            m_testReply.clear();
            reply->abort();
        }
        const auto settings = candidate();
        const int mode = currentMode();
        const bool managed = mode == Mihomo;
        const bool changed = hasChanges(settings);
        const bool manual = m_mode->currentData().toInt() == Manual;
        m_pages->setCurrentIndex(mode);
        m_manualMode->setVisible(manual);
        m_manualModeLabel->setVisible(manual);
        m_mihomo->setSelected(managed, m_savedManaged);
        m_test->setVisible(!managed);
        updateSaveState();
        setRepresentsDefaults(mode == Direct);
        const bool testAvailable = m_valid && testProxy(settings).has_value();
        m_test->setEnabled(testAvailable);
        m_test->setToolTip(testAvailable
                               ? i18nd("chengyu_proxy", "Test a direct or proxy HTTPS request without applying the draft.")
                               : i18nd("chengyu_proxy", "This test needs a direct connection or a supported HTTPS or SOCKS proxy. PAC and auto-detect are used after applying."));

        if (!m_valid) {
            m_status->setText(i18nd("chengyu_proxy", "Enter a valid proxy server, script URL or environment variable before applying."));
        } else if (changed) {
            m_status->setText(i18nd("chengyu_proxy", "There are unapplied proxy changes."));
        } else if (managed) {
            m_status->clear();
        } else {
            m_status->setText(i18nd("chengyu_proxy", "These settings apply to applications that use KDE network settings."));
        }
        m_status->setVisible(!m_status->text().isEmpty());
    }

    void updateSaveState()
    {
        setNeedsSave(hasChanges(candidate()));
        Q_EMIT canApplyChanged();
    }

    bool hasChanges(const QVariantMap &settings) const
    {
        const bool managed = currentMode() == Mihomo;
        return managed != m_savedManaged || (managed ? m_mihomo->hasPortChanges() : settings != m_saved);
    }
    QComboBox *m_mode = nullptr;
    QComboBox *m_manualMode = nullptr;
    QWidget *m_manualModeLabel = nullptr;
    QStackedWidget *m_pages = nullptr;
    MihomoPage *m_mihomo = nullptr;
    QLineEdit *m_script = nullptr;
    QCheckBox *m_reverse = nullptr;
    QCheckBox *m_sameProxy = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_test = nullptr;
    QPointer<QNetworkReply> m_testReply;
    std::array<QLineEdit *, 5> m_manual{};
    std::array<QLineEdit *, 5> m_environment{};
    QVariantMap m_saved;
    bool m_loading = false;
    bool m_savedManaged = false;
    bool m_valid = false;
};

K_PLUGIN_CLASS_WITH_JSON(ProxyModule, "kcm_proxy.json")

#include "proxy.moc"
