#pragma once
// Settings that belong to the PERSON, not to a project or a preset.
//
// Appearance, and the note map last picked (see NOTE_MAPS).
//
// Appearance: It used to be saved in each project, so a
// project made while the default was System kept opening light on a light Mac
// long after the default became Dark, and two Shoals in one project could
// disagree. Now it is one choice, kept in a file of its own and read by every
// instance; projects and presets still carry a value, but it is ignored.
//
// Main thread only: these touch the disk.
namespace Shoal {
namespace UserPrefs {

// 0 System, 1 Light, 2 Dark, or `fallback` when nothing has been chosen yet
// or the file cannot be read.
int  appearance(int fallback);
void setAppearance(int mode);

// The note map a new instance starts on: 0..count-1, or `fallback` when
// none has been picked yet or the file cannot be read.
int  noteMap(int fallback, int count);
void setNoteMap(int map, int count);

} // namespace UserPrefs
} // namespace Shoal
