// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick
import QtTest
import Chengyu as Chengyu

TestCase {
    name: "SidebarMaterial"

    function test_solidSurface_data() {
        return [
            { tag: "light", windowColor: "#ecf1f6", overlay: "black" },
            { tag: "dark", windowColor: "#1a242a", overlay: "white" }
        ];
    }

    function test_solidSurface(data) {
        const overlay = Qt.alpha(data.overlay, Chengyu.Material.sidebarSurfaceOpacity);
        const color = Chengyu.Material.sidebarSurface(data.windowColor, false);
        compare(color, Qt.tint(data.windowColor, overlay));
        compare(color.a, 1);
        verify(color !== Qt.alpha(data.windowColor, 1));
    }

    function test_glassKeepsTranslucency() {
        const overlay = Qt.alpha("white", Chengyu.Material.sidebarSurfaceOpacity);
        compare(Chengyu.Material.sidebarSurface(Chengyu.Material.lightDialogTint, true), overlay);
        compare(Chengyu.Material.sidebarSurface(Chengyu.Material.darkDialogTint, true), overlay);
    }
}
