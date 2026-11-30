// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami

Item {
    id: backdrop

    required property Item anchorItem
    required property bool popupVisible

    readonly property string themeName: typeof chengyuPlasmaTheme === "undefined" ? "" : chengyuPlasmaTheme
    readonly property bool glass: themeName === "chengyu-light-glass" || themeName === "chengyu-dark-glass"
    readonly property Item page: {
        let item = anchorItem
        const content = item && item.Window.window ? item.Window.window.contentItem : null
        while (item && item.parent && item.parent !== content) {
            item = item.parent
        }
        return item
    }

    implicitWidth: Kirigami.Units.gridUnit * 8

    Loader {
        anchors.fill: parent
        sourceComponent: backdrop.glass && backdrop.page ? glassBackground : solidBackground
    }

    Component {
        id: solidBackground
        Kirigami.ShadowedRectangle {
            radius: Kirigami.Units.cornerRadius
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, Kirigami.Theme.frameContrast)
            shadow.yOffset: 2
            shadow.color: Qt.rgba(0, 0, 0, 0.3)
            shadow.size: 8
        }
    }

    Component {
        id: glassBackground
        Item {
            ShaderEffectSource {
                id: captured
                sourceItem: backdrop.page
                sourceRect: {
                    const point = backdrop.mapToItem(backdrop.page, 0, 0)
                    return Qt.rect(point.x, point.y, backdrop.width, backdrop.height)
                }
                live: backdrop.popupVisible
                hideSource: false
                visible: false
            }

            ShaderEffect {
                anchors.fill: parent
                blending: false
                property var source: captured
                property vector2d pixelStep: Qt.vector2d(1 / Math.max(width, 1), 1 / Math.max(height, 1))
                property vector2d surfaceSize: Qt.vector2d(width, height)
                property color tint: backdrop.themeName === "chengyu-light-glass" ? Material.lightTint : Material.darkTint
                fragmentShader: "glass.frag.qsb"
            }

            Rectangle {
                anchors.fill: parent
                color: "transparent"
                radius: 10
                border.width: 1
                border.color: Qt.rgba(1, 1, 1, 0.16)
            }
        }
    }
}
