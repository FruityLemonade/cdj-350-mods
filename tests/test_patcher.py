# SPDX-License-Identifier: GPL-2.0-or-later
"""The browser patcher's builds, feature list and version numbers (no firmware needed)."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT), str(ROOT / "vendor"), str(ROOT / "mods"), str(ROOT / "vendor/scripts/firmware")]

import pytest  # noqa: E402

import c850_repack  # noqa: E402
import patcher  # noqa: E402


def test_two_builds_and_experimental_extends_standard():
    assert list(patcher.BUILDS) == ["standard", "experimental"]
    standard, experimental = (set(spec["mods"]) for spec in patcher.BUILDS.values())
    assert standard < experimental == set(patcher.MODS)


def test_the_site_lists_every_mod():
    listed = {mod for feature in patcher.FEATURES for mod in feature["mods"]}
    assert listed == set(patcher.MODS) - set(patcher.UNLISTED)


def test_every_feature_is_in_the_right_builds():
    standard = set(patcher.BUILDS["standard"]["mods"])
    for feature, shown in zip(patcher.FEATURES, patcher.site_features()):
        mods = set(feature["mods"])
        assert mods <= standard or not mods & standard, feature["name"]      # never half in a build
        assert shown["builds"] == (["standard", "experimental"] if mods <= standard else ["experimental"])
        # "Every mod here has been tested on a real CDJ-350", and none of the others has.
        assert ("emulatorOnly" in feature) == (not mods <= standard), feature["name"]


# What cdj-850-mods' docs/site-guide.md asks of an entry, as far as a test can tell.
LIMITS = {"name": 40, "card": 60, "what": 130, "note": 80, "danger": 80}


@pytest.mark.parametrize("feature", patcher.FEATURES, ids=lambda feature: feature["name"])
def test_a_feature_follows_the_site_guide(feature):
    required = {"group", "name", "mods", "what"}
    assert required <= feature.keys() <= required | {"card", "emulatorOnly", "note", "danger"}
    assert not {"emulatorOnly", "danger"} <= feature.keys(), "danger already says more"
    for key, limit in LIMITS.items():
        text = feature.get(key, "x." if key == "what" else "x")
        assert text == text.strip() and len(text) <= limit, f"{key}: at most {limit} characters"
        assert text.endswith(".") == (key == "what"), f"{key}: full stop only after what"
        assert not re.search("[\u2014!;]" if key == "what" else "[\u2014!]", text), f"{key}: plain sentences"


def test_the_build_cards_stay_short_and_miss_nothing_big():
    lines = {}
    for feature, shown in zip(patcher.FEATURES, patcher.site_features()):
        assert "card" in feature or feature["group"] == "Small fixes and extras", feature["name"]
        if "card" in feature:       # a shared line must not promise a mod the build doesn't have
            assert lines.setdefault(feature["card"], shown["builds"]) == shown["builds"], feature["name"]
    assert len(lines) <= 14


def test_features_stay_together_in_the_three_groups():
    groups = [feature["group"] for feature in patcher.FEATURES]
    assert [group for index, group in enumerate(groups) if group not in groups[:index]] == [
        "The big upgrades", "Better every day", "Small fixes and extras"]
    assert groups == sorted(groups, key=groups.index)


def test_the_site_does_not_link_to_the_manufacturer():
    page = "".join((ROOT / "web" / name).read_text(encoding="utf-8") for name in ("index.html", "app.mjs"))
    assert not re.search(r"https?://[^\s\"'<>]*(pioneer|alphatheta)", page + repr(patcher.FEATURES), re.I)


def test_every_mod_in_the_builds_is_in_this_repository():
    for name in patcher.MODS:
        assert (ROOT / "mods" / name / "cdj350" / "patch.py").is_file(), name


def test_each_build_has_its_own_version_that_installs_over_stock_and_back():
    versions = [spec["version"] for spec in patcher.BUILDS.values()]
    assert len(set(versions)) == len(versions)
    for label in versions + ["1.14"]:
        for old in versions + ["1.14"]:
            assert label == old or c850_repack.installs_over(label, old), (label, old)
