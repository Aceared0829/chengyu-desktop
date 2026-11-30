// SPDX-License-Identifier: GPL-2.0-or-later

#include "../../common/glass/material.h"

#include <KWindowEffects>
#include <QGuiApplication>
#include <QIcon>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>

int main(int argc, char *argv[])
{
    QQuickWindow::setDefaultAlphaBuffer(true);
    QGuiApplication app(argc, argv);
    app.setDesktopFileName(QStringLiteral("org.chengyu.welcome"));
    const bool chinese = QLocale().language() == QLocale::Chinese;
    app.setApplicationDisplayName(chinese ? QStringLiteral("欢迎使用澄屿桌面") : QStringLiteral("Welcome to Chengyu Desktop"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("chengyu-launcher")));

    QQmlApplicationEngine engine;
    const auto theme = Chengyu::plasmaTheme();
    const bool glass = Chengyu::isGlass(theme);
    const bool light = theme == u"chengyu-light";
    auto surface = glass ? Chengyu::glassTint(theme == u"chengyu-light-glass") : Chengyu::solidTint(light);
    if (!app.platformName().startsWith(u"wayland") && !KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind)) {
        surface.setAlpha(255);
    }
    const auto icon = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("icons/hicolor/128x128/apps/chengyu-launcher.png"));
    engine.rootContext()->setContextProperty(QStringLiteral("welcomeIcon"), QUrl::fromLocalFile(icon));
    engine.rootContext()->setContextProperty(QStringLiteral("welcomeSurface"), surface);
    engine.rootContext()->setContextProperty(QStringLiteral("welcomeForeground"), light ? QColor(25, 35, 48) : Chengyu::glassForeground());
    engine.rootContext()->setContextProperty(QStringLiteral("welcomeTitle"), app.applicationDisplayName());
    engine.rootContext()->setContextProperty(QStringLiteral("welcomeChinese"), chinese);
    engine.load(QUrl(QStringLiteral("qrc:/welcome/Welcome.qml")));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }
    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); window && glass) {
        KWindowEffects::enableBlurBehind(window, true);
    }
    return app.exec();
}
