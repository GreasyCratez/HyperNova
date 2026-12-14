# Releasing HyperNova

How a version goes from this folder to the [OpenMPC catalog](https://open-mpc.github.io/) and its Plugin Manager.
The rules come from [open-mpc/mpc-vst-plugins](https://github.com/open-mpc/mpc-vst-plugins) (`docs/CATALOG.md`,
`docs/CATALOG_SPEC.md`, `docs/RELEASING.md`, `docs/POLICY.md` and the pull-request template). Read them again if
something here disagrees: theirs win.

| | |
|---|---|
| Catalog id | `hypernova` (never changes) |
| Repo | [GreasyCratez/HyperNova](https://github.com/GreasyCratez/HyperNova) |
| Catalog entry | [catalog/hypernova.json](../catalog/hypernova.json), the file that goes into `catalog/plugins/` upstream |
| Tag | `v<version>`, e.g. `v0.1.6` |
| Licence | MIT ([LICENSE](../LICENSE)); `release.py` copies it into every zip |

## Never change

The plugin `uid` (`HpNv`), the `.so` name (`hypernova`), the catalog id, and the order of the parameters (only add at the
end; they come from `tools/spec.py`). Versions are `X.Y.Z`: Z for fixes, Y for new parameters or pages, X only if
parameter indices ever change.

## The user's ROM: `EXTRA` in `tools/release.py`

HyperNova needs the user's own Supernova II OS EPROM images and ships none (open-mpc `docs/POLICY.md`: a plugin that needs
the user's own ROMs says so with `user_files` and ships none). `tools/release.py` therefore passes three options to
open-mpc's `release.py` for `hypernova` (its `EXTRA` dict; `sdk_release.py` hands them on):

* `--user-data ROM`: `ROM/` inside the plugin folder is where the user may put their images (one of the places the ROM
  page looks, and the fallback for `banks.dat` on a read-only drive). The manifest's `user_data` makes the installers keep
  it on upgrade and uninstall.
* `--user-files tools/user_files.json`: what a good file is, for the desktop installer's "Your ROMs and files" step and
  the catalog card's "Needs your own ROM": a 1 MB `.bin` image or a `.zip` of them, both `unverified` (only size and zip
  header can be checked; the plugin recognises the images by their byte sum and its ROM page says which it imported).
  Its folder must be inside a `--user-data` folder; `catalog_check.py` validates it.
* `--requires "..."`: the one-line requirement shown in `INSTALL.md` and the manifest.

**Writes outside its folder** (stated at the start of the catalog `summary` and the README; keep it there): importing
writes `<drive>/ROMs/HyperNova/banks.dat` and per-bank preset files in
`<drive>/MPC Documents/Plugin Presets/Instruments/GreasyCratez - VST - HyperNova/`. The installers do not touch either.

Never put an EPROM image, a dump of it, `build/vectors.txt` or `build/demo_*.wav` (renders of factory programs) in the
repo or a release. `.gitignore` keeps `build/`, `*.bin`, `ROM/` and `ROMs/` out; the ROM tests read the user's pack from
`HN_ROM_ZIP` and skip without it.

## Steps

1. **Version.** Set `version` in `plugin.json`. Add a line to the README's changes if there is one.
2. **Build and test.** `python tools/build_all.py` must end with host_sim `Result: PASS` and `0 errors` (it stops on
   any validator warning other than the pick-lists lying over Q-Link frames, which are by design). With your own pack,
   `HN_ROM_ZIP=<zip> python tools/build_all.py test` also runs the ROM tests.
   On Linux / WSL, `tools/check_linux.sh` must end with `all Linux checks passed`.
3. **On the MPC (for Verified).** Install the built folder, try it, then add a line to [tested.json](../tested.json):
   `{ "version": "0.1.6", "device": "MPC Key 61", "firmware": "3.10.1.12", "date": "YYYY-MM-DD" }`.
   `version` must be the release you are about to publish (`release.py` looks for that version only). A 64-bit MPC test needs `(Gen2)` in `device`.
   No device test means the plugin lists as Listed (no badge), not Verified. Never record a test that did not happen.
   While it is on the MPC, measure its CPU too: run open-mpc's `tools/bench.sh <the .so> <device-ip> -j` (in
   `<sdk>/.sdk-tools/open-mpc`; see its docs/BENCH.md) and save the output as `bench.txt` in this repo's root
   (`bench-<id>.txt` in a repo that ships more than one plugin). `release.py` passes it on, so the release lists the
   CPU figure the catalog asks for. A PC run says nothing about an MPC, so only commit a device run.
4. **Screenshot.** `docs/screenshots/hypernova.png` shows the plugin's MPC page at 1280 x 640, with no manufacturer
   names or logos. Make it from `docs/skin-preview/HyperNova - PROGRAM.png` (1280 x 628) after the build: put the page
   in the middle and repeat its top and bottom pixel rows into the 6 px above and below. Pin the `screenshot` URL in
   `catalog/hypernova.json` to the new tag.
5. **Release files.** `python tools/release.py` checks the catalog entry, then makes `release/hypernova/`:
   `HyperNova-<v>-mpc-armv7.zip` (32-bit MPCs), `HyperNova-<v>-mpc-aarch64.zip` (64-bit MPCs),
   `HyperNova-<v>-mpc-sdk.zip` (one folder for copying by hand), `SHA256SUMS.txt`, `catalog_check.txt` (must say
   `OK` twice) and `catalog-pr.md` (the pull-request text). It uses open-mpc's own tools, pinned in `OPENMPC_COMMIT`;
   move the pin to open-mpc's current `main` before each release. The zips carry the `user_data` / `user_files` /
   `requires` above.
6. **Commit, tag, push.** Commit, then `git tag v<version>` and push the branch and the tag.
7. **GitHub release.** Make a release from the tag (not a draft, not a prerelease, unless it is a beta) and attach all
   three zips **before** opening the catalog pull request, or the catalog's CI finds nothing.
8. **Catalog pull request.** In your fork of `open-mpc/mpc-vst-plugins`, make a topic branch (not `main`), copy
   `catalog/hypernova.json` to `catalog/plugins/hypernova.json`, and open the pull request with `catalog-pr.md` as its
   text. One entry per pull request, and nothing outside `catalog/plugins/`. Tick the template's boxes honestly.

## Catalog rules worth remembering

* `summary`: at most 350 characters, plain ASCII, describes the plugin (no marketing, no credits). "X-style" is fine;
  a manufacturer's name in the plugin name, skin art or screenshot is not.
* Only claim the testing you did: "tested on" needs a `tested.json` record.
* No ROMs, firmware, samples you have no rights to, Akai stock skin files or Steinberg SDK code, in the repo or the zips.
  Keep IP addresses and serial numbers out of the repo.
* Do not set the maintainer-only fields (`tier`, `featured`, `flags_reviewed`, `devices`, `retire`), and never put
  versions or checksums in the entry.
