#include "wallpapermodule.h"

#include "config-workspace.h"
#include "defaultwallpaper.h"
#include "kcm_wallpaper_debug.h"
#include <QDBusInterface>
#include <QDBusReply>
#include <outputorderwatcher.h>

#include <KPackage/Package>
#include <KPackage/PackageLoader>
#include <Plasma/Corona>
#include <Plasma/PluginLoader>

#include <KConfig>
#include <KConfigLoader>
#include <KLocalizedString>
#include <KPluginFactory>
#include <plasmaactivities/consumer.h>

#include <QAbstractItemModel>
#include <QApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QFile>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopedValueRollback>
#include <QScreen>
#include <QWindow>

K_PLUGIN_CLASS_WITH_JSON(WallpaperModule, "kcm_wallpaper.json")

Q_DECLARE_METATYPE(QColor)

using namespace Qt::StringLiterals;

QDBusArgument &operator<<(QDBusArgument &argument, const QColor &color)
{
    argument.beginStructure();
    argument << color.rgba();
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, QColor &color)
{
    argument.beginStructure();
    QRgb rgba;
    argument >> rgba;
    argument.endStructure();
    color = QColor::fromRgba(rgba);
    return argument;
}

WallpaperModule::~WallpaperModule()
{
    disconnect(m_wallpaperConfiguration.get(), &QQmlPropertyMap::valueChanged, this, nullptr);
}

WallpaperModule::WallpaperModule(QObject *parent, const KPluginMetaData &data)
    : KQuickConfigModule(parent, data)
    , m_config(KSharedConfig::openConfig(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/plasma-org.kde.plasma.desktop-appletsrc",
                                         KConfig::OpenFlag::SimpleConfig))
    , m_activityConsumer(new KActivities::Consumer(this))
{
    qDBusRegisterMetaType<QColor>();

    KActivities::Consumer c(this);

    connect(m_activityConsumer, &KActivities::Consumer::currentActivityChanged, this, &WallpaperModule::setCurrentActivity);

    constexpr const char *uri = "org.kde.plasma.kcm.wallpaper";

    qmlRegisterAnonymousType<QScreen>(uri, 1);
    qmlRegisterAnonymousType<KConfigPropertyMap>(uri, 1);

    m_outputOrderWatcher = new OutputOrderWatcher(this);
    connect(m_outputOrderWatcher, &OutputOrderWatcher::outputOrderChanged, this, [this](const QStringList &outputOrder) {
        if (!m_selectedScreen) {
            return;
        }
        if (!outputOrder.contains(m_selectedScreen->name())) {
            // current screen was removed
            m_selectedScreen = mainUi()->window()->screen();
            Q_EMIT selectedScreenChanged();
        }
        onScreenChanged();
    });

    connect(this, &KQuickConfigModule::mainUiReady, this, [this]() {
        connect(
            mainUi(),
            &QQuickItem::windowChanged,
            this,
            [this]() {
                m_selectedScreen = mainUi()->window()->screen();
                Q_EMIT selectedScreenChanged();
                onScreenChanged();
            },
            Qt::ConnectionType::SingleShotConnection);
    });

    connectToPlasmaShell();

    setButtons(Apply | Default);

    connect(qApp, &QGuiApplication::screenRemoved, this, &WallpaperModule::screensChanged);
    connect(qApp, &QGuiApplication::screenAdded, this, &WallpaperModule::screensChanged);
}

void WallpaperModule::connectToPlasmaShell()
{
    const bool connected = QDBusConnection::sessionBus().connect(QStringLiteral("org.kde.plasmashell"),
                                                                 QStringLiteral("/PlasmaShell"),
                                                                 QStringLiteral("org.kde.PlasmaShell"),
                                                                 QStringLiteral("wallpaperChanged"),
                                                                 this,
                                                                 SLOT(onWallpaperChanged(uint)));
    if (!connected) {
        qCFatal(KCM_WALLPAPER_DEBUG) << "Could not connect to dbus service org.kde.plasmashell";
    }
}

