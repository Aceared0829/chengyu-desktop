// SPDX-License-Identifier: GPL-2.0-or-later

#include "mihomopage.h"
#include "../../../common/glass/widgetframe.h"
#include "mihomoconfig.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QSet>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyleOptionTab>
#include <QTabBar>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace Chengyu::Mihomo;

class MihomoTrafficChart : public QWidget
{
public:
    explicit MihomoTrafficChart(QWidget *parent)
        : QWidget(parent)
    {
        setMinimumHeight(68);
        setAccessibleName(i18nd("chengyu_proxy", "Recent upload and download rates"));
    }

    void sample(const QJsonObject &metrics)
    {
        if (metrics.isEmpty()) {
            m_rates.clear();
        } else if (metrics.contains(u"upRate"_s) && metrics.contains(u"downRate"_s)) {
            m_rates.append({metrics.value(u"upRate"_s).toDouble(), metrics.value(u"downRate"_s).toDouble()});
            if (m_rates.size() > 40) {
                m_rates.removeFirst();
            }
        }
        setVisible(m_rates.size() >= 2);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (m_rates.size() < 2) {
            return;
        }
        double peak = 1024;
        for (const auto &[upload, download] : m_rates) {
            peak = std::max({peak, upload, download});
        }
        const auto scale = i18nd("chengyu_proxy", "%1/s", QLocale().formattedDataSize(qint64(peak)));
        const int labelWidth = fontMetrics().horizontalAdvance(scale) + 10;
        const auto plot = QRectF(rect()).adjusted(2, fontMetrics().height() / 2.0, -labelWidth, -fontMetrics().height() / 2.0);
        if (plot.isEmpty()) {
            return;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto grid = palette().color(QPalette::Text);
        grid.setAlphaF(0.20);
        painter.setPen(QPen(grid, 1, Qt::DotLine));
        for (const qreal y : {plot.top(), plot.center().y(), plot.bottom()}) {
            painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }
        painter.setPen(palette().color(QPalette::Text));
        const auto label = QRectF(plot.right() + 8, 0, labelWidth - 8, fontMetrics().height());
        painter.drawText(label, Qt::AlignVCenter | Qt::AlignRight, scale);
        painter.drawText(label.translated(0, plot.height()), Qt::AlignVCenter | Qt::AlignRight, QLocale().toString(0));
        for (bool upload : {false, true}) {
            QPainterPath line;
            for (qsizetype index = 0; index < m_rates.size(); ++index) {
                const auto &[up, down] = m_rates.at(index);
                const auto x = plot.left() + plot.width() * double(index) / double(m_rates.size() - 1);
                const auto y = plot.bottom() - plot.height() * (upload ? up : down) / peak;
                if (index == 0) {
                    line.moveTo(x, y);
                } else {
                    line.lineTo(x, y);
                }
            }
            const auto ink = palette().color(upload ? QPalette::Text : QPalette::Highlight);
            if (!upload) {
                auto area = line;
                area.lineTo(plot.bottomRight());
                area.lineTo(plot.bottomLeft());
                area.closeSubpath();
                QLinearGradient fill(plot.topLeft(), plot.bottomLeft());
                auto tint = ink;
                tint.setAlphaF(0.32);
                fill.setColorAt(0, tint);
                tint.setAlphaF(0.03);
                fill.setColorAt(1, tint);
                painter.fillPath(area, fill);
            }
            painter.setPen(QPen(ink, 1.8, upload ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(line);
        }
    }

private:
    QList<std::pair<double, double>> m_rates;
};

namespace
{
class ProxyTabs : public QTabBar
{
public:
    explicit ProxyTabs(QWidget *parent)
        : QTabBar(parent)
    {
        setExpanding(false);
        setDrawBase(false);
        setUsesScrollButtons(true);
        setElideMode(Qt::ElideRight);
        setMouseTracking(true);
    }

protected:
    QSize tabSizeHint(int index) const override
    {
        return {fontMetrics().horizontalAdvance(tabText(index)) + 32, qMax(34, fontMetrics().height() + 15)};
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        for (int index = 0; index < count(); ++index) {
            QStyleOptionTab option;
            initStyleOption(&option, index);
            const bool selected = option.state.testFlag(QStyle::State_Selected);
            const bool hover = underMouse() && tabRect(index).contains(mapFromGlobal(QCursor::pos()));
            option.rect = option.rect.adjusted(2, 2, -2, -2);
            if (selected || hover) {
                if (Chengyu::glassEnabled()) {
                    option.state.setFlag(QStyle::State_On, selected);
                    option.state.setFlag(QStyle::State_MouseOver, hover);
                    Chengyu::drawGlassControl(painter, option, Chengyu::glassWidgetTint(), Chengyu::GlassControlSurface::Button, 9);
                } else {
                    QColor background = option.palette.color(selected ? QPalette::Highlight : QPalette::Button);
                    background.setAlphaF(selected ? 0.18 : 0.6);
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(background);
                    painter.drawRoundedRect(option.rect, 9, 9);
                }
            }
            if (selected && hasFocus()) {
                painter.setPen(QPen(option.palette.color(QPalette::Highlight), 1));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(option.rect.adjusted(1, 1, -1, -1), 8, 8);
            }
            auto font = this->font();
            font.setWeight(selected ? QFont::DemiBold : QFont::Normal);
            painter.setFont(font);
            painter.setPen(option.palette.color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::WindowText));
            const auto label = painter.fontMetrics().elidedText(option.text, Qt::ElideRight, qMax(0, option.rect.width() - 14));
            painter.drawText(option.rect, Qt::AlignCenter, label);
        }
    }
};

class ProxySection : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        QStyleOption option;
        option.initFrom(this);
        option.rect = rect().adjusted(0, 0, -1, -1);
        if (Chengyu::glassEnabled()) {
            Chengyu::drawGlassControl(painter, option, Chengyu::glassWidgetTint(), Chengyu::GlassControlSurface::Section, 12);
        } else {
            const auto surface = palette().color(QPalette::Base);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(Chengyu::surfaceEdge(surface, true), 0));
            painter.setBrush(surface);
            painter.drawRoundedRect(option.rect, 12, 12);
        }
    }
};

class ProxyDivider : public QWidget
{
public:
    explicit ProxyDivider(QWidget *parent)
        : QWidget(parent)
    {
        setFixedHeight(1);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        auto edge = palette().color(QPalette::WindowText);
        edge.setAlphaF(0.15);
        painter.fillRect(rect(), edge);
    }
};

class ProxySwitch : public QCheckBox
{
public:
    using QCheckBox::QCheckBox;

    QSize sizeHint() const override
    {
        return {48, 29};
    }

