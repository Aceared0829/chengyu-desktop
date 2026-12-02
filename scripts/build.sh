#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build_root=${CHENGYU_BUILD_DIR:-"$root/build"}
components="$build_root/components"
prefix=${CHENGYU_PREFIX:-"$build_root/install"}
jobs=${CHENGYU_JOBS:-2}

mkdir -p "$build_root" "$prefix"
prefix=$(cd -- "$prefix" && pwd)

for component in common/appearance settings compositor workspace desktop; do
    component_build="$components/${component##*/}"
    cmake -S "$root/src/$component" -B "$component_build" -G Ninja \
        -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_PREFIX_PATH="$prefix${CMAKE_PREFIX_PATH:+:$CMAKE_PREFIX_PATH}" \
        -DBUILD_DOC=OFF \
        -DCMAKE_DISABLE_FIND_PACKAGE_KF6DocTools=TRUE \
        -DBUILD_TESTING=OFF
    cmake --build "$component_build" --parallel "$jobs"
    env -u DESTDIR cmake --install "$component_build"
done

bash "$root/scripts/install-defaults.sh" "$prefix" --prune-legacy
install -Dm755 "$root/sessions/start-chengyu" "$prefix/bin/start-chengyu"
install -Dm644 "$root/sessions/chengyu.desktop" "$prefix/share/wayland-sessions/chengyu.desktop"

bash "$root/scripts/check-power-management.sh" "$prefix"
