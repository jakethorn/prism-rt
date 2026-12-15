# 3D data plots

Renders a scatter plot and a surface plot from NumPy data.

![900 points in three classes](scatter.jpg) ![sin(r) / r, coloured by height](surface.jpg)

*Rendered on the CPU at 1920 × 1440, not denoised.*

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/16_data_plots/data_plots.py
```

| Option | Default | Meaning |
| --- | --- | --- |
| `--csv` | Generated points | File with rows of `x,y,z,label`, where `label` is an integer |
| `--width`, `--height` | 640, 480 | Image size |
| `--spp` | 96 | Samples per pixel |

It writes `scatter.png` and `surface.png`.

## Points to note

- One `add_spheres(centres, radii)` call holds all points of a class. It needs one instance and one material.
- `add_material(mtlx_string=...)` accepts MaterialX as text.
- `primvars=[("displayColor", colors, "vertex")]` gives each vertex a colour. A `diffuse` material reads it with `display_color_primvar=True`.
- `counts=` gives the number of vertices of each face, here four.
- The floor and the axes are one cube with different scales.

## See also

- [02_scene_from_numpy](../02_scene_from_numpy/)
- [06_aovs_masks_picking](../06_aovs_masks_picking/)
- [17_white_furnace](../17_white_furnace/)
