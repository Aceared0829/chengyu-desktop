#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
guest_prefix=${1:?需要虚拟机的澄屿安装路径}
staging=${2:?需要临时输出目录}
build_root=${CHENGYU_BUILD_DIR:-"$root/build"}
cmake_dir="$build_root/vm"
stage_prefix="$staging/root$guest_prefix"

# Plasma embeds its install path in launchers and in the binaries themselves.
if [[ ! -f $cmake_dir/build.ninja ]] ||
   ! grep -Fxq "CMAKE_INSTALL_PREFIX:PATH=$guest_prefix" "$cmake_dir/CMakeCache.txt"; then
    cmake --preset clion -S "$root" -B "$cmake_dir" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$guest_prefix"
fi
cmake --build "$cmake_dir" --parallel "${CHENGYU_JOBS:-8}"
DESTDIR="$staging/root" cmake --install "$cmake_dir" --strip >/dev/null
bash "$root/scripts/install-defaults.sh" "$stage_prefix"
install -Dm755 "$root/sessions/start-chengyu" "$stage_prefix/bin/start-chengyu"
# KDE launches these desktop files directly and otherwise tries to add execute
# permission on first use. The build image is mounted read-only in the guest.
find "$stage_prefix/share/kglobalaccel" -type f -name '*.desktop' -exec chmod a+x {} +

case ${CHENGYU_SUITE_BUILDS:-} in
    off) ;;
    "") bash "$root/scripts/prepare-vm-suite.sh" "$HOME/Projects/ChengYuLinux/build" "$staging" "$guest_prefix" optional ;;
    *) bash "$root/scripts/prepare-vm-suite.sh" "$CHENGYU_SUITE_BUILDS" "$staging" "$guest_prefix" ;;
esac

build_id=$(git -C "$root" rev-parse --short HEAD)
if [[ -n $(git -C "$root" status --porcelain) ]]; then
    build_id+=+dirty
fi
branch=$(git -C "$root" branch --show-current)
printf '%s %s %s\n' "${branch:-detached}" "$build_id" "$(date -Iseconds)" \
    >"$stage_prefix/share/chengyu/source-build.txt"
printf '%s\n' "$guest_prefix" >"$stage_prefix/share/chengyu/source-install-prefix"

size=$(du -sb -- "$stage_prefix" | cut -f1)
truncate -s "$((size + size / 5 + 64 * 1024 * 1024))" "$staging/build.raw"
mke2fs -q -t ext4 -F -L CHENGYU_BUILD -d "$stage_prefix" "$staging/build.raw"
