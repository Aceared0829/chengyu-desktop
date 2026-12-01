#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later

import json
import os
from pathlib import Path
import shutil
import subprocess
import unittest


ARCH_PACKAGING = Path(__file__).resolve().parents[1] / "packaging" / "arch"


class ArchReleaseTest(unittest.TestCase):
    @unittest.skipUnless(shutil.which("makepkg") and os.getuid() != 0, "requires makepkg as a regular user")
    def test_runtime_depends_on_the_desktop_package_being_released(self):
        source_info = subprocess.check_output(["makepkg", "--printsrcinfo"], cwd=ARCH_PACKAGING, text=True)
        fields = {}
        for line in source_info.splitlines():
            key, _, value = line.strip().partition(" = ")
            if key in {"pkgname", "pkgver", "pkgrel", "epoch"}:
                fields[key] = value
        epoch = f"{fields['epoch']}:" if "epoch" in fields else ""
        requirement = f"{fields['pkgname']}={epoch}{fields['pkgver']}-{fields['pkgrel']}"
        lock = json.loads((ARCH_PACKAGING / "suite" / "packages.lock.json").read_text(encoding="utf-8"))
        self.assertEqual(lock["desktop"], requirement)
