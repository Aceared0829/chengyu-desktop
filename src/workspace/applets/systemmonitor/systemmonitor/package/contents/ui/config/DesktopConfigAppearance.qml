// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.kde.ksysguard.faces as Faces
import org.kde.newstuff as NewStuff
import org.kde.plasma.plasmoid

Kirigami.FormLayout {
    id: root

    required property Faces.SensorFaceController controller

    RowLayout {
        Kirigami.FormData.label: i18nd("KSysGuardSensorFaces", "Title:")

        QQC2.TextField {
            Layout.fillWidth: true
            text: root.controller?.title ?? ""
            onTextEdited: root.controller.title = text
        }
        QQC2.CheckBox {
            text: i18nd("KSysGuardSensorFaces", "Show Title")
            checked: root.controller?.showTitle ?? true
            onToggled: root.controller.showTitle = checked
        }
    }

    QQC2.ComboBox {
        id: facePicker

        Kirigami.FormData.label: i18nd("KSysGuardSensorFaces", "Display Style:")
        model: root.controller?.availableFacesModel ?? null
        textRole: "display"
        valueRole: "pluginId"
        currentIndex: count > 0 ? indexOfValue(root.controller?.faceId ?? "") : -1
        onActivated: root.controller.faceId = currentValue
    }

    QQC2.SpinBox {
        Kirigami.FormData.label: i18nd("KSysGuardSensorFaces", "Minimum Time Between Updates:")
        from: 0
        to: 600000
        stepSize: 500
        editable: true
        value: root.controller?.updateRateLimit ?? 0
        onValueModified: root.controller.updateRateLimit = value
        textFromValue: function(value, locale) {
            if (value === 0) {
                return i18nd("KSysGuardSensorFaces", "No Limit")
            }
            if (value === 1000) {
                return i18nd("KSysGuardSensorFaces", "1 second")
            }
            return i18nd("KSysGuardSensorFaces", "%1 seconds", Number(value / 1000).toLocaleString(locale))
        }
        valueFromText: function(text, locale) {
            try {
                const seconds = Number.fromLocaleString(locale, text.trim().split(/\s+/)[0])
                return Number.isFinite(seconds) ? Math.round(seconds * 1000) : 0
            } catch (error) {
                return 0
            }
        }
    }

    QQC2.ComboBox {
        id: presetPicker

        Kirigami.FormData.label: i18nd("KSysGuardSensorFaces", "Presets:")
        model: root.controller?.availablePresetsModel ?? null
        textRole: "display"
        valueRole: "pluginId"
        currentIndex: -1
        displayText: i18nd("KSysGuardSensorFaces", "Load Preset...")
        onActivated: Plasmoid.loadDesktopWidgetPreviewPreset(root.controller, currentValue)

        delegate: QQC2.ItemDelegate {
            id: preset

            required property int index
            required property var model

            width: presetPicker.width
            text: preset.model.display
            highlighted: ListView.isCurrentItem
            contentItem: RowLayout {
                QQC2.Label {
                    Layout.fillWidth: true
                    text: preset.text
                    elide: Text.ElideRight
                }
                QQC2.ToolButton {
                    icon.name: "delete"
                    text: i18nd("KSysGuardSensorFaces", "Delete this preset")
                    display: QQC2.AbstractButton.IconOnly
                    visible: preset.model.writable
                    onClicked: root.controller.uninstallPreset(preset.model.pluginId)
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.text: text
                }
            }
        }
    }

    QQC2.Button {
        icon.name: "document-save"
        text: i18nd("KSysGuardSensorFaces", "Save Settings As Preset")
        onClicked: root.controller.savePreset()
    }

    Flow {
        spacing: Kirigami.Units.smallSpacing

        NewStuff.Button {
            text: i18nd("KSysGuardSensorFaces", "Get new presets...")
            configFile: "systemmonitor-presets.knsrc"
            onEntryEvent: root.controller.availablePresetsModel.reload()
        }

        NewStuff.Button {
            text: i18nd("KSysGuardSensorFaces", "Get New Display Styles...")
            configFile: "systemmonitor-faces.knsrc"
            onEntryEvent: root.controller.availableFacesModel.reload()
        }
    }
}