    QSize minimumSizeHint() const override
    {
        return sizeHint();
    }

protected:
    bool hitButton(const QPoint &position) const override
    {
        return rect().contains(position);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setOpacity(isEnabled() ? 1.0 : 0.45);
        const QRectF track(width() / 2.0 - 18, height() / 2.0 - 10, 36, 20);
        const auto tint = isChecked() ? palette().color(QPalette::Highlight) : palette().color(QPalette::Button);
        painter.setBrush(tint);
        painter.setPen(QPen(hasFocus() ? palette().color(QPalette::Highlight) : Chengyu::surfaceEdge(tint, true), 0));
        painter.drawRoundedRect(track, 10, 10);
        const bool right = isChecked() != (layoutDirection() == Qt::RightToLeft);
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().color(isChecked() ? QPalette::HighlightedText : QPalette::Base));
        painter.drawEllipse(QPointF(right ? track.right() - 10 : track.left() + 10, track.center().y()), 7, 7);
    }
};

template<typename View>
class ProxyReadingView : public View
{
public:
    using View::View;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        {
            QPainter painter(this->viewport());
            auto background = this->palette().color(QPalette::Base);
            background.setAlpha(255);
            painter.fillRect(event->rect(), background);
        }
        View::paintEvent(event);
    }
};

QDBusMessage message(const char *method, const QVariantList &arguments = {})
{
    auto call = QDBusMessage::createMethodCall(QString::fromLatin1(serviceName),
                                               QString::fromLatin1(objectPath),
                                               QString::fromLatin1(interfaceName),
                                               QString::fromLatin1(method));
    call.setArguments(arguments);
    return call;
}

QLabel *textLabel(QWidget *parent)
{
    auto *label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    return label;
}

QLabel *heading(const QString &text, QWidget *parent, int sizeIncrease = 0)
{
    auto *label = textLabel(parent);
    auto font = label->font();
    font.setWeight(QFont::DemiBold);
    if (sizeIncrease > 0 && font.pointSize() > 0) {
        font.setPointSize(font.pointSize() + sizeIncrease);
    }
    label->setFont(font);
    label->setText(text);
    return label;
}

QVBoxLayout *sectionLayout(QWidget *section)
{
    auto *layout = new QVBoxLayout(section);
    layout->setContentsMargins(14, 10, 14, 10);
    layout->setSpacing(5);
    return layout;
}

QTableWidget *table(QWidget *parent, const QStringList &headings)
{
    auto *view = new ProxyReadingView<QTableWidget>(0, headings.size(), parent);
    view->setHorizontalHeaderLabels(headings);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setAlternatingRowColors(true);
    view->verticalHeader()->hide();
    view->horizontalHeader()->setStretchLastSection(true);
    return view;
}

QString bytes(const QJsonObject &sample, const QString &key)
{
    return sample.value(key).isDouble() ? QLocale().formattedDataSize(sample.value(key).toInteger()) : u"—"_s;
}

QString profileDetails(const QJsonObject &profile)
{
    if (profile.isEmpty()) {
        return {};
    }
    const auto source = profile.value(u"source"_s).toString();
    QStringList details{source.isEmpty() ? i18nd("chengyu_proxy", "Local YAML") : source};
    const auto updated = QDateTime::fromString(profile.value(u"updated"_s).toString(), Qt::ISODate);
    if (updated.isValid()) {
        details.append(i18nd("chengyu_proxy", "Updated %1", QLocale().toString(updated, QLocale::ShortFormat)));
    }
    const auto usage = profile.value(u"usage"_s).toObject();
    if (usage.value(u"total"_s).toInteger() > 0) {
        const auto used = usage.value(u"upload"_s).toInteger() + usage.value(u"download"_s).toInteger();
        details.append(i18nd("chengyu_proxy", "Subscription usage %1 / %2", QLocale().formattedDataSize(used), bytes(usage, u"total"_s)));
    }
    if (const auto expires = usage.value(u"expire"_s).toInteger(); expires > 0) {
        details.append(i18nd("chengyu_proxy", "Expires %1", QLocale().toString(QDateTime::fromSecsSinceEpoch(expires), QLocale::ShortFormat)));
    }
    return details.join(u"  ·  "_s);
}

QJsonObject itemWith(const QJsonArray &items, const QString &key, const QString &value)
{
    for (const auto &item : items) {
        const auto object = item.toObject();
        if (object.value(key).toString() == value) {
            return object;
        }
    }
    return {};
}

QString defaultPolicy(const QJsonObject &state)
{
    const auto mode = state.value(u"mode"_s).toString();
    if (mode == u"global") {
        return u"GLOBAL"_s;
    }
    if (mode == u"direct") {
        return u"DIRECT"_s;
    }
    for (const auto &entry : state.value(u"rules"_s).toArray()) {
        const auto rule = entry.toObject();
        if (rule.value(u"type"_s).toString().compare(u"MATCH"_s, Qt::CaseInsensitive) == 0) {
            return rule.value(u"proxy"_s).toString();
        }
    }
    return {};
}
}

MihomoPage::MihomoPage(QWidget *parent)
    : QWidget(parent)
    , m_tabs(new ProxyTabs(this))
    , m_content(new QStackedWidget(this))
    , m_message(textLabel(this))
    , m_timer(new QTimer(this))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    const auto addPage = [this](QWidget *page, const QString &title) {
        m_content->addWidget(page);
        m_tabs->addTab(title);
    };
    addPage(overview(), i18nd("chengyu_proxy", "Overview"));
    addPage(nodes(), i18nd("chengyu_proxy", "Nodes"));
    addPage(subscriptions(), i18nd("chengyu_proxy", "Subscriptions"));
    addPage(rules(), i18nd("chengyu_proxy", "Rules"));
    addPage(connections(), i18nd("chengyu_proxy", "Connections"));
    addPage(diagnostics(), i18nd("chengyu_proxy", "Diagnostics"));
    connect(m_tabs, &QTabBar::currentChanged, m_content, &QStackedWidget::setCurrentIndex);
    layout->addWidget(m_tabs);
    layout->addWidget(m_message);
    layout->addWidget(m_content, 1);
    QDBusConnection::sessionBus()
        .connect(QString::fromLatin1(serviceName), QString::fromLatin1(objectPath), QString::fromLatin1(interfaceName), u"Changed"_s, this, SLOT(refresh()));
    connect(m_timer, &QTimer::timeout, this, [this] {
        if (m_pending) {
            return;
        }
        refresh();
        if (!m_readingMetrics && m_state.value(u"running"_s).toBool() && (m_tabs->currentIndex() == 0 || m_tabs->currentIndex() == 4)) {
            m_readingMetrics = true;
            auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message("Metrics"), 3500), this);
            connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
                const QDBusPendingReply<QString> reply = *watcher;
                m_readingMetrics = false;
                if (m_selected && m_state.value(u"running"_s).toBool()) {
                    updateMetrics(QJsonDocument::fromJson(reply.isError() ? QByteArray() : reply.value().toUtf8()).object());
                }
                watcher->deleteLater();
            });
        }
    });
    updateState({});
}

