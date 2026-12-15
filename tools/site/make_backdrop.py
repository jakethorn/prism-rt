"""Write a USD stage that places an asset on a studio backdrop (a cyclorama).

The new stage is a small root layer. It references (or sublayers) the asset
unchanged and adds:

* a cyclorama: a floor that curves up into a back wall with a round fillet,
  sized from the asset's world bounding box, with the floor at the bottom of the
  box so the asset stands on it;
* a material for it: a UsdPreviewSurface colour, or a material of a .mtlx file;
* optionally a camera that frames the bounding box, a dome light with an HDR
  image and a key light.

The stage takes the up axis and metres per unit of the asset, so the asset is
not scaled or rotated. Lengths given on the command line are in scene units;
most sizes are fractions of the bounding box instead and need no units.

Example:

    python make_backdrop.py model.usda -o model_backdrop.usda \\
        --dome studio.exr --key-light --color 0.6,0.6,0.62
    PrismRT --scene model_backdrop.usda --camera /World/Camera --output out.png

Requires OpenUSD's Python modules (pxr).
"""

import argparse
import math
import os
import sys

from pxr import Gf, Sdf, Usd, UsdGeom, UsdLux, UsdRender, UsdShade, Vt


def parse_vec3(text):
    parts = [float(v) for v in text.replace(" ", "").split(",")]
    if len(parts) == 1:
        parts = parts * 3
    if len(parts) != 3:
        raise argparse.ArgumentTypeError(f"expected R,G,B or one value: {text!r}")
    return Gf.Vec3f(*parts)


