/*
    SPDX-FileCopyrightText: 2019 Marco Martin <mart@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "systemmonitor.h"

#include <algorithm>
#include <optional>
#include <utility>

#include <QDebug>
#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>
#include <QJsonDocument>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QWindow>

#include <sensors/SensorQuery.h>
#include <systemstats/DBusInterface.h>

#include <KConfig>
#include <KConfigLoader>
#include <KConfigPropertyMap>
#include <KIO/ApplicationLauncherJob>
#include <KLocalizedString>
#include <KNotificationJobUiDelegate>
#include <KPackage/PackageLoader>
#include <KService>
#include <KSharedConfig>
#include <PlasmaQuick/PlasmaQuick>

using namespace Qt::StringLiterals;

namespace
{
struct ConfigEdit {
    QStringList groups;
    QString key;
    std::optional<QString> value;
};

void collectConfigEdits(const KConfigGroup &initial, const KConfigGroup &draft, const QStringList &groups, QList<ConfigEdit> &edits)
{
    const auto before = initial.entryMap();
    const auto after = draft.entryMap();
    for (auto entry = after.cbegin(); entry != after.cend(); ++entry) {
        if (!before.contains(entry.key()) || before.value(entry.key()) != entry.value()) {
            edits.append({groups, entry.key(), entry.value()});
        }
    }
    for (auto entry = before.cbegin(); entry != before.cend(); ++entry) {
        if (!after.contains(entry.key())) {
            edits.append({groups, entry.key(), std::nullopt});
        }
    }
    auto subgroups = initial.groupList() + draft.groupList();
    subgroups.removeDuplicates();
    for (const auto &group : std::as_const(subgroups)) {
        collectConfigEdits(initial.group(group), draft.group(group), groups + QStringList{group}, edits);
    }
}

KConfigGroup configGroup(KConfigGroup group, const QStringList &path)
{
    for (const auto &part : path) {
        group = group.group(part);
    }
    return group;
}

bool canWriteConfigEdits(const KConfigGroup &root, const QList<ConfigEdit> &edits)
{
    return std::ranges::none_of(edits, [&root](const ConfigEdit &edit) {
        const auto group = configGroup(root, edit.groups);
        return group.isImmutable() || group.isEntryImmutable(edit.key);
    });
}

void writeConfigEdits(const KConfigGroup &root, const QList<ConfigEdit> &edits)
{
    for (const auto &edit : edits) {
        auto group = configGroup(root, edit.groups);
        if (edit.value) {
            group.writeEntry(edit.key, *edit.value);
        } else {
            group.deleteEntry(edit.key);
        }
    }
}

QJsonArray configuredSensors(const KConfigGroup &sensors, const char *key)
{
    return QJsonDocument::fromJson(sensors.readEntry(key, QString()).toUtf8()).array();
}

void recoverUnresolvedSensors(KSysGuard::SensorFaceController *controller, bool preview)
{
    if (!controller) {
        return;
    }
    const auto group = controller->configGroup();
    const auto sensors = group.group(u"Sensors"_s);
    const bool unresolved = (controller->totalSensors().isEmpty() && !configuredSensors(sensors, "totalSensors").isEmpty())
        || (controller->highPrioritySensorIds().isEmpty() && !configuredSensors(sensors, "highPrioritySensorIds").isEmpty())
        || (controller->lowPrioritySensorIds().isEmpty() && !configuredSensors(sensors, "lowPrioritySensorIds").isEmpty());
    if (!unresolved || group.group(u"Appearance"_s).readEntry("chartFace", u"org.kde.ksysguard.textonly"_s) != controller->faceId()) {
        return;
    }
    // The native resolver has no public retry API. Keep this controller and
    // its face, and preserve live chart settings before its loader rereads.
    const QPointer alive(controller);
    if (preview && controller->faceConfiguration()) {
        controller->faceConfiguration()->writeConfig();
    }
    if (alive) {
        alive->reloadConfig();
    }
}
}

class SystemMonitor::DesktopWidgetPreview : public QObject
{
public:
    explicit DesktopWidgetPreview(const KConfigGroup &source)
    {
        if (!temporaryDir.isValid()) {
            return;
        }
        // KConfigLoader reopens a face's configuration by filename. A
        // private named config keeps every face on the same draft backend.
        config = KSharedConfig::openConfig(temporaryDir.filePath(u"previewrc"_s), KConfig::SimpleConfig);
        KConfigGroup draft(config, u"Widget"_s);
        source.copyTo(&draft);
        controller = std::make_unique<KSysGuard::SensorFaceController>(draft, PlasmaQuick::globalEngine().get(), &configEngine);
        controller->setShouldSync(false);
        KConfigGroup baseline(&initial, u"Widget"_s);
        draft.copyTo(&baseline);
    }

    ~DesktopWidgetPreview() override
    {
        if (controller) {
            // Chart and configuration bindings still need the controller
            // while their cached QML roots are being destroyed.
            const auto items = controller->findChildren<QQuickItem *>(Qt::FindDirectChildrenOnly);
            QList<QPointer<QQuickItem>> cachedItems(items.begin(), items.end());
            for (const auto &item : std::as_const(cachedItems)) {
                delete item.data();
            }
        }
    }

    QList<ConfigEdit> edits() const
    {
        QList<ConfigEdit> result;
        collectConfigEdits(initial.group(u"Widget"_s), config->group(u"Widget"_s), {}, result);
        return result;
    }

    QTemporaryDir temporaryDir;
    KSharedConfig::Ptr config;
    KConfig initial{QString(), KConfig::SimpleConfig};
    QQmlEngine configEngine;
    std::unique_ptr<KSysGuard::SensorFaceController> controller;
};

SystemMonitor::SystemMonitor(QObject *parent, const KPluginMetaData &data, const QVariantList &args)
    : Plasma::Applet(parent, data, args)
{
    setHasConfigurationInterface(true);
}

SystemMonitor::~SystemMonitor() = default;

void SystemMonitor::init()
{
    configChanged();

    const auto bus = QDBusConnection::sessionBus();
    const auto &service = KSysGuard::SystemStats::ServiceName;
    auto *watcher = new QDBusServiceWatcher(service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    const auto updateSensorService = [this](bool available) {
        if (m_sensorServiceAvailable != available) {
            m_sensorServiceAvailable = available;
            if (available && formFactor() == Plasma::Types::Planar) {
                const QPointer self(this);
                recoverUnresolvedSensors(m_sensorFaceController, false);
                if (!self) {
                    return;
                }
                if (m_desktopWidgetPreview) {
                    recoverUnresolvedSensors(m_desktopWidgetPreview->controller.get(), true);
                }
                if (!self) {
                    return;
                }
            }
            Q_EMIT sensorServiceAvailableChanged();
        }
    };
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [updateSensorService](const QString &, const QString &, const QString &owner) {
        updateSensorService(!owner.isEmpty());
    });
    if (const auto *interface = bus.interface()) {
        updateSensorService(interface->isServiceRegistered(service).value());
    }

    KConfigGroup cg = config();
    m_sensorFaceController = new KSysGuard::SensorFaceController(cg, PlasmaQuick::globalEngine().get(), new QQmlEngine(this));

    // NOTE: taking the pluginId from the child applet (cpu monitor, memory, whatever) is done implicitly by not embedding metadata in this applet
    const QString preset = config().readEntry("CurrentPreset", pluginMetaData().pluginId());
    // We have initialized our preset, subsequent calls should use the root-plugin id
    config().writeEntry("CurrentPreset", "org.kde.plasma.systemmonitor");
    m_sensorFaceController->loadPreset(preset);
    Q_EMIT faceControllerChanged();
    Q_EMIT displayFaceControllerChanged();
}

KSysGuard::SensorFaceController *SystemMonitor::faceController() const
{
    return m_sensorFaceController;
}

KSysGuard::SensorFaceController *SystemMonitor::displayFaceController() const
{
    return m_desktopWidgetPreview ? m_desktopWidgetPreview->controller.get() : faceController();
}

bool SystemMonitor::sensorServiceAvailable() const
{
    return m_sensorServiceAvailable;
}

bool SystemMonitor::hasConfiguredSensors(KSysGuard::SensorFaceController *controller) const
{
    if (!controller || controller != displayFaceController()) {
        return false;
    }
    const auto group = controller->configGroup().group(u"Sensors"_s);
    for (const auto *key : {"totalSensors", "highPrioritySensorIds", "lowPrioritySensorIds"}) {
        if (!configuredSensors(group, key).isEmpty()) {
            return true;
        }
    }
    return false;
}

void SystemMonitor::retrySensorService() const
{
    if (auto *interface = QDBusConnection::sessionBus().interface()) {
        interface->asyncCall(QStringLiteral("StartServiceByName"), KSysGuard::SystemStats::ServiceName, uint(0));
    }
}

KSysGuard::SensorFaceController *SystemMonitor::createDesktopWidgetPreview(QObject *owner)
{
    if (!owner || !m_sensorFaceController || immutability() != Plasma::Types::Mutable) {
        return nullptr;
    }
    if (m_desktopWidgetPreview && m_desktopWidgetPreview->parent() == owner) {
        return m_desktopWidgetPreview->controller.get();
    }
    const QPointer self(this);
    const QPointer pane(owner);
    auto preview = std::make_unique<DesktopWidgetPreview>(config());
    if (!self || !pane || !preview->controller || immutability() != Plasma::Types::Mutable) {
        return nullptr;
    }
    const QPointer current(preview.get());
    const QPointer controller(preview->controller.get());
    QQmlEngine::setObjectOwnership(controller, QQmlEngine::CppOwnership);
    preview.release()->setParent(pane);
    if (!self || !pane || !current || !controller) {
        return nullptr;
    }
    connect(pane, &QObject::destroyed, this, &SystemMonitor::finishDesktopWidgetPreview);
    m_desktopWidgetPreview = current;
    using Controller = KSysGuard::SensorFaceController;
    for (auto signal : {&Controller::titleChanged,
                        &Controller::showTitleChanged,
                        &Controller::faceIdChanged,
                        &Controller::totalSensorsChanged,
                        &Controller::highPrioritySensorIdsChanged,
                        &Controller::lowPrioritySensorIdsChanged,
                        &Controller::sensorColorsChanged,
                        &Controller::sensorLabelsChanged,
                        &Controller::updateRateLimitChanged}) {
        connect(controller, signal, this, &SystemMonitor::desktopWidgetPreviewChanged);
    }
    Q_EMIT displayFaceControllerChanged();
    return controller;
}

void SystemMonitor::finishDesktopWidgetPreview(QObject *owner)
{
    if (!m_desktopWidgetPreview || m_desktopWidgetPreview->parent() != owner) {
        return;
    }
    const auto preview = std::exchange(m_desktopWidgetPreview, {});
    Q_EMIT displayFaceControllerChanged();
    if (preview) {
        // The pane still owns the preview. Delete it after QML can remount
        // the saved chart, or with the pane if the pane closes first.
        preview->deleteLater();
    }
}

bool SystemMonitor::validateDesktopWidgetPreview(QObject *owner) const
{
    return m_desktopWidgetPreview && m_desktopWidgetPreview->parent() == owner && immutability() == Plasma::Types::Mutable
        && canWriteConfigEdits(config(), m_desktopWidgetPreview->edits());
}

bool SystemMonitor::desktopWidgetPreviewHasChanges(QObject *owner) const
{
    return m_desktopWidgetPreview && m_desktopWidgetPreview->parent() == owner && !m_desktopWidgetPreview->edits().isEmpty();
}

bool SystemMonitor::commitDesktopWidgetPreview(QObject *owner)
{
    if (!m_desktopWidgetPreview || m_desktopWidgetPreview->parent() != owner || immutability() != Plasma::Types::Mutable) {
        return false;
    }
    const auto preview = m_desktopWidgetPreview;
    const auto changes = preview->edits();
    const auto saved = config();
    if (!canWriteConfigEdits(saved, changes)) {
        return false;
    }
    writeConfigEdits(saved, changes);
    writeConfigEdits(preview->initial.group(u"Widget"_s), changes);
    if (!changes.isEmpty()) {
        const QPointer controller(m_sensorFaceController);
        const auto face = controller->faceId();
        const bool faceSettingsChanged = std::ranges::any_of(changes, [&face](const ConfigEdit &edit) {
            return !edit.groups.isEmpty() && edit.groups.constFirst() == face;
        });
        configChanged();
        if (faceSettingsChanged && controller && controller->faceId() == face) {
            controller->reloadFaceConfiguration();
        }
    }
    return true;
}

void SystemMonitor::loadDesktopWidgetPreviewPreset(KSysGuard::SensorFaceController *controller, const QString &preset)
{
    if (preset.isEmpty() || !m_desktopWidgetPreview || m_desktopWidgetPreview->controller.get() != controller) {
        return;
    }
    const QPointer self(this);
    const QPointer draft(controller);
    Q_EMIT desktopWidgetPreviewPresetLoading(controller);
    if (!self || !draft || displayFaceController() != draft) {
        return;
    }
    draft->loadPreset(preset);
    if (self && draft && displayFaceController() == draft) {
        // An installed preset can alter the current face's properties without
        // changing faceId. Refresh both the configuration map and open form.
        draft->reloadFaceConfiguration();
        if (self && draft && displayFaceController() == draft) {
            Q_EMIT desktopWidgetPreviewPresetLoaded(draft);
        }
    }
}

bool SystemMonitor::faceSupportsSensors(const QString &face) const
{
    const auto package = KPackage::PackageLoader::self()->loadPackage(u"KSysguard/SensorFace"_s, face);
    const auto path = package.filePath("FaceProperties");
    return !path.isEmpty() && KSharedConfig::openConfig(path, KConfig::SimpleConfig)->group(u"Config"_s).readEntry("SupportsSensors", true);
}

KSysGuard::SensorFaceController *SystemMonitor::workaroundController(QQuickItem *context) const
{
    KConfigGroup cg = config();
    return new KSysGuard::SensorFaceController(cg, qmlEngine(context), new QQmlEngine(context));
}

void SystemMonitor::configChanged()
{
    if (m_sensorFaceController) {
        KConfigGroup cg = config();
        m_sensorFaceController->loadConfig(cg);
    }
}

void SystemMonitor::openSystemMonitor()
{
    auto job = new KIO::ApplicationLauncherJob(KService::serviceByDesktopName(u"org.kde.plasma-systemmonitor"_s));
    job->setUiDelegate(new KNotificationJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled));
    job->start();
}

K_PLUGIN_CLASS(SystemMonitor)

#include "systemmonitor.moc"

#include "moc_systemmonitor.cpp"
