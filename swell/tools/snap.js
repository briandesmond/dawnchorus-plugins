/* Scenes for the editor screenshots (../../seabed/tools/snap.py). Each sets
   the page up after load; snap.py photographs it. One per line as
   `name: function(){`, which is how snap.py finds them. */
const SCENES = {
  default: function(){},
  busy: function(){
    Swell.onParam(P.MOVEMENT_SHAPE, 17); Swell.onParam(P.ANCHOR_PATTERN, 9);
    Swell.onParam(P.MOVEMENT_STEPS, 22 / 32); Swell.onParam(P.MUTES, 0.25);
    Swell.onParam(P.SHIFT_HIGH, 3); Swell.onParam(P.SHIFT_LOW, -2);
    Swell.onParam(P.SPREAD, 1); Swell.onParam(P.RAND_OCTAVE, 0.5);
    Swell.onParam(P.SHUFFLE, 0.3); Swell.onParam(P.HUMANIZE, 0.2);
    Swell.onParam(P.RAND_VELOCITY, 0.4); Swell.onParam(P.RAND_LENGTH, 0.6);
    Swell.onPlayhead(5, 0, 0);
  },
  settings: function(){ document.getElementById("gear").click(); },
};
