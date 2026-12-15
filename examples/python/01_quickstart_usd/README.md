# Render a USD file

Loads a USD scene, renders it, and writes an EXR and a PNG file.

![The Cornell box](quickstart.jpg)

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/01_quickstart_usd/quickstart_usd.py assets/scenes/CornellBox.usda --camera /World/Camera
```

| Option | Default | Meaning |
| --- | --- | --- |
| `scene` | Required | USD file |
| `--camera` | First camera in the file | Camera prim path |
| `--width`, `--height` | 640, 480 | Image size |
| `--spp` | 64 | Samples per pixel |
| `--device` | `cpu` | `cpu`, `vulkan`, `metal` or `auto` |
| `--output` | `quickstart` | Base name of the two files |

It writes `quickstart.exr` and `quickstart.png`, and prints statistics of the image.

## Points to note

- A `Renderer` holds the colour settings, materials and caches. A `Scene` holds the objects. A `Session` renders a scene.
- `scene.commit()` applies your edits and compiles the materials. It is the slow step. A session renders only committed edits.
- `session.device_note` says why `auto` selected a device.
- AOVs are extra images, such as normals. `"cameraDepth"` is a distance, but `"depth"` is not.
- Images are read-only NumPy arrays of shape `(height, width, channels)`.
- EXR keeps linear values for every AOV. PNG has only the colour, ready for display.

## See also

- [02_scene_from_numpy](../02_scene_from_numpy/)
- [05_progressive_preview](../05_progressive_preview/)
- [06_aovs_masks_picking](../06_aovs_masks_picking/)
