"""prismrt.__version__ and prismrt.build_info() (docs/python.md)."""

from __future__ import annotations

import os
import re

import prismrt as prism


def test_version_is_the_cmake_version():
    assert re.fullmatch(r"\d+\.\d+\.\d+([a-z]+\d+)?", prism.__version__)
    expected = os.environ.get("PRISM_TEST_VERSION")
    if expected:
        assert prism.__version__ == expected


def test_build_info_fields():
    info = prism.build_info()
    assert info["version"] == prism.__version__
    assert re.fullmatch(r"[0-9a-f]{7,}|unknown", info["git_hash"])
    assert isinstance(info["git_dirty"], bool)
    assert re.fullmatch(r"\d{4}-\d{2}-\d{2}|unknown", info["commit_date"])
    assert re.fullmatch(r"\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z", info["build_time"])
    assert info["build_type"]
    assert info["compiler"]
    assert info["platform"] and info["architecture"]
    assert "cpu" in info["devices"]
    dependencies = info["dependencies"]
    for name in ("OpenUSD", "MaterialX", "OpenColorIO", "OpenImageIO", "Embree", "oneTBB"):
        assert dependencies.get(name), name


def test_build_info_has_no_local_paths():
    text = repr(prism.build_info())
    assert "\\" not in text and ":/" not in text and "/Users/" not in text and "/home/" not in text
