// SPDX-License-Identifier: GPL-2.0-or-later

#include "managedpanelwidgets.h"

#include "../../common/glass/quickwindow.h"
#include "debug.h"
#include "shellcorona.h"
#include "screenpool.h"

#include <Plasma/PluginLoader>
#include <PlasmaQuick/PlasmaShellWaylandIntegration>
#include <QLocale>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QScreen>

#include <algorithm>

using namespace Qt::StringLiterals;
using Chengyu::PanelRole;

namespace
{
constexpr std::array panelRoles{PanelRole::TopBar, PanelRole::Dock};

QVariantMap widgetInfo(const KPluginMetaData &plugin)
{
    return {{u"plugin"_s, plugin.pluginId()},
            {u"name"_s, plugin.name().isEmpty() ? plugin.pluginId() : plugin.name()},
            {u"description"_s, plugin.description()},
            {u"icon"_s, plugin.iconName().isEmpty() ? u"view-group"_s : plugin.iconName()}};
}
}

ManagedPanelWidgets::ManagedPanelWidgets(ShellCorona *corona)
    : QObject(corona)
    , m_corona(corona)
{
}

ManagedPanelWidgets::~ManagedPanelWidgets()
{
    delete m_window;
}

void ManagedPanelWidgets::open(PanelRole role)
{
    if (!m_window) {
        m_engine = new QQmlEngine(this);
        QQmlComponent component(m_engine, QUrl(u"qrc:/chengyu/ManagedPanelWidgets.qml"_s));
        auto *window = qobject_cast<QQuickWindow *>(component.createWithInitialProperties({{u"editor"_s, QVariant::fromValue(this)}}));
        if (!window) {
            qCWarning(PLASMASHELL) << "Cannot open the panel widget editor:" << component.errors();
            delete m_engine;
            m_engine = nullptr;
            return;
        }
        window->QObject::setParent(this);
        m_window = window;
        PlasmaShellWaylandIntegration::get(window);
        Chengyu::setupQuickWindowMaterial(window, m_engine->rootContext());
        connect(window, &QWindow::visibleChanged, this, [this](bool shown) {
            if (!shown) {
                m_drafts = {};
                m_error.clear();
            }
            Q_EMIT changed();
        });
    }

    if (!visible()) {
        m_plugins.clear();
        const auto plugins = Plasma::PluginLoader::self()->listAppletMetaData({});
        for (const auto &plugin : plugins) {
            const auto containmentType = plugin.value(u"X-Plasma-ContainmentType");
            if (!plugin.isValid() || plugin.rawData().value(u"NoDisplay").toBool() || plugin.category() == u"Containments"
                || (!containmentType.isEmpty() && containmentType != u"CustomEmbedded")) {
                continue;
            }
            const auto factors = plugin.formFactors();
            if (factors.isEmpty() || factors.contains(u"desktop"_s) || factors.contains(u"horizontal"_s)) {
                m_plugins.append(plugin);
            }
        }
        std::ranges::sort(m_plugins, [](const KPluginMetaData &left, const KPluginMetaData &right) {
            return QString::localeAwareCompare(left.name(), right.name()) < 0;
        });
        Q_EMIT catalogChanged();
        if (auto *screen = m_corona->screenPool()->primaryScreen()) {
            m_window->setScreen(screen);
        }
    }
    setTarget(role == PanelRole::Dock ? 1 : 0);
    m_window->show();
    m_window->requestActivate();
}

void ManagedPanelWidgets::close()
{
    if (m_window) {
        m_window->close();
    }
}

bool ManagedPanelWidgets::visible() const
{
    return m_window && m_window->isVisible();
}

int ManagedPanelWidgets::target() const
{
    return m_target;
}

void ManagedPanelWidgets::setTarget(int target)
{
    if (target >= 0 && target < int(panelRoles.size()) && target != m_target) {
        m_target = target;
        Q_EMIT changed();
    }
}

ManagedPanelWidgets::Draft &ManagedPanelWidgets::draft()
{
    return m_drafts[m_target];
}

const Plasma::Containment *ManagedPanelWidgets::panelForTarget() const
{
    return m_corona->managedPanel(panelRoles[m_target]);
}

QVariantList ManagedPanelWidgets::widgets() const
{
    auto *panel = panelForTarget();
    if (!panel) {
        return {};
    }
    auto applets = panel->applets();
    const auto order = panel->config().group(u"General"_s).readEntry("AppletOrder", QString()).split(u';');
    std::ranges::stable_sort(applets, [&order](const Plasma::Applet *left, const Plasma::Applet *right) {
        const auto index = [&order](const Plasma::Applet *applet) {
            const auto index = order.indexOf(QString::number(applet->id()));
            return index < 0 ? order.size() : index;
        };
        return index(left) < index(right);
    });

    QVariantList result;
    const auto &draft = m_drafts[m_target];
    for (const auto *applet : applets) {
        if (applet->destroyed()) {
            continue;
        }
        auto item = widgetInfo(applet->pluginMetaData());
        item.insert(u"id"_s, applet->id());
        item.insert(u"locked"_s, Chengyu::isProtectedPanelApplet(panelRoles[m_target], applet->pluginMetaData().pluginId()));
        item.insert(u"removed"_s, draft.removed.contains(applet->id()));
        item.insert(u"pendingIndex"_s, -1);
        result.append(item);
    }
    for (int i = 0; i < draft.added.size(); ++i) {
        const auto plugin = std::ranges::find(m_plugins, draft.added[i], &KPluginMetaData::pluginId);
        if (plugin != m_plugins.end()) {
            auto item = widgetInfo(*plugin);
            item.insert(u"pendingIndex"_s, i);
            result.append(item);
        }
    }
    return result;
}

