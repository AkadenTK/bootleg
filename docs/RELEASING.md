# Versions and releases

## Version numbers

bootleg uses [Semantic Versioning](https://semver.org/): `MAJOR.MINOR.PATCH`.

- **MAJOR** goes up when existing output or setup stops working: a field of `timeline.jsonl` or `run.json` is removed
  or changes meaning, a command or setting is removed or renamed, or the install layout changes.
- **MINOR** goes up for anything new that leaves existing output readable and settings valid: new timeline fields,
  new settings or commands, support for a new client update.
- **PATCH** is for fixes that change no format or setting.

While the major version is 0, a minor release may still break things; the changelog says so when it does. The spec
version in `timeline.jsonl` and `run.json` (`spec`) is separate: it follows `docs/spec.md`, not the code.

## Where the version lives

The `VERSION` file at the repository root holds it, and nothing else does. CMake reads it and generates
`bootleg_version.h` and a Windows version resource for each DLL, so it ends up in:

- both DLLs' file properties (FileVersion, ProductVersion);
- Ashita's plugin list (`GetVersion`, shown as a number: 0.8.1 reads 0.81);
- the Windower addon's `_addon.version`, which `bootleg.lua` reads from `bootleg_native.dll` when it loads;
- `impl` in `timeline.jsonl`'s header and in `run.json` (`bootleg-ashita 0.8.0`, `bootleg-windower 0.8.0`);
- the package names (`bootleg-ashita-0.8.0.zip`, `bootleg-windower-0.8.0.zip`).

## Changelog

`CHANGELOG.md` follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Add each change under
`## [Unreleased]` in the same pull request that makes it.

## Cutting a release

1. Pick the version by the rules above. On a branch, set it in `VERSION`, rename `## [Unreleased]` in
   `CHANGELOG.md` to `## [X.Y.Z]` and start a new empty `## [Unreleased]` above it.
2. Merge to `main` once CI is green.
3. Tag the merge commit and push the tag:

   ```bash
   git tag -a vX.Y.Z -m "bootleg X.Y.Z"
   git push origin vX.Y.Z
   ```

4. CI builds both packages, checks that the tag matches `VERSION` and that `CHANGELOG.md` has a section for it
   (`tools/release-notes.sh`), and creates a **draft** GitHub release with both zips attached and that section as its
   notes.
5. Download both zips from the draft, install them in a client, and record one event with each. Then publish the
   draft on GitHub.

A tag that doesn't match `VERSION` fails the release job and creates nothing; delete the tag, fix `VERSION`, and tag
again.
