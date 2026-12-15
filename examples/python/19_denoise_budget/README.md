# Samples with and without the denoiser

Finds how many samples a scene needs to reach a given quality, with and without denoising.

![Columns: 1, 16 and 256 samples per pixel, and the reference. Above: raw. Below: denoised](denoise_budget.jpg)

*Columns: 1, 16 and 256 samples per pixel, and the reference. Above: raw. Below: denoised. Rendered on the CPU at 1920 × 960.*

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/19_denoise_budget/denoise_budget.py assets/scenes/CornellBox.usda --camera /World/Camera
```

| Option | Default | Meaning |
| --- | --- | --- |
| `scene` | Required | USD file |
| `--camera` | Required | Camera prim path |
| `--size` | 256 | Width and height |
| `--reference-spp` | 2048 | Samples of the reference |
| `--target` | 45 | Quality to reach, as PSNR in dB |
| `--output` | `denoise_budget.png` | Output file |

It writes `denoise_budget.png`, and prints the quality for each number of samples. The reference takes most of the time. `--reference-spp 256 --size 128` is faster. It needs a build with a denoiser.

## Points to note

- `denoise=True` adds a `"denoised"` AOV. `"color"` stays the raw image.
- The `"albedo"` and `"normal"` AOVs help the denoiser to keep detail.
- `result.denoiser` names the denoiser. `result.render_seconds` and `result.denoise_milliseconds` give the time of each step.
- The quality is the PSNR of `x / (1 + x)`, so that very bright pixels do not dominate it.
- `create_scene(default_dome=True, ...)` lights a scene that has no light.

## See also

- [05_progressive_preview](../05_progressive_preview/)
- [06_aovs_masks_picking](../06_aovs_masks_picking/)
- [10_convergence_study](../10_convergence_study/)
