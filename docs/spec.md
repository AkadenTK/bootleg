# Cutscene capture: shared spec

Version 0 (draft, 2026-12-08; clarified the same day: frame numbering, clock steps, choice numbers, video default,
routines and clips; clock steps as measured on retail; when a clip starts and ends; bootleg's spec notes: the gate
closes again for anything that starts before the press, retries, timeout in frames, lengths, text).

This spec says what a Final Fantasy XI client, or a plugin running inside one, does to record an event (a cutscene
or an NPC conversation) frame by frame. It covers the video, a timeline with one row per frame, a text stamp drawn
on each frame, and an advance that presses for the player only once everything on screen has settled. Two
implementations are planned, one inside a custom client and one as a plugin for the retail client, and they must
produce files a single tool can compare frame by frame. Anything this spec leaves open, an implementation decides and
documents.

The spec says only what an implementation produces and how it behaves. It says nothing about how a client stores
anything internally.

## Terms

- **Event.** One run of an event script, from the first frame the client executes it to the frame it ends (finished,
  cancelled by the server, or cancelled by the player). The server starts it with an event packet (0x032, 0x033 or
  0x034).
- **Event clock.** 60 Hz frames since the event's first script tick. Tick 0 is the first frame on which the client
  executes the event's script. Script waits count 60 Hz frames, so at 30 fps the clock normally moves by 2 per frame.
  The clock is what the client's script timing actually counted, not a number derived from the frame count. When the
  two drift apart, the timeline must show it.
- **Frame.** One presented frame. Frame numbers start at 0 when capture is armed and never reset while it stays
  armed, so pre-roll frames already carry their final number. A run's first frame is therefore usually not 0:
  `run.json` records it as `first_frame`, and a frame's index in `video.mkv` is `frame - first_frame`.
- **Event actor.** An entity the running event names, plus the player.
- **Routine.** A named sequence the event script or the server starts on an entity (`tlk0`, `oro1`, `dis0`,
  `kesu`): the four-character name the script or packet asks for. It may play clips, effects and sounds. It starts when
  the entity begins it and ends when it finishes (for a gesture, when the entity returns to its idle). Reported by
  that name, exactly as spelled, case included.
- **Clip.** A body animation from the DATs that plays on an entity's skeleton (`idl0`, `or20`, `tlk0`'s clips).
  A clip made of one DAT motion per skeleton part (`or20`, `or21`, `or22`) is one clip, reported by its part-0 name
  (`or20`). Clips start either from a routine or by themselves (an idle restarting after a gesture).
  A clip **starts** on the first frame it moves the body: the frame its blend-in begins, which for a routine's step is
  the step's own start. Its clip time also starts there. It **ends** `finished` on the frame its step's duration is
  reached (a step that plays its whole length is `finished` even when the next step takes over on the same frame),
  `replaced` when something takes over before that, `stopped` when it's stopped. The clip that follows a gesture (the
  idle) starts on the frame its blend from the gesture begins. `blend_in` gives the blend-in in 60 Hz frames when the
  DAT gives one.
  A client that can only see a clip once its blend-in is over (clips no routine announces: walking when an actor
  starts moving, the idle after stopping) reports it on the frame it sees it, with `"seen_late": true` and its
  `blend_in`; tools place its start `blend_in` ticks earlier.
- **Effect.** A visual effect started on an entity (particles, colour changes, model effects), by its four-character
  DAT name.
- **Looping clip.** A clip that restarts from its first frame by itself until something replaces or stops it.

## Frame rate

While capture is on, the client presents at **30 fps** and runs **one game update per presented frame**. Everything
that starts or ends during an update belongs to the frame that update produces. Each update advances the game by a
whole number of 60 Hz frames, the way the retail client was measured to do it (7,649 updates of a 4.5-minute event,
reproduced to 99.5%; the misses are one-step differences where the clock reading and the present timestamp disagree):

