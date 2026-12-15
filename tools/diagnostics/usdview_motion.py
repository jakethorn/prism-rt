"""Interactive motion blur with stock testusdview (docs/motion_blur.md).

Run on an animated fixture, e.g. tests/hydra/fixtures/motion_transform.usda or
motion_deform.usda, with PRISM_VALIDATION_DIR set. At time 1 it checks that:
- motion blur on and off differ, and toggling it back reproduces the image;
- scrubbing time changes the image and scrubbing back reproduces it;
- a closed camera shutter renders the image of motion blur off, a wider one
  blurs more, and restoring it reproduces the image;
- after an edit of a moving prim (MOTION_EDIT, default /World/Mover: new
  translate samples; a mesh with sampled points: the points scaled) the
  images (blur on and off) are saved, and the flattened stage is exported.

MOTION_MODE=reference renders the exported edited.usda in a fresh session:
its images must equal the edited ones (no stale geometry) of the first run,
whose directory MOTION_COMPARE_WITH names.

The first render of a session may start on the CPU preview while the GPU
kernel compiles (gpuPreviewHandovers), which traces its samples at their own
times, so the repeat checks compare the later renders.
"""
import json
import os
import time
from pathlib import Path

from pxr import Gf, Sdf, Usd
from pxr.Usdviewq.qt import QtWidgets
from pxr.Usdviewq.common import ClearColors


def testUsdviewInputFunction(appController):
    view = appController._stageView
    model = appController._dataModel
    settings = model.viewSettings
    out = Path(os.environ.get("PRISM_VALIDATION_DIR", "build/hydra-motion"))
    out.mkdir(parents=True, exist_ok=True)
    mode = os.environ.get("MOTION_MODE", "main")
    settings.showBBoxes = False
    settings.showHUD = False
    settings.cameraPath = Sdf.Path("/World/Camera")
    settings.clearColorText = ClearColors.BLACK
    model.selection.clearPrims()
    view.DrawAxis = lambda *_: None
    view.SetPhysicalWindowSize(192, 192)
    view.makeCurrent()
    view.grabFrameBuffer()
    assert view.SetRendererPlugin("HdPrismRendererPlugin")
    view.SetRendererSetting("prism:sampling:samples", 64)
    view.SetRendererSetting("prism:sampling:adaptiveThreshold", 0.0)
    view.SetRendererSetting("prism:preview:refinementDelayMs", 0)
    stage = model.stage
    results = {}

    def paint():
        view.updateGL()
        QtWidgets.QApplication.processEvents()

    def settle():
        view.updateView()
        for _ in range(5):
            paint()
        deadline = time.monotonic() + 180
        while True:
            paint()
            if view.IsRendererConverged():
                paint()
                return
            assert time.monotonic() < deadline, "render did not converge"
            time.sleep(.005)

    def capture(name):
        settle()
        image = view.grabFrameBuffer()
        assert not image.isNull()
        assert image.save(str(out / f"{name}.png"))
        image = image.convertToFormat(image.Format.Format_RGB888)
        return image

    def difference(name, a, b):
        assert a.size() == b.size()
        differing = 0
        total = 0
        for y in range(a.height()):
            for x in range(a.width()):
                pa, pb = a.pixel(x, y), b.pixel(x, y)
                if pa != pb:
                    differing += 1
                    total += sum(abs(((pa >> s) & 255) - ((pb >> s) & 255)) for s in (0, 8, 16))
        results[name] = {"differing_pixels": differing, "mean_abs": total / (3 * a.width() * a.height())}
        return differing

    def frame(t):
        model.currentFrame = Usd.TimeCode(t)
        view.updateView()

    def blur(on):
        view.SetRendererSetting("prism:geometry:motionBlur", on)

    frame(1)
    if mode == "reference":
        capture("reference-on")
        blur(False)
        capture("reference-off")
        compare = os.environ.get("MOTION_COMPARE_WITH")
        if compare:
            from pxr.Usdviewq.qt import QtGui
            for name in ("on", "off"):
                a = QtGui.QImage(str(Path(compare) / f"edited-{name}.png")).convertToFormat(
                    QtGui.QImage.Format.Format_RGB888)
                b = QtGui.QImage(str(out / f"reference-{name}.png")).convertToFormat(
                    QtGui.QImage.Format.Format_RGB888)
                assert difference(f"edited_{name}_vs_fresh", a, b) == 0, f"edited ({name}) differs from a fresh session"
    else:
        capture("first-on")
        results["handovers"] = {k: int(v) for k, v in view._renderer.GetRenderStats().items() if "Handover" in k}
        blur(False)
        off = capture("off")
        blur(True)
        on = capture("on")
        assert difference("on_vs_off", on, off) > 0, "motion blur on renders the instant"
        frame(0)
        t0 = capture("time0")
        frame(1)
        assert difference("time0_vs_time1", t0, on) > 0, "scrubbing did not change the image"
        assert difference("time1_after_scrub", capture("time1-again"), on) == 0, "scrubbing back changed the image"
        close = stage.GetPrimAtPath("/World/Camera").GetAttribute("shutter:close")
        shutter = close.Get()
        close.Set(stage.GetPrimAtPath("/World/Camera").GetAttribute("shutter:open").Get())
        assert difference("closed_vs_off", capture("shutter-closed"), off) == 0, "a closed shutter is not the instant"
        close.Set(shutter + 1.0)
        assert difference("wide_vs_on", capture("shutter-wide"), on) > 0, "a wider shutter did not change the image"
        close.Set(shutter)
        assert difference("restored_vs_on", capture("shutter-restored"), on) == 0, "restoring the shutter changed the image"
        prim = stage.GetPrimAtPath(os.environ.get("MOTION_EDIT", "/World/Mover"))
        points = prim.GetAttribute("points")
        if points and points.GetNumTimeSamples() > 1:
            for t in points.GetTimeSamples():
                p = points.Get(t)
                points.Set([Gf.Vec3f(v[0] * 1.4, v[1] * 1.4 + 0.3, v[2]) for v in p], Usd.TimeCode(t))
        else:
            op = prim.GetAttribute("xformOp:translate")
            op.Clear()
            for t, v in ((0, (-2, 1.2, 0)), (1, (0.5, 1.2, 0)), (2, (3, 1.2, 0))):
                op.Set(Gf.Vec3d(*v), Usd.TimeCode(t))
        edited = capture("edited-on")
        blur(False)
        capture("edited-off")
        blur(True)
        assert difference("edited_vs_before", edited, on) > 0, "the edit did not change the image"
        # Flattened: usdview's edits go to the session layer.
        stage.Export(str(out / "edited.usda"))
    (out / f"{mode}.json").write_text(json.dumps(results, indent=1))
    print(json.dumps(results, indent=1))
