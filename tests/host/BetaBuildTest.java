// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster;

public final class BetaBuildTest {
    public static void main(String[] args) {
        String tag = "build-10809-abcdef012345", beta = "Aster Beta 0.1-abc1234";
        if (BetaBuild.code(tag, beta, true, false) != 10809
                || BetaBuild.code(tag, "Aster Alpha 0.1-abc1234", true, false) != 0
                || BetaBuild.code(tag, beta, false, false) != 0
                || BetaBuild.code(tag, beta, true, true) != 0
                || BetaBuild.code("beta", beta, true, false) != 0
                || BetaBuild.code("build-10809-INVALID", beta, true, false) != 0
                || BetaBuild.code("build-9999999999-abcdef012345", beta, true, false) != 0)
            throw new AssertionError("Unexpected beta update eligibility");
        System.out.println("Aster beta update selection passed");
    }
}
