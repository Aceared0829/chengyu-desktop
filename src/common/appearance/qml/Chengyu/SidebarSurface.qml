// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick

Item {
    id: root

    property color surface: windowPalette.window
    property bool glass: false

    SystemPalette { id: windowPalette }

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: Material.sidebarInset
        anchors.rightMargin: Material.sidebarInset
        anchors.topMargin: Material.sidebarInset
        anchors.bottomMargin: Material.sidebarBottomInset
        radius: Material.sidebarRadius
        color: Material.sidebarSurface(root.surface, root.glass)
        border.width: 1 / Screen.devicePixelRatio
        border.pixelAligned: false
        border.color: Qt.alpha(Material.edge(root.surface), Material.sidebarEdgeOpacity)
    }
}
