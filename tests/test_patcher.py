# SPDX-License-Identifier: GPL-2.0-or-later
"""The browser patcher's builds, feature list and version numbers (no firmware needed)."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT), str(ROOT / "vendor"), str(ROOT / "mods"), str(ROOT / "vendor/scripts/firmware")]

import c850_repack  # noqa: E402
import patcher  # noqa: E402


def test_two_builds_and_experimental_extends_standard():
    assert list(patcher.BUILDS) == ["standard", "experimental"]
    standard, experimental = (set(spec["mods"]) for spec in patcher.BUILDS.values())
    assert standard < experimental == set(patcher.MODS)


def test_the_site_lists_every_mod():
    listed = {mod for feature in patcher.FEATURES for mod in feature["mods"]}
    assert listed == set(patcher.MODS) - set(patcher.UNLISTED)


def test_every_mod_in_the_builds_is_in_this_repository():
    for name in patcher.MODS:
        assert (ROOT / "mods" / name / "cdj350" / "patch.py").is_file(), name


def test_each_build_has_its_own_version_that_installs_over_stock_and_back():
    versions = [spec["version"] for spec in patcher.BUILDS.values()]
    assert len(set(versions)) == len(versions)
    for label in versions + ["1.14"]:
        for old in versions + ["1.14"]:
            assert label == old or c850_repack.installs_over(label, old), (label, old)
