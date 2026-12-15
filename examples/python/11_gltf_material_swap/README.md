# Change the material of a model

Renders a glTF model with its own material, then with two MaterialX materials.

![The pawn with its own material, in marble and in car paint](looks.png)

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/11_gltf_material_swap/gltf_material_swap.py
```

| Option | Default | Meaning |
| --- | --- | --- |
| `model` | `examples/python/assets/pawn.gltf` | glTF file |
| `--looks` | Marble and car paint | `.mtlx` files |
| `--size` | 320 | Width and height of each panel |
| `--spp` | 64 | Samples per pixel |

It writes `looks.png`, and prints what each commit rebuilt.

## Points to note

- `prism.gltf.load(scene, path, name="model")` adds the mesh, the materials and the instance `model.instance`.
- `scene.add_material(mtlx_file=path)` adds a MaterialX material. The next commit compiles it, and the cache keeps the result.
- `scene.set_materials(instance, [material])` replaces the material of the instance.
- `commit()` returns what it rebuilt. A material change converts no mesh, after the first commit.

## See also

- [07_scene_from_dict](../07_scene_from_dict/)
- [12_material_preview](../12_material_preview/)
- [17_white_furnace](../17_white_furnace/)