def build_parser():
    p = argparse.ArgumentParser(
        description=__doc__.split("\n\n")[0],
        epilog=__doc__.split("\n", 1)[1],
        formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("asset", help="USD file of the asset (any format USD opens). It is not changed")
    p.add_argument("-o", "--output", required=True, help="USD file to write (.usda, .usd or .usdc)")

    g = p.add_argument_group("composition")
    g.add_argument("--compose", choices=("reference", "sublayer"), default="reference",
                   help="reference the asset's default prim under ROOT/Asset (default), or sublayer the "
                        "whole file, which keeps its own cameras, lights and render settings")
    g.add_argument("--asset-prim", default=None,
                   help="prim of the asset file to reference; default its default prim")
    g.add_argument("--root", default="World", help="name of the root prim of the new stage (default World)")
    g.add_argument("--absolute-paths", action="store_true",
                   help="write absolute asset paths; by default they are relative to the output file")

    g = p.add_argument_group("bounding box")
    g.add_argument("--time", default=None,
                   help="time code for the bounding box: a number, 'default', or 'range' (the union over the "
                        "stage's start to end time code, for animated assets). Default: 'range' if the stage "
                        "has a time range, else 'default'")
    g.add_argument("--range-samples", type=int, default=0,
                   help="time codes sampled for --time range; 0 (default) measures every whole time code, "
                        "up to 2000 of them")
    g.add_argument("--bbox-prim", action="append", default=[],
                   help="measure only this prim of the composed stage (repeatable); default the whole asset")
    g.add_argument("--include-lights", action="store_true",
                   help="measure the asset's lights too; by default only geometry (gprims and point instancers) counts")
    g.add_argument("--purposes", default="default,render",
                   help="purposes included in the bounding box (default default,render)")

    g = p.add_argument_group("backdrop (fractions of the bounding box size S, the largest of its sides)")
    g.add_argument("--azimuth", type=float, default=0.0,
                   help="turn the backdrop, the camera, the key light and the dome about the up axis, in degrees. 0 puts the wall "
                        "behind the asset as seen from the front: -Z for a Y-up stage, +Y for a Z-up stage")
    g.add_argument("--gap", type=float, default=0.0,
                   help="extra distance between the bottom of the box and the floor, in scene units; "
                        "negative sinks the asset into the floor")
    g.add_argument("--side-margin", type=float, default=1.5, help="floor and wall beyond each side (default 1.5)")
    g.add_argument("--front-margin", type=float, default=2.0, help="floor in front of the asset (default 2)")
    g.add_argument("--back-margin", type=float, default=0.75,
                   help="distance from the back of the box to the wall (default 0.75)")
    g.add_argument("--wall-height", type=float, default=2.0,
                   help="wall height above the floor, beyond the box height (default 2)")
    g.add_argument("--fillet", type=float, default=None,
                   help="radius of the curve between floor and wall; default 0.5 S, limited by the space "
                        "behind the asset and the wall height")
    g.add_argument("--segments", type=int, default=24, help="segments of the fillet (default 24)")
    g.add_argument("--fit-camera", action=argparse.BooleanOptionalAction, default=True,
                   help="grow the backdrop until it fills the camera's view (default on, with --camera)")

    g = p.add_argument_group("backdrop material")
    g.add_argument("--color", type=parse_vec3, default=Gf.Vec3f(0.5),
                   help="diffuse colour, linear Rec.709, R,G,B or one value (default 0.5)")
    g.add_argument("--roughness", type=float, default=0.6,
                   help="UsdPreviewSurface roughness (default 0.6)")
    g.add_argument("--mtlx", default=None,
                   help="use a material of a MaterialX file instead: FILE or FILE:MATERIAL_NAME")

    g = p.add_argument_group("camera")
    g.add_argument("--camera", action=argparse.BooleanOptionalAction, default=True,
                   help="add ROOT/Camera, framed from the bounding box (default on)")
    g.add_argument("--aspect", type=float, default=1.6, help="image width / height (default 1.6, 1600x1000)")
    g.add_argument("--focal-length", type=float, default=50.0,
                   help="in mm, on a 36 mm wide back (default 50). Written in tenths of a scene unit, as USD "
                        "specifies, using the stage's metres per unit, so depth of field has a real-world size")
    g.add_argument("--camera-azimuth", type=float, default=25.0,
                   help="camera angle from the front, about the up axis, in degrees (default 25)")
    g.add_argument("--elevation", type=float, default=12.0, help="camera angle above the horizon (default 12)")
    g.add_argument("--fill", type=float, default=0.8,
                   help="part of the image width or height that the box fills (default 0.8)")
    g.add_argument("--target-height", type=float, default=0.5,
                   help="aim point as a fraction of the box height (default 0.5)")
    g.add_argument("--f-stop", type=float, default=0.0,
                   help="aperture for depth of field, focused on the aim point; 0 is a pinhole (default)")

    g = p.add_argument_group("lights")
    g.add_argument("--dome", default=None, help="lat-long HDR image for a dome light")
    g.add_argument("--dome-intensity", type=float, default=1.0)
    g.add_argument("--dome-exposure", type=float, default=0.0)
    g.add_argument("--dome-rotate", type=float, default=0.0, help="dome turn about the up axis, in degrees")
    g.add_argument("--dome-visible", action=argparse.BooleanOptionalAction, default=True,
                   help="show the dome to the camera (default on). Off writes a RenderSettings prim with "
                        "prism:domeLightCameraVisibility = false and makes it the stage's render settings; "
                        "PrismRT's --dome-camera-visibility false does the same")
    g.add_argument("--key-light", action="store_true", help="add a soft rect key light above the front")
    g.add_argument("--key-intensity", type=float, default=6.0,
                   help="irradiance of the key light at the aim point; a white dome of intensity 1 gives "
                        "about 3.14 (default 6)")
    g.add_argument("--key-azimuth", type=float, default=-40.0,
                   help="key light angle from the front, degrees (default -40, the other side from the camera)")
    g.add_argument("--key-elevation", type=float, default=45.0, help="key light angle above the horizon (default 45)")
    g.add_argument("--key-size", type=float, default=0.75, help="side of the key light, as a fraction of S")
    g.add_argument("--key-color", type=parse_vec3, default=Gf.Vec3f(1.0), help="key light colour (default 1)")
    return p


_created = []      # an output file this run created, removed again on an error


def fail(message):
    print(f"make_backdrop: error: {message}", file=sys.stderr)
    for path in _created:
        try:
            os.remove(path)
        except OSError:
            pass
    sys.exit(2)


def warn(message):
    print(f"make_backdrop: warning: {message}", file=sys.stderr)


def asset_path_for(path, output, absolute):
    path = os.path.abspath(path)
    if not absolute:
        try:
            path = os.path.relpath(path, os.path.dirname(os.path.abspath(output)))
        except ValueError:      # another drive on Windows
            warn(f"{path} is on another drive than the output: written as an absolute path")
    path = path.replace("\\", "/")
    if not os.path.isabs(path) and not path.startswith("."):
        path = "./" + path
    return path


def frame_vectors(up_axis, azimuth_deg):
    """Return (up, front, right): unit vectors of the backdrop frame in world space.

    front points from the wall towards the viewer; (right, up, front) is right-handed."""
    if up_axis == UsdGeom.Tokens.z:
        up, front = Gf.Vec3d(0, 0, 1), Gf.Vec3d(0, -1, 0)
    else:
        up, front = Gf.Vec3d(0, 1, 0), Gf.Vec3d(0, 0, 1)
    rot = Gf.Rotation(up, azimuth_deg)
    front = rot.TransformDir(front).GetNormalized()
    right = Gf.Cross(up, front).GetNormalized()
    return up, front, right


def world_bbox(stage, args):
    purposes = [t.strip() for t in args.purposes.split(",") if t.strip()]
    if args.time is None:
        mode = "range" if stage.HasAuthoredTimeCodeRange() else "default"
    else:
        mode = args.time
    if mode == "range":
        start, end = stage.GetStartTimeCode(), stage.GetEndTimeCode()
        n = args.range_samples if args.range_samples > 0 else min(2000, int(math.floor(end - start)) + 1)
        n = max(1, n)
        times = [Usd.TimeCode(start + (end - start) * i / max(1, n - 1)) for i in range(n)] if end > start \
            else [Usd.TimeCode(start)]
        if end > start and args.range_samples <= 0 and end - start + 1 > 2000:
            warn(f"{end - start:g} time codes: measured {n} evenly spaced ones")
    elif mode == "default":
        times = [Usd.TimeCode.Default()]
    else:
        times = [Usd.TimeCode(float(mode))]

    prims = [stage.GetPrimAtPath(p) for p in args.bbox_prim] if args.bbox_prim else [stage.GetPseudoRoot()]
    for path, prim in zip(args.bbox_prim, prims):
        if not prim:
            fail(f"--bbox-prim {path} does not exist")
    box = Gf.Range3d()
    for t in times:
        # Extents hints would include lights, whose extents are their (often large) shapes.
        cache = UsdGeom.BBoxCache(t, purposes, useExtentsHint=args.include_lights)
        for prim in prims:
            if args.include_lights:
                ranges = [cache.ComputeWorldBound(prim).ComputeAlignedRange()]
            else:
                ranges = []
                it = iter(Usd.PrimRange(prim))
                for p in it:
                    if p.HasAPI(UsdLux.LightAPI) or p.IsA(UsdLux.BoundableLightBase):
                        it.PruneChildren()
                        continue
                    if p.IsA(UsdGeom.PointInstancer):
                        it.PruneChildren()   # the instances, not the prototypes where they are authored
                    elif not p.IsA(UsdGeom.Gprim):
                        continue
                    ranges.append(cache.ComputeWorldBound(p).ComputeAlignedRange())
            for r in ranges:
                if not r.IsEmpty():
                    box.UnionWith(r)
    if box.IsEmpty():
        fail("the asset has an empty bounding box (no boundable geometry for these purposes and times)")
    return box, mode, times


def corners(box):
    lo, hi = box.GetMin(), box.GetMax()
    return [Gf.Vec3d(x, y, z) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])]