void WallpaperModule::disconnectFromPlasmaShell()
{
    QDBusConnection::sessionBus().disconnect(QStringLiteral("org.kde.plasmashell"),
                                             QStringLiteral("/PlasmaShell"),
                                             QStringLiteral("org.kde.PlasmaShell"),
                                             QStringLiteral("wallpaperChanged"),
                                             this,
                                             SLOT(onWallpaperChanged(uint)));
}

void WallpaperModule::onScreenChanged()
{
    if (m_activityId.isEmpty() || m_activityId == QUuid().toString()) {
        return;
    }

    if (m_selectedScreen == nullptr) {
        return;
    }

    const int screenId = screenIdFromName(m_selectedScreen->name());
    if (screenId < 0) {
        return;
    }

    auto containmentsGroup = m_config->group(QStringLiteral("Containments"));
    const auto oldIndex = std::exchange(m_containmentIdx, {});
    for (const auto &contIndex : containmentsGroup.groupList()) {
        const auto contConfig = containmentsGroup.group(contIndex);
        if (m_activityId == contConfig.readEntry("activityId") && contConfig.readEntry("lastScreen", -1) == screenId) {
            m_containmentIdx = contIndex;
            break;
        }
    }
    if (m_containmentIdx.isEmpty()) {
        m_containmentIdx = oldIndex;
        return;
    }

    {
        const QScopedValueRollback updating(m_loadingScreen, true);
        m_loadedWallpaperplugin = containmentsGroup.group(m_containmentIdx).readEntry("wallpaperplugin");
        const auto draft = m_drafts.value(m_selectedScreen->name());
        const auto plugin = draft.plugin.isEmpty() ? m_loadedWallpaperplugin : draft.plugin;
        setWallpaperPluginConfiguration(plugin);
        const auto options = draft.changesPlugin ? draft.options : draft.changes;
        for (auto it = options.cbegin(); it != options.cend(); ++it) {
            if (auto *item = m_configLoader->KCoreConfigSkeleton::findItem(it.key())) {
                item->setProperty(it.value());
                m_wallpaperConfiguration->insert(it.key(), it.value());
            }
        }

        if (m_currentWallpaperPlugin != plugin) {
            m_currentWallpaperPlugin = plugin;
            Q_EMIT currentWallpaperPluginChanged();
        } else {
            Q_EMIT wallpaperConfigurationChanged();
        }
    }
    updateWallpaperChanges();
}

int WallpaperModule::screenIdFromName(const QString &screenName) const
{
    int screenId = -1;
    int idx = 0;
    const auto outputOrder = m_outputOrderWatcher->outputOrder();
    for (const auto &output : outputOrder) {
        if (output == screenName) {
            screenId = idx;
            break;
        }
        ++idx;
    }

    return screenId;
}

void WallpaperModule::setWallpaperPluginConfiguration(const QString &wallpaperplugin, bool loadDefaults)
{
    // avoid recursive updating state
    disconnectFromPlasmaShell();

    auto wallpaperConfig = m_config->group(QStringLiteral("Containments")).group(m_containmentIdx).group(QStringLiteral("Wallpaper")).group(wallpaperplugin);
    m_wallpaperConfigGeneral = wallpaperConfig.group(QStringLiteral("General"));

    KPackage::Package pkg = KPackage::PackageLoader::self()->loadPackage(QStringLiteral("Plasma/Wallpaper"));
    pkg.setDefaultPackageRoot(QStringLiteral(PLASMA_RELATIVE_DATA_INSTALL_DIR "/wallpapers"));
    pkg.setPath(wallpaperplugin);
    QFile file(pkg.filePath("config", QStringLiteral("main.xml")));

    m_wallpaperConfiguration.reset();
    delete m_configLoader;
    m_configLoader = new KConfigLoader(wallpaperConfig, &file, this);
    if (loadDefaults) {
        m_configLoader->setDefaults();
    }
    m_configLoader->removeItem(QStringLiteral("PreviewImage"));
    m_wallpaperConfiguration.reset(new KConfigPropertyMap(m_configLoader, this));

    // set the default wallpaper value
    m_defaultWallpaper = DefaultWallpaper::cachyOSDefaultImage();
    if (m_defaultWallpaper.isEmpty()) {
        m_defaultWallpaper = DefaultWallpaper::defaultWallpaperPackage().path();
    }
    m_wallpaperConfiguration->insert(QStringLiteral("ImageDefault"), m_defaultWallpaper);

    // set the default Image value if necessary
    if (m_wallpaperConfiguration->value(QStringLiteral("Image")).isNull()) {
        m_wallpaperConfiguration->insert(QStringLiteral("Image"), m_defaultWallpaper);
    }

    connectToPlasmaShell();
}

