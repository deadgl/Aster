# SPDX-License-Identifier: GPL-3.0-or-later
"""Reuse the iOS build only for verified inputs from this repository's main branch."""
import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import tarfile
import zipfile

WORKFLOW = ".github/workflows/apk.yml"
OUT = Path("build/ios/ios.tar")

# Only the ios job's archive is reused. The Android binaries, GPU host,
# metal2vulkan and host/guest test programs are built in separate jobs.
# build-gpu.sh bundle uses reims-vgpu, gpu/bundle and the pinned wire ABI.
# Keep the shared protocol headers and all new build inputs out of this list.
NON_IOS_DIRS = ("site/", "docs/", "oneos/", "app/", "tests/", "tools/fwprep/",
                "gpu/host/", "gpu/patches/metal2vulkan/", ".github/prompts/",
                ".github/upstream-disabled/")
NON_IOS_FILES = {
    ".github/scripts/changelog.py", ".github/scripts/test_changelog.py",
    ".github/workflows/test.yml", ".github/workflows/kms-lab.yml",
    ".github/workflows/prerelease.yml", ".github/scripts/prerelease.py", ".github/scripts/test_prerelease.py",
    WORKFLOW, ".github/scripts/reuse_ios.py", ".github/scripts/test_reuse_ios.py",
    ".github/PULL_REQUEST_TEMPLATE.md", ".github/scripts/pr-review.cjs",
    ".github/scripts/pr-review.test.cjs", "scripts/build-kms.sh", "scripts/boot-gpu.sh",
    "scripts/test-guest.sh", "scripts/test-host.sh", "scripts/test_host_wrapper.py",
    "CREDITS-ASTER.md", "README.md", "gpu/README.md",
    # Private ikernel implementation headers. The iOS targets include none of
    # these. Treat unfamiliar headers as potential shared protocol changes.
    "kernel/avc.h", "kernel/cred.h", "kernel/iosurface.h", "kernel/ipc.h",
    "kernel/proc.h", "kernel/signals.h", "kernel/threads.h", "kernel/trap.h",
    "kernel/vm.h", "kernel/wifi.h",
}


def command(*args):
    return subprocess.check_output(args, timeout=45)


def recipe(rev):
    # Include the complete environment and build/pack steps, ignoring only the
    # additional scheduling jobs. Unknown layouts cause a fresh Xcode build.
    text = command("git", "show", f"{rev}:{WORKFLOW}").decode()
    environment = text.split("\nenv:\n", 1)[1].split("\njobs:\n", 1)[0]
    job = text.split("\n  ios:\n", 1)[1].split("\n  graphics:\n", 1)[0]
    return environment, job.split("    runs-on: ", 1)[1]


def same_inputs(rev):
    if not re.fullmatch("[0-9a-f]{40}", rev):
        return False
    command("git", "merge-base", "--is-ancestor", rev, "HEAD")
    # --no-renames also checks the original path of a moved guest input.
    changes = command("git", "diff", "--no-renames", "--name-only", "-z", rev, "HEAD").decode()
    for name in changes.split("\0"):
        if not name or name in NON_IOS_FILES or name.startswith(NON_IOS_DIRS):
            continue
        if not re.fullmatch(r"kernel/[^/]+\.cpp", name):
            return False
    return recipe(rev) == recipe("HEAD")


def unpack(data, digest):
    if digest != "sha256:" + hashlib.sha256(data).hexdigest():
        raise ValueError("iOS artifact digest mismatch")
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        if archive.namelist() != ["ios.tar"] or archive.getinfo("ios.tar").file_size > 256 << 20:
            raise ValueError("unexpected iOS archive")
        content = archive.read("ios.tar")
    with tarfile.open(fileobj=io.BytesIO(content), mode="r:") as tar:
        names = set()
        roots = {"camera", "guest-audio", "guest-audio-mac", "guest-installer",
                 "guest-dns", "guest-location", "gpu"}
        for item in tar:
            parts = Path(item.name).parts
            if not parts or parts[0] not in roots or ".." in parts or not (item.isfile() or item.isdir()):
                raise ValueError("unexpected iOS tar entry")
            if item.isfile() and item.size:
                names.add(parts[0])
        if names != roots:
            raise ValueError("incomplete iOS artifact")
    return content


def restore(repo):
    def api(suffix):
        return command("gh", "api", f"repos/{repo}/actions/{suffix}")

    response = api("workflows/apk.yml/runs?branch=main&event=push&status=success&per_page=10")
    for run in json.loads(response)["workflow_runs"]:
        if (run["path"] != WORKFLOW or run["event"] != "push" or run["conclusion"] != "success"
                or run["head_branch"] != "main" or run["head_repository"]["full_name"] != repo):
            continue
        if not same_inputs(run["head_sha"]):
            continue
        entries = json.loads(api(f"runs/{int(run['id'])}/artifacts"))["artifacts"]
        for art in entries:
            if art["name"] != "ios" or art["expired"] or not art.get("digest"):
                continue
            content = unpack(api(f"artifacts/{int(art['id'])}/zip"), art["digest"])
            OUT.parent.mkdir(parents=True, exist_ok=True)
            OUT.write_bytes(content)
            print(f"Verified iOS artifact from run {run['id']} at {run['head_sha']}")
            return True
    return False


if __name__ == "__main__":
    try:
        reused = restore(os.environ["GITHUB_REPOSITORY"])
    except (KeyError, IndexError, TypeError, OSError, ValueError, subprocess.SubprocessError,
            tarfile.TarError, zipfile.BadZipFile) as error:
        print(f"::notice::iOS artifact unavailable ({type(error).__name__}). Building with Xcode.")
        reused = False
    with open(os.environ["GITHUB_OUTPUT"], "a") as out:
        print("reused=" + str(reused).lower(), file=out)
