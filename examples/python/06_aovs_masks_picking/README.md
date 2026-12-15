# AOVs, masks and picking

Renders object ids, normals and depth as images, and finds the object under a pixel.

![Each object in a flat colour](masks.png) ![Surface normals](normals.png) ![Distance from the camera](depth.png)

*Object ids, normals, and distance from the camera. Rendered on the CPU at 1920 × 1920, not denoised.*

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/06_aovs_masks_picking/aovs_masks_picking.py assets/scenes/CornellBox.usda
```

| Option | Default | Meaning |
| --- | --- | --- |
| `scene` | Required | USD file |
| `--camera` | First camera in the file | Camera prim path |
| `--size` | 400 | Width and height |
| `--spp` | 32 | Samples per pixel |

It writes `masks.png`, `normals.png`, `depth.png` and `aovs.exr`. It prints the coverage of each object and the result of the pick.

## Points to note

- Ids are `int32`, and -1 where the ray hit nothing. Other AOVs are `float32`.
- `prim_id == i` is the mask of one object. Ids come from the pixel centre, so the mask has no mixed edges.
- `"cameraDepth"` is the distance along the view axis, and infinity where the ray hit nothing. `"depth"` is not a distance.
- `session.pick(x, y)` works only in a session started with `start()`. It returns the ids, the position and the normal.
- In a USD scene, `primId` identifies the object and `instanceId` (`Pick.instance_id`) is -1.
- `prism.io.write("aovs.exr", result)` stores every AOV as a layer.

## See also

- [08_synthetic_dataset](../08_synthetic_dataset/)
- [15_nerf_dataset](../15_nerf_dataset/)
- [18_click_to_focus](../18_click_to_focus/)