void MihomoPage::setSelected(bool selected, bool applied)
{
    const bool entering = selected && (!m_selected || !m_applied);
    m_selected = selected;
    m_applied = applied;
    if (selected && applied) {
        if (!m_timer->isActive()) {
            m_timer->start(1500);
        }
        if (entering) {
            refresh();
        }
    } else {
        m_timer->stop();
    }
    m_tabs->setEnabled(selected && applied);
    m_content->setEnabled(selected && applied);
    if (selected && !applied) {
        m_message->setText(i18nd("chengyu_proxy", "Apply this configuration method to manage Mihomo."));
        m_message->show();
    }
}

void MihomoPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_takeoverControls) {
        m_takeoverControls->setDirection(event->size().width() >= 540 ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    }
    const auto orientation = event->size().width() >= 800 ? Qt::Horizontal : Qt::Vertical;
    if (m_ruleSplitter && m_ruleSplitter->orientation() != orientation) {
        m_ruleSplitter->setOrientation(orientation);
    }
}

QVariantMap MihomoPage::previousDesktopProxy()
{
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(QString::fromLatin1(serviceName)).value()) {
        return {};
    }
    const auto result = bus.call(message("State"), QDBus::Block, 1000);
    if (result.type() == QDBusMessage::ErrorMessage || result.arguments().isEmpty()) {
        return {};
    }
    auto settings = QJsonDocument::fromJson(result.arguments().constFirst().toString().toUtf8()).object().value(u"previousProxy"_s).toObject().toVariantMap();
    if (settings.contains(u"ProxyType"_s)) {
        settings.insert(u"ProxyType"_s, settings.value(u"ProxyType"_s).toInt());
    }
    return settings;
}

QString MihomoPage::stopForModeChange()
{
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(QString::fromLatin1(serviceName)).value()) {
        return {};
    }
    const auto result = bus.call(message("Stop"), QDBus::Block, 3500);
    if (result.type() == QDBusMessage::ErrorMessage) {
        return i18nd("chengyu_proxy", "Could not stop the Mihomo service.");
    }
    return result.arguments().value(0).toString();
}

QWidget *MihomoPage::overview()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 4, 0, 0);
    layout->setSpacing(8);

    auto *identity = new ProxySection(page);
    auto *identityLayout = sectionLayout(identity);
    identityLayout->setSpacing(8);
    auto *engineRow = new QHBoxLayout;
    auto *engine = new QVBoxLayout;
    engine->setSpacing(2);
    engine->addWidget(heading(u"Mihomo"_s, identity, 9));
    m_engine = textLabel(identity);
    engine->addWidget(m_engine);
    engineRow->addLayout(engine, 1);
    m_start = new QPushButton(identity);
    engineRow->addWidget(m_start, 0, Qt::AlignVCenter);
    identityLayout->addLayout(engineRow);
    identityLayout->addWidget(new ProxyDivider(identity));
    auto *subscriptionRow = new QHBoxLayout;
    auto *subscription = new QVBoxLayout;
    subscription->setSpacing(1);
    m_subscription = heading({}, identity);
    m_subscription->setAccessibleName(i18nd("chengyu_proxy", "Active subscription"));
    subscription->addWidget(m_subscription);
    m_subscriptionDetails = textLabel(identity);
    subscription->addWidget(m_subscriptionDetails);
    subscriptionRow->addLayout(subscription, 1);
    auto *manageSubscription = new QPushButton(i18nd("chengyu_proxy", "Manage"), identity);
    subscriptionRow->addWidget(manageSubscription, 0, Qt::AlignVCenter);
    identityLayout->addLayout(subscriptionRow);
    layout->addWidget(identity);

    auto *network = new ProxySection(page);
    auto *routeLayout = sectionLayout(network);
    routeLayout->setSpacing(7);
    m_takeoverControls = new QBoxLayout(QBoxLayout::TopToBottom);
    m_takeoverControls->setSpacing(16);
    routeLayout->addLayout(m_takeoverControls);
    routeLayout->addWidget(new ProxyDivider(network));
    const auto controlRow = [network](const QString &name, QLabel *detail, QWidget *control) {
        auto *row = new QHBoxLayout;
        auto *description = new QVBoxLayout;
        description->setSpacing(1);
        description->addWidget(heading(name, network));
        description->addWidget(detail);
        row->addLayout(description, 1);
        row->addWidget(control, 0, Qt::AlignVCenter);
        return row;
    };
    m_tun = new ProxySwitch(network);
    m_tun->setAccessibleName(i18nd("chengyu_proxy", "Virtual network interface"));
    m_tunHint = textLabel(network);
    m_takeoverControls->addLayout(controlRow(i18nd("chengyu_proxy", "Virtual network interface · TUN"), m_tunHint, m_tun), 1);

    m_systemProxy = new ProxySwitch(network);
    m_systemProxy->setAccessibleName(i18nd("chengyu_proxy", "System proxy"));
    m_systemProxyHint = textLabel(network);
    m_takeoverControls->addLayout(controlRow(i18nd("chengyu_proxy", "System proxy"), m_systemProxyHint, m_systemProxy), 1);

    m_mode = new QComboBox(network);
    m_mode->addItem(i18nd("chengyu_proxy", "Rule"), u"rule"_s);
    m_mode->addItem(i18nd("chengyu_proxy", "Global"), u"global"_s);
    m_mode->addItem(i18nd("chengyu_proxy", "Direct"), u"direct"_s);
    m_mode->setAccessibleName(i18nd("chengyu_proxy", "Routing mode"));
    m_summary = textLabel(network);
    routeLayout->addLayout(controlRow(i18nd("chengyu_proxy", "Routing mode"), m_summary, m_mode));
    layout->addWidget(network);

    auto *statistics = new ProxySection(page);
    auto *statisticsLayout = sectionLayout(statistics);
    auto *statisticsTitle = new QHBoxLayout;
    statisticsTitle->addWidget(heading(i18nd("chengyu_proxy", "Live traffic"), statistics, 3), 1);
    auto *showDiagnostics = new QPushButton(i18nd("chengyu_proxy", "IP and website tests"), statistics);
    statisticsTitle->addWidget(showDiagnostics);
    auto *showConnections = new QPushButton(i18nd("chengyu_proxy", "Connections"), statistics);
    statisticsTitle->addWidget(showConnections);
    statisticsLayout->addLayout(statisticsTitle);
    auto *metrics = new QHBoxLayout;
    const auto addMetric = [statistics, metrics](const QString &title, QLabel *&value, QLabel *&total) {
        auto *column = new QVBoxLayout;
        column->setSpacing(0);
        auto *caption = textLabel(statistics);
        caption->setText(title);
        value = heading(u"—"_s, statistics, 8);
        total = textLabel(statistics);
        column->addWidget(caption);
        column->addWidget(value);
        column->addWidget(total);
        metrics->addLayout(column, 1);
    };
    addMetric(i18nd("chengyu_proxy", "Download · solid line"), m_downloadRate, m_downloaded);
    addMetric(i18nd("chengyu_proxy", "Upload · dashed line"), m_uploadRate, m_uploaded);
    statisticsLayout->addLayout(metrics);
    m_trafficDetails = textLabel(statistics);
    statisticsLayout->addWidget(m_trafficDetails);
    m_chart = new MihomoTrafficChart(statistics);
    statisticsLayout->addWidget(m_chart);
    layout->addWidget(statistics);
    layout->addStretch();
    connect(manageSubscription, &QPushButton::clicked, this, [this] {
        m_tabs->setCurrentIndex(2);
    });
    connect(showConnections, &QPushButton::clicked, this, [this] {
        m_tabs->setCurrentIndex(4);
    });
    connect(showDiagnostics, &QPushButton::clicked, this, [this] {
        m_tabs->setCurrentIndex(5);
    });
    connect(m_start, &QPushButton::clicked, this, [this] {
        call(m_state.value(u"running"_s).toBool() ? "Stop" : "Start");
    });
    connect(m_systemProxy, &QCheckBox::clicked, this, [this](bool enabled) {
        call("SetSystemProxy", {enabled});
    });
    connect(m_tun, &QCheckBox::clicked, this, [this](bool enabled) {
        call("SetTun", {enabled});
    });
    connect(m_mode, &QComboBox::activated, this, [this] {
        call("SetMode", {m_mode->currentData()});
    });
    return page;
}

