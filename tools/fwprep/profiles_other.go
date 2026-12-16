// SPDX-License-Identifier: GPL-3.0-or-later

//go:build !linux

package main

import "errors"

var profileError = errors.New("guest profile exchange requires Linux or Android")

func prepareProfile(root, archive, password, packages string) error { return profileError }
func exchangeProfile(root string) error                             { return profileError }
func deleteInactive(root string) error                              { return profileError }
func stageProfile(root, archive, password, packages string) error   { return profileError }