class WallpaperConfigModel : public PlasmaQuick::ConfigModel
{
    Q_OBJECT

public:
    WallpaperConfigModel(QObject *parent);
public Q_SLOTS:
    void repopulate();
Q_SIGNALS:
    void wallpaperPluginsChanged();
};

bool WallpaperModule::cachyOSCatalog() const
{
    return DefaultWallpaper::usesCachyOSCatalog();
}

void WallpaperModule::onWallpaperChanged(uint screenIdx)
{
    m_config->markAsClean();
    m_config->reparseConfiguration();

    if (!m_selectedScreen) {
        // Screen was removed; the outputOrderChanged handler will pick a new one
        return;
    }
    int screen = screenIdFromName(m_selectedScreen->name());
    if (screen >= 0 && screenIdx == uint(screen)) {
        onScreenChanged();
    }
}

void WallpaperModule::setCurrentActivity(const QString &activityId)
{
    if (m_activityId != activityId) {
        m_activityId = activityId;
        m_preview.reset();
        m_drafts.clear();
        onScreenChanged();
    }
}

bool WallpaperModule::isDefault() const
{
    if (!m_configLoader || m_currentWallpaperPlugin != QStringLiteral("org.kde.image")) {
        return false;
    }
    for (const auto &item : m_configLoader->items()) {
        if (!item->isDefault()) {
            if (item->name() == u"Image" && item->property() == m_defaultWallpaper) {
                continue;
            }
            if (item->name() == u"SlidePaths") {
                continue;
            }
            return false;
        }
    }
    return true;
}

void WallpaperModule::defaults()
{
    if (!m_selectedScreen || !m_configLoader) {
        return;
    }
    KQuickConfigModule::defaults();

    if (m_currentWallpaperPlugin != QStringLiteral("org.kde.image")) {
        setCurrentWallpaperPlugin(QStringLiteral("org.kde.image"));
        Q_EMIT currentWallpaperPluginChanged();
    }

    setWallpaperPluginConfiguration(m_currentWallpaperPlugin, true);
    const auto imageKey = QStringLiteral("Image");
    if (auto *item = m_configLoader->KCoreConfigSkeleton::findItem(imageKey)) {
        item->setProperty(m_defaultWallpaper);
        m_wallpaperConfiguration->insert(imageKey, m_defaultWallpaper);
    }

    updateWallpaperChanges();

    Q_EMIT wallpaperConfigurationChanged();
}

void WallpaperModule::load()
{
    m_preview.reset();
    m_drafts.clear();
    m_libraryChanged = false;
    setSaveError({});
    if (std::exchange(m_allScreens, false)) {
        Q_EMIT allScreensChanged();
    }
    KQuickConfigModule::load();
    onScreenChanged();
    Q_EMIT settingsDiscarded();
}

QString WallpaperModule::saveError() const
{
    return m_saveError;
}

void WallpaperModule::setSaveError(const QString &message)
{
    if (m_saveError != message) {
        m_saveError = message;
        Q_EMIT saveErrorChanged();
    }
}

QVariantMap WallpaperModule::wallpaperOptions() const
{
    QVariantMap options;
    for (const auto *item : m_configLoader->items()) {
        const auto value = m_wallpaperConfiguration->value(item->name());
        if (value.isValid()) {
            options.insert(item->name(), value);
        }
    }
    return options;
}

