// SPDX-License-Identifier: LGPL-2.0-only

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kcmutils as KCM

KCM.SimpleKCM {
    KCM.ConfigModule.buttons: KCM.ConfigModule.NoAdditionalButton

    ColumnLayout {
        Controls.ButtonGroup {
            id: themes
        }

        Repeater {
            model: kcm.model

            Controls.RadioButton {
                required property var model

                Layout.fillWidth: true
                text: model.display
                checked: model.pluginName === kcm.settings.lookAndFeelPackage
                Controls.ButtonGroup.group: themes
                onClicked: {
                    kcm.settings.lookAndFeelPackage = model.pluginName
                    kcm.apply()
                }
            }
        }
    }
}
