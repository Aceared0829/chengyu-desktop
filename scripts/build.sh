#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build_root=${CHENGYU_BUILD_DIR:-"$root/build"}
components="$build_root/components"
prefix=${CHENGYU_PREFIX:-"$build_root/install"}
jobs=${CHENGYU_JOBS:-2}

mkdir -p "$build_root" "$prefix"
prefix=$(cd -- "$prefix" && pwd)

for component in compositor workspace desktop terminal; do
    component_build="$components/$component"
    cmake -S "$root/src/$component" -B "$component_build" -G Ninja \
        -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_PREFIX_PATH="$prefix${CMAKE_PREFIX_PATH:+:$CMAKE_PREFIX_PATH}" \
        -DBUILD_DOC=OFF \
        -DCMAKE_DISABLE_FIND_PACKAGE_KF6DocTools=TRUE \
        -DBUILD_TESTING=OFF
    cmake --build "$component_build" --parallel "$jobs"
    stage="$build_root/stage/$component"
    mkdir -p "$stage"
    DESTDIR="$stage" cmake --install "$component_build"
    cp -a "$stage$prefix/." "$prefix/"
done

bash "$root/scripts/install-defaults.sh" "$prefix"
install -Dm755 "$root/sessions/start-chengyu" "$prefix/bin/start-chengyu"
install -Dm644 "$root/sessions/chengyu.desktop" "$prefix/share/wayland-sessions/chengyu.desktop"
# SDDM 的 Wayland 会话脚本会按空白拆分 Exec，固定入口负责转到实际构建目录。
printf '#!/usr/bin/env bash\nexec %q "$@"\n' "$prefix/bin/start-chengyu" \
    >"$prefix/share/chengyu/sddm/start-session"
