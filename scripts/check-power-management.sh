#!/usr/bin/env bash
set -euo pipefail

prefix=${1:-}
config_dirs=${XDG_CONFIG_DIRS:-/etc/xdg}
if [[ -n $prefix ]]; then
    config_dirs="$prefix/share/chengyu/xdg-config:$prefix/etc/xdg:$config_dirs"
fi

# Follow the default Chengyu session's XDG autostart precedence.
config_home="${XDG_CONFIG_HOME:-$HOME/.config}"
if [[ -d $config_home/chengyu-desktop ]]; then
    config_dirs="$config_home:$config_dirs"
    config_home+=/chengyu-desktop
fi
IFS=: read -r -a config_paths <<< "$config_dirs"
autostart_entry=
for config_path in "$config_home" "${config_paths[@]}"; do
    if [[ $config_path == /* && -r $config_path/autostart/powerdevil.desktop ]]; then
        autostart_entry="$config_path/autostart/powerdevil.desktop"
        break
    fi
done
if [[ ! -x /usr/lib/org_kde_powerdevil || -z $autostart_entry ]]; then
    printf '%s\n' '电源管理：未找到 PowerDevil 或其会话自启动项，请检查 powerdevil 软件包。' >&2
elif kreadconfig6 --file "$autostart_entry" --group 'Desktop Entry' --key Hidden --type bool --default false; then
    printf '电源管理：默认会话的 PowerDevil 自启动已被 %s 禁用。\n' "$autostart_entry" >&2
elif [[ -z $(kreadconfig6 --file "$autostart_entry" --group 'Desktop Entry' --key Exec) ]]; then
    printf '电源管理：PowerDevil 自启动项 %s 缺少启动命令。\n' "$autostart_entry" >&2
fi

if [[ ! -x /usr/bin/systemsettings ]] ||
    ! modules=$(QT_QPA_PLATFORM=offscreen /usr/bin/kcmshell6 --list 2>/dev/null) ||
    ! grep -Eq '^[[:space:]]*kcm_powerdevilprofilesconfig[[:space:]]+-' <<< "$modules"; then
    printf '%s\n' '电源管理：系统设置或电源管理模块不可用，请检查 systemsettings 和 powerdevil 软件包。' >&2
fi

if ! bus_names=$(busctl --system --no-pager --no-legend --timeout=3s list 2>/dev/null); then
    printf '%s\n' '电源管理：无法访问系统总线，请在目标系统上重新检查电源模式服务。' >&2
elif ! grep -Eq '^org\.freedesktop\.UPower\.PowerProfiles[[:space:]]' <<< "$bus_names"; then
    printf '%s\n' '电源管理：系统总线上没有兼容的电源模式服务，请检查 power-profiles-daemon 或兼容后端。' >&2
fi