class Frame:
    """Backdrop coordinates: u along right, v along up, w along front, origin at the box's footprint centre on
    the floor."""

    def __init__(self, origin, right, up, front):
        self.o, self.r, self.u, self.f = origin, right, up, front

    def to_local(self, p):
        d = p - self.o
        return Gf.Dot(d, self.r), Gf.Dot(d, self.u), Gf.Dot(d, self.f)

    def to_world(self, u, v, w):
        return self.o + self.r * u + self.u * v + self.f * w


def look_at_matrix(eye, target, up):
    """Camera transform (row vectors, as USD) whose -Z looks from eye at target."""
    fwd = (target - eye).GetNormalized()
    right = Gf.Cross(fwd, up)
    if right.GetLength() < 1e-9:
        right = Gf.Cross(fwd, Gf.Vec3d(1, 0, 0))
    right = right.GetNormalized()
    cam_up = Gf.Cross(right, fwd).GetNormalized()
    z = -fwd
    return Gf.Matrix4d(right[0], right[1], right[2], 0,
                       cam_up[0], cam_up[1], cam_up[2], 0,
                       z[0], z[1], z[2], 0,
                       eye[0], eye[1], eye[2], 1)


def place_camera(frame, local_corners, size, args, aperture_w, aperture_h, target):
    """Return (eye, distance): a camera at the given angles that fits every box corner in the view."""
    az, el = math.radians(args.camera_azimuth), math.radians(args.elevation)
    # Direction from the target to the camera, in backdrop coordinates.
    to_cam = (math.sin(az) * math.cos(el), math.sin(el), math.cos(az) * math.cos(el))
    to_cam_w = (frame.r * to_cam[0] + frame.u * to_cam[1] + frame.f * to_cam[2]).GetNormalized()
    fwd = -to_cam_w
    right = Gf.Cross(fwd, frame.u).GetNormalized()
    cam_up = Gf.Cross(right, fwd).GetNormalized()
    tan_h = 0.5 * aperture_w / args.focal_length * args.fill
    tan_v = 0.5 * aperture_h / args.focal_length * args.fill
    dist = 0.0
    for c in local_corners:
        p = frame.to_world(*c) - target
        px, py, pz = Gf.Dot(p, right), Gf.Dot(p, cam_up), Gf.Dot(p, fwd)
        dist = max(dist, abs(px) / tan_h - pz, abs(py) / tan_v - pz)
    dist = max(dist, 0.1 * size)
    return target + to_cam_w * dist, dist, fwd, right, cam_up


