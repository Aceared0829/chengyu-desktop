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
#include <QScopeGuard>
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
        if (layout()) {
            Q_EMIT layout()->desktopWidgetDraftChanged();
        }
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

auto AppletContainer::guardDesktopWidgetConfigurationOperation()
{
    const bool outermost = !m_desktopWidgetConfigurationOperation;
    if (outermost) {
        m_desktopWidgetConfigurationOperation = std::make_shared<QList<std::function<void()>>>();
    }
    return qScopeGuard([self = QPointer(this), operation = m_desktopWidgetConfigurationOperation, outermost]() {
        if (!outermost) {
            return;
        }
        if (self) {
            self->m_desktopWidgetConfigurationOperation.reset();
        }
        for (const auto &release : *operation) {
            release();
        }
    });
}

QQuickItem *AppletContainer::attachDesktopWidgetConfiguration(QQuickItem *host)
{
    const QPointer self(this);
    const auto source = m_appletItem;
    const QPointer<Plasma::Applet> applet = source ? source->applet() : nullptr;
    const QPointer draft(layout());
    const QPointer target(host);
    const auto isCurrent = [&]() {
        return self && source && applet && draft && target && self->m_appletItem == source && self->layout() == draft && draft->desktopWidgetEditing()
            && draft->selectedDesktopWidget() == self && self->isDesktopWidgetMutable() && !self->m_finishingDesktopWidgetConfiguration;
    };
    if (m_desktopWidgetConfigurationOperation || !isCurrent() || !applet->pluginMetaData().isValid() || !applet->containment()
        || !applet->containment()->corona()) {
        return nullptr;
    }
    const auto operation = guardDesktopWidgetConfigurationOperation();

    if (!m_desktopWidgetConfigItem) {
        if (m_desktopWidgetConfigView) {
            finishDesktopWidgetConfiguration(false);
            if (!isCurrent()) {
                return nullptr;
            }
        }
        // Use the native applet context and model, without loading or showing
        // the configuration window or triggering its geometry persistence.
        const QUrl configUrl = applet->containment()->corona()->kPackage().fileUrl("appletconfigurationui");
        const QPointer view(new PlasmaQuick::ConfigView(applet));
        auto destroyView = qScopeGuard([view]() {
            delete view.data();
        });
        if (!isCurrent()) {
            return nullptr;
        }
        view->rootContext()->setContextProperty(QStringLiteral("chengyuPlasmaTheme"), Plasma::Theme().themeName());
        if (!isCurrent() || !view) {
            return nullptr;
        }
        QQmlComponent component(view->engine(), configUrl.resolved(QUrl(QStringLiteral("DesktopWidgetConfiguration.qml"))));
        if (!isCurrent() || !view) {
            return nullptr;
        }
        const QPointer object(
            component.createWithInitialProperties({{QStringLiteral("widgetContainer"), QVariant::fromValue(self.data())}}, view->rootContext()));
        auto destroyObject = qScopeGuard([object]() {
            delete object.data();
        });
        const QPointer configItem(qobject_cast<QQuickItem *>(object.data()));
        if (!configItem) {
            qCWarning(CONTAINMENTLAYOUTMANAGER_DEBUG) << "Could not embed widget configuration" << component.errors();
            return nullptr;
        }
        if (!isCurrent() || !view) {
            return nullptr;
        }
        QQmlEngine::setObjectOwnership(object, QQmlEngine::CppOwnership);
        object->setParent(view);
        if (!isCurrent() || !view || !configItem) {
            return nullptr;
        }
        m_desktopWidgetConfigView = view;
        m_desktopWidgetConfigItem = configItem;
        destroyObject.dismiss();
        destroyView.dismiss();
    }

    const auto view = m_desktopWidgetConfigView;
    const auto item = m_desktopWidgetConfigItem;
    const auto canMount = [&]() {
        return isCurrent() && view && item && self->m_desktopWidgetConfigView == view && self->m_desktopWidgetConfigItem == item;
    };
    if (!canMount()) {
        return nullptr;
    }
    applet->setUserConfiguring(true);
    if (!canMount()) {
        return nullptr;
    }
    item->setParentItem(target);
    if (!canMount()) {
        return nullptr;
    }
    item->setVisible(true);
    if (!canMount()) {
        return nullptr;
    }
    QMetaObject::invokeMethod(
        item,
        [self, item] {
            if (self && self->ownsDesktopWidgetConfiguration(item)) {
                const auto opening = self->guardDesktopWidgetConfigurationOperation();
                QMetaObject::invokeMethod(item, "refreshCategories");
            }
        },
        Qt::QueuedConnection);
    return item.data();
}

