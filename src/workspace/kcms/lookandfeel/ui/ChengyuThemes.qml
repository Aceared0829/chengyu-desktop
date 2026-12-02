// SPDX-License-Identifier: LGPL-2.0-only

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kcmutils as KCM
import org.kde.kirigami as Kirigami

KCM.SimpleKCM {
    KCM.ConfigModule.buttons: KCM.ConfigModule.Apply

    Item {
        width: parent.width
        implicitHeight: content.implicitHeight + 2 * Kirigami.Units.largeSpacing

        ColumnLayout {
            id: content

            anchors.top: parent.top
            anchors.topMargin: Kirigami.Units.largeSpacing
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.max(0, Math.min(parent.width - 4 * Kirigami.Units.largeSpacing, 34 * Kirigami.Units.gridUnit))
            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: kcm.themeSaveFailed
                type: Kirigami.MessageType.Error
                text: i18n("Could not save the theme.")
            }

            GridLayout {
                Layout.fillWidth: true
                columns: width >= 21 * Kirigami.Units.gridUnit ? 2 : 1
                uniformCellWidths: true
                columnSpacing: Kirigami.Units.largeSpacing
                rowSpacing: Kirigami.Units.largeSpacing

                Controls.ButtonGroup {
                    id: themes
                }

                Repeater {
                    model: kcm.model

                    ChengyuThemeCard {
                        required property var model

                        Layout.fillWidth: true
                        text: model.display
                        light: model.chengyuPreview.light
                        surface: model.chengyuPreview.surface
                        edge: model.chengyuPreview.edge
                        checked: model.pluginName === kcm.settings.lookAndFeelPackage
                        Controls.ButtonGroup.group: themes
                        onClicked: kcm.previewChengyuTheme(model.pluginName)
                    }
                }
            }
        }
    }
}
