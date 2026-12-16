// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster.kms;

final class TrialPolicy {
    private TrialPolicy() {}

    // Only the package manager's private, installed executable. No URI, extra, model,
    // downloaded binary, filename or user-supplied argument enters the command.
    static String command(String dir,boolean show) {
        if (dir==null || !dir.matches("/data/app/(?:[A-Za-z0-9_~=+.-]+/)?io\\.github\\.deadgl\\.aster\\.kms-[A-Za-z0-9_~=+.-]+/lib/arm64")
                || dir.contains("/../") || dir.contains("/./")) throw new IllegalArgumentException("Unrecognized package path");
        return "exec '"+dir+"/libasterkmslab.so' "+(show?"--show":"--check");
    }

    static boolean eligible(long checkedAt,long now,int battery,int heat,boolean awake) {
        return checkedAt>0 && now>=checkedAt && now-checkedAt<60000L &&
            battery>=20 && battery<=100 && heat>=0 && heat<3 && awake;
    }

    static boolean ready(boolean show,boolean cancelled,int exit,String last) {
        return !show && !cancelled && exit==0 && "KMS CHECK READY".equals(last);
    }
}
