# Spec notes

Where the spec leaves something open, what bootleg chose, and changes proposed for the next version. Each item says
which section it concerns. Items the spec has since settled are removed.

## Choices made

1. **`hold N` mode with N = 0** ("Modes"). The press is decided at the end of the frame before it, so `hold N` with
   N = 0 presses on the frame after the prompt appears.

## Questions and proposed changes

1. **Fade direction while the screen is already black.** A script can start a fade-out on an already black screen (B,
   at the start of event 7). bootleg reports `fade: out` for it, since it holds the gate either way.
