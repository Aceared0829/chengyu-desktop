#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build_root=${CHENGYU_BUILD_DIR:-"$root/build"}
prefix=${CHENGYU_PREFIX:-"$build_root/install"}
if [[ ${1:-} == --session ]]; then
    lab=$2
    parent=$3
    "$prefix/bin/kwin_wayland" --wayland-display "$parent" --socket chengyu-preview \
        --width 1440 --height 900 --no-lockscreen --no-kactivities >"$lab/kwin.log" 2>&1 &
    kwin_pid=$!
    trap 'jobs -pr | xargs -r kill 2>/dev/null || true' EXIT
    for ((i=0; i<100; i++)); do
        [[ -S $XDG_RUNTIME_DIR/chengyu-preview ]] && break
        kill -0 "$kwin_pid"
        sleep 0.1
    done
    export WAYLAND_DISPLAY=chengyu-preview QT_QPA_PLATFORM=wayland
    dbus-update-activation-environment WAYLAND_DISPLAY XDG_RUNTIME_DIR XDG_CURRENT_DESKTOP QT_QPA_PLATFORM PIPEWIRE_RUNTIME_DIR
    /usr/lib/kactivitymanagerd >"$lab/activity.log" 2>&1 &
    activity_pid=$!
    kded6 >"$lab/kded.log" 2>&1 &
    kded_pid=$!
    "$prefix/bin/plasmashell" --no-respawn >"$lab/plasma.log" 2>&1 &
    shell_pid=$!
    "$prefix/bin/krunner" --daemon >"$lab/krunner.log" 2>&1 &
    /usr/lib/xdg-desktop-portal-kde >"$lab/portal-kde.log" 2>&1 &
    /usr/lib/xdg-desktop-portal >"$lab/portal.log" 2>&1 &
    konsole --separate >"$lab/konsole.log" 2>&1 &
    dolphin --new-window >"$lab/dolphin.log" 2>&1 &
    printf '澄屿预览已启动。日志目录：%s\n' "$lab"
    printf '%s\n' '嵌套预览的电源管理不可用。powerprofilesctl 连接的是宿主机，请在正式会话或源码验收虚拟机里测试电源模式。'
    wait "$kwin_pid"
    exit
fi

[[ -x $prefix/bin/kwin_wayland && -x $prefix/bin/plasmashell && -x $prefix/bin/krunner ]]
runtime=${XDG_RUNTIME_DIR:?请从 Wayland 桌面会话启动}
display=${WAYLAND_DISPLAY:?请从 Wayland 桌面会话启动}
[[ $display == /* ]] && parent=$display || parent=$runtime/$display
[[ -S $parent ]]
lab=$(mktemp -d /tmp/chengyu-preview.XXXXXX)
mkdir -p "$lab"/{home,config,cache,state,runtime,data,xdg,services}
chmod 700 "$lab/runtime"
printf '[KDE]\nLookAndFeelPackage=org.chengyu.desktop\n' >"$lab/config/kdeglobals"
for name in org.freedesktop.impl.portal.PermissionStore org.freedesktop.portal.Documents org.freedesktop.impl.portal.desktop.gtk; do
    source="/usr/share/dbus-1/services/$name.service"
    [[ -f $source ]] && sed '/^SystemdService=/d' "$source" >"$lab/services/$name.service"
done
cat >"$lab/bus.conf" <<EOF
<busconfig>
  <type>session</type>
  <listen>unix:tmpdir=$lab/runtime</listen>
  <servicedir>$lab/services</servicedir>
  <policy context="default">
    <allow send_destination="*"/><allow receive_sender="*"/><allow own="*"/>
  </policy>
</busconfig>
EOF
export CHENGYU_PREFIX="$prefix"
exec env -u DISPLAY -u WAYLAND_SOCKET -u SESSION_MANAGER -u QT_QPA_PLATFORMTHEME -u NOTIFY_SOCKET \
    HOME="$lab/home" XDG_CONFIG_HOME="$lab/config" XDG_CONFIG_DIRS="$lab/config/kdedefaults:$prefix/share/chengyu/xdg-config:$prefix/etc/xdg:$lab/xdg:/etc/xdg" \
    XDG_CACHE_HOME="$lab/cache" XDG_STATE_HOME="$lab/state" XDG_RUNTIME_DIR="$lab/runtime" \
    PIPEWIRE_RUNTIME_DIR="$runtime" \
    XDG_DATA_HOME="$lab/data" XDG_DATA_DIRS="$prefix/share/chengyu/xdg:$prefix/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}" \
    QT_PLUGIN_PATH="$prefix/lib/plugins" QML_IMPORT_PATH="$prefix/lib/qml" QML2_IMPORT_PATH="$prefix/lib/qml" \
    PATH="$prefix/bin:$PATH" CHENGYU_SESSION=1 XDG_CURRENT_DESKTOP=KDE XDG_MENU_PREFIX=plasma- XDG_SESSION_TYPE=wayland KDE_SESSION_VERSION=6 \
    dbus-run-session --config-file="$lab/bus.conf" -- "$0" --session "$lab" "$parent"
