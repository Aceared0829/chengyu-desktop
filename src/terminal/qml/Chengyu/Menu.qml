// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import org.kde.desktop as Desktop

Desktop.Menu {
    id: control

    background: GlassBackdrop {
        anchorItem: control.parent
        popupVisible: control.visible
    }
}