- the step is the mean of the **four previous** frame durations (the ones ending at the previous present; the frame
  being stepped is not included), times 60, truncated toward zero;
- it is never less than 2 at 30 fps (a step of 1 was never seen);
- nothing is carried, so the game clock falls behind real time whenever frames run long (2.6% on one recording);
- one long frame raises the step for the next four frames: a 200 ms hitch gives about four steps of 4.

The client targets a 2/60 s (33.3 ms) frame and overshoots it by up to about 1 ms; retail under Wine on the test
machine achieves 34.0 ms (29.4 fps). When a frame takes longer, it still holds one update; the delay shows up in the
present times and in later clock steps, not as a skipped frame. Everything the event drives (script, routines, clips, camera, fades, effects) runs on that same clock.

The rate is fixed, not a setting, because the rest of this spec counts in 30 fps frames: the header's `fps`, the
`hold` and `hold N` modes, the 900-frame forced press, the 60-frame retry, and late frames (a step above 2). A 60 fps
recording would need those counted in game ticks or scaled by the rate, and a spec version that allows it.

## Recording

**Arming.** While armed, the client captures every frame into a rolling buffer that holds at least `pre` seconds,
kept outside the game process's own memory where that memory is limited. An event start begins a **run**. The run
keeps the `pre` seconds before the event's tick 0.

**Chained events.** After an event ends, the run continues. If another event starts within `grace` seconds (default
10 s, long enough to cover a zone change), it joins the same run. Otherwise the run ends `post` seconds after the last
event's end. `pre` and `post` default to 2 s.

**Output.** One directory per run, named `<YYYYMMDD>_<HHMMSS>_<first event id>`, holding:

| File | Contents |
|---|---|
| `video.mkv` | Every frame a keyframe. By default near-lossless H.264 (all-intra, QP 6, yuv444p where the encoder allows it); a setting switches to lossless (FFV1, or H.264 lossless with keyint 1). Lossless 1080p runs about 50 MB/s. One video frame per presented frame, at the back buffer's size. Container timestamps are present times relative to the run's first frame. |
| audio | The client's own audio in sync, muxed into `video.mkv` or written as `audio.flac` next to it. An implementation that cannot capture audio records that in `run.json` (`"audio": "none"`). The present times let a tool add audio recorded elsewhere. |
| `timeline.jsonl` | One JSON object per line: a header, then one row per frame (below). |
| `run.json` | Written at the end: implementation name and version, spec version, back buffer size, `first_frame`, frame count, events in the run, settings used, the Vana'diel time and weather the implementation held during the run (if any), audio source and its measured offset, and any frames the implementation knows are wrong or late. |

Encoding may happen in an external program (`ffmpeg`, path set by the user). Implementations must not change frame
pacing by reading frames back: read back asynchronously, and report in their verification document the present
intervals of one event with capture on and off.

## Timeline

The first line is a header:

```json
{"type": "header", "spec": 0, "impl": "<name> <version>", "fps": 30, "width": 1920, "height": 1080}
```

Every frame after that has one row. Fields that would be empty are left out.

```json
{"frame": 344, "present_us": 11466666, "zone": 230,
 "event": {"id": 615, "actor": "0x010E7001", "clock": 132},
 "packets": [{"dir": "in", "id": "0x034"}],
 "starts": [{"entity": "0x010E7001", "entity_name": "Nonterene", "kind": "routine", "name": "oro1", "length": 96},
            {"entity": "0x010E7001", "entity_name": "Nonterene", "kind": "clip", "name": "or20", "routine": "oro1",
             "loops": false, "length": 86}],
 "ends": [{"entity": "0x010E7001", "kind": "routine", "name": "kesu", "why": "finished"}],
 "loops": [{"entity": "0x0000000E", "name": "idl0", "count": 3}],
 "camera": "moving", "moving": ["0x010E7001"], "fade": "out",
 "dialog": {"state": "prompt", "message": 6833},
 "gate": {"state": "closed", "held_by": ["routine 0x010E7001 oro1", "clip 0x010E7001 or20", "camera"]},
 "press": {"kind": "advance", "forced": false},
 "stamp": "F000344 E0615 c00132 | tlk0>Nonterene"}
```

