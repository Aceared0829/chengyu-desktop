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
install -Dm644 "$defaults/icons/chengyu-launcher.png" "$prefix/share/icons/hicolor/128x128/apps/chengyu-launcher.png"
install -Dm644 "$defaults/applications/org.chengyu.downloads.desktop" "$prefix/share/applications/org.chengyu.downloads.desktop"
install -Dm755 "$defaults/bin/chengyu-open-downloads" "$prefix/bin/chengyu-open-downloads"
