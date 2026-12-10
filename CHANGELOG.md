# Changelog

All notable changes to bootleg. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and
versions follow [Semantic Versioning](https://semver.org/) as described in [`docs/RELEASING.md`](docs/RELEASING.md).

## [Unreleased]

## [0.8.0]

First public release.

### Added

- Release packages for Ashita v4 (`bootleg-ashita-<version>.zip`) and Windower 4 (`bootleg-windower-<version>.zip`),
  built by GitHub Actions on every push and attached to a draft release for each version tag.
- One version number, in `VERSION`, stamped into both DLLs (file properties and `run.json`'s `impl`), Ashita's plugin
  list and the Windower addon.
- `tools/fetch-deps.sh` downloads the build dependencies; `tools/build.sh package` builds both packages.
- `tools/lint.sh`: clang-format, stylua, selene, ruff and shellcheck, also run in CI.
