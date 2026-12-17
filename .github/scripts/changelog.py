# SPDX-License-Identifier: GPL-3.0-or-later
"""Build GitHub release notes for the two APKs and fill missing historical notes."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
REPO = "deadgl/Aster"
URL = f"https://github.com/{REPO}"
CURATED = json.loads((ROOT / "docs/release-notes.json").read_text(encoding="utf-8"))
HEADING = re.compile(r"^#{1,6}\s+(?:changelog|change log|what['’]s new)\b", re.I | re.M)
DETAILS = "\n\n## Build details\n\n"
# Scoped corrections to published builds. The same source revision can produce two APKs.
ADVISORIES = {
    ("aster", "e5cec406ecf6115c10697074790e4f8cad7f5cd2"):
        "**Known issue on Android 16** — When updating from build 10814, choose **Install**. "
        "Its root installer passes an extra argument that Android 16 rejects. "
        "The standard Android installer works with the same verified download."
}
LAB_PATHS = ("oneos/lab", "oneos/tests/lab*.c", "oneos/tests/TrialPolicyTest.java",
             "oneos/src/device_route.h", "oneos/src/recovery.h", "oneos/src/supervisor.h",
             ".github/workflows/kms-lab.yml")


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True, errors="replace", timeout=45)


def product(release):
    if (release["tag_name"].startswith("kms-lab-")
            or (release.get("name") or "").startswith("Aster KMS Lab ")
            or any(a["name"] == "Aster-KMS-Lab-arm64.apk" for a in release.get("assets", []))):
        return "lab"
    return "aster"


def catalog(api):
    """Resolve actual release tags, including annotated tags. Ignore unpublished drafts."""
    refs = {}
    for row in git("for-each-ref", "--format=%(refname:strip=2) %(objectname) %(*objectname)",
                   "refs/tags").splitlines():
        tag, *objects = row.split()
        refs[tag] = objects[-1]
    history = {"aster": set(), "lab": set()}
    records = []
    page = 1
    while True:
        batch = api(f"releases?per_page=100&page={page}")
        for release in batch:
            if release["draft"]:
                continue
            sha = refs.get(release["tag_name"], release.get("target_commitish", ""))
            if not re.fullmatch("[a-f0-9]{40}", sha):
                continue
            kind = product(release)
            history[kind].add(sha)
            records.append((release, kind, sha))
        if len(batch) < 100:
            return history, records
        page += 1


def clean(text):
    # Commit messages are untrusted input. Keep the generated lines plain and single-line.
    text = " ".join(text.split()).replace("@", "＠")
    text = text[:220].replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
    return re.sub(r"([\\\[\]*_~\x60#|])", r"\\\1", text)


def changes(kind, base, sha):
    # A commit may describe each APK separately. Otherwise use its subject.
    key = "Lab-Change" if kind == "lab" else "Aster-Change"
    paths = LAB_PATHS if kind == "lab" else (
        ".", ":(exclude)oneos/lab", ":(exclude)oneos/tests/lab*.c",
        ":(exclude)oneos/tests/TrialPolicyTest.java", ":(exclude).github/workflows/kms-lab.yml")
    revision = [f"{base}..{sha}"] if base else ["-1", sha]
    raw = git("log", "--first-parent", "--no-show-signature", "-z", "--format=%H%x00%s%x00%b",
              *revision, "--", *paths)
    parts = raw.split("\0")
    bullets = []
    seen = set()
    for commit, subject, body in zip(parts[::3], parts[1::3], parts[2::3]):
        summaries = re.findall(rf"^{key}:[ \t]*(.+)$", body, re.I | re.M)
        for summary in summaries or [subject]:
            line = clean(summary)
            if not line or line in seen:
                continue
            seen.add(line)
            bullets.append(f"{line} ([{commit[:7]}]({URL}/commit/{commit}))")
            if len(bullets) == 10:
                return bullets
    return bullets or ["This build contains no changes to the app’s tracked files."]


def advisory(body, kind, sha):
    message = ADVISORIES.get((kind, sha))
    heading = "## Changelog"
    if not message or message in body or not body.startswith(heading):
        return body
    newline = "\r\n" if body.startswith(heading + "\r\n") else "\n"
    return heading + newline * 2 + "- " + message + body[len(heading):]


def prepend(body, kind, sha, history):
    if HEADING.search(body):
        return advisory(body, kind, sha)
    if not re.fullmatch(r"[a-f0-9]{40}", sha):
        raise ValueError("Expected a full source SHA")
    # Publication order is unreliable when a historical build is uploaded later.
    ancestors = git("rev-list", "--first-parent", sha).splitlines()[1:]
    base = next((c for c in ancestors if c in history[kind]), None)
    entries = CURATED[kind].get(sha) or changes(kind, base, sha)
    label = "KMS Lab" if kind == "lab" else "Aster"
    if base:
        link = (f"[Compare {label} changes · {base[:7]} → {sha[:7]}]"
                f"({URL}/compare/{base}...{sha})")
    else:
        link = f"[{label} source · {sha[:7]}]({URL}/tree/{sha})"
    section = "## Changelog\n\n" + "\n".join("- " + e for e in entries) + "\n\n" + link
    return advisory(section + (DETAILS + body if body else ""), kind, sha)


def backfill(api, only_id=None):
    history, records = catalog(api)
    if only_id and not any(r["id"] == only_id for r, _, _ in records):
        raise RuntimeError("Published release or its source tag is unavailable")
    for release, kind, sha in records:
        if only_id and release["id"] != only_id:
            continue
        body = release["body"] or ""
        if HEADING.search(body) and advisory(body, kind, sha) == body:
            continue
        path = f"releases/{release['id']}"
        current = api(path)
        if current["draft"] or current["tag_name"] != release["tag_name"]:
            continue
        original = current["body"] or ""
        updated = prepend(original, kind, sha, history)
        if updated == original:
            continue
        result = api(path, "PATCH", {"body": updated})
        if (result["body"].replace("\r\n", "\n") != updated.replace("\r\n", "\n")
                or result["prerelease"] != current["prerelease"] or result["tag_name"] != current["tag_name"]):
            raise RuntimeError(f"Unexpected result for {path}")
        print(f"Updated {path} at {sha[:7]}")


if __name__ == "__main__":
    from prerelease import api
    if os.environ.get("GITHUB_REPOSITORY") != REPO:
        raise SystemExit("Unexpected repository")
    if sys.argv[1:] == ["backfill"]:
        backfill(api, int(os.environ.get("RELEASE_ID") or 0))
    elif sys.argv[1:] == ["lab"]:
        history, _ = catalog(api)
        path = Path("notes")
        path.write_text(prepend(path.read_text(), "lab", os.environ["GITHUB_SHA"], history))
    else:
        raise SystemExit("Usage: changelog.py backfill|lab")
