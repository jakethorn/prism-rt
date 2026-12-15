# Simulation with motion blur

Simulates balls that bounce in a box and renders them with motion blur.

![Coloured balls bounce above a grey plate: sharp on the left with the shutter closed, blurred along their paths on the right with the shutter open](simulation_motion_blur.webp)

## Run

Set up Python as the [examples README](../README.md#set-up) describes. From the repository root:

```
python examples/python/20_simulation_motion_blur/simulation_motion_blur.py --frames 8
```

| Option | Default | Meaning |
| --- | --- | --- |
| `--frames` | 12 | Number of frames |
| `--balls` | 14 | Number of balls |
| `--width`, `--height` | 480, 320 | Image size |
| `--spp` | 96 | Samples per pixel |
| `--shutter` | 0.5 | Part of the frame with the shutter open. 0: no blur |
| `--out` | `bounce` | Output folder |
| `--device` | `cpu` | `cpu`, `vulkan`, `metal` or `auto` |

It writes `bounce/frame_0000.png` and so on. To make a video: `ffmpeg -framerate 24 -i bounce/frame_%04d.png bounce.mp4`.

The animation above has 72 frames at 960×640 and 256 samples per pixel, rendered on Metal with `--shutter 0` (left) and the default `--shutter 0.5` (right), made into a WebP with [tools/docs/make_animation.py](../../../tools/docs/make_animation.py) `--beside`.

## Points to note

- A list of `(time, matrix)` pairs makes a moving transform: `scene.set_transform(name, [(0.0, m0), (0.25, m1), ...])`.
- `shutter=prism.Shutter(open=0.0, close=0.5)` sets when light is collected, in frames. The default shutter is closed, which gives no blur.
- Four steps per frame follow the curved path of a bounce.
- Each frame needs one `set_transform` per ball and one fast commit.
- `session.device.motion_blur` says if the device supports motion blur.

## See also

- [02_scene_from_numpy](../02_scene_from_numpy/)
- [03_turntable](../03_turntable/)
- [04_parameter_sweep](../04_parameter_sweep/)
