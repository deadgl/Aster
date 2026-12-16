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
    # The guest, Metal, kernel headers, build tools, source locks and patches
    # must match. Fail conservatively on any new dependency outside this list.
    changes = command("git", "diff", "--no-renames", "--name-only", "-z", rev, "HEAD").decode()
    allowed = {WORKFLOW, ".github/scripts/reuse_ios.py", ".github/scripts/test_reuse_ios.py",
               "scripts/build-kms.sh"}
    for name in changes.split("\0"):
        if name and name not in allowed and not name.startswith(("site/", "docs/", "oneos/")):
            if name not in {"CREDITS-ASTER.md", "README.md"}:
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
