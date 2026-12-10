/* Scenes for the editor screenshots (../../seabed/tools/snap.py). Each sets
   the page up after load; snap.py photographs it. One per line as
   `name: function(){`, which is how snap.py finds them. */
const SCENES = {
  default: function(){},
  busy: function(){
    const set = (li, which, v) => Shoal.onParam(lp(li, which), v);
    set(2, LP.REPEATS, 30); set(2, LP.ACCENT, 25); set(2, LP.GHOSTS, 20);
    set(4, LP.ROTATE, 3); set(5, LP.SPEED, 2); set(1, LP.MUTES, 25);
    set(6, LP.MUTE, 1); set(3, LP.RANDVEL, 40);
    sel = 2; paint();
    Shoal.onPlayhead(5, 0);
  },
  settings: function(){ document.getElementById("gear").click(); },
};
