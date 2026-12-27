# Verification

What was checked, how, and with what result, as the spec's "Verification" section asks. Everything here was run on a
development build made before the first release (its `impl` reads `bootleg-ashita 0.1.0` or `bootleg-windower
0.1.0`) with the retail client under Wine, 1920x1080, near-lossless video unless noted. At the default settings
0.8.0 records the same way; its options `qp`, `audio` and `timeline`, its settings files, unloading and quitting are
covered in "0.8.0 in game" at the end. Runs were checked with `tools/check_run.py`, which validates a run directory
against the spec and its video.

Test events:

- **A**: an NPC conversation in Southern San d'Oria (event 3504): eight messages, a two-row choice, gestures and
  talking loops on the NPC, about 20-35 s depending on the answer.
- **B**: the new-character introduction in Bastok Markets (event 0, then event 7 with no zone change): fifteen actors,
  camera moves, walking actors, dozens of messages, about 4.5 minutes.

## Timeline fields

| Field | How it was checked | Result |
|---|---|---|
| `frame` | Rows contiguous from `run.json`'s `first_frame`; the stamp in the video at index `frame - first_frame` read back (frame 599 at index 92 of a run starting at 507). | Contiguous in every run; stamp matches. |
| `present_us` | Video timestamps read with ffprobe against `present_us` for every frame of every run. | Equal to the microsecond in all runs (A: 781, 694, 1120 frames; B: 7957 frames). |
| `zone` | Against the zone the game showed. | 230 and 235 as expected. |
| `event` id and actor | Against the event start packet (`packets` on the same frame) and the NPC's id. | Match. |
| `event_begin` | The frame on which the client first runs the event's script. The 0x032 packet arrives on the same frame in A. In B, event 7's 0x032 arrives 35-49 frames before its tick 0 (it varies by run): no script instruction runs in between, the client is setting the event up on its actors, and no frame is late. | As specified. |
| `event_end`, `why` | End frame against the last message and the 0x05B packet sent right after; `finished` for every completed event. Player cancels and server cancels were not tested. | `finished` correct; `player` and `server` untested. |
| `event.clock` | Each step against the client's own per-update step. | Matches by construction. Over B: 7737 steps of 2, 43 of 3, 1 of 4. See "Clock" below. |
| `packets` | 0x032 in at the start of A, 0x05B out at its end, against the packets recorded for the conversation. | Present on the expected frames. |
| `starts` / `ends` (clips) | Against the routines in A (event 3504, answer 2). A clip starts on the frame its blend-in begins: for a routine's step, the step's start; for the idle after a gesture, the frame the gesture's last step finishes. | ta00, or00, or20 and dis0 start on the same frame as their routines (tlk0, oro0, oro1, dis0), with `blend_in` 10, 10, 10, 20. tlk0 and or10 start 53 and 72 ticks in, on the frame ta00 and or00 finish. The idle starts on the frame or20 finishes (`blend_in` 10) and the frame dis0 finishes (20). The new pose is fully in 10 or 20 ticks later, when the blend is over. |
| `starts` / `ends` (routines) | Against the gestures in A: a routine starts when the NPC begins it and ends when the NPC returns to its idle (about 47 frames for oro1). In B, every routine start checked for a name. | As specified. In B (11,646 frames), every routine has a name. This includes routines the client runs without the script naming them: `@tl0` and `@tr0` (an actor turning toward another after a look-at command) and `init` / `hwpc` (two-frame routines on bystanders while another actor talks, four of each). |
| `starts` / `ends` (routines the script starts by name) | B's scene sequences (`s000`-`s028`), screen fades (`fdi2`, `fdo2`) and overlay (`ovl1`), against the opcodes that start them and the video. | Reported as `routine` with their whole length, from the update the script starts them to their end, and they hold the gate until then (prompt 7425 until `s005` ends at clock 546, 7112 until `s028` ends). bootleg reports no `effect`: visual effects that no routine starts are not detected. |
| `loops` | Cycle counts of idles and talking loops in A. | Plausible cycle lengths (idle about 47 frames); not checked frame by frame against the video. |
| `length` | Clips that play once: `length` against the frames from their start row to their `finished` row in A. Looping clips: the cycle (idle 93, about 46.5 frames). Routines: `length` against the event clock between their start and end rows, A and B. | Clips: a routine's clip reports its step's duration, start row to `finished` row: ta00 53 vs 54, or00 72 vs 72, or20 96 vs 96, dis0 93 vs 94 (the 1-tick differences are the 2-tick frame grid). Routines cover the whole routine: in A, oro1 96, oro0 184, tlk0 239, dis0 93, ending 98, 186, 242, 96 ticks after they start. In B, 51 of 55 routines with a `length` end 2 or 3 ticks after it (the next frame); fades report 60 or 120 and match the brightness ramps. The other four: two end early because the script replaced them (`@tr0` at 30 of 255, `ten0` at 18 of 53) and two scene sequences ran longer than their length (`s004` 904 vs 780, `s028` 454 vs 421). `init` and `hwpc` have no length (left out). |
| `camera` | B's camera pans and cuts against the rows. A has a fixed camera. | `moving` while the camera moves; `still` otherwise. |
| `moving` | B's walking actors against the video (player and NPCs walking in the introduction); the turns at the start of A from the side against the video. | Listed while they walk or turn (2043 rows in a 7881-frame run of B). In A from 90 degrees, Gondebaud's and the player's turns are listed from clock 2 to 26 and 30, and the video shows Gondebaud turning until about clock 24-28. |
| `fade` | Against B's video brightness (mean luma per frame). | Every detected fade matches a brightness ramp to about a frame: `out` 2558-2618 (90 to 0), `in` 2812-2872 (5 to 79), `out` 7758-7818 (94 to 6), and the introduction's slow `in` over about 300 frames. One `out` (2741-2801) runs while the screen is already black, as the script asks. Fades hold the gate (144 gated frames in B). |
| `dialog.state` | `prompt` against each message waiting for Enter in A and B (chat log timestamps), `showing` against the narration of B's event 0 that closes by itself, `choice` while the choice menu shows. | Match. B's narration (7416-7424) is `showing` for 150, 180 or 210 frames each (5, 6 or 7 s, as each message's text asks) and then `none`; none of it is pressed. |
| `dialog.message` | Message numbers against the order of messages in A (15622, 15624, 15680, 15681, the choice 15628, then 15629 or 15630 depending on the answer). | Consistent and different per message; the choice has its own number. |
| `dialog.options` | Against the choice shown in A. | `["I'd love to.", "I'm not sure it's for me."]`, rows as shown; B's `["Fight monsters!", "Go shopping.", "Find some work."]`. Rows the script hides are left out (not seen in A or B). Text is converted to UTF-8; no choice in A or B has characters outside ASCII, so the conversion is checked by unit tests on choice rows taken from the game's data (German, French, English quotes and symbols, Japanese). |
| `gate`, `held_by` | Against what the video shows moving at each prompt in A; every press checked by `tools/check_run.py`. | All presses in A and B landed exactly `hold` (15) frames after the gate opened; no forced presses in the final runs. |
| `press` | Against the dialog moving on and the branch the choice took: `choices 2` gave the second answer's dialog, a cursor move then the confirm on the press frame. | Correct. |
| `pause` | `choices none`, then `choose 2` 13 s later in A. | 375 `pause` rows with gate `waiting` and stamp `CHOICE`, then the confirm with value 2. |
| `stamp` | Read from video frames; compared with the row's `stamp`. Turning the stamp off changes only the drawn text and the `stamp` field. | Match. |

The stamp is drawn at the top-left corner, 8 px from both edges, about 18 px tall with its box at 1080 lines. The
event dialog appears in the chat log at the bottom of the screen and the choice menu at the bottom-left, so the stamp
stays clear of both; checked on frames of A and B.

## Gate cases

The spec's gate cases are unit tests of the gate and press logic (`tests/gate_tests.cpp`, run by
`tools/build.sh test`), feeding the same observations a 30 fps client would produce:

