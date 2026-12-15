# Security policy

Only the latest release gets security fixes.

## Reporting a vulnerability

Do not open a public issue. On the **Security** tab of the repository, choose **Report a vulnerability**. Include:

- the affected part (such as a loader, a device or the Python package) and the release or commit;
- a file or steps that reproduce the problem, and what happens;
- your platform and device (`cpu`, `vulkan` or `metal`).

You should get an answer within two weeks. When a fix is available, the advisory is published with credit to you, unless you prefer otherwise.

## Scene files are untrusted input

Scene, material and image files can come from anyone.

- A file that crashes PrismRT, makes it hang or makes it read outside its memory is a bug. Please report it.
- A scene can name any path, so it can read any image or layer that your account can read. Render unknown scenes with an account that has no access to sensitive files.
- A USD scene's render products name their output files. `PrismRT --scene` without `--output` writes each product where its name points, which can be outside `--output-dir` and can replace an existing image. Pass `--output` for scenes you do not trust.
- Materials are compiled to native code or GPU shaders. The MDL language has no access to files or the system, but the compilers (the NVIDIA MDL SDK, DXC and the GPU driver) can have vulnerabilities.
- Report a problem in a [third-party library](THIRD_PARTY_NOTICES.md) to its project. Tell us too if PrismRT exposes it.
