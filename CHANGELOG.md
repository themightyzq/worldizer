# Changelog

What changed in each Worldizer release, newest first. Versions follow `project(Worldizer VERSION ...)`
in `CMakeLists.txt`; the fast check (`Tools/check.sh`) fails if the version there, in
`Source/Shared/Constants.h`, in this file and in `README.md` disagree.

## [0.0.12] - 2026-12-04

### Removed
- **The speaker, microphone and room-tone layers** (WZ-32, ZQ's call, 2026-11-23). Worldizer is
  now the room alone: the sound, the space and where the mic stands in it. Gone are the Speaker
  and Microphone pickers, the Drive, Noise (mic self-noise) and Bed (room tone) knobs, and their
  synthesized stand-in recordings. A fresh Worldizer used to play the default room's fluorescent
  buzz at -28 dB with nothing going in; it is now silent until sound arrives
  (ProcessorAudioTest part 7). Sessions saved with 0.0.11 still open with their room, positions,
  gain and mix; the five removed settings are dropped, and automation on them no longer does
  anything (part 8). Presets saved by earlier versions still load.

### Added
- **Level meters.** IN and OUT meters beside the audition buttons, so Gain and Mix can be set by
  eye. When nothing plays for 2 seconds, or the window is hidden, they stop drawing and show the
  dim ZQ SFX mark.
- **Mono tracks.** Worldizer now loads on mono tracks: mono in / mono out, and mono in / stereo
  out (the mono source is worldized into a stereo space). Stereo in / stereo out is unchanged.
- **Delete a user preset and step through presets.** Delete moves the preset to the Trash after
  asking; deleting the room you have open opens the default room. Prev and Next load the
  neighbouring preset in the list (the search filter applies) and wrap at the ends.
- **The ZQ SFX About box.** Click the mark: product, version, the delay Worldizer reports to the
  host, credits, licence and source link, and the update notice.
- **Update notice.** Once a day at most, when the window opens, Worldizer reads the ZQ SFX version
  file and shows a "!" on the mark when a newer Worldizer exists. It never downloads anything; the
  check can be switched off in the About box.
- **Type a value into any knob.** Right-click a knob for "Type a value…" and "Reset to default",
  or press Return on a focused knob. Typed values reach the host as one change, so automation
  records them.
- Licence texts for the bundled fonts and knob images (`licenses/`), and a script that makes the
  macOS release zips and checks every program inside them can still run
  (`Scripts/package_macos_release.sh`).

### Fixed
- **An offline bounce no longer depends on the host's buffer size** (WZ-31). In 0.0.11 the room
  tone and the mic self-noise started at a point that depended on the block size, so a bounce at
  333-sample blocks differed from one at 64 by about -14 dB. Both layers are now gone (see
  Removed), and renders match at every block size (ProcessorAudioTest part 6).
- **Keys reach the plugin window inside a host.** The window used to tell the host it never
  wants the keyboard, so in a VST3 or AU host Return and typed digits never reached a knob.
- **Saving over a preset can no longer lose it.** Save used to delete the old preset first, so a
  save that then failed (a room too complex to render, a disk error) left nothing. The new preset
  is now written beside the old one and replaces it only when complete.
- **Offline bounce crash.** When a host prepared Worldizer for an offline render (bounce, export),
  its warm-up fed the convolvers more audio at once than they were prepared for and could crash the
  host. Audio is now always handed on in blocks no larger than the host announced.
- **Host bypass keeps the plugin's delay.** The bypassed signal is delayed by exactly the delay
  Worldizer reports (0 samples today, measured at 44.1, 48 and 96 kHz), so bypassing never shifts
  the track in time.
- Closing the plugin while a room was rendering could stall for up to 2 seconds; it now stops at
  once. A fresh instance no longer flashes "rendering...". A session whose preset is missing now
  opens the same default room as a fresh instance (hallway).
- The README no longer describes "Murch mode" and "Burtt mode" as if they were switches: they are
  two ways of working, not controls. The material library is described as approximate.

### Changed
- Shared ZQ SFX UI module `zqsfx_ui` v0.6.1 -> v0.7.0.
- Save As is now labelled "Save As" (was "+ Save As").

## [0.0.11] - 2026-10-02

Earlier history (0.0.1 to 0.0.11: the acoustics engine, the 2D room editor, characters, ambient
beds, 25 rooms, the ZQ SFX look) is in `TODO.md` and `STATUS.md`. This file starts with 0.0.12.
