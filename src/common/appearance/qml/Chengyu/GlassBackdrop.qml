// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import org.kde.kirigami as Kirigami

Rectangle {
    readonly property string themeName: typeof chengyuPlasmaTheme === "undefined" ? "" : chengyuPlasmaTheme
    readonly property bool glass: themeName === "chengyu-light-glass" || themeName === "chengyu-dark-glass"
    readonly property color tint: themeName === "chengyu-light-glass" ? Material.lightPopupTint : Material.darkPopupTint

    implicitWidth: Kirigami.Units.gridUnit * 8
    radius: 10
    // A stronger tint keeps page labels from competing with popup text.
    // Sampling the scene again can capture the popup or an incomplete frame.
    color: glass ? tint : Qt.alpha(Kirigami.Theme.backgroundColor, 1)
    border.width: 1 / Screen.devicePixelRatio
    border.pixelAligned: false
    border.color: Material.edge(color)
}