def fillet_profile(floor_front, wall_w, radius, height, segments):
    """(w, v, normal_w, normal_v) points of the cyclorama profile, from the front of the floor to the top of
    the wall. The wall stands at w = wall_w; v = 0 is the floor."""
    pts = [(floor_front, 0.0, 0.0, 1.0)]
    cw, cv = wall_w + radius, radius       # centre of the fillet arc
    if radius <= 0:
        # A sharp corner: the corner point twice, with the floor's and with the wall's normal.
        return pts + [(wall_w, 0.0, 0.0, 1.0), (wall_w, 0.0, 1.0, 0.0), (wall_w, height, 1.0, 0.0)]
    for i in range(segments + 1):
        a = 0.5 * math.pi * i / segments   # 0 at the floor, pi/2 at the wall
        nw, nv = math.sin(a), math.cos(a)  # normal points to the centre: towards the front and up
        pts.append((cw - radius * math.sin(a), cv - radius * math.cos(a), nw, nv))
    pts.append((wall_w, height, 1.0, 0.0))
    return pts


def write_backdrop_mesh(stage, path, frame, u_min, u_max, profile):
    mesh = UsdGeom.Mesh.Define(stage, path)
    points, normals, uvs = [], [], []
    # Arc length along the profile for the v texture coordinate.
    lengths = [0.0]
    for a, b in zip(profile, profile[1:]):
        lengths.append(lengths[-1] + math.hypot(b[0] - a[0], b[1] - a[1]))
    width = u_max - u_min
    for (w, v, nw, nv), s in zip(profile, lengths):
        for u in (u_min, u_max):
            points.append(Gf.Vec3f(frame.to_world(u, v, w)))
            normals.append(Gf.Vec3f((frame.f * nw + frame.u * nv).GetNormalized()))
            scale = max(width, lengths[-1])
            uvs.append(Gf.Vec2f((u - u_min) / scale, s / scale))
    counts, indices = [], []
    for i in range(len(profile) - 1):
        a, b = 2 * i, 2 * i + 1
        c, d = 2 * (i + 1) + 1, 2 * (i + 1)
        counts.append(4)
        # Counter-clockwise seen from the front and above, so the normal faces the asset.
        indices.extend([a, b, c, d])
    mesh.CreatePointsAttr(Vt.Vec3fArray(points))
    mesh.CreateFaceVertexCountsAttr(Vt.IntArray(counts))
    mesh.CreateFaceVertexIndicesAttr(Vt.IntArray(indices))
    mesh.CreateNormalsAttr(Vt.Vec3fArray(normals))
    mesh.SetNormalsInterpolation(UsdGeom.Tokens.vertex)
    mesh.CreateSubdivisionSchemeAttr(UsdGeom.Tokens.none)
    mesh.CreateOrientationAttr(UsdGeom.Tokens.rightHanded)
    mesh.CreateDoubleSidedAttr(True)
    st = UsdGeom.PrimvarsAPI(mesh).CreatePrimvar("st", Sdf.ValueTypeNames.TexCoord2fArray,
                                                  UsdGeom.Tokens.vertex)
    st.Set(Vt.Vec2fArray(uvs))
    lo = Gf.Vec3f(*[min(p[i] for p in points) for i in range(3)])
    hi = Gf.Vec3f(*[max(p[i] for p in points) for i in range(3)])
    mesh.CreateExtentAttr(Vt.Vec3fArray([lo, hi]))
    return mesh


