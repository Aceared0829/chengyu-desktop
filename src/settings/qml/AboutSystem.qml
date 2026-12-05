// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.ScrollView {
    id: root

    required property var module
    required property var nativeAbout
    required property string chengyuVersion
    required property string distribution
    required property string kernel
    required property string architecture
    required property string sessionProtocol
    required property string frameworksVersion
    required property string qtVersion

    readonly property string desktopName: i18nd("chengyu_about_system", "Chengyu Desktop")
    readonly property string versionLabel: i18nd("chengyu_about_system", "Version %1", chengyuVersion)
    readonly property var systemDetails: [
        { label: i18nd("chengyu_about_system", "Linux distribution"), value: distribution },
        { label: i18nd("chengyu_about_system", "Linux kernel"), value: kernel },
        { label: i18nd("chengyu_about_system", "Architecture"), value: architecture },
        { label: i18nd("chengyu_about_system", "Graphics platform"), value: sessionProtocol },
    ]
    readonly property var runtimeDetails: [
        { label: i18nd("chengyu_about_system", "Qt"), value: qtVersion },
        { label: i18nd("chengyu_about_system", "KDE Frameworks"), value: frameworksVersion },
    ]

    clip: true
    contentWidth: availableWidth
    QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

    background: Item {
        Rectangle {
            anchors.centerIn: parent
            width: Math.max(0, Math.min(parent.width - Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 35))
            height: parent.height
            radius: Kirigami.Units.cornerRadius * 2
            color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.9)
        }
    }

    function hardwareLabel(entry) {
        return entry.localizedLabel().replace(/[:：]\s*$/, "")
    }

    function copyDetails() {
        const lines = [desktopName + " " + chengyuVersion]
        for (const info of systemDetails) {
            lines.push(info.label + ": " + info.value)
        }
        for (let index = 0; index < hardwareRows.count; ++index) {
            const entry = hardwareRows.itemAt(index)?.entry
            if (entry && !entry.isHidden()) {
                lines.push(hardwareLabel(entry) + ": " + entry.localizedValue())
            }
        }
        for (const info of runtimeDetails) {
            lines.push(info.label + ": " + info.value)
        }
        module.copyDetails(lines.join("\n"))
        copiedTimer.restart()
    }

    Timer {
        id: copiedTimer
        interval: 1600
    }

    component DetailRow: RowLayout {
        id: detail

        required property string label
        required property string value
        property bool privateValue: false
        property bool revealed: false

        Layout.fillWidth: true
        spacing: Kirigami.Units.largeSpacing

        QQC2.Label {
            Layout.preferredWidth: Math.min(Kirigami.Units.gridUnit * 9, root.width * 0.29)
            Layout.alignment: Qt.AlignTop
            text: detail.label
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Kirigami.Theme.textColor
            opacity: 0.82
        }

        Kirigami.SelectableLabel {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: !detail.privateValue || detail.revealed
            text: detail.value
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }

        QQC2.Button {
            visible: detail.privateValue && !detail.revealed
            text: i18nd("chengyu_about_system", "Show")
            icon.name: "view-visible-symbolic"
            onClicked: detail.revealed = true
        }
    }

    Item {
        width: root.availableWidth
        implicitHeight: details.implicitHeight + 2 * Kirigami.Units.gridUnit

        ColumnLayout {
            id: details

            anchors.horizontalCenter: parent.horizontalCenter
            y: Kirigami.Units.gridUnit
            width: Math.max(0, Math.min(parent.width - 2 * Kirigami.Units.gridUnit, Kirigami.Units.gridUnit * 33))
            spacing: Kirigami.Units.largeSpacing

            QQC2.Pane {
                Layout.fillWidth: true
                padding: Kirigami.Units.gridUnit

                background: Rectangle {
                    radius: Kirigami.Units.cornerRadius * 2
                    color: Qt.alpha(Kirigami.Theme.highlightColor, 0.08)
                    border.color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
                }

                contentItem: GridLayout {
                    columns: root.width >= Kirigami.Units.gridUnit * 27 ? 2 : 1
                    columnSpacing: Kirigami.Units.gridUnit
                    rowSpacing: Kirigami.Units.largeSpacing

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.gridUnit

                        Rectangle {
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredWidth: Kirigami.Units.iconSizes.huge
                            Layout.preferredHeight: Layout.preferredWidth
                            radius: Kirigami.Units.cornerRadius * 2
                            color: Kirigami.Theme.backgroundColor.hslLightness < 0.5
                                ? Qt.lighter(Kirigami.Theme.backgroundColor, 1.28) : Qt.darker(Kirigami.Theme.highlightColor, 2.6)

                            Image {
                                anchors.fill: parent
                                anchors.margins: Kirigami.Units.smallSpacing
                                source: "qrc:/chengyu/about-system/chengyu-launcher.png"
                                sourceSize.width: 128
                                sourceSize.height: 128
                                fillMode: Image.PreserveAspectFit
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: Kirigami.Units.smallSpacing

                            Kirigami.Heading {
                                Layout.fillWidth: true
                                level: 1
                                text: root.desktopName
                                wrapMode: Text.Wrap
                            }

                            QQC2.Label {
                                text: root.versionLabel
                                font.weight: Font.DemiBold
                            }
                        }
                    }

                    QQC2.Button {
                        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                        text: copiedTimer.running ? i18nd("chengyu_about_system", "Details copied") : i18nd("chengyu_about_system", "Copy Details")
                        icon.name: copiedTimer.running ? "dialog-ok-symbolic" : "edit-copy-symbolic"
                        onClicked: root.copyDetails()
                    }
                }
            }

            Kirigami.Heading {
                Layout.topMargin: Kirigami.Units.smallSpacing
                level: 3
                text: i18nd("chengyu_about_system", "System")
            }

            Repeater {
                model: root.systemDetails
                delegate: DetailRow {
                    required property var modelData
                    label: modelData.label
                    value: modelData.value
                }
            }

            Kirigami.Separator { Layout.fillWidth: true }

            Kirigami.Heading {
                level: 3
                text: i18nd("chengyu_about_system", "Hardware")
            }

            Repeater {
                id: hardwareRows

                model: root.nativeAbout?.hardwareEntries ?? null
                delegate: DetailRow {
                    required property var entry
                    label: root.hardwareLabel(entry)
                    value: privateValue && !revealed ? "" : entry.localizedValue()
                    privateValue: entry.isHidden()
                }
            }

            QQC2.Label {
                Layout.fillWidth: true
                visible: hardwareRows.count === 0
                text: i18nd("chengyu_about_system", "Hardware details are unavailable.")
                wrapMode: Text.Wrap
            }

            Kirigami.Separator { Layout.fillWidth: true }

            QQC2.ToolButton {
                id: runtimeToggle

                checkable: true
                display: QQC2.AbstractButton.TextBesideIcon
                icon.name: checked ? "arrow-down" : (mirrored ? "arrow-left" : "arrow-right")
                text: i18nd("chengyu_about_system", "Runtime components")
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: runtimeToggle.checked

                Repeater {
                    model: root.runtimeDetails
                    delegate: DetailRow {
                        required property var modelData
                        label: modelData.label
                        value: modelData.value
                    }
                }
            }
        }
    }
}