QWidget *MihomoPage::subscriptions()
{
    auto *page = new ProxySection(this);
    auto *layout = sectionLayout(page);
    auto *actions = new QHBoxLayout;
    m_import = new QPushButton(i18nd("chengyu_proxy", "Import Link…"), page);
    m_local = new QPushButton(i18nd("chengyu_proxy", "Import YAML…"), page);
    m_activate = new QPushButton(i18nd("chengyu_proxy", "Activate"), page);
    m_refreshProfile = new QPushButton(i18nd("chengyu_proxy", "Update"), page);
    m_profiles = new QComboBox(page);
    m_profiles->setAccessibleName(i18nd("chengyu_proxy", "Subscriptions"));
    m_profiles->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_profiles->setMinimumContentsLength(12);
    layout->addWidget(m_profiles);
    m_profileDetails = textLabel(page);
    layout->addWidget(m_profileDetails);
    for (auto *button : {m_import, m_local, m_activate, m_refreshProfile}) {
        actions->addWidget(button);
    }
    actions->addStretch();
    layout->addLayout(actions);
    layout->addStretch();
    connect(m_import, &QPushButton::clicked, this, [this] {
        QDialog dialog(this);
        dialog.setWindowTitle(i18nd("chengyu_proxy", "Import Subscription"));
        auto *layout = new QVBoxLayout(&dialog);
        auto *form = new QFormLayout;
        auto *link = new QLineEdit(&dialog);
        link->setPlaceholderText(u"https://"_s);
        link->setEchoMode(QLineEdit::Password);
        auto *showLink = new QCheckBox(i18nd("chengyu_proxy", "Show subscription link"), &dialog);
        form->addRow(i18nd("chengyu_proxy", "Subscription URL:"), link);
        form->addRow(showLink);
        layout->addLayout(form);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        auto *submit = buttons->button(QDialogButtonBox::Ok);
        submit->setText(i18nd("chengyu_proxy", "Import and Use"));
        submit->setEnabled(false);
        layout->addWidget(buttons);
        connect(link, &QLineEdit::textChanged, &dialog, [submit](const QString &text) {
            submit->setEnabled(validSource(QUrl(text.trimmed(), QUrl::StrictMode)));
        });
        connect(showLink, &QCheckBox::toggled, &dialog, [link](bool visible) {
            link->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
        });
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        link->setFocus();
        if (dialog.exec() == QDialog::Accepted) {
            call("Import", {QString(), link->text().trimmed()});
        }
    });
    connect(m_local, &QPushButton::clicked, this, [this] {
        const auto file = QFileDialog::getOpenFileName(this, i18nd("chengyu_proxy", "Import Mihomo Configuration"), {}, u"YAML (*.yaml *.yml)"_s);
        if (!file.isEmpty()) {
            call("ImportFile", {file});
        }
    });
    connect(m_activate, &QPushButton::clicked, this, [this] {
        call("Activate", {m_profiles->currentData()});
    });
    connect(m_refreshProfile, &QPushButton::clicked, this, [this] {
        call("Refresh", {m_profiles->currentData()});
    });
    connect(m_profiles, &QComboBox::activated, this, [this] {
        updateState(m_state);
    });
    return page;
}

QWidget *MihomoPage::nodes()
{
    auto *page = new ProxySection(this);
    auto *layout = sectionLayout(page);
    auto *form = new QFormLayout;
    m_groups = new QComboBox(page);
    m_nodes = new QComboBox(page);
    m_nodes->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_nodes->setMinimumContentsLength(14);
    m_select = new QPushButton(i18nd("chengyu_proxy", "Select Node"), page);
    m_startForNodes = new QPushButton(i18nd("chengyu_proxy", "Start Mihomo to load nodes"), page);
    m_chain = textLabel(page);
    form->addRow(i18nd("chengyu_proxy", "Policy group:"), m_groups);
    form->addRow(i18nd("chengyu_proxy", "Node:"), m_nodes);
    form->addRow(m_select);
    form->addRow(i18nd("chengyu_proxy", "Current path:"), m_chain);
    layout->addLayout(form);
    layout->addWidget(m_startForNodes, 0, Qt::AlignLeft);
    m_nodeCount = heading({}, page);
    layout->addWidget(m_nodeCount);
    m_nodeInventory = table(page, {i18nd("chengyu_proxy", "Node"), i18nd("chengyu_proxy", "Protocol"), i18nd("chengyu_proxy", "Provider"),
                                  i18nd("chengyu_proxy", "Current group")});
    m_nodeInventory->setObjectName(u"nodeInventory"_s);
    m_nodeInventory->horizontalHeader()->setStretchLastSection(false);
    m_nodeInventory->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_nodeInventory->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_nodeInventory->horizontalHeader()->setMaximumSectionSize(210);
    layout->addWidget(m_nodeInventory, 1);
    connect(m_groups, &QComboBox::activated, this, &MihomoPage::updateGroups);
    connect(m_select, &QPushButton::clicked, this, [this] {
        call("Select", {m_groups->currentText(), m_nodes->currentText()});
    });
    connect(m_startForNodes, &QPushButton::clicked, this, [this] {
        call("Start");
    });
    connect(m_nodeInventory, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (const int index = m_nodes->findText(m_nodeInventory->item(row, 0)->text()); index >= 0) {
            m_nodes->setCurrentIndex(index);
        }
    });
    return page;
}

