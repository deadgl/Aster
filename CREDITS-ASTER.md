# Aster for Android

Aster is an independent fork of [iDroid](https://github.com/tiann/iDroid), maintained separately from tiann and contributors. Original copyright and GPL-3.0-or-later notices apply. See LICENSE and TRADEMARKS.md. Aster uses its own launcher, splash, package and guest helper artwork. No endorsement is implied.

## Aster contributors

[deadgl](https://github.com/deadgl) maintains the project and set the requirements for the Android app, guest profiles and recovery features.

ChatGPT ([OpenAI Codex](https://github.com/codex)) assisted with the rootful and rootless integration, native hardware diagnostics, GitHub Actions workflows, regression tests and documentation. This credit describes AI assistance on an independent project. OpenAI does not maintain or sponsor Aster.

## Upstream projects

* Base at integration — tiann/iDroid a43e7b61d5d9887d4adc6b1aa4fcf0483c2f82da.
* Rootful preparation, metadata, launch jobs, Java bridge and tests adapted from [SukiDroid](https://github.com/castorifet/SukiDroid), castorifet, acf9472e86c659aff426a8914409906e1e9f801d, GPL-3.0-or-later.
* Rootless environment, package client and recovery adapted from [PR 2113](https://github.com/tiann/iDroid/pull/2113) by everettjf and contributors, following tqmane, 7ba8380b12d1ba056cecad79811eee38e5770ac1, GPL-3.0-or-later.
* KMS, hardware and audio backends and tests adapted from [DarwinKMS](https://github.com/crisazas/DarwinKMS), crisazas, 55d27349a4f00b7f583ce1e9e1ca2bb75523fb6f, GPL-3.0-or-later. See oneos/CREDITS.md for the original acknowledgements, including OneiOS.
* [Procursus](https://github.com/ProcursusTeam/Procursus) and its individual packages retain their respective licenses. The 1700 rootful archive is downloaded on device. The rootless archive and [Sileo 2.5.1](https://github.com/Sileo/Sileo/tree/2.5.1) are fetched from the pinned sources in scripts/build-sileo.sh. Package documentation is retained under usr/share/doc in the bootstrap where supplied.
* Vulkan stack sources, notices and build patches are tracked in gpu/sources.lock, gpu/patches and the APK notices. No Apple firmware is included.
