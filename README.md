# bootleg

Frame-accurate cutscene capture for the retail FINAL FANTASY XI client, as a plugin for Ashita v4 and an addon for
Windower 4. It records events (cutscenes and NPC conversations) frame by frame and advances their dialog for you once
everything on screen has settled. What it records, and how, is defined in [`docs/spec.md`](docs/spec.md); how each
part was checked is in [`docs/verification.md`](docs/verification.md).

For every run it writes:

- `video.mkv`: one video frame per presented frame, every frame a keyframe, with the present times as timestamps;
- `timeline.jsonl`: one JSON row per frame (event clock, routines and clips starting, ending and looping on
  the event's actors, camera, scripted movement, dialog state, the advance gate and presses);
- `run.json`: a summary of the run.

A text stamp drawn on each frame repeats the frame number, event, clock, gate flags and what started on that frame,
so the video can be read without the timeline.

bootleg is released under the MIT licence (`LICENSE`).

## Requirements

- Ashita v4 (plugin interface 4.30) and the retail client.
- `ffmpeg.exe` for Windows, supplied by you (not bundled). A build with libx264 is needed for the default
  near-lossless video; FFV1 is used for lossless video. Any recent build from a well-known source works.
- Disk space: about 35 MB/s at 1080p near-lossless, about 54 MB/s lossless. The pre-roll buffer lives on disk in
  the output directory while capture is armed (a few seconds of video).
- A spare core: ffmpeg encodes in real time while capture is armed (about one core at 1080p near-lossless, three for
  lossless).

## Build

bootleg cross-compiles to a 32-bit Windows DLL from Linux with clang-cl and lld-link, against an MSVC CRT and
Windows SDK unpacked by [xwin](https://github.com/Jake-Shadle/xwin), and Ashita v4's plugin SDK (the `plugins/sdk`
directory of an Ashita install).

```bash
export XWIN_DIR=/path/to/xwin-x86          # crt/ and sdk/ for x86
export ASHITA_SDK=/path/to/ashita/plugins/sdk
tools/build.sh                             # build/win/bootleg.dll
tools/build.sh test                        # the core's unit tests, on this machine
```

`tools/build.sh` also reads `XWIN_DIR` and `ASHITA_SDK` from `local/build.env` if that file exists. It needs
`clang-cl`, `lld-link`, `llvm-lib`, `cmake` and `ninja`. The DLLs link the C runtime statically. The same build
produces `build/win/bootleg_native.dll` for Windower 4 (it uses the Direct3D 8 and DirectInput headers and libraries
that come with Ashita's SDK).

## Install

1. Copy `bootleg.dll` into Ashita's `plugins` directory.
2. Put `ffmpeg.exe` anywhere the game can read it.
3. In game: `/load bootleg`, then `/bootleg ffmpeg C:\path\to\ffmpeg.exe` once. Settings are saved in
   `config\bootleg\bootleg.txt` under the Ashita directory.

Windower 4: copy `src/windower/addon/bootleg.lua` and `build/win/bootleg_native.dll` into
`Windower\addons\bootleg\`, then `//lua load bootleg` (or add `lua load bootleg` to `Windower\scripts\init.txt`).
The addon starts working once the game draws its first frame. Commands are the same with `//bootleg`; settings and runs go
under `addons\bootleg\data`.

## Commands

All commands start with `/bootleg`.

| Command | What it does |
|---|---|
| `arm` | Start capturing: frames go to the pre-roll buffer, and an event start begins a run. Sets the client to 30 fps while armed and puts the frame rate back on `disarm`. |
| `disarm` | Stop capturing. A run in progress ends at that frame and its files are written. |
| `status` (or no argument) | Armed or not, mode, current frame, whether a run is in progress and its length, the last event, encoder and read-back statistics, output directory and ffmpeg path. |
| `mode gated` | Press once the gate opens and the hold has passed (default). |
| `mode hold N` | Press N frames after each prompt appears, whatever the gate says. |
| `mode manual` | Never press. |
| `gated`, `manual` | Short for the two modes above. |
| `hold N` | Frames between the gate opening and the press in gated mode (default 15). |
| `choices 2,1` | Answers for the next choice menus, in order. Rows are counted from 1 at the top, counting only the rows shown. `choices none` clears them. |
| `choose N` | Answer the choice that is waiting now (or, if none waits, make N the next answer). |
| `stamp on` / `stamp off` | Draw the stamp or not. Nothing else changes. |
| `pre S`, `post S`, `grace S` | Seconds of video kept before an event's start (default 2), after the last event's end (default 2), and the gap within which a following event joins the same run (default 10). |
| `out DIR` | Where run directories go (default `config\bootleg\runs` under the Ashita directory). |
| `ffmpeg PATH` | Path to `ffmpeg.exe`. |
| `video near` / `video lossless` | Near-lossless H.264 (all-intra, QP 6, 4:4:4, x264 "ultrafast"; default) or lossless FFV1. |
| `measure S` | Record the time between presented frames for S seconds and print a summary (armed or not); all intervals go to `config\bootleg\measure_<time>.txt`. |
| `debug` | One line of diagnostic state. `debug trace [FILE]` writes a diagnostic line per frame until `debug trace off`. |
| `help` | List the commands. |

## Behaviour

**Arming and runs.** While armed, every presented frame is captured, numbered from 0 at arming, and stamped. When an
event starts, a run begins and keeps the `pre` seconds before the event's first frame. When the event ends, the run
goes on: another event starting within `grace` seconds joins it (a zone change between them is fine); otherwise the
run ends `post` seconds after the last event ended. One directory per run, named
`<YYYYMMDD>_<HHMMSS>_<first event id>` (local time of the event start), holds its files. The video is written right
after the run ends, from the encoded buffer, which takes a few seconds per minute of video.

An event already running when bootleg is loaded is not recorded: its start has passed.

**Advancing.** bootleg presses only to advance the running event's message or to answer its choice, and only while an
event runs, and only on a message that waits for the player: text that closes by itself (the narration in Bastok's
introduction) is reported as `showing` and never pressed. It presses Enter through the game's normal keyboard input,
and for a choice first moves the cursor with the arrow keys to the chosen row. In gated mode it presses when
everything on screen has settled: the routines running on the event's actors (ended; this includes the scene
sequences and fades the script starts by name), their clips (a clip that plays once when it ends; a looping clip,
including an idle that restarts after a gesture, once it has played for at least one cycle and 2 seconds counted
from that restart), anything the event has asked for that has not started yet, the camera, scripted movement
(walking, and turning until the actor is within 2 degrees of its new heading), and screen fades. It waits `hold` frames after the gate opens, then presses. If the gate
stays closed for 30 s (900 frames) it presses anyway and marks the press as forced. A choice with no answer left waits
for `choose N`; those frames are marked as a pause in the timeline. If a press does not move the dialog on, it is
repeated after 2 s.

**Frame rate.** While armed the client runs at 30 fps. Reading frames back costs the render thread a few
milliseconds per frame; it is done at the start of the next frame so it does not delay the frame being presented
(see `docs/verification.md` for measurements).

**Audio.** The game's own sound output is captured in the game process while armed and written as `audio.flac` next
to the video, cut to the run's first frame and the video's length. `run.json` names the source and its measured offset
(`audio_offset_ms`: a sound sits about 35 ms later in the audio file than its frame). If the audio can't be captured,
`run.json` says `"audio": "none"`, and the per-frame present times still let audio recorded elsewhere be aligned.

## Output

`timeline.jsonl` starts with a header line, then has one row per frame, as the spec's "Timeline" section describes.
Fields that would be empty are left out. Frame numbers count from arming, so a run's first row is usually not frame 0;
the video's frame index is `frame - first_frame`.

`run.json` holds the implementation name and version, spec version, back buffer size, `first_frame`, frame count, the
events of the run (id, owner, first and last frame, how each ended), the settings used, the audio source with
`audio_file` and `audio_offset_ms` (or `"audio": "none"`), `late_frames` (frames whose update advanced the game by more than two 60 Hz frames), `wrong_frames`
(frames known to be wrong, for example a frame that could not be read back and was written black), whether the run
was cut short by `disarm`, and the video file or the reason it failed.

`video.mkv` timestamps are microseconds from the run's first frame.

## Limits

- Game text (choice `options`, entity names) is converted to UTF-8. The few symbols the game draws as icons (the
  element icons) have no Unicode character and come out as U+FFFD.
- `effect` is never reported: every named sequence bootleg sees on an actor is a routine, and visual effects that no
  routine starts (particles on their own) are not detected.
- The Windower 4 addon was run in game once, under a software-rendered display; see `docs/verification.md`.
- `docs/verification.md` lists which timeline fields were checked and how far each can be trusted.
