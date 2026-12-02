/*
    SPDX-FileCopyrightText: 2025 Vlad Zahorodnii <vlad.zahorodnii@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/
pragma ComponentBehavior: Bound

import QtQuick
import org.kde.plasma.wallpapers.image

BaseMediaComponent {
    id: dayNightComponent
    blurSource: blurLoader.item

    required property var scheduleConfiguration

    readonly property alias status: dayNightView.status

    DayNightView {
        id: dayNightView
        anchors.fill: parent
        fillMode: dayNightComponent.fillMode
        snapshot: dayNightWallpaper.snapshot
    }

    DayNightWallpaper {
        id: dayNightWallpaper
        initialState: dayNightComponent.scheduleConfiguration?.DarkLightScheduleState ?? ""
        source: dayNightComponent.source

        onStateChanged: () => {
            const config = dayNightComponent.scheduleConfiguration;
            if (config && config.DarkLightScheduleState !== state) {
                config.DarkLightScheduleState = state;
                config.writeConfig();
            }
        }
    }

    Loader {
        id: blurLoader
        anchors.fill: parent
        active: dayNightComponent.blurEnabled
        sourceComponent: Image {
            asynchronous: true
            cache: false
            autoTransform: true
            fillMode: Image.PreserveAspectCrop
            source: dayNightWallpaper.snapshot.bottom
            sourceSize: dayNightComponent.sourceSize
            visible: false
        }
    }
}
