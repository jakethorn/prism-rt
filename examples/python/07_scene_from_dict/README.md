# Build a scene from a dictionary

Describes a scene as a dictionary, as you can store in JSON, and adds a glTF model to it.

![A marble sphere, a glowing bulb and a pawn](from_dict.jpg)

*Rendered on the CPU at 1920 × 1200, not denoised.*

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/07_scene_from_dict/scene_from_dict.py
```

It has no options. It writes `from_dict.png`, and shows the error message for a wrong reference.

## Points to note

- Each section, such as `materials` or `lights`, maps a name to the arguments of the `add_*` function.
- Instances refer to geometry and materials by name, in any order.
- The dictionary can also contain NumPy arrays and matrices, which JSON cannot store.
- `prism.gltf.load(scene, path, name="pawn")` adds a model to the same scene. Its instance is `pawn.instance`.
- A wrong name raises `NotFoundError` with its location: `scene.instances['floor'].materials[0]: no material named 'whyte'`.
- `scene.to_dict()` returns the dictionary again, without the objects that a loader added.

## See also

- [04_parameter_sweep](../04_parameter_sweep/)
- [09_usd_unsaved_edits](../09_usd_unsaved_edits/)
- [11_gltf_material_swap](../11_gltf_material_swap/)
