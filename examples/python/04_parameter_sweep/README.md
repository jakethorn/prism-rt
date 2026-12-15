# Parameter sweep

Changes the intensity of a light and the colour of a ball, and puts the twelve renders in one image.

![Rows: light intensity 5, 15 and 45. Columns: four ball colours](sweep.jpg)

*Rows: light intensity 5, 15 and 45. Columns: four ball colours. Rendered on the CPU at 1920 × 1440, not denoised.*

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/04_parameter_sweep/parameter_sweep.py
```

| Option | Default | Meaning |
| --- | --- | --- |
| `--size` | 200 | Width and height of each panel |
| `--spp` | 32 | Samples per pixel |
| `--output` | `sweep.png` | Output file |

It writes `sweep.png`, and prints what each commit rebuilt.

## Points to note

- `scene.params` gives access to every field by name, for example `params["key.intensity"] = 15`. `params.update()` commits the edits.
- A commit rebuilds only what changed. Here that is one light and one material, and no mesh.
- Result images are read-only. Use `.copy()` to change the pixels.
- `prism.Image(array)` makes an image from a `float32` array, for `prism.io.write`.

## See also

- [07_scene_from_dict](../07_scene_from_dict/)
- [08_synthetic_dataset](../08_synthetic_dataset/)
- [13_light_mixer](../13_light_mixer/)
