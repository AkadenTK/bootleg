# Spec notes

Where the spec left something open, what bootleg chose, and changes proposed for the next version. Each item says
which section it concerns.

## Choices made

1. **Stamp outside an event** ("The stamp"). The spec gives `----` for the clock outside an event; bootleg also writes
   `E----` for the event id: `F000507 E---- c----`.
2. **Stamp flags** ("The stamp"). Flags share one `| ` section, separated by spaces: `| ADV FORCED`. `GATE` is drawn
   on every frame the gate is open, not only the frame it opens. `ADV` marks any press, including a choice's
   confirming press.
3. **Gate on the press row** ("Timeline", `gate`). The update that takes a press can close the prompt in the same
   frame, which would drop the `gate` field from the press row. bootleg keeps `gate` on the press row, so a forced
   press shows `held_by`.
4. **Gate that opens, closes and opens again** ("The advance gate"). The hold counts from the most recent opening.
5. **Smallest hold** ("Hold, then press"). The press is decided at the end of the frame before it, so `hold` is at
   least 1 frame. `hold N` mode with N = 0 presses on the frame after the prompt appears.
6. **Timeout** ("Timeout"). Counted as 900 frames from the frame the prompt appears, not 30 s of present time, so it
   matches the gate case at 30 fps exactly.
7. **A press that doesn't take.** If the dialog is still on the same prompt 60 frames after a press, bootleg presses
   again. The spec doesn't mention retries.
8. **`choose N` while no choice waits** ("Settings and commands"). N becomes the next answer.
9. **A choice confirm while the cursor is still moving.** Cursor moves happen during the hold; if the cursor isn't on
   the chosen row when the confirm is due, the confirm waits for it, so the press can land later than
   "opens at + hold".
10. **Forced press at a choice with no answer left.** bootleg doesn't force it; the gate state is `waiting` and it
    waits for `choose N`, with `pause` rows.
11. **`dialog.state` `showing`** ("Timeline"). Retail prints event messages to the log whole, so a message is either
    waiting for the player (`prompt`) or gone. bootleg never reports `showing`; a message that closes by itself
    reads `none` once the client stops waiting for it.

## Questions and proposed changes

1. **`length` of a routine** ("Timeline", `starts`). bootleg reports the length of a routine's first stage, which is the
   whole routine for a single gesture (`oro1`: 96). A routine with several stages (a talking loop) runs longer.
   Proposed: say whether `length` is the first stage or the whole routine.
2. **`length` of a clip that plays once.** bootleg reports the time from its start row to its `finished` row (`or20`:
   86), not the full frame count, because a clip can start a few frames in. For a looping clip it reports one cycle.
3. **Fade direction while the screen is already black.** A script can start a fade-out on an already black screen (B,
   at the start of event 7). bootleg reports `fade: out` for it, since it holds the gate either way.
4. **Two routines started on one entity in the same frame** would both get the later name (not seen).
5. **Routines without a name.** In B, a few routines start with no readable name; bootleg reports `????`.
