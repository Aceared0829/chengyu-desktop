import QtQuick
import org.kde.ksysguard.faces as Faces

import org.kde.plasma.plasmoid
import org.kde.plasma.configuration

ConfigModel {
    id: root

    property Faces.SensorFaceController desktopPreviewController: null
    property bool embeddedPreview: false
    readonly property Faces.SensorFaceController settingsController: embeddedPreview ? desktopPreviewController : Plasmoid.faceController
    signal desktopWidgetPreviewChanged

    function desktopWidgetPreviewHasChanges(owner) {
        return desktopPreviewController !== null && Plasmoid.desktopWidgetPreviewHasChanges(owner)
    }

    property Connections previewSignals: Connections {
        target: root.desktopPreviewController ? Plasmoid : null
        function onDesktopWidgetPreviewChanged() {
            root.desktopWidgetPreviewChanged()
        }
    }

    function beginDesktopWidgetPreview(owner) {
        embeddedPreview = true
        desktopPreviewController = Plasmoid.createDesktopWidgetPreview(owner)
    }

    function finishDesktopWidgetPreview(owner) {
        Plasmoid.finishDesktopWidgetPreview(owner)
    }

    function validateDesktopWidgetPreview(owner) {
        return desktopPreviewController === null || Plasmoid.validateDesktopWidgetPreview(owner)
    }

    function commitDesktopWidgetPreview(owner) {
        return desktopPreviewController === null || Plasmoid.commitDesktopWidgetPreview(owner)
    }

    ConfigCategory {
         name: i18n("Appearance")
         icon: "preferences-desktop-color"
         source: "config/ConfigAppearance.qml"
    }
    ConfigCategory {
         name: i18n("%1 Details", root.settingsController?.name ?? "")
         icon: root.settingsController?.icon ?? ""
         visible: (root.settingsController?.faceConfigUi ?? null) !== null
         source: "config/FaceDetails.qml"
    }
    ConfigCategory {
         name: i18n("Sensors Details")
         icon: "ksysguardd"
         visible: !root.desktopPreviewController || Plasmoid.faceSupportsSensors(root.desktopPreviewController.faceId)
         source: "config/ConfigSensors.qml"
    }
}

