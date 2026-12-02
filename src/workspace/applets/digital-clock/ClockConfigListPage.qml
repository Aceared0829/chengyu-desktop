// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick

import org.kde.kcmutils as KCMUtils
import org.kde.kirigami as Kirigami

KCMUtils.AbstractKCM {
    id: root

    property alias view: scroll.view
    readonly property bool glass: typeof chengyuPlasmaTheme !== "undefined" && chengyuPlasmaTheme.endsWith("-glass")

    // Suppress the full-page View fill on glass without adding a ScrollView fill.
    framedView: glass

    background: Item {
        Rectangle {
            anchors.fill: parent
            visible: !root.glass
            color: Kirigami.Theme.backgroundColor
        }
    }

    Binding {
        target: root.globalToolBarItem?.background ?? null
        property: "color"
        when: root.glass && target instanceof Rectangle
        value: "transparent"
    }

    KCMUtils.ScrollView {
        id: scroll

        anchors.fill: parent
        framedView: false
    }
}
