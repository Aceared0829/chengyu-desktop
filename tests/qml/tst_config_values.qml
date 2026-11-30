// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick
import QtTest
import "../../src/desktop/desktoppackage/contents/configuration/ConfigValues.js" as ConfigValues

TestCase {
    name: "ConfigValues"

    property list<string> paths: ["first", "second"]
    property url image: "file:///tmp/wallpaper.png"

    function test_reloadedValuesCompareEqual() {
        verify(ConfigValues.equal(paths, ["first", "second"]))
        verify(ConfigValues.equal(image, "file:///tmp/wallpaper.png"))
        verify(ConfigValues.equal(false, false))
        verify(ConfigValues.equal(undefined, undefined))
    }

    function test_actualChangesStayDistinct() {
        verify(!ConfigValues.equal(paths, ["second", "first"]))
        verify(!ConfigValues.equal(["first,second"], ["first", "second"]))
        verify(!ConfigValues.equal([], ""))
        verify(!ConfigValues.equal(image, "file:///tmp/other.png"))
        verify(!ConfigValues.equal(0, false))
    }
}
