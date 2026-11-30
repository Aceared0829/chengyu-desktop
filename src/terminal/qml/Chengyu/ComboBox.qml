// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import org.kde.desktop as Desktop

Desktop.ComboBox {
    id: control

    popup.background: GlassBackdrop {
        anchorItem: control
        popupVisible: control.popup.visible
    }
}
