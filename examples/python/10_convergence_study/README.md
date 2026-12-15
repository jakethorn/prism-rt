# Convergence study

Measures how the noise decreases as the number of samples increases.

It prints numbers and writes no image.

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/10_convergence_study/convergence_study.py assets/scenes/CornellBox.usda --camera /World/Camera
```

| Option | Default | Meaning |
| --- | --- | --- |
| `scene` | Required | USD file |
| `--camera` | Required | Camera prim path |
| `--size` | 128 | Width and height |
| `--reference-spp` | 2048 | Samples of the reference |
| `--device` | `cpu` | `cpu`, `vulkan`, `metal` or `auto` |

It prints the error for 1 to 128 samples and the slope of the curve. The reference takes most of the time. `--reference-spp 512 --size 64` is faster.

## Points to note

- `adaptive_threshold=0.0` turns adaptive sampling off, so each pixel gets the exact number of samples.
- `session.render(samples=..., seed=...)` changes both values for one call.
- The study averages three seeds for each number of samples. The reference has its own seed.
- The error of random samples has a slope of -0.5 on logarithmic axes. PrismRT uses low-discrepancy samples, which can be steeper.
- A flatter slope means bias, very bright pixels, or a reference with too few samples.

## See also

- [05_progressive_preview](../05_progressive_preview/)
- [17_white_furnace](../17_white_furnace/)
- [19_denoise_budget](../19_denoise_budget/)
