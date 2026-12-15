# Click to focus

Renders with depth of field and focuses on the object under a pixel.

![Focus on the near, middle and far ball](rack_focus.jpg)

*Focus on the near, middle and far ball. The cross marks the pixel. Rendered on the CPU at 1138 × 1920, not denoised.*

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/18_click_to_focus/click_to_focus.py
```

| Option | Default | Meaning |
| --- | --- | --- |
| `--width`, `--height` | 480, 270 | Image size |
| `--spp` | 128 | Samples per pixel |
| `--f-stop` | 1.4 | Aperture. A smaller number gives more blur |
| `--output` | `rack_focus.png` | Output file |

It writes `rack_focus.png`, and prints the object and the distance for each pixel.

## Points to note

- `f_stop` turns depth of field on. The default, 0, keeps everything sharp.
- Lens values are in tenths of a scene unit, as in USD. `vertical_fov` keeps the view the same for any focal length.
- `pick(x, y)` needs a session started with `start()`. Here it has one sample and runs beside the session that renders.
- The focus distance is measured along the view axis: `dot(position - eye, forward)`.
- `scene.update_camera("cam", f_stop=..., focus_distance=...)` needs no commit.
- `scene.name_of(handle)` returns the name of the selected instance.

## See also

- [03_turntable](../03_turntable/)
- [05_progressive_preview](../05_progressive_preview/)
- [06_aovs_masks_picking](../06_aovs_masks_picking/)
