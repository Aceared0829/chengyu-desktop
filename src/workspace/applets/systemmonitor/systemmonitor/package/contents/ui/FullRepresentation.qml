/*
    SPDX-FileCopyrightText: 2019 Marco Martin <mart@kde.org>
    SPDX-FileCopyrightText: 2019 David Edmundson <davidedmundson@kde.org>
    SPDX-FileCopyrightText: 2019 Arjen Hiemstra <ahiemstra@heimr.nl>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Window
import Qt5Compat.GraphicalEffects
import QtQml

import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasmoid

import org.kde.ksysguard.faces as Faces
import org.kde.kirigami as Kirigami


Control {
    id: chartFace

    readonly property bool onDesktop: Plasmoid.formFactor === PlasmaCore.Types.Planar
    readonly property var controller: Plasmoid.displayFaceController
    readonly property Item face: {
        chartRetry
        return controller?.fullRepresentation ?? null
    }
    readonly property int sensorCount: {
        if (!controller) {
            return 0
        }
        const mainCount = controller.highPrioritySensorIds.length
        switch (controller.faceId) {
        case "org.kde.ksysguard.linechart":
        case "org.kde.ksysguard.barchart":
        case "org.kde.ksysguard.colorgrid":
        case "org.kde.ksysguard.facegrid":
            return mainCount
        case "org.kde.ksysguard.piechart":
            return mainCount + controller.totalSensors.length
        case "org.kde.ksysguard.horizontalbars":
            return mainCount + controller.lowPrioritySensorIds.length
        default:
            return mainCount + controller.lowPrioritySensorIds.length + controller.totalSensors.length
        }
    }
    readonly property string statusMessage: {
        if (!onDesktop) {
            return face || !controller ? "" : "chart"
        }
        if (!controller) {
            return initialWait.running ? "loading" : "chart"
        }
        if (!face) {
            return "chart"
        }
        if (!Plasmoid.faceSupportsSensors(controller.faceId)) {
            return ""
        }
        if (!Plasmoid.sensorServiceAvailable) {
            return initialWait.running ? "loading" : "service"
        }
        if (sensorCount > 0) {
            return ""
        }
        if (initialWait.running) {
            return "loading"
        }
        return controller.missingSensors.length > 0 || Plasmoid.hasConfiguredSensors(controller) ? "sensors" : "configure"
    }
    property int chartRetry: 0

    function tryAgain() {
        initialWait.restart()
        if (statusMessage === "chart") {
            ++chartRetry
        }
        if (!Plasmoid.sensorServiceAvailable) {
            Plasmoid.retrySensorService()
        }
    }

    onControllerChanged: {
        if (onDesktop) {
            initialWait?.restart()
        }
    }

    Connections {
        target: chartFace.onDesktop ? Plasmoid : null
        function onSensorServiceAvailableChanged() {
            if (Plasmoid.sensorServiceAvailable) {
                initialWait.restart()
            }
        }
    }

    Timer {
        id: initialWait

        interval: 2000
        running: chartFace.onDesktop
    }

    Layout.minimumWidth: (face ? face.Layout.minimumWidth : 0) + leftPadding + rightPadding
    Layout.minimumHeight: (face ? face.Layout.minimumHeight : 0) + topPadding + bottomPadding
    Layout.preferredWidth: (face
            ? (face.Layout.preferredWidth > 0 ? face.Layout.preferredWidth : face.implicitWidth)
            : 0) + leftPadding + rightPadding
    Layout.preferredHeight: (face
            ? (face.Layout.preferredHeight > 0 ? face.Layout.preferredHeight: face.implicitHeight)
            : 0) + leftPadding + rightPadding
    Layout.maximumWidth: face ? face.Layout.maximumWidth + leftPadding + rightPadding : (onDesktop ? Infinity : leftPadding + rightPadding)
    Layout.maximumHeight: face ? face.Layout.maximumHeight + topPadding + bottomPadding : (onDesktop ? Infinity : topPadding + bottomPadding)

    // SensorFaceController caches the chart items. Keep Control's content item
    // mounted so switching charts does not permanently hide the cached chart.
    contentItem: Item {
        id: faceHost
        implicitWidth: chartFace.face?.implicitWidth ?? 0
        implicitHeight: chartFace.face?.implicitHeight ?? 0

        Item {
            id: chartHost

            anchors.fill: parent
            visible: chartFace.statusMessage === ""
        }

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width)
            spacing: Kirigami.Units.smallSpacing
            visible: chartFace.statusMessage !== ""

            Label {
                Layout.fillWidth: true
                text: {
                    switch (chartFace.statusMessage) {
                    case "loading": return i18nc("@info system monitor widget", "Loading sensor data…")
                    case "service": return i18nc("@info system monitor widget", "Sensor service unavailable")
                    case "sensors": return i18nc("@info system monitor widget", "No data from the selected sensors")
                    case "configure": return i18nc("@info system monitor widget", "Choose sensors to show data")
                    case "chart": return i18nc("@info system monitor widget", "Chart unavailable")
                    default: return ""
                    }
                }
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }

            Button {
                Layout.alignment: Qt.AlignHCenter
                visible: chartFace.onDesktop && (chartFace.statusMessage === "chart" || chartFace.statusMessage === "service")
                icon.name: "view-refresh-symbolic"
                text: i18nc("@action:button system monitor widget", "Retry")
                onClicked: chartFace.tryAgain()
            }

            Button {
                Layout.alignment: Qt.AlignHCenter
                visible: chartFace.statusMessage === "configure" || chartFace.statusMessage === "sensors"
                icon.name: "configure-symbolic"
                text: i18nc("@action:button system monitor widget", "Configure…")
                onClicked: Plasmoid.internalAction("configure")?.trigger()
            }
        }
    }

    Binding {
        target: chartFace.face
        property: "parent"
        value: chartHost
    }

    Binding {
        target: chartFace.face
        property: "width"
        value: chartHost.width
    }

    Binding {
        target: chartFace.face
        property: "height"
        value: chartHost.height
    }

    // This empty mousearea serves for the sole purpose of refusing touch events
    // which otherwise are eaten by Control stealing the event from any of its parents
    // TODO KF6: Check if this is still needed as Qt6 doesn't accept touch by default on Control
    MouseArea {
        parent: chartFace
        anchors.fill:parent
        enabled: chartFace.statusMessage === ""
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
}