| Situation | Opens at | Press at |
|---|---|---|
| Nothing running | 0 | 15 |
| A 40-frame (60 Hz) clip started at frame 0 | 20 | 35 |
| Looping clip, 30-frame cycle | 60 | 75 |
| Looping clip, 42-frame cycle | 63 | 78 |
| Looping clip, 180-frame cycle | 90 | 105 |
| Looping idl0 started 300 frames before the prompt | 0 | 15 |
| 40-frame clip plus a camera move ending at frame 35 | 35 | 50 |
| An effect still running at 2 s | 60 | 75 |
| A clip that never ends and never loops | never | 900, forced |

All pass, as do tests for pending routines, a routine holding until it ends, a gate that closes again for something
starting during the hold and reopens (the hold counts again; a fade, an idle restart), a new message during the
hold starting a new gate, `hold N` and `manual` modes, choice answers in order, waiting for `choose N`, a press that
didn't take (repeated after 60 frames), a clip that starts and finishes within one update, an idle restarting after a
step that played the same clip (counted from the restart, and not ended by that step's end on the same frame), and
text that closes by itself (no gate, no press). The turn rule is unit-tested on the drawn headings measured through
Gondebaud's turn (`tests/turn_tests.cpp`), and the message-file lookup and timed-text test on messages from the
game's files (`tests/text_tests.cpp`). The actor tracker itself (`src/win`) has no host tests; its fixes were
checked in game, below.

In game (A, answer 2), the choice opens one frame after the NPC begins a gesture routine; the gate held for the
routine, its clip and the idle that starts when the gesture finishes, and opened 136 frames after the choice
appeared. Each of the five prompts and the choice opened its gate once, and every press came `hold` frames after it.
Re-recorded after these fixes (2026-12-09, load average 9-11): A from 90 degrees, 160 degrees and in
front, and B; `tools/check_run.py` passed on all four, every press `hold` frames after its gate, no late frames.
In A from the side (90 degrees), the NPC's turn plays `idl0` as a 240-tick step; after each later gesture the idle
restarts with its own 93-tick cycle and the gate opens at its second loop end (choice: idle restarts at clock 930, gate
1116; last prompt: 1251, gate 1441), as it does from in front. The player's turn ends in the same way: its idle
restarts once, with its own 128-tick cycle, on the frame the turn's step ends. B's event 0 has no prompt (its text
closes by itself). Of B's 36 prompts and choices (all in event 7), one reopened its gate: the choice 7452, where the NPC's idle restarted after a talking loop eight frames after the gate
opened (that idle is a clip no routine announces, reported with `seen_late`). No forced press.

A run's gate also forgets what it followed when an event ends: an idle that restarted just before event 3504 ended
was never seen again (actors are followed only during events) and held every prompt of the next event until the
30 s timeout. Unit-tested.

## Present intervals, capture on and off

Measured with `/bootleg measure 30` during event A, once not armed and once armed (the same event, the same place),
with other work running on the machine at the same time:

| | Frames | Mean | Median | p95 | Max | Over 50 ms |
|---|---|---|---|---|---|---|
| Capture off | 881 | 34.04 ms | 33.97 ms | 38.69 ms | 50.7 ms | 1 |
| Capture on, quiet machine | 587 | 34.10 ms | 34.01 ms | 41.02 ms | 63.5 ms | 6 |
| Capture on, loaded machine | 746 | 40.19 ms | 34.53 ms | 76.60 ms | 163.6 ms | 105 |
| Capture off (second session) | 733 | 34.07 ms | 33.96 ms | 38.53 ms | 47.4 ms | 0 |
| Capture on, x264 ultrafast (second session) | 681 | 34.08 ms | 34.07 ms | 39.76 ms | 48.6 ms | 0 |

The first three rows used x264 "superfast"; the last two the "ultrafast" preset now used by default. With capture off
the client runs at 29.4 fps (34 ms frames, not 33.3). With capture on and spare CPU, the mean and median don't change
and the tail grows by a millisecond or two. When the machine is loaded, capture costs frames: reading a frame back
holds the render thread 4-8 ms, and the encoder needs CPU (below).

Encoder cost, 300 frames of B at 1080p encoded by ffmpeg (CPU time per 10 s of video, so cores needed at 30 fps):

| Video setting | Cores | Size |
|---|---|---|
| near-lossless, x264 superfast, QP 6 (before) | 2.5 | 29.8 MB/s |
| near-lossless, x264 ultrafast, QP 6 (default now) | 1.0 | 34.1 MB/s |
| lossless, FFV1 | 3.0 | 53.8 MB/s | Late frames show in
`present_us`, in bigger clock steps, and in `run.json`'s `late_frames`; no frame is ever skipped (every run's video has
one frame per row).

