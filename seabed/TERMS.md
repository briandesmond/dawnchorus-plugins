# Terms

The words Swell and Shoal use for themselves, in the interface, the host's
parameter list, menus, tooltips, help and documentation. Agreed with Brian
2026-12-17, after Swell's Waves choice was called "Wave" but its Anchor choice
was called "Pattern".

`seabed/tools/terms.py` reads this file and fails the build when user-facing
text uses a retired word or a name below drifts. Change this file first, then
the code.

## Words

- **Sequence**: the whole musical state, everything a preset carries. Not the
  settings (Playback, MTS-ESP, Interface Size, the mix; in Shoal the lane
  notes, the MIDI Preset menu and Solo). The dice menu's Copy Sequence and Paste Sequence
  move one as text.
- **Preset**: a saved sequence, a file or a factory one. Shoal's MIDI Preset
  menu keeps its name: it is a preset of lane notes.
- **Clock**: Rate, Division and Sequence Length, the top panel of both
  plugins, and their group in the host's parameter list.
- **Sequence Length**: how many steps the sequence runs.
- **Lane** (Shoal): one of the eight rows. A lane has a note, Mute, Solo and
  its own controls.
- **Lane settings** (Shoal): a lane's controls except its note, Mute and Solo.
  What the lane menu copies, swaps and resets.
- **Voice** (Swell): Anchor or Waves, Swell's counterpart of a lane. In help,
  documentation and tooltips each one is named in full: the anchor voice, the
  low wave voice, the mid wave voice, the high wave voice. "Waves" alone means
  the three wave voices together.
- **Anchor**, **Wave**: the choice each Swell voice makes from its bank of 48.
  The controls are named Anchor and Wave.
- **Mix** (experiment, 2026-12-18): Bypass and Amount, in the header beside
  the dice, and their group and remote page in the host. **Bypass** plays
  nothing of the plugin's own and passes the notes you play through.
  **Amount** is dry/wet on the whole output: the plugin's notes, unchanged,
  at Amount% of their velocity, and your own notes passed through at the
  rest. At 0% you hear only your notes.

## Retired words

User-facing text never uses these (whole words, any case). Code comments and
internal identifiers may.

- pattern: was Swell's Anchor control, and loosely a lane's settings or the
  whole state. Say Anchor, lane settings or sequence.
- patterns
- patch: was Copy Patch / Paste Patch. Say sequence.
- patches

## Names

Parameter names and groups the host shows, checked against the code.

| Plugin | Parameter id | Name | Group |
|---|---|---|---|
| Swell | anchor.pattern | Anchor | Anchor |
| Swell | movement.shape | Wave | Waves |
| Swell | global.rate | Rate | Clock |
| Swell | global.division | Division | Clock |
| Swell | global.steps | Sequence Length | Clock |
| Swell | anchor.shift | Anchor Shift | Anchor |
| Swell | movement.shiftHigh | High Shift | Waves |
| Swell | movement.shiftMid | Mid Shift | Waves |
| Swell | movement.shiftLow | Low Shift | Waves |
| Swell | var.spread | Jumps | Range |
| Swell | var.spreadDir | Jump Direction | Range |
| Shoal | global.rate | Rate | Clock |
| Shoal | global.division | Division | Clock |
| Shoal | global.length | Sequence Length | Clock |
| Shoal | repeats | Flams | Lane N |
