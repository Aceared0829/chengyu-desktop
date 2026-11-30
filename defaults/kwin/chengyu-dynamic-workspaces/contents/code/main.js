// SPDX-License-Identifier: MIT

const desktopLimit = 9;
const updateTimer = new QTimer();
updateTimer.singleShot = true;

function scheduleUpdate() {
    updateTimer.start(0);
}

function updateDesktops() {
    const occupied = new Set();
    for (const window of workspace.windowList()) {
        if (!window.deleted && !window.onAllDesktops && (window.normalWindow || window.dialog)) {
            for (const desktop of window.desktops) {
                occupied.add(desktop.id);
            }
        }
    }

    const desktops = workspace.desktops;
    let lastOccupied = desktops.length - 1;
    while (lastOccupied >= 0 && !occupied.has(desktops[lastOccupied].id)) {
        --lastOccupied;
    }
    const desired = Math.min(desktopLimit, lastOccupied + 2);

    if (desktops.length < desired) {
        workspace.createDesktop(desktops.length, "");
        return;
    }

    const active = new Set([workspace.currentDesktop.id]);
    for (const screen of workspace.screens) {
        active.add(workspace.currentDesktopForScreen(screen).id);
    }

    // Only trim from the end, keeping the numbering of active workspaces stable.
    for (let index = desktops.length - 1; index >= desired; --index) {
        const desktop = desktops[index];
        if (occupied.has(desktop.id) || active.has(desktop.id)) {
            break;
        }
        workspace.removeDesktop(desktop);
    }
}

function watchWindow(window) {
    window.desktopsChanged.connect(scheduleUpdate);
}

updateTimer.timeout.connect(updateDesktops);
workspace.windowAdded.connect(window => {
    watchWindow(window);
    scheduleUpdate();
});
workspace.windowRemoved.connect(scheduleUpdate);
workspace.desktopsChanged.connect(scheduleUpdate);
workspace.currentDesktopChanged.connect(scheduleUpdate);
workspace.screensChanged.connect(scheduleUpdate);

for (const window of workspace.windowList()) {
    watchWindow(window);
}
scheduleUpdate();
