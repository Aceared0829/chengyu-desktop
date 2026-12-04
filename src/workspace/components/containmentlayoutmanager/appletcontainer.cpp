/*
    SPDX-FileCopyrightText: 2019 Marco Martin <mart@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "appletcontainer.h"
#include "containmentlayoutmanager_debug.h"

#include <KConfigPropertyMap>
#include <KGlobalAccel>
#include <KPackage/Package>
#include <QJSValue>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QScopedValueRollback>
#include <utility>

#include <Plasma/Applet>
#include <Plasma/Containment>
#include <Plasma/Corona>
#include <Plasma/Theme>
#include <PlasmaQuick/AppletQuickItem>
#include <PlasmaQuick/ConfigView>
#include <plasmaquick/appletquickitem.h>

AppletContainer::AppletContainer(QQuickItem *parent)
    : ItemContainer(parent)
{
    connect(this, &AppletContainer::contentItemChanged, this, [this]() {
        if (m_appletItem) {
            finishDesktopWidgetConfiguration(false);
            disconnect(m_appletItem->applet(), nullptr, this, nullptr);
        }
        m_appletItem = qobject_cast<PlasmaQuick::AppletQuickItem *>(contentItem());
        m_backgroundPreview.reset();
        if (m_appletItem) {
            connect(m_appletItem->applet(), &Plasma::Applet::effectiveBackgroundHintsChanged, this, &AppletContainer::displayBackgroundHintsChanged);
            connect(m_appletItem->applet(), &Plasma::Applet::backgroundHintsChanged, this, &AppletContainer::displayBackgroundHintsChanged);
            connect(m_appletItem->applet(), &Plasma::Applet::immutabilityChanged, this, [this]() {
                if (layout() && layout()->desktopWidgetEditing()) {
                    layout()->setDesktopWidgetEditing(false);
                }
            });
        }

        connectBusyIndicator();
        connectConfigurationRequired();

        Q_EMIT appletChanged();
        Q_EMIT displayBackgroundHintsChanged();
    });
}

AppletContainer::~AppletContainer()
{
    finishDesktopWidgetConfiguration(false);
}

void AppletContainer::componentComplete()
{
    connectBusyIndicator();
    connectConfigurationRequired();
    ItemContainer::componentComplete();
}

PlasmaQuick::AppletQuickItem *AppletContainer::applet()
{
    return m_appletItem;
}

bool AppletContainer::isDesktopWidgetMutable() const
{
    const auto *applet = m_appletItem ? m_appletItem->applet() : nullptr;
    return applet && applet->immutability() == Plasma::Types::Mutable;
}

Plasma::Types::BackgroundHints AppletContainer::displayBackgroundHints() const
{
    if (!m_appletItem) {
        return {};
    }
    const auto *applet = m_appletItem->applet();
    if (m_backgroundPreview && (applet->backgroundHints() & Plasma::Types::ConfigurableBackground)) {
        return *m_backgroundPreview;
    }
    return applet->effectiveBackgroundHints();
}

void AppletContainer::setBackgroundVisible(bool visible)
{
    if (!m_appletItem) {
        return;
    }
    auto *applet = m_appletItem->applet();
    const auto requested = applet->backgroundHints();
    if (!(requested & Plasma::Types::ConfigurableBackground)) {
        return;
    }

    const auto backgrounds = Plasma::Types::StandardBackground | Plasma::Types::TranslucentBackground;
    const auto applicable = visible ? backgrounds : Plasma::Types::BackgroundFlags(Plasma::Types::ShadowBackground);
    const auto hints = (requested & applicable) ? requested : (visible ? Plasma::Types::StandardBackground : Plasma::Types::ShadowBackground);
    if (layout() && layout()->desktopWidgetEditing()) {
        if (!isDesktopWidgetMutable()) {
            return;
        }
        if (visible == bool(applet->effectiveBackgroundHints() & backgrounds)) {
            m_backgroundPreview.reset();
        } else {
            // Plasma persists the enum by name. Store a render hint without
            // the applet's ConfigurableBackground capability flag.
            m_backgroundPreview = visible
                ? ((hints & Plasma::Types::TranslucentBackground) ? Plasma::Types::TranslucentBackground : Plasma::Types::StandardBackground)
                : Plasma::Types::ShadowBackground;
        }
        Q_EMIT displayBackgroundHintsChanged();
    } else {
        applet->setUserBackgroundHints(hints);
    }
}

void AppletContainer::finishBackgroundPreview(bool apply)
{
    if (!m_backgroundPreview) {
        return;
    }
    auto *applet = m_appletItem ? m_appletItem->applet() : nullptr;
    const bool applied = apply && isDesktopWidgetMutable() && (applet->backgroundHints() & Plasma::Types::ConfigurableBackground);
    if (applied) {
        applet->setUserBackgroundHints(*m_backgroundPreview);
    }
    m_backgroundPreview.reset();
    Q_EMIT displayBackgroundHintsChanged();
}

QQuickItem *AppletContainer::attachDesktopWidgetConfiguration(QQuickItem *host)
{
    auto *applet = m_appletItem ? m_appletItem->applet() : nullptr;
    if (m_finishingDesktopWidgetConfiguration || !host || !layout() || !layout()->desktopWidgetEditing() || !isDesktopWidgetMutable()
        || !applet->pluginMetaData().isValid() || !applet->containment() || !applet->containment()->corona()) {
        return nullptr;
    }
    if (!m_desktopWidgetConfigItem) {
        // Use the native applet context and model, without loading or showing
        // the configuration window or triggering its geometry persistence.
        auto *view = new PlasmaQuick::ConfigView(applet);
        view->QObject::setParent(this);
        view->rootContext()->setContextProperty(QStringLiteral("chengyuPlasmaTheme"), Plasma::Theme().themeName());
        const QUrl configUrl = applet->containment()->corona()->kPackage().fileUrl("appletconfigurationui");
        QQmlComponent component(view->engine(), configUrl.resolved(QUrl(QStringLiteral("DesktopWidgetConfiguration.qml"))));
        auto *object = component.createWithInitialProperties({{QStringLiteral("widgetContainer"), QVariant::fromValue(this)}}, view->rootContext());
        auto *configItem = qobject_cast<QQuickItem *>(object);
        if (!configItem) {
            qCWarning(CONTAINMENTLAYOUTMANAGER_DEBUG) << "Could not embed widget configuration" << component.errors();
            delete object;
            delete view;
            return nullptr;
        }
        configItem->setParent(view);
        QQmlEngine::setObjectOwnership(configItem, QQmlEngine::CppOwnership);
        m_desktopWidgetConfigView = view;
        m_desktopWidgetConfigItem = configItem;
    }

    applet->setUserConfiguring(true);
    m_desktopWidgetConfigItem->setParentItem(host);
    m_desktopWidgetConfigItem->setVisible(true);
    return m_desktopWidgetConfigItem;
}

void AppletContainer::detachDesktopWidgetConfiguration()
{
    if (m_desktopWidgetConfigItem && m_desktopWidgetConfigItem->parentItem()) {
        m_desktopWidgetConfigItem->setVisible(false);
        m_desktopWidgetConfigItem->setParentItem(nullptr);
        if (m_desktopWidgetConfigView && m_desktopWidgetConfigView->applet()) {
            m_desktopWidgetConfigView->applet()->setUserConfiguring(false);
        }
    }
}

QQuickItem *AppletContainer::createDesktopWidgetConfigurationPage(QQmlComponent *component, QQuickItem *host, const QVariantMap &properties)
{
    if (!component || !component->isReady() || !host) {
        return nullptr;
    }
    auto *object = component->beginCreate(qmlContext(host));
    if (!object) {
        return nullptr;
    }
    auto *page = qobject_cast<QQuickItem *>(object);
    if (page) {
        QVariantMap initialProperties;
        for (auto it = properties.cbegin(); it != properties.cend(); ++it) {
            if (page->metaObject()->indexOfProperty(it.key().toUtf8().constData()) >= 0) {
                initialProperties.insert(it.key(), it.value());
            }
        }
        page->setParent(host);
        page->setParentItem(host);
        page->setVisible(false);
        component->setInitialProperties(page, initialProperties);
    }
    component->completeCreate();
    if (!page || component->isError()) {
        qCWarning(CONTAINMENTLAYOUTMANAGER_DEBUG) << "Could not create a widget configuration page" << component->errors();
        delete object;
        return nullptr;
    }
    return page;
}

void AppletContainer::previewDesktopWidgetSettings(const QVariantMap &values)
{
    auto *applet = m_appletItem ? m_appletItem->applet() : nullptr;
    if (m_finishingDesktopWidgetConfiguration || !isDesktopWidgetMutable() || !layout() || !layout()->desktopWidgetEditing()
        || m_appletItem->metaObject()->indexOfProperty("desktopWidgetSettingsPreview") < 0) {
        return;
    }
    const auto opts = m_appletItem->property("desktopWidgetLivePreviewKeys");
    const auto keys = opts.metaType() == QMetaType::fromType<QJSValue>() ? opts.value<QJSValue>().toVariant().toList() : opts.toList();
    QVariantMap preview;
    if (auto *config = applet->configuration()) {
        for (const auto &key : keys) {
            const auto name = key.toString();
            if (values.contains(name) && config->contains(name) && !config->isImmutable(name)) {
                preview.insert(name, values.value(name));
            }
        }
    }
    if (preview != m_desktopWidgetSettingsPreview) {
        m_desktopWidgetSettingsPreview = preview;
        m_appletItem->setProperty("desktopWidgetSettingsPreview", preview);
    }
}

bool AppletContainer::applyDesktopWidgetConfigurationHooks()
{
    if (!m_desktopWidgetConfigItem) {
        return true;
    }
    if (!isDesktopWidgetMutable()) {
        return false;
    }
    QVariant accepted;
    return QMetaObject::invokeMethod(m_desktopWidgetConfigItem, "applyEmbeddedPageHooks", Q_RETURN_ARG(QVariant, accepted)) && accepted.toBool();
}

bool AppletContainer::desktopWidgetShortcutAvailable(const QKeySequence &shortcut) const
{
    const auto *applet = m_appletItem ? m_appletItem->applet() : nullptr;
    return applet && (shortcut.isEmpty() || shortcut == applet->globalShortcut() || KGlobalAccel::isGlobalShortcutAvailable(shortcut));
}

QKeySequence AppletContainer::desktopWidgetShortcutDraft() const
{
    QVariant shortcut;
    if (m_desktopWidgetConfigItem) {
        QMetaObject::invokeMethod(m_desktopWidgetConfigItem, "embeddedShortcutDraft", Q_RETURN_ARG(QVariant, shortcut));
    }
    return shortcut.value<QKeySequence>();
}

void AppletContainer::rejectDesktopWidgetShortcut()
{
    if (m_desktopWidgetConfigItem) {
        QMetaObject::invokeMethod(m_desktopWidgetConfigItem, "rejectEmbeddedShortcut");
    }
}

bool AppletContainer::validateDesktopWidgetConfiguration()
{
    const auto shortcut = desktopWidgetShortcutDraft();
    if (shortcut.isEmpty() || desktopWidgetShortcutAvailable(shortcut)) {
        return true;
    }
    rejectDesktopWidgetShortcut();
    return false;
}

bool AppletContainer::commitDesktopWidgetConfiguration()
{
    if (!m_desktopWidgetConfigItem) {
        return true;
    }
    if (!isDesktopWidgetMutable()) {
        return false;
    }
    QVariant accepted;
    return QMetaObject::invokeMethod(m_desktopWidgetConfigItem, "commitEmbeddedApply", Q_RETURN_ARG(QVariant, accepted)) && accepted.toBool();
}

void AppletContainer::finishDesktopWidgetConfiguration(bool apply)
{
    if (m_finishingDesktopWidgetConfiguration) {
        return;
    }
    const QScopedValueRollback finishing(m_finishingDesktopWidgetConfiguration, true);
    const auto appletItem = m_appletItem;
    const auto item = std::exchange(m_desktopWidgetConfigItem, {});
    const auto view = std::exchange(m_desktopWidgetConfigView, {});
    if (item && !apply) {
        QMetaObject::invokeMethod(item, "discardEmbeddedPreview");
    }
    if (item) {
        item->setVisible(false);
        item->setParentItem(nullptr);
    }
    delete item.data();
    delete view.data();
    if (!m_desktopWidgetSettingsPreview.isEmpty()) {
        m_desktopWidgetSettingsPreview.clear();
        if (appletItem) {
            appletItem->setProperty("desktopWidgetSettingsPreview", m_desktopWidgetSettingsPreview);
        }
    }
}

QQmlComponent *AppletContainer::busyIndicatorComponent() const
{
    return m_busyIndicatorComponent;
}

void AppletContainer::setBusyIndicatorComponent(QQmlComponent *component)
{
    if (m_busyIndicatorComponent == component) {
        return;
    }

    m_busyIndicatorComponent = component;

    if (m_busyIndicatorItem) {
        m_busyIndicatorItem->deleteLater();
        m_busyIndicatorItem = nullptr;
    }

    Q_EMIT busyIndicatorComponentChanged();
}

void AppletContainer::connectBusyIndicator()
{
    if (m_appletItem && !m_busyIndicatorItem) {
        Q_ASSERT(m_appletItem->applet());

        auto onBusyChanged = [this]() {
            if (!m_busyIndicatorComponent || !m_appletItem->applet()->isBusy() || m_busyIndicatorItem) {
                return;
            }

            QQmlContext *context = QQmlEngine::contextForObject(this);
            Q_ASSERT(context);
            QObject *instance = m_busyIndicatorComponent->beginCreate(context);
            m_busyIndicatorItem = qobject_cast<QQuickItem *>(instance);

            if (!m_busyIndicatorItem) {
                qCWarning(CONTAINMENTLAYOUTMANAGER_DEBUG) << "Error: busyIndicatorComponent not of Item type";
                if (instance) {
                    instance->deleteLater();
                }
                return;
            }

            m_busyIndicatorItem->setParent(this);
            m_busyIndicatorItem->setParentItem(this);
            m_busyIndicatorItem->setZ(999);
            m_busyIndicatorComponent->completeCreate();
        };
        connect(m_appletItem->applet(), &Plasma::Applet::busyChanged, this, onBusyChanged);
        onBusyChanged();
    }
}

QQmlComponent *AppletContainer::configurationRequiredComponent() const
{
    return m_configurationRequiredComponent;
}

void AppletContainer::setConfigurationRequiredComponent(QQmlComponent *component)
{
    if (m_configurationRequiredComponent == component) {
        return;
    }

    m_configurationRequiredComponent = component;

    if (m_configurationRequiredItem) {
        m_configurationRequiredItem->deleteLater();
        m_configurationRequiredItem = nullptr;
    }

    Q_EMIT configurationRequiredComponentChanged();
}

void AppletContainer::connectConfigurationRequired()
{
    if (m_appletItem && !m_configurationRequiredItem) {
        Q_ASSERT(m_appletItem->applet());

        auto syncConfigRequired = [this]() {
            if (!m_configurationRequiredComponent || !m_appletItem->applet()->configurationRequired() || m_configurationRequiredItem) {
                return;
            }

            QQmlContext *context = QQmlEngine::contextForObject(this);
            Q_ASSERT(context);
            QObject *instance = m_configurationRequiredComponent->beginCreate(context);
            m_configurationRequiredItem = qobject_cast<QQuickItem *>(instance);

            if (!m_configurationRequiredItem) {
                qCWarning(CONTAINMENTLAYOUTMANAGER_DEBUG) << "Error: configurationRequiredComponent not of Item type";
                if (instance) {
                    instance->deleteLater();
                }
                return;
            }

            m_configurationRequiredItem->setParent(this);
            m_configurationRequiredItem->setParentItem(this);
            m_configurationRequiredItem->setZ(998);
            m_configurationRequiredComponent->completeCreate();
        };

        connect(m_appletItem->applet(), &Plasma::Applet::configurationRequiredChanged, this, syncConfigRequired);

        if (m_appletItem->applet()->configurationRequired()) {
            syncConfigRequired();
        }
    }
}

#include "moc_appletcontainer.cpp"
