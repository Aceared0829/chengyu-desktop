#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
prefix=${1:?请指定澄屿安装目录}
defaults="$root/defaults"

install -d "$prefix/share/plasma/look-and-feel"
cp -a "$defaults/org.chengyu.desktop" "$prefix/share/plasma/look-and-feel/"
install -Dm644 "$defaults/org.chengyu.desktop/contents/colors" "$prefix/share/color-schemes/ChengyuDark.colors"
install -Dm644 "$defaults/org.chengyu.desktop/contents/colors" "$prefix/share/plasma/desktoptheme/chengyu-dark/colors"
install -Dm644 "$defaults/desktoptheme/chengyu-dark/metadata.json" "$prefix/share/plasma/desktoptheme/chengyu-dark/metadata.json"
cp -a "$defaults/desktoptheme/MacTahoe-Glass" "$prefix/share/plasma/desktoptheme/"
install -Dm644 "$defaults/xdg/breezerc" "$prefix/etc/xdg/breezerc"
install -Dm644 "$defaults/xdg/konsolerc" "$prefix/etc/xdg/konsolerc"
install -Dm644 "$defaults/konsole/ChengyuGlass.profile" "$prefix/share/konsole/ChengyuGlass.profile"
glass_scheme="$defaults/konsole/ChengyuGlass.colorscheme"
install -Dm644 "$glass_scheme" "$prefix/share/konsole/ChengyuGlass.colorscheme"
glass_opacity=$(awk -F= '$1 == "Opacity" { print $2; exit }' "$glass_scheme")
glass_color=$(awk -F= '$0 == "[Background]" { background = 1; next } background && $1 == "Color" { print $2; exit }' "$glass_scheme")
install -d "$prefix/share/chengyu/notifications"
sed -e "s/@GLASS_OPACITY@/$glass_opacity/g" -e "s/@GLASS_COLOR@/rgb($glass_color)/g" \
    "$defaults/notifications/background.svg.in" >"$prefix/share/chengyu/notifications/background.svg"
install -Dm755 "$defaults/bin/konsole" "$prefix/bin/konsole"
install -Dm644 "$defaults/icons/chengyu-launcher.png" "$prefix/share/icons/hicolor/128x128/apps/chengyu-launcher.png"
install -Dm644 "$defaults/applications/org.chengyu.downloads.desktop" "$prefix/share/applications/org.chengyu.downloads.desktop"
install -Dm755 "$defaults/bin/chengyu-open-downloads" "$prefix/bin/chengyu-open-downloads"
