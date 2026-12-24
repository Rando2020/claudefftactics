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
