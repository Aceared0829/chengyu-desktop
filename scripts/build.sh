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
install -d "$prefix/share/wayland-sessions"
python3 - "$root/sessions/chengyu.desktop.in" "$prefix" <<'PY'
from pathlib import Path
import sys

template, prefix = map(Path, sys.argv[1:])
launcher = str(prefix / "bin/start-chengyu")
if "\n" in launcher or "\r" in launcher:
    raise SystemExit("会话启动路径不能包含换行")

def desktop_value(value):
    return value.replace("\\", "\\\\").replace("\t", "\\t")

quoted = "".join("\\" + char if char in '\\"$`' else char for char in launcher)
quoted = '"' + quoted.replace("%", "%%") + '"'
session = template.read_text().replace("@CHENGYU_EXEC@", desktop_value(quoted))
session = session.replace("@CHENGYU_TRY_EXEC@", desktop_value(launcher))
(prefix / "share/wayland-sessions/chengyu.desktop").write_text(session)
PY