Each update corresponds to exactly one presented frame: over 8042 frames of B the client's update counter advanced by
exactly one per frame.

## Clock

The timeline reports the client's own steps. Measured on B (7649 frame pairs, present intervals from the timeline):
the step does not follow the frame's own duration (a step of 3 came with intervals as short as 22.8 ms, a step of 2
with intervals up to 150.9 ms; per-frame rounding matches only 5724 of 7649 steps). It matches the average of the four
frame durations before the frame, in 60 Hz frames, truncated, and never below 2 at 30 fps: 7611 of 7649 steps (99.5%).
A step of 1 never occurs. Nothing is carried, so the clock falls behind present time when frames run long (2.6% over
an earlier recording of B). The client aims at 33.3 ms frames and achieves 34.0 ms (29.4 fps) here.

## Audio

Source: the game's own mixed output, captured in the game process as the client hands it to the audio system
(48 kHz, 2 channels on the test machine), stamped with the time of each hand-over and cut to the run's first frame.
`audio.flac` has the video's length to within a sample (A: 27.218042 s audio, 27.218052 s video).

Offset: measured against a separate recording of the same event (screen capture plus the desktop's audio
sink, assumed in sync with each other). Cross-correlating the two audio tracks gave the mapping between them (their
time = ours + 5.920 s); the frame where the choice window appears gave the mapping between the videos (their time =
ours + 5.955 s). So a sound sits 35 ms later in `audio.flac` than the frame it belongs to. The measurement's
resolution is about one frame (33 ms) and it relies on the reference recording's own sync. `run.json` records
`"audio_offset_ms": 35`.