def write_material(stage, root, args):
    looks = UsdGeom.Scope.Define(stage, root.AppendChild("Looks"))
    if args.mtlx:
        # FILE:NAME; a Windows drive letter also has a colon, so a path that exists is taken whole.
        file, name = args.mtlx, ""
        if not os.path.exists(file) and ":" in file:
            file, _, name = file.rpartition(":")
        if not os.path.exists(file):
            fail(f"--mtlx file not found: {file}")
        ref_path = asset_path_for(file, args.output, args.absolute_paths)
        scope = stage.DefinePrim(looks.GetPath().AppendChild("BackdropMtlx"))
        scope.GetReferences().AddReference(ref_path, "/MaterialX/Materials")
        mats = [c for c in scope.GetChildren() if c.IsA(UsdShade.Material)]
        if not mats:
            fail(f"--mtlx: {file} has no materials (is USD's MaterialX file format plug-in loaded?)")
        if name:
            mats = [m for m in mats if m.GetName() == name]
            if not mats:
                fail(f"--mtlx: no material {name!r} in {file}")
        elif len(mats) > 1:
            warn(f"--mtlx: {file} has {len(mats)} materials; using {mats[0].GetName()} (FILE:NAME selects one)")
        return UsdShade.Material(mats[0])
    mat = UsdShade.Material.Define(stage, looks.GetPath().AppendChild("BackdropMaterial"))
    shader = UsdShade.Shader.Define(stage, mat.GetPath().AppendChild("PreviewSurface"))
    shader.CreateIdAttr("UsdPreviewSurface")
    shader.CreateInput("diffuseColor", Sdf.ValueTypeNames.Color3f).Set(args.color)
    shader.CreateInput("roughness", Sdf.ValueTypeNames.Float).Set(args.roughness)
    shader.CreateInput("metallic", Sdf.ValueTypeNames.Float).Set(0.0)
    mat.CreateSurfaceOutput().ConnectToSource(shader.ConnectableAPI(), "surface")
    return mat


