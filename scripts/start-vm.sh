#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
unit=chengyu-source-vm
vnc_display=98
input_devices=(-device qemu-xhci -device usb-tablet)
branded_boot=false
for option in "$@"; do
    case "$option" in
        --source-defaults)
            # Kept for the previous source VM launch command.
            ;;
        --branded-boot)
            branded_boot=true
            ;;
        *)
            printf '用法：%s [--source-defaults] [--branded-boot]\n' "$0" >&2
            exit 2
            ;;
    esac
done

# 查看器沿用原有窗口标题，以匹配已有的快捷键捕获规则。
title='澄屿 Desktop 验收虚拟机'
vm_dir="${CHENGYU_VM_DIR:-$HOME/.local/share/$unit}"
vm_dir=$(cd -- "$vm_dir" && pwd)
vnc_port=$((5900 + vnc_display))
disk="$vm_dir/disk.raw"
viewer="$vm_dir/tools/usr/bin/vncviewer"
build_disk="$vm_dir/source-build.raw"

initramfs_name=initramfs-readable.img
splash_args=''
if [[ $branded_boot == true || -r $vm_dir/initramfs-chengyu.img ]]; then
    initramfs_name=initramfs-chengyu.img
    splash_args=' quiet splash plymouth.ignore-serial-consoles'
fi

for file in "$disk" "$vm_dir/vmlinuz-linux-cachyos" "$vm_dir/$initramfs_name" "$viewer"; do
    if [[ ! -r $file ]]; then
        printf '找不到虚拟机文件：%s\n' "$file" >&2
        exit 1
    fi
done

export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-"/run/user/$(id -u)"}
systemctl --user show --property=Version >/dev/null
exec 9>"$vm_dir/.start.lock"
flock 9

# A running guest can update its system disk during inspection. Prefer the
# install path recorded in the read-only build image attached to it.
guest_prefix=
if systemctl --user is-active --quiet "$unit.service" && [[ -r $build_disk ]]; then
    guest_prefix=$(debugfs -R 'cat /share/chengyu/source-install-prefix' "$build_disk" 2>/dev/null || :)
