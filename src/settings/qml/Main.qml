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
    readonly property bool chengyuNavigation: glass || plasmaTheme === "chengyu-dark" || plasmaTheme === "chengyu-light"
    readonly property int inset: chengyuNavigation ? 2 * Chengyu.Material.sidebarInset : 0
    readonly property int dividerWidth: chengyuNavigation ? 0 : separator.implicitWidth
    readonly property color tint: glass
        ? (plasmaTheme === "chengyu-light-glass" ? Chengyu.Material.lightDialogTint : Chengyu.Material.darkDialogTint)
        : windowPalette.window

    implicitHeight: sideBar.implicitHeight
    implicitWidth: sideBar.implicitWidth + dividerWidth + 2 * inset

    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    SystemPalette { id: windowPalette }

    // This is the background of the missing part of the sidebar's header
    Rectangle {
        visible: !root.chengyuNavigation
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

    Chengyu.SidebarSurface {
        visible: root.chengyuNavigation
        anchors.fill: parent
        surface: root.tint
        glass: root.glass
    }

    SideBarItem {
        id: sideBar

        chengyuNavigation: root.chengyuNavigation
        anchors.fill: parent
        anchors.leftMargin: root.inset
        anchors.rightMargin: root.inset + root.dividerWidth
        anchors.bottomMargin: root.inset
    }

    Kirigami.Separator {
        visible: !root.chengyuNavigation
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
        visible: !root.chengyuNavigation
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
