// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls as Controls
import org.kde.desktop as Desktop

Desktop.Menu {
    id: control

    popupType: Controls.Popup.Item

    background: GlassBackdrop {
        anchorItem: control.parent
        popupVisible: control.visible
        popupPosition: Qt.point(control.x, control.y)
    }
}
