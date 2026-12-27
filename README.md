# bootleg

Frame-accurate cutscene capture for the retail FINAL FANTASY XI client, as a plugin for Ashita v4 and an addon for
Windower 4. It records events (cutscenes and NPC conversations) frame by frame and advances their dialog for you once
everything on screen has settled. What it records, and how, is defined in [`docs/spec.md`](docs/spec.md); how each
part was checked is in [`docs/verification.md`](docs/verification.md).

For every run it writes:

- `video.mkv`: one video frame per presented frame, every frame a keyframe, with the present times as timestamps;
- `audio.flac`: the game's own sound, cut to the video;
- `timeline.jsonl`: one JSON row per frame (event clock, routines and clips starting, ending and looping on
  the event's actors, camera, scripted movement, dialog state, the advance gate and presses);
- `run.json`: a summary of the run.

A text stamp drawn on each frame repeats the frame number, event, clock, gate flags and what started on that frame,
so the video can be read without the timeline.

bootleg is released under the MIT licence (`LICENSE`). Changes are listed in [`CHANGELOG.md`](CHANGELOG.md).

## Requirements

- The retail client with Ashita v4 (plugin interface 4.30, Ashita 4.3) or Windower 4. bootleg was verified under
  Wine on Linux; see `docs/verification.md` for what was run where.
- `ffmpeg.exe` for Windows, supplied by you (not bundled). It needs libx264 for the default near-lossless video, FFV1
  for lossless video and FLAC for the audio. gyan.dev's "essentials" and "full" builds and BtbN's "gpl" builds have
  all three.
- Disk space: about 35 MB/s at 1080p near-lossless, about 54 MB/s lossless. While armed, the pre-roll buffer (a few
  seconds of encoded video) lives on disk in the output directory, in a hidden `.buffer_*` folder that is deleted
  after `disarm`, once the last run's video is written.
- A spare core: ffmpeg encodes in real time while armed (about one core at 1080p near-lossless, three for lossless).

## Install

Download `bootleg-ashita-<version>.zip` or `bootleg-windower-<version>.zip` from the
[releases](https://github.com/AkadenTK/bootleg/releases), or build them (below).

**Ashita v4.** Unzip into the Ashita directory, so that `bootleg.dll` lands in `plugins\` (this README, the licence
and the changelog go to `docs\bootleg\`). In game:

```
/load bootleg
/bootleg ffmpeg C:\path\to\ffmpeg.exe
```

**Windower 4.** Unzip into the Windower directory, so that `bootleg.lua` and `bootleg_native.dll` land in
`addons\bootleg\`. In game:

```
//lua load bootleg
//bootleg ffmpeg C:\path\to\ffmpeg.exe
```

or add `lua load bootleg` to `Windower\scripts\init.txt`. The addon starts working once the game draws its first frame.

The ffmpeg path is saved, so it is set once. Commands are the same under both: `/bootleg ...` in Ashita,
`//bootleg ...` in Windower.

## Quick start

1. `/bootleg arm`. The client switches to 30 fps and bootleg starts buffering frames.
2. Talk to an NPC or trigger a cutscene. bootleg starts a run when the event starts and advances each message once
   the scene has settled. For a choice, give the answers first with `/bootleg choices 2,1`, or answer when it comes
   up with `/bootleg choose 2`.
3. When the event ends the run continues for `post` seconds (or joins the next event, within `grace` seconds), then
   bootleg writes the run's directory and says so in the chat log.
4. `/bootleg disarm` when you are done. The frame rate goes back to what it was.

## Commands

| Command | What it does |
|---|---|
| `arm` | Start capturing: frames go to the pre-roll buffer, and an event start begins a run. Sets the client to 30 fps while armed and puts the frame rate back on `disarm`. Needs `ffmpeg` set. |
| `disarm` | Stop capturing. A run in progress ends at that frame and its files are written. |
| `status` (or no argument) | Armed or not, mode, current frame, whether a run is in progress and its length, the last event, encoder and read-back statistics, and every option's value. |
| `choices 2,1` | Answers for the next choice menus, in order. Rows are counted from 1 at the top, counting only the rows shown. `choices none` clears them. Kept until bootleg unloads; not saved. |
| `choose N` | Answer the choice that is waiting now (or, if none waits, make N the next answer). |
| `gated`, `manual` | Short for `mode gated` and `mode manual`. |
| `<option> <value>` | Change an option (below) and save it. |
| `measure S` | Record the time between presented frames for S seconds (default 10) and print a summary, armed or not. All intervals go to `measure_<time>.txt` in bootleg's data directory. |
| `debug` | One line of diagnostic state. `debug trace [FILE]` writes a diagnostic line per frame (to `trace_<time>.jsonl` in the data directory by default) until `debug trace off`. |
| `help` | List the commands. |

The data directory is `config\bootleg\` under the Ashita directory, or `addons\bootleg\data\` under Windower's.

## Options

Each option is set with `/bootleg <option> <value>`, which checks the value, applies it and saves it. bootleg stores
them the way each client stores settings:

- **Ashita:** `config\bootleg\bootleg.ini`, section `[settings]`, read and written through Ashita's configuration
  manager.
- **Windower:** `addons\bootleg\data\settings.xml`, under `<global>`, through Windower's `config` library.

Both files are written with the defaults the first time bootleg loads. They can be edited by hand while bootleg is
unloaded. A value bootleg can't read is reported in the chat log and the default used instead.

| Option | Values | Default | What it sets |
|---|---|---|---|
| `mode` | `gated`, `hold N`, `manual` | `gated` | How dialog is advanced. `gated`: press once the gate opens and `hold` has passed. `hold N`: press N frames after each prompt appears, whatever the gate says (N from 0). `manual`: never press. |
| `hold` | frames, 1 or more | `15` | Frames between the gate opening and the press in gated mode (15 frames is 0.5 s). |
| `stamp` | `on`, `off` | `on` | Draw the stamp on the video and write it to the timeline. Nothing else changes. |
| `pre` | seconds, 0 to 600 | `2` | Video kept before an event's first frame. |
| `post` | seconds, 0 to 600 | `2` | Video kept after the last event of a run ends. |
| `grace` | seconds, 0 to 600 | `10` | An event that starts within this time after the previous one ended joins the same run. Long enough to cover a zone change. |
| `out` | directory | `runs` in the data directory | Where run directories go. Quotes around a path with spaces are optional. |
| `ffmpeg` | path to `ffmpeg.exe` | none | The encoder. Required before arming; the file must exist when you set it. |
| `video` | `near`, `lossless` | `near` | `near`: near-lossless H.264 (all-intra, 4:4:4, x264 "ultrafast", quantizer `qp`). `lossless`: FFV1. Every frame is a keyframe either way. |
| `qp` | 0 to 51 | `6` | Quantizer for `near` video: lower is closer to the source and bigger. 0 is lossless H.264. Ignored for `lossless`. |
| `audio` | `on`, `off` | `on` | Capture the game's sound into `audio.flac`. |
| `timeline` | `on`, `off` | `on` | Write `timeline.jsonl`, the per-frame metadata. With `off` a run has only the video, audio and `run.json`; see "Output". |
| `time` | `HH:MM` or `HH` (Vana'diel, `00:00` to `23:59`), `off` | `off` | The Vana'diel time the client shows from `arm` to `disarm`, standing still. `off`: the server's time. See "Time and weather". |
| `weather` | a weather's name or number, `off` | `off` | The weather the client shows from `arm` to `disarm`. Names: `none`, `sunshine`, `clouds`, `fog`, `hot_spell`, `heat_wave`, `rain`, `squall`, `dust_storm`, `sand_storm`, `wind`, `gales`, `snow`, `blizzards`, `thunder`, `thunderstorms`, `auroras`, `stellar_glare`, `gloom`, `darkness` (numbers 0 to 19 in that order). `off`: the server's weather. |

`mode`, `hold` and `stamp` take effect at once. The others are read when you arm; changing them while armed takes
effect at the next `arm` (the chat line says so).

**No frame rate option.** While armed the client always runs at 30 fps. The timeline's format is defined at one game
update per presented frame at 30 fps (`docs/spec.md`, "Frame rate"): `hold`, the 30 s (900-frame) forced press, the
2 s (60-frame) retry, `late_frames` and the header's `fps` all count 30 fps frames. A 60 fps mode is planned for
0.9.0 (`CHANGELOG.md`).

## Behaviour

**Arming and runs.** While armed, every presented frame is captured and numbered from 0 at arming. When an event
starts, a run begins and keeps the `pre` seconds before the event's first frame. When the event ends, the run goes
on: another event starting within `grace` seconds joins it (a zone change between them is fine); otherwise the run
ends `post` seconds after the last event ended. One directory per run, named `<YYYYMMDD>_<HHMMSS>_<first event id>`
(local time of the event start), holds its files. The video is written right after the run ends, from the encoded
buffer, which takes a few seconds per minute of video.

An event already running when bootleg is loaded is not recorded: its start has passed.

**Advancing.** bootleg presses only to advance the running event's message or to answer its choice, and only while an
event runs, and only on a message that waits for the player: text that closes by itself (the narration in Bastok's
introduction) is reported as `showing` and never pressed. It presses Enter through the game's normal keyboard input,
and for a choice first moves the cursor with the arrow keys to the chosen row. No other key is ever pressed.

In gated mode it presses when everything on screen has settled: the routines running on the event's actors (ended;
this includes the scene sequences and fades the script starts by name), their clips (a clip that plays once when it
ends; a looping clip, including an idle that restarts after a gesture, once it has played for at least one cycle and
2 seconds counted from that restart), anything the event has asked for that has not started yet, the camera,
scripted movement (walking, and turning until the actor is within 2 degrees of its new heading), and screen fades. It
waits `hold` frames after the gate opens, then presses. If the gate stays closed for 30 s (900 frames) it presses
anyway and marks the press as forced. A choice with no answer left waits for `choose N`; those frames are marked as a
pause in the timeline. If a press does not move the dialog on, it is repeated after 2 s.

**Frame rate.** While armed the client runs at 30 fps. Reading frames back costs the render thread a few
milliseconds per frame; it is done at the start of the next frame so it does not delay the frame being presented
(see `docs/verification.md` for measurements).

**Audio.** The game's own sound output is captured in the game process while armed and written as `audio.flac` next
to the video, cut to the run's first frame and the video's length. `run.json` names the source and its measured offset
(`audio_offset_ms`: a sound sits about 35 ms later in the audio file than its frame). With `audio off`, or if the
audio can't be captured, `run.json` says `"audio": "none"` (with the reason, when there is one), and the video's
timestamps still let audio recorded elsewhere be aligned.

**Time and weather.** With `time` or `weather` set, `arm` puts the client on that Vana'diel time and weather, so a
scene is recorded under them without GM commands on the server, and holds them until `disarm`: the clock stands still
at the time given (in the same Vana'diel day), and weather updates the server sends meanwhile are kept from the client.
Nothing is sent to the server, and other players see the server's time and weather as usual. The chat log says what is
held at `arm` and when it is released. On release the client goes back to the server's time, as the clock has kept
running, and to the server's weather, the last one it sent during the hold included. Zoning releases the hold too:
the new zone's time and weather come from the server, and the rest of the arming records under them (`arm` again to
hold them again). Unloading bootleg releases it as `disarm` does. The held weather reaches the client as a packet, a fraction of a
second after `arm`, so a run whose pre-roll starts that early can show the server's weather on its first frames. `status` shows what is being held. With both options
`off` (the default) bootleg doesn't touch the time or the weather.

The client's time comes from the server only when it enters a zone, so `!addtime` on the server or a second client
changing the time doesn't reach a client already in the zone, held or not; a weather change does reach it unless the
weather is held.

## Output

`timeline.jsonl` starts with a header line, then has one row per frame, as the spec's "Timeline" section describes.
Fields that would be empty are left out. Frame numbers count from arming, so a run's first row is usually not frame 0;
the video's frame index is `frame - first_frame`.

`run.json` holds:

| Field | Meaning |
|---|---|
| `impl` | Implementation and version: `bootleg-ashita 0.8.1` or `bootleg-windower 0.8.1`. |
| `spec` | Spec version (0). |
| `width`, `height` | The back buffer's size, which is the video's. |
| `first_frame`, `frame_count` | Frame number of the run's first frame (counted from arming) and the number of frames. |
| `events` | Each event of the run: `id`, `actor` (the server id of the entity that owns it), `begin_frame`, and `end_frame` with `why` (`finished`, `server`, `player`) once it ended. |
| `settings` | The options the run was recorded with: `mode`, `hold`, `stamp`, `pre`, `post`, `grace`, `video`, `qp`, `audio`, `timeline`, and `choices` (the answers given this session). |
| `pin` | The Vana'diel time and weather held during the run: `{"time": "18:00", "weather": "rain"}`, with `null` for the one not held; `null` when neither was. If the hold ended during the run (a zone change), `until_frame` is the first frame recorded without it and `released` says why (`zone`). |
| `audio`, `audio_file`, `audio_offset_ms` | The audio source (`game output, 48000 Hz, 2 channels`), its file and offset; or `"audio": "none"` and a null offset. |
| `late_frames` | Frames whose update advanced the game by more than two 60 Hz frames (the frame took longer than 1/30 s). |
| `wrong_frames` | Frames known to be wrong, with the reason (a frame that could not be read back is written black). |
| `disarmed` | True when `disarm` cut the run short. |
| `video` or `video_error` | `video.mkv`, or why the video could not be written. |

`video.mkv` timestamps are microseconds from the run's first frame, equal to the timeline's `present_us`.

With `timeline off`, a run has no `timeline.jsonl` and `run.json` says `"timeline": false` under `settings`. Every
other field of `run.json` is still filled in: bootleg follows events, the gate and presses the same way, it just
doesn't write the rows. The stamp (if on) is still drawn on the video. `tools/check_run.py` checks only the video for
such a run.

## Using the recordings

This section is for anyone archiving or studying cutscenes with bootleg.

**What a run is.** One run covers one event, or several that follow each other closely (a cutscene that zones you
and continues). It starts `pre` seconds before the event's first script tick and ends `post` seconds after the last
event ends. Everything outside events (walking around, menus, combat) is never recorded.

**What is exact.** Every frame the game presented is in the video, once, in order, with no frame dropped or
duplicated, at the time it was presented (`present_us`, to the microsecond). A frame that could not be read back is
black and listed in `run.json`'s `wrong_frames`. The game runs at 30 fps while armed but
frames are not perfectly even (34 ms is typical under Wine), so the video has a variable frame rate. With the default
`video near`, the picture is H.264 at quantizer 6 in full 4:4:4 colour; `video lossless` keeps every pixel.

**Frames and rows.** Video frame `i` is timeline row `first_frame + i`. The timeline's `event.clock` counts the game's
own 60 Hz ticks since the event's first script instruction, so two recordings of the same event line up on `clock`
even when their frame timing differs.

**Useful commands** (ffmpeg and jq on any system):

```bash
# Check a run: frame numbering, timestamps, presses, video against timeline (needs Python 3.10+ and ffprobe).
tools/check_run.py RUN_DIR

# One frame as PNG: video index 92 is timeline frame first_frame + 92.
ffmpeg -i video.mkv -vf "select=eq(n\,92)" -frames:v 1 frame.png

# A shareable MP4 with the audio lined up (audio.flac runs 35 ms behind the video, so start it 35 ms earlier).
ffmpeg -i video.mkv -itsoffset -0.035 -i audio.flac -map 0:v -map 1:a \
  -c:v libx264 -crf 16 -pix_fmt yuv420p -c:a aac -b:a 192k -movflags +faststart out.mp4

# Every routine started, with the frame and the event clock.
jq -c 'select(.starts) | {frame, clock: .event.clock,
  routines: [.starts[] | select(.kind == "routine") | "\(.name) on \(.entity_name // .entity)"]}
  | select(.routines | length > 0)' timeline.jsonl

# The frames where a message was waiting for the player, and each press.
jq -c 'select(.press or .dialog.state == "choice") | {frame, dialog, press}' timeline.jsonl
```

**Before sharing.** The timeline's `entity_name` fields and the stamp name the actors in the scene, your own
character among them, and the stamp is drawn into the video. Set `stamp off` and remove `entity_name` from the
timeline if your character's name should not be published. The run directory's name holds the local date and time.

**What to keep.** `video.mkv`, `audio.flac`, `timeline.jsonl` and `run.json` together. The timeline is small (a few
hundred KB per minute); the video is about 2 GB per minute at the defaults.

## Limits

- Game text (choice `options`, entity names) is converted to UTF-8. The few symbols the game draws as icons (the
  element icons) have no Unicode character and come out as U+FFFD.
- `effect` is never reported: every named sequence bootleg sees on an actor is a routine, and visual effects that no
  routine starts (particles on their own) are not detected.
- The Windower 4 addon was run in game only on software-rendered displays; see `docs/verification.md`.
- Windower: to replace `bootleg_native.dll` with another version, restart the game if another addon that hooks
  Direct3D or the keyboard was loaded after bootleg. The old one stays in memory until then.
- `docs/verification.md` lists which timeline fields were checked and how far each can be trusted.

## Building from source

bootleg cross-compiles to 32-bit Windows DLLs on Linux (or WSL) with clang-cl and lld-link, against Microsoft's
MSVC CRT and Windows SDK (downloaded by [xwin](https://github.com/Jake-Shadle/xwin)) and Ashita v4's plugin SDK. The
Windower module uses the Direct3D 8 and DirectInput libraries that come with Ashita's SDK, so one build makes both.

You need: clang, lld and llvm 19 or newer (`clang-cl`, `lld-link`, `llvm-lib`, `llvm-rc`), cmake 3.20+, ninja, git,
curl. On Ubuntu 24.04: `sudo apt install clang-20 lld-20 llvm-20 cmake ninja-build` and put `/usr/lib/llvm-20/bin`
on `PATH`.

```bash
git clone https://github.com/AkadenTK/bootleg.git && cd bootleg
tools/fetch-deps.sh --accept-microsoft-license   # local/xwin-x86 and local/ashita; writes local/build.env
tools/build.sh                                   # build/win/bootleg.dll and build/win/bootleg_native.dll
tools/build.sh test                              # the core's unit tests on this machine (needs a host C++20 compiler)
tools/build.sh package                           # dist/bootleg-ashita-<version>.zip, dist/bootleg-windower-<version>.zip
```

`tools/fetch-deps.sh` downloads the MSVC CRT and Windows SDK from Microsoft; the flag says you accept
[Microsoft's license](https://go.microsoft.com/fwlink/?LinkId=2086102) for them. It also fetches Ashita's SDK at the
commit bootleg is built against. If you already have both, set `XWIN_DIR` and `ASHITA_SDK` in the environment or in
`local/build.env` instead. The DLLs link the C runtime statically, so nothing else needs installing in the game.

`tools/lint.sh` checks formatting and lint for C++ (clang-format 19), Lua (stylua, selene), Python (ruff) and shell
(shellcheck); `tools/lint.sh fix` rewrites what a formatter can. CI runs the lint, the unit tests and the package
build on every push (`.github/workflows/ci.yml`).

Versions, the changelog and how to cut a release: [`docs/RELEASING.md`](docs/RELEASING.md). How bootleg reads the
client: [`docs/INTERNALS.md`](docs/INTERNALS.md).
