/*
 * SPDX-FileCopyrightText: 2025 Kai Uwe Broulik <kde@broulik.de>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

import QtQuick
import QtQuick.Layouts

import org.kde.kcmutils // KCMLauncher
import org.kde.config as KConfig
import org.kde.plasma.components as PlasmaComponents3
import org.kde.kirigami as Kirigami

import org.kde.plasma.private.brightnesscontrolplugin

PlasmaComponents3.ItemDelegate {
    id: root

    background.visible: highlighted
    highlighted: activeFocus
    hoverEnabled: false

    Accessible.description: currentThemeLabel.text

    contentItem: RowLayout {
        spacing: Kirigami.Units.gridUnit

        Kirigami.Icon {
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: Kirigami.Units.iconSizes.medium
            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
            source: "lighttable"
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: Kirigami.Units.smallSpacing

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                PlasmaComponents3.Label {
                    text: root.text
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }

                PlasmaComponents3.Label {
                    id: currentThemeLabel
                    text: DarkModeControl.currentTheme
                    textFormat: Text.PlainText
                    opacity: 0.75
                    elide: Text.ElideRight
                    Layout.maximumWidth: Kirigami.Units.gridUnit * 8
                }

                PlasmaComponents3.ToolButton {
                    id: kcmButton
                    visible: KConfig.KAuthorized.authorizeControlModule("kcm_lookandfeel")
                    icon.name: "configure"
                    text: i18n("Configure…")
                    Layout.alignment: Qt.AlignRight

                    Keys.onPressed: (event) => {
                        if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            animateClick();
                            event.accepted = true;
                        }
                    }
                    onClicked: KCMLauncher.openSystemSettings("kcm_lookandfeel")
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                Repeater {
                    model: DarkModeControl.themes

                    PlasmaComponents3.Button {
                        id: themeButton
                        required property var modelData
                        readonly property bool selected: modelData.id === DarkModeControl.currentThemeId

                        Layout.fillWidth: true
                        enabled: !DarkModeControl.applying
                        down: pressed || selected
                        hoverEnabled: true
                        text: modelData.name
                        font.pixelSize: Math.round(Kirigami.Theme.smallFont.pixelSize)
                        Accessible.name: modelData.name
                        Accessible.role: Accessible.RadioButton
                        Accessible.checkable: true
                        Accessible.checked: selected

                        leftPadding: Kirigami.Units.smallSpacing
                        rightPadding: Kirigami.Units.smallSpacing
                        topPadding: Kirigami.Units.smallSpacing
                        bottomPadding: Kirigami.Units.smallSpacing

                        background: Rectangle {
                            radius: Kirigami.Units.cornerRadius
                            color: themeButton.selected
                                ? Qt.alpha(Kirigami.Theme.highlightColor, themeButton.pressed ? 0.22 : 0.13)
                                : Qt.alpha(Kirigami.Theme.textColor, themeButton.hovered ? 0.10 : 0.055)
                            border.width: themeButton.visualFocus ? 2 : 1
                            border.color: themeButton.selected || themeButton.visualFocus
                                ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.24)
                        }

                        contentItem: ColumnLayout {
                            spacing: 3

                            Rectangle {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: Kirigami.Units.gridUnit * 2.4
                                Layout.preferredHeight: Kirigami.Units.gridUnit * 1.35
                                radius: 5
                                color: themeButton.modelData.swatch
                                border.width: themeButton.selected ? 2 : 1
                                border.color: themeButton.selected ? Kirigami.Theme.highlightColor : themeButton.modelData.edge

                                Rectangle {
                                    visible: themeButton.modelData.glass
                                    anchors.fill: parent
                                    anchors.margins: 2
                                    radius: 4
                                    color: Qt.rgba(1, 1, 1, 0.14)
                                    border.width: 1
                                    border.color: themeButton.modelData.edge
                                }
                            }

                            PlasmaComponents3.Label {
                                text: themeButton.modelData.name
                                textFormat: Text.PlainText
                                horizontalAlignment: Text.AlignHCenter
                                font.pixelSize: Math.round(Kirigami.Theme.smallFont.pixelSize)
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                                font.weight: themeButton.selected ? Font.DemiBold : Font.Normal
                                color: Kirigami.Theme.textColor
                            }
                        }

                        onClicked: DarkModeControl.applyTheme(modelData.id)
                    }
                }
            }
        }
    }
}
