# Verification

What was checked, how, and with what result, as the spec's "Verification" section asks. Everything here was run on
bootleg-ashita 0.1.0 with the retail client under Wine, 1920x1080, near-lossless video unless
noted. Runs were checked with `tools/check_run.py`, which validates a run directory against the spec and its video.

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
| `event_begin` | The frame on which the client first runs the event's script. The 0x032 packet arrives on the same frame in A. | As specified. |
| `event_end`, `why` | End frame against the last message and the 0x05B packet sent right after; `finished` for every completed event. Player cancels and server cancels were not tested. | `finished` correct; `player` and `server` untested. |
| `event.clock` | Each step against the client's own per-update step. | Matches by construction. Over B: 7737 steps of 2, 43 of 3, 1 of 4. See "Clock" below. |
| `packets` | 0x032 in at the start of A, 0x05B out at its end, against the packets recorded for the conversation. | Present on the expected frames. |
| `starts` / `ends` (clips) | Against the video: the NPC's gestures and idles in A. A clip's start frame is the frame the client switches to it; the pose blends over the next frames and visibly changes by the second frame (checked frame by frame for or00). One-shot clips end `finished` on their last frame and are followed by an idle restart (a clip with no `routine`); a clip replaced first ends `replaced`. | The sequence of clips matches the NPC's gestures in A (ta00, tlk0, or00, or10, or20, idl0, dis0, tb00-tb20, pas0); frame-exact only checked for or00. |
| `starts` / `ends` (routines) | Against the gestures in A: a routine starts when the NPC begins it and ends when the NPC returns to its idle (about 47 frames for oro1). | As specified. Two routines started on one actor in the same frame would share a name (not seen). |
| `loops` | Cycle counts of idles and talking loops in A. | Plausible cycle lengths (idle about 47 frames); not checked frame by frame against the video. |
| `length` | Not written. | Limit. |
| `camera` | B's camera pans and cuts against the rows. A has a fixed camera. | `moving` while the camera moves; `still` otherwise. |
| `moving` | B's walking actors against the video (player and NPCs walking in the introduction). | Listed while they walk or turn (1913 rows in a 22843-frame run of B). An earlier build read the wrong position and listed nothing. |
| `fade` | Not detected. | Limit: never written. |
| `dialog.state` | `prompt` against each message waiting for Enter in A and B (chat log timestamps), `choice` while the choice menu shows. | Match. `showing` is never reported (see `docs/spec-notes.md`). |
| `dialog.message` | Message numbers against the order of messages in A (15622, 15624, 15680, 15681, then 15629 or 15630 depending on the answer). | Consistent and different per message. |
| `dialog.options` | Not written. | Limit. |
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

All pass, as do tests for pending routines, a routine holding until it ends, a gate that reopens (the hold counts
again), `hold N` and `manual` modes, choice answers in order, waiting for `choose N`, a press that didn't take
(repeated after 60 frames), and a clip that starts and finishes within one update.

In game (A), the choice opens one frame after the NPC begins a gesture routine; the gate held for the routine, its
clip and the idle that restarts after it, and opened 136 frames after the choice appeared.

## Present intervals, capture on and off

Measured with `/bootleg measure 30` during event A, once not armed and once armed (the same event, the same place),
with other work running on the machine at the same time:

| | Frames | Mean | Median | p95 | Max | Over 50 ms |
|---|---|---|---|---|---|---|
| Capture off | 881 | 34.04 ms | 33.97 ms | 38.69 ms | 50.7 ms | 1 |
| Capture on, quiet machine | 587 | 34.10 ms | 34.01 ms | 41.02 ms | 63.5 ms | 6 |
| Capture on, loaded machine | 746 | 40.19 ms | 34.53 ms | 76.60 ms | 163.6 ms | 105 |

With capture off the client runs at 29.4 fps (34 ms frames, not 33.3). With capture on and spare CPU, the mean and
median don't change and the tail grows by a few milliseconds. When the machine is loaded, capture costs frames: reading
a frame back holds the render thread 4-8 ms, and the encoder needs about three cores for 1080p. Late frames show in
`present_us`, in bigger clock steps, and in `run.json`'s `late_frames`; no frame is ever skipped (every run's video has
one frame per row).

Each update corresponds to exactly one presented frame: over 8042 frames of B the client's update counter advanced by
exactly one per frame.

## Clock

The client rounds each frame's duration to whole 60 Hz frames: an on-time frame steps 2, a late one 3 or more. It does
not carry the remainder, so its clock falls behind present time by about 2.6% (B: steps summed to 16197 while present
time covered 16626 60 Hz frames). The timeline reports the client's own steps.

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

- No screen fade detection (`fade` is never written).
- Effects are reported as routines.
- No `length` for routines and clips; no `options` for choices.
- `event_end` `why`: `player` and `server` untested.
- Frames right after arming can be late while the encoder starts (listed in `late_frames`).
- The audio offset was measured once, on one event, to about one frame.
- An event already running when bootleg is loaded is not recorded.
- Windower 4: the addon and its native module build, and Windower 4 installs and logs a test character in on the
  test machine, but the client exits after login in that setup, so the addon has not run in game.
