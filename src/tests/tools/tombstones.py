#!/usr/bin/env python3
"""Unit tests for tools/shared/tombstones.py against the history of the repo."""

from __future__ import annotations

import subprocess
import unittest
from pathlib import Path

from helper import ROOT

from shared.tombstones import fnv1a64, generate_tombstones

RELEASE_1_13 = "a9f3e479e7"
SHIP_DIR = ROOT / "data/trx/ship"
OLD_MODULE = "modules/inv_ring.lua"


def git(*args: str) -> subprocess.CompletedProcess[bytes]:
    return subprocess.run(
        ["git", "-C", str(ROOT), *args], capture_output=True, check=False
    )


def has_release_history() -> bool:
    shallow = git("rev-parse", "--is-shallow-repository").stdout.strip()
    return (
        shallow == b"false"
        and git("merge-base", "--is-ancestor", RELEASE_1_13, "HEAD").returncode == 0
    )


@unittest.skipUnless(has_release_history(), "needs the history of 1.13")
class TestTombstones(unittest.TestCase):
    tombstones: dict[str, list[str]]

    @classmethod
    def setUpClass(cls) -> None:
        cls.tombstones = generate_tombstones(ROOT, SHIP_DIR)

    def test_a_file_of_the_old_modules_folder_is_listed(self) -> None:
        tombstones = self.tombstones
        old = git("show", f"{RELEASE_1_13}:data/trx/ship/{OLD_MODULE}").stdout
        self.assertIn(OLD_MODULE, tombstones)
        self.assertIn(f"{fnv1a64(old):016x}", tombstones[OLD_MODULE])

    def test_the_moved_folders_are_not_listed_as_shipped(self) -> None:
        tombstones = self.tombstones
        self.assertNotIn("lua/common/inv_ring.lua", tombstones)
        self.assertTrue(Path(SHIP_DIR / "lua/common/inv_ring.lua").is_file())


if __name__ == "__main__":
    unittest.main()