QWidget *MihomoPage::rules()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    m_ruleSplitter = new QSplitter(Qt::Vertical, page);
    m_ruleSplitter->setChildrenCollapsible(false);
    auto *source = new ProxySection(m_ruleSplitter);
    auto *sourceLayout = sectionLayout(source);
    m_rulesPath = textLabel(source);
    m_rulesPath->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    m_rulesStatus = textLabel(source);
    m_editor = new ProxyReadingView<QPlainTextEdit>(source);
    m_editor->setMinimumHeight(95);
    m_editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_editor->setAccessibleName(i18nd("chengyu_proxy", "Custom Mihomo rules file"));
    auto *effective = new ProxySection(m_ruleSplitter);
    auto *effectiveLayout = sectionLayout(effective);
    m_rulesTable = table(effective, {i18nd("chengyu_proxy", "Effective Rule"), i18nd("chengyu_proxy", "Target")});
    m_rulesTable->horizontalHeader()->setStretchLastSection(false);
    m_rulesTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_rulesTable->setColumnWidth(1, 145);
    const QString effectiveTitle = i18nd("chengyu_proxy", "Effective Rules");
    m_rulesTable->setAccessibleName(effectiveTitle);
    effectiveLayout->addWidget(heading(effectiveTitle, effective));
    effectiveLayout->addWidget(m_rulesTable, 1);
    m_ruleSplitter->setStretchFactor(0, 1);
    m_ruleSplitter->setStretchFactor(1, 1);
    auto *actions = new QHBoxLayout;
    m_saveRules = new QPushButton(i18nd("chengyu_proxy", "Save Rules"), source);
    m_readRules = new QPushButton(i18nd("chengyu_proxy", "Reload File"), source);
    m_openFolder = new QPushButton(i18nd("chengyu_proxy", "Open File Location"), source);
    for (auto *button : {m_saveRules, m_readRules, m_openFolder}) {
        actions->addWidget(button);
    }
    actions->addStretch();
    sourceLayout->addWidget(m_rulesPath);
    sourceLayout->addWidget(m_editor, 1);
    sourceLayout->addLayout(actions);
    sourceLayout->addWidget(m_rulesStatus);
    m_ruleSplitter->setSizes({200, 160});
    layout->addWidget(m_ruleSplitter, 1);
    connect(m_saveRules, &QPushButton::clicked, this, [this] {
        call("SaveRules", {m_state.value(u"current"_s).toString(), m_editor->toPlainText(), QString::fromUtf8(m_rulesOnDisk)});
    });
    connect(m_readRules, &QPushButton::clicked, this, [this] {
        readRules(true);
    });
    connect(m_openFolder, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_ruleFile).absolutePath()));
    });
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this] {
        m_saveRules->setEnabled(writable() && !m_ruleConflict && !m_ruleFile.isEmpty() && m_editor->toPlainText().toUtf8() != m_rulesOnDisk);
    });
    return page;
}

QWidget *MihomoPage::connections()
{
    auto *page = new ProxySection(this);
    auto *layout = sectionLayout(page);
    m_connectionsNote = textLabel(page);
    m_connections = table(page,
                          {i18nd("chengyu_proxy", "Destination"), i18nd("chengyu_proxy", "Protocol"), i18nd("chengyu_proxy", "Rule"),
                           i18nd("chengyu_proxy", "Outbound Path"), i18nd("chengyu_proxy", "Download"), i18nd("chengyu_proxy", "Upload")});
    auto *columns = m_connections->horizontalHeader();
    columns->setStretchLastSection(false);
    columns->setSectionResizeMode(QHeaderView::ResizeToContents);
    columns->setSectionResizeMode(0, QHeaderView::Stretch);
    columns->setSectionResizeMode(3, QHeaderView::Stretch);
    columns->setMaximumSectionSize(220);
    layout->addWidget(m_connectionsNote);
    layout->addWidget(m_connections);
    return page;
}

QWidget *MihomoPage::diagnostics()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 4, 0, 0);
    layout->setSpacing(8);

    auto *website = new ProxySection(page);
    auto *websiteLayout = sectionLayout(website);
    websiteLayout->addWidget(heading(i18nd("chengyu_proxy", "Website connectivity"), website, 2));
    auto *websiteRow = new QHBoxLayout;
    m_testUrl = new QLineEdit(u"https://cp.cloudflare.com/generate_204"_s, website);
    m_testUrl->setAccessibleName(i18nd("chengyu_proxy", "Website URL"));
    m_test = new QPushButton(i18nd("chengyu_proxy", "Test Website"), website);
    m_testResult = textLabel(website);
    m_testResult->setText(i18nd("chengyu_proxy", "Send an HTTP request through Mihomo and measure the response time."));
    m_testResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    websiteRow->addWidget(m_testUrl, 1);
    websiteRow->addWidget(m_test);
    websiteLayout->addLayout(websiteRow);
    websiteLayout->addWidget(m_testResult);
    layout->addWidget(website);

    auto *address = new ProxySection(page);
    auto *addressLayout = sectionLayout(address);
    auto *ipRow = new QHBoxLayout;
    auto *ipDetails = new QVBoxLayout;
    ipDetails->addWidget(heading(i18nd("chengyu_proxy", "Outbound address"), address, 2));
    m_ipResult = textLabel(address);
    m_ipResult->setText(i18nd("chengyu_proxy", "Look up the public IP and region of the current route."));
    m_ipResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    ipDetails->addWidget(m_ipResult);
    m_ip = new QPushButton(i18nd("chengyu_proxy", "Check Public IP"), address);
    ipRow->addLayout(ipDetails, 1);
    ipRow->addWidget(m_ip, 0, Qt::AlignVCenter);
    addressLayout->addLayout(ipRow);
    layout->addWidget(address);
    layout->addStretch();
    connect(m_test, &QPushButton::clicked, this, [this] {
        probe(false);
    });
    connect(m_ip, &QPushButton::clicked, this, [this] {
        probe(true);
    });
    return page;
}

