// Shell reconciliation can request either missing panel independently.
const emptyLayout = panels().length === 0;
const seedTopBar = typeof chengyuSeedTopBar === "undefined" ? emptyLayout : chengyuSeedTopBar;
const seedDock = typeof chengyuSeedDock === "undefined" ? emptyLayout : chengyuSeedDock;

if (seedTopBar) {
    const menuBar = new Panel();
    menuBar.location = "top";
    menuBar.height = 32;
    menuBar.lengthMode = "fill";
    menuBar.hiding = "none";
    menuBar.floating = false;
    menuBar.opacity = "translucent";
    const launcher = menuBar.addWidget("org.kde.plasma.kicker");
    launcher.currentConfigGroup = ["General"];
    launcher.writeConfig("icon", "chengyu-launcher");
    launcher.writeConfig("chengyuDashboard", true);
    menuBar.addWidget("org.kde.plasma.appmenu");
    menuBar.addWidget("org.kde.plasma.panelspacer");
    menuBar.addWidget("org.kde.plasma.marginsseparator");

    const openWindows = menuBar.addWidget("org.kde.plasma.icontasks");
    openWindows.currentConfigGroup = ["General"];
    openWindows.writeConfig("launchers", []);
    openWindows.writeConfig("groupingStrategy", 1);
    openWindows.writeConfig("showOnlyCurrentDesktop", false);
    openWindows.writeConfig("showOnlyCurrentScreen", false);

    menuBar.addWidget("org.kde.plasma.systemtray");
    menuBar.addWidget("org.kde.plasma.marginsseparator");
    const clock = menuBar.addWidget("org.kde.plasma.digitalclock");
    clock.currentConfigGroup = ["Appearance"];
    clock.writeConfig("showDate", true);
    clock.writeConfig("showSeconds", 0);
    clock.writeConfig("use24hFormat", 2);

}

if (seedDock) {
    const dock = new Panel();
    dock.location = "bottom";
    dock.height = 66;
    dock.alignment = "center";
    dock.lengthMode = "fit";
    dock.hiding = "autohide";
    dock.floating = true;
    dock.opacity = "translucent";
    const tasks = dock.addWidget("org.kde.plasma.icontasks");
    tasks.currentConfigGroup = ["General"];
    tasks.writeConfig("launchers", [
        "applications:systemsettings.desktop",
        "preferred://filemanager",
        "applications:org.chengyu.downloads.desktop",
        "preferred://browser",
        "applications:org.kde.konsole.desktop",
    ]);

    dock.addWidget("org.kde.plasma.marginsseparator");
    dock.addWidget("org.kde.plasma.trash");
    if (knownWidgetTypes.indexOf("org.kde.milou") !== -1) {
        dock.addWidget("org.kde.milou");
    }
    const dockLauncher = dock.addWidget("org.kde.plasma.kicker");
    dockLauncher.currentConfigGroup = ["General"];
    dockLauncher.writeConfig("icon", "chengyu-launcher");
    dockLauncher.writeConfig("chengyuDashboard", true);
}
