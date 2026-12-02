// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick
import org.kde.plasma.wallpapers.image as Wallpaper

Item {
    id: root

    required property var draft
    readonly property var options: draft.options
    readonly property bool slideshow: draft.plugin === "org.kde.slideshow"
    readonly property bool solidColor: draft.plugin === "org.kde.color"

    anchors.fill: parent
    z: 1

    Rectangle {
        anchors.fill: parent
        color: root.options.Color ?? "black"
    }

    Loader {
        anchors.fill: parent
        active: !root.solidColor

        sourceComponent: ImageStackView {
            id: view

            fillMode: root.options.FillMode ?? 2
            configColor: root.options.Color ?? "black"
            blur: root.options.Blur ?? false
            forceImageAnimation: root.options.ForceImageAnimation ?? false
            sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
            source: root.slideshow ? slideshowBackend.image : root.options.Image ?? ""
            wallpaperInterface: QtObject {
                property bool loading
                property color accentColor: "transparent"
            }

            Wallpaper.ImageBackend {
                id: slideshowBackend

                usedInConfig: false
                renderingMode: root.slideshow ? Wallpaper.ImageBackend.SlideShow : Wallpaper.ImageBackend.SingleImage
                dynamicMode: root.options.DynamicMode ?? 0
                targetSize: view.sourceSize
                slidePaths: root.options.SlidePaths ?? []
                slideTimer: root.options.SlideInterval ?? 900
                slideshowMode: root.options.SlideshowMode ?? 0
                slideshowFoldersFirst: root.options.SlideshowFoldersFirst ?? false
                uncheckedSlides: root.options.UncheckedSlides ?? []
            }
        }
    }
}
