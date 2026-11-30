// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window

    title: welcomeTitle
    width: 540
    height: 350
    minimumWidth: 440
    minimumHeight: 320
    visible: true
    color: "transparent"
    background: Rectangle { color: welcomeSurface }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 36
        spacing: 18

        Item { Layout.fillHeight: true }

        Image {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 80
            Layout.preferredHeight: 80
            source: welcomeIcon
            sourceSize: Qt.size(160, 160)
            fillMode: Image.PreserveAspectFit
            mipmap: true
        }

        Label {
            Layout.fillWidth: true
            text: welcomeTitle
            color: welcomeForeground
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 26
            font.weight: Font.DemiBold
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            text: welcomeChinese ? "从顶栏打开应用，在系统设置中切换澄屿主题。"
                : "Open apps from the top bar and switch Chengyu themes in System Settings."
            color: welcomeForeground
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
        }

        Item { Layout.fillHeight: true }

        Button {
            id: startButton
            Layout.alignment: Qt.AlignHCenter
            text: welcomeChinese ? "开始使用" : "Get started"
            padding: 12
            contentItem: Label {
                text: startButton.text
                color: welcomeForeground
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            background: Rectangle {
                implicitWidth: 112
                implicitHeight: 38
                radius: 6
                color: Qt.alpha(welcomeForeground, startButton.down ? 0.23 : startButton.hovered ? 0.17 : 0.12)
                border.width: 1 / window.screen.devicePixelRatio
                border.pixelAligned: false
                border.color: Qt.alpha(welcomeForeground, startButton.visualFocus ? 0.72 : 0.32)
            }
            onClicked: window.close()
        }
    }
}
