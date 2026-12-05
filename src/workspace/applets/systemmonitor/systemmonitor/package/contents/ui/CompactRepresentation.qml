/*
    SPDX-FileCopyrightText: 2019 Marco Martin <mart@kde.org>
    SPDX-FileCopyrightText: 2019 David Edmundson <davidedmundson@kde.org>
    SPDX-FileCopyrightText: 2019 Arjen Hiemstra <ahiemstra@heimr.nl>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQml

import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore

import org.kde.ksysguard.faces as Faces

Control {
    id: chartFace
    readonly property Item face: Plasmoid.displayFaceController?.compactRepresentation ?? null

    Layout.fillWidth: face ? face.Layout.fillWidth : false
    Layout.fillHeight: face ? face.Layout.fillHeight : false

    Layout.minimumWidth: (face ? face.Layout.minimumWidth : 0) + leftPadding + rightPadding
    Layout.minimumHeight: (face ? face.Layout.minimumHeight : 0) + topPadding + bottomPadding

    Layout.preferredWidth: (face ? face.Layout.preferredWidth : 0) + leftPadding + rightPadding
    Layout.preferredHeight: (face ? face.Layout.preferredHeight : 0) + leftPadding + rightPadding

    Layout.maximumWidth: (face ? face.Layout.maximumWidth : 0) + leftPadding + rightPadding
    Layout.maximumHeight: (face ? face.Layout.maximumHeight : 0) + topPadding + bottomPadding

    leftPadding: 0
    topPadding: 0
    rightPadding: 0
    bottomPadding: 0

    anchors.fill: parent
    // SensorFaceController caches the chart items. Keep Control's content item
    // mounted so switching charts does not permanently hide the cached chart.
    contentItem: Item {
        id: faceHost
        implicitWidth: chartFace.face?.implicitWidth ?? 0
        implicitHeight: chartFace.face?.implicitHeight ?? 0
    }

    Binding {
        target: chartFace.face
        property: "parent"
        value: faceHost
    }

    Binding {
        target: chartFace.face
        property: "width"
        value: faceHost.width
    }

    Binding {
        target: chartFace.face
        property: "height"
        value: faceHost.height
    }

    Binding {
        target: chartFace.face
        property: "formFactor"
        value: {
            switch (Plasmoid.formFactor) {
            case PlasmaCore.Types.Horizontal:
                return Faces.SensorFace.Horizontal;
            case PlasmaCore.Types.Vertical:
                return Faces.SensorFace.Vertical;
            default:
                return Faces.SensorFace.Planar;
            }
        }
        restoreMode: Binding.RestoreBinding
    }

    MouseArea {
        parent: chartFace
        anchors.fill: parent
        onClicked: root.expanded = !root.expanded
    }
}
