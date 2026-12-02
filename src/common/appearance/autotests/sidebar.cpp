// SPDX-License-Identifier: GPL-2.0-or-later

#include <QApplication>
#include <QDockWidget>
#include <QListWidget>
#include <QPainter>
#include <QPluginLoader>
#include <QStyleOptionTab>
#include <QStylePlugin>
#include <QTemporaryDir>

#include <cstdio>
#include <memory>

int main(int argc, char **argv)
{
    const QTemporaryDir profile;
    if (!profile.isValid()) {
        std::fprintf(stderr, "%s\n", qPrintable(profile.errorString()));
        return 1;
    }
    const auto profilePath = profile.path().toUtf8();
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("CHENGYU_SESSION", "1");
    qputenv("CHENGYU_PREFIX", profilePath);
    qputenv("XDG_CONFIG_HOME", profilePath);
    qputenv("XDG_CONFIG_DIRS", profilePath);
    qputenv("XDG_DATA_HOME", profilePath);
    qputenv("XDG_DATA_DIRS", profilePath);
    QApplication app(argc, argv);
    QPluginLoader loader(app.arguments().value(1));
    auto *plugin = qobject_cast<QStylePlugin *>(loader.instance());
    if (!plugin) {
        std::fprintf(stderr, "%s\n", qPrintable(loader.errorString()));
        return 1;
    }
    const std::unique_ptr<QStyle> terminal(plugin->create(QStringLiteral("ChengyuTerminal")));
    const std::unique_ptr<QStyle> shell(plugin->create(QStringLiteral("ChengyuShell")));
    const std::unique_ptr<QStyle> suite(plugin->create(QStringLiteral("ChengyuSuite")));
    if (!terminal || !shell || !suite) {
        std::fputs("Could not create the Chengyu styles\n", stderr);
        return 1;
    }

    QWidget window;
    QDockWidget sidebar(&window);
    sidebar.setObjectName(QStringLiteral("SSHManagerDock"));
    sidebar.setAutoFillBackground(true);
    auto *list = new QListWidget;
    sidebar.setWidget(list);
    const QMargins originalMargins(1, 2, 3, 4);
    list->setContentsMargins(originalMargins);
    list->viewport()->setAutoFillBackground(true);

    QDockWidget otherDock(&window);
    auto *otherList = new QListWidget;
    otherDock.setWidget(otherList);
    otherList->viewport()->setAutoFillBackground(true);
    const auto otherMargins = otherList->contentsMargins();
    const bool originalStyledBackground = sidebar.testAttribute(Qt::WA_StyledBackground);

    terminal->polish(&sidebar);
    terminal->polish(list);
    terminal->polish(otherList);
    if (!sidebar.testAttribute(Qt::WA_StyledBackground) || sidebar.autoFillBackground() || list->viewport()->autoFillBackground() || list->contentsMargins() == originalMargins
        || !otherList->viewport()->autoFillBackground() || otherList->contentsMargins() != otherMargins) {
        std::fputs("Sidebar polish did not stay inside the named dock\n", stderr);
        return 1;
    }

    const auto row = [](const QStyle &style, const QWidget *list, QStyle::State state) {
        QImage image(120, 32, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        QStyleOptionViewItem option;
        option.widget = list;
        option.rect = image.rect();
        option.state = state;
        option.palette.setColor(QPalette::Active, QPalette::Highlight, QColor(32, 108, 220));
        option.palette.setColor(QPalette::Inactive, QPalette::Highlight, QColor(30, 33, 38));
        option.palette.setCurrentColorGroup(QPalette::Inactive);
        style.drawPrimitive(QStyle::PE_PanelItemViewItem, &option, &painter);
        painter.end();
        return image;
    };
    const auto selected = QStyle::State_Enabled | QStyle::State_Active | QStyle::State_Selected;
    const auto selectedSidebar = row(*terminal, list, selected);
    if (selectedSidebar.pixelColor(0, 16).alpha() != 0 || selectedSidebar.pixelColor(60, 16).alpha() == 0
        || row(*terminal, otherList, selected) == selectedSidebar || row(*shell, list, selected) == selectedSidebar
        || row(*terminal, list, QStyle::State_Enabled) != row(*shell, list, QStyle::State_Enabled)) {
        std::fputs("Inset selection did not stay inside the active sidebar\n", stderr);
        return 1;
    }

    QDockWidget okularSidebar(&window);
    okularSidebar.setObjectName(QStringLiteral("okular_sidebar"));
    const auto tab = [selected](const QStyle &style, const QWidget *parent) {
        QImage image(120, 32, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        QStyleOptionTab option;
        option.rect = image.rect();
        option.state = selected;
        option.palette.setColor(QPalette::Highlight, QColor(32, 108, 220));
        style.drawControl(QStyle::CE_TabBarTabShape, &option, &painter, parent);
        painter.end();
        return image;
    };
    if (tab(*suite, &okularSidebar) != selectedSidebar || tab(*suite, &otherDock) == selectedSidebar) {
        std::fputs("Sidebar tabs must use the same inset highlight as sidebar rows\n", stderr);
        return 1;
    }

    for (const QString &name : {QStringLiteral("m_DockDevices"), QStringLiteral("m_DockInformation"),
                                 QStringLiteral("m_DockOperations"), QStringLiteral("m_DockLog")}) {
        QDockWidget dock(&window);
        dock.setObjectName(name);
        suite->polish(&dock);
        if (!dock.testAttribute(Qt::WA_StyledBackground)) {
            std::fprintf(stderr, "Missing sidebar style for %s\n", qPrintable(name));
            return 1;
        }
    }

    terminal->unpolish(list);
    terminal->unpolish(&sidebar);
    if (list->contentsMargins() != originalMargins || !sidebar.autoFillBackground() || !list->viewport()->autoFillBackground()
        || sidebar.testAttribute(Qt::WA_StyledBackground) != originalStyledBackground) {
        std::fprintf(stderr, "Unpolishing did not restore the original widget state (margins: %d, dock autofill: %d, viewport autofill: %d, styled background: %d)\n",
                     int(list->contentsMargins() == originalMargins), int(sidebar.autoFillBackground()),
                     int(list->viewport()->autoFillBackground()), int(sidebar.testAttribute(Qt::WA_StyledBackground) == originalStyledBackground));
        return 1;
    }
    return 0;
}