fi
for ((attempt=0; attempt<3 && ${#guest_prefix} == 0; attempt++)); do
    # This read-only lookup does not need the guest's changing allocation bitmaps.
    guest_prefix=$(debugfs -c -R 'cat /usr/share/wayland-sessions/chengyu.desktop' "$disk" 2>/dev/null |
        sed -n 's|^Exec=\(/[^[:space:]:]*\)/bin/start-chengyu$|\1|p' || :)
    if [[ -z $guest_prefix ]]; then
        sleep 0.2
    fi
done
if [[ ($guest_prefix != /home/* && $guest_prefix != /opt/*) || $guest_prefix == *[[:space:]:]* || $guest_prefix/ == */../* ]]; then
    printf '虚拟机的澄屿会话入口缺少有效的安装目录。\n' >&2
    exit 1
fi

staging=$(mktemp -d "$vm_dir/.build-sync.XXXXXX")
trap 'rm -r -- "$staging"' EXIT
printf '正在构建并同步当前工作区到验收虚拟机。\n'
bash "$root/scripts/prepare-vm-build.sh" "$guest_prefix" "$staging"

request_guest_shutdown() {
    python3 - "$vm_dir/qmp.sock" "$1" <<'PY'
import json
import socket
import sys
import time

with socket.socket(socket.AF_UNIX) as connection:
    connection.settimeout(5)
    connection.connect(sys.argv[1])
    with connection.makefile("rwb") as stream:
        json.loads(stream.readline())
        def call(command, arguments=None):
            stream.write(json.dumps({"execute": command, "arguments": arguments or {}}).encode() + b"\n")
            stream.flush()
            for line in stream:
                response = json.loads(line)
                if "error" in response:
                    sys.exit(response["error"]["desc"])
                if "return" in response:
                    return response["return"]
            sys.exit(f"虚拟机未确认 {command}")

        call("qmp_capabilities")
        if sys.argv[2] == "power-button":
            call("system_powerdown")
        else:
            if call("query-status")["status"] == "suspended":
                call("system_wakeup")
                time.sleep(1)
            # The guest uses -no-reboot, so a normal Linux reboot exits QEMU.
            # On a text console systemd handles Ctrl+Alt+Delete directly.
            for keys in (("ctrl", "alt", "f3"), ("ctrl", "alt", "delete")):
                call("send-key", {"keys": [{"type": "qcode", "data": key} for key in keys], "hold-time": 100})
                time.sleep(1)
PY
}

if systemctl --user is-active --quiet "$unit.service"; then
    printf '等待正在运行的虚拟机正常关机。\n'
    request_guest_shutdown power-button
    for ((attempt=0; attempt<90; attempt++)); do
        if ! systemctl --user is-active --quiet "$unit.service"; then
            break
        fi
        if ((attempt == 15)); then
            printf '正在请求来宾系统正常重启。\n'
            request_guest_shutdown reboot || :
        fi
        sleep 1
    done
    if ((attempt == 90)); then
        printf '虚拟机尚未正常关机，请在虚拟机中关机后重新运行。\n' >&2
        exit 1
    fi
fi
if systemctl --user is-active --quiet "$unit-viewer.service"; then
    systemctl --user stop "$unit-viewer.service"
fi
mv -f -- "$staging/build.raw" "$build_disk"

systemd-run --user --unit="$unit" --collect \
    --property='Description=Chengyu Desktop test VM' \
    /usr/bin/qemu-system-x86_64 \
    -name "$title" -machine q35,accel=kvm -cpu host -m 6144 -smp 4 \
    -kernel "$vm_dir/vmlinuz-linux-cachyos" -initrd "$vm_dir/$initramfs_name" \
    -append "root=LABEL=CHENGYU_VM rw console=tty0 console=ttyS0 loglevel=3 systemd.mount-extra=LABEL=CHENGYU_BUILD:$guest_prefix:ext4:ro,nosuid,nodev$splash_args" \
    -drive "file=$disk,format=raw,if=virtio" \
    -drive "file=$build_disk,format=raw,if=virtio,readonly=on" \
    "${input_devices[@]}" -vga std -display none -vnc "127.0.0.1:$vnc_display" -nic none \
    -qmp "unix:$vm_dir/qmp.sock,server=on,wait=off" \
    -serial "file:$vm_dir/serial.log" -no-reboot

for ((attempt=0; attempt<100; attempt++)); do
    if (echo > "/dev/tcp/127.0.0.1/$vnc_port") 2>/dev/null; then
        break
    fi
    if ! systemctl --user is-active --quiet "$unit.service"; then
        printf '虚拟机启动失败，请查看用户服务日志。\n' >&2
        exit 1
    fi
    sleep 0.1
done
if ((attempt == 100)); then
    printf '等待虚拟机查看端口超时。\n' >&2
    exit 1
fi

display=${DISPLAY:-:0}
auth=${XAUTHORITY:-}
if [[ -z $auth ]]; then
    auth=$(python -c '
from pathlib import Path
import os
uid = os.getuid()
for entry in Path("/proc").glob("[0-9]*/comm"):
    try:
        if entry.stat().st_uid != uid or entry.read_text().strip() != "plasmashell":
            continue
        for value in (entry.parent / "environ").read_bytes().split(b"\0"):
            if value.startswith(b"XAUTHORITY="):
                print(os.fsdecode(value.partition(b"=")[2]))
                raise SystemExit
    except (OSError, UnicodeError):
        continue
')
fi
if [[ -z $auth || ! -r $auth ]]; then
    printf '无法找到当前桌面的 X11 认证文件，请在桌面终端中运行。\n' >&2
    exit 1
fi

systemd-run --user --unit="$unit-viewer" --collect \
    --property='Description=Chengyu VM viewer' \
    --setenv="DISPLAY=$display" --setenv="XAUTHORITY=$auth" \
    --setenv="LD_LIBRARY_PATH=$vm_dir/tools/usr/lib" \
    "$viewer" -Shared "127.0.0.1::$vnc_port"
printf '澄屿虚拟机正在启动，请稍候。\n'
