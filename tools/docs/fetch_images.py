"""Fetch the website's images into docs/images/.

The full-size images that the site shows (the gallery, the guides, the examples
and their animations) live in a separate repository, so that the code repository
stays small. docs/images.lock pins one commit of it:

    url = https://github.com/joaovbs96/prism-rt-images.git
    commit = <40-character SHA>

This script makes docs/images/ a shallow checkout of exactly that commit. It needs
only Python and git. Run it from anywhere:

    python tools/docs/fetch_images.py           # fetch, or check what is there
    python tools/docs/fetch_images.py --check   # check only; never touches the network

It does nothing when docs/images/ is already a clean checkout of the pinned
commit, so it is cheap to run before every build (the site hooks run it). After a
change to the pin it fetches the new commit. It stops with an error, and changes
nothing, when docs/images/ holds files that are not a checkout of the images
repository or has local changes. PRISM_IMAGES_URL overrides the URL, for
example with a local clone; the commit must still match the pin.
"""

import argparse
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
LOCK = ROOT / "docs" / "images.lock"
DEST = ROOT / "docs" / "images"


class FetchError(RuntimeError):
    pass


def read_lock(path=LOCK):
    """The url and commit of the lock file."""
    values = {}
    try:
        text = path.read_text(encoding="utf-8")
    except OSError as e:
        raise FetchError("cannot read %s: %s" % (path, e))
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        key, sep, value = line.partition("=")
        if not sep:
            raise FetchError("%s: not a 'key = value' line: %r" % (path, line))
        values[key.strip()] = value.strip()
    url, commit = values.get("url"), values.get("commit", "").lower()
    if not url:
        raise FetchError("%s has no url" % path)
    if not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise FetchError("%s: commit must be a full 40-character SHA, not %r" % (path, commit))
    return url, commit


def git(*args, cwd=DEST, check=True):
    try:
        result = subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True)
    except OSError as e:
        raise FetchError("cannot run git: %s" % e)
    if check and result.returncode != 0:
        raise FetchError("git %s failed:\n%s" % (" ".join(args), (result.stderr or result.stdout).strip()))
    return result


def state(dest=DEST):
    """'missing', 'empty', 'foreign' or the commit that dest/ has checked out."""
    if not dest.exists():
        return "missing"
    if not any(dest.iterdir()):
        return "empty"
    if not (dest / ".git").exists():
        return "foreign"
    # The checkout's own top level: a folder inside another repository answers
    # with that repository's top level instead.
    top = git("rev-parse", "--show-toplevel", cwd=dest, check=False)
    if top.returncode != 0 or pathlib.Path(top.stdout.strip()).resolve() != dest.resolve():
        return "foreign"
    head = git("rev-parse", "HEAD", cwd=dest, check=False)
    return head.stdout.strip().lower() if head.returncode == 0 else "foreign"


def verify(commit, dest=DEST):
    """Raise unless dest/ is a clean checkout of commit."""
    have = state(dest)
    if have != commit:
        raise FetchError("%s is at %s, not at the pinned commit %s" % (dest, have, commit))
    dirty = git("status", "--porcelain", "--untracked-files=all", cwd=dest).stdout.strip()
    if dirty:
        raise FetchError("%s has local changes:\n%s\nDelete the folder and run this script again."
                         % (dest, dirty))


def fetch(url, commit, dest=DEST):
    """Make dest/ a clean shallow checkout of commit; return True if it fetched."""
    have = state(dest)
    if have == commit:
        verify(commit, dest)
        return False
    if have == "foreign":
        raise FetchError("%s holds files that are not a checkout of the images repository. "
                         "Move them away and run this script again." % dest)
    if have in ("missing", "empty"):
        dest.mkdir(parents=True, exist_ok=True)
        git("init", "--quiet", cwd=dest)
    else:
        # Another commit of the images repository: only move a clean checkout.
        dirty = git("status", "--porcelain", "--untracked-files=all", cwd=dest).stdout.strip()
        if dirty:
            raise FetchError("%s has local changes, so it is not moved to the pinned commit:\n%s"
                             % (dest, dirty))
    print("Fetching the site images %s from %s" % (commit[:12], url))
    git("fetch", "--quiet", "--depth", "1", "--no-tags", url, commit, cwd=dest)
    fetched = git("rev-parse", "FETCH_HEAD", cwd=dest).stdout.strip().lower()
    if fetched != commit:
        raise FetchError("fetched %s, not the pinned commit %s" % (fetched, commit))
    git("-c", "advice.detachedHead=false", "checkout", "--quiet", "--force", "--detach", commit, cwd=dest)
    verify(commit, dest)
    return True


def ensure(check_only=False):
    """Fetch (or with check_only, only verify) the pinned images; raise FetchError on failure."""
    url, commit = read_lock()
    url = os.environ.get("PRISM_IMAGES_URL") or url
    if check_only:
        verify(commit)
        return False
    return fetch(url, commit)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--check", action="store_true",
                        help="only check that docs/images/ is a clean checkout of the pinned commit")
    args = parser.parse_args()
    try:
        fetched = ensure(check_only=args.check)
    except FetchError as e:
        sys.exit("fetch_images.py: error: %s" % e)
    _, commit = read_lock()
    print("docs/images is at %s%s" % (commit[:12], " (fetched)" if fetched else ""))


if __name__ == "__main__":
    main()
