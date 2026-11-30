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
    if [[ ! -r $theme/Main.qml || ! -r $theme/faces/.face.icon || ! -r $session || ! -r $config ]]; then
        printf '澄屿登录主题或会话启动文件缺失，请先构建到 %s。\n' "$prefix" >&2
        exit 1
    fi
    login_user=${3:-${SUDO_USER:-$(id -un)}}
    bin_dir="$(realpath -- "$prefix")/bin"
    check_access=()
    if [[ $login_user != "$(id -un)" ]]; then
        check_access=(runuser -u "$login_user" --)
    fi
    for binary in "$bin_dir/start-chengyu" "$bin_dir/startplasma-wayland"; do
        if [[ ! -f $binary ]] ||
            ! "${check_access[@]}" /usr/bin/test -r "$binary" ||
            ! "${check_access[@]}" /usr/bin/test -x "$binary"; then
            printf '登录账号 %s 无法读取或执行 %s。请检查构建产物和目录权限。\n' "$login_user" "$binary" >&2
            exit 1
        fi
    done
    target="$system_root/usr/share/sddm/themes/chengyu"
    if [[ ! $theme -ef $target ]]; then
        install -d "$target"
        install -m644 "$theme/"*.qml "$theme/metadata.desktop" "$theme/theme.conf" \
            "$theme/chengyu-launcher.png" "$target/"
        install -Dm644 "$theme/faces/.face.icon" "$target/faces/.face.icon"
    fi
    session_target="$system_root/usr/share/wayland-sessions/chengyu.desktop"
    if [[ ! $session -ef $session_target ]]; then
        install -Dm644 "$session" "$session_target"
    fi
    # SDDM 的 Wayland 会话脚本会按空白拆分 Exec，固定入口负责转到实际构建目录。
    printf '#!/usr/bin/env bash\nexec %q "$@"\n' "$bin_dir/start-chengyu" |
        install -Dm755 /dev/stdin "$system_root/usr/lib/chengyu/start-session"
    theme_config="$system_root/etc/sddm.conf.d/50-chengyu.conf"
    install -Dm644 "$config" "$theme_config"

    # SDDM 依次读取系统配置目录、本地配置目录和 /etc/sddm.conf。
    LC_COLLATE=C
    config_files=()
    for file in "$system_root/usr/lib/sddm/sddm.conf.d/"*.conf \
        "$system_root/etc/sddm.conf.d/"*.conf "$system_root/etc/sddm.conf"; do
        if [[ -f $file ]]; then
            config_files+=("$file")
        fi
    done
    awk '
        FNR == 1 { in_theme = 0 }
        { sub(/#.*/, "") }
        /^[[:space:]]*\[/ { in_theme = ($0 ~ /^[[:space:]]*\[Theme\][[:space:]]*$/) }
        in_theme && /^[[:space:]]*(Current|ThemeDir)[[:space:]]*=/ {
            key = $0
            sub(/=.*/, "", key)
            gsub(/[[:space:]]/, "", key)
            value = $0
            sub(/^[^=]*=[[:space:]]*/, "", value)
            sub(/[[:space:]]+$/, "", value)
            setting[key] = value
            source[key] = FILENAME
        }
        END {
            if ("Current" in setting && setting["Current"] != "chengyu")
                printf "SDDM 主题由 %s 覆盖。请将该文件中 [Theme] 的 Current 设为 chengyu。\n", source["Current"]
            if ("ThemeDir" in setting && setting["ThemeDir"] !~ /^\/usr\/share\/sddm\/themes\/*$/)
                printf "SDDM 从 %s 配置的 ThemeDir=%s 读取主题。澄屿主题已安装到 /usr/share/sddm/themes/chengyu。\n", source["ThemeDir"], setting["ThemeDir"]
        }
    ' "${config_files[@]}" >&2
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
    handoff="$prefix/share/chengyu/plymouth/plymouth-quit.conf"
    if [[ -r $handoff && -x $prefix/libexec/chengyu-plymouth-handoff && -f $system_root/usr/lib/systemd/system/plymouth-quit.service ]]; then
        install -Dm755 "$prefix/libexec/chengyu-plymouth-handoff" "$system_root/usr/lib/chengyu/plymouth-handoff"
        install -Dm644 "$handoff" "$system_root/etc/systemd/system/plymouth-quit.service.d/50-chengyu.conf"
    fi
fi
