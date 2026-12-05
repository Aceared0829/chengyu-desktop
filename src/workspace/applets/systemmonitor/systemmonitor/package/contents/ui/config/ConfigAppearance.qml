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

    function saveConfig() {
        if (embeddedDesktopWidgetPreview) {
            return
        }
        configUi.saveConfig()
        Plasmoid.faceController.reloadConfig()
    }

    // Workaround for Bug 424458, when reusing the controller/item things break
    readonly property Item configUi: embeddedDesktopWidgetPreview
        ? (desktopPreviewController ? previewAppearance.createObject(root, { controller: desktopPreviewController }) : null)
        : Plasmoid.workaroundController(root).appearanceConfigUi

    Component {
        id: previewAppearance
        DesktopConfigAppearance {}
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
        target: root.embeddedDesktopWidgetPreview ? null : root.configUi
        function onConfigurationChanged() {
            root.configurationChanged()
        }
    }
}
