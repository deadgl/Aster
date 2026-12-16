// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestAsterFailureIsolation(t *testing.T) {
	root := fakeFirmwareRoot(t)
	archive := filepath.Join(t.TempDir(), "broken.zst")
	if e := os.WriteFile(archive, []byte("broken"), 0600); e != nil {
		t.Fatal(e)
	}
	if prepareProfile(root, archive, "", "") == nil {
		t.Fatal("digest accepted")
	}
	if stageProfile(root, archive, "", "") == nil {
		t.Fatal("malformed archive accepted")
	}
	if !validProfile(root) || hasPath(root+".aster") || hasPath(root+".aster-copy") || jailbroken(root) {
		t.Fatal("partial activation")
	}
	if exchangeProfile(root) == nil || deleteInactive(root) == nil {
		t.Fatal("missing profile accepted")
	}
	if e := os.MkdirAll(root+"/private/var/jb", 0700); e != nil {
		t.Fatal(e)
	}
	writeBootstrap(t, archive, testBootstrap())
	if stageProfile(root, archive, "", "") == nil {
		t.Fatal("mixed profiles")
	}
}

func TestAsterSafeBoot(t *testing.T) {
	root := fakeFirmwareRoot(t)
	archive := filepath.Join(t.TempDir(), "test.tar.zst")
	writeBootstrap(t, archive, testBootstrap())
	if e := stageProfile(root, archive, "", ""); e != nil {
		t.Fatal(e)
	}
	defer os.RemoveAll(root + ".aster")
	if e := os.WriteFile(root+"/usr/bin/firmware-tool", []byte("changed"), 0600); e != nil {
		t.Fatal(e)
	}
	if deleteInactive(root) == nil {
		t.Fatal("original deletion allowed")
	}
	defer func() { skipBootstrap = false }()
	for _, safe := range []bool{true, false} {
		skipBootstrap = safe
		if e := ensureOwnJobs(root); e != nil {
			t.Fatal(e)
		}
		d := readDaemons(t, root)
		if (d[jailbreakJobKey] != nil) == safe || d[installerJobKey] == nil {
			t.Fatal("incorrect service set")
		}
	}
	if e := exchangeProfile(root); e != nil {
		t.Fatal(e)
	}
	b, _ := os.ReadFile(root + "/usr/bin/firmware-tool")
	if string(b) != "firmware's" {
		t.Fatal("cross-profile write")
	}
	if e := exchangeProfile(root); e != nil {
		t.Fatal(e)
	}
	b, _ = os.ReadFile(root + "/usr/bin/firmware-tool")
	if string(b) != "changed" {
		t.Fatal("profile change lost")
	}
}

func TestProcursusArchive(t *testing.T) {
	archive := os.Getenv("ASTER_BOOTSTRAP")
	if archive == "" {
		t.Skip("set ASTER_BOOTSTRAP to the official 1700 archive")
	}
	root := fakeFirmwareRoot(t)
	defer os.RemoveAll(root + ".aster")
	if err := prepareProfile(root, archive, "", "org.coolstar.sileo xyz.willy.zebra mterminal"); err != nil {
		t.Fatal(err)
	}
	for _, path := range []string{"bin/sh", "usr/bin/apt-get", "usr/bin/dpkg", "Library/dpkg/status", jbinitPath, jailbreakQueue + "/packages", "prep_bootstrap.sh"} {
		if !guestExists(root, path) {
			t.Error(path)
		}
	}
	if readDaemons(t, root)[jailbreakJobKey] == nil {
		t.Fatal("job absent")
	}
	if err := exchangeProfile(root); err != nil {
		t.Fatal(err)
	}
	if guestExists(root, "usr/bin/dpkg") {
		t.Fatal("original changed")
	}
	if err := deleteInactive(root); err != nil {
		t.Fatal(err)
	}
}
