// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick
import QtQuick.Controls as Controls
import QtTest
import Chengyu as Chengyu

Item {
    id: page

    width: 640
    height: 420
    property string chengyuPlasmaTheme: "chengyu-dark-glass"

    Rectangle {
        anchors.fill: parent
        color: "#eb841f"
    }

    Chengyu.ComboBox {
        id: box
        x: 40
        y: 30
        model: ["First", "Second", "Third"]
    }

    Chengyu.Menu {
        id: menu
        x: 80
        y: 150

        Chengyu.Menu {
            id: submenu
            title: "Submenu"
            Controls.MenuItem { text: "First" }
            Controls.MenuItem { text: "Second" }
        }
    }

    TestCase {
        name: "GlassPopup"
        when: windowShown

        function test_popupAndSubmenu() {
            box.popup.open();
            tryVerify(() => box.popup.opened);
            const backdrop = box.popup.background;
            compare(backdrop.canBlur, page.GraphicsInfo.shaderType === GraphicsInfo.RhiShader);
            const point = backdrop.mapToItem(null, backdrop.width - 15, backdrop.height - 12);
            const image = grabImage(page.Window.window.contentItem);
            const x = Math.round(point.x);
            const y = Math.round(point.y);
            if (backdrop.canBlur) {
                verify(Math.abs(image.red(x, y) - 95) < 18, "The RHI shader must draw the tinted backdrop");
            } else {
                verify(Math.abs(image.blue(x, y) - 31) > 30, "The fallback must cover the orange page");
            }
            box.popup.close();
            tryVerify(() => !box.popup.visible);

            menu.open();
            tryVerify(() => menu.opened);
            submenu.open();
            tryVerify(() => submenu.opened);
            const source = submenu.background.page;
            verify(source !== null);
            for (let item = submenu.background; item; item = item.parent) {
                verify(item !== source, "A submenu cannot capture itself");
            }
            submenu.close();
            menu.close();
        }
    }
}
