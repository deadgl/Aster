// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/recovery.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    chord_t c={0};
    assert(!chord_sample(&c,0,true,true,true));
    assert(!chord_sample(&c,2500,true,true,true));
    assert(!chord_sample(&c,2600,true,false,false));
    assert(!chord_sample(&c,2700,true,true,true));
    assert(!chord_sample(&c,4199,true,true,true));
    assert(!chord_sample(&c,4200,false,true,true));
    assert(!chord_sample(&c,6000,true,true,true));
    assert(!chord_sample(&c,6200,true,false,false));
    assert(!chord_sample(&c,6201,true,true,true));
    assert(!chord_sample(&c,7000,true,false,true));
    assert(!chord_sample(&c,7001,true,true,true));
    assert(chord_sample(&c,8501,true,true,true));
    preflight_t p={true,true,true,true,true,true,true,true,true,true,true};
    assert(may_transition(&p));
    bool *fields[]={&p.root,&p.internal_panel,&p.compositor_handoff,&p.linear_buffer,&p.touch,
      &p.chord,&p.audio_route,&p.thermal_monitor,&p.original_state,&p.restore_verified,&p.private_mounts};
    for(unsigned i=0;i<sizeof fields/sizeof *fields;i++){
        *fields[i]=false;assert(!may_transition(&p));*fields[i]=true;
    }
    puts("Recovery gate and chord tests passed");
}
