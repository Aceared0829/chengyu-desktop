// SPDX-License-Identifier: GPL-2.0-or-later

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.RadioButton {
    id: card

    required property bool light
    required property color surface
    required property color edge
    readonly property color foreground: Kirigami.Theme.textColor
    readonly property color accent: Kirigami.Theme.highlightColor
    readonly property real hairline: 1 / Screen.devicePixelRatio

    padding: Kirigami.Units.largeSpacing
    spacing: Kirigami.Units.mediumSpacing
    indicator: null
    hoverEnabled: true

    background: Rectangle {
        radius: Kirigami.Units.cornerRadius + Kirigami.Units.smallSpacing
        color: card.checked
            ? Qt.alpha(card.accent, card.down ? 0.22 : 0.13)
            : Qt.alpha(card.foreground, card.down ? 0.14 : card.hovered ? 0.095 : 0.055)
        border.color: card.checked || card.visualFocus ? card.accent : Qt.alpha(card.foreground, card.hovered ? 0.38 : 0.24)
        border.width: card.visualFocus ? 2 * card.hairline : card.hairline
        border.pixelAligned: false
    }

    contentItem: ColumnLayout {
        spacing: card.spacing

        Rectangle {
            id: preview
            Layout.fillWidth: true
            Layout.preferredHeight: 6 * Kirigami.Units.gridUnit
            clip: true
            radius: Kirigami.Units.cornerRadius

            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: card.light ? "#8bbebd" : "#173940" }
                GradientStop { position: 1; color: card.light ? "#d6dfdc" : "#426565" }
            }

            Rectangle {
                width: preview.width * 1.25
                height: preview.height * 0.62
                x: -preview.width * 0.13
                y: preview.height * 0.49
                rotation: -15
                radius: height / 2
                color: card.light ? "#6a9da8" : "#295864"
            }

            Rectangle {
                width: preview.width * 0.9
                height: preview.height * 0.49
                x: preview.width * 0.42
                y: preview.height * 0.04
                rotation: -25
                radius: height / 2
                color: card.light ? "#e0e9df" : "#537975"
                opacity: 0.66
            }

            Rectangle {
                id: miniature
                width: Math.min(preview.width * 0.73, 12 * Kirigami.Units.gridUnit)
                height: preview.height * 0.72
                anchors.centerIn: parent
                color: card.surface
                radius: Kirigami.Units.cornerRadius
                border.color: card.edge
                border.width: card.hairline
                border.pixelAligned: false

                readonly property color detail: card.surface.hslLightness > 0.5 ? "#506970" : "#e3f0ee"

                Row {
                    x: miniature.width * 0.08
                    y: miniature.height * 0.11
                    spacing: Kirigami.Units.smallSpacing

                    Repeater {
                        model: ["#eb514c", "#f6b022", "#56c241"]
                        Rectangle {
                            required property color modelData
                            width: Kirigami.Units.smallSpacing + card.hairline
                            height: width
                            radius: width / 2
                            color: modelData
                        }
                    }
                }

                Rectangle {
                    x: card.hairline
                    y: miniature.height * 0.26
                    width: miniature.width - 2 * card.hairline
                    height: card.hairline
                    color: card.edge
                }

                Rectangle {
                    x: miniature.width * 0.07
                    y: miniature.height * 0.36
                    width: miniature.width * 0.27
                    height: miniature.height * 0.53
                    radius: Kirigami.Units.cornerRadius / 2
                    color: Qt.alpha(miniature.detail, 0.15)
                }

                Column {
                    x: miniature.width * 0.41
                    y: miniature.height * 0.40
                    width: miniature.width * 0.48
                    spacing: miniature.height * 0.11

                    Repeater {
                        model: [0.92, 0.72, 0.83]
                        Rectangle {
                            required property real modelData
                            width: parent.width * modelData
                            height: Math.max(card.hairline, miniature.height * 0.055)
                            radius: height / 2
                            color: Qt.alpha(miniature.detail, 0.34)
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: card.spacing

            QQC2.Label {
                Layout.fillWidth: true
                color: card.foreground
                text: card.text
                textFormat: Text.PlainText
                font.weight: card.checked ? Font.DemiBold : Font.Medium
                elide: Text.ElideRight
            }

            Rectangle {
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                radius: width / 2
                color: card.checked ? card.accent : "transparent"
                border.color: card.checked ? "transparent" : Qt.alpha(card.foreground, 0.30)
                border.width: card.hairline
                border.pixelAligned: false

                Kirigami.Icon {
                    anchors.centerIn: parent
                    width: Kirigami.Units.iconSizes.small
                    height: width
                    source: "object-select-symbolic"
                    isMask: true
                    color: Kirigami.Theme.highlightedTextColor
                    visible: card.checked
                }
            }
        }
    }
}
