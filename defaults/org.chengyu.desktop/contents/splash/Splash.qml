import QtQuick

Rectangle {
    id: root
    color: "#101820"

    property int stage: 0

    Column {
        anchors.centerIn: parent
        spacing: 18

        Image {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 120
            height: 120
            source: "chengyu-launcher.png"
            fillMode: Image.PreserveAspectFit
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Qt.locale().name.startsWith("zh") ? "澄屿桌面" : "Chengyu Desktop"
            color: "#f3f7fa"
            font.pixelSize: 28
            font.weight: Font.DemiBold
        }

        Rectangle {
            id: track
            anchors.horizontalCenter: parent.horizontalCenter
            width: 128
            height: 3
            radius: height / 2
            color: "#354654"

            Rectangle {
                width: track.width * Math.max(0, Math.min(root.stage / 6, 1))
                height: track.height
                radius: track.radius
                color: "#86cfe5"

                Behavior on width {
                    NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
                }
            }
        }
    }
}
