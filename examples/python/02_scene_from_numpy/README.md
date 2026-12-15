# Build a scene from NumPy arrays

Builds a terrain, 24 spheres, a light and a sky in code, without a scene file.

![A sine-wave terrain and 24 spheres](procedural.jpg)

*Rendered on the CPU at 1920 × 1080, not denoised.*

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/02_scene_from_numpy/scene_from_numpy.py
```

| Option | Default | Meaning |
| --- | --- | --- |
| `--width`, `--height` | 800, 450 | Image size |
| `--spp` | 64 | Samples per pixel |
| `--output` | `procedural.png` | Output file |

It writes `procedural.png`.

## Points to note

- A mesh or a sphere set is only geometry. An instance places it in the scene. Many instances can share one geometry.
- Each object has a unique name. Later calls accept the name or the returned handle.
- A contiguous `float32` array is read at the first `commit()` without a copy. Changes made before that commit are used; later ones need `update_mesh_points` and another commit.
- Matrices use the USD layout: `a @ b` applies `a` first. Scale first, then translate.
- `+Y` is up. Cameras and rect lights look along their local `-Z` axis. `prism.look_at(eye, target)` builds the matrix.
- Colours are linear, not sRGB.
- `prism.render` commits the scene, creates a session and renders in one call.

## See also

- [04_parameter_sweep](../04_parameter_sweep/)
- [07_scene_from_dict](../07_scene_from_dict/)
- [16_data_plots](../16_data_plots/)