## Known limits

- A routine's `length` is the length the game data gives it; the script can stop it sooner or hold it longer (two
  scene sequences in B ran 33 and 124 ticks over).
- `effect` is never reported (see `starts` / `ends` above).
- A routine holds the gate until it ends, the sequences the script starts by name included. One that runs to the end
  of its event (not seen in A or B) would hold every prompt during it until the 30 s forced press.
- A turn is `moving` until the drawn heading is within 2 degrees of where the turn ends; the last degrees of the ease
  are not counted.
- The text conversion was not seen on a real choice with accented or Japanese text in game (none in A or B); it is
  unit-tested on such rows from the game's data. The element icons come out as U+FFFD.
- Clips no routine announces (walking, the idle after stopping or after a talking loop) are reported when their
  blend-in is over, with `"seen_late": true` and `blend_in` (16 ticks, 8 frames, for every one in B): the start is
  `blend_in` ticks before the row.
- The idle after a routine's last clip is taken to be the clip the actor looped when first followed; an actor that
  restarts a different idle gets a start that the real one replaces once it shows up.
- `event_end` `why`: `player` and `server` untested.
- Frames right after arming can be late while the encoder starts (listed in `late_frames`).
- The audio offset was measured once, on one event, to about one frame.
- An event already running when bootleg is loaded is not recorded.
- Windower 4 was run only on software-rendered displays: once where the game drew at about 6 fps, and for 0.8.0 under
  Xvfb at 34 ms frames. Under the GPU display the test machine uses, Windower itself crashes the client while
  presenting, with or without bootleg loaded.

## Windower 4

bootleg-windower ran event A in game once (software-rendered display, 1920x1080): the addon loaded from Windower's
startup script, armed, drew the stamp, advanced every prompt, answered the choice with row 2 (`options` filled in),
and wrote the run. `tools/check_run.py` passed: 269 frames, video timestamps equal to `present_us`, every press
`hold` frames after its gate opened, `run.json` naming `bootleg-windower 0.1.0` and the game's audio. Frames took
about 165 ms each there, so every frame is listed as late; the clock stepped 8-12 per frame.

## 0.8.0 in game

Run on 2026-12-11 with the 0.8.0 build, the retail client under Wine at 1920x1080 on a software-rendered display
(Xvfb), against an LSB server: event A, answer 2, settings `qp 20` and `post 1`, otherwise the defaults. Every run
below passed `tools/check_run.py`, with 0 late frames.

| Client | Run | Result |
|---|---|---|
| Ashita v4 | audio and timeline on | 873 frames, every press `hold` frames after its gate, `audio.flac` and `timeline.jsonl` written. |
| Ashita v4 | `timeline off`, disarmed 15 s into the event | 503 frames, `run.json` says `"disarmed": true` and `"timeline": false`; no `timeline.jsonl`. |
| Ashita v4 | `audio off` | 9446 frames (the choice waited for `choose 2`), no `audio.flac`, `run.json` says `"audio": "none"`. |
| Windower 4 | audio and timeline on | 770 frames, every press `hold` frames after its gate. |
| Windower 4 | `timeline off` | 770 frames, no `timeline.jsonl`. |
| Windower 4 | `audio off` | 770 frames, no `audio.flac`, `"audio": "none"`. |

Pre-roll folder: on both clients the `.buffer_*` folder in the output directory was gone within 3 s of every
`disarm`, including the disarm during a run, whose video was written after it.

Unloading and quitting:

| Client | Action | Result |
|---|---|---|
| Ashita v4 | `/unload bootleg`, `/load bootleg`, twice | Unloads and loads each time; the game keeps drawing; settings kept. |
| Ashita v4 | `/shutdown` with bootleg loaded | The client process exits (4 s). |
| Windower 4 | `//lua unload bootleg` right after loading, twice in a row | Unloads each time; the game keeps drawing; `//lua list` shows no addon loaded; settings kept. |
| Windower 4 | `//lua unload bootleg` after three armed runs and a disarm | Unloads; the game keeps drawing. |
| Windower 4 | `/shutdown` with bootleg loaded | The character logs out and the client process exits (7 s). |


