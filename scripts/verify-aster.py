#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Reject incomplete packages, wrong ABIs, private keys, firmware and unexpected signers."""
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import zipfile

apk = Path(sys.argv[1])
tools = Path(os.environ["ANDROID_HOME"]) / "build-tools"
tools = sorted(tools.iterdir(), key=lambda p: [int(n) for n in p.name.split(".") if n.isdigit()])[-1]
def check(cond, reason):
    if not cond:
        raise SystemExit(reason)
def run(command, *args):
    return subprocess.check_output([str(tools / command), *args, str(apk)], text=True)
cert = Path(__file__).with_name("aster-cert.sha256").read_text().strip()
check("certificate SHA-256 digest: " + cert in run("apksigner", "verify", "--print-certs"), "signature mismatch")
check("package: name='io.github.deadgl.aster'" in run("aapt2", "dump", "badging"), "wrong package")
with zipfile.ZipFile(apk) as z:
    check(z.testzip() is None, "corrupt ZIP entry")
    names = set(z.namelist())
    check(len(names) == len(z.namelist()), "duplicate ZIP entries")
    for name in names:
        check(not name.lower().endswith((".ipsw",".dmg",".aea",".p12",".jks",".keystore")), "unexpected file "+name)
        if name.startswith("lib/") and not name.endswith("/"):
            check(name.startswith("lib/arm64-v8a/"), name)
            with z.open(name) as f:
                header=f.read(20)
            check(header[:5]==b"\x7fELF\x02" and header[18:20]==b"\xb7\0", "not arm64 ELF "+name)
    for lib in ("ikernel","fwprep","idroidpanel","idroidrelay","gpuhost","reims_vgpu","reims_vgpu_compile",
                "idroid_vulkan","vulkan_freedreno","asterprobe"):
        check("lib/arm64-v8a/lib"+lib+".so" in names, "missing "+lib)
    for asset in ("sileo/jb.tar.gz","share/Payload/Install.app/PlugIns/Folder.appex/Folder","share/Payload/Install.app/Install",
                  "daemons/idroid-installd","daemons/idroid-pkgclient","daemons/idroid-dns","daemons/idroid-location",
                  "gpu/reims-graphics.bundle/reims-graphics","camera/ISP.mediacapture","audio/iDroidAudio.driver/iDroidAudio",
                  "LICENSE","NOTICES.txt"):
        check(z.getinfo("assets/"+asset).file_size>0,asset)
print("Aster ARM64 verified",hashlib.sha256(apk.read_bytes()).hexdigest())
