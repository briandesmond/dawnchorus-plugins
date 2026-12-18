/* Runs inside Shoal's ui.html (seabed/tools/inpage), for graph.cpp: for each
   setting of lane 1, what the grid draws per step -- "." for nothing, else the
   velocity of each attack ("v" or "v1/v2"), and for a flam where the second
   attack starts, as a share of the step ("v1/v2@0.3250"). */
function harness(input){
  const out = [];
  const L = LP;
  for (const c of input.cfgs){
    for (let li = 1; li < 8; li++) state[lp(li, L.HITS)] = 0;
    state[lp(0, L.HITS)] = c[0];     state[lp(0, L.MUTES)] = c[1];
    state[lp(0, L.ACCENT)] = c[2];   state[lp(0, L.GHOSTS)] = c[3];
    state[lp(0, L.REPEATS)] = c[4];  state[lp(0, L.RANDVEL)] = c[5];
    state[lp(0, L.FLAMTIME)] = c[6]; state[lp(0, L.VELOCITY)] = c[7];
    state[G.AMOUNT] = c[8];
    paint();
    const track = document.querySelector('.ltrack[data-lane="0"]');
    const at = Array.from({length: 32}, () => []);
    for (const n of track.querySelectorAll('.note')){
      if (n.classList.contains('mute') || n.classList.contains('past')) continue;
      const left = parseFloat(/calc\(([-\d.e]+)%/.exec(n.style.left)[1]);
      const vel = Math.round(parseFloat(n.style.getPropertyValue('--vel')) * 127);
      if (n.classList.contains('flam')){
        // One square for a flam: the grace (first) attack and the main one,
        // split where the cut is.
        const split = parseFloat(n.style.getPropertyValue('--split'));
        at[+n.dataset.p].push({ vel: +n.dataset.grace, left },
                              { vel, left: left + split * (100 / 32) });
      } else at[+n.dataset.p].push({ vel, left });
    }
    out.push(at.map(a => {
      if (!a.length) return '.';
      a.sort((x, y) => x.left - y.left);
      let s = a.map(x => x.vel).join('/');
      if (a.length === 2) s += '@' + ((a[1].left - a[0].left) / (100 / 32)).toFixed(4);
      return s;
    }).join(' '));
  }
  return out.join('\n');
}
