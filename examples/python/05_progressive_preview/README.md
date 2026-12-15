# Progressive render

Renders in the background, saves previews, and stops at a time limit or a noise level.

![The InOneWeekend scene converges from a noisy first pass to a clean image, with the sample count in a corner](progressive.webp)

*Not real time: the animation is sped up. Each frame is a separate render at a growing sample count.*

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/05_progressive_preview/progressive_preview.py assets/scenes/InOneWeekend.usda --budget 20 --width 640 --height 360
```

| Option | Default | Meaning |
| --- | --- | --- |
| `scene` | Required | USD file |
| `--camera` | First camera in the file | Camera prim path |
| `--width`, `--height` | 960, 540 | Image size |
| `--spp` | 1024 | Maximum samples per pixel |
| `--threshold` | 0.01 | Noise level at which a pixel stops. 0: off |
| `--budget` | 60 | Time limit in seconds |
| `--preview-every` | 5 | Seconds between previews |
| `--device` | `cpu` | `cpu`, `vulkan`, `metal` or `auto` |
| `--frames` | None | Folder for a numbered copy of every preview, with the sample count in its name |

It writes `preview.png` during the render, then `final.png` and `final.exr`. Ctrl-C stops it cleanly.

The animation above shows the image after 1 to 1024 samples per pixel, rendered on Metal at 1280×720 with `--threshold 0`: previews from `--frames`, and for the first passes, which come faster than previews are written, runs with `--spp 1`, `--spp 2` and so on (with the same seed, they give the same image as the pass). It was made into a WebP with [tools/docs/make_animation.py](../../../tools/docs/make_animation.py) `--spp-label`.

## Points to note

- `session.start()` returns at once and renders in the background. `session.render()` waits for the result.
- `session.wait(0.25)` waits for a short time and reports the state. `session.aov("color")` copies the last finished pass.
- `session.cancel()` stops the render and keeps its samples. `with session:` also stops it at exit.
- A progress callback returns `True` to continue and `False` to cancel. Keep it short, because it holds the Python lock.
- With adaptive sampling, `samples` is a maximum for each pixel.

## See also

- [06_aovs_masks_picking](../06_aovs_masks_picking/)
- [10_convergence_study](../10_convergence_study/)
- [18_click_to_focus](../18_click_to_focus/)
