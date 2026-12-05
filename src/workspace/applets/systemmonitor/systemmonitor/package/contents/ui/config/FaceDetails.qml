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
    // Appearance can replace this face and its configuration UI on apply.
    readonly property int embeddedSavePriority: 1

    function saveConfig() {
        configUi?.saveConfig();
    }

    function discardPreview() {
        // libksysguard caches this Loader and copies the saved settings when
        // its child is created. Recreate the form without saving the draft.
        if (!embeddedDesktopWidgetPreview && configUi?.active) {
            configUi.active = false;
            configUi.active = true;
        }
    }

    readonly property Item configUi: (embeddedDesktopWidgetPreview ? desktopPreviewController : Plasmoid.faceController)?.faceConfigUi ?? null

    function previewFaceFields() {
        const configuration = desktopPreviewController?.faceConfiguration
        const page = configUi?.item
        if (!configuration || !page) {
            return
        }
        for (const key of configuration.keys()) {
            const property = "cfg_" + key
            if (property in page && configuration[key] !== page[property]) {
                configuration[key] = page[property]
            }
        }
    }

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
        function onConfigurationChanged() {
            root.previewFaceFields()
            root.configurationChanged()
        }
    }

    Connections {
        target: root.desktopPreviewController ? Plasmoid : null
        function onDesktopWidgetPreviewPresetLoaded(controller) {
            if (controller === root.desktopPreviewController && root.configUi?.active) {
                root.configUi.active = false
                root.configUi.active = true
            }
        }
    }
}
