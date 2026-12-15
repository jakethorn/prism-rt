# Synthetic training data

Renders random scenes with exact masks and depth, to train a vision model.

<img src="dataset/00000.jpg" alt="Sample 1" width="240"> <img src="dataset/00002.jpg" alt="Sample 3" width="240"> <img src="dataset/00004.jpg" alt="Sample 5" width="240">

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/08_synthetic_dataset/synthetic_dataset.py --samples 6
```

| Option | Default | Meaning |
| --- | --- | --- |
| `--samples` | 10 | Number of samples |
| `--objects` | 6 | Objects in each scene |
| `--size` | 256 | Width and height |
| `--spp` | 32 | Samples per pixel |
| `--out` | `dataset` | Output folder |
| `--seed` | 0 | Seed of the random scenes |

For each sample it writes the image (`.png`), the mask and the depth (`.npy`), and a description (`.json`).

## Points to note

- The scene is built once. Each sample only edits it, so commits are fast.
- `add_instance(..., prim_id=i + 1)` sets the value of an object in the `primId` AOV. That image is the mask.
- A `distant` light has a direction and no position. With `normalize=True`, its intensity does not depend on its angular size.
- `session.render(seed=n)` gives each sample its own noise, and the same `n` repeats the image.
- `counts=` gives the number of vertices of each face. Without it, meshes are triangles.
- `torch.from_dlpack(result.aovs["color"])` gives the pixels to PyTorch without a copy.

## See also

- [04_parameter_sweep](../04_parameter_sweep/)
- [06_aovs_masks_picking](../06_aovs_masks_picking/)
- [15_nerf_dataset](../15_nerf_dataset/)
