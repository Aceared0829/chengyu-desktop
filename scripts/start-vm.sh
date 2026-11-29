#!/usr/bin/env bash
set -euo pipefail

unit=chengyu-vm
vnc_display=97
input_devices=()
branded_boot=false
for option in "$@"; do
    case "$option" in
        --source-defaults)
            unit=chengyu-source-vm
            vnc_display=98
            input_devices=(-device qemu-xhci -device usb-tablet)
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

# 两套验收环境沿用同一个查看器窗口标题，以匹配已有的快捷键捕获规则。
title='澄屿 Desktop 验收虚拟机'
vm_dir="${CHENGYU_VM_DIR:-$HOME/.local/share/$unit}"
vnc_port=$((5900 + vnc_display))
disk="$vm_dir/disk.raw"
viewer="$vm_dir/tools/usr/bin/vncviewer"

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

if ! systemctl --user is-active --quiet "$unit.service"; then
    systemd-run --user --unit="$unit" --collect \
        --property='Description=Chengyu Desktop test VM' \
        /usr/bin/qemu-system-x86_64 \
        -name "$title" -machine q35,accel=kvm -cpu host -m 6144 -smp 4 \
        -kernel "$vm_dir/vmlinuz-linux-cachyos" -initrd "$vm_dir/$initramfs_name" \
        -append 'root=LABEL=CHENGYU_VM rw console=tty0 console=ttyS0 loglevel=3'"$splash_args" \
        -drive "file=$disk,format=raw,if=virtio" \
        "${input_devices[@]}" -vga std -display none -vnc "127.0.0.1:$vnc_display" -nic none \
        -qmp "unix:$vm_dir/qmp.sock,server=on,wait=off" \
        -serial "file:$vm_dir/serial.log" -no-reboot
fi

if systemctl --user is-active --quiet "$unit-viewer.service"; then
    printf '澄屿虚拟机和查看窗口已经运行。\n'
    exit 0
fi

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