def main(argv=None):
    args = build_parser().parse_args(argv)
    if not os.path.exists(args.asset):
        fail(f"asset not found: {args.asset}")
    try:
        asset_stage = Usd.Stage.Open(args.asset)
    except Exception as e:  # pxr raises Tf.ErrorException for files USD cannot read
        fail(f"cannot open {args.asset}: {str(e).strip().splitlines()[-1]}")
    if not asset_stage:
        fail(f"cannot open {args.asset}")
    up_axis = UsdGeom.GetStageUpAxis(asset_stage)
    mpu = UsdGeom.GetStageMetersPerUnit(asset_stage)

    root = Sdf.Path("/" + args.root)
    asset_ref = asset_path_for(args.asset, args.output, args.absolute_paths)
    # Never overwrite the asset or a layer it uses.
    out_real = os.path.normcase(os.path.realpath(args.output))
    for used in asset_stage.GetUsedLayers():
        real = used.realPath
        if real and os.path.normcase(os.path.realpath(real)) == out_real:
            fail(f"the output {args.output} is a layer of the asset; choose another file")
    # A layer at the output path, so that relative asset paths resolve while the box is measured.
    existed = os.path.exists(args.output)
    layer = Sdf.Layer.FindOrOpen(args.output) if existed else Sdf.Layer.CreateNew(args.output)
    if layer and not existed:
        _created.append(args.output)
    if not layer:
        fail(f"cannot write {args.output}")
    layer.Clear()
    stage = Usd.Stage.Open(layer)
    UsdGeom.SetStageUpAxis(stage, up_axis)
    UsdGeom.SetStageMetersPerUnit(stage, mpu)
    if asset_stage.HasAuthoredTimeCodeRange():
        stage.SetStartTimeCode(asset_stage.GetStartTimeCode())
        stage.SetEndTimeCode(asset_stage.GetEndTimeCode())
    stage.SetTimeCodesPerSecond(asset_stage.GetTimeCodesPerSecond())
    stage.SetFramesPerSecond(asset_stage.GetFramesPerSecond())

    if args.compose == "sublayer":
        layer.subLayerPaths.append(asset_ref)
        if stage.GetPrimAtPath(root):
            fail(f"the asset already has {root}; choose another --root")
        world = UsdGeom.Xform.Define(stage, root)
    else:
        src = args.asset_prim
        if src is None:
            if not asset_stage.HasDefaultPrim():
                fail("the asset has no default prim: give --asset-prim or use --compose sublayer")
            src = asset_stage.GetDefaultPrim().GetPath().pathString
        elif not asset_stage.GetPrimAtPath(src):
            fail(f"--asset-prim {src} does not exist in the asset")
        world = UsdGeom.Xform.Define(stage, root)
        holder = stage.DefinePrim(root.AppendChild("Asset"))
        holder.GetReferences().AddReference(asset_ref, Sdf.Path(src) if args.asset_prim else Sdf.Path())
    stage.SetDefaultPrim(world.GetPrim())

    box, time_mode, times = world_bbox(stage, args)
    up, front, right = frame_vectors(up_axis, args.azimuth)
    lo, hi = box.GetMin(), box.GetMax()
    center = (lo + hi) * 0.5
    # Box corners in backdrop coordinates around the footprint centre at the bottom of the box.
    floor_v = min(Gf.Dot(c, up) for c in corners(box))
    origin = center - up * (Gf.Dot(center, up) - floor_v)
    frame = Frame(origin, right, up, front)
    local = [frame.to_local(c) for c in corners(box)]
    u0, u1 = min(c[0] for c in local), max(c[0] for c in local)
    v1 = max(c[1] for c in local)
    w0, w1 = min(c[2] for c in local), max(c[2] for c in local)
    size = max(u1 - u0, v1, w1 - w0)
    frame.o = frame.o - up * args.gap          # the floor; the asset's lowest point is at v = gap
    local = [(u, v + args.gap, w) for (u, v, w) in local]
    box_height = v1 + args.gap

    side = args.side_margin * size
    u_min, u_max = u0 - side, u1 + side
    wall_w = w0 - args.back_margin * size
    floor_front = w1 + args.front_margin * size
    height = box_height + args.wall_height * size

    target = frame.to_world(0.5 * (u0 + u1), box_height * args.target_height, 0.5 * (w0 + w1))
    camera_info = None
    aperture_w = 36.0
    aperture_h = aperture_w / args.aspect
    if args.camera:
        eye, dist, fwd, cam_right, cam_up = place_camera(frame, local, size, args, aperture_w, aperture_h, target)
        camera_info = (eye, dist)
        if args.fit_camera:
            # Cast the rays of the image border and grow the backdrop to cover where they land.
            if frame.to_local(eye)[1] <= 0:
                warn("the camera is below the floor; the backdrop is not fitted to it (raise --elevation)")
            limit = 20.0 * size
            missed = 0
            th = 0.5 * aperture_w / args.focal_length
            tv = 0.5 * aperture_h / args.focal_length
            for sx in (-1.0, -0.5, 0.0, 0.5, 1.0):
                for sy in (-1.0, -0.5, 0.0, 0.5, 1.0):
                    if abs(sx) < 1 and abs(sy) < 1:
                        continue
                    d = (fwd + cam_right * (sx * th) + cam_up * (sy * tv)).GetNormalized()
                    eu, ev, ew = frame.to_local(eye)
                    du, dv, dw = Gf.Dot(d, frame.r), Gf.Dot(d, frame.u), Gf.Dot(d, frame.f)
                    hit = None
                    if dv < -1e-6:                         # reaches the floor
                        t = -ev / dv
                        hu, hw = eu + du * t, ew + dw * t
                        if hw >= wall_w:
                            hit = (hu, 0.0, hw)
                    if hit is None and dw < -1e-6:         # reaches the wall plane
                        t = (wall_w - ew) / dw
                        hit = (eu + du * t, ev + dv * t, wall_w)
                    if hit is None:
                        missed += 1
                        continue
                    hu, hv, hw = hit
                    hu = max(-limit, min(limit, hu))
                    hv, hw = min(limit, hv), min(limit, hw)
                    pad = 0.1 * size
                    u_min, u_max = min(u_min, hu - pad), max(u_max, hu + pad)
                    height = max(height, hv + pad)
                    floor_front = max(floor_front, hw + pad)
            floor_front = max(floor_front, min(limit, frame.to_local(eye)[2] + 0.1 * size))
            if missed:
                warn(f"{missed} rays of the image border miss the backdrop; its edges may show "
                     "(reduce --camera-azimuth or turn the backdrop with --azimuth)")
    radius = args.fillet if args.fillet is not None else 0.5 * size
    # The curve must start behind the asset, or the floor would rise under it.
    radius = max(0.0, min(radius, w0 - wall_w, 0.95 * height))
    profile = fillet_profile(floor_front, wall_w, radius, height, max(1, args.segments))

    backdrop = write_backdrop_mesh(stage, root.AppendChild("Backdrop"), frame, u_min, u_max, profile)
    mat = write_material(stage, root, args)
    UsdShade.MaterialBindingAPI.Apply(backdrop.GetPrim()).Bind(mat)

    if args.camera:
        eye, dist = camera_info
        cam = UsdGeom.Camera.Define(stage, root.AppendChild("Camera"))
        # Millimetres to tenths of a scene unit: 0.01 / metersPerUnit (1 for centimetre stages).
        lens = 0.01 / mpu
        cam.CreateFocalLengthAttr(args.focal_length * lens)
        cam.CreateHorizontalApertureAttr(aperture_w * lens)
        cam.CreateVerticalApertureAttr(aperture_h * lens)
        far = 4.0 * (dist + (u_max - u_min) + height + (floor_front - wall_w))
        cam.CreateClippingRangeAttr(Gf.Vec2f(max(1e-4, 0.01 * dist), far))
        if args.f_stop > 0:
            cam.CreateFStopAttr(args.f_stop)
            cam.CreateFocusDistanceAttr((target - eye).GetLength())
        UsdGeom.Xformable(cam).AddTransformOp().Set(look_at_matrix(eye, target, up))

    lights = UsdGeom.Scope.Define(stage, root.AppendChild("Lights")) if (args.dome or args.key_light) else None
    if args.dome:
        dome = UsdLux.DomeLight.Define(stage, lights.GetPath().AppendChild("Dome"))
        dome.CreateTextureFileAttr(asset_path_for(args.dome, args.output, args.absolute_paths))
        dome.CreateTextureFormatAttr(UsdLux.Tokens.latlong)
        dome.CreateIntensityAttr(args.dome_intensity)
        dome.CreateExposureAttr(args.dome_exposure)
        xf = UsdGeom.Xformable(dome)
        # Lat-long domes have their pole on +Y; turn it onto +Z in a Z-up stage.
        if up_axis == UsdGeom.Tokens.z:
            xf.AddRotateXOp(opSuffix="poleToZ").Set(90.0)
        if args.dome_rotate + args.azimuth:
            xf.AddRotateYOp().Set(args.dome_rotate + args.azimuth)
    if args.key_light:
        az, el = math.radians(args.key_azimuth), math.radians(args.key_elevation)
        d = (frame.r * (math.sin(az) * math.cos(el)) + frame.u * math.sin(el)
             + frame.f * (math.cos(az) * math.cos(el))).GetNormalized()
        dist = 2.0 * size
        pos = target + d * dist
        key = UsdLux.RectLight.Define(stage, lights.GetPath().AppendChild("Key"))
        side_len = args.key_size * size
        key.CreateWidthAttr(side_len)
        key.CreateHeightAttr(side_len)
        key.CreateNormalizeAttr(True)
        # A normalized rect light has radiance I / area, so a small one facing a point at distance d gives it
        # an irradiance of about I / d^2.
        key.CreateIntensityAttr(args.key_intensity * dist * dist)
        key.CreateColorAttr(args.key_color)
        UsdGeom.Xformable(key).AddTransformOp().Set(look_at_matrix(pos, target, up))

    if args.dome and not args.dome_visible:
        settings = UsdRender.Settings.Define(stage, root.AppendChild("RenderSettings"))
        settings.GetPrim().CreateAttribute("prism:domeLightCameraVisibility", Sdf.ValueTypeNames.Bool).Set(False)
        if args.camera:
            settings.CreateCameraRel().SetTargets([root.AppendChild("Camera")])
        stage.SetMetadata("renderSettingsPrimPath", settings.GetPath().pathString)
    layer.documentation = "Generated by make_backdrop.py: the asset on a cyclorama, with a camera and lights."
    layer.Save()

    _created.clear()
    print(f"wrote {args.output}")
    print(f"  up axis {up_axis}, metres per unit {mpu:g}, bounding box time: {time_mode}"
          + (f" ({len(times)} samples)" if time_mode == "range" else ""))
    print(f"  box min {tuple(round(x, 4) for x in lo)} max {tuple(round(x, 4) for x in hi)}, size {size:.4g}")
    print(f"  backdrop {u_max - u_min:.4g} wide, {floor_front - wall_w:.4g} deep, {height:.4g} high, "
          f"fillet {radius:.4g}")
    if args.camera:
        print(f"  camera {root}/Camera, {camera_info[1]:.4g} from the aim point, aspect {args.aspect:g}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