## Time and weather

Run on 2026-12-12 against an LSB server, the retail client under Wine at 1920x1080 on a software-rendered display.
Event A (answer 2) on Ashita v4; a second client in the same zone changed the server's weather and time (`!setweather`,
`!addtime`) while the first recorded. The time and weather were read with `debug`, the game's own clock and weather
icon on the compass, and the packet log. Every run passed `tools/check_run.py` with 0 late frames.

| Client | Case | Result |
|---|---|---|
| Ashita v4 | `time 22:00`, `weather rain` | Run of 1622 frames: night lighting, the compass at 22:00 with the rain icon on the first, middle and last frames. `run.json`: `"pin": {"time": "22:00", "weather": "rain"}`. |
| Ashita v4 | `time 05:30`, `weather snow`; during the event the second client set thunder and moved the server's clock an hour | `debug` during the event: 05:30, snow. The server's 0x057 (thunder) reached the plugin during the run and was kept from the client. After `disarm` the client showed thunder and its own running clock (15:25: `!addtime` sends nothing to a client already in the zone; it took the server's clock at its next zone-in). |
| Ashita v4 | `time 20:00`, `weather fog`, `!zone 231` during `post` | Released at the zone-in, and the chat log said so: `"pin": {"time": "20:00", "weather": "fog", "until_frame": 1074, "released": "zone"}`; after the zone the client showed the server's time and weather. The next run (the new zone's event 878) has `"pin": null`. |
| Ashita v4 | `time off`, `weather off` | Run of 1181 frames, `"pin": null`, no hold line in the chat; armed, the second client's `!setweather snow` reached the client and the clock ran. |
| Ashita v4 | `time 03:00` only; `weather gloom` only | Time-only: 03:00 held, the server's rain let through. Weather-only: gloom held against the server's wind, the clock ran (18:45, 18:47). |
| Ashita v4 | `/unload bootleg` while holding gloom | The client showed the server's wind after the unload. |
| Windower 4 | `time 21:00`, `weather snow`, armed in Bastok Markets; another client set rain | Held 21:00 and snow. `disarm`: 02:22 and rain, as the other client showed. |
| Windower 4 | Armed again with the same hold; another client set fog; `//lua unload bootleg` while holding | Held 21:00 and snow against the fog. After the unload: the running clock (03:22) and clouds, which the other client showed too (the server's weather had changed again by then). |

Before the Windower fix in this change, arming with a weather held froze the Windower client: the injected weather
packet came back through the addon's packet handler from inside the stamp's EndScene while the render thread held
bootleg's lock.

## Reloading next to another addon that hooks Direct3D

Run on 2026-12-26 on Windower 4 against an LSB server, the retail client under Wine at 1920x1080 on a
software-rendered display. The other addon is `tests/windower/drawtest`, which hooks Present and BeginScene like
bootleg, draws a green bar from its Present, and counts its calls (`//drawtest`). `tools/build.sh` builds
`drawtest_native.dll` into `build/win/`; copy it and `drawtest.lua` to `Windower\addons\drawtest\`. The hooks' logic is
also unit-tested without the game (`tests/method_hook_tests.cpp`); that is the only test of another addon hooking the
keyboard.

| Build | Action | Result |
|---|---|---|
| 0.8.1 | bootleg, then drawtest loaded; `//lua reload bootleg` | drawtest's bar disappears and its count stops at 351 frames. |
| fixed | The same, then three more reloads in a row | The bar stays and the count goes on; bootleg answers `status`. |
| fixed | `//lua unload bootleg`, then `//lua load bootleg` | drawtest draws throughout; bootleg arms and draws its stamp; 34.0 ms frames as before. |
| fixed | `//lua unload bootleg` while armed, `//lua unload drawtest`, `//lua load bootleg` | The game keeps drawing; bootleg works. |
| fixed | drawtest loaded and unloaded first, then bootleg reloaded twice, unloaded and loaded | The game keeps drawing; bootleg works. |
| fixed | An NPC's event (choice, answer 2) recorded after a reload under drawtest | 585 frames, 0 late; `tools/check_run.py` passes. |
| fixed | drawtest reloaded; bootleg unloaded, then drawtest; drawtest loaded first, then bootleg, and bootleg reloaded | The bar stays and the count goes on; bootleg answers `status`. |
| fixed | `/shutdown` with both loaded | The client process exits (10 s). |
