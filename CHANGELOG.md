# Changelog

All notable changes to bootleg. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and
versions follow [Semantic Versioning](https://semver.org/) as described in [`docs/RELEASING.md`](docs/RELEASING.md).

## [Unreleased]

Planned for 0.9.0: recording at 60 fps (an `fps 30|60` option), once it has been checked in game. It needs the
frame-counted values (`hold`, the forced press, the retry, `late_frames`) counted in game ticks and a spec change.

## [0.8.2]

### Fixes

- Windower: reloading or unloading bootleg while another addon that hooks the same drawing or keyboard functions was
  loaded after it cut that addon off until the game restarted. bootleg now leaves such a hook in place, only passing
  calls on, and uses it again when it is next loaded.
- Windower: restart the game after updating. A game that has already loaded an older bootleg keeps the old fault until
  then.

## [0.8.1]

### Time and weather

- `time HH:MM` and `weather NAME` pick the Vana'diel time and weather your client shows while armed, so a scene can
  be recorded at night in the rain without GM commands on the server. `time 18:00` and `weather rain`, for example.
  `weather` takes a name (`sunshine`, `fog`, `thunderstorms`, `auroras` and so on, the README has the list) or its
  number.
- The hold starts at `arm` and lasts the whole recording: the clock stands still at the time you gave, and weather
  updates from the server are kept from the client until `disarm`. `disarm`, zoning or unloading bootleg gives you the
  server's time and weather back. `status` shows what's held.
- Each run's `run.json` says what was held (`pin`), and if a zone change ended the hold partway through, the frame
  it ended on.
- Nothing goes to the server, so other players keep seeing the server's time and weather. Both are `off` by
  default, which leaves the time and weather alone.

### Fixes

- Windower: a packet another addon injected while bootleg drew its stamp could freeze the client.

## [0.8.0]

First public release.

### Packages

- `bootleg-ashita-0.8.0.zip` for Ashita v4 and `bootleg-windower-0.8.0.zip` for Windower 4, built by GitHub Actions.
  Install steps are in the README.

### Recording

- While armed, bootleg records each event (an NPC conversation or a cutscene) into a run directory: the video, the
  game's audio (`audio.flac`), a per-frame timeline (`timeline.jsonl`) and `run.json` with the settings it was
  recorded with. Events that follow within `grace` seconds join the same run.
- Dialog advances by itself once a scene has settled (`mode gated`), after a fixed number of frames (`mode hold N`),
  or not at all (`mode manual`). Choice menus are answered from `choices 2,1` or `choose N`.
- `ffmpeg` must be set to the path of `ffmpeg.exe` before the first `arm`. bootleg checks that the file exists when
  you set it, and `arm` without it says how to set it.

### Options

- `mode`, `hold`, `stamp`, `pre`, `post`, `grace`, `out`, `ffmpeg`, `video`, `qp` (quality of near-lossless video,
  default 6), `audio on|off` (default on) and `timeline on|off` (default on; off records only the video, audio and
  `run.json`). Paths may be quoted.
- `mode`, `hold` and `stamp` take effect at once. The others changed while armed take effect at the next `arm`.
- Settings live in `config\bootleg\bootleg.ini` under Ashita and `addons\bootleg\data\settings.xml` under
  Windower, written with the defaults the first time bootleg loads.
- `out` left unset means `runs` in bootleg's data directory.
- `choices` lasts until bootleg unloads and is not saved.

### Tools

- `tools/check_run.py` checks a run directory against the spec and its video, including runs recorded with
  `timeline off`.
- `tools/fetch-deps.sh` downloads the build dependencies and `tools/build.sh package` builds both packages.
- The version in `VERSION` is stamped into both DLLs, Ashita's plugin list, the Windower addon and `impl` in each
  run's files.
