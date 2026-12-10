# Changelog

All notable changes to bootleg. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and
versions follow [Semantic Versioning](https://semver.org/) as described in [`docs/RELEASING.md`](docs/RELEASING.md).

## [Unreleased]

Planned for 0.9.0: recording at 60 fps (an `fps 30|60` option), once it has been checked in game. It needs the
frame-counted values (`hold`, the forced press, the retry, `late_frames`) counted in game ticks and a spec change.

## [0.8.0]

First public release. Earlier builds were numbered 0.1.0 and were not published.

### Added

- Release packages for Ashita v4 (`bootleg-ashita-<version>.zip`) and Windower 4 (`bootleg-windower-<version>.zip`),
  built by GitHub Actions on every push and attached to a draft release for each version tag.
- Options `qp` (quality of near-lossless video, default 6), `audio on|off` (default on) and `timeline on|off`
  (default on; off records only the video, audio and `run.json`).
- `run.json` records `qp`, `audio` and `timeline` with the other settings.
- One version number, in `VERSION`, stamped into both DLLs (file properties and `impl`), Ashita's plugin list and the
  Windower addon.
- `tools/fetch-deps.sh` downloads the build dependencies; `tools/build.sh package` builds both packages.
- `tools/lint.sh`: clang-format, stylua, selene, ruff and shellcheck, also run in CI.
- `tools/check_run.py` checks the video alone for runs recorded with `timeline off`.

### Changed

- Settings are stored the way each client stores them: `config\bootleg\bootleg.ini` for Ashita (was
  `config\bootleg\bootleg.txt`, which is no longer read) and `addons\bootleg\data\settings.xml` for Windower (was
  `data\bootleg.txt`).
- `choices` is kept for the session only and no longer saved: saved answers would be given to every later choice.
- Recording options (`pre`, `post`, `grace`, `out`, `ffmpeg`, `video`, `qp`, `audio`, `timeline`) changed while armed
  take effect at the next `arm`; `mode`, `hold` and `stamp` take effect at once.
- `ffmpeg` checks that the file exists when set, and `arm` without it says how to set it. Paths may be quoted.
- `out` left unset now means `runs` in the data directory at arm time, instead of a path saved into the settings.
