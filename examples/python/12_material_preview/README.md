# Preview a material

Renders MaterialX materials on a shader ball.

```python
import prismrt as prism

result = prism.preview_material("marble.mtlx")
prism.io.write("marble.png", result)
```

![A marble material on the shader ball](preview.png) ![Two materials](previews.png)

<sub>The preview scene is the USD Working Group's [Standard Shader Ball](https://github.com/usd-wg/assets/tree/main/full_assets/StandardShaderBall) (CC BY 4.0; see [resources/shaderball/ATTRIBUTION.md](../../../resources/shaderball/ATTRIBUTION.md)).</sub>

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/12_material_preview/material_preview.py assets/materials/standard_surface_marble_solid.mtlx assets/materials/open_pbr_car_paint.mtlx
```

| Option | Default | Meaning |
| --- | --- | --- |
| `looks` | Required | `.mtlx` files. The first material of each is used |
| `--size` | 320 | Width and height |
| `--spp` | 64 | Samples per pixel |
| `--device` | `cpu` | `cpu`, `vulkan`, `metal` or `auto` |

It writes `preview.png` (the first material) and `previews.png` (all of them).

## Points to note

- `preview_material` accepts a `.mtlx` path, MaterialX XML text or a `MaterialX.Document`. Other arguments, such as `samples` and `device`, go to the session.
- `renderer=` uses your renderer and its caches again.
- For many materials, load the scene once with `prism.usd.load_material_preview(scene, path)`. Its material is `preview_material`.
- `scene.update_material("preview_material", kind="materialx_file", path=..., material_name="")` changes that material. An empty name selects the first material of the file. The commit compiles only the new one.

## See also

- [09_usd_unsaved_edits](../09_usd_unsaved_edits/)
- [11_gltf_material_swap](../11_gltf_material_swap/)
- [17_white_furnace](../17_white_furnace/)
