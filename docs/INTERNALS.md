# Internals

How bootleg reads the retail client and drives its capture. This file holds everything about the game's internals;
`README.md` and `docs/verification.md` deliberately don't.

All addresses below are found at load time by byte signatures in `FFXiMain.dll`'s code section
(`src/win/client.cpp`), written for bootleg from the client's own code. Offsets were measured on the client current
in December 2026. When a signature isn't found, `/bootleg debug` and the load message name it and bootleg refuses to
follow events instead of reading the wrong memory.

## Layout of the code

- `src/core/`: plain C++, no Windows. Settings and commands, the gate and the press logic (`gate.cpp`), when an actor counts as turning
  (`turn.cpp`), timed text and the message-file lookup (`text.cpp`), the stamp,
  timeline rows, runs (`recorder.cpp`), the per-frame glue (`session.cpp`), the Vana'diel clock arithmetic, the weather
  packet and the gate that keeps the server's weather out while it is held (`pin.cpp`), and Matroska writing, indexing and remuxing
  (`mkv.cpp`). Unit-tested on the build host (`tools/build.sh test`).
- `src/win/`: Windows and client code shared by both hosts. `host.cpp` is the per-frame pipeline and commands;
  `game.cpp` builds each frame's observation; `actors.cpp` follows event actors; `client.cpp` finds addresses and
  hooks the event VM; `capture.cpp` reads frames back; `stamp_draw.cpp` draws the stamp; `encoder.cpp` runs ffmpeg.
- `src/ashita/plugin.cpp`: the Ashita v4 adapter. It forwards Present, BeginScene, packets, commands and the keyboard
  state callback, and stores the settings in `config\bootleg\bootleg.ini` through Ashita's configuration manager.
- `src/windower/`: the Windower 4 adapter (below).

## Reading memory safely

Ashita installs a vectored exception handler, which sees an access violation before any `__try` in a plugin and
unloads the plugin. Reads of memory that can be freed under bootleg (entities, motion queues, tasks) therefore go
through `ReadProcessMemory` on the current process, which returns failure instead of faulting (`client::read_bytes`).

## Timing object

Signature `8B 44 24 04 8B 0D ?? ?? ?? ?? 81 EC 00 01 00 00 3B C1 74 21 8B 0D` is the function that sets the frame
rate divisor; the second `mov ecx, [imm32]` (+0x16) loads the address of a pointer to the timing object.

| Offset | Type | Meaning |
|---|---|---|
| +0x28 | float | 60 Hz frames this update advanced the game by (a whole number: 2.0 at 30 fps). Script waits subtract this. |
| +0x2C | float | The unrounded measure of the last frame in 60 Hz frames (2.04-2.16 at 30 fps here). |
| +0x30 | u32 | Frame rate divisor: 1 = 60 fps, 2 = 30 fps. bootleg writes 2 while armed and restores the old value. |
| +0x34 | u32 | Updates since start: advances by exactly 1 per presented frame (checked over thousands of frames). |

The client's "frame delay" function (used by the wait opcodes) returns +0x28, clamped to at least 1.0. The event
clock is the sum of +0x28 over the updates since tick 0.

How the client sets +0x28 each update (its main loop, which also limits the frame rate): it reads its timer and,
while the time since the last update is under divisor/60 s, sleeps 1 ms and reads again; the measured time in 60 Hz
frames goes into a ring of the last four; +0x28 = floor(average of the four), raised to at least the divisor and
capped at 20; +0x2C = that average before truncating (capped at 20). A separate pair (+0x38 whole frames, +0x3C the
fraction) does carry the remainder, but the scripts don't use it. The 1 ms sleep explains the 34.0 ms achieved frame.

## Events

The event-start packet handlers (0x032, 0x033, 0x034) store the event's zone, id and owner in globals and set an
"event active" byte. Signatures:

- `66 8B 46 0A 83 C4 14 66 A3 [zone] 66 8B 4E 0C 66 89 0D [id] 8B 56 04 89 15 [owner] 66 8B 46 08 66 A3` (0x032
  handler): event zone (u16), event id (u16), owner server id (u32).
- `8B 74 24 14 C6 05 [active] 01 83 C4 04` (0x034 handler): the active byte. It returns to 0 in the event teardown.
- The current zone: signature `8B 0D [zone object] 85 C9 75 03 32 C0 C3 33 C0 66 8B 81 [offset]`, a u16 inside the
  zone object.

