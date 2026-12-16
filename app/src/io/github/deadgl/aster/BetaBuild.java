// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster;

import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Published prereleases are ordered by the Android version code, never by the commit hash. */
final class BetaBuild {
    private static final Pattern TAG = Pattern.compile("build-([1-9][0-9]{0,9})-[0-9a-f]{12}");

    private BetaBuild() {}

    static long code(String tag, String name, boolean prerelease, boolean draft) {
        if (!prerelease || draft || !name.startsWith("Aster Beta ")) return 0;
        Matcher m = TAG.matcher(tag);
        if (!m.matches()) return 0;
        long code = Long.parseLong(m.group(1));
        return code <= Integer.MAX_VALUE ? code : 0;
    }
}
