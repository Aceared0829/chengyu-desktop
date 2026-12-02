/*
   SPDX-FileCopyrightText: 2017 Marco Martin <mart@kde.org>
   SPDX-FileCopyrightText: 2023 ivan tkachenko <me@ratijas.tk>

   SPDX-License-Identifier: LGPL-2.0-only
*/

import QtQuick 2.15

import org.kde.kirigami 2.20 as Kirigami
import Chengyu as Chengyu

Item {
    id: root

    // properties, signals and methods used by C++ backend

    readonly property real headerHeight: sideBar.headerHeight
    readonly property string plasmaTheme: typeof chengyuPlasmaTheme === "undefined" ? "" : chengyuPlasmaTheme
    readonly property bool glass: plasmaTheme === "chengyu-dark-glass" || plasmaTheme === "chengyu-light-glass"
    readonly property int inset: glass ? Kirigami.Units.mediumSpacing : 0
    readonly property color tint: plasmaTheme === "chengyu-light-glass"
        ? Chengyu.Material.lightDialogTint : Chengyu.Material.darkDialogTint

    implicitHeight: sideBar.implicitHeight
    implicitWidth: sideBar.implicitWidth + separator.implicitWidth + 2 * inset

    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    // This is the background of the missing part of the sidebar's header
    Rectangle {
        visible: !root.glass
        anchors {
            top: parent.top
            right: parent.right
        }
        Kirigami.Theme.inherit: false
        Kirigami.Theme.colorSet: Kirigami.Theme.Header
        color: Kirigami.Theme.backgroundColor
        width: separator.width
        height: sideBar.pageStack.currentItem?.header.height
    }

    Rectangle {
        visible: root.glass
        anchors {
            fill: parent
            leftMargin: Chengyu.Material.sidebarInset
            rightMargin: Chengyu.Material.sidebarInset
            topMargin: Chengyu.Material.sidebarInset
            bottomMargin: Chengyu.Material.sidebarBottomInset
        }
        radius: Chengyu.Material.sidebarRadius
        color: Qt.alpha("white", Chengyu.Material.sidebarSurfaceOpacity)
        border.width: 1 / Screen.devicePixelRatio
        border.pixelAligned: false
        border.color: Qt.alpha(Chengyu.Material.edge(root.tint), Chengyu.Material.sidebarEdgeOpacity)
    }

    SideBarItem {
        id: sideBar

        glass: root.glass
        anchors.fill: parent
        anchors.leftMargin: root.inset
        anchors.rightMargin: root.inset + separator.width
        anchors.bottomMargin: root.inset
    }

    Kirigami.Separator {
        visible: !root.glass
        z: 1
        anchors {
            top: parent.top
            topMargin: Kirigami.Units.largeSpacing
            right: parent.right
        }
        height: sideBar.pageStack.currentItem?.header.height - Kirigami.Units.largeSpacing * 2
        Kirigami.Theme.inherit: false
        Kirigami.Theme.colorSet: Kirigami.Theme.Header
    }

    Kirigami.Separator {
        id: separator
        visible: !root.glass
        z: 1
        anchors {
            top: parent.top
            topMargin: sideBar.pageStack.currentItem?.header.height - Math.round(separator.width * systemsettings.devicePixelRatio) / systemsettings.devicePixelRatio
            right: parent.right
            bottom: parent.bottom
        }

        Kirigami.Theme.inherit: false
        Kirigami.Theme.colorSet: Kirigami.Theme.Header
    }
}
