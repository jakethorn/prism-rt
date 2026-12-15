# The generated-MDL disk cache's key covers what the generator adds to a
# module (repairs/specular_albedo.cpp): the specular and coat albedo tables
# and the anisotropic roughness function and correction table. Changing any
# of them (test hooks: PRISM_TEST_SPECULAR_ALBEDO_SCALE,
# PRISM_TEST_COAT_ALBEDO_SCALE, PRISM_TEST_SPECULAR_ANISOTROPY_SCALE scale a
# table, as a regeneration would; PRISM_TEST_SPECULAR_ALBEDO_ALPHA_VARIANT
# marks the function as another version) misses the entries written before,
# and the same definitions hit. Each probe is a fresh process on one cache
# directory; its module calls every added function (material_generation_cache.cpp,
# --probe-albedo).
import os
import pathlib
import subprocess
import sys
import tempfile

exe = pathlib.Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix="prism-generated-mdl-albedo-") as work:
    cache = pathlib.Path(work) / "cache"
    cache.mkdir()

    HOOKS = ("PRISM_TEST_SPECULAR_ALBEDO_SCALE", "PRISM_TEST_COAT_ALBEDO_SCALE",
             "PRISM_TEST_SPECULAR_ALBEDO_ALPHA_VARIANT", "PRISM_TEST_SPECULAR_ANISOTROPY_SCALE")

    def run(hook=None, value=None):
        env = os.environ.copy()
        env["PRISM_CACHE_DIR"] = str(cache)
        env.pop("PRISM_DISABLE_GENERATION_CACHE", None)
        for name in HOOKS:
            env.pop(name, None)
        if hook:
            env[hook] = value
        result = subprocess.run([str(exe), "--probe-albedo"], env=env, text=True,
                                capture_output=True)
        if result.returncode == 77:
            raise SystemExit(77)
        if result.returncode:
            raise RuntimeError(result.stdout + result.stderr)
        line = next((x for x in result.stdout.splitlines() if x.startswith("persistentProbe=")), None)
        if not line:
            raise RuntimeError("probe output missing: " + result.stdout)
        fields = dict(item.split("=", 1) for item in line.split())
        return fields["persistentProbe"], fields["hash"], fields["lookup"]

    first = run()
    if first[0] != "miss" or first[2] != "yes":
        raise RuntimeError("cold probe: expected a miss of a module with the definitions, got %s" % (first,))
    same = run()
    if same[0] != "hit" or same[1] != first[1]:
        raise RuntimeError("same definitions: expected a hit of the same source, got %s" % (same,))
    sources = {first[1]}
    for hook, value in (("PRISM_TEST_SPECULAR_ALBEDO_SCALE", "0.5"), ("PRISM_TEST_COAT_ALBEDO_SCALE", "0.5"),
                        ("PRISM_TEST_SPECULAR_ALBEDO_ALPHA_VARIANT", "2"),
                        ("PRISM_TEST_SPECULAR_ANISOTROPY_SCALE", "0.5")):
        changed = run(hook, value)
        if changed[0] != "miss":
            raise RuntimeError("%s: the cache served the module written with the old definitions" % hook)
        if changed[1] in sources:
            raise RuntimeError("%s: the generated source did not change" % hook)
        sources.add(changed[1])
        again = run(hook, value)
        if again[0] != "hit" or again[1] != changed[1]:
            raise RuntimeError("%s, warm: expected a hit of its own source, got %s" % (hook, again))
    back = run()
    if back[0] != "hit" or back[1] != first[1]:
        raise RuntimeError("original definitions: expected their own entry, got %s" % (back,))
    print("generated MDL cache key follows the albedo tables and the roughness function")