QMap<QString, WallpaperModule::Draft> WallpaperModule::pendingDrafts() const
{
    if (!m_allScreens || !m_wallpaperConfiguration) {
        return m_drafts;
    }

    QMap<QString, Draft> drafts;
    const Draft common{m_currentWallpaperPlugin, wallpaperOptions(), {}, true};
    for (const auto &screen : m_outputOrderWatcher->outputOrder()) {
        drafts.insert(screen, common);
    }
    return drafts;
}

void WallpaperModule::save()
{
    setSaveError({});
    QDBusInterface iface(u"org.kde.plasmashell"_s, u"/PlasmaShell"_s, u"org.kde.PlasmaShell"_s);
    const auto drafts = pendingDrafts();
    const auto outputOrder = m_outputOrderWatcher->outputOrder();
    if (!iface.isValid() || (m_allScreens && drafts.isEmpty())) {
        setSaveError(i18n("Could not contact the desktop to save the wallpaper."));
        return;
    }
    for (auto it = drafts.cbegin(); it != drafts.cend(); ++it) {
        if (!outputOrder.contains(it.key())) {
            setSaveError(i18n("Reconnect %1 to apply its wallpaper changes.", it.key()));
            return;
        }
    }

    m_drafts = drafts;
    for (auto it = drafts.cbegin(); it != drafts.cend(); ++it) {
        const uint screenId = uint(outputOrder.indexOf(it.key()));
        const auto options = it->changesPlugin ? it->options : it->changes;
        const QDBusReply<bool> response = iface.call(QStringLiteral("applyWallpaper"), it->plugin, options, screenId);
        if (!response.isValid() || !response.value()) {
            setSaveError(i18n("Could not save the wallpaper for %1.", it.key()));
            break;
        }
        m_drafts.remove(it.key());
    }

    if (std::exchange(m_allScreens, false)) {
        Q_EMIT allScreensChanged();
    }
    if (m_saveError.isEmpty()) {
        Q_EMIT settingsSaved();
        m_libraryChanged = false;
        KQuickConfigModule::save();
    }

    m_config->reparseConfiguration();
    onScreenChanged();
}

void WallpaperModule::markWallpaperLibraryChanged()
{
    m_libraryChanged = true;
    updateWallpaperChanges();
}

void WallpaperModule::updateWallpaperChanges()
{
    if (m_loadingScreen || !m_configLoader || !m_wallpaperConfiguration || !m_selectedScreen) {
        return;
    }

    const bool pluginChanged = m_loadedWallpaperplugin != m_currentWallpaperPlugin;
    QVariantMap changes;
    for (auto *item : m_configLoader->items()) {
        if (item->isSaveNeeded()) {
            changes.insert(item->name(), item->property());
        }
    }

    const auto screenName = m_selectedScreen->name();
    if (pluginChanged || !changes.isEmpty()) {
        m_drafts.insert(screenName, {m_currentWallpaperPlugin, wallpaperOptions(), changes, pluginChanged});
    } else {
        m_drafts.remove(screenName);
    }
    setRepresentsDefaults(isDefault());
    setNeedsSave(!m_drafts.isEmpty() || m_allScreens || m_libraryChanged);
    updatePreview();
}

void WallpaperModule::updatePreview()
{
    QVariantMap preview;
    const auto drafts = pendingDrafts();
    for (auto it = drafts.cbegin(); it != drafts.cend(); ++it) {
        QVariantMap options = it->options;
        const auto color = options.find(QStringLiteral("Color"));
        if (color != options.end() && color->metaType() == QMetaType::fromType<QColor>()) {
            *color = color->value<QColor>().name(QColor::HexArgb);
        }
        preview.insert(it.key(), QVariantMap{{QStringLiteral("plugin"), it->plugin}, {QStringLiteral("options"), options}});
    }
    if (preview.isEmpty()) {
        m_preview.reset();
    } else {
        m_preview.update({preview});
    }
}

QQmlPropertyMap *WallpaperModule::wallpaperConfiguration() const
{
    return m_wallpaperConfiguration.get();
}

QString WallpaperModule::currentWallpaperPlugin() const
{
    return m_currentWallpaperPlugin;
}

bool WallpaperModule::allScreens() const
{
    return m_allScreens;
}

