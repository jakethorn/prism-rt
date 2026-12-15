# Fit a parameter by rendering

Finds the direction of the sun from an image, by comparing renders with it.

![The target, the best first guess and the result](fit.jpg)

*The target, the best first guess and the result. Rendered on the CPU at 1920 × 640, not denoised.*

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/14_fit_by_rendering/fit_by_rendering.py
```

| Option | Default | Meaning |
| --- | --- | --- |
| `--azimuth` | 130 | Azimuth of the hidden sun, in degrees |
| `--elevation` | 35 | Elevation of the hidden sun, in degrees |
| `--size` | 192 | Width and height |
| `--spp` | 16 | Samples per pixel |
| `--output` | `fit.png` | Output file |

It writes `fit.png`, and prints each step and the result. It renders about 75 small images.

## Points to note

- `scene.params["sun.transform"] = ...` and a commit change only the light, so each render is fast.
- All renders use the same seed. The images then differ only because the sun moved, not because of noise.
- The search tests 24 directions, then refines the best one in smaller steps. It needs no derivatives.
- The same method works for any value in `scene.params`.

## See also

- [04_parameter_sweep](../04_parameter_sweep/)
- [10_convergence_study](../10_convergence_study/)
- [13_light_mixer](../13_light_mixer/)
