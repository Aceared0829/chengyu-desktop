#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
prefix=${1:?请指定澄屿安装目录}
defaults="$root/defaults"

install -d "$prefix/share/plasma/look-and-feel"
cp -a "$defaults/org.chengyu.desktop" "$prefix/share/plasma/look-and-feel/"
install -Dm644 "$defaults/icons/chengyu-launcher.png" \
    "$prefix/share/plasma/look-and-feel/org.chengyu.desktop/contents/splash/chengyu-launcher.png"
install -Dm644 "$defaults/xdg/ksplashrc" "$prefix/etc/xdg/ksplashrc"
login_theme="$prefix/share/sddm/themes/chengyu"
install -d "$login_theme"
install -m644 "$root/src/desktop/sddm-theme/"*.qml "$login_theme/"
install -m644 "$defaults/sddm/chengyu/"* "$defaults/icons/chengyu-launcher.png" "$login_theme/"
install -Dm644 "$root/src/desktop/sddm-theme/faces/.face.icon" "$login_theme/faces/.face.icon"
install -Dm644 "$defaults/sddm/50-chengyu.conf" "$prefix/share/chengyu/sddm/50-chengyu.conf"
install -d "$prefix/share/plymouth/themes/chengyu"
install -m644 "$defaults/plymouth/chengyu/"* "$prefix/share/plymouth/themes/chengyu/"
install -Dm644 "$defaults/org.chengyu.desktop/contents/colors" "$prefix/share/color-schemes/ChengyuDark.colors"
install -Dm644 "$defaults/org.chengyu.desktop/contents/colors" "$prefix/share/plasma/desktoptheme/chengyu-dark/colors"
install -Dm644 "$defaults/desktoptheme/chengyu-dark/metadata.json" "$prefix/share/plasma/desktoptheme/chengyu-dark/metadata.json"
cp -a "$defaults/desktoptheme/MacTahoe-Glass" "$prefix/share/plasma/desktoptheme/"
install -Dm644 "$defaults/xdg/breezerc" "$prefix/etc/xdg/breezerc"
install -Dm644 "$defaults/xdg/konsolerc" "$prefix/etc/xdg/konsolerc"
install -Dm644 "$defaults/konsole/ChengyuGlass.profile" "$prefix/share/konsole/ChengyuGlass.profile"
glass_material="$defaults/appearance/glass.ini"
install -Dm644 "$glass_material" "$prefix/share/chengyu/appearance/glass.ini"
glass_opacity=$(awk -F= '$1 == "Opacity" { print $2; exit }' "$glass_material")
glass_tint=$(awk -F= '$1 == "Tint" { print $2; exit }' "$glass_material")
sed -e "s/@GLASS_OPACITY@/$glass_opacity/g" -e "s/@GLASS_TINT@/$glass_tint/g" \
    "$defaults/konsole/ChengyuGlass.colorscheme.in" >"$prefix/share/konsole/ChengyuGlass.colorscheme"
install -d "$prefix/share/chengyu/notifications"
sed -e "s/@GLASS_OPACITY@/$glass_opacity/g" -e "s/@GLASS_TINT@/$glass_tint/g" \
    "$root/src/workspace/applets/notifications/glass-background.svg.in" >"$prefix/share/chengyu/notifications/background.svg"
install -Dm755 "$root/src/terminal/konsole" "$prefix/bin/konsole"
install -Dm644 "$defaults/icons/chengyu-launcher.png" "$prefix/share/icons/hicolor/128x128/apps/chengyu-launcher.png"
install -Dm644 "$defaults/applications/org.chengyu.downloads.desktop" "$prefix/share/applications/org.chengyu.downloads.desktop"
install -Dm755 "$defaults/bin/chengyu-open-downloads" "$prefix/bin/chengyu-open-downloads"
