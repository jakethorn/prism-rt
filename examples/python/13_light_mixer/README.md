# Light mixer

Renders each light alone, then mixes the images to get new lighting without another render.

![Studio, sunset, neon and overcast lighting](light_mixer.jpg)

*Studio, sunset, neon and overcast, mixed from the same ten renders. Rendered on the CPU at 1920 × 480, not denoised.*

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/13_light_mixer/light_mixer.py
```

| Option | Default | Meaning |
| --- | --- | --- |
| `--size` | 256 | Width and height |
| `--spp` | 64 | Samples per pixel |
| `--output` | `light_mixer.png` | Output file |

It writes `light_mixer.png`. It also compares a mix with a real render, and finds the light settings from an image.

## Points to note

- Light is additive. An image with two lights is the sum of the two images with one light each.
- The script renders three lights in red, green and blue, and the sky: ten images. `np.tensordot(weights, basis, axes=1)` mixes them.
- One render per colour channel keeps the mix exact in every working space.
- A fixed seed and `adaptive_threshold=0.0` give all images the same samples. Clamps must be off, because they are not linear.
- `np.linalg.lstsq` solves the inverse problem: which light settings made this image.

## See also

- [04_parameter_sweep](../04_parameter_sweep/)
- [14_fit_by_rendering](../14_fit_by_rendering/)
- [17_white_furnace](../17_white_furnace/)
