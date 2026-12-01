#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later

import argparse
import configparser
import os
from pathlib import Path
import tempfile


REMOVED_SHELL_ACTIONS = {
    "manage activities",
    "next activity",
    "previous activity",
    "switch to next activity",
    "switch to previous activity",
}


def read_profile(path):
    profile = configparser.ConfigParser(interpolation=None, delimiters=("=",))
    profile.optionxform = str
    with path.open(encoding="utf-8") as source:
        profile.read_file(source)
    return profile


def install_application_shortcuts(profile, data_dir, application_dirs):
    destination = data_dir / "applications"
    for section in profile:
        if not section.startswith("services]["):
            continue
        name = section.removeprefix("services][")
        for directory in application_dirs:
            source = directory / name
            if source.is_file() and source.resolve() != (destination / name).resolve():
                break
        else:
            continue

        replacements = {
            "Desktop Entry" if action == "_launch" else f"Desktop Action {action}": value
            for action, value in profile[section].items()
        }
        group = ""
        output = []
        for line in source.read_text(encoding="utf-8").splitlines(keepends=True):
            if line.startswith("["):
                group = line.strip()[1:-1]
                output.append(line)
                if group in replacements:
                    output.append(f"X-KDE-Shortcuts={replacements[group]}\n")
            elif group not in replacements or not line.startswith("X-KDE-Shortcuts="):
                output.append(line)

        contents = "".join(output)
        # Plasma 6.8 loads legacy shortcut desktop files before discovering applications.
        for directory in (destination, data_dir / "kglobalaccel"):
            directory.mkdir(parents=True, exist_ok=True)
            (directory / name).write_text(contents, encoding="utf-8")


def key_set(value, separator):
    return set(value.split(separator)) - {"", "none"}


def migrate_registered_defaults(profile, config):
    if not config.is_file():
        return
    original = config.read_text(encoding="utf-8")
    output = []
    group = ""
    for line in original.splitlines(keepends=True):
        if line.startswith("["):
            group = line.strip()[1:-1]
        else:
            action, equals, value = line.partition("=")
            if equals and (
                (group == "kwin" and action == "Edit Tiles")
                or (group == "plasmashell" and action in REMOVED_SHELL_ACTIONS)
                or (group == "ActivityManager" and action.startswith("switch-to-activity-"))
            ):
                continue
            if equals and group in profile and action in profile[group]:
                fields = value.split(",", 2)
                if len(fields) == 3:
                    active = key_set(fields[0], r"\t")
                    default = key_set(fields[1], r"\t")
                    new_default = key_set(profile[group][action], ",")
                    # Unregister old defaults before the components register the new ones.
                    if active == default and active != new_default:
                        continue
        output.append(line)

    updated = "".join(output)
    if updated == original:
        return
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=config.parent, delete=False) as temporary:
        temporary_path = Path(temporary.name)
        try:
            os.fchmod(temporary.fileno(), config.stat().st_mode & 0o777)
            temporary.write(updated)
            temporary.close()
            temporary_path.replace(config)
        finally:
            temporary_path.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("profile", type=Path)
    commands = parser.add_subparsers(dest="command", required=True)
    install = commands.add_parser("install")
    install.add_argument("data_dir", type=Path)
    install.add_argument("application_dirs", nargs="*", type=Path)
    migrate = commands.add_parser("migrate")
    migrate.add_argument("config", type=Path)
    args = parser.parse_args()
    profile = read_profile(args.profile)
    if args.command == "install":
        application_dirs = args.application_dirs or [Path("/usr/local/share/applications"), Path("/usr/share/applications")]
        install_application_shortcuts(profile, args.data_dir, application_dirs)
    else:
        migrate_registered_defaults(profile, args.config)


if __name__ == "__main__":
    main()
