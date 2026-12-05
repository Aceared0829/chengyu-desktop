/*
    SPDX-FileCopyrightText: 2019 Marco Martin <mart@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#pragma once

#include "itemcontainer.h"

#include <Plasma/Plasma>
#include <QKeySequence>
#include <QPointer>
#include <QQmlParserStatus>
#include <QVariant>
#include <functional>
#include <memory>
#include <optional>

namespace PlasmaQuick
{
class AppletQuickItem;
class ConfigView;
}

class AppletContainer : public ItemContainer
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)

    Q_PROPERTY(PlasmaQuick::AppletQuickItem *applet READ applet NOTIFY appletChanged)
    Q_PROPERTY(Plasma::Types::BackgroundHints displayBackgroundHints READ displayBackgroundHints NOTIFY displayBackgroundHintsChanged)

    Q_PROPERTY(QQmlComponent *busyIndicatorComponent READ busyIndicatorComponent WRITE setBusyIndicatorComponent NOTIFY busyIndicatorComponentChanged)

    Q_PROPERTY(QQmlComponent *configurationRequiredComponent READ configurationRequiredComponent WRITE setConfigurationRequiredComponent NOTIFY
                   configurationRequiredComponentChanged)

public:
    AppletContainer(QQuickItem *parent = nullptr);
    ~AppletContainer();

    PlasmaQuick::AppletQuickItem *applet(); // TODO: appletItem()?
    bool isDesktopWidgetMutable() const;
    Plasma::Types::BackgroundHints displayBackgroundHints() const;
    Q_INVOKABLE void setBackgroundVisible(bool visible);
    void finishBackgroundPreview(bool apply);
    Q_INVOKABLE QQuickItem *attachDesktopWidgetConfiguration(QQuickItem *host);
    Q_INVOKABLE void detachDesktopWidgetConfiguration();
    Q_INVOKABLE bool ownsDesktopWidgetConfiguration(QQuickItem *owner) const;
    Q_INVOKABLE QQuickItem *createDesktopWidgetConfigurationPage(QQuickItem *owner, QQmlComponent *component, QQuickItem *host, const QVariantMap &properties);
    Q_INVOKABLE void previewDesktopWidgetSettings(QQuickItem *owner, const QVariantMap &values);
    Q_INVOKABLE void desktopWidgetSettingsChanged(QQuickItem *owner);
    bool hasDesktopWidgetSettingsChanges();
    Q_INVOKABLE bool desktopWidgetShortcutAvailable(const QKeySequence &shortcut) const;
    std::optional<QKeySequence> desktopWidgetShortcutDraft() const;
    void rejectDesktopWidgetShortcut();
    bool stageDesktopWidgetConfiguration();
    bool validateDesktopWidgetConfiguration();
    bool applyDesktopWidgetConfigurationHooks();
    bool commitDesktopWidgetConfiguration();
    bool rebaseDesktopWidgetConfiguration();
    void finishDesktopWidgetConfiguration(bool apply);

    QQmlComponent *busyIndicatorComponent() const;
    void setBusyIndicatorComponent(QQmlComponent *comp);

    QQmlComponent *configurationRequiredComponent() const;
    void setConfigurationRequiredComponent(QQmlComponent *comp);

protected:
    void componentComplete() override;

Q_SIGNALS:
    void appletChanged();
    void displayBackgroundHintsChanged();
    void busyIndicatorComponentChanged();
    void configurationRequiredComponentChanged();

private:
    void connectBusyIndicator();
    void connectConfigurationRequired();
    auto guardDesktopWidgetConfigurationOperation();
    bool invokeDesktopWidgetConfigurationSave(const char *method);

    QPointer<PlasmaQuick::AppletQuickItem> m_appletItem;
    QPointer<PlasmaQuick::ConfigView> m_desktopWidgetConfigView;
    QPointer<QQuickItem> m_desktopWidgetConfigItem;
    std::optional<Plasma::Types::BackgroundHints> m_backgroundPreview;
    QVariantMap m_desktopWidgetSettingsPreview;
    std::shared_ptr<QList<std::function<void()>>> m_desktopWidgetConfigurationOperation;
    bool m_finishingDesktopWidgetConfiguration = false;
    QPointer<QQmlComponent> m_busyIndicatorComponent;
    QQuickItem *m_busyIndicatorItem = nullptr;
    QPointer<QQmlComponent> m_configurationRequiredComponent;
    QQuickItem *m_configurationRequiredItem = nullptr;
};
