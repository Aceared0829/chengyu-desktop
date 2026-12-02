#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later

"""Build native pacman replacements from locked Arch packages and Chengyu builds."""

import argparse
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile


LOCK = Path(__file__).with_name("packages.lock.json")
SOURCE = Path(__file__).resolve().parents[3]
PROJECT = "https://github.com/ChengYuLinux"
ARCH_KEYRING = Path("/usr/share/pacman/keyrings")
PACKAGE_METADATA = {".BUILDINFO", ".CHANGELOG", ".INSTALL", ".MTREE", ".PKGINFO"}


@dataclass
class Component:
    archive: Path
    origin: dict
    metadata: dict
    files: set[str]


def digest(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def read_component(inputs, record, keyring, revoked):
    path = inputs / record["filename"]
    if digest(path) != record["sha256"]:
        raise ValueError(f"{path.name}: checksum differs from lock")
    signature = path.with_name(path.name + ".sig")
    result = subprocess.run(
        ["gpgv", "--status-fd", "1", "--keyring", str(keyring), str(signature), str(path)],
        check=True, capture_output=True, text=True,
    )
    valid = [line.split() for line in result.stdout.splitlines() if line.startswith("[GNUPG:] VALIDSIG ")]
    signing_keys = {fingerprint for fields in valid for fingerprint in (fields[2], fields[-1])}
    if not signing_keys or any(fingerprint.endswith(key) for fingerprint in signing_keys for key in revoked):
        raise ValueError(f"{path.name}: untrusted package signing key")

    metadata = defaultdict(list)
    with tarfile.open(path) as archive:
        for line in archive.extractfile(".PKGINFO").read().decode().splitlines():
            key, delimiter, value = line.partition(" = ")
            if delimiter and not key.startswith("#"):
                metadata[key].append(value)
        files = set()
        for entry in archive:
            name = PurePosixPath(entry.name)
            if name.is_absolute() or ".." in name.parts:
                raise ValueError(f"{path.name}: unexpected path {entry.name}")
            if entry.name == ".INSTALL":
                script = archive.extractfile(entry).read()
                if hashlib.sha256(script).hexdigest() != record.get("install_notice_sha256"):
                    raise ValueError(f"{path.name}: review the package install script before bundling")
            if not entry.isdir() and entry.name not in PACKAGE_METADATA:
                files.add(str(name))
    if metadata["pkgname"] != [record["name"]] or metadata["pkgver"] != [record["version"]]:
        raise ValueError(f"{path.name}: package identity differs from lock")
    return Component(path, record, metadata, files)


def dependency_name(requirement):
    return re.split(r"[<>=]", requirement, maxsplit=1)[0]


def satisfied_by(requirement, providers):
    match = re.fullmatch(r"([^<>=]+)([<>]=?|=)?(.*)", requirement)
    name, operator, requested = match.groups()
    for version in providers.get(name, []):
        if not operator:
            return True
        if not version:
            continue
        difference = int(subprocess.check_output(["vercmp", version, requested], text=True))
        if {"=": difference == 0, ">": difference > 0, "<": difference < 0,
            ">=": difference >= 0, "<=": difference <= 0}[operator]:
            return True
    return False


def app_files(stage, stock):
    stage_files = {
        str(path.relative_to(stage)) for path in stage.rglob("*") if path.is_symlink() or path.is_file()
    }
    exports = {
        name for name in stock - stage_files
        if name.startswith("usr/lib/cmake/") and name.endswith("Targets-noconfig.cmake")
        and name.replace("-noconfig.cmake", "-release.cmake") in stage_files
    }
    code_paths = {name for name in stock if name.startswith(("usr/bin/", "usr/lib/"))}
    missing = code_paths - stage_files - exports
    if missing:
        raise ValueError(f"{stage.name}: build is missing installed code: {', '.join(sorted(missing))}")
    for file in sorted(stage_files):
        path = stage / file
        if path.is_symlink():
            continue
        with path.open("rb") as source:
            if source.read(4) != b"\x7fELF":
                continue
        notes = subprocess.check_output(["readelf", "-n", str(path)], text=True)
        if re.search(r"x86 ISA needed:.*x86-64-v[234]", notes):
            raise ValueError(f"{path}: built for a CPU above baseline x86-64")
        dynamic = subprocess.check_output(["readelf", "-d", str(path)], text=True)
        if re.search(r"\((?:RPATH|RUNPATH)\)", dynamic):
            raise ValueError(f"{path}: contains a build-time library search path")
    return (stock | stage_files) - exports, exports | (stock & stage_files)


def array(name, elements):
    return f"{name}=({' '.join(shlex.quote(value) for value in sorted(set(elements)))})"


def make_recipe(name, version, components, stage, excluded, requirements, work):
    runtime = name == "chengyu-runtime"
    url = f"{PROJECT}/{'chengyu-desktop' if runtime else name}"
    epoch_and_version = version.split(":", 1)
    pkgversion, pkgrel = epoch_and_version[-1].rsplit("-", 1)
    epoch = f"epoch={epoch_and_version[0]}\n" if len(epoch_and_version) == 2 else ""
    combined = defaultdict(list)
    for component in components:
        for key, items in component.metadata.items():
            combined[key].extend(items)
        combined["provides"].append(f"{component.origin['name']}={component.origin['version']}")
        combined["conflict"].append(component.origin["name"])
    providers = defaultdict(list)
    for provide in combined["provides"]:
        original, _, provided_version = provide.partition("=")
        providers[original].append(provided_version)
    dependencies = set(requirements)
    for requirement in combined["depend"]:
        if satisfied_by(requirement, providers):
            continue
        if dependency_name(requirement) in providers:
            raise ValueError(f"{name}: inconsistent bundled dependency {requirement}")
        dependencies.add(requirement)
    optional = [
        item for item in combined["optdepend"]
        if not satisfied_by(item.split(": ", 1)[0], providers)
    ]
    recipe = [
        f"pkgname={name}", f"{epoch}pkgver={pkgversion}", f"pkgrel={pkgrel}",
        f"pkgdesc={shlex.quote('Chengyu desktop runtime' if runtime else 'Chengyu build of ' + components[0].origin['name'])}",
        "arch=('x86_64')", f"url={shlex.quote(url)}",
        array("license", set(combined["license"]) - {"AND", "OR"}), array("depends", dependencies),
        array("optdepends", optional), array("provides", combined["provides"]),
        array("conflicts", combined["conflict"]), array("backup", combined["backup"]),
        "options=('!strip' '!debug' '!lto' '!zipman' '!purge')",
        "package() {",
    ]
    patterns = PACKAGE_METADATA | excluded
    excludes = " ".join(f"--exclude={shlex.quote(item)}" for item in sorted(patterns))
    for component in components:
        recipe.append(f'    bsdtar -xpf {shlex.quote(str(component.archive))} -C "$pkgdir" {excludes}')
    if stage:
        recipe.append(f'    cp -a -- {shlex.quote(str(stage) + "/.")} "$pkgdir/"')
    origin_path = work / "provenance.json"
    origin = []
    for component in components:
        origin.append({
            **component.origin,
            "packaging": "https://gitlab.archlinux.org/archlinux/packaging/packages/" + component.metadata["pkgbase"][0],
            "upstream": component.metadata["url"][0],
            "licenses": component.metadata["license"],
        })
    origin_path.write_text(json.dumps(origin, indent=2) + "\n")
    recipe.append(f'    install -Dm644 {shlex.quote(str(origin_path))} "$pkgdir/usr/share/chengyu/suite/{name}.json"')
    recipe.extend(["}", ""])
    (work / "PKGBUILD").write_text("\n".join(recipe))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inputs", type=Path, required=True, help="locked Arch archives and detached signatures")
    parser.add_argument("--stages", type=Path, required=True, help="isolated CMake install trees")
    parser.add_argument("--apps", type=Path, required=True, help="ChengYuLinux source checkouts for the staged builds")
    parser.add_argument("--output", type=Path, required=True, help="directory for the package files and build logs")
    args = parser.parse_args()
    lock = json.loads(LOCK.read_text())
    inputs, stages, output = (path.resolve() for path in (args.inputs, args.stages, args.output))
    output.mkdir(parents=True, exist_ok=True)
    claims = {}
    planned = []
    for app, record in lock["applications"].items():
        checkout = args.apps / ("chengyu-" + app)
        commit = subprocess.check_output(["git", "-C", str(checkout), "rev-parse", "HEAD"], text=True).strip()
        if commit != record["commit"] or subprocess.check_output(["git", "-C", str(checkout), "status", "--porcelain"], text=True):
            raise ValueError(f"{checkout}: source checkout differs from the locked commit")
    with tempfile.TemporaryDirectory(prefix="chengyu-suite-") as temporary:
        work = Path(temporary)
        keyring = work / "archlinux.gpg"
        subprocess.run(["gpg", "--batch", "--no-options", "--dearmor", "--output", str(keyring),
                        str(ARCH_KEYRING / "archlinux.gpg")], check=True)
        revoked = [
            line.upper() for line in (ARCH_KEYRING / "archlinux-revoked").read_text().splitlines()
            if re.fullmatch(r"[a-fA-F0-9]{8,64}", line)
        ]
        records = lock["runtime"] + list(lock["applications"].values())
        with ThreadPoolExecutor(max_workers=6) as pool:
            components = list(pool.map(lambda record: read_component(inputs, record, keyring, revoked), records))
        n_runtime = len(lock["runtime"])
        runtime = components[:n_runtime]
        for component in runtime:
            for name in component.files:
                if name in claims:
                    raise ValueError(f"{name}: claimed by {claims[name]} and {component.origin['name']}")
                claims[name] = component.origin["name"]
        runtime_release = f'{lock["runtime_version"]}-{lock["runtime_pkgrel"]}'
        planned.append(("chengyu-runtime", runtime_release, runtime, None, set(), [lock["desktop"]]))
        for component in components[n_runtime:]:
            app = component.origin["name"]
            stage = work / ("stage-" + app)
            shutil.copytree(stages / app, stage, symlinks=True)
            subprocess.run(
                [sys.executable, str(SOURCE / "scripts/desktop-shortcuts.py"),
                 str(SOURCE / "defaults/xdg/chengyu-shortcutsrc"), "install",
                 str(stage / "opt/chengyu-desktop/share/chengyu/xdg"),
                 str(stage / "usr/share/applications")],
                check=True,
            )
            files, excluded = app_files(stage, component.files)
            for name in files:
                if name in claims:
                    raise ValueError(f"{name}: claimed by {claims[name]} and {app}")
                claims[name] = app
            upstream_version = component.origin["version"].rsplit("-", 1)[0]
            package_version = f"{upstream_version}-{component.origin['pkgrel']}"
            planned.append(("chengyu-" + app, package_version, [component], stage, excluded,
                            ["chengyu-runtime=" + lock["runtime_version"]]))

        for item in planned:
            name, version = item[:2]
            directory = work / name
            directory.mkdir()
            make_recipe(*item, directory)
            command = ["makepkg", "--nodeps", "--noextract", "--nocolor", "--force"]
            with (output / (name + ".log")).open("w") as log:
                subprocess.run(command, cwd=directory, env={**os.environ, "PKGDEST": str(output)},
                               check=True, stdout=log, stderr=subprocess.STDOUT)
            _, separator, unprefixed_version = version.partition(":")
            if separator:
                # Keep the epoch in package metadata and omit it from the published filename.
                prefix = f"{name}-{version}-"
                for archive in output.glob(f"{prefix}*.pkg.tar.*"):
                    suffix = archive.name.removeprefix(prefix)
                    archive.rename(archive.with_name(f"{name}-{unprefixed_version}-{suffix}"))
            print(f"Built {name}", flush=True)


if __name__ == "__main__":
    main()
