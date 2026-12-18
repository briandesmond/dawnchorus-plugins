/* Scenes for the editor screenshots (../../seabed/tools/snap.py). Each sets
   the page up after load; snap.py photographs it. One per line as
   `name: function(){`, which is how snap.py finds them. */
const SCENES = {
  default: function(){},
  busy: function(){
    Swell.onParam(P.MOVEMENT_SHAPE, 17); Swell.onParam(P.ANCHOR_PATTERN, 9);
    Swell.onParam(P.MOVEMENT_STEPS, 22); Swell.onParam(P.MUTES, 25);
    Swell.onParam(P.SHIFT_HIGH, 3); Swell.onParam(P.SHIFT_LOW, -2);
    Swell.onParam(P.SPREAD, 1); Swell.onParam(P.RAND_OCTAVE, 25);
    Swell.onParam(P.SHUFFLE, 30); Swell.onParam(P.HUMANIZE, 20);
    Swell.onParam(P.RAND_VELOCITY, 40); Swell.onParam(P.RAND_LENGTH, 60);
    Swell.onPlayhead(5, 0, 0);
  },
};