void MihomoPage::call(const char *method, const QVariantList &arguments)
{
    if (!writable()) {
        return;
    }
    m_pending = true;
    m_callError.clear();
    m_notice.clear();
    const QByteArrayView action(method);
    m_openNodesAfterImport = action == "Import";
    m_importCount = action == "Import" || action == "ImportFile" ? m_state.value(u"profiles"_s).toArray().size() : -1;
    updateState(m_state);
    const int timeout = action == "SetTun" ? 240000 : 120000;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message(method, arguments), timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<QString> reply = *watcher;
        m_pending = false;
        m_callError = reply.isError() ? i18nd("chengyu_proxy", "Could not contact the Mihomo service.") : reply.value();
        watcher->deleteLater();
        refresh();
    });
}

void MihomoPage::refresh()
{
    if (!m_selected || !m_applied || m_readingState) {
        return;
    }
    m_readingState = true;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message("State"), 6000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<QString> reply = *watcher;
        m_readingState = false;
        if (m_selected && m_applied) {
            if (reply.isError()) {
                m_callError = i18nd("chengyu_proxy", "The Mihomo background service is unavailable.");
            }
            updateState(QJsonDocument::fromJson(reply.isError() ? QByteArray() : reply.value().toUtf8()).object());
        }
        watcher->deleteLater();
    });
}

bool MihomoPage::writable() const
{
    return m_selected && m_applied && !m_pending && !m_state.value(u"busy"_s).toBool() && !m_state.isEmpty();
}

void MihomoPage::updateState(const QJsonObject &state)
{
    const auto oldProfile = m_profiles->currentData().toString();
    const auto previousGroups = m_state.value(u"groups"_s).toArray();
    const auto previousProfiles = m_state.value(u"profiles"_s).toArray();
    const bool routingChanged = state.value(u"mode"_s) != m_state.value(u"mode"_s) || state.value(u"current"_s) != m_state.value(u"current"_s);
    m_state = state;
    const bool running = state.value(u"running"_s).toBool();
    const bool program = state.value(u"program"_s).toBool();
    const bool busy = m_pending || state.value(u"busy"_s).toBool();
    const auto id = state.value(u"current"_s).toString();
    const auto profiles = state.value(u"profiles"_s).toArray();
    const auto current = itemWith(profiles, u"id"_s, id);
    const auto engine = running
        ? i18nd("chengyu_proxy", "Running · %1 · Port %2", state.value(u"version"_s).toString(), QString::number(state.value(u"port"_s).toInt()))
        : program ? i18nd("chengyu_proxy", "Stopped")
                  : i18nd("chengyu_proxy", "Mihomo executable not found");
    m_engine->setText(engine);
    m_start->setText(running ? i18nd("chengyu_proxy", "Stop") : i18nd("chengyu_proxy", "Start"));
    m_start->setEnabled(writable() && program && !id.isEmpty());
    m_startForNodes->setVisible(!running && !id.isEmpty());
    m_startForNodes->setEnabled(m_start->isEnabled());
    const bool desktopProxyInUse = state.value(u"desktopProxyInUse"_s).toBool();
    m_systemProxy->setEnabled(writable() && program && !id.isEmpty() && !desktopProxyInUse);
    m_systemProxy->setChecked(state.value(u"systemProxy"_s).toBool());
    m_systemProxyHint->setText(desktopProxyInUse ? i18nd("chengyu_proxy", "The desktop already uses another proxy.")
                                                : i18nd("chengyu_proxy", "For apps using desktop proxy settings"));
    const bool tunAvailable = state.value(u"tunAvailable"_s).toBool();
    const bool tun = state.value(u"tun"_s).toBool();
    m_tun->setEnabled(writable() && (tun || (tunAvailable && program && !id.isEmpty())));
    m_tun->setChecked(tun);
    m_tunHint->setText(tun ? i18nd("chengyu_proxy", "Virtual interface active")
                           : tunAvailable ? i18nd("chengyu_proxy", "Enabling TUN requires administrator authentication.")
                                          : i18nd("chengyu_proxy", "The Chengyu TUN system service is missing."));
    m_mode->setEnabled(writable());
    m_mode->setCurrentIndex(qMax(0, m_mode->findData(state.value(u"mode"_s).toString())));
    const auto name = current.value(u"name"_s).toString();
    m_subscription->setText(name.isEmpty() ? i18nd("chengyu_proxy", "No subscription imported")
                                           : i18nd("chengyu_proxy", "Active subscription · %1", name));
    const auto details = profileDetails(current);
    m_subscriptionDetails->setText(details);
    m_subscriptionDetails->setVisible(!details.isEmpty());
    if (m_profiles->property("profiles").toJsonArray() != profiles || m_profiles->property("activeProfile").toString() != id) {
        m_profiles->setProperty("profiles", profiles);
        m_profiles->setProperty("activeProfile", id);
        const QSignalBlocker blocker(m_profiles);
        m_profiles->clear();
        QString selectedId = oldProfile;
        for (const auto &value : profiles) {
            const auto profile = value.toObject();
            const auto profileId = profile.value(u"id"_s).toString();
            auto label = profile.value(u"name"_s).toString();
            if (profileId == id) {
                label = i18nd("chengyu_proxy", "%1 (active)", label);
            }
            m_profiles->addItem(label, profileId);
            if (m_importCount >= 0 && profiles.size() > m_importCount && itemWith(previousProfiles, u"id"_s, profileId).isEmpty()) {
                selectedId = profileId;
            }
        }
        const auto chosen = m_profiles->findData(selectedId);
        m_profiles->setCurrentIndex(chosen >= 0 ? chosen : m_profiles->findData(id));
    }
    const auto selection = m_profiles->currentData().toString();
    const auto selectedProfile = itemWith(profiles, u"id"_s, selection);
    m_profileDetails->setText(profileDetails(selectedProfile));
    m_profileDetails->setVisible(!selectedProfile.isEmpty());
    m_import->setEnabled(writable() && program);
    m_local->setEnabled(writable() && program);
    m_activate->setEnabled(writable() && !selection.isEmpty() && selection != id);
    m_refreshProfile->setEnabled(writable() && !selectedProfile.value(u"source"_s).toString().isEmpty());
    auto error = state.value(u"error"_s).toString();
    if (!m_callError.isEmpty()) {
        error = m_callError;
    }
    if (m_importCount >= 0 && !busy && !state.isEmpty() && (profiles.size() > m_importCount || !error.isEmpty())) {
        if (error.isEmpty() && profiles.size() > m_importCount) {
            m_notice = i18nd("chengyu_proxy", "Subscription saved.");
            if (running && m_openNodesAfterImport) {
                m_tabs->setCurrentIndex(1);
            }
        }
        m_importCount = -1;
        m_openNodesAfterImport = false;
    }
    if (error == u"Mihomo timed out while checking the configuration. Check connectivity to its GeoIP and GeoSite download sources.") {
        error = i18nd("chengyu_proxy", "Mihomo timed out while checking the configuration. Check connectivity to its GeoIP and GeoSite download sources.");
    }
    const auto savedButInactive = u"Subscription saved, but Mihomo could not activate it: "_s;
    if (error.startsWith(savedButInactive)) {
        error = i18nd("chengyu_proxy", "Subscription saved, but Mihomo could not activate it: %1", error.sliced(savedButInactive.size()));
    }
    const auto working = m_importCount >= 0 ? i18nd("chengyu_proxy", "Downloading and checking the subscription…")
                                             : i18nd("chengyu_proxy", "Working…");
    m_message->setText(busy ? working : error.isEmpty() ? m_notice : error);
    m_message->setVisible(!m_message->text().isEmpty());
    m_test->setEnabled(running && !m_testing);
    m_ip->setEnabled(running && !m_testing);
    const auto groups = state.value(u"groups"_s).toArray();
    if (groups != previousGroups || routingChanged) {
        const auto group = routingChanged || previousGroups.isEmpty() ? defaultPolicy(state) : m_groups->currentText();
        const QSignalBlocker groupsBlocker(m_groups);
        m_groups->clear();
        for (const auto &value : groups) {
            m_groups->addItem(value.toObject().value(u"name"_s).toString());
        }
        if (const auto index = m_groups->findText(group); index >= 0) {
            m_groups->setCurrentIndex(index);
        }
    }
    updateGroups();
    if (!running) {
        updateMetrics({});
    }
    const auto path = state.value(u"rulesPath"_s).toString();
    if (path != m_ruleFile) {
        m_ruleFile = path;
        readRules(true);
    } else if (!path.isEmpty()) {
        readRules();
    }
    const auto effective = state.value(u"rules"_s).toArray();
    if (effective != m_rulesTable->property("effectiveRules").toJsonArray()) {
        m_rulesTable->setProperty("effectiveRules", effective);
        m_rulesTable->setRowCount(effective.size());
        for (int row = 0; row < effective.size(); ++row) {
            const auto rule = effective.at(row).toObject();
            m_rulesTable->setItem(row, 0, new QTableWidgetItem(rule.value(u"type"_s).toString() + u' ' + rule.value(u"payload"_s).toString()));
            m_rulesTable->setItem(row, 1, new QTableWidgetItem(rule.value(u"proxy"_s).toString()));
        }
    }
    m_rulesPath->setText(path.isEmpty() ? i18nd("chengyu_proxy", "Import a subscription to create its rules.yaml file.") : path);
    m_rulesStatus->setText(m_ruleConflict
                               ? i18nd("chengyu_proxy", "The file changed on disk while you were editing it. Reload the file to use the disk version.")
                               : state.value(u"rulesStatus"_s).toString());
    m_editor->setReadOnly(path.isEmpty());
    m_saveRules->setEnabled(writable() && !m_ruleConflict && !path.isEmpty() && m_editor->toPlainText().toUtf8() != m_rulesOnDisk);
    m_readRules->setEnabled(!path.isEmpty());
    m_openFolder->setEnabled(!path.isEmpty());
}

