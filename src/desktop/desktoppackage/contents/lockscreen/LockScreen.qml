/*
    SPDX-FileCopyrightText: 2014 Aleix Pol Gonzalez <aleixpol@blue-systems.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick
import org.kde.ksvg as KSvg

Item {
    id: root
    property bool debug: false
    property string notification
    signal clearPassword()
    signal notificationRepeated()

    // These are magical properties that kscreenlocker looks for
    property bool viewVisible: false
    readonly property bool glass: KSvg.ImageSet.imageSetName === "chengyu-light-glass"
        || KSvg.ImageSet.imageSetName === "chengyu-dark-glass"

    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    implicitWidth: 800
    implicitHeight: 600

    KSvg.FrameSvgItem {
        anchors.fill: parent
        visible: root.glass
        imagePath: "widgets/background"
        enabledBorders: KSvg.FrameSvg.NoBorder
    }

    LockScreenUi {
        anchors.fill: parent
    }
}