void AppletContainer::detachDesktopWidgetConfiguration()
{
    const auto item = m_desktopWidgetConfigItem;
    const auto view = m_desktopWidgetConfigView;
    if (m_desktopWidgetConfigurationOperation || !item || !view || !item->parentItem()) {
        return;
    }
    const QPointer self(this);
    const QPointer applet(view->applet());
    const auto isCurrent = [&]() {
        return self && item && view && self->m_desktopWidgetConfigItem == item && self->m_desktopWidgetConfigView == view;
    };
    const auto operation = guardDesktopWidgetConfigurationOperation();
    item->setVisible(false);
    if (!isCurrent()) {
        return;
    }
    item->setParentItem(nullptr);
    if (isCurrent() && applet) {
        applet->setUserConfiguring(false);
    }
}

bool AppletContainer::ownsDesktopWidgetConfiguration(QQuickItem *owner) const
{
    return owner && owner == m_desktopWidgetConfigItem && !m_finishingDesktopWidgetConfiguration && layout() && layout()->desktopWidgetEditing()
        && isDesktopWidgetMutable();
}

QQuickItem *AppletContainer::createDesktopWidgetConfigurationPage(QQuickItem *owner, QQmlComponent *component, QQuickItem *host, const QVariantMap &properties)
{
    const QPointer self(this);
    const QPointer root(owner);
    const QPointer definition(component);
    const QPointer target(host);
    const auto isCurrent = [&]() {
        return self && root && definition && target && self->ownsDesktopWidgetConfiguration(root) && root->isAncestorOf(target);
    };
    if (!isCurrent() || !definition->isReady()) {
        return nullptr;
    }
    const auto operation = guardDesktopWidgetConfigurationOperation();
    const QPointer object(definition->beginCreate(qmlContext(target)));
    if (!object) {
        return nullptr;
    }
    auto destroyObject = qScopeGuard([object]() {
        delete object.data();
    });
    const QPointer page(qobject_cast<QQuickItem *>(object.data()));
    if (page && isCurrent()) {
        QVariantMap initialProperties;
        for (auto it = properties.cbegin(); it != properties.cend(); ++it) {
            if (page->metaObject()->indexOfProperty(it.key().toUtf8().constData()) >= 0) {
                initialProperties.insert(it.key(), it.value());
            }
        }
        QQmlEngine::setObjectOwnership(page, QQmlEngine::CppOwnership);
        page->setVisible(false);
        if (page && isCurrent()) {
            page->setParent(target);
        }
        if (page && isCurrent()) {
            page->setParentItem(target);
        }
        if (page && isCurrent()) {
            definition->setInitialProperties(page, initialProperties);
        }
    }
    if (definition) {
        definition->completeCreate();
    }
    if (!isCurrent()) {
        return nullptr;
    }
    if (!page || definition->isError()) {
        qCWarning(CONTAINMENTLAYOUTMANAGER_DEBUG) << "Could not create a widget configuration page" << definition->errors();
        return nullptr;
    }
    destroyObject.dismiss();
    return page.data();
}

void AppletContainer::previewDesktopWidgetSettings(QQuickItem *owner, const QVariantMap &values)
{
    if (!ownsDesktopWidgetConfiguration(owner) || m_appletItem->metaObject()->indexOfProperty("desktopWidgetSettingsPreview") < 0) {
        return;
    }
    const QPointer self(this);
    const QPointer root(owner);
    const auto source = m_appletItem;
    const auto operation = guardDesktopWidgetConfigurationOperation();
    const auto isCurrent = [&]() {
        return self && root && source && self->m_appletItem == source && self->ownsDesktopWidgetConfiguration(root);
    };
    const auto opts = source->property("desktopWidgetLivePreviewKeys");
    const auto keys = opts.metaType() == QMetaType::fromType<QJSValue>() ? opts.value<QJSValue>().toVariant().toList() : opts.toList();
    if (!isCurrent()) {
        return;
    }
    QVariantMap preview;
    if (auto *config = source->applet()->configuration()) {
        for (const auto &key : keys) {
            const auto name = key.toString();
            if (values.contains(name) && config->contains(name) && !config->isImmutable(name)) {
                preview.insert(name, values.value(name));
            }
        }
    }
    if (isCurrent() && preview != self->m_desktopWidgetSettingsPreview) {
        self->m_desktopWidgetSettingsPreview = preview;
        source->setProperty("desktopWidgetSettingsPreview", preview);
    }
}

void AppletContainer::desktopWidgetSettingsChanged(QQuickItem *owner)
{
    if (ownsDesktopWidgetConfiguration(owner)) {
        Q_EMIT layout()->desktopWidgetDraftChanged();
    }
}

