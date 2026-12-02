// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick

Item {
    id: root

    property bool selected
    property bool hovered
    property bool focused
    property bool pressed
    property color textColor
    property color highlightColor
    property color highlightedTextColor

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: Material.sidebarInset
        anchors.rightMargin: Material.sidebarInset
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        visible: root.enabled && (root.selected || root.hovered || root.focused)
        radius: Material.sidebarRowRadius
        color: root.selected ? Qt.alpha(root.highlightColor, root.pressed ? Material.sidebarPressedOpacity : Material.sidebarRowOpacity)
            : Qt.alpha(root.textColor, Material.sidebarHoverOpacity)
        border.width: root.focused ? 1 / Screen.devicePixelRatio : 0
        border.pixelAligned: false
        border.color: root.selected ? root.highlightedTextColor : root.highlightColor
    }
}
