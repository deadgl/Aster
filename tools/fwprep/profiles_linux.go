// SPDX-License-Identifier: GPL-3.0-or-later

package main

import (
	"crypto/sha256"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"syscall"

	"golang.org/x/sys/unix"
)

// The inactive tree is always a sibling of root, never mounted in the guest.
// RENAME_EXCHANGE keeps root present even if the app is killed mid-switch.
const rootfulSHA = "8913a49e2b27c433ede53a3f807f7d33d295b867f009134ff04a56dcc79a351b"

func regularDir(name string) bool {
	st, e := os.Lstat(name)
	return e == nil && st.IsDir()
}
func hasPath(name string) bool {
	_, e := os.Lstat(name)
	return !os.IsNotExist(e)
}
func validProfile(root string) bool {
	return regularDir(root) && regularDir(filepath.Join(root, "sbin")) && guestExists(root, "sbin/launchd")
}
func exchangeProfile(root string) error {
	inactive := root + ".aster"
	if !validProfile(root) || !validProfile(inactive) || jailbroken(root) == jailbroken(inactive) {
		return errors.New("expected one plain profile and one rootful profile")
	}
	if err := unix.Renameat2(unix.AT_FDCWD, root, unix.AT_FDCWD, inactive, unix.RENAME_EXCHANGE); err != nil {
		return fmt.Errorf("profile switch unavailable, both systems retained: %w", err)
	}
	return nil
}

func deleteInactive(root string) error {
	parked := root + ".aster"
	if !validProfile(root) || jailbroken(root) || !validProfile(parked) || !jailbroken(parked) {
		return errors.New("restore the original profile before deleting the rootful copy")
	}
	if err := os.Rename(parked, root+".aster-trash"); err != nil {
		return err
	}
	return os.RemoveAll(root + ".aster-trash")
}

func copyAttrs(src, dst string) error {
	var list [65536]byte
	n, e := unix.Llistxattr(src, list[:])
	if e != nil {
		return e
	}
	for _, key := range strings.Split(string(list[:n]), "\x00") {
		if !strings.HasPrefix(key, "user.") {
			continue
		}
		n, e = unix.Lgetxattr(src, key, list[:])
		if e != nil {
			return e
		}
		if e = unix.Lsetxattr(dst, key, list[:n], 0); e != nil {
			return e
		}
	}
	return nil
}
func copyData(src, dst string) error {
	in, e := os.Open(src)
	if e != nil {
		return e
	}
	defer in.Close()
	out, e := os.OpenFile(dst, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0600)
	if e != nil {
		return e
	}
	if unix.IoctlFileClone(int(out.Fd()), int(in.Fd())) != nil {
		_, e = io.Copy(out, in)
	}
	closeErr := out.Close()
	return errors.Join(e, closeErr)
}
func cloneGuest(root, dst string) error {
	links := make(map[[2]uint64]string)
	visited := 0
	return filepath.WalkDir(root, func(src string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		rel, err := filepath.Rel(root, src)
		if err != nil {
			return err
		}
		target := filepath.Join(dst, rel)
		info, err := d.Info()
		if err != nil {
			return err
		}
		visited++
		if visited%5000 == 0 {
			fmt.Println("copied", visited)
		}
		switch info.Mode().Type() {
		case fs.ModeDir:
			if rel != "." {
				err = os.Mkdir(target, info.Mode().Perm()|0700)
			}
		case fs.ModeSymlink:
			link, err := os.Readlink(src)
			if err != nil {
				return err
			}
			return os.Symlink(link, target)
		case fs.ModeNamedPipe:
			return unix.Mkfifo(target, uint32(info.Mode().Perm()))
		case fs.ModeSocket:
			return nil // live endpoints are recreated on boot
		case 0:
			if st, ok := info.Sys().(*syscall.Stat_t); ok && st.Nlink > 1 {
				key := [2]uint64{uint64(st.Dev), uint64(st.Ino)}
				if first, ok := links[key]; ok {
					return os.Link(first, target)
				}
				links[key] = target
			}
			if err = copyData(src, target); err != nil {
				return err
			}
			if err = os.Chmod(target, info.Mode().Perm()|0600); err != nil {
				return err
			}
			if err = os.Chtimes(target, info.ModTime(), info.ModTime()); err != nil {
				return err
			}
		default:
			return fmt.Errorf("cannot clone special file %s", rel)
		}
		if err != nil {
			return err
		}
		return copyAttrs(src, target)
	})
}

func prepareProfile(root, archive, password, packages string) error {
	f, e := os.Open(archive)
	if e != nil {
		return e
	}
	h := sha256.New()
	_, e = io.Copy(h, f)
	f.Close()
	if e != nil {
		return e
	}
	if fmt.Sprintf("%x", h.Sum(nil)) != rootfulSHA {
		return errors.New("unexpected Procursus archive")
	}
	return stageProfile(root, archive, password, packages)
}
func stageProfile(root, archive, password, packages string) error {
	if !validProfile(root) || jailbroken(root) || hasPath(root+".aster") || hasPath(filepath.Join(root, "private/var/jb")) || hasPath(filepath.Join(filepath.Dir(root), ".sileo-installing")) {
		return errors.New("use a plain phone guest without a rootless installation or a parked profile")
	}
	// Do not follow any mutable guest link when writing the job, its metadata or queue.
	for _, rel := range []string{jailbreakStamp, jailbreakQueue + "/password", jbinitPath, "System/Library/xpc/launchd.plist"} {
		if resolved, e := inRoot(root, rel); e != nil || resolved != rel {
			return errors.New("unexpected link in guest metadata path")
		}
		if fi, err := os.Lstat(filepath.Join(root, rel)); err == nil && !fi.Mode().IsRegular() {
			return fmt.Errorf("unexpected file %s", rel)
		}
	}
	tmp := root + ".aster-copy"
	// Only this dedicated, never-activated staging directory is disposable.
	if hasPath(tmp) {
		if !regularDir(tmp) || !hasPath(tmp+"/.aster-copying") {
			return errors.New("unrecognized staging directory")
		}
		if e := os.RemoveAll(tmp); e != nil {
			return e
		}
	}
	if e := os.Mkdir(tmp, 0700); e != nil {
		return e
	}
	defer os.RemoveAll(tmp)
	if e := os.WriteFile(tmp+"/.aster-copying", nil, 0600); e != nil {
		return e
	}
	fmt.Println("step copying")
	if e := cloneGuest(root, tmp); e != nil {
		return fmt.Errorf("original retained: %w", e)
	}
	if e := installJailbreak(tmp, archive, password, packages); e != nil {
		return e
	}
	if !guestExists(tmp, "bin/sh") || !guestExists(tmp, "Library/dpkg/status") {
		return errors.New("bootstrap incomplete")
	}
	if e := os.Remove(tmp + "/.aster-copying"); e != nil {
		return e
	}
	if e := os.Rename(tmp, root+".aster"); e != nil {
		return e
	}
	return exchangeProfile(root)
}
