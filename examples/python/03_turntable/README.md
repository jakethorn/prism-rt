# Turntable

Moves the camera around a USD scene and writes one image per step.

![The camera circles the InOneWeekend scene: a glass, a metal and a matte sphere in a field of small coloured spheres](turntable.webp)

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/03_turntable/turntable.py assets/scenes/InOneWeekend.usda --frames 8 --width 320 --height 320
```

| Option | Default | Meaning |
| --- | --- | --- |
| `scene` | Required | USD file |
| `--frames` | 36 | Number of images |
| `--width`, `--height` | 480, 480 | Image size |
| `--spp` | 32 | Samples per pixel |
| `--device` | `cpu` | `cpu`, `vulkan`, `metal` or `auto` |
| `--radius` | Distance to the object in the centre | Distance from the camera to the orbit centre |

It writes `turntable_000.png`, `turntable_001.png` and so on. To make a video: `ffmpeg -framerate 24 -i turntable_%03d.png turntable.mp4`.

The animation above has 60 frames at 1280×720 and 256 samples per pixel, rendered on Metal, made into a WebP with [tools/docs/make_animation.py](../../../tools/docs/make_animation.py).

## Points to note

- Camera edits need no `commit()`. One commit and one session serve every frame.
- A small render of the `cameraDepth` AOV measures the distance to the object, and so finds the orbit centre.
- In a camera matrix, row 3 is the position and row 2 is the local `+Z` axis. The camera looks along `-Z`.

## See also

- [05_progressive_preview](../05_progressive_preview/)
- [15_nerf_dataset](../15_nerf_dataset/)
- [18_click_to_focus](../18_click_to_focus/)