Each entity running event script owns an event VM block (entity +0xD4). Its layout is documented by atom0s's XiEvents
(see Sources): +0x04 server id, +0x256 execution pointer, +0x258 current request stack, +0x25A yield flag.

**Opcode hook.** The VM executes every opcode through one dispatcher, `ExecOpcode(this = VM block, short opcode)`,
found by `0F BF 44 24 04 3D DA 00 00 00 0F 87` (0xDB opcodes). bootleg replaces its first instruction
(`movsx eax, word ptr [esp+4]`, 5 bytes) with a jump to a stub that saves registers, calls `on_opcode(vm, opcode)`,
restores them, runs the replaced instruction and jumps back. The hook is removed on unload (from the game thread, or
under Windower while the game thread waits for the addon's unload, so nothing is inside the stub). `on_opcode` records
the VM, its owner, the opcode and the execution pointer, and:

- for message opcodes 0x1D and 0x48 (operand 1), the open-choice opcode 0x24 (operand 1, the message holding the
  choice's title and rows; operand 3 is the default row and operand 5 the hidden-row mask), 0x2B and 0x49 (operand 5), 0xB0 (operand 10): the message number,
  read through the client's operand reader (found by following the call in the 0x1D handler,
  `6A 00 50 6A 00 6A 01 8B CE E8 [rel32] 50 6A 01 E8`), which resolves script variables;
- for 0x5B and 0x66 (load a routine's motions, then start it): the routine's 4cc at operand 11, read through the
  4-byte operand reader (found by following the call in the 0x53 handler,
  `8D 4C 24 10 50 51 6A 01 8B CE E8 [rel32] 50 8B CE E8`).

**Tick 0** is the first update in which the owner's VM executes an opcode after the active byte is set. Between the
event packet and tick 0 no VM executes anything: the client attaches the event to its actors over several updates (in
B's event 7, entities with an event VM block went 1, 2, 5, 6, 7, 8 over 39 frames, with no late frame) and every VM
starts on the update after the last one. So a chained event's tick 0 comes 39-49 frames after its 0x032 in B; that is
the client, not bootleg. **Event end** is the active byte returning to 0. `why` is
`player` when the cancel byte (below) is set, otherwise `finished`; a server cancel is not told apart yet.

## Dialog

From the wait-for-message opcode 0x23 (signature `0F BE 05 [message state] 56 83 E8 00 8B F1 74 ?? 48 74 ?? 48 0F 85
?? ?? ?? ?? B0 01 A2 [x] A2 [y] A2 [cancel]`):

- the message state byte: 1 while a printed message is shown (the print opcodes set it; Enter clears it, or the
  message's own timer); 2 around and after a choice when no message is shown; 0 otherwise.
- the cancel byte (third store): set when the player cancels the event.

**Timed text.** Whether a shown message waits for the player is in its text, not in the message state: a message
ending in the prompt code `7F 31` waits for Enter, one carrying `7F 34 N` closes by itself after N seconds (Bastok
Markets 7416-7424 in B: `7F 34 05`, `7F 34 07`, shown 150 and 210 frames). The script waits on both with the same
opcode 0x23. Every message opcode (0x1D, 0x2B, 0x48, 0x49, 0xB0) looks its text up through
`GetEventMessage(1, number)`, a table of lookup functions found by
`8B 4C 24 04 8B 04 8D [table] 85 C0 74 10 83 F9 0B 7D 0B 8B 4C 24 08 51 FF D0 83 C4 04 C3`; entry 1 begins
`mov eax, [esp+4]; mov ecx, [file]` and `file` holds a pointer to the event message file loaded for the zone, already
decoded: its length, then one offset per message from the end of that word, then the texts (the client looks up
numbers up to (first offset - 4) / 4). bootleg reads the shown message's text there once per message: `7F 34` and no
`7F 31` is `showing`, anything else with the state at 1 is `prompt`. In the English zone message files, 317 messages
close by themselves and 2,948 carry both codes, always `7F 34 N` (N 0 or 1) followed by `7F 31`: a pause, then a
prompt. Checked against the game's own message files (file 6420 + zone, `ROM/25/44.DAT` for zone 235, XOR 0x80) and
live during B. The signature is optional: without it every shown message is a `prompt`, and `/bootleg debug` shows
`"timed_text": false`.

The choice's text: the open-choice opcode 0x24 copies it from a buffer found by
`6A 05 8B CD 89 44 24 28 BE [buffer] 8D 7C 24 2C`: the title, 0x0B, then the rows separated by 0x07, with 0x7F starting
a two-byte control code. Its operand 5 (read in the hook) is a mask of rows the script hides; bootleg leaves those
rows out of `options`.

From the wait-for-choice opcode 0x25 (`A0 [open] 53 56 57 84 C0 8B F1 0F 84 ?? ?? ?? ?? 8B 0D [window]`): the
choice-open byte and the pointer to the choice window. In the window: +0x24 the number of rows shown, +0x30 the cursor
row (from 0, counting shown rows only). The window's own row text (row nodes from +0x14, text at node +0x10) is in the UI's
glyph encoding; bootleg reads the source buffer instead.

**Game text.** Choice rows and entity names are in the client's text encoding: Shift-JIS (code page 932) with its own
additions. Row 0x85 holds Western European characters: trail bytes 0x40-0x5F are Windows-1252 0x80-0x9F (`„` 85 44,
`“` 85 53, `œ` 85 5C) and trail bytes 0x80-0xDE are U+00A1-U+00FF (trail + 0x21: `ä` 85 C3, `ö` 85 D5, `ü` 85 DB,
`ß` 85 BE, `é` 85 C8, `â` 85 C1, `ç` 85 C6). 0x87 0xB2 and 0x87 0xB3 open and close quotations in the English text
(`“Serpent Generals.”`), where code page 932 has no character. Everything else decodes as code page 932 (`∞` 81 87,
`★` 81 9A, Japanese). `core/text.cpp` converts; on Windows the code page 932 pairs go through
`MultiByteToWideChar(932)`; the element icons (0xEF 0x1F-0x26) and other pairs with no character become U+FFFD.
Derived from the game's own data: the event message files (byte-wise XOR 0x80) of the German, French and English
clients, where these bytes stand in words whose spelling is known (`Ich überlege`, `l'événement`, `s'il vous plaît`,
`„Sonderregeln“`). The unit tests (`tests/text_tests.cpp`) use those strings. Choice rows in English event files
also carry Japanese (`どうする？` / `変更しない`, a music choice) and `∞` (`Level restriction: ∞.`).

## Entities and actors

The entity table (`25 FF FF 00 00 8B 04 85 [table] 85 C0 74`, several sites, same table) holds 0x900 entity
pointers by target index. Entity offsets (also in Ashita's SDK `ffxi/entity.h`): +0x04 position (x, z, y, w, roll,
yaw, pitch), +0x78 server id, +0x7C name, +0xA0 actor object, +0xD4 event VM block, +0x1D0 spawn flags (0x0D for the
local player), +0x1EC the 4cc of the routine last started on it.

**Event actors** are, while an event runs, the entities with an event VM block, the event's owner and the local
player.

**Classes.** Client objects carry their own class information: an object's first virtual function is
`mov eax, imm32; ret`, returning a class descriptor whose +0 points to the class name and +8 to the parent class's
descriptor. `client::is_kind_of` walks that chain.

**Clips.** The actor (a `CXiSkeletonActor`) points to its model at +0x6B8. The model holds one motion slot per
skeleton part from +0x20, 0x14 apart; each slot's +0x08 is the motion queue entry playing on that part (a
`CYyMotionQue`; further layers such as blinks chain from the entry's +0x08). Entry fields: +0x24 frame position (float),
+0x28 speed (float, 0 once a played-once motion has ended), +0x2C mode (0 looping, 1 playing once, 0xFFFFFFFF ended),
+0x30 the DAT name (4 characters), +0x34 the motion resource. A clip is the set of entries on all parts; bootleg
follows part 0 and reports its name: a new name is a start (and the old one, unless it had ended, ends `replaced`),
mode 0xFFFFFFFF is an end `finished`, and a looping entry whose frame position goes backwards completed a cycle. A
clip that starts while a routine that plays motions runs on the actor names that routine (scene sequences and fades,
whose schedules have no motion step, play none; a routine whose schedule can't be read counts as playing motions). `length`: the motion header is `**(entry+0x34)`; its i16 at +0x34 is the frame count (overridden by the float end
frame at entry +0x38 when that is above 0), and its float at +0x36 times 0.5 times the entry's speed (+0x28) is the
frames advanced per 60 Hz frame. The client's clip update adds frame delay times that rate to the position and, at the
end, decrements the plays left (+0x2C) or wraps. A looping clip reports frame count / rate; a clip that plays once
reports (frame count - position on its first frame) / rate.

**When a clip starts.** A routine's clips come from its schedule (below, "Routines"), and the client
blends into each: the new entry reaches the slot's +0x08 only once its blend-in is over, with its frame position
already advanced by the blend's length (ta00 shows up 10 ticks after `tlk0` starts, at position 1.5 with 0.15 frames
per tick). During the blend nothing near the actor, model or slot points to it (the trace's dumps of the model's first
0x400 bytes, the actor's first 0x800 and the slot's objects never held its address). The entry's float at +0x18 is
1 / its blend-in (0.1, 0.05). Each reaches the slot as a new entry, so a clip reported early has arrived once the
slot holds a different entry under its name; an idle restarting after a step that played the same clip (a turn's
240-tick `idl0` step) shares the name with the finished entry it replaces. So bootleg takes a routine's clips from the schedule when the routine starts: each motion
step is reported as a clip start on the frame its step starts, `blend_in` from the step, and a clip that later shows
up in the slot under that name is the same clip. The idle after a gesture: the model's idle motion is not read; the
clip the actor looped with no routine before (`idl0`), with the cycle read from the slot when the actor was first
followed (a routine step's duration is how long the step plays the clip, not its cycle: `@tl0`'s `idl0` step is 240
against a 93-tick cycle), is reported as starting on the frame the gesture's last step has played its whole length (its blend from the gesture begins there), `blend_in` the last step's blend-out, or
else the schedule's idle-blend record. The same goes for any clip a routine played that reaches its end with no step
of a routine left to come (B: `pas0` during `ten0`, whose idle's blend began within a frame of `pas0` finishing).
A clip no schedule announced (walking when an actor starts moving, its idle when it stops or after a talking loop) is
reported when it reaches the slot, `blend_in` from +0x18 and `"seen_late": true` (spec: tools place its start
`blend_in` ticks earlier), so exactly `blend_in` late: 16 ticks for all of these in
B. Where the client keeps such a motion during its blend wasn't found: nothing in the entity's first 0x400 bytes, the
actor's first 0x2000 or the model's first 0x2000 holds the new entry's address before it reaches the slot, and the
slot's own entry doesn't change. Walking reaches the slot exactly 8 frames after the actor starts moving in 24 of
37 cases in B, so its blend begins with the move, but not in the others. A schedule clip that hasn't reached the slot
within its blend-in plus 20 ticks gives way to whatever the slot shows.

**Routines.** An actor's tasks are a list at actor +0x68, linked through +0x2C; each list node sits at
+0x34 inside its task object. Tasks of class `CMoSchedularTask` are running schedulers. A scheduler task's +0x80
points to a handle whose first word is the schedule resource it runs (the task's initialiser,
`FFXiMain.dll+0x573E0`, copies the handle from the resource's +0x14 and divides by the resource's +0x7C when it
scales a schedule to a given duration). In the schedule resource: +0x20 its 4cc name, +0x7C its whole length in 60 Hz
frames. The task's +0x9C is its playback rate (1.0 unless scaled). Every new scheduler task is reported with that name
and `length` = resource +0x7C / rate, read when the task appears.

The schedule's records are the chunk's data, at resource +0x60 (the chunk header is at +0x50: `tlk0`, type 7). Its
header words are offsets from the chunk header in the file, pointers once loaded: +0x70 the first record, +0x74 the
second, +0x78 the last; +0x7C the length. Each record starts with a type byte and its length in 4-byte words; zero
words pad. Seen: type 0 (1 or 2 words, start and end markers), type 1 (2 words), type 5 a motion step (10 words:
+0x04 u16 duration twice, +0x08 the motion's 4cc with `?` for the skeleton part, +0x10 and +0x14 floats (1.0),
+0x18 u32 blend-in, +0x1C u16 blend-out, +0x1E u16 1 for play once, 0 to loop), type 0x28 (3 words, a float at
+0x08: 10.0 in `oro1`, the blend into the idle). Steps play one after another; their durations add up to the length
(tlk0: `ta0?` 53 + `tlk?` 186 = 239; oro0: `or0?` 72 + `or1?` 112 = 184; oro1: `or2?` 96; dis0: `dis?` 93, blend-in
and blend-out 20). Read from the game's own files first (`ROM/70/114.DAT` and others hold type-7 chunks named
`tlk0`, `thk1`, `pas0`; the same bytes are in memory), then from Gondebaud's schedules live. Every scheduler task is a
routine, the ones the script starts by name with 0x45 (load and start a scheduler on two entities, 4cc in operand
11) included: scene schedules `s000`-`s028`, fades, `ovl1`. The spec's routine is the named sequence the script asks
for. A load-routine opcode (0x5B, 0x66; run again every update until loaded) whose routine hasn't started is
reported as pending, with the routine's 4cc (operand 11). The hook also records 0x2C and 0x2D names (operand 9).

Entity +0x1EC (the 4cc of the action the entity was last told to perform) and +0x94 + +0x98 (elapsed and remaining
time of the scheduler's current step) don't give a routine's name and length for every task: the client starts
schedulers that no action command names (in B: turns and looks toward another actor after the look-at opcodes 0x1E,
0x27 and 0x4A, and short schedules on bystanders while another actor talks), so +0x1EC is empty or stale for them;
and +0x94/+0x98 cover only the step running when the task appears. The resource name and length cover every
scheduler.

Found by walking live scheduler tasks during B with the dev plugin's memory reader (the resource's name sits at +0x20
for every schedule seen: `tlk0`, `s044`, `v001`, `fdo1`, `fdi1`), then reading the initialiser above for what +0x80
and +0x7C are. Checked: the fades `fdo1`/`fdi1` report 60, matching the 60-frame brightness ramps measured in B;
in A, `oro1` 96, `oro0` 184, `tlk0` 239, `dis0` 93 against 98, 186, 242 and 96 between their start and end rows (the
end is seen on the update after the last frame, and frames are 2 ticks).

**Fades.** Screen fades are routines the event script starts by name: `fdo?` fades out, `fdi?` fades in (seen: `fdo1`,
`fdo2`, `fdi1`, `fdi2`, started on the event's main actor). While such a routine runs, `fade` is `out` or `in`. Checked against the
video's brightness (docs/verification.md).

**Movement.** An event actor whose position or heading (actor +0x34) changes between frames is `moving`. A turn sets
that heading to where the turn ends in one update; the heading drawn is a float at skeleton actor +0x620 (repeated at
+0x68C), which eases toward it, closing about a quarter of the gap per frame at 30 fps. The actor is also `moving`
while the two differ by more than 2 degrees and the drawn heading still changes (an actor the client stops drawing
might stop easing): a quarter turn is listed for about 13 frames. Found by watching
Gondebaud's and the player's actor objects every frame through their turns at the start of event 3504 (dev plugin),
and checked against the video.

**Camera.** The camera is read from Direct3D rather than client memory: the view transform the game last set
(`GetTransform(D3DTS_VIEW)` at Present) changes between frames while the camera moves.

## Time and weather

What the client gets from the server, seen in LSB's packets and the client's handlers:

- **Weather**, packet 0x057 (12 bytes): +0x04 u32 when the change starts, +0x08 u16 the weather (0-19, LSB's
  `xi.weather` order), +0x0A u16 how long the change takes. The handler (`mov eax, [esp+0xC]; mov ecx, [eax+4]`...)
  copies the three into pending globals and sets a flag; the next update puts them into effect. A start of 0 and a
  length of 0 change the weather at once. The zone-in packet 0x00A carries two weathers (u16 at +0x68 and +0x6A, starts at +0x6C
  and +0x70, lengths at +0x74 and +0x76); bootleg doesn't change it.
- **Time**: only the zone-in packet 0x00A sets it: +0x38 the server's Earth time (Unix seconds), +0x3C its Vana'diel
  clock, both in seconds; the handler stores clock - Earth as the client's clock offset. Re-injecting a 0x00A outside
  a zone change doesn't touch the clock (nor does packet 0x037's time at +0x40, which the client doesn't use), and the
  server sends nothing when its own clock moves (`!addtime`): a client keeps the time it was given at its last zone-in.

The clock: the client's Vana'diel clock is its Earth clock plus that offset. Signature `E8 ?? ?? ?? ?? 8B 4C 24 04 2B C8
B0 01 89 0D [offset] C3` is the clock setter (`offset = value - earth()`); its call is the Earth clock function (no
arguments, seconds). The clock counts seconds; a Vana'diel day is 3456 of them (an hour 144, a minute 2.4), and the
minute of the day is `clock % 3456 / 2.4`. Checked against the game's own clock on the compass and LSB's `!time`.
bootleg holds the time by writing `offset = held - earth()` every frame; a zone-in in between changes the offset to
something else, which ends the hold.

The weather in effect: signature `A1 ?? ?? ?? ?? 66 8B 0D ?? ?? ?? ?? 66 8B 15 ?? ?? ?? ?? A3 [start] 8D 04 40 66 89 0D
[weather] 8D 4C 24 04 66 89 15 [length]` is where the pending weather is put into effect: u32 start, u16 weather,
u16 length, the 0x057 fields. bootleg reads them when a hold begins, so it can give the client back its weather even
when it hasn't seen a weather packet since loading. The compass's weather icon reads the same u16.

Both signatures are optional. Without the clock, `time` says at `arm` that it can't be held. Without the weather,
`weather` can still be held when bootleg has seen a weather packet since the last zone-in, and says it can't
otherwise. Nothing else changes.

## Input

Ashita's keyboard `GetDeviceState` callback lets bootleg set a key down in the state the game is about to read. The
only keys it ever sets are Enter (DIK 0x1C), Up (0xC8) and Down (0xD0), only while an event runs, one key per update,
and never on two updates in a row (the game reacts to a key going down). The press that the next update takes is
decided at Present of the frame before.

## Capture

At Present (Ashita's `Direct3DPresent`, before the real Present): the stamp is drawn (GDI renders the line into a
bitmap, which is copied into a texture and drawn as a screen-space quad with every render state saved and restored by
a state block), then the back buffer is copied on the GPU (`CopyRects`) into a ring of three render targets. At the
next frame's first back-buffer `BeginScene`, the copies are downloaded (`CopyRects` into a system-memory surface,
`LockRect`) and handed to the encoder. Under Wine's wined3d the lock waits for its command thread; doing it at the next
frame's start rather than at Present keeps that wait off the frame being presented.

## Encoder and pre-roll

While armed, `ffmpeg.exe` runs with its stdin a pipe. bootleg writes a live Matroska stream: one track of
uncompressed BGRX frames (`V_UNCOMPRESSED`, colour space `BGR\0`), timestamps in microseconds (TimestampScale 1000),
one cluster per frame. A writer thread with four frame buffers feeds the pipe; it never drops a frame (the render thread
waits for a free buffer, which is counted). ffmpeg encodes every frame as a keyframe (x264 `-qp 6 -g 1 -bf 0`
yuv444p, or FFV1) into one-second Matroska segments listed in `segments.csv` in a buffer directory under the output
directory. Those segments are the pre-roll buffer: segments older than the oldest frame a run may still need are
deleted. When a run ends, an export thread waits for the segments holding its last frame, indexes them (EBML walk to
each SimpleBlock), and writes `video.mkv` frame by frame with the exact present times, opening one segment at a time.
ffmpeg's own timestamps are rounded to milliseconds, so they are not used. At disarm the input ends and ffmpeg closes
its last segment; once every run of that arming is exported, the export thread deletes the buffer directory. Unloading
deletes any buffer directory still there.

## Audio

bootleg opens a shared-mode render stream of its own on the default device (on a thread of its own, with COM
initialised there), takes the render client's vtable from it, and replaces `GetBuffer` (slot 3) and `ReleaseBuffer`
(slot 4). Every render client in the process shares that vtable, so the client's DirectSound mixer, which writes its
final mix through a render client, goes through the hooks: `GetBuffer` remembers the buffer per client, and
`ReleaseBuffer` copies the released frames (zeros when flagged silent) with the time of the hand-over. bootleg follows
the first client that delivers audio. The format is the device's mix format, which the client's mixer uses (checked:
the capture grows at 384,137 bytes/s against 384,000 for 48 kHz stereo float). A writer thread appends the samples to `audio.raw` in the buffer directory.
At export, the sample handed over at time t is taken as `intercept + rate * t`, the intercept being the median over
the blocks around the run; ffmpeg cuts `[start, start + video length)` with `atrim` and writes FLAC. The hooks are
removed when bootleg unloads.

## Windower

Windower 4's plugin SDK isn't public. Its LuaCore plugin embeds Lua 5.1 and exports the Lua C API, so the addon
(`src/windower/addon/bootleg.lua`) loads `bootleg_native.dll` as a Lua C module (`require`), which imports the few
Lua functions it needs from `LuaCore.dll` (`src/windower/luacore.def`, `lua_api.h`). The addon forwards commands,
incoming and outgoing chunks, and pulls chat lines each frame; Lua runs on its own thread, so commands are queued and
run on the render thread at the next Present. Settings stay on the Lua side, in `data\settings.xml` through
Windower's `config` library: the addon passes them to `start()` as `key = value` lines, and pulls changed ones back
each frame (`saved_settings()`) to save them.

Windower gives addons no Direct3D or input hooks, so the module installs its own. The device: the client keeps its
Direct3D wrapper in a global, found through the stub that jumps to the client's present function (signature
`56 57 8B F9 BE 64 00 00 00 8B 47 08 6A 00 6A 00 6A 00 8B 08 6A 00 50 4E FF 51 3C`, stub `8B 0D [global] E9 [rel]`);
the device is at wrapper +8 (under Ashita that is Ashita's wrapper of it). The module replaces Present (slot 15) and
BeginScene (34) in that device's method table. Creating a throwaway device of our own instead makes Windower's hook
fail the process (0xC0000409), so it doesn't. The keyboard: a throwaway DirectInput 8 keyboard of our own gives the
method table every keyboard shares; GetDeviceState (9) is replaced, and only 256-byte reads (the keyboard's) are
touched. The addon retries starting each frame until the device exists.

Other addons replace entries of the same tables, and each calls the function it found there. So `stop()` puts an entry
back only if it still holds bootleg's function (`src/windower/method_hook.h`, a compare-and-swap). An entry that holds
something else is left alone: whoever is there calls bootleg's hook, so the module pins itself in the process
(Windower's `FreeLibrary` at unload then doesn't unload it) and the hook only passes calls on. The next `require` gets
the same module with its variables as they were, and `start()` uses the hook that stayed. A pinned module lasts until
the game exits, so a newer `bootleg_native.dll` needs a game restart then. If someone writes the game's own function
back over the whole chain, a hook that stayed is no longer called, and bootleg can't tell: `start()` succeeds but no
frame reaches it until the game restarts.

Windower hands an injected incoming packet to the addon's `incoming chunk` handler from inside a BeginScene/EndScene
pair (the stamp's included) and waits for the handler, so the module's packet function doesn't take the lock the
render thread holds while presenting. The shared code (`win/host.h`) is created on the
first Present with the device it was called with. When the addon unloads (also when the game quits), `stop()` takes the
hooks out (above) and destroys the shared code on the Lua thread: Windower's game thread waits for an addon's unload to
return, so it draws no frame meanwhile and a wait there for the render thread would never end. A lock keeps the hooks
and the unload from using the shared code at the same time; the packet function, which runs on the Lua thread like
the unload, goes without it (above).

## Sources

- atom0s, [XiEvents](https://github.com/atom0s/XiEvents) (AGPL-3.0): documentation of the event VM's structures,
  functions and opcodes (`Event VM Structures.md`, `Event VM Functions.md`, `OpCodes/`). Used to understand the VM
  block layout, the meaning of the wait, message, choice and action opcodes, and the flags they use. No code copied.
- Ashita v4 plugin SDK (LGPL-3.0, included unmodified at build time, not shipped): the plugin interface, and
  `ffxi/entity.h` for entity field offsets.
- Ashita's `fps` addon (GPL-3.0, read only): pointed at the frame rate divisor. bootleg's signature for it is its own.
- Ashita's `stepdialog` addon (GPL-3.0, read only): showed that the event message window is a UI class with a key
  handler. Not used further.
- Microsoft Direct3D 8 and DirectInput 8 documentation.
- The Matroska and EBML specifications (matroska.org).
