"""Turn rendered frames into a looping animated WebP (for READMEs) and an MP4 (for the website).

A documentation tool, not part of the renderer or its examples: the examples write PNG frames,
and this script assembles them. It needs Pillow (``pip install pillow``) and, for the MP4, an
``ffmpeg`` with libx264: the one on PATH, the one given with ``--ffmpeg``, or the one that the
``imageio-ffmpeg`` package carries. These are development dependencies only; nobody needs them
to run an example.

Examples, from the repository root::

    # Turntable frames in order, 24 frames per second.
    python tools/docs/make_animation.py frames/turntable_*.png --fps 24 \\
        --webp examples/python/03_turntable/turntable.webp --webp-width 720 --mp4 turntable.mp4

    # Progressive previews named preview_0007_16spp.png: an "N spp" label, then a pause on the
    # last frame.
    python tools/docs/make_animation.py frames/preview_*.png --fps 4 --spp-label --hold 2 \\
        --webp progressive.webp --mp4 progressive.mp4

    # Two sequences side by side, with captions.
    python tools/docs/make_animation.py sharp/frame_*.png --beside blur/frame_*.png \\
        --captions "shutter closed" "shutter open" --fps 24 --webp bounce.webp

Frames are taken in the order given (sorted, when a pattern is expanded by this script).
The WebP is lossy (``--quality``, default 85, method 6) and loops forever; the MP4 is H.264,
yuv420p, ``--crf`` 19, with ``+faststart`` so that it starts playing before it has downloaded.
Widths are scaled with the height following (rounded to even numbers for the MP4).
"""

import argparse
import glob
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    sys.exit("make_animation.py needs Pillow: pip install pillow")


def expand(patterns):
    files = []
    for pattern in patterns:
        matches = sorted(glob.glob(pattern))
        files += matches if matches else [pattern]
    missing = [f for f in files if not pathlib.Path(f).is_file()]
    if missing:
        sys.exit(f"no such frame: {missing[0]}")
    return files


def font(size):
    try:
        return ImageFont.load_default(size=size)
    except TypeError:                       # Pillow older than 10.1: a fixed bitmap font
        return ImageFont.load_default()


def label(image, text, corner="bottom-left"):
    """Draw text on a dark, slightly transparent box in a corner of the image."""
    size = max(12, image.height // 22)
    pad = size // 3
    face = font(size)
    draw = ImageDraw.Draw(image, "RGBA")
    left, top, right, bottom = draw.textbbox((0, 0), text, font=face)
    w, h = right - left + 2 * pad, bottom - top + 2 * pad
    x = pad if corner.endswith("left") else image.width - w - pad
    y = image.height - h - pad if corner.startswith("bottom") else pad
    draw.rectangle((x, y, x + w, y + h), fill=(0, 0, 0, 150))
    draw.text((x + pad - left, y + pad - top), text, font=face, fill=(255, 255, 255, 255))


def frames(args):
    files = expand(args.frames)
    beside = expand(args.beside) if args.beside else None
    if beside and len(beside) != len(files):
        sys.exit(f"--beside has {len(beside)} frames, the main sequence {len(files)}")
    for i, name in enumerate(files):
        image = Image.open(name).convert("RGB")
        if args.spp_label:
            match = re.search(r"(\d+)\s*spp", pathlib.Path(name).stem)
            if match:
                label(image, f"{int(match.group(1))} spp")
        if beside:
            other = Image.open(beside[i]).convert("RGB")
            if other.size != image.size:
                other = other.resize(image.size, Image.LANCZOS)
            if args.captions:
                label(image, args.captions[0], "top-left")
                label(other, args.captions[1], "top-left")
            pair = Image.new("RGB", (image.width * 2 + args.gap, image.height), (255, 255, 255))
            pair.paste(image, (0, 0))
            pair.paste(other, (image.width + args.gap, 0))
            image = pair
        elif args.captions:
            label(image, args.captions[0], "top-left")
        yield image


def scaled(image, width, even=False):
    if width and width != image.width:
        height = round(image.height * width / image.width)
        image = image.resize((width, height), Image.LANCZOS)
    if even and (image.width % 2 or image.height % 2):
        image = image.crop((0, 0, image.width - image.width % 2, image.height - image.height % 2))
    return image


def find_ffmpeg(given):
    if given:
        return given
    found = shutil.which("ffmpeg")
    if found:
        return found
    try:
        import imageio_ffmpeg
        return imageio_ffmpeg.get_ffmpeg_exe()
    except ImportError:
        return None


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("frames", nargs="+", help="frame files or glob patterns, in order")
    parser.add_argument("--fps", type=float, default=24.0, help="frames per second")
    parser.add_argument("--hold", type=float, default=0.0, help="seconds to stay on the last frame")
    parser.add_argument("--spp-label", action="store_true",
                        help="label each frame with the sample count in its name (preview_0003_16spp.png)")
    parser.add_argument("--beside", nargs="+", help="a second sequence to place on the right")
    parser.add_argument("--captions", nargs="+", help="a caption for each sequence")
    parser.add_argument("--gap", type=int, default=4, help="pixels between side-by-side frames")
    parser.add_argument("--webp", help="animated WebP to write")
    parser.add_argument("--webp-width", type=int, default=720)
    parser.add_argument("--quality", type=int, default=85, help="WebP quality, 0-100")
    parser.add_argument("--mp4", help="MP4 to write")
    parser.add_argument("--mp4-width", type=int, default=1280)
    parser.add_argument("--crf", type=int, default=19, help="H.264 quality: lower is better and larger")
    parser.add_argument("--ffmpeg", help="ffmpeg executable")
    args = parser.parse_args()
    if not args.webp and not args.mp4:
        parser.error("give --webp, --mp4 or both")
    if args.captions and len(args.captions) != (2 if args.beside else 1):
        parser.error("give one caption per sequence")

    sequence = list(frames(args))
    frame_ms = round(1000 / args.fps)
    hold_frames = round(args.hold * args.fps)

    if args.webp:
        images = [scaled(f, args.webp_width) for f in sequence]
        durations = [frame_ms] * len(images)
        durations[-1] += round(args.hold * 1000)
        images[0].save(args.webp, save_all=True, append_images=images[1:], duration=durations, loop=0,
                       lossless=False, quality=args.quality, method=6)
        size = pathlib.Path(args.webp).stat().st_size
        print(f"{args.webp}: {len(images)} frames, {images[0].width}x{images[0].height}, {size / 1e6:.2f} MB")

    if args.mp4:
        ffmpeg = find_ffmpeg(args.ffmpeg)
        if not ffmpeg:
            sys.exit("no ffmpeg: install one, pass --ffmpeg, or pip install imageio-ffmpeg")
        with tempfile.TemporaryDirectory() as tmp:
            images = [scaled(f, args.mp4_width, even=True) for f in sequence]
            images += [images[-1]] * hold_frames
            for i, image in enumerate(images):
                image.save(pathlib.Path(tmp) / f"{i:05d}.png")
            subprocess.run([ffmpeg, "-loglevel", "error", "-y", "-framerate", f"{args.fps:g}",
                            "-i", str(pathlib.Path(tmp) / "%05d.png"), "-c:v", "libx264", "-preset", "slow",
                            "-crf", str(args.crf), "-pix_fmt", "yuv420p", "-movflags", "+faststart", args.mp4],
                           check=True)
        size = pathlib.Path(args.mp4).stat().st_size
        print(f"{args.mp4}: {len(images)} frames, {images[0].width}x{images[0].height}, {size / 1e6:.2f} MB")


if __name__ == "__main__":
    main()
