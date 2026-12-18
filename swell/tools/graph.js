/* Runs inside Swell's ui.html (seabed/tools/inpage), for graph.c: for each
   setting, what the graph draws -- the highest Waves key per step and where
   the Anchor plays -- in the same text form graph.c writes for the engine.
   The chord graph.c holds is C E G, so the Waves pool is E G E+12. */
function harness(input){
  const out = [];
  for (const c of input.cfgs){
    Swell.onParam(3,1); Swell.onParam(1,1); Swell.onParam(0,c[0]);
    Swell.onParam(15,input.steps); Swell.onParam(11,0);
    Swell.onParam(2,c[0]); Swell.onParam(4,c[1]); Swell.onParam(12,c[2]);   /* host units */
    Swell.onParam(27,c[3]); Swell.onParam(28,c[6]); Swell.onParam(29,c[7]); Swell.onParam(30,c[8]);
    Swell.onParam(9,c[4]); Swell.onParam(10,c[5]/2);   /* Jumps: graph.c's share of 100 is 0..50% */
    const k = new Array(32).fill(-1), a = new Array(32).fill(0), pool = [64,67,76];
    for (const e of buildSequence()){
      if (e.voice === 'a'){ a[e.step] = 1; continue; }
      if (e.voice === 'm' && !e.muted){
        let key = pool[e.tone] + 12 * e.jump;
        if (key === 60) key = pool[e.tone] - 12 * e.jump;
        k[e.step] = Math.max(k[e.step], key);
      }
    }
    out.push(k.join(' ') + ' ' + a.join(''));
  }
  return out.join('\n');
}
