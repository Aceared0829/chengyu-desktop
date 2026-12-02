#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
builds=$1
staging=$2
guest_prefix=$3
stage_prefix="$staging/root$guest_prefix"
guest_bin="$guest_prefix/libexec/chengyu-suite"
stage_bin="$stage_prefix/libexec/chengyu-suite"
lock="$root/packaging/arch/suite/packages.lock.json"
mapfile -t apps < <(python3 -c 'import json, sys; print(*json.load(open(sys.argv[1]))["applications"], sep="\n")' "$lock")

for app in "${apps[@]}"; do
    if [[ ! -f $builds/$app/CMakeCache.txt ]]; then
        if [[ ${4:-} == optional ]]; then
            exit 0
        fi
        printf '找不到配套应用的 CMake 构建目录：%s\n' "$builds/$app" >&2
        exit 1
    fi
done

mkdir -p "$stage_bin/lib"
manifest="$stage_prefix/share/chengyu/source-suite-build.txt"
: >"$manifest"
for app in "${apps[@]}"; do
    build="$builds/$app"
    printf '同步配套应用 %s\n' "$app"
    cmake --build "$build" --parallel "${CHENGYU_JOBS:-8}"
    install_tree="$staging/suite/$app"
    DESTDIR="$install_tree" cmake --install "$build" --strip >/dev/null

    for binary in "$install_tree/usr/bin/"*; do
        [[ -f $binary && -x $binary ]] || continue
        install -m755 "$binary" "$stage_bin/"
    done
    for library in "$install_tree/usr/lib/"*.so*; do
        [[ -e $library ]] || continue
        cp -a "$library" "$stage_bin/lib/"
    done
    for module in plugins qml; do
        if [[ -d $install_tree/usr/lib/qt6/$module ]]; then
            mkdir -p "$stage_prefix/lib/$module"
            cp -a "$install_tree/usr/lib/qt6/$module/." "$stage_prefix/lib/$module/"
        fi
    done
    for desktop in "$install_tree/usr/share/applications/"*.desktop; do
        [[ -f $desktop ]] || continue
        target="$stage_prefix/share/applications/${desktop##*/}"
        install -Dm755 "$desktop" "$target"
        # Desktop actions with an absolute Exec path must use the same source build.
        sed -i -e "/^Exec=/s|^Exec=/usr/bin/|Exec=$guest_bin/|" "$target"
        case "$app" in
            dolphin|konsole|gwenview|okular)
                # Route these entry points through the theme launcher, including desktop actions.
                sed -Ei "s#^Exec=($guest_bin/)?$app([[:space:]]|$)#Exec=$guest_prefix/bin/$app\\2#" "$target"
                ;;
        esac
    done
    for service in "$install_tree/usr/share/dbus-1/services/"*.service; do
        [[ -f $service ]] || continue
        target="$stage_prefix/share/dbus-1/services/${service##*/}"
        install -Dm644 "$service" "$target"
        sed -i -e "/^Exec=/s|^Exec=/usr/bin/|Exec=$guest_bin/|" "$target"
    done
    for service in "$install_tree/usr/lib/systemd/user/"*.service; do
        [[ -f $service ]] || continue
        target="$stage_prefix/share/systemd/user/${service##*/}"
        install -Dm644 "$service" "$target"
        sed -i -e "/^ExecStart=/s|^ExecStart=/usr/bin/|ExecStart=$guest_bin/|" "$target"
    done
    if [[ -d $install_tree/usr/share/ksysguard/sensorfaces ]]; then
        mkdir -p "$stage_prefix/share/ksysguard/sensorfaces"
        cp -a "$install_tree/usr/share/ksysguard/sensorfaces/." "$stage_prefix/share/ksysguard/sensorfaces/"
    fi
    if [[ $app == plasma-systemmonitor ]]; then
        mkdir -p "$stage_prefix/share/plasma-systemmonitor"
        cp -a "$install_tree/usr/share/plasma-systemmonitor/." "$stage_prefix/share/plasma-systemmonitor/"
        for catalog in "$install_tree/usr/share/locale/"*/LC_MESSAGES/plasma-systemmonitor.mo; do
            [[ -f $catalog ]] || continue
            install -Dm644 "$catalog" "$stage_prefix/share/${catalog#"$install_tree/usr/share/"}"
        done
    fi

    source_dir=$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "$build/CMakeCache.txt")
    revision=$(git -C "$source_dir" rev-parse --short HEAD)
    if [[ -n $(git -C "$source_dir" status --porcelain) ]]; then
        revision+=+dirty
    fi
    printf '%s %s\n' "$app" "$revision" | tee -a "$manifest"
done
