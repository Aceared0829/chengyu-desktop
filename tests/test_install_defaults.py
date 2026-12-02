#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later

from configparser import ConfigParser
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from xml.etree import ElementTree


ROOT = Path(__file__).resolve().parents[1]


class DefaultResourcesTest(unittest.TestCase):
    def test_viewer_launchers_keep_arguments_and_load_the_chengyu_style(self):
        with tempfile.TemporaryDirectory() as directory:
            prefix = Path(directory) / "install"
            subprocess.run(["bash", ROOT / "scripts/install-defaults.sh", prefix], check=True)
            binaries = prefix / "libexec/chengyu-suite"
            binaries.mkdir(parents=True)
            for app in ("gwenview", "okular"):
                with self.subTest(app=app):
                    binary = binaries / app
                    binary.write_text(
                        '#!/bin/bash\nprintf "%s\\n" "${0##*/}" "$QT_PLUGIN_PATH" "$@"\n',
                        encoding="utf-8",
                    )
                    binary.chmod(0o755)
                    env = dict(os.environ, CHENGYU_SESSION="1", QT_PLUGIN_PATH="/other/qt/plugins")
                    arguments = ["--", "/path with spaces/document"]
                    output = subprocess.check_output([prefix / "bin" / app, *arguments], env=env, text=True)
                    self.assertEqual(
                        output.splitlines(),
                        [app, f"{prefix}/lib/plugins:/other/qt/plugins", "-style", "ChengyuSuite", *arguments],
                    )

    def test_session_archives_only_shadowed_preset_resources(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            prefix = root / "install"
            data = root / "user-data"
            cache = root / "cache"
            state = root / "state"
            config = root / "config"
            config.mkdir()
            appearance = "[Theme]\nname=chengyu-light-glass\n[Wallpapers]\nusersWallpapers=custom.jpg\n"
            (config / "plasmarc").write_text(appearance, encoding="utf-8")
            subprocess.run(["bash", ROOT / "scripts/install-defaults.sh", prefix], check=True)
            launcher = prefix / "bin/start-chengyu"
            shutil.copy2(ROOT / "sessions/start-chengyu", launcher)
            session = prefix / "bin/startplasma-wayland"
            session.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
            session.chmod(0o755)

            shadowed = (
                "plasma/desktoptheme/chengyu-light-glass/widgets/panel-background.svg",
                "plasma/look-and-feel/org.chengyu.light-glass/contents/defaults",
                "color-schemes/ChengyuLight.colors",
                "konsole/chengyu-light-glass.colorscheme",
            )
            unrelated = (
                "plasma/desktoptheme/custom/colors",
                "plasma/look-and-feel/org.example.desktop/contents/defaults",
                "color-schemes/Custom.colors",
                "konsole/ChengyuGlass.profile",
            )
            for name in (*shadowed, *unrelated):
                path = data / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(name, encoding="utf-8")
            installed_text = {name: (prefix / "share" / name).read_bytes() for name in shadowed}
            valid_link = data / "color-schemes/ChengyuDark.colors"
            valid_link.symlink_to(prefix / "share/color-schemes/ChengyuDark.colors")
            cache.mkdir()
            stale_cache = cache / "plasma_theme_chengyu-light-glass.kcache"
            stale_cache.write_bytes(b"old panel image")
            unrelated_cache = cache / "plasma_theme_custom.kcache"
            unrelated_cache.write_bytes(b"other panel image")

            env = dict(os.environ, HOME=str(root), XDG_CONFIG_HOME=str(config), XDG_DATA_HOME=str(data),
                       XDG_CACHE_HOME=str(cache), XDG_STATE_HOME=str(state), DBUS_SESSION_BUS_ADDRESS="test:address")
            for _ in range(2):
                subprocess.run(["bash", launcher], env=env, check=True)
            backup, = (state / "chengyu").glob("appearance-backup.*")
            for name in shadowed:
                self.assertFalse((data / name).exists())
                self.assertEqual((backup / "data" / name).read_text(encoding="utf-8"), name)
                self.assertEqual((prefix / "share" / name).read_bytes(), installed_text[name])
            for name in unrelated:
                self.assertEqual((data / name).read_text(encoding="utf-8"), name)
            self.assertTrue(valid_link.is_symlink())
            self.assertEqual((config / "plasmarc").read_text(encoding="utf-8"), appearance)
            self.assertFalse(stale_cache.exists())
            self.assertEqual((backup / "cache" / stale_cache.name).read_bytes(), b"old panel image")
            self.assertEqual(unrelated_cache.read_bytes(), b"other panel image")

    @unittest.skipUnless(shutil.which("kreadconfig6") and shutil.which("dbus-run-session"),
                         "requires KDE Plasma session tooling")
    def test_session_start_preserves_user_preferences(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            prefix = root / "install"
            user_config = root / "config"
            user_config.mkdir()
            subprocess.run(["bash", ROOT / "scripts/install-defaults.sh", prefix], check=True)
            (prefix / "bin").mkdir(exist_ok=True)
            launcher = prefix / "bin/start-chengyu"
            shutil.copy2(ROOT / "sessions/start-chengyu", launcher)
            session = prefix / "bin/startplasma-wayland"
            session.write_text("#!/bin/sh\nset -e\n"
                               'test "$CHENGYU_PREFIX" = "${0%/bin/startplasma-wayland}"\n'
                               "kreadconfig6 --file kdeglobals --group KDE --key LookAndFeelPackage\n"
                               "kreadconfig6 --file plasmarc --group Theme --key name\n"
                               "kreadconfig6 --file startkderc --group General --key systemdBoot\n"
                               "kreadconfig6 --file kcminputrc --group Libinput --group Defaults --group Touchpad --key ClickMethod\n"
                               "kreadconfig6 --file kcminputrc --group Libinput --group Defaults --group Touchpad --key NaturalScroll\n", encoding="utf-8")
            session.chmod(0o755)
            env = dict(os.environ, HOME=str(root), XDG_CONFIG_HOME=str(user_config),
                       CHENGYU_PREFIX=str(root / "old-install"))
            defaults = subprocess.check_output(["bash", launcher], env=env, text=True)
            self.assertEqual(defaults.splitlines(), ["org.chengyu.desktop", "chengyu-dark-glass", "false", "2", "true"])
            self.assertEqual(list(user_config.iterdir()), [])

            preferences = {
                "kdeglobals": "[KDE]\nLookAndFeelPackage=custom-preset\nAutomaticLookAndFeel=true\nwidgetStyle=Fusion\n",
                "plasmarc": "[Theme]\nname=custom-plasma-theme\n",
                "startkderc": "[General]\nsystemdBoot=force\n",
                "kcminputrc": "[Mouse]\ncursorTheme=Breeze\n",
                "kwinrc": "[org.kde.kdecoration2]\nButtonsOnLeft=\nButtonsOnRight=IAX\n",
                "kglobalshortcutsrc": "[kwin]\nWalk Through Windows=Meta+Y,Alt+Tab,Walk Through Windows\n",
            }
            for name, content in preferences.items():
                (user_config / name).write_text(content, encoding="utf-8")
            subprocess.run(["bash", ROOT / "scripts/install-defaults.sh", prefix], check=True, env=env)
            saved = subprocess.check_output(["bash", launcher], env=env, text=True)
            self.assertEqual(saved.splitlines(), ["custom-preset", "custom-plasma-theme", "force", "2", "true"])
            self.assertEqual({path.name: path.read_text(encoding="utf-8") for path in user_config.iterdir()}, preferences)

    def test_session_migrates_factory_shortcuts_before_start(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            prefix = root / "install"
            config_home = root / "config"
            legacy = config_home / "chengyu-desktop"
            legacy.mkdir(parents=True)
            shared = config_home / "kglobalshortcutsrc"
            shared.write_text("[kwin]\nOverview=Meta+O,Meta+O,Shared binding\n", encoding="utf-8")
            config = legacy / "kglobalshortcutsrc"
            config.write_text(
                "[kwin]\n"
                r"Walk Through Windows=Alt+Tab\tMeta+R,Alt+Tab\tMeta+R,Window switcher" "\n"
                "Walk Through Windows (Reverse)=none,Alt+Shift+Tab,Disabled by the user\n"
                "Edit Tiles=Ctrl+Shift+T,Ctrl+Shift+T,Retired action\n"
                "[services][org.kde.krunner.desktop]\n"
                r"_launch=Alt+Space\tAlt+F2\tSearch,Alt+Space\tAlt+F2\tSearch,KRunner" "\n"
                "RunClipboard=Meta+C,none,Custom binding\n",
                encoding="utf-8",
            )
            subprocess.run(["bash", ROOT / "scripts/install-defaults.sh", prefix], check=True)
            launcher = prefix / "bin/start-chengyu"
            shutil.copy2(ROOT / "sessions/start-chengyu", launcher)
            session = prefix / "bin/startplasma-wayland"
            session.write_text('#!/bin/bash\ncat "$XDG_CONFIG_HOME/kglobalshortcutsrc"\n', encoding="utf-8")
            session.chmod(0o755)
            env = dict(os.environ, HOME=str(root), XDG_CONFIG_HOME=str(config_home), DBUS_SESSION_BUS_ADDRESS="test:address")
            expected = (
                "[kwin]\n"
                "Walk Through Windows (Reverse)=none,Alt+Shift+Tab,Disabled by the user\n"
                "[services][org.kde.krunner.desktop]\n"
                "RunClipboard=Meta+C,none,Custom binding\n"
            )
            for _ in range(2):
                self.assertEqual(subprocess.check_output(["bash", launcher], env=env, text=True), expected)
            self.assertEqual(shared.read_text(encoding="utf-8"), "[kwin]\nOverview=Meta+O,Meta+O,Shared binding\n")

    @unittest.skipUnless(shutil.which("kreadconfig6"), "requires KDE configuration tooling")
    def test_session_inherits_input_configuration(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            prefix = root / "install"
            user_config = root / "config"
            data_home = root / "data"
            original = user_config / "fcitx5"
            original.mkdir(parents=True)
            profile = "[Groups/0]\nDefaultIM=custom-engine\n"
            (original / "profile").write_text(profile, encoding="utf-8")
            (user_config / "kwinrc").write_text("[Wayland]\nInputMethod=custom.desktop\n", encoding="utf-8")
            subprocess.run(["bash", ROOT / "scripts/install-defaults.sh", prefix], check=True)
            launcher = prefix / "bin/start-chengyu"
            shutil.copy2(ROOT / "sessions/start-chengyu", launcher)
            session = prefix / "bin/startplasma-wayland"
            session.write_text(
                "#!/bin/bash\n"
                "set -eu\n"
                'printf "%s\\n" "$XDG_CONFIG_HOME" "${FCITX_CONFIG_HOME-}" "${QT_IM_MODULE-}"\n'
                "kreadconfig6 --file kwinrc --group Wayland --key InputMethod\n"
                'IFS=: read -ra dirs <<< "$XDG_CONFIG_DIRS"\n'
                'for config in "${FCITX_CONFIG_HOME:-$XDG_CONFIG_HOME/fcitx5}" "${dirs[@]/%//fcitx5}"; do\n'
                '    if [[ -r $config/profile ]]; then cat "$config/profile"; break; fi\n'
                "done\n",
                encoding="utf-8",
            )
            session.chmod(0o755)
            env = dict(os.environ, HOME=str(root), XDG_CONFIG_HOME=str(user_config),
                       XDG_CONFIG_DIRS=str(root / "system-config"), XDG_DATA_HOME=str(data_home),
                       XDG_DATA_DIRS=str(root / "system-data"), DBUS_SESSION_BUS_ADDRESS="test:address",
                       QT_IM_MODULE="ibus")
            env.pop("FCITX_CONFIG_HOME", None)

            def start(**overrides):
                return subprocess.check_output(["bash", launcher], env=env | overrides, text=True).splitlines()

            legacy = user_config / "chengyu-desktop"
            self.assertEqual(start(), [str(user_config), "", "ibus", "custom.desktop", *profile.splitlines()])
            self.assertFalse(legacy.exists())

            legacy.mkdir()
            self.assertEqual(start(), [str(legacy), str(original), "ibus", "custom.desktop", *profile.splitlines()])
            self.assertFalse((legacy / "fcitx5").exists())

            legacy_fcitx = legacy / "fcitx5"
            legacy_fcitx.mkdir()
            (legacy_fcitx / "profile").write_text("[Groups/0]\nDefaultIM=legacy-engine\n", encoding="utf-8")
            (legacy / "kwinrc").write_text("[Wayland]\nInputMethod=\n", encoding="utf-8")
            self.assertEqual(start(), [str(legacy), "", "ibus", "", "[Groups/0]", "DefaultIM=legacy-engine"])
            self.assertEqual(start(FCITX_CONFIG_HOME=str(original)),
                             [str(legacy), str(original), "ibus", "", *profile.splitlines()])
            self.assertEqual((original / "profile").read_text(encoding="utf-8"), profile)

            clean_home = root / "clean-config"
            self.assertEqual(start(XDG_CONFIG_HOME=str(clean_home)), [str(clean_home), "", "ibus", ""])
            engine = data_home / "fcitx5/inputmethod/wowtype.conf"
            engine.parent.mkdir(parents=True)
            engine.touch()
            self.assertIn("DefaultIM=wowtype", start(XDG_CONFIG_HOME=str(clean_home), QT_IM_MODULE="fcitx"))
            self.assertEqual(start(), [str(legacy), "", "ibus", "", "[Groups/0]", "DefaultIM=legacy-engine"])
            self.assertFalse(clean_home.exists())

    def test_text_on_glass_and_light_selection(self):
        def rgb(value):
            return tuple(map(int, value.split(",")[:3]))

        def luminance(color):
            channels = (channel / 255 for channel in color)
            linear = (channel / 12.92 if channel <= 0.04045 else ((channel + 0.055) / 1.055) ** 2.4
                      for channel in channels)
            return sum(weight * channel for weight, channel in zip((0.2126, 0.7152, 0.0722), linear))

        def contrast(first, second):
            dark, light = sorted((luminance(first), luminance(second)))
            return (light + 0.05) / (dark + 0.05)

        with tempfile.TemporaryDirectory() as directory:
            prefix = Path(directory)
            subprocess.run(["bash", ROOT / "scripts/install-defaults.sh", prefix], check=True)
            material = ConfigParser()
            material.read(prefix / "share/chengyu/appearance/glass.ini")
            opacity = material.getfloat("Glass", "Opacity")
            themes = prefix / "share/plasma/desktoptheme"
            for variant, tint_key in (("light-glass", "LightTint"), ("dark-glass", "Tint")):
                tint = rgb(material["Glass"][tint_key])
                palette = ConfigParser()
                palette.read(themes / f"chengyu-{variant}/colors")
                settings_palette = ConfigParser()
                scheme = "settings-light-glass.colors" if variant == "light-glass" else "settings-glass.colors"
                settings_palette.read(prefix / "share/chengyu/appearance" / scheme)
                terminal = ConfigParser()
                terminal.read(prefix / f"share/konsole/chengyu-{variant}.colorscheme")
                for backdrop in (0, 255):
                    surface = tuple(channel * opacity + backdrop * (1 - opacity) for channel in tint)
                    for role in ("ForegroundNormal", "ForegroundInactive", "ForegroundLink", "ForegroundNegative",
                                 "ForegroundActive", "ForegroundNeutral", "ForegroundPositive", "ForegroundVisited"):
                        with self.subTest(variant=variant, backdrop=backdrop, role=role):
                            foreground = rgb(palette["Colors:Window"][role])
                            self.assertEqual(foreground, rgb(settings_palette["Colors:Window"][role]))
                            self.assertGreaterEqual(contrast(foreground, surface), 4.5)
                    self.assertGreaterEqual(contrast(rgb(terminal["Foreground"]["Color"]), surface), 4.5)

            light = ConfigParser()
            light.read(themes / "chengyu-light/colors")
            selection = light["Colors:Selection"]
            for role in ("ForegroundNormal", "ForegroundInactive", "ForegroundLink", "ForegroundNegative"):
                with self.subTest(selection_role=role):
                    self.assertGreaterEqual(contrast(rgb(selection[role]), rgb(selection["BackgroundNormal"])), 4.5)

    def test_install_and_upgrade(self):
        with tempfile.TemporaryDirectory() as directory:
            prefix = Path(directory)
            install = ["bash", ROOT / "scripts/install-defaults.sh", prefix]
            subprocess.run(install, check=True)

            launcher = ConfigParser()
            launcher.read(prefix / "share/chengyu/xdg/applications/org.kde.plasma-welcome.desktop", encoding="utf-8")
            self.assertEqual(launcher["Desktop Entry"]["Exec"], "chengyu-welcome")
            self.assertTrue(launcher["Desktop Entry"].getboolean("Hidden"))
            services = ConfigParser()
            services.read(prefix / "share/chengyu/xdg-config/kded5rc")
            self.assertFalse(services["Module-kded_plasma_welcome"].getboolean("autoload"))
            compositor = ConfigParser()
            compositor.read(prefix / "etc/xdg/kwinrc")
            self.assertFalse(compositor["Plugins"].getboolean("kwin4_effect_shapecornersEnabled"))
            layout = prefix / "share/plasma/look-and-feel/org.chengyu.desktop/contents/layouts/org.kde.plasma.desktop-layout.js"
            self.assertNotIn("org.kde.plasma.kickerdash", layout.read_text(encoding="utf-8"))
            glass_theme = prefix / "share/plasma/desktoptheme/chengyu-dark-glass"
            translucent_panel = ElementTree.parse(glass_theme / "widgets/panel-background.svg").getroot()
            opaque_panel = ElementTree.parse(glass_theme / "solid/widgets/panel-background.svg").getroot()
            self.assertLess(float(translucent_panel[0].get("fill-opacity")), 1.0)
            self.assertEqual(float(opaque_panel[0].get("fill-opacity")), 1.0)
            for variant in ("light-glass", "dark-glass"):
                line_edit = ElementTree.parse(
                    prefix / f"share/plasma/desktoptheme/chengyu-{variant}/widgets/lineedit.svg"
                ).getroot()
                elements = {node.get("id"): node for node in line_edit.iter() if node.get("id")}
                with self.subTest(variant=variant):
                    self.assertIn("hint-focus-over-base", elements)
                    self.assertIn("base-hint-left-margin", elements)
                    self.assertEqual(elements["focus-top"][1].get("class"), "ColorScheme-Highlight")
                    base = next(node for node in line_edit if elements["base-center"] in node)
                    self.assertGreater(float(base.get("fill-opacity")), 0)
                    self.assertLess(float(base.get("fill-opacity")), 1)
            for variant in ("", "solid", "translucent"):
                panel = ElementTree.parse(glass_theme / variant / "widgets/panel-background.svg").getroot()
                elements = {node.get("id"): node for node in panel.iter() if node.get("id")}
                for prefix_id, radius in (("", "14"), ("north-", "8")):
                    with self.subTest(variant=variant, prefix=prefix_id):
                        corner = elements[f"{prefix_id}topleft"][0]
                        mask = elements[f"mask-{prefix_id}topleft"]
                        self.assertEqual(corner.get("d"), mask.get("d"))
                        self.assertIn(f"A {radius},{radius} 0 0 0", mask.get("d"))
                        self.assertEqual(elements[f"{prefix_id}top"][1].get("height"), "0.75")

            legacy = [
                "share/plasma/desktoptheme/MacTahoe-Glass/metadata.json",
                "share/plasma/shells/org.kde.plasma.desktop/contents/activitymanager/ActivityManager.qml",
                "share/chengyu/notifications/background.svg",
                "share/kwin/builtin-effects/tileseditor.json",
                "lib/qt6/qml/org/kde/kwin/tileseditor/qmldir",
                "lib/qt6/plugins/kwin/effects/configs/kwin_tileseditor_config.so",
                "lib/qt6/plugins/plasma/kcms/systemsettings/kcm_activities.so",
                "lib/plugins/plasma/containmentactions/org.kde.paste.so",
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
