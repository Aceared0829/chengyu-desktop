#!/usr/bin/env python3
"""Install the four coordinated Chengyu appearance presets."""

import argparse
import json
from pathlib import Path
import shutil


ROOT = Path(__file__).resolve().parents[1]
DEFAULTS = ROOT / "defaults"
BASE = DEFAULTS / "org.chengyu.desktop"
PRESETS = (
    ("light", "Light", "亮色", False, False),
    ("dark", "Dark", "暗色", True, False),
    ("light-glass", "Light Glass", "亮色玻璃", False, True),
    ("dark-glass", "Dark Glass", "暗色玻璃", True, True),
)

SETTINGS_SURFACES = {"Colors:Window", "Colors:View", "Colors:Header",
                     "Colors:Header][Inactive", "Colors:Complementary"}


def remove_obsolete_resources(prefix):
    # Never remove platform packages when installing into a shared system prefix.
    prefix = prefix.resolve()
    if prefix in (Path("/"), Path("/usr"), Path("/usr/local")) or not (
        prefix / "share/chengyu/appearance/glass.ini"
    ).is_file():
        return

    obsolete = [
        "share/plasma/desktoptheme/MacTahoe-Glass",
        "share/plasma/plasmoids/org.kde.plasma.activitypager",
        "share/plasma/shells/org.kde.plasma.desktop/contents/activitymanager",
        "share/chengyu/notifications/background.svg",
    ]
    for library_root in ("lib", "lib64", "lib/qt6", "lib64/qt6"):
        obsolete.extend(f"{library_root}/{suffix}" for suffix in (
            "qml/org/kde/plasma/activityswitcher",
            "plugins/plasma/applets/org.kde.plasma.showActivityManager.so",
            "plugins/plasma/applets/org.kde.plasma.activitybar.so",
            "plugins/plasma/containmentactions/switchactivity.so",
            "plugins/plasma/kcms/systemsettings/kcm_activities.so",
            "plugins/styles/libchengyuterminalstyle.so",
        ))

    for relative_path in obsolete:
        path = prefix / relative_path
        if not path.parent.resolve().is_relative_to(prefix):
            continue
        if path.is_symlink() or path.is_file():
            path.unlink()
        elif path.is_dir():
            shutil.rmtree(path)


def install_text(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


def transparent_settings_colors(colors):
    lines = []
    surface = False
    for line in colors.splitlines():
        if line.startswith("["):
            surface = line[1:-1] in SETTINGS_SURFACES
        if surface and line.startswith(("BackgroundNormal=", "BackgroundAlternate=")):
            line += ",0"
        lines.append(line)
    return "\n".join(lines) + "\n"


def main(prefix):
    share = prefix / "share"
    material = dict(line.split("=", 1) for line in
                    (DEFAULTS / "appearance/glass.ini").read_text().splitlines()
                    if "=" in line)
    frame = (DEFAULTS / "appearance/glass-background.svg.in").read_text()
    terminal = (DEFAULTS / "konsole/ChengyuGlass.colorscheme.in").read_text()
    base_defaults = (BASE / "contents/defaults").read_text()
    install_text(share / "chengyu/appearance/settings-glass.colors",
                 transparent_settings_colors((BASE / "contents/colors").read_text()))
    for variant, name, chinese, dark, glass in PRESETS:
        package_id = "org.chengyu.desktop" if variant == "dark-glass" else f"org.chengyu.{variant}"
        plasma_id = f"chengyu-{variant}"
        scheme = "ChengyuDark" if dark else "ChengyuLight"
        colors_source = BASE / "contents/colors" if dark else DEFAULTS / "appearance/ChengyuLight.colors"
        colors = colors_source.read_text()
        package = share / "plasma/look-and-feel" / package_id
        shutil.copytree(BASE, package, dirs_exist_ok=True)
        shutil.copyfile(DEFAULTS / "icons/chengyu-launcher.png",
                        package / "contents/splash/chengyu-launcher.png")
        metadata = json.loads((BASE / "metadata.json").read_text())
        metadata["KPlugin"].update({"Id": package_id, "Name": f"Chengyu {name}", "Name[zh_CN]": f"澄屿{chinese}"})
        install_text(package / "metadata.json", json.dumps(metadata, ensure_ascii=False, indent=4) + "\n")
        install_text(package / "contents/colors", colors)
        install_text(package / "contents/defaults", base_defaults
                     .replace("ColorScheme=ChengyuDark", f"ColorScheme={scheme}")
                     .replace("name=chengyu-dark-glass", f"name={plasma_id}")
                     .replace("Theme=breeze-dark", "Theme=breeze-dark" if dark else "Theme=breeze"))
        install_text(share / "color-schemes" / f"{scheme}.colors", colors)

        tint = (material["Tint" if dark else "LightTint"] if glass
                else "26,36,42" if dark else "236,241,246")
        opacity = material["Opacity"] if glass else "1"
        theme = share / "plasma/desktoptheme" / plasma_id
        install_text(theme / "metadata.json", json.dumps({
            "KPlugin": {"Id": plasma_id, "Name": f"Chengyu {name}", "Name[zh_CN]": f"澄屿{chinese}", "Version": "1"},
            "X-Plasma-API": "5.0",
        }, ensure_ascii=False, indent=4) + "\n")
        install_text(theme / "colors", (BASE / "contents/colors").read_text() if glass else colors)
        install_text(theme / "plasmarc", "[Settings]\nFallbackTheme=default\n"
                     "[ContrastEffect]\nenabled=false\n[AdaptiveTransparency]\nenabled=false\n")
        surface = frame.replace("@GLASS_TINT@", tint).replace("@GLASS_OPACITY@", opacity)
        for target in ("widgets/panel-background.svg", "solid/widgets/panel-background.svg",
                       "widgets/background.svg", "widgets/translucentbackground.svg", "widgets/tooltip.svg",
                       "dialogs/background.svg", "solid/dialogs/background.svg"):
            install_text(theme / target, surface)

        terminal_scheme = terminal.replace("@GLASS_TINT@", tint).replace("@GLASS_OPACITY@", opacity)
        terminal_scheme = terminal_scheme.replace("Description=Chengyu Glass", f"Description=Chengyu {name}")
        if not glass:
            terminal_scheme = terminal_scheme.replace("Blur=true", "Blur=false")
        if not dark and not glass:
            terminal_scheme = terminal_scheme.replace("Color=237,245,251", "Color=25,35,48")
        install_text(share / "konsole" / f"{plasma_id}.colorscheme", terminal_scheme)
        if variant == "dark-glass":
            install_text(share / "konsole/ChengyuGlass.colorscheme", terminal_scheme)

    config = prefix / "etc/xdg"
    install_text(config / "plasmarc", "[Theme]\nname=chengyu-dark-glass\n")
    install_text(config / "kwinrc", "[org.kde.kdecoration2]\nlibrary=org.chengyu.decoration\n"
                 "theme=Chengyu\nButtonsOnLeft=XIA\nButtonsOnRight=\n\n"
                 "[Desktops]\nRows=1\n\n[Plugins]\nchengyu-dynamic-workspacesEnabled=true\n")
    install_text(config / "kcminputrc", "[Mouse]\ncursorTheme=WhiteSur-cursors\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix", type=Path)
    parser.add_argument("--prune-legacy", action="store_true", help="Remove old files after a full component install")
    args = parser.parse_args()
    main(args.prefix)
    if args.prune_legacy:
        remove_obsolete_resources(args.prefix)
