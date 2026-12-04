#pragma once
// Settings that belong to the PERSON, not to a project or a preset.
//
// Appearance is the only one. It used to be saved in each project, so a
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

} // namespace UserPrefs
} // namespace Shoal
