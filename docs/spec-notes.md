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
4. **The gate opens once per prompt** ("The advance gate"). Once the gate opens for a prompt or choice, it stays open
   until the press, even if something starts during the hold; only a new message or choice is a new prompt, with a
   gate of its own. The case this is for: after a gesture ends, the client leaves the actor still for a few frames,
   then restarts its idle (measured gaps from a gesture's last clip ending to the idle starting: 3 and 9 frames in A,
   4 to 24 frames in B). The gate opened in that gap, and the idle restart, a looping clip that holds under rule 1,
   closed it again, so the gate opened twice for one prompt (event 3504: twice for the choice, twice for the message
   after it). Since clips are reported from the start of their blend-in, the idle starts on the frame the gesture
   finishes, before the gate can open, so that case is gone; opening once still applies to anything else that starts
   during the hold (in B, two effects starting three frames after a prompt's gate opened). Proposed: say that the gate opens once per prompt, or that the gate stays closed for the gap before
   an idle restart (which would contradict the gate case "a 40-frame clip opens at 20" unless the case includes the
   restart).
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

1. **`length` of a routine or effect** ("Timeline", `starts`). bootleg reports the whole routine or effect, known when
   it starts: in A, `oro1` 96, `oro0` 184, `tlk0` 239, `dis0` 93, each ending 2 to 3 ticks after that (the next frame
   on the 2-tick grid); fades 60. Proposed: say that `length` is the whole routine.
2. **`length` of a clip.** A routine's clip reports its step's duration, which runs from the step's start (the
   blend-in) to its `finished` row (`ta00` 53, `or00` 72, `or20` 96, `dis0` 93 in A); a looping step reports one
   cycle (`tlk0` 186, `or10` 112). The idle after a gesture reports its cycle (`idl0` 93). A clip no routine started
   reports the time from its first frame to its end, or its cycle.
3. **Fade direction while the screen is already black.** A script can start a fade-out on an already black screen (B,
   at the start of event 7). bootleg reports `fade: out` for it, since it holds the gate either way.
4. **Routines the script doesn't name.** In B the client runs short routines that no script command names: an actor
   turning to look at another after a look-at command, and brief ones on bystanders while another actor talks. They
   have names of their own in the game data, and bootleg reports those (an earlier build reported `????` for them).
   They are routines in the timeline like any other. Proposed: say that a routine the script did not start by name
   is still reported, with the game's own name for it.
5. **Text encoding.** Game text (choice `options`, `entity_name`) is written as UTF-8, converted from the client's
   encoding, including accented letters and Japanese. Proposed: say that text fields are UTF-8.
