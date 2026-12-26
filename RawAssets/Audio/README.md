# Splatfall music

Unreal reads WAVs from this directory when a map loads. The short name wins if both names exist. The original filenames work without renaming. Recordings are optional. A missing or invalid file leaves the corresponding built-in audio in place.

| Cue | Short name | Original file | Format |
| --- | --- | --- | --- |
| Where the Light Fractures | title.wav | music-64s-cc46400718e8.wav | 48 kHz stereo PCM16 |
| The Weight of an Oath | battle.wav | music-80s-57f0b807a544.wav | 48 kHz stereo PCM16 |
| Victory | victory.wav | music-4.8s-2328e6b08112.wav | PCM16, mono or stereo |
| Defeat | defeat.wav | music-4.6s-92fb38a6290a.wav | PCM16, mono or stereo |

Use Git LFS for recordings. Rebuild packaging after adding files. The music loader accepts up to three minutes per loop. Result effects use the existing 12-second cue loader.

## Music Room

Press F6 at the title in development builds. Left and Right cycle between the title, battle, five battle mixes and both result cues. Space restarts the selected preview. Up and Down adjust music volume, and Esc saves it and returns. WAV indicates a loaded file. BUILT IN indicates the fallback. F7 opens individual effects, including the gain settings for victory and defeat.

Battle begins with a 1.5-second crossfade. Fire emphasizes lows, ice adds brightness and holy ground brings out the middle register. Losing an ally softens the high end. The last enemy adds weight and presence. These are mix changes on the running recording. They do not change the tempo or add instruments. The score fades out on a result.

Run Splatfall.Audio.Interface in Unreal Automation. For listening review, check both loop seams, the transition to the first turn and the handoff to each result.

## Spell effects

Run `python Tools/build_spell_audio.py` with NumPy to regenerate the 32 kHz mono PCM16 bank and a listening preview one directory above the project. This replaces the generated WAVs. Keep any custom takes backed up before rendering. The generator checks the style list in SFSpellStyle.h, including class variants.

Each style has a spell_<style>_cast.wav and three spell_<style>_hit_<rank>.wav files. The cast follows the visual wind-up. Impacts play once per action with slight pitch variation. A missing or invalid file falls back to the previous synthesized cue. F7 at the title previews individual files and adjusts their gains. Use combat or FX Lab to hear rank-three music ducking and the cast timing.

The pulse times in GROUPS are milliseconds from impact. Tune those for individual spells and change the group renderer to adjust an entire branch. Rebuild packaging after adding files.
