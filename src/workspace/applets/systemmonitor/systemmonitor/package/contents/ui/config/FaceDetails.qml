/*
    SPDX-FileCopyrightText: 2019 Marco Martin <mart@kde.org>
    SPDX-FileCopyrightText: 2019 David Edmundson <davidedmundson@kde.org>
    SPDX-FileCopyrightText: 2019 Arjen Hiemstra <ahiemstra@heimr.nl>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

import QtQuick

import org.kde.plasma.plasmoid
import org.kde.kcmutils as KCM

KCM.SimpleKCM {
    id: root

    signal configurationChanged
    // Appearance can replace this face and its configuration UI on apply.
    readonly property int embeddedSavePriority: 1

    function saveConfig() {
        configUi?.saveConfig();
    }

    function discardPreview() {
        // libksysguard caches this Loader and copies the saved settings when
        // its child is created. Recreate the form without saving the draft.
        if (configUi?.active) {
            configUi.active = false;
            configUi.active = true;
        }
    }

    readonly property Item configUi: Plasmoid.faceController?.faceConfigUi ?? null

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
            root.configurationChanged()
        }
    }
}
