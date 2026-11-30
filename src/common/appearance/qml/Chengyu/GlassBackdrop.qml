// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Window
import org.kde.kirigami as Kirigami

Item {
    id: backdrop

    required property Item anchorItem
    required property bool popupVisible
    required property point popupPosition

    readonly property string themeName: typeof chengyuPlasmaTheme === "undefined" ? "" : chengyuPlasmaTheme
    readonly property bool glass: themeName === "chengyu-light-glass" || themeName === "chengyu-dark-glass"
    readonly property color tint: themeName === "chengyu-light-glass" ? Material.lightTint : Material.darkTint
    readonly property Item page: {
        let item = anchorItem
        const content = item?.Window.window?.contentItem
        if (!content) {
            return null
        }

        while (item !== content && item.parent && item.parent !== content) {
            item = item.parent
        }

        const overlay = backdrop.Controls.Overlay.overlay
        if (item === overlay || item === content) {
            // Submenus live in the overlay, which also contains this backdrop.
            // Use the page underneath the overlay; sampling the overlay feeds back into the shader.
            return content.children.find(candidate => candidate !== overlay && candidate.visible
                && candidate.width >= backdrop.width && candidate.height >= backdrop.height) ?? null
        }
        return item
    }
    readonly property bool canBlur: glass && page !== null && GraphicsInfo.shaderType === GraphicsInfo.RhiShader

    implicitWidth: Kirigami.Units.gridUnit * 8

    Kirigami.ShadowedRectangle {
        anchors.fill: parent
        radius: 10
        color: {
            const background = Kirigami.Theme.backgroundColor
            return Qt.rgba(background.r, background.g, background.b, 1)
        }
        border.width: 1
        border.color: Kirigami.ColorUtils.linearInterpolation(color, Kirigami.Theme.textColor, Kirigami.Theme.frameContrast)
        shadow.yOffset: 2
        shadow.color: Qt.rgba(0, 0, 0, 0.3)
        shadow.size: 8
    }

    Loader {
        id: capture

        anchors.fill: parent
        active: backdrop.popupVisible && backdrop.canBlur && width > 0 && height > 0
        sourceComponent: Item {
            readonly property alias status: shader.status

            ShaderEffectSource {
                id: captured
                sourceItem: backdrop.page
                sourceRect: {
                    const origin = backdrop.anchorItem.mapToItem(backdrop.page,
                        backdrop.popupPosition.x + backdrop.x, backdrop.popupPosition.y + backdrop.y)
                    return Qt.rect(origin.x, origin.y, backdrop.width, backdrop.height)
                }
                textureSize: Qt.size(Math.ceil(backdrop.width * backdrop.Screen.devicePixelRatio / 2),
                                     Math.ceil(backdrop.height * backdrop.Screen.devicePixelRatio / 2))
                visible: false
            }

            ShaderEffect {
                id: shader
                anchors.fill: parent
                blending: false
                property var source: captured
                property vector2d surfaceSize: Qt.vector2d(width, height)
                property color tint: backdrop.tint
                fragmentShader: "glass.frag.qsb"
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: capture.item && capture.item.status !== ShaderEffect.Error
        color: "transparent"
        radius: 10
        border.width: 1
        border.color: Qt.rgba(1, 1, 1, 0.16)
    }
}
