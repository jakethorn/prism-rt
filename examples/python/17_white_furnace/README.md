# White furnace test

Tests if a material loses or creates energy, in light that is white from every direction.

![Above: the renders. Below: the energy that each material loses or gains](furnace.png)

*Above: the renders. Below: energy lost (blue) or gained (red), with full colour at 5%.*

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/17_white_furnace/white_furnace.py
python examples/python/17_white_furnace/white_furnace.py assets/materials/standard_surface_marble_solid.mtlx
```

| Option | Default | Meaning |
| --- | --- | --- |
| `materials` | A white metal at five roughness values | `.mtlx` files |
| `--size` | 160 | Width and height of each panel |
| `--spp` | 256 | Samples per pixel |
| `--output` | `furnace.png` | Output file |

It writes `furnace.png`, and prints the mean, minimum and maximum for each material.

## Points to note

- A white material that keeps all energy has a value of 1 and disappears into the background. More than 1 is an error.
- A coloured material absorbs light, so it can be below 1.
- `add_environment(color=(1, 1, 1))` makes the white light.
- The script sets `indirect_clamp=0.0`, `max_depth=64`, `adaptive_threshold=0.0` and the seed, because each can change the result.
- `scene.update_material("look", ...)` replaces the material, and the commit compiles only that one.
- `scene.diagnostics()` lists the warnings and errors of the last commit.

## See also

- [10_convergence_study](../10_convergence_study/)
- [11_gltf_material_swap](../11_gltf_material_swap/)
- [12_material_preview](../12_material_preview/)
