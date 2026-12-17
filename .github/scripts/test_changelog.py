# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline tests using real git history and a disposable release API."""
from copy import deepcopy
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import changelog as cl


class Notes(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        replace = patch.object(cl, "ROOT", root)
        replace.start()
        self.addCleanup(replace.stop)
        cl.git("init", "-q")
        cl.git("config", "user.name", "Fixture")
        cl.git("config", "user.email", "test@example.invalid")
        cl.git("config", "commit.gpgsign", "false")
        self.first = self.commit("app/start", "First build")
        self.lab = self.commit("oneos/lab/test", "Lab only")
        self.next = self.commit("app/other", "Fix display [test] @example <img>")
        cl.git("tag", "beta", self.first)
        cl.git("tag", "-a", "kms-lab-demo", "-m", "test", self.lab)
        self.items = [
            dict(id=1, tag_name="beta", target_commitish="main", body="Old instructions\r\n",
                 prerelease=True, draft=False),
            dict(id=2, tag_name="kms-lab-demo", target_commitish="main", body="Lab text",
                 prerelease=True, draft=False),
            dict(id=3, tag_name="v1", target_commitish=self.next, body="Manual details",
                 prerelease=False, draft=False),
            dict(id=4, tag_name="unpublished", target_commitish=self.next, body="Draft",
                 prerelease=True, draft=True),
        ]
        self.writes = []

    def commit(self, path, title, body=""):
        file = cl.ROOT / path
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(title)
        cl.git("add", "--", path)
        cl.git("commit", "-q", "-m", title, "-m", body)
        return cl.git("rev-parse", "HEAD").strip()

    def api(self, path, method="GET", data=None):
        if path.startswith("releases?"):
            return deepcopy(self.items[::-1])
        record = next(r for r in self.items if path == f"releases/{r['id']}")
        if method == "PATCH":
            self.assertEqual(set(data), {"body"})
            original = record["body"]
            if original.startswith("## Changelog"):
                self.assertTrue(data["body"].endswith(original[len("## Changelog"):]))
            else:
                self.assertTrue(data["body"].endswith(original))
            self.writes.append(record["id"])
            record.update(data)
        else:
            self.assertEqual(method, "GET")
        return deepcopy(record)

    def test_history_and_retries(self):
        cl.backfill(self.api)
        cl.backfill(self.api)
        self.assertEqual(sorted(self.writes), [1, 2, 3])
        first, lab, app, draft = self.items
        self.assertIn(f"/tree/{self.first}", first["body"])
        self.assertIn(f"/tree/{self.lab}", lab["body"])
        self.assertIn(f"/compare/{self.first}...{self.next}", app["body"])
        self.assertNotIn("Lab only", app["body"])
        self.assertIn("Fix display", app["body"])
        self.assertNotIn("@example", app["body"])
        self.assertNotIn("<img>", app["body"])
        self.assertEqual(draft["body"], "Draft")

    def test_authored_section_and_one_release(self):
        self.items[0]["body"] = "## Changelog\n\nManual entry"
        cl.backfill(self.api, 3)
        self.assertEqual(self.writes, [3])
        cl.backfill(self.api)
        self.assertEqual(self.writes, [3, 2])
        self.assertEqual(self.items[0]["body"], "## Changelog\n\nManual entry")

    def test_trailers_and_product_selection(self):
        next_lab = self.commit("oneos/lab/test", "Internal title",
                               "Aster-Change: Main app\nLab-Change: Improved recovery\nLab-Change: Clearer report")
        history, _ = cl.catalog(self.api)
        body = cl.prepend("Details", "lab", next_lab, history)
        self.assertIn("Improved recovery", body)
        self.assertIn("Clearer report", body)
        self.assertNotIn("Internal title", body)
        self.assertNotIn("Main app", body)
        self.assertIn(f"/compare/{self.lab}...{next_lab}", body)
        self.assertEqual(cl.prepend(body, "lab", next_lab, history), body)

    def test_advisory_preserves_notes_and_is_limited_to_one_product_and_revision(self):
        self.items[0]["body"] = "## Changelog\r\n\r\n- User edit\r\n\r\n## Build details\r\n\r\nOriginal"
        with patch.dict(cl.ADVISORIES, {("aster", self.first): "Use Install"}):
            cl.backfill(self.api, 1)
            cl.backfill(self.api, 1)
            self.assertEqual(self.writes, [1])
            self.assertEqual(self.items[0]["body"].count("Use Install"), 1)
            self.assertIn("- User edit\r\n\r\n## Build details\r\n\r\nOriginal", self.items[0]["body"])
            for kind, sha in (("lab", self.first), ("aster", self.next)):
                self.assertEqual(cl.advisory("## Changelog\n", kind, sha), "## Changelog\n")

    def test_rebuild_uses_nearest_distinct_ancestor(self):
        history, _ = cl.catalog(self.api)
        body = cl.prepend("Details", "aster", self.next, history)
        self.assertIn(f"/compare/{self.first}...{self.next}", body)
        self.assertNotIn(f"/compare/{self.next}...{self.next}", body)
        with self.assertRaises(ValueError):
            cl.prepend("", "aster", "--all", history)

    def test_pagination(self):
        batch = [self.items[3]] * 100
        history, records = cl.catalog(lambda path: batch if path.endswith("page=1") else self.items)
        self.assertEqual(len(records), 3)
        self.assertEqual(history["lab"], {self.lab})

    def test_initial_release_curations(self):
        self.assertGreaterEqual(len(cl.CURATED["aster"]), 5)
        self.assertTrue(cl.CURATED["lab"])
        for product in cl.CURATED.values():
            for sha, bullets in product.items():
                self.assertRegex(sha, "^[a-f0-9]{40}$")
                self.assertTrue(bullets and all(line.strip() for line in bullets))


if __name__ == "__main__":
    unittest.main()