| Field | Required | Meaning |
|---|---|---|
| `frame` | yes | Frame number. |
| `present_us` | yes | Microseconds from the run's first present to this one. |
| `zone` | yes | Zone id. |
| `event` | while an event runs | Event id, the entity that owns it (server id, hex), and the event clock. |
| `event_begin` / `event_end` | on those frames | `{"id": 615}`; `event_end` adds `"why": "finished" \| "server" \| "player"`. |
| `packets` | when any | Event packets that arrived during this frame's update: 0x032-0x034 in, 0x05B and 0x05C out. |
| `starts` | when any | Routines, clips and effects that started on this frame on any event actor: `kind` (`routine`, `clip`, `effect`), `name`, the entity and its name. A clip names the `routine` that played it, if any, says whether it `loops`, and gives its `blend_in`. `length` is in 60 Hz frames when the DAT gives it: for a routine or effect, the whole of it; for a routine's clip, its step's duration (one cycle for a looping step); for an idle or another clip no routine started, its cycle. A routine the script didn't start by name (an actor turning after a look-at, short routines on bystanders) is still reported, by the game's own name for it. |
| `ends` | when any | Same, for ones that ended, with `why`: `finished`, `replaced` or `stopped`. |
| `loops` | when any | A looping clip finished a cycle on this frame; `count` is the cycles completed since it started. |
| `camera` | while an event runs | `"moving"` while the event moves the camera, `"still"` otherwise. |
| `moving` | when any | Entities walking or turning toward a point the event set. |
| `fade` | when any | `"out"` or `"in"` while a screen fade runs. |
| `dialog` | while an event runs | `state`: `none`, `showing` (shown, no prompt), `prompt` (fully shown, waiting for the player), `choice` (a choice menu is open). `message`: the message number, when known. `options`: the choice rows' text, when known. `showing` is optional: a client that shows event text whole reports a message that closes by itself as `none`, and comparisons treat `showing` and `none` alike. |
| `gate` | while `dialog.state` is `prompt` or `choice`, and on the press row | `closed` (with `held_by`), `open`, or `waiting` (choice open and no answer left). The press row keeps `gate` even when the press closes the prompt in the same frame. |
| `press` | on the frame of a press | `kind`: `advance` or `choice` (with `"value": N`); `forced` when the timeout pressed it. For a choice this is the frame of the confirming press; cursor moves before it are not presses. |
| `pause` | while waiting | `{"reason": "choice"}` on every frame spent waiting for an outside answer, so tools can skip that span. |
| `stamp` | when the stamp is on | The exact stamp text drawn on this frame. |

## The advance gate

The gate is checked on every frame where the dialog is in `prompt` or `choice` state. Messages that close by
themselves are never pressed.

The gate is **open** when every one of these is settled:

1. **Routines and clips on event actors.** A routine is settled when it ends. A clip that does not loop is settled
   when it ends. A looping clip, including an idle the client restarts by itself after a gesture, is settled at
   the first loop end at or after max(one full cycle, 2 s) from its start: a 3 s loop after one cycle, a 0.5 s loop
   after four, a 0.7 s loop after three (2.1 s). An idle loop that started long ago is therefore already settled.
2. **Effects** started during the event: ended, or running for 2 s.
   A routine or effect the event has asked for but that hasn't started yet holds the gate as pending.
3. **Camera**: `still`.
4. **Scripted movement**: no entity in `moving`.
5. **Fades**: none running.

