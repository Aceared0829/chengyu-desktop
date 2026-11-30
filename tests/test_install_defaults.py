#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later

from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class DefaultResourcesTest(unittest.TestCase):
    def test_install_and_upgrade(self):
        with tempfile.TemporaryDirectory() as directory:
            prefix = Path(directory)
            install = ["bash", ROOT / "scripts/install-defaults.sh", prefix]
            subprocess.run(install, check=True)

            legacy = [
                "share/plasma/desktoptheme/MacTahoe-Glass/metadata.json",
                "share/plasma/shells/org.kde.plasma.desktop/contents/activitymanager/ActivityManager.qml",
                "share/chengyu/notifications/background.svg",
                "lib/qt6/plugins/plasma/kcms/systemsettings/kcm_activities.so",
                "lib/plugins/styles/libchengyuterminalstyle.so",
            ]
            for relative_path in legacy:
                path = prefix / relative_path
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
            custom = prefix / "share/plasma/desktoptheme/local-theme/metadata.json"
            custom.parent.mkdir(parents=True)
            custom.write_text("Local theme", encoding="utf-8")

            subprocess.run(install, check=True)
            for relative_path in legacy:
                self.assertTrue((prefix / relative_path).exists(), relative_path)

            subprocess.run([*install, "--prune-legacy"], check=True)
            self.assertEqual(custom.read_text(encoding="utf-8"), "Local theme")
            for relative_path in legacy:
                self.assertFalse((prefix / relative_path).exists(), relative_path)
            for preset in ("chengyu-light", "chengyu-dark", "chengyu-light-glass", "chengyu-dark-glass"):
                self.assertTrue((prefix / "share/plasma/desktoptheme" / preset / "dialogs/background.svg").is_file())


if __name__ == "__main__":
    unittest.main()
