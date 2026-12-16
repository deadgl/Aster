// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster.kms;

public final class TrialPolicyTest {
    public static void main(String[] args) {
        String path="/data/app/~~Q_b8-==/io.github.deadgl.aster.kms-kft_1-==/lib/arm64";
        assert TrialPolicy.command(path,false).equals("exec '"+path+"/libasterkmslab.so' --check");
        assert TrialPolicy.command(path,true).endsWith("' --show");
        for (String p:new String[]{null,"/sdcard/test",path+"/..",path+";id",path+"'",path+"\n",
                path.replace("~~Q_b8-==",".."),path.replace(".kms-", "-")}) {
            try { TrialPolicy.command(p,false); throw new AssertionError("path accepted"); }
            catch (IllegalArgumentException expected) {}
        }
        assert TrialPolicy.eligible(1,60000,20,2,true);
        assert !TrialPolicy.eligible(1,60001,20,2,true);
        assert !TrialPolicy.eligible(90,70,90,2,true);
        assert !TrialPolicy.eligible(0,44,20,0,true);
        assert !TrialPolicy.eligible(2,30,19,0,true);
        assert !TrialPolicy.eligible(5,8,60,3,true);
        assert !TrialPolicy.eligible(1,40,90,0,false);
        String success="KMS CHECK READY";
        assert TrialPolicy.ready(false,false,0,success);
        assert !TrialPolicy.ready(true,false,0,success);
        assert !TrialPolicy.ready(false,true,0,success);
        assert !TrialPolicy.ready(false,false,1,success);
        assert !TrialPolicy.ready(false,false,0,"BLOCKED");
        System.out.println("KMS Lab UI gates passed");
    }
}
