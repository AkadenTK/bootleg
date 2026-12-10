# Spec notes

Where the spec leaves something open, what bootleg chose, and changes proposed for the next version. Each item says
which section it concerns. Items the spec has since settled are removed.

## Choices made

1. **`hold N` mode with N = 0** ("Modes"). The press is decided at the end of the frame before it, so `hold N` with
   N = 0 presses on the frame after the prompt appears.
2. **When a turn ends** ("Timeline", `moving`). A turn eases the actor's heading toward its new one, closing a share of
   the gap each frame, so it never quite arrives. bootleg lists the actor as `moving` until it is within 2 degrees
   of the new heading (a quarter turn: about 13 frames).
3. **Text that closes by itself** ("Timeline", `dialog`). bootleg reports `showing` while such a message is up and
   `none` after it, and tells it from a prompt by the message's own text (a timed close and no prompt code), not by
   how long it stays.

4. **Recording without the timeline** ("Recording", Output). bootleg's `timeline off` setting writes a run without
   `timeline.jsonl`, for people who want only the video and audio. Such a run is not complete under this spec;
   `run.json` says so with `"timeline": false` in its `settings`, and every other `run.json` field is still filled in.

## Questions and proposed changes

1. **Fade direction while the screen is already black.** A script can start a fade-out on an already black screen (B,
   at the start of event 7). bootleg reports `fade: out` for it, since it holds the gate either way.
2. **Sequences the script starts by name that only show effects** ("Terms"). The scene sequences of Bastok's
   introduction (`s000`-`s028`), its fades (`fdi2`, `fdo2`) and its overlay (`ovl1`) are started by the script by
   name and play visual effects. The routine definition ("the four-character name the script or packet asks for")
   covers them, and bootleg reports them as routines, but the effect definition ("A visual effect started on an
   entity ..., by its four-character DAT name") also reads as if it fits, and an earlier bootleg took them as
   effects. Proposed, at the end of **Effect.**: "A named sequence the script or the server starts is a routine even
   when all it plays is visual effects (scene sequences, fades, overlays); `effect` is for an effect no such
   sequence starts."
