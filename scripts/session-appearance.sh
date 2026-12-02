#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail

prefix=$1
data_home=${XDG_DATA_HOME:-$HOME/.local/share}
cache_home=${XDG_CACHE_HOME:-$HOME/.cache}
state_home=${XDG_STATE_HOME:-$HOME/.local/state}
[[ $data_home == /* ]] || data_home=$HOME/.local/share
[[ $cache_home == /* ]] || cache_home=$HOME/.cache
[[ $state_home == /* ]] || state_home=$HOME/.local/state

# These names belong to the installed presets. Plasma and KSvg normally look
# in the user's data directory first, including for independently loaded SVGs
# and palettes. Keep any older copies recoverable without changing settings.
resources=(
    plasma/desktoptheme/chengyu-{light,dark,light-glass,dark-glass}
    plasma/look-and-feel/org.chengyu.{light,dark,light-glass,desktop}
    color-schemes/Chengyu{Light,Dark}.colors
    konsole/chengyu-{light,dark,light-glass,dark-glass}.colorscheme
    konsole/ChengyuGlass.colorscheme
)

backup=
umask 077
for resource in "${resources[@]}"; do
    installed=$prefix/share/$resource
    user_copy=$data_home/$resource
    if [[ ! -e $installed || ( ! -e $user_copy && ! -L $user_copy ) || $installed -ef $user_copy ]]; then
        continue
    fi

    if [[ -z $backup ]]; then
        mkdir -p -- "$state_home/chengyu"
        backup=$(mktemp -d -- "$state_home/chengyu/appearance-backup.XXXXXX")
        printf 'Chengyu is archiving shadowed preset resources in %s\n' "$backup" >&2
    fi
    mkdir -p -- "$backup/data/${resource%/*}"
    mv -- "$user_copy" "$backup/data/$resource"

    if [[ $resource == plasma/desktoptheme/* ]]; then
        cache=plasma_theme_${resource##*/}.kcache
        if [[ -f $cache_home/$cache ]]; then
            mkdir -p -- "$backup/cache"
            mv -- "$cache_home/$cache" "$backup/cache/$cache"
        fi
    fi
done
