# Dataset for 3D reconstruction

Renders a model from many positions and writes the exact cameras, for NeRF and Gaussian splatting tools.

<img src="nerf_dataset/images/0000.png" alt="View 1" width="240"> <img src="nerf_dataset/images/0004.jpg" alt="View 5" width="240"> <img src="nerf_dataset/images/0008.png" alt="View 9" width="240"> <img src="nerf_dataset/images/0011.png" alt="View 12" width="240">

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/15_nerf_dataset/nerf_dataset.py --views 12 --size 256
```

| Option | Default | Meaning |
| --- | --- | --- |
| `model` | `examples/python/assets/pawn.gltf` | glTF file |
| `--views` | 24 | Number of cameras |
| `--size` | 400 | Width and height |
| `--spp` | 64 | Samples per pixel |
| `--fov` | 35 | Vertical field of view in degrees |
| `--out` | `nerf_dataset` | Output folder |

It writes the images with their masks and depth, the cameras (`transforms.json`, which instant-ngp and nerfstudio read), and a point cloud (`points.ply`).

## Points to note

- Small renders of the `Pworld` AOV (the world position of each pixel) measure the size of the model.
- `np.isfinite(depth)` is the mask of the model, because `cameraDepth` is infinity elsewhere.
- PrismRT matrices are row-major with the translation in the last row. NeRF tools need the transpose.
- The focal length in pixels is `0.5 * size / tan(fov / 2)`.
- The point cloud uses the `Pworld` position and the colour of each visible pixel.

## See also

- [03_turntable](../03_turntable/)
- [06_aovs_masks_picking](../06_aovs_masks_picking/)
- [08_synthetic_dataset](../08_synthetic_dataset/)
