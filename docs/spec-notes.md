# Spec notes

Where the spec leaves something open, what bootleg chose, and changes proposed for the next version. Each item says
which section it concerns. Items the spec has since settled are removed.

## Choices made

1. **`hold N` mode with N = 0** ("Modes"). The press is decided at the end of the frame before it, so `hold N` with
   N = 0 presses on the frame after the prompt appears.

## Questions and proposed changes

1. **Fade direction while the screen is already black.** A script can start a fade-out on an already black screen (B,
   at the start of event 7). bootleg reports `fade: out` for it, since it holds the gate either way.
2. **Clips no schedule announces** ("Clip"). Clips the client starts by itself rather than from a routine's steps,
   for example walking (`wlk0`, `run0`) when an actor starts moving and its idle when it stops or after a talking loop,
   are reported when their blend-in is over, not when it begins: bootleg doesn't see them until then. Each such row
   gives the clip's `blend_in`, which is exactly how late it is: 16 ticks (8 frames at 30 fps) for every one in B.
   The start is `blend_in` earlier. Proposed: allow these clips to be reported up to `blend_in` late when the row
   says so, or say that comparisons move them back by `blend_in`.