QVariantList ManagedPanelWidgets::catalog() const
{
    QVariantList result;
    for (const auto &plugin : m_plugins) {
        if (!Chengyu::isProtectedPanelApplet(PanelRole::TopBar, plugin.pluginId())) {
            result.append(widgetInfo(plugin));
        }
    }
    return result;
}

bool ManagedPanelWidgets::dirty() const
{
    return std::ranges::any_of(m_drafts, [](const Draft &draft) {
        return !draft.removed.isEmpty() || !draft.added.isEmpty();
    });
}

QString ManagedPanelWidgets::error() const
{
    return m_error;
}

bool ManagedPanelWidgets::chinese() const
{
    return QLocale().language() == QLocale::Chinese;
}

void ManagedPanelWidgets::add(const QString &plugin)
{
    const auto items = catalog();
    if (visible() && std::ranges::any_of(items, [&plugin](const QVariant &item) { return item.toMap().value(u"plugin"_s) == plugin; })) {
        draft().added.append(plugin);
        m_error.clear();
        Q_EMIT changed();
    }
}

void ManagedPanelWidgets::remove(uint id)
{
    if (const auto *panel = panelForTarget(); visible() && panel) {
        for (const auto *applet : panel->applets()) {
            if (applet->id() == id && !Chengyu::isProtectedPanelApplet(panelRoles[m_target], applet->pluginMetaData().pluginId())) {
                draft().removed.insert(id);
                m_error.clear();
                Q_EMIT changed();
                return;
            }
        }
    }
}

void ManagedPanelWidgets::undoRemove(uint id)
{
    if (draft().removed.remove(id)) {
        Q_EMIT changed();
    }
}

void ManagedPanelWidgets::undoAdd(int index)
{
    if (index >= 0 && index < draft().added.size()) {
        draft().added.removeAt(index);
        Q_EMIT changed();
    }
}

QVariantMap ManagedPanelWidgets::preview(const Plasma::Containment *panel) const
{
    auto role = std::ranges::find(panelRoles, Chengyu::panelRole(panel));
    if (!visible() || role == panelRoles.end()) {
        return {};
    }
    const auto index = std::distance(panelRoles.begin(), role);
    QVariantList removed;
    for (const auto id : m_drafts[index].removed) {
        removed.append(id);
    }
    QVariantList added;
    for (const auto &id : m_drafts[index].added) {
        const auto plugin = std::ranges::find(m_plugins, id, &KPluginMetaData::pluginId);
        if (plugin != m_plugins.end()) {
            added.append(widgetInfo(*plugin));
        }
    }
    return {{u"selected"_s, index == m_target}, {u"removed"_s, removed}, {u"added"_s, added}};
}

bool ManagedPanelWidgets::apply()
{
    if (!visible() || m_corona->immutability() != Plasma::Types::Mutable) {
        return false;
    }

    QList<Plasma::Applet *> added;
    QList<Plasma::Applet *> removed;
    for (std::size_t i = 0; i < panelRoles.size(); ++i) {
        auto *panel = m_corona->managedPanel(panelRoles[i]);
        if (!panel) {
            continue;
        }
        const auto &draft = m_drafts[i];
        for (auto *applet : panel->applets()) {
            if (draft.removed.contains(applet->id()) && !Chengyu::isProtectedPanelApplet(panelRoles[i], applet->pluginMetaData().pluginId())) {
                removed.append(applet);
            }
        }
        for (const auto &plugin : draft.added) {
            auto *applet = panel->createApplet(plugin);
            if (!applet || !applet->pluginMetaData().isValid() || applet->failedToLaunch()) {
                if (applet) {
                    applet->destroy();
                }
                for (auto *created : std::as_const(added)) {
                    created->destroy();
                }
                m_error = chinese() ? u"添加失败。请撤销该小部件后重试。"_s : u"Could not add a widget. Undo that addition and try again."_s;
                Q_EMIT changed();
                return false;
            }
            added.append(applet);
        }
    }
    for (auto *applet : std::as_const(removed)) {
        applet->destroy();
    }
    // Let the panel persist its new applet order after its delegates update.
    QMetaObject::invokeMethod(m_corona, [corona = m_corona] { corona->requireConfigSync(); }, Qt::QueuedConnection);
    close();
    return true;
}
