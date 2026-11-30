// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls as Controls
import org.kde.desktop as Desktop

Desktop.ComboBox {
    id: control

    popup.popupType: Controls.Popup.Item

    popup.background: GlassBackdrop {}
}
