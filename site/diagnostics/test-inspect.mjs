// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic fixtures only. No actual device inventory.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext} from 'node:vm';
const html=readFileSync(new URL('./Aster-Inspect.html',import.meta.url),'utf8');
const fields = new Map();
function field() {
  return {value:'',textContent:'',children:[],append(x){this.children.push(x)},replaceChildren(){this.children=[]}};
}
const document={documentElement:{},createElement:field,getElementById(id){
  if (!fields.has(id)) fields.set(id,field());
  return fields.get(id);
}};
const context={document};
runInNewContext(html.split('<script>')[1].split('</script>')[0],context);
const el=id=>document.getElementById(id);
const sample=['Kernel 6.1.145 aarch64','ro.product.model=SM-S928B','ro.soc.model=SM8650','ro.build.version.release=16',
 'uid=2000 kgsl=readable PAL library=present, ABI unknown','  DSI 1440x3120 120 Hz preferred',
 'panel0-backlight brightness=100 max_brightness=300','battery type=Battery capacity=50',
 'event0 touch x=0..1440 y=0..3120','event1 volume up=1 down=1','event2 power key',
 'thermal_zone6 type=case temp=31000','Rehearsal result=1 (1 means both keys stopped the test worker)',
 'Return chord: observed','Direct KMS: BLOCKED. No handoff or restore attempted.'].join('\r\n');
const d=context.parseReport(sample);
assert(d.valid && d.native && d.chord && d.kgsl && d.pal);
for(const k of ['backlight','power','thermal','input']) assert.equal(d[k].length,1);
assert.equal(d.buttons.length,2);
assert.equal(context.parseReport('DSI 1440x3120 120 Hz').valid,false);
assert.equal(context.parseReport(sample.replace('120 Hz','60 Hz')).native,false);
assert.equal(context.parseReport(sample.replace('result=1','result=2')).chord,false);
el('source').value=sample;
el('run').onclick();
assert.equal(el('items').children.length,12);
assert(el('model').textContent.includes('SM-S928B'));
el('lang').onclick();
assert.equal(document.documentElement.lang,'pt-BR');
assert(el('locked').textContent.includes('bloqueado'));
el('source').value=sample.replace('kgsl=readable','kgsl=not readable')+'\n/dev/input unavailable (Permission denied)';
el('run').onclick();
assert(el('message').textContent.includes('negadas'));
el('reset').onclick();
assert.equal(el('items').children.length,0);
assert.equal(el('source').value,'');
assert.equal(el('model').textContent,'');
console.log('Aster Inspect passed. Synthetic ARM64, missing access, mode/chord checks, EN/PT, reset.');
