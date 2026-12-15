"""The cache policy through Python: Renderer keywords, trim_cache, cache_info
and clear_cache (machine-wide settings, docs/caches.md)."""

from __future__ import annotations

import pytest

import prismrt as prism


def test_keywords_set_the_limits():
    renderer = prism.Renderer(log=False, cache_budget_gb=3, shader_cache_budget_gb=1.5, session_cache_gb=2,
                              cache_max_age_days=7, shader_cache_max_age_days=0, cache_recent_use_hours=2,
                              cache_min_free_gb=4)
    limits = renderer.options.limits
    assert limits.cache_budget_gb == 3
    assert limits.shader_cache_budget_gb == 1.5
    assert limits.session_cache_gb == 2
    assert limits.cache_max_age_days == 7
    assert limits.shader_cache_max_age_days == 0
    assert limits.cache_recent_use_hours == 2
    assert limits.cache_min_free_gb == 4


def test_unset_keywords_keep_the_defaults(monkeypatch):
    for name in ("PRISM_DISK_CACHE_GB", "PRISM_SHADER_CACHE_GB", "PRISM_SESSION_CACHE_GB",
                 "PRISM_CACHE_MAX_AGE_DAYS", "PRISM_SHADER_CACHE_MAX_AGE_DAYS", "PRISM_CACHE_RECENT_USE_HOURS",
                 "PRISM_CACHE_MIN_FREE_GB"):
        monkeypatch.delenv(name, raising=False)
    limits = prism.Renderer(log=False).options.limits
    assert limits.cache_budget_gb == 0 and limits.session_cache_gb == 0
    assert limits.cache_max_age_days == -1 and limits.cache_recent_use_hours == -1


def test_cache_info_and_trim(tmp_path):
    info = prism.cache_info(cache_directory=tmp_path)
    assert [pool.name for pool in info.pools] == ["scene", "installation"]
    assert info.free_bytes > 0
    result = prism.trim_cache(cache_directory=tmp_path)
    assert result.bytes_after <= result.bytes_before


def test_clear_cache_does_not_raise(tmp_path):
    result = prism.clear_cache(cache_directory=tmp_path)
    assert not result.refused
    assert result.files_removed == 0
    with pytest.raises(prism.InvalidArgumentError):
        prism.clear_cache("bogus", cache_directory=tmp_path)
