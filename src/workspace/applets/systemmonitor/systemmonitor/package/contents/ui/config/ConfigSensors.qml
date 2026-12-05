/*
    SPDX-FileCopyrightText: 2019 Marco Martin <mart@kde.org>
    SPDX-FileCopyrightText: 2019 David Edmundson <davidedmundson@kde.org>
    SPDX-FileCopyrightText: 2019 Arjen Hiemstra <ahiemstra@heimr.nl>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

import QtQuick

import org.kde.plasma.plasmoid
import org.kde.kcmutils as KCM
import org.kde.ksysguard.faces as Faces

KCM.SimpleKCM {
    id: root

    signal configurationChanged
    property Faces.SensorFaceController desktopPreviewController: null
    property bool embeddedDesktopWidgetPreview: false
    readonly property bool embeddedSaveStagesPreview: desktopPreviewController !== null

    function saveConfig() {
        if (desktopPreviewController) {
            flushDesktopWidgetPreview()
        } else {
            configUi?.saveConfig?.()
        }
    }

    function discardPreview() {
        if (!embeddedDesktopWidgetPreview) {
            configUi?.loadConfig?.()
        }
    }

    function flushDesktopWidgetPreview() {
        const controller = desktopPreviewController
        if (!controller || !configUi) {
            return
        }
        for (const key of ["totalSensors", "highPrioritySensorIds", "lowPrioritySensorIds", "sensorColors", "sensorLabels"]) {
            const draftValue = configUi["cfg_" + key]
            if (draftValue !== undefined && JSON.stringify(draftValue) !== JSON.stringify(controller[key])) {
                controller[key] = draftValue
            }
        }
    }

    readonly property Item configUi: embeddedDesktopWidgetPreview
        ? (desktopPreviewController && Plasmoid.faceSupportsSensors(desktopPreviewController.faceId) ? desktopPreviewController.sensorsConfigUi : null)
        : Plasmoid.faceController?.sensorsConfigUi ?? null

    // We cannot directly override the contentItem since SimpleKCM is a
    // Kirigami.ScrollablePage which breaks if we override the contentItem. So
    // instead use a placeholder item and reparent the config UI into that item,
    // making sure to bind the required properties so sizing is correct.
    Item {
        id: contents

        implicitWidth: root.configUi?.implicitWidth ?? 0
        implicitHeight: root.configUi?.implicitHeight ?? 0

        children: root.configUi

        Binding {
            target: root.configUi
            property: "width"
            value: contents.width
        }
    }

    Connections {
        target: root.configUi
        ignoreUnknownSignals: true
        function onConfigurationChanged() {
            if (root.desktopPreviewController) {
                Qt.callLater(root.flushDesktopWidgetPreview)
            }
            root.configurationChanged()
        }
    }

    Connections {
        target: root.desktopPreviewController ? Plasmoid : null
        function onDesktopWidgetPreviewPresetLoading(controller) {
            if (controller === root.desktopPreviewController) {
                root.flushDesktopWidgetPreview()
            }
        }
        function onDesktopWidgetPreviewPresetLoaded(controller) {
            if (controller === root.desktopPreviewController) {
                root.configUi?.loadConfig?.()
            }
        }
    }
}
