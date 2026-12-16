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
// A high-mode-count panel, two sources of ABS_MT and separate physical
// volume keys. Deliberately vary device IDs and place the target mode last.
const modes=['720x1560','1080x2340','1440x3120'].flatMap(size=>
 [10,24,30,48,60,80,120].map(hz=>'DSI '+size+' '+hz+' Hz'));
const dense=sample.replace('DSI 1440x3120 120 Hz preferred',
 ['id=101 type=15 encoder=0 connected=1','id=411 type=16 encoder=251 connected=1',
  'id=433 type=16 encoder=0 connected=0',...modes].join('\n')+' preferred')
 .replace('event1 volume up=1 down=1','event4 volume up=1 down=0\nevent9 volume up=0 down=1\nevent8 touch x=0..1023 y=0..1023')
 .replace('panel0-backlight','alias brightness=0 max_brightness=0\nbogus brightness=25 max_brightness=10\npanel0-backlight')
 .replace('thermal_zone6 type=case temp=31000',[
   ...Array.from({length:24},(_,i)=>'thermal_zone'+i+' type=cpu-'+i+' temp='+(38000+i*1000)),
   'thermal_zone24 type=gpuss-3 temp=43500','thermal_zone25 type=gpuss-1 temp=-273000',
   'thermal_zone26 type=battery temp=32500'].join('\n'));
const many=context.parseReport(dense);
assert.equal(many.modes.length,21);
assert(many.native&&many.split&&many.chord&&!d.split);
assert.equal(many.input.length,2);
assert.equal(many.dsi.length,1);
assert(many.dsi[0].includes('id=411 '));
assert.equal(many.backlight.length,1);
assert.equal(many.thermal.length,26);
assert.equal(context.modeLines(many.modes).length,4);
assert.equal(context.modeLines(many.modes).at(-1),'Preferred · 1440 × 3120 120 Hz');
assert.equal(context.temperatureLines(many.thermal).join(' '),'CPU · 38 – 61 °C GPU · 43.5 °C Battery · 32.5 °C');
assert.equal(context.parseReport(dense+'\n'+sample.replace('result=1','result=3')).chord,false);
const unprivileged=context.parseReport(dense.replace('uid=2000','uid=0')+'\n'+sample.replace('120 Hz','30 Hz'));
assert.equal(unprivileged.uid,'uid=2000');
assert(!unprivileged.native&&!unprivileged.split);
assert(!context.parseReport(dense+'\nKernel 6.1.0 arm64\n').valid);
assert.equal(context.parseReport(dense+'\nPrivate namespace verified, child exited.\nNamespace check failed.').namespace,false);
assert.equal(context.parseReport(dense+'\nPrivate namespace verified, child exited.').namespace,true);
assert.equal(d.namespace,undefined);
el('source').value=sample;
el('run').onclick();
assert.equal(el('items').children.length,12);
assert(el('model').textContent.includes('SM-S928B'));
el('lang').onclick();
assert.equal(document.documentElement.lang,'pt-BR');
assert(el('locked').textContent.includes('bloqueado'));
el('source').value=dense+'\nPrivate namespace verified, child exited.';
el('run').onclick();
const displayed=el('items').children.map(card=>card.children[2].textContent).join('\n');
for(const label of ['32,5 °C','Preferido','separados','isolamento','vários candidatos'])assert(displayed.includes(label),label);
assert(!displayed.includes('max_brightness=0'));
assert.equal(el('items').children.length,13);
const trial=dense+'\nDSI route card7 connector=411 encoder=251 crtc=855 mode=720x1560 nominal_hz=60\n'+
  'Touch source event0 slots=10 direct=0\nTouch source event8 slots=10 direct=1\n'+
  'DRM caps card7 prime_import=1 dumb_buffer=1 modifiers=unknown\nTouch trial: observed event8\nBuffer trial: RGBA round trip verified';
const route=context.parseReport(trial);
assert.equal(route.observed,'event8');
assert(route.directInput);
for (const change of ['direct=1','direct=unknown','']) {
  assert(!context.parseReport(trial.replace('direct=0',change)).directInput);
}
assert(!context.parseReport(trial.replace('observed event8','observed event0')).directInput);
assert.equal(route.activeMode,'720 × 1560 · 60 Hz');
assert.equal(context.parseReport(trial.replace('nominal_hz=60','nominal_hz=unknown')).activeMode,'720 × 1560');
assert.equal(context.parseReport(trial+'\n'+route.routes[0].replace('card7','card4')).activeMode,undefined);
assert.equal(route.routes.length,1);
assert.equal(route.caps.length,1);
assert.equal(route.buffer,true);
assert.equal(context.parseReport(trial.replace('observed event8','observed event44')).observed,undefined);
assert.equal(context.parseReport(trial+'\nTouch trial: ambiguous').observed,undefined);
assert.equal(context.parseReport(trial+'\nBuffer trial: inconclusive').buffer,false);
el('source').value=trial;
el('run').onclick();
const screen=el('items').children.map(card=>card.children[2].textContent).join('\n');
assert(screen.includes('720 × 1560 · 60 Hz')&&screen.includes('declarou toque direto'));
for (const label of ['nominal_hz=60','event8 ·','pixels RGBA','prime_import=1'])assert(screen.includes(label),label);
assert(!screen.includes('vários candidatos'));
el('source').value=sample.replace('kgsl=readable','kgsl=not readable')+'\n/dev/input unavailable (Permission denied)';
el('run').onclick();
assert(el('message').textContent.includes('negadas'));
el('reset').onclick();
assert.equal(el('items').children.length,0);
assert.equal(el('source').value,'');
assert.equal(el('model').textContent,'');
console.log('Aster Inspect passed. Synthetic ARM64, missing access, mode/chord checks, EN/PT, reset.');