void MihomoPage::updateGroups()
{
    const auto groups = m_state.value(u"groups"_s).toArray();
    auto group = itemWith(groups, u"name"_s, m_groups->currentText());
    const auto advertised = group.value(u"now"_s).toString();
    const auto previous = m_nodes->currentText();
    const auto members = group.value(u"all"_s).toArray();
    if (members != m_nodes->property("availableNodes").toJsonArray()) {
        m_nodes->setProperty("availableNodes", members);
        m_nodes->clear();
        for (const auto &member : members) {
            m_nodes->addItem(member.toString());
        }
    }
    const auto inventory = m_state.value(u"nodes"_s).toArray();
    if (inventory != m_nodeInventory->property("inventory").toJsonArray() || members != m_nodeInventory->property("members").toJsonArray()) {
        m_nodeInventory->setProperty("inventory", inventory);
        m_nodeInventory->setProperty("members", members);
        m_nodeInventory->setRowCount(inventory.size());
        for (int row = 0; row < inventory.size(); ++row) {
            const auto node = inventory.at(row).toObject();
            const auto name = node.value(u"name"_s).toString();
            const auto provider = node.value(u"provider"_s).toString();
            auto *label = new QTableWidgetItem(name);
            label->setToolTip(name);
            m_nodeInventory->setItem(row, 0, label);
            m_nodeInventory->setItem(row, 1, new QTableWidgetItem(node.value(u"type"_s).toString()));
            m_nodeInventory->setItem(row, 2, new QTableWidgetItem(provider.isEmpty() ? u"—"_s : provider));
            m_nodeInventory->setItem(row, 3, new QTableWidgetItem(members.contains(name) ? i18nd("chengyu_proxy", "Member") : u"—"_s));
        }
    }
    const bool running = m_state.value(u"running"_s).toBool();
    m_nodeCount->setText(i18nd("chengyu_proxy", "Loaded nodes · %1", inventory.size()));
    m_nodeCount->setVisible(running);
    m_nodeInventory->setVisible(running);
    const auto previousIndex = sender() == m_groups ? -1 : m_nodes->findText(previous);
    m_nodes->setCurrentIndex(previousIndex >= 0 ? previousIndex : qMax(0, m_nodes->findText(advertised)));
    m_select->setEnabled(writable()
                         && (group.value(u"type"_s).toString() == u"Selector" || group.value(u"type"_s).toString() == u"URLTest"
                             || group.value(u"type"_s).toString() == u"Fallback")
                         && !m_nodes->currentText().isEmpty());
    const auto chainFor = [&groups](QString name) {
        QStringList chain;
        QSet<QString> visited;
        while (!name.isEmpty() && !visited.contains(name)) {
            chain.append(name);
            visited.insert(name);
            name = itemWith(groups, u"name"_s, name).value(u"now"_s).toString();
        }
        return chain.isEmpty() ? u"—"_s : chain.join(u" → "_s);
    };
    m_chain->setText(chainFor(m_groups->currentText()));
    const auto policy = defaultPolicy(m_state);
    m_summary->setText(policy.isEmpty() ? u"—"_s : i18nd("chengyu_proxy", "Default path: %1", chainFor(policy)));
}

