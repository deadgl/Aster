# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
import io
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import prerelease as pr

SHA = "a"*40
APK = b"fixture-APK"
DIGEST = hashlib.sha256(APK).hexdigest()
CHECKS = [("aster-checks", "success", 1), ("test", "success", 2)]


def archive(sha=SHA, digest=DIGEST):
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w") as out:
        out.writestr("commit.txt", sha + "\n")
        out.writestr(pr.APK, APK)
        out.writestr(pr.SUMS, f"{digest}  {pr.APK}\n")
        out.writestr("aster-probe", b"not for Releases")
        out.writestr("../unwanted", b"never extract arbitrary paths")
    return io.BytesIO(data.getvalue()), {"digest": "sha256:" + hashlib.sha256(data.getvalue()).hexdigest()}


def metadata(checks=CHECKS):
    return pr.publication(SHA, 42, "0.1-aaaaaaa", "10809", DIGEST, checks)


class Publication(unittest.TestCase):
    def test_only_main_builds(self):
        run = dict(head_sha=SHA, head_branch="main", event="push", head_repository={"full_name": pr.REPO})
        self.assertTrue(pr.trusted(run, SHA))
        self.assertTrue(pr.trusted(dict(run, event="workflow_dispatch"), SHA))
        for key, other in (("head_sha", "b"*40), ("head_branch", "dev"), ("event", "pull_request"),
                           ("head_repository", None), ("head_repository", {"full_name": "other/Aster"})):
            self.assertFalse(pr.trusted(dict(run, **{key: other}), SHA))

    def test_full_test_jobs_required(self):
        path = ".github/workflows/test.yml"
        tests = [{"id": 12, "path": path, "conclusion": "success"}]
        jobs = [{"name": n, "conclusion": "success"} for n in pr.REQUIRED[path] if n != "guest"]
        with patch.object(pr, "api", return_value={"jobs": jobs}):
            self.assertEqual(pr.results(tests)[1][1], "incomplete")
            self.assertEqual(pr.results(tests)[0][1], "not run")
            jobs.append({"name": "guest", "conclusion": "success"})
            self.assertEqual(pr.results(tests)[1][1], "success")
            tests.append(dict(tests[0], id=15, conclusion=None))
            self.assertEqual(pr.results(tests)[1][1], "pending")

    def test_status_never_makes_a_stable_release(self):
        tag, marker, fields = metadata()
        self.assertTrue(fields["prerelease"])
        self.assertEqual(fields["make_latest"], "false")
        self.assertTrue(fields["name"].startswith("Aster Beta "))
        for status in ("pending", "cancelled", "failure", "not run", "incomplete", "skipped"):
            tag2, marker2, early = metadata([CHECKS[0], ("test", status, 2)])
            self.assertEqual((tag2, marker2), (tag, marker))
            self.assertTrue(early["prerelease"] and early["name"].startswith("Aster Alpha "))
        self.assertNotEqual(tag, pr.publication(SHA, 43, "0.1-aaaaaaa", "10809", "b"*64, CHECKS)[0])

    def test_only_checked_files(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(pr, "verify_package", return_value=("10809","0.1-aaaaaaa")) as verify:
            root = Path(tmp)
            for args in (archive("c"*40), archive(digest="d"*64), (archive()[0], {"digest": "invalid"})):
                with self.assertRaises(RuntimeError):
                    pr.stage(*args, SHA, root)
            verify.assert_not_called()
            self.assertEqual(pr.stage(*archive(), SHA, root)[2], DIGEST)
            self.assertEqual(set(p.name for p in root.iterdir()), {pr.APK, pr.SUMS})
            self.assertEqual((root/pr.SUMS).read_text(), f"{DIGEST}  {pr.APK}\n")
            verify.side_effect = RuntimeError("signature mismatch")
            with self.assertRaisesRegex(RuntimeError, "signature mismatch"):
                pr.stage(*archive(), SHA, root)

    def test_resume_and_promote_in_place(self):
        state = {}
        events = []

        def github(path, method="GET", data=None, missing=False):
            if method == "GET":
                if path.startswith("releases/tags/"):
                    return state if state and not state["draft"] else None
                if path.startswith("releases?"):
                    return [state] if state else []
                if path.startswith("git/ref/tags/"):
                    return None
                self.fail(path)
            if path == "releases":
                self.assertTrue(data["prerelease"] and data["draft"])
                state.update(data, id=13, assets=[], html_url="https://example.invalid/release")
                events.append("draft")
            elif method == "PATCH":
                self.assertTrue(data["prerelease"])
                self.assertEqual(len(state["assets"]), 2)
                state.update(data)
                events.append("publish")
            else:
                self.assertTrue(state["draft"])
                if data.name == pr.SUMS and "interrupted" not in events:
                    events.append("interrupted")
                    raise OSError("simulated interruption")
                asset = dict(name=data.name, size=data.stat().st_size, state="uploaded",
                             digest="sha256:" + hashlib.sha256(data.read_bytes()).hexdigest())
                state["assets"].append(asset)
                events.append(data.name)
                return asset
            return state

        with tempfile.TemporaryDirectory() as tmp, patch.object(pr, "api", side_effect=github), \
                patch.dict(os.environ, GITHUB_STEP_SUMMARY=tmp+"/summary"):
            root = Path(tmp)
            (root/pr.APK).write_bytes(APK)
            (root/pr.SUMS).write_text("test")
            alpha = metadata([CHECKS[0], ("test", "pending", 2)])
            alpha[2]["body"] = "## Changelog\n\n- Initial note" + pr.changelog.DETAILS + alpha[2]["body"]
            with self.assertRaises(OSError):
                pr.publish(root, SHA, *alpha)
            self.assertTrue(state["draft"])
            pr.publish(root, SHA, *alpha)
            pr.publish(root, SHA, *alpha)
            state["body"] = state["body"].replace("Initial note", "Edited note")
            beta = metadata()
            beta[2]["body"] = "## Changelog\n\n- Rebuilt note" + pr.changelog.DETAILS + beta[2]["body"]
            pr.publish(root, SHA, *beta)
            self.assertTrue(state["name"].startswith("Aster Beta "))
            self.assertIn("Edited note", state["body"])
            self.assertNotIn("Rebuilt note", state["body"])
            self.assertEqual(state["body"].count("## Changelog"), 1)
            self.assertEqual(events, ["draft", pr.APK, "interrupted", pr.SUMS, "publish", "publish"])
            state["prerelease"] = False
            with self.assertRaises(RuntimeError):
                pr.publish(root, SHA, *alpha)


if __name__ == "__main__":
    unittest.main()