void WallpaperModule::setAllScreens(const bool allScreens)
{
    if (allScreens != m_allScreens) {
        m_allScreens = allScreens;
        updateWallpaperChanges();
        Q_EMIT allScreensChanged();
    }
}

QList<QScreen *> WallpaperModule::screens() const
{
    return qGuiApp->screens();;
}

QScreen *WallpaperModule::selectedScreen() const
{
    return m_selectedScreen;
}

void WallpaperModule::setSelectedScreen(const QString &screenName)
{
    const auto screens = qApp->screens();
    auto it = std::find_if(screens.constBegin(), screens.cend(), [screenName](const QScreen *screen) {
        return screen->name() == screenName;
    });
    if (it != screens.cend() && m_selectedScreen != *it) {
        m_selectedScreen = *it;
        Q_EMIT selectedScreenChanged();

        onScreenChanged();
    }
}

QString WallpaperModule::wallpaperPluginSource()
{
    if (m_currentWallpaperPlugin.isEmpty()) {
        return {};
    }

    const auto model = wallpaperConfigModel();
    const auto wallpaperPluginCount = model->count();
    for (int i = 0; i < wallpaperPluginCount; ++i) {
        if (model->data(model->index(i), PlasmaQuick::ConfigModel::PluginNameRole) == m_currentWallpaperPlugin) {
            return model->data(model->index(i), PlasmaQuick::ConfigModel::SourceRole).toString();
        }
    }

    return {};
}

void WallpaperModule::setCurrentWallpaperPlugin(const QString &wallpaperPlugin)
{
    if (wallpaperPlugin == m_currentWallpaperPlugin) {
        return;
    }

    m_currentWallpaperPlugin = wallpaperPlugin;

    setWallpaperPluginConfiguration(m_currentWallpaperPlugin);

    updateWallpaperChanges();

    Q_EMIT currentWallpaperPluginChanged();
}

PlasmaQuick::ConfigModel *WallpaperModule::wallpaperConfigModel()
{
    if (!m_wallpaperConfigModel) {
        m_wallpaperConfigModel = new WallpaperConfigModel(this);
        QDBusConnection::sessionBus().connect(QString(),
                                              QStringLiteral("/KPackage/Plasma/Wallpaper"),
                                              QStringLiteral("org.kde.plasma.kpackage"),
                                              QStringLiteral("packageInstalled"),
                                              m_wallpaperConfigModel,
                                              SLOT(repopulate()));
        QDBusConnection::sessionBus().connect(QString(),
                                              QStringLiteral("/KPackage/Plasma/Wallpaper"),
                                              QStringLiteral("org.kde.plasma.kpackage"),
                                              QStringLiteral("packageUpdated"),
                                              m_wallpaperConfigModel,
                                              SLOT(repopulate()));
        QDBusConnection::sessionBus().connect(QString(),
                                              QStringLiteral("/KPackage/Plasma/Wallpaper"),
                                              QStringLiteral("org.kde.plasma.kpackage"),
                                              QStringLiteral("packageUninstalled"),
                                              m_wallpaperConfigModel,
                                              SLOT(repopulate()));
    }
    return m_wallpaperConfigModel;
}

WallpaperConfigModel::WallpaperConfigModel(QObject *parent)
    : PlasmaQuick::ConfigModel(parent)
{
    repopulate();
}

void WallpaperConfigModel::repopulate()
{
    clear();
    for (const KPluginMetaData &m : KPackage::PackageLoader::self()->listPackages(QStringLiteral("Plasma/Wallpaper"))) {
        KPackage::Package pkg = KPackage::PackageLoader::self()->loadPackage(QStringLiteral("Plasma/Wallpaper"), m.pluginId());
        if (!pkg.isValid()) {
            continue;
        }
        appendCategory(pkg.metadata().iconName(), pkg.metadata().name(), pkg.fileUrl("ui", QStringLiteral("config.qml")).toString(), m.pluginId());
    }
    Q_EMIT wallpaperPluginsChanged();
}

#include "wallpapermodule.moc"

#include "moc_wallpapermodule.cpp"
