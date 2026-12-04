/*
    SPDX-FileCopyrightText: 2012 Marco Martin <mart@kde.org>
    SPDX-FileCopyrightText: 2014 David Edmundson <davidedmundson@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick

import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasmoid
import "../explorer"
import org.kde.kirigami as Kirigami

Item {
    id: root

    property ContainmentItem containment

    property QtObject widgetExplorer
    readonly property var widgetLayout: containment?.appletsLayout ?? null
    property var activeWidgetLayout: null
    readonly property bool desktopEditMode: desktop.editingDesktopWidgets || (containment?.plasmoid.corona.editMode ?? false)

    Connections {
        target: desktop
        function onEditingDesktopWidgetsChanged() {
            if (desktop.editingDesktopWidgets) {
                root.activeWidgetLayout = root.widgetLayout
                if (!root.activeWidgetLayout) {
                    desktop.cancelDesktopWidgetEditing()
                    return
                }
                sidePanelStack.state = "closed"
                root.activeWidgetLayout.desktopWidgetEditing = true
                if (!root.activeWidgetLayout.desktopWidgetEditing) {
                    desktop.cancelDesktopWidgetEditing()
                }
            } else {
                if (root.activeWidgetLayout) {
                    root.activeWidgetLayout.desktopWidgetEditing = false
                    root.activeWidgetLayout = null
                }
            }
        }
        function onDesktopWidgetConfigurationRequested(appletId) {
            root.activeWidgetLayout?.focusDesktopWidgetInspectorById(appletId)
        }
    }

    Connections {
        target: root.activeWidgetLayout
        function onDesktopWidgetEditingChanged() {
            if (!root.activeWidgetLayout.desktopWidgetEditing) {
                desktop.cancelDesktopWidgetEditing()
            }
        }
    }

    function handleDesktopBackgroundClick() {
        if (desktop.editingDesktopWidgets) {
            root.activeWidgetLayout?.clearDesktopWidgetSelection()
        } else if (containment) {
            containment.plasmoid.corona.editMode = false
        }
    }

    function toggleWidgetExplorer(containment) {
        if (desktop.editingDesktopWidgets) {
            return
        }
        if (sidePanelStack.state === "widgetExplorer") {
            sidePanelStack.state = "closed";
        } else {
            sidePanelStack.state = "widgetExplorer";
            sidePanelStack.setSource(Qt.resolvedUrl("../explorer/WidgetExplorer.qml"), {
                containment,
                sidePanel,
            });
        }
    }

    readonly property rect desktopEditBounds: {
        if (!containment) {
            return Qt.rect(0,0,0,0);
        }
        let screenRect = desktop.strictAvailableScreenRect;
        let panelConfigRect = Qt.rect(0,0,0,0);

        if (containment.plasmoid.corona.panelBeingConfigured
            && containment.plasmoid.corona.panelBeingConfigured.screenToFollow === desktop.screenToFollow) {
            panelConfigRect = containment.plasmoid.corona.panelBeingConfigured.relativeConfigRect;
        }

        if (panelConfigRect.width <= 0) {
            ; // Do nothing
        } else if (panelConfigRect.x > width - (panelConfigRect.x + panelConfigRect.width)) {
            screenRect = Qt.rect(screenRect.x, screenRect.y, panelConfigRect.x - screenRect.x, screenRect.height);
        } else {
            const diff = Math.max(0, panelConfigRect.x + panelConfigRect.width - screenRect.x);
            screenRect = Qt.rect(Math.max(screenRect.x, panelConfigRect.x + panelConfigRect.width), screenRect.y, screenRect.width - diff, screenRect.height);
        }

        if (sidePanel.visible) {
            if (sidePanel.sideBarOnRightEdge) {
                screenRect = Qt.rect(screenRect.x, screenRect.y, screenRect.width - sidePanel.width, screenRect.height);
            } else {
                screenRect = Qt.rect(screenRect.x + sidePanel.width, screenRect.y, screenRect.width - sidePanel.width, screenRect.height);
            }
        }
        return screenRect;
    }

    readonly property real widgetInspectorGap: Kirigami.Units.largeSpacing
    readonly property bool widgetInspectorBelow: desktopEditBounds.width < Kirigami.Units.gridUnit * 48
    readonly property rect widgetInspectorRect: {
        const bounds = desktopEditBounds
        const gap = widgetInspectorGap
        if (!desktop.editingDesktopWidgets || bounds.width <= 2 * gap || bounds.height <= 2 * gap) {
            return Qt.rect(0, 0, 0, 0)
        }
        if (widgetInspectorBelow) {
            const height = Math.min(Kirigami.Units.gridUnit * 18, Math.floor(bounds.height * 0.44))
            return Qt.rect(bounds.x + gap, bounds.y + bounds.height - height - gap, bounds.width - 2 * gap, height)
        }
        const width = Math.min(Kirigami.Units.gridUnit * 21, Math.floor(bounds.width * 0.34))
        const x = Application.layoutDirection === Qt.RightToLeft ? bounds.x + gap : bounds.x + bounds.width - width - gap
        return Qt.rect(x, bounds.y + gap, width, bounds.height - 2 * gap)
    }
    readonly property rect editModeRect: {
        const bounds = desktopEditBounds
        const inspector = widgetInspectorRect
        if (inspector.width <= 0 || inspector.height <= 0) {
            return bounds
        }
        const gap = widgetInspectorGap
        if (widgetInspectorBelow) {
            return Qt.rect(bounds.x, bounds.y, bounds.width, Math.max(1, inspector.y - bounds.y - gap))
        }
        if (Application.layoutDirection === Qt.RightToLeft) {
            const x = inspector.x + inspector.width + gap
            return Qt.rect(x, bounds.y, Math.max(1, bounds.x + bounds.width - x), bounds.height)
        }
        return Qt.rect(bounds.x, bounds.y, Math.max(1, inspector.x - bounds.x - gap), bounds.height)
    }

    // The border clears selection in the widget editor and closes standard edit mode.
    MouseArea {
        id: desktopMouseArea
        anchors.fill: parent
        onClicked: root.handleDesktopBackgroundClick()
    }

    // Coverts the edit mode area and consumes the click events inside it so that
    // edit mode is not exited when clicking inside the edit area
    // Touch events are handled in plasma-workspace appletslayout.cpp
    MouseArea {
        id: containmentParent
        x: editModeLoader.item ? editModeLoader.item.centerX - width / 2 : 0
        y: editModeLoader.item ? editModeLoader.item.centerY - height / 2 : 0
        width: root.width
        height: root.height
        readonly property real extraScale: desktop.editingDesktopWidgets || desktop.configuredPanel || sidePanel.visible ? 0.95 : 0.9
        property real scaleFactor: {
            const editor = editModeLoader.item
            const header = editor?.stackedInspector ? editor.headerExtent : 0
            const canvasHeight = Math.max(0, editModeRect.height - header)
            return Math.min(editModeRect.width / root.width, canvasHeight / root.height) * extraScale
        }
        scale: root.desktopEditMode ? scaleFactor : 1
    }

    Loader {
        id: editModeLoader
        anchors.fill: parent
        sourceComponent: DesktopEditMode {}
        active: root.desktopEditMode || editModeUiTimer.running
        Timer {
            id: editModeUiTimer
            property bool editMode: root.desktopEditMode
            onEditModeChanged: restart()
            interval: 200
        }
    }

    Loader {
        id: wallpaperColors

        active: root.containment && root.containment.wallpaper && desktop.usedInAccentColor
        asynchronous: true

        sourceComponent: Kirigami.ImageColors {
            id: imageColors
            source: root.containment.wallpaper

            readonly property color backgroundColor: Kirigami.Theme.backgroundColor
            readonly property color textColor: Kirigami.Theme.textColor

            // Ignore the initial dominant color
            onPaletteChanged: {
                if (!Qt.colorEqual(root.containment.wallpaper.accentColor, "transparent")) {
                    desktop.accentColor = root.containment.wallpaper.accentColor;
                } else if (this.palette.length === 0) {
                    desktop.accentColor = "transparent";
                } else {
                    desktop.accentColor = this.dominant;
                }
            }

            Kirigami.Theme.inherit: false
            Kirigami.Theme.backgroundColor: backgroundColor
            Kirigami.Theme.textColor: textColor

            onBackgroundColorChanged: Qt.callLater(update)
            onTextColorChanged: Qt.callLater(update)

            readonly property Connections __repaintConnection: Connections {
                target: root.containment.wallpaper
                function onAccentColorChanged() {
                    if (Qt.colorEqual(root.containment.wallpaper.accentColor, "transparent")) {
                        imageColors.update();
                    } else {
                        imageColors.paletteChanged();
                    }
                }
            }
        }
    }

    Timer {
        id: pendingUninstallTimer
        // keeps track of the applets the user wants to uninstall
        property list<string> applets: []
        function uninstall() {
            for (const applet of applets) {
                widgetExplorer.uninstall(applet);
            }
            applets = [];

            if (sidePanelStack.state !== "widgetExplorer" && widgetExplorer) {
                widgetExplorer.destroy();
                widgetExplorer = null;
            }
        }

        interval: 60000 // one minute
        onTriggered: uninstall()
    }

    PlasmaCore.Dialog {
        id: sidePanel

        // If we are currently in edit mode, all panels are being shown
        // and we use the strictAvailableScreenRect, which accounts for all
        // of them. If we're not configuring anything, we instead use the
        // entire screen rect, without fear of overlapping panels.
        property var referenceRect: desktop.strictAvailableScreenRect


        readonly property bool sideBarOnRightEdge: {
            if (!sidePanelStack.active) {
                return false;
            }

            const item = sidePanelStack.item;
            if (!item) {
                return false;
            }

            const rightEdgeParent = (item.containment
                                     && item.containment !== containment.plasmoid
                                     && item.containment.location == PlasmaCore.Types.RightEdge);

            return rightEdgeParent || Application.layoutDirection === Qt.RightToLeft;
        }

        location: sideBarOnRightEdge ? PlasmaCore.Types.RightEdge : PlasmaCore.Types.LeftEdge
        type: PlasmaCore.Dialog.Dock
        flags: Qt.WindowStaysOnTopHint

        hideOnWindowDeactivate: true

        onVisibleChanged: {
            if (!visible) {
                sidePanelStack.state = "closed";
            }
        }

        mainItem: Loader {
            id: sidePanelStack
            asynchronous: true
            width: item ? item.width : 0
            height: containment ? sidePanel.referenceRect.height - sidePanel.margins.top - sidePanel.margins.bottom : 1000
            state: "closed"

            function bindingWithItem(callback: var, defaults: var): var {
                return Qt.binding(() => {
                    const item = this.item;
                    return item !== null ? callback(item) : defaults;
                });
            }

            LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
            LayoutMirroring.childrenInherit: true

            onLoaded: {
                if (item) {
                    item.closed.connect(() => {
                        state = "closed";
                    });

                    sidePanel.hideOnWindowDeactivate = bindingWithItem(item => !item.preventWindowHide, false);
                    sidePanel.opacity = bindingWithItem(item => item.opacity, 1);
                    sidePanel.outputOnly = bindingWithItem(item => item.outputOnly, false);
                }
                sidePanel.visible = true;
            }
            onStateChanged: {
                if (state === "closed") {
                    sidePanel.visible = false;
                    source = ""; //unload all elements
                }
            }
        }
    }

    Connections {
        target: desktop
        function onStrictAvailableScreenRectChanged() {
            if (sidePanel.visible) {
                sidePanel.requestActivate();
            }
        }
    }

    onContainmentChanged: {
        if (containment === null) {
            return;
        }

        containment.parent = containmentParent

        if (switchAnim.running) {
            //If the animation was still running, stop it and reset
            //everything so that a consistent state can be kept
            switchAnim.running = false;
            internal.newContainment.visible = false;
            internal.oldContainment.visible = false;
            internal.oldContainment = null;
        }

        internal.newContainment = containment;
        containment.visible = true;

        if (internal.oldContainment !== null && internal.oldContainment !== containment) {
            switchAnim.running = true;
        } else {
            containment.anchors.left = containmentParent.left;
            containment.anchors.top = containmentParent.top;
            containment.anchors.right = containmentParent.right;
            containment.anchors.bottom = containmentParent.bottom;
            if (internal.oldContainment) {
                internal.oldContainment.visible = false;
            }
            internal.oldContainment = containment;
        }
    }

    //some properties that shouldn't be accessible from elsewhere
    QtObject {
        id: internal

        property Item oldContainment: null
        property Item newContainment: null
    }

    SequentialAnimation {
        id: switchAnim
        ScriptAction {
            script: {
                if (containment) {
                    containment.z = 1;
                    containment.x = root.width;
                }
                if (internal.oldContainment) {
                    internal.oldContainment.z = 0;
                    internal.oldContainment.x = 0;
                }
            }
        }
        ParallelAnimation {
            NumberAnimation {
                target: internal.oldContainment
                properties: "x"
                to: internal.newContainment != null ? -root.width : 0
                duration: Kirigami.Units.veryLongDuration
                easing.type: Easing.InOutQuad
            }
            NumberAnimation {
                target: internal.newContainment
                properties: "x"
                to: 0
                duration: Kirigami.Units.longDuration
                easing.type: Easing.InOutQuad
            }
        }
        ScriptAction {
            script: {
                if (internal.oldContainment) {
                    internal.oldContainment.visible = false;
                }
                if (containment) {
                    internal.oldContainment = containment;
                }
            }
        }
    }

    Loader {
        id: previewBannerLoader

        function shouldBeActive(): bool {
            // Loader::active is true by default at the time of creation, so
            // it shouldn't be used in other bindings as a guard.
            return root.containment !== null && (desktop.showPreviewBanner ?? false);
        }

        readonly property point pos: root.containment?.plasmoid.availableScreenRegion, shouldBeActive() && item !== null
            ? root.containment.adjustToAvailableScreenRegion(
                root.containment.width + root.containment.x - item.width - Kirigami.Units.largeSpacing,
                root.containment.height + root.containment.y - item.height - Kirigami.Units.largeSpacing,
                item.width + Kirigami.Units.largeSpacing,
                item.height + Kirigami.Units.largeSpacing)
            : Qt.point(0, 0)

        x: pos.x
        y: pos.y
        z: (root.containment?.z ?? 0) + 1
        active: shouldBeActive()
        visible: active
        source: "PreviewBanner.qml"
    }
}
