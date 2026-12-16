# SPDX-License-Identifier: GPL-3.0-or-later
"""Publish verified Aster builds and update their test status without replacing assets."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
from urllib.error import HTTPError
from urllib.request import Request, urlopen
import zipfile
import changelog

REPO = "deadgl/Aster"
PROJECT = f"https://github.com/{REPO}"
APK = "Aster-arm64.apk"
SUMS = "SHA256SUMS"
BUILD = ".github/workflows/apk.yml"
REQUIRED = {
    ".github/workflows/aster-checks.yml": {"firmware-tools"},
    ".github/workflows/test.yml": {"checks", "scripts", "fwprep", "local", "guest"},
}


def require(condition, error):
    if not condition:
        raise RuntimeError(error)


def api(path, method="GET", data=None, missing=False):
    host = "uploads.github.com" if isinstance(data, Path) else "api.github.com"
    headers = {"Authorization": "Bearer " + os.environ["GH_TOKEN"],
               "Accept": "application/vnd.github+json", "User-Agent": "aster-publisher"}
    if isinstance(data, Path):
        headers["Content-Type"] = "application/octet-stream"
        data = data.read_bytes()
    elif data is not None:
        headers["Content-Type"] = "application/json"
        data = json.dumps(data).encode()
    req = Request(f"https://{host}/repos/{REPO}/{path}", data=data, headers=headers, method=method)
    try:
        with urlopen(req, timeout=180) as response:
            return json.load(response)
    except HTTPError as err:
        if missing and err.code == 404:
            return None
        raise RuntimeError(f"{method} {path} returned HTTP {err.code} {err.read(400)!r}") from err


def trusted(run, sha):
    return (run["head_sha"] == sha and run["head_branch"] == "main"
            and (run.get("head_repository") or {}).get("full_name") == REPO
            and run["event"] in ("push", "workflow_dispatch"))


def results(runs):
    checks = []
    for path, required in REQUIRED.items():
        latest = max((r for r in runs if r["path"] == path), key=lambda r: r["id"], default=None)
        status = "not run"
        if latest:
            status = latest["conclusion"] or "pending"
            if status == "success":
                jobs = api(f"actions/runs/{latest['id']}/jobs?per_page=100")["jobs"]
                passed = {j["name"] for j in jobs if j["conclusion"] == "success"}
                if not required <= passed:
                    status = "incomplete"
        checks.append((Path(path).stem, status, latest["id"] if latest else None))
    return checks


def verify_package(apk):
    # The signer, required payloads, APK integrity and Android package are
    # checked independently of the original build. No keystore in this job.
    clean = {k: v for k, v in os.environ.items() if k not in ("GITHUB_TOKEN", "GH_TOKEN")}
    subprocess.run(["python3", "scripts/verify-aster.py", apk], env=clean, check=True)
    installed = Path(os.environ["ANDROID_HOME"]) / "build-tools"
    sdk = max((p for p in installed.iterdir() if re.fullmatch(r"\d+(\.\d+)+", p.name)),
              key=lambda p: tuple(map(int, p.name.split("."))))
    info = subprocess.check_output([sdk/"aapt2", "dump", "badging", apk], text=True, env=clean)
    match = re.search(r"^package: name='io\.github\.deadgl\.aster' versionCode='([1-9]\d*)' versionName='([\w.\-]+)'", info, re.M)
    require(match, "Missing Android version metadata")
    return match.groups()


def stage(archive, artifact, sha, directory):
    require("sha256:" + hashlib.file_digest(archive, "sha256").hexdigest() == artifact["digest"],
            "Artifact digest mismatch")
    apk = directory / APK
    with zipfile.ZipFile(archive) as z:
        names = z.namelist()
        require(len(set(names)) == len(names) and {APK, "commit.txt", SUMS} <= set(names),
                "Missing or duplicate artifact entries")
        require(z.getinfo("commit.txt").file_size <= 128 and z.getinfo(SUMS).file_size <= 4096
                and 0 < z.getinfo(APK).file_size <= 512 << 20, "Invalid artifact sizes")
        require(z.read("commit.txt").decode().strip() == sha, "Commit mismatch")
        # Never extract any paths, scripts, or standalone privileged helpers.
        apk.write_bytes(z.read(APK))
        checksum = hashlib.sha256(apk.read_bytes()).hexdigest()
        sums = f"{checksum}  {APK}"
        require(sums in z.read(SUMS).decode().splitlines(), "APK digest mismatch")
    (directory / SUMS).write_text(sums + "\n")
    code, version = verify_package(apk)
    return code, version, checksum


def publication(sha, build_id, version, code, digest, checks):
    passed = len(checks) == len(REQUIRED) and all(s == "success" for _, s, _ in checks)
    channel = "Beta" if passed else "Alpha"
    tag = f"build-{code}-{digest[:12]}"
    marker = f"<!-- aster-build {sha} {digest} -->"
    note = ("The automated host, guest and firmware checks passed." if passed else
            "Early test build. Full validation has not passed. Check the results below before installing.")
    lines = [f"**{channel} · Android ARM64 · version code {code}**", "", note, "",
             f"Download **{APK}** and verify it with **{SUMS}**.",
             "App Mode runs without Android root. Direct KMS remains locked. Device compatibility is unverified.",
             "Apple firmware is obtained separately.", "",
             f"[Source]({PROJECT}/tree/{sha}) · [Build]({PROJECT}/actions/runs/{build_id}) · "
             f"[Installation]({PROJECT}/blob/{sha}/docs/Instalacao-PT-BR.md)", ""]
    for name, status, run_id in checks:
        label = f"[{name}]({PROJECT}/actions/runs/{run_id})" if run_id else name
        lines.append(f"- {label} — {status}")
    lines += ["", f"APK SHA-256 `{digest}`", "", marker]
    return tag, marker, {"name": f"Aster {channel} {version}", "body": "\n".join(lines),
                         "prerelease": True, "make_latest": "false"}


def publish(directory, sha, tag, marker, fields):
    # Drafts let a retry resume a partial upload without exposing an empty release.
    release = api("releases/tags/" + tag, missing=True)
    if not release:
        release = next((r for r in api("releases?per_page=100")
                        if r["tag_name"] == tag), None)
    ref = api("git/ref/tags/" + tag, missing=True)
    require(not ref or ref["object"]["sha"] == sha, "Tag already points to another commit")
    if not release:
        release = api("releases", "POST",
                      dict(fields, tag_name=tag, target_commitish=sha, draft=True))
    require(release["prerelease"] and release["target_commitish"] == sha
            and marker in (release["body"] or ""), "Refusing to change an unrelated release")
    # Keep the original change list on promotion, including any editorial corrections.
    old = release["body"].replace("\r\n", "\n")
    if old.startswith("## Changelog\n") and changelog.DETAILS in old and changelog.DETAILS in fields["body"]:
        fields = dict(fields, body=old.split(changelog.DETAILS, 1)[0] + changelog.DETAILS
                      + fields["body"].split(changelog.DETAILS, 1)[1])
    path = f"releases/{release['id']}"
    existing = {a["name"]: a for a in release["assets"]}
    for name in (APK, SUMS):
        file = directory / name
        asset = existing.get(name)
        if not asset:
            require(release["draft"], "Published release has missing assets")
            asset = api(f"{path}/assets?name={name}", "POST", file)
        require(asset["state"] == "uploaded" and asset["size"] == file.stat().st_size
                and asset["digest"] == "sha256:" + hashlib.sha256(file.read_bytes()).hexdigest(),
                f"Remote asset verification failed for {name}")
    if (release["draft"] or release["name"] != fields["name"]
            or release["body"].replace("\r\n", "\n") != fields["body"]):
        release = api(path, "PATCH", dict(fields, draft=False))
    require(release["prerelease"] and not release["draft"], "Pre-release did not publish")
    print(release["name"], release["html_url"], flush=True)
    with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as summary:
        summary.write(f"[{release['name']}]({release['html_url']})\n\n")


def main():
    sha = os.environ["TARGET_SHA"]
    require(os.environ["GITHUB_REPOSITORY"] == REPO and re.fullmatch("[a-f0-9]{40}", sha),
            "Expected a full SHA from this repository")
    subprocess.run(["git", "merge-base", "--is-ancestor", sha, "HEAD"], check=True)
    runs = api(f"actions/runs?head_sha={sha}&branch=main&per_page=100")["workflow_runs"]
    runs = [r for r in runs if trusted(r, sha)]
    builds = [r for r in runs if r["path"] == BUILD and r["conclusion"] == "success"]
    if not builds:
        print("No successful signed build yet for", sha)
        return
    checks = results(runs)
    history, _ = changelog.catalog(api)
    for run in builds:
        artifacts = api(f"actions/runs/{run['id']}/artifacts?name=Aster-arm64")["artifacts"]
        for artifact in artifacts:
            if artifact["name"] != "Aster-arm64" or artifact["expired"]:
                continue
            require(artifact["workflow_run"]["head_sha"] == sha
                    and artifact["workflow_run"]["id"] == run["id"], "Artifact origin mismatch")
            with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryFile() as archive:
                subprocess.run(["gh", "api", f"repos/{REPO}/actions/artifacts/{artifact['id']}/zip"],
                               stdout=archive, check=True, timeout=180)
                archive.seek(0)
                code, version, digest = stage(archive, artifact, sha, Path(tmp))
                tag, marker, fields = publication(sha, run["id"], version, code, digest, checks)
                fields["body"] = changelog.prepend(fields["body"], "aster", sha, history)
                publish(Path(tmp), sha, tag, marker, fields)


if __name__ == "__main__":
    main()
