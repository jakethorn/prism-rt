# Studio backdrop

Renders a model on a studio backdrop: a floor curving into a wall, with its own lights and a camera that frames the model.

```python
import prismrt as prism

result = prism.render_backdrop("pawn.gltf", "light")
prism.io.write("pawn.png", result)
```

![The pawn on the light and the dark backdrop](backdrops.png)

`shape="wall"` (`--backdrop-shape wall`) puts a flat wall in a sharp corner behind the model instead of the curve:

![The pawn on the light backdrop with a wall](wall.jpg)

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/21_studio_backdrop/studio_backdrop.py examples/python/assets/pawn.gltf
```

| Option | Default | Meaning |
| --- | --- | --- |
| `model` | Required | A USD, glTF or OBJ file. The second part of the script loads it as glTF |
| `--width`, `--height` | 480, 320 | Image size of each look |
| `--spp` | 128 | Samples per pixel |
| `--device` | `cpu` | `cpu`, `vulkan`, `metal` or `auto` |

It writes `backdrops.png` (both looks) and `square.png` (the dark look in a square image).

## Points to note

- `render_backdrop` loads USD, glTF and OBJ files. A USD stage stands on its `upAxis`; glTF and OBJ on y. Other arguments, such as `samples` and `device`, go to the session.
- While the backdrop is on, only its key light and dome light the scene.
- `prism.add_backdrop(scene, style, aspect_ratio=...)` adds it to a scene of your own. Its camera is `backdrop.camera`, framed for that aspect ratio.
- `bounds=((x0, y0, z0), (x1, y1, z1))` frames a part of the scene, for example without its ground plane.

## See also

- [Studio backdrop](../../../docs/backdrop.md)
- [12_material_preview](../12_material_preview/)
- [07_scene_from_dict](../07_scene_from_dict/)