void MihomoPage::readRules(bool discard)
{
    QString error;
    const auto data = m_ruleFile.isEmpty() ? QByteArray() : readConfig(m_ruleFile, error);
    if (!discard && data == m_rulesOnDisk) {
        return;
    }
    const auto edited = m_editor->toPlainText().toUtf8();
    m_ruleConflict = !discard && edited != m_rulesOnDisk && edited != data;
    if (!m_ruleConflict && error.isEmpty()) {
        m_rulesOnDisk = data;
        if (edited != data) {
            m_editor->setPlainText(QString::fromUtf8(data));
        }
    }
    if (discard) {
        m_rulesStatus->setText(error.isEmpty() ? m_state.value(u"rulesStatus"_s).toString() : error);
        m_saveRules->setEnabled(false);
    }
}

void MihomoPage::updateMetrics(const QJsonObject &metrics)
{
    const auto rate = [&metrics](const QString &key) {
        return metrics.value(key).isDouble() ? i18nd("chengyu_proxy", "%1/s", bytes(metrics, key)) : u"—"_s;
    };
    m_uploadRate->setText(rate(u"upRate"_s));
    m_downloadRate->setText(rate(u"downRate"_s));
    m_uploaded->setText(i18nd("chengyu_proxy", "Core total %1", bytes(metrics, u"upload"_s)));
    m_downloaded->setText(i18nd("chengyu_proxy", "Core total %1", bytes(metrics, u"download"_s)));
    const auto cpu = metrics.contains(u"cpu"_s) ? QLocale().toString(metrics.value(u"cpu"_s).toDouble(), 'f', 1) + u"%" : u"—"_s;
    m_trafficDetails->setText(
        metrics.isEmpty()
            ? i18nd("chengyu_proxy", "No live connection data")
            : i18nd("chengyu_proxy", "%1 active connections · CPU %2 · Memory %3", metrics.value(u"count"_s).toInt(), cpu, bytes(metrics, u"memory"_s)));
    m_chart->sample(metrics);
    if (m_tabs->currentIndex() != 4 && !metrics.isEmpty()) {
        return;
    }
    const auto rows = metrics.value(u"rows"_s).toArray();
    const int count = metrics.value(u"count"_s).toInt();
    m_connectionsNote->setText(metrics.isEmpty() ? i18nd("chengyu_proxy", "No live connection data")
                               : count > rows.size() ? i18nd("chengyu_proxy", "Showing %1 of %2 active connections", rows.size(), count)
                                                     : i18nd("chengyu_proxy", "%1 active connections", count));
    m_connections->setRowCount(rows.size());
    for (int row = 0; row < rows.size(); ++row) {
        const auto connection = rows.at(row).toObject();
        const auto metadata = connection.value(u"metadata"_s).toObject();
        const auto host = metadata.value(u"host"_s).toString();
        const auto chain = connection.value(u"chains"_s).toArray();
        QStringList route;
        for (auto it = chain.constEnd(); it != chain.constBegin();) {
            route.append((--it)->toString());
        }
        const QString rule = connection.value(u"rule"_s).toString() + u' ' + connection.value(u"rulePayload"_s).toString();
        const QStringList values{host.isEmpty() ? metadata.value(u"destinationIP"_s).toString() : host,
                                 metadata.value(u"network"_s).toString().toUpper(),
                                 rule.trimmed(),
                                 route.join(u" → "_s), bytes(connection, u"download"_s), bytes(connection, u"upload"_s)};
        for (int column = 0; column < values.size(); ++column) {
            const auto &value = values.at(column);
            auto *item = new QTableWidgetItem(value.isEmpty() ? u"—"_s : value);
            item->setToolTip(item->text());
            if (column >= 4) {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            m_connections->setItem(row, column, item);
        }
    }
}

void MihomoPage::probe(bool ipCheck)
{
    auto *output = ipCheck ? m_ipResult : m_testResult;
    const int port = m_state.value(u"port"_s).toInt();
    const QUrl url(ipCheck ? u"https://www.cloudflare.com/cdn-cgi/trace"_s : m_testUrl->text().trimmed(), QUrl::StrictMode);
    if (!port || !url.isValid() || url.host().isEmpty() || (url.scheme() != u"http" && url.scheme() != u"https") || !url.userInfo().isEmpty()) {
        output->setText(i18nd("chengyu_proxy", "Enter a valid HTTP or HTTPS website URL."));
        return;
    }
    m_testing = true;
    m_test->setEnabled(false);
    m_ip->setEnabled(false);
    output->setText(i18nd("chengyu_proxy", "Testing through the Mihomo local proxy…"));
    auto *network = new QNetworkAccessManager(this);
    network->setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, u"127.0.0.1"_s, port));
    QNetworkRequest request(url);
    request.setTransferTimeout(8500);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    QElapsedTimer elapsed;
    elapsed.start();
    auto *reply = ipCheck ? network->get(request) : network->head(request);
    connect(reply, &QIODevice::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > 8192) {
            reply->abort();
        }
    });
    QTimer::singleShot(9000, reply, [reply] {
        if (!reply->isFinished())
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, network, reply, elapsed, ipCheck, output] {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString result;
        if (ipCheck && status == 200 && reply->error() == QNetworkReply::NoError) {
            QString ip;
            QString location;
            for (const auto &line : reply->readAll().split('\n')) {
                if (line.startsWith("ip="))
                    ip = QString::fromLatin1(line.sliced(3));
                if (line.startsWith("loc="))
                    location = QString::fromLatin1(line.sliced(4));
            }
            const QHostAddress address(ip);
            if (address.isNull()) {
                result = i18nd("chengyu_proxy", "The response did not contain a public IP.");
            } else {
                const auto family = address.protocol() == QAbstractSocket::IPv6Protocol ? u"IPv6"_s : u"IPv4"_s;
                result = i18nd("chengyu_proxy", "Public %1 %2 · Region %3", family, address.toString(), location.isEmpty() ? u"—"_s : location);
            }
        } else if (status) {
            result = i18nd("chengyu_proxy", "HTTP %1 · %2 ms through the Mihomo port", status, elapsed.elapsed());
        } else {
            result = i18nd("chengyu_proxy", "Connection failed through the Mihomo port.");
        }
        output->setText(result);
        m_testing = false;
        m_test->setEnabled(m_state.value(u"running"_s).toBool());
        m_ip->setEnabled(m_test->isEnabled());
        network->deleteLater();
    });
}
