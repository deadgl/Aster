// SPDX-License-Identifier: GPL-3.0-or-later
// Inert canary. It has no hooks, no loaders and no access to device interfaces.
#include <stdlib.h>
__attribute__((constructor)) static void mark_loaded(void) {
    setenv("ASTER_SELFTEST_MARKER", "loaded", 1);
}