bool AppletContainer::hasDesktopWidgetSettingsChanges()
{
    if (m_backgroundPreview) {
        return true;
    }
    if (!ownsDesktopWidgetConfiguration(m_desktopWidgetConfigItem)) {
        return false;
    }
    const auto operation = guardDesktopWidgetConfigurationOperation();
    QVariant dirty;
    return QMetaObject::invokeMethod(m_desktopWidgetConfigItem, "hasEmbeddedChanges", Q_RETURN_ARG(QVariant, dirty)) && dirty.toBool();
}

bool AppletContainer::stageDesktopWidgetConfiguration()
{
    return invokeDesktopWidgetConfigurationSave("stageEmbeddedPreview");
}

bool AppletContainer::invokeDesktopWidgetConfigurationSave(const char *method)
{
    if (!m_desktopWidgetConfigItem) {
        return true;
    }
    if (!ownsDesktopWidgetConfiguration(m_desktopWidgetConfigItem)) {
        return false;
    }
    const auto operation = guardDesktopWidgetConfigurationOperation();
    QVariant accepted;
    return QMetaObject::invokeMethod(m_desktopWidgetConfigItem, method, Q_RETURN_ARG(QVariant, accepted)) && accepted.toBool();
}

bool AppletContainer::desktopWidgetShortcutAvailable(const QKeySequence &shortcut) const
{
    const auto *applet = m_appletItem ? m_appletItem->applet() : nullptr;
    return applet && (shortcut.isEmpty() || shortcut == applet->globalShortcut() || KGlobalAccel::isGlobalShortcutAvailable(shortcut));
}

std::optional<QKeySequence> AppletContainer::desktopWidgetShortcutDraft() const
{
    QVariant shortcut;
    if (m_desktopWidgetConfigItem) {
        QMetaObject::invokeMethod(m_desktopWidgetConfigItem, "embeddedShortcutDraft", Q_RETURN_ARG(QVariant, shortcut));
    }
    if (shortcut.canConvert<QKeySequence>()) {
        return shortcut.value<QKeySequence>();
    }
    return std::nullopt;
}

void AppletContainer::rejectDesktopWidgetShortcut()
{
    if (m_desktopWidgetConfigItem) {
        QMetaObject::invokeMethod(m_desktopWidgetConfigItem, "rejectEmbeddedShortcut");
    }
}

bool AppletContainer::validateDesktopWidgetConfiguration()
{
    return invokeDesktopWidgetConfigurationSave("validateEmbeddedApply");
}

bool AppletContainer::applyDesktopWidgetConfigurationHooks()
{
    return invokeDesktopWidgetConfigurationSave("applyEmbeddedPageHooks");
}

bool AppletContainer::commitDesktopWidgetConfiguration()
{
    return invokeDesktopWidgetConfigurationSave("commitEmbeddedApply");
}

bool AppletContainer::rebaseDesktopWidgetConfiguration()
{
    return invokeDesktopWidgetConfigurationSave("rebaseEmbeddedApply");
}

void AppletContainer::finishDesktopWidgetConfiguration(bool apply)
{
    if (m_finishingDesktopWidgetConfiguration) {
        return;
    }
    const QPointer self(this);
    m_finishingDesktopWidgetConfiguration = true;
    const auto finishing = qScopeGuard([self]() {
        if (self) {
            self->m_finishingDesktopWidgetConfiguration = false;
        }
    });
    const auto appletItem = m_appletItem;
    const auto item = std::exchange(m_desktopWidgetConfigItem, {});
    const auto view = std::exchange(m_desktopWidgetConfigView, {});
    const auto dispose = [self, item, view, apply]() {
        const QPointer applet(view ? view->applet() : nullptr);
        if (item && !apply) {
            QMetaObject::invokeMethod(item, "discardEmbeddedPreview");
        }
        if (item) {
            item->setVisible(false);
        }
        if (item) {
            item->setParentItem(nullptr);
        }
        if (item) {
            QMetaObject::invokeMethod(item, "endEmbeddedPreview");
        }
        delete item.data();
        delete view.data();
        if (self && applet && self->m_desktopWidgetConfigView && self->m_desktopWidgetConfigView->applet() == applet && self->m_desktopWidgetConfigItem
            && self->m_desktopWidgetConfigItem->parentItem()) {
            // A new draft attached while the old backend was waiting to be destroyed.
            applet->setUserConfiguring(true);
        }
    };
    if (m_desktopWidgetConfigurationOperation && view) {
        // A native callback may enter a nested event loop before returning.
        // Queue disposal only after every active configuration operation exits.
        m_desktopWidgetConfigurationOperation->append([view, dispose]() {
            if (view) {
                QMetaObject::invokeMethod(view, dispose, Qt::QueuedConnection);
            }
        });
    } else {
        dispose();
    }
    if (self && !self->m_desktopWidgetSettingsPreview.isEmpty()) {
        self->m_desktopWidgetSettingsPreview.clear();
        if (appletItem) {
            appletItem->setProperty("desktopWidgetSettingsPreview", QVariantMap{});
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
