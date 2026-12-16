# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
import io
import tarfile
import unittest
import zipfile
from unittest.mock import patch
import reuse_ios as ios


def fixture(extra=None):
    content = io.BytesIO()
    with tarfile.open(fileobj=content, mode="w") as out:
        names = [f"{n}/test" for n in ("camera", "gpu", "guest-audio", "guest-audio-mac",
                                      "guest-installer", "guest-dns", "guest-location")]
        if extra:
            names.append(extra)
        for name in names:
            entry = tarfile.TarInfo(name)
            entry.size = 1
            out.addfile(entry, io.BytesIO(b"x"))
    archive = io.BytesIO()
    with zipfile.ZipFile(archive, "w") as out:
        out.writestr("ios.tar", content.getvalue())
    data = archive.getvalue()
    return data, "sha256:" + hashlib.sha256(data).hexdigest()


class TestIOSReuse(unittest.TestCase):
    def test_digest_and_paths(self):
        data, digest = fixture()
        self.assertTrue(ios.unpack(data, digest))
        with self.assertRaises(ValueError):
            ios.unpack(data + b"x", digest)
        for bad in ("gpu/../../escape", "/tmp/elsewhere", "unrelated/file"):
            with self.assertRaises(ValueError):
                ios.unpack(*fixture(bad))

    def test_sources_and_recipe(self):
        for name, allowed in (("guest/f.c", False), ("gpu/bundle/x", False),
                              ("scripts/build-camera.sh", False), ("kernel/x.h", False),
                              ("scripts/build-gpu.sh", False), ("scripts/gpu-sources.sh", False),
                              ("gpu/env.sh", False), ("gpu/sources.lock", False),
                              ("kernel/display_link.h", False), ("kernel/hostlink.h", False),
                              ("kernel/gpu_link.h", False), ("guest/share/Folder.m", False),
                              ("gpu/patches/reims-vgpu/series", False),
                              ("gpu/patches/metal2vulkan/series", True),
                              (".github/workflows/test.yml", True),
                              (".github/workflows/kms-lab.yml", True),
                              ("app/AndroidManifest.xml", True), ("tools/fwprep/launchd.go", True),
                              ("kernel/proc.cpp", True), ("kernel/proc.h", True),
                              ("tests/guest/issetugid.c", True), ("gpu/host/gpu-host.cpp", True),
                              ("tests/a\0guest/b", False), ("new/unknown", False),
                              ("oneos/src/example.c", True), ("scripts/build-kms.sh", True)):
            with patch.object(ios, "command", side_effect=[b"", name.encode()+b"\0"]), \
                 patch.object(ios, "recipe", return_value="stable"):
                self.assertEqual(ios.same_inputs("a"*40), allowed, name)
        with patch.object(ios, "command", side_effect=[b"", b""]), \
             patch.object(ios, "recipe", side_effect=["old", "new"]):
            self.assertFalse(ios.same_inputs("a"*40))

    def test_untrusted_run(self):
        import json
        run = dict(path=ios.WORKFLOW, event="push", conclusion="success", head_branch="main",
                   head_repository=dict(full_name="someone/else"))
        with patch.object(ios, "command", return_value=json.dumps({"workflow_runs":[run]})) as api:
            self.assertFalse(ios.restore("example/project"))
            api.assert_called_once()


if __name__ == "__main__":
    unittest.main()