**Hold, then press.** On the frame the gate opens, the row has `"gate": {"state": "open"}` and the stamp shows `GATE`
(on every frame the gate is open). The client waits `hold` frames (default 15, at least 1) and presses on the next
frame. If anything starts before the press (an effect, a routine, an idle restart), the gate closes again and holds
for it under the rules above; when it reopens, the hold starts over. A press that doesn't take (the same prompt is
still waiting 60 frames later) is repeated. For a choice, cursor moves happen during the hold, and the confirm waits
until the cursor is on the chosen row, through the same input handling a real
key press goes through. The stamp shows `ADV`. For a choice, the client selects the next answer from the `choices`
list and confirms it, the same way. Choice numbers count the rows as shown, from 1 at the top; rows the script hides
are not counted. With no answer left, the gate state is `waiting`, the stamp shows `CHOICE`, and
the client waits for a `choose N` command, marking `pause` on each frame.

**Timeout.** If the gate stays closed for 900 frames from the frame the prompt appears, the client presses anyway, with `"forced": true`, and the stamp shows
`FORCED`. The row's `held_by` names what never settled. A choice whose gate is `waiting` (no answer left) is never
forced; it waits for `choose N`. `choose N` sent while no choice waits becomes the next answer.

**Modes:**

- `gated` (default): as above.
- `hold N`: press N frames after the prompt appears, ignoring the gate. The gate is still computed and stamped.
- `manual`: never press. The gate is still computed and stamped.

### Gate cases

| Situation (all at 30 fps, prompt shown at frame 0) | Gate opens at frame |
|---|---|
| Nothing running | 0 |
| A 40-frame (60 Hz) clip started at frame 0 | 20 |
| A looping clip with a 30-frame (60 Hz) cycle started at frame 0 | 60 (2 s, four cycles) |
| A looping clip with a 42-frame (60 Hz) cycle started at frame 0 | 63 (2.1 s, three cycles) |
| A looping clip with a 180-frame (60 Hz) cycle started at frame 0 | 90 (one cycle, 3 s) |
| A looping `idl0` started 300 frames before the prompt | 0 |
| A 40-frame clip, plus a camera move ending at frame 35 | 35 |
| An effect still running at 2 s | 60 |
| A clip that never ends and never loops | none: forced press at frame 900 |

With the default hold of 15 frames, each press happens 15 frames after the "opens at" frame.

## The stamp

A single line of text drawn last on every frame of a run (above the game, its fades and its UI), in the top-left
corner, 8 px from both edges, at a height of 14 px for a 1080-line frame (scaled with the frame height), white on a
black box. Implementations check, and say in their verification document, that the stamp stays clear of the event
dialog box.

```
F000344 E0615 c00132 | GATE | tlk0>Nonterene kesu>Player +2
```

- `F` frame number, `E` event id, `c` event clock (`E----` and `c----` outside an event).
- Flags in this order, when set, after one `| ` and separated by spaces: `GATE`, `ADV`, `CHOICE`, `FORCED`. `ADV` marks
  any press, a choice's confirm included.
- Up to three starts of this frame as `name>entity name`, routines first, then clips that no routine started (an
  idle restarting), then `+N` for the rest.

The stamp has an on/off setting. Turning it off changes nothing else: the timeline and the video stay frame for frame
the same.

## Settings and commands

Names are up to each implementation. Each needs a way to:

- arm and disarm capture;
- set the mode (`gated`, `hold N`, `manual`) and `hold`;
- give the choice answers in order (`2,1`) and answer a waiting choice (`choose N`);
- turn the stamp on or off;
- set `pre`, `post` and `grace`;
- set the output directory and the encoder's path, and choose near-lossless (default) or lossless video;
- report status: armed, run in progress, frames written, last event.

## Text

Text fields (`options`, `entity_name`) are UTF-8, converted from the client's own encoding, accented letters and
Japanese included.

## Limits

An implementation sends input to the game only to advance the running event's message or answer its choice, and only
while an event runs. It does not move, target, chat, use items or press other keys.

## Verification

Each implementation publishes a verification document that covers:

- how each timeline field was checked against what the game shows;
- the gate cases above;
- present intervals with capture on and off for one event;
- the audio source and its measured offset;
- known limits.
