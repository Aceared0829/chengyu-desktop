#!/usr/bin/env bash
set -euo pipefail

mode=${1:-}
prefix=${2:-}
system_root=${DESTDIR:-}

if [[ ( $mode != sddm && $mode != plymouth ) || -z $prefix || $# -gt 3 || ( $mode == plymouth && $# != 2 ) ]]; then
    printf '用法：%s sddm <澄屿安装目录> [登录账号]\n      %s plymouth <澄屿安装目录>\n' "$0" "$0" >&2
    exit 2
fi

if [[ $mode == sddm ]]; then
    theme="$prefix/share/sddm/themes/chengyu"
    session="$prefix/share/wayland-sessions/chengyu.desktop"
    config="$prefix/share/chengyu/sddm/50-chengyu.conf"
    launcher="$prefix/share/chengyu/sddm/start-session"
    if [[ ! -r $theme/Main.qml || ! -r $session || ! -r $config || ! -r $launcher || ! -x $prefix/bin/start-chengyu ]]; then
        printf '澄屿登录主题或会话启动文件缺失，请先构建到 %s。\n' "$prefix" >&2
        exit 1
    fi
    login_user=${3:-${SUDO_USER:-$(id -un)}}
    launcher_path=$(realpath -- "$prefix/bin/start-chengyu")
    check_access=()
    if [[ $login_user != "$(id -un)" ]]; then
        check_access=(runuser -u "$login_user" --)
    fi
    if ! "${check_access[@]}" /usr/bin/test -r "$launcher_path" ||
        ! "${check_access[@]}" /usr/bin/test -x "$launcher_path"; then
        printf '登录账号 %s 无法访问 %s。请使用该账号可访问的构建目录。\n' "$login_user" "$launcher_path" >&2
        exit 1
    fi
    target="$system_root/usr/share/sddm/themes/chengyu"
    if [[ ! $theme -ef $target ]]; then
        install -d "$target"
        install -m644 "$theme/"* "$target/"
    fi
    session_target="$system_root/usr/share/wayland-sessions/chengyu.desktop"
    if [[ ! $session -ef $session_target ]]; then
        install -Dm644 "$session" "$session_target"
    fi
    install -Dm755 "$launcher" "$system_root/usr/lib/chengyu/start-session"
    theme_config="$system_root/etc/sddm.conf.d/50-chengyu.conf"
    install -Dm644 "$config" "$theme_config"

    # 本地配置目录按文件名加载，最后读取 /etc/sddm.conf。
    LC_COLLATE=C
    config_files=()
    for file in "$system_root/etc/sddm.conf.d/"*.conf "$system_root/etc/sddm.conf"; do
        if [[ -f $file ]]; then
            config_files+=("$file")
        fi
    done
    override=$(awk '
        FNR == 1 { in_theme = 0 }
        /^[[:space:]]*\[/ { in_theme = ($0 ~ /^[[:space:]]*\[Theme\][[:space:]]*$/) }
        in_theme && /^[[:space:]]*Current[[:space:]]*=/ {
            value = $0
            sub(/^[^=]*=[[:space:]]*/, "", value)
            sub(/[[:space:]]+$/, "", value)
            source = FILENAME
        }
        END { if (value != "chengyu") print source }
    ' "${config_files[@]}")
    if [[ -n $override ]]; then
        printf 'SDDM 主题由 %s 覆盖。请将该文件中 [Theme] 的 Current 设为 chengyu。\n' "$override" >&2
    fi
else
    theme="$prefix/share/plymouth/themes/chengyu"
    spinner="$system_root/usr/share/plymouth/themes/spinner"
    if [[ ! -r $theme/chengyu.plymouth || ! -r $theme/watermark.png || ! -r $spinner/throbber-0001.png ]]; then
        printf '缺少澄屿开机主题或 Plymouth 自带的 spinner 资源。\n' >&2
        exit 1
    fi
    target="$system_root/usr/share/plymouth/themes/chengyu"
    install -d "$target"
    # 使用 Plymouth 自带的动画帧和解锁对话框素材。
    for image in "$spinner/"*.png; do
        if [[ ${image##*/} != watermark.png ]]; then
            install -m644 "$image" "$target/"
        fi
    done
    if [[ ! $theme -ef $target ]]; then
        install -m644 "$theme/chengyu.plymouth" "$theme/watermark.png" "$target/"
    fi
fi
