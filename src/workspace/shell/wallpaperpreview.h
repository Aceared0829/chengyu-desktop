// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "config-workspace.h"
#include "debug.h"

#include <KPackage/PackageLoader>
#include <Plasma/Containment>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>

namespace Chengyu
{
inline QPointer<QQuickItem> updateWallpaperPreview(Plasma::Containment *containment,
                                                   const QString &plugin,
                                                   QVariantMap options,
                                                   QPointer<QQuickItem> preview)
{
    auto *wallpaper = qobject_cast<QQuickItem *>(containment->property("wallpaperGraphicsObject").value<QObject *>());
    const bool supported = plugin == u"org.kde.image" || plugin == u"org.kde.slideshow" || plugin == u"org.kde.color";
    if (preview && (!supported || options.isEmpty() || preview->parentItem() != wallpaper)) {
        delete preview.data();
    }
    if (!supported || options.isEmpty() || !wallpaper) {
        return {};
    }

    const auto color = options.find(QStringLiteral("Color"));
    if (color != options.end() && color->metaType() == QMetaType::fromType<QColor>()) {
        *color = color->value<QColor>().name(QColor::HexArgb);
    }
    const QVariantMap draft{{QStringLiteral("plugin"), plugin}, {QStringLiteral("options"), options}};
    if (preview) {
        preview->setProperty("draft", draft);
        return preview;
    }

    auto *context = qmlContext(wallpaper);
    if (!context) {
        return {};
    }

    auto package = KPackage::PackageLoader::self()->loadPackage(QStringLiteral("Plasma/Wallpaper"));
    package.setDefaultPackageRoot(QStringLiteral(PLASMA_RELATIVE_DATA_INSTALL_DIR "/wallpapers"));
    package.setPath(QStringLiteral("org.kde.image"));
    if (!package.isValid()) {
        return {};
    }
    const auto source = QUrl::fromLocalFile(QFileInfo(package.filePath("mainscript")).dir().filePath(QStringLiteral("WallpaperPreview.qml")));
    QQmlComponent component(context->engine(), source);
    auto *object = component.createWithInitialProperties({
        {QStringLiteral("draft"), draft},
        {QStringLiteral("parent"), QVariant::fromValue(wallpaper)},
    }, context);
    preview = qobject_cast<QQuickItem *>(object);
    if (!preview) {
        qCWarning(PLASMASHELL) << "Failed to preview wallpaper:" << component.errors();
        delete object;
        return {};
    }
    preview->setParent(wallpaper);
    return preview;
}
}
