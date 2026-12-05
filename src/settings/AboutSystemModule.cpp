// SPDX-License-Identifier: GPL-2.0-or-later

#include "AboutSystemModule.h"

#include <KCoreAddons>
#include <KLocalizedQmlContext>
#include <KOSRelease>
#include <KPluginFactory>
#include <KQuickConfigModule>
#include <KWindowSystem>

#include <QClipboard>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QSysInfo>
#include <QVBoxLayout>

AboutSystemModule::AboutSystemModule(QWidget *parent, const KPluginMetaData &data, QQmlEngine *engine)
    : KCModule(parent, data)
{
    setButtons(NoAdditionalButton);

    // Keep KInfoCenter's hardware detection without instantiating its page.
    auto native = KPluginFactory::instantiatePlugin<KQuickConfigModule>(data, widget());
    if (native.plugin) {
        native.plugin->load();
    } else {
        qWarning("Could not load the native system information provider: %s", qPrintable(native.errorString));
    }

    const KOSRelease os;
    const auto protocol = KWindowSystem::isPlatformWayland() ? QStringLiteral("Wayland")
        : KWindowSystem::isPlatformX11()                    ? QStringLiteral("X11")
                                                            : QGuiApplication::platformName();
    auto *page = new QQuickWidget(engine, widget());
    page->setResizeMode(QQuickWidget::SizeRootObjectToView);
    page->setFocusPolicy(Qt::StrongFocus);
    page->setClearColor(Qt::transparent);
    const QVariantMap properties{{QStringLiteral("module"), QVariant::fromValue(this)},
                                 {QStringLiteral("nativeAbout"), QVariant::fromValue(static_cast<QObject *>(native.plugin))},
                                 {QStringLiteral("chengyuVersion"), QStringLiteral(CHENGYU_DESKTOP_VERSION)},
                                 {QStringLiteral("distribution"), os.prettyName().isEmpty() ? QSysInfo::prettyProductName() : os.prettyName()},
                                 {QStringLiteral("kernel"), QSysInfo::kernelVersion()},
                                 {QStringLiteral("architecture"), QSysInfo::currentCpuArchitecture()},
                                 {QStringLiteral("sessionProtocol"), protocol},
                                 {QStringLiteral("frameworksVersion"), KCoreAddons::versionString()},
                                 {QStringLiteral("qtVersion"), QString::fromLatin1(qVersion())}};
    auto *context = new QQmlContext(engine->rootContext(), page);
    context->setContextObject(new KLocalizedQmlContext(context));
    const QUrl source(QStringLiteral("qrc:/chengyu/about-system/qml/AboutSystem.qml"));
    auto *component = new QQmlComponent(engine, source, QQmlComponent::PreferSynchronous, page);
    if (auto *item = component->createWithInitialProperties(properties, context)) {
        page->setContent(source, component, item);
    } else {
        qWarning("Could not load the About System page: %s", qPrintable(component->errorString()));
    }

    auto *layout = new QVBoxLayout(widget());
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(page);
}

void AboutSystemModule::copyDetails(const QString &details) const
{
    if (auto *clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(details);
    }
}
