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
GLASS_FOREGROUNDS = {
    "ForegroundInactive": "226,232,238",
    "ForegroundActive": "186,253,240",
    "ForegroundLink": "197,236,253",
    "ForegroundNegative": "255,221,227",
    "ForegroundNeutral": "255,231,188",
    "ForegroundPositive": "178,255,225",
    "ForegroundVisited": "239,224,253",
}
LIGHT_GLASS_FOREGROUNDS = {
    "ForegroundInactive": "57,68,82",
    "ForegroundActive": "17,70,111",
    "ForegroundLink": "16,72,112",
    "ForegroundNegative": "142,25,38",
    "ForegroundNeutral": "103,56,10",
    "ForegroundPositive": "12,77,47",
    "ForegroundVisited": "93,41,113",
}
TERMINAL_LIGHT_COLORS = (
    "42,56,72", "150,34,46", "17,101,65", "111,75,12",
    "26,81,154", "116,58,143", "17,98,106", "55,68,82",
)
TERMINAL_DARK_COLORS = (
    GLASS_FOREGROUNDS["ForegroundInactive"], GLASS_FOREGROUNDS["ForegroundNegative"], GLASS_FOREGROUNDS["ForegroundPositive"],
    GLASS_FOREGROUNDS["ForegroundNeutral"], GLASS_FOREGROUNDS["ForegroundLink"],
    GLASS_FOREGROUNDS["ForegroundVisited"], "183,246,251",
)
TERMINAL_LIGHT_GLASS_COLORS = tuple(LIGHT_GLASS_FOREGROUNDS[role] for role in (
    "ForegroundInactive", "ForegroundNegative", "ForegroundPositive", "ForegroundNeutral",
    "ForegroundLink", "ForegroundVisited", "ForegroundActive",
))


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
        "share/kwin/builtin-effects/tileseditor.json",
    ]
    for library_root in ("lib", "lib64", "lib/qt6", "lib64/qt6"):
        obsolete.extend(f"{library_root}/{suffix}" for suffix in (
            "qml/org/kde/plasma/activityswitcher",
            "qml/org/kde/kwin/tileseditor",
            "plugins/kwin/effects/configs/kwin_tileseditor_config.so",
            "plugins/plasma/applets/org.kde.plasma.showActivityManager.so",
            "plugins/plasma/applets/org.kde.plasma.activitybar.so",
            "plugins/plasma/containmentactions/org.kde.paste.so",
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


def glass_colors(colors, foreground, *, dark, transparent=False):
    foregrounds = GLASS_FOREGROUNDS if dark else LIGHT_GLASS_FOREGROUNDS
    window_colors = colors.partition("[Colors:Window]\n")[2].partition("\n[")[0]
    window_backgrounds = dict(line.split("=", 1) for line in window_colors.splitlines()
                              if line.startswith("Background"))
    lines = []
    section = ""
    for line in colors.splitlines():
        if line.startswith("["):
            section = line[1:-1]
        key, separator, value = line.partition("=")
        if separator and section.startswith("Colors:") and section != "Colors:Selection":
            if key == "ForegroundNormal":
                value = foreground
            else:
                value = foregrounds.get(key, value)
            if not dark and section == "Colors:Complementary":
                value = window_backgrounds.get(key, value)
            if transparent and section in SETTINGS_SURFACES and key in ("BackgroundNormal", "BackgroundAlternate"):
                value += ",0"
            line = key + separator + value
        lines.append(line)
    return "\n".join(lines) + "\n"


def frame_geometry(frame, radius, edge_width, element_prefix=""):
    size = radius * 2 + 2
    values = {
        "SIZE": size, "FAR_EDGE": size - edge_width, "MID_END": radius + 2,
        "RADIUS": radius, "INNER_RADIUS": radius - edge_width,
        "EDGE": edge_width, "PREFIX": element_prefix,
    }
    for key, value in values.items():
        frame = frame.replace(f"@{key}@", str(value))
    return frame


def glass_line_edit(frame, tint, edge, material):
    # The field is drawn over a window that already carries the main glass tint.
    window_alpha = float(material["Opacity"])
    field_alpha = (float(material["DialogOpacity"]) - window_alpha) / (1 - window_alpha) if window_alpha < 1 else 0
    field_alpha = max(0, min(1, field_alpha))
    base = frame_geometry(frame, 6, 1, "base-").replace("@GLASS_TINT@", tint)
    base = (base.replace("@GLASS_OPACITY@", f"{field_alpha:.4g}").replace("@EDGE_COLOR@", edge)
            .replace("@EDGE_OPACITY@", material["DividerOpacity"]))
    header, _, body = base.partition("\n")
    bodies = [body.removesuffix("</svg>\n")]
    accent_frame = frame.replace('fill="#@EDGE_COLOR@"', 'class="ColorScheme-Highlight" fill="currentColor"')
    for prefix, opacity in (("hover-", "0.45"), ("focus-", "1")):
        overlay = frame_geometry(accent_frame, 6, 1, prefix)
        _, _, overlay = overlay.partition("\n")
        bodies.append(overlay.removesuffix("</svg>\n").replace("@GLASS_TINT@", tint)
                      .replace("@GLASS_OPACITY@", "0").replace("@EDGE_OPACITY@", opacity))

    hints = ['  <rect id="hint-focus-over-base" width="1" height="1" fill="none"/>']
    for prefix, horizontal, vertical in (("base-", 8, 5), ("hover-", 1, 1), ("focus-", 1, 1)):
        for side in ("left", "right", "top", "bottom"):
            width, height = (horizontal, 1) if side in ("left", "right") else (1, vertical)
            hints.append(f'  <rect id="{prefix}hint-{side}-margin" width="{width}" height="{height}" fill="none"/>')
    colors = '  <style id="current-color-scheme" type="text/css">.ColorScheme-Highlight { color: #3daee9; }</style>'
    return "\n".join([header, colors, *bodies, *hints, "</svg>", ""])


def main(prefix):
    share = prefix / "share"
    material = dict(line.split("=", 1) for line in
                    (DEFAULTS / "appearance/glass.ini").read_text().splitlines()
                    if "=" in line)
    frame = (DEFAULTS / "appearance/glass-background.svg.in").read_text()
    line = (DEFAULTS / "appearance/line.svg.in").read_text()
    heading = (DEFAULTS / "appearance/plasmoidheading.svg.in").read_text()
    terminal = (DEFAULTS / "konsole/ChengyuGlass.colorscheme.in").read_text()
    base_defaults = (BASE / "contents/defaults").read_text()
    glass_foregrounds = {
        dark: ",".join(str(channel) for channel in bytes.fromhex(material[key]))
        for dark, key in ((True, "Foreground"), (False, "LightForeground"))
    }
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
        if glass:
            foreground = glass_foregrounds[dark]
            install_text(theme / "colors", glass_colors(colors, foreground, dark=dark))
            settings_colors = "settings-glass.colors" if dark else "settings-light-glass.colors"
            install_text(share / "chengyu/appearance" / settings_colors,
                         glass_colors(colors, foreground, dark=dark, transparent=True))
        else:
            install_text(theme / "colors", colors)
        install_text(theme / "plasmarc", "[Settings]\nFallbackTheme=default\n"
                     f"[ContrastEffect]\nenabled=false\n[AdaptiveTransparency]\nenabled={'true' if glass else 'false'}\n")
        edge = material["EdgeOnDark" if dark else "EdgeOnLight"]
        surface = (frame.replace("@GLASS_TINT@", tint).replace("@EDGE_COLOR@", edge)
                   .replace("@EDGE_OPACITY@", material["EdgeOpacity"]))
        general_frame = frame_geometry(surface, 10, 1)
        panel_frame = frame_geometry(surface, int(material["DockRadius"]), float(material["PanelEdgeWidth"]))
        top_frame = frame_geometry(surface, int(material["TopPanelRadius"]), float(material["PanelEdgeWidth"]), "north-")
        panel_body, _, _ = panel_frame.rpartition("</svg>")
        _, _, top_body = top_frame.partition("\n")
        panel_frame = panel_body + top_body
        for target in ("widgets/panel-background.svg", "widgets/background.svg", "widgets/tooltip.svg",
                       "dialogs/background.svg"):
            is_panel = target == "widgets/panel-background.svg"
            target_frame = panel_frame if is_panel else general_frame
            for variant_dir in ("", "solid", "translucent"):
                surface_opacity = "1" if variant_dir == "solid" and is_panel else opacity
                install_text(theme / variant_dir / target, target_frame.replace("@GLASS_OPACITY@", surface_opacity))
        install_text(theme / "widgets/translucentbackground.svg", general_frame.replace("@GLASS_OPACITY@", opacity))
        if glass:
            install_text(theme / "widgets/lineedit.svg", glass_line_edit(frame, tint, edge, material))
        for target, template in (("widgets/line.svg", line), ("widgets/plasmoidheading.svg", heading)):
            install_text(theme / target, template.replace("@EDGE_COLOR@", edge)
                         .replace("@EDGE_OPACITY@", material["DividerOpacity"]))

        terminal_scheme = terminal.replace("@GLASS_TINT@", tint).replace("@GLASS_OPACITY@", opacity)
        terminal_scheme = terminal_scheme.replace("Description=Chengyu Glass", f"Description=Chengyu {name}")
        if not glass:
            terminal_scheme = terminal_scheme.replace("Blur=true", "Blur=false")
        terminal_foreground = glass_foregrounds[dark] if glass or dark else "25,35,48"
        terminal_scheme = terminal_scheme.replace("@FOREGROUND@", terminal_foreground)
        if dark:
            terminal_colors = (*TERMINAL_DARK_COLORS, terminal_foreground)
        elif glass:
            terminal_colors = (*TERMINAL_LIGHT_GLASS_COLORS, terminal_foreground)
        else:
            terminal_colors = TERMINAL_LIGHT_COLORS
        for index, color in enumerate(terminal_colors):
            terminal_scheme += f"\n[Color{index}]\nColor={color}\n\n[Color{index}Intense]\nColor={color}\n"
        install_text(share / "konsole" / f"{plasma_id}.colorscheme", terminal_scheme)
        if variant == "dark-glass":
            install_text(share / "konsole/ChengyuGlass.colorscheme", terminal_scheme)

    config = prefix / "etc/xdg"
    install_text(config / "plasmarc", "[Theme]\nname=chengyu-dark-glass\n")
    install_text(config / "kwinrc", "[org.kde.kdecoration2]\nlibrary=org.chengyu.decoration\n"
                 "theme=Chengyu\nButtonsOnLeft=XIA\nButtonsOnRight=\n\n"
                 "[Desktops]\nRows=1\n\n[Plugins]\nchengyu-dynamic-workspacesEnabled=true\n"
                 "kwin4_effect_shapecornersEnabled=false\n")
    install_text(config / "kcminputrc", (DEFAULTS / "xdg/kcminputrc").read_text())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix", type=Path)
    parser.add_argument("--prune-legacy", action="store_true", help="Remove old files after a full component install")
    args = parser.parse_args()
    main(args.prefix)
    if args.prune_legacy:
        remove_obsolete_resources(args.prefix)
