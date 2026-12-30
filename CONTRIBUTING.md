# Contributing to CDJ-350 mods

Bug reports, test results from real decks, fixes and new mods are all welcome. This page covers where things go and what a pull request needs. The [README](README.md) explains what each mod does.

**The biggest help right now is a real CDJ-350.** Everything in the Experimental build has only run in the emulator. If you try it on your deck, [tell us how it went](https://github.com/FruityLemonade/cdj-350-mods/issues/new).

## Is this the right repository?

| Your change is about | Repository |
|---|---|
| CDJ-350 mods and the CDJ-350 patcher site | This one |
| CDJ-850 mods and the CDJ-850 patcher site | [cdj-850-mods](https://github.com/FruityLemonade/cdj-850-mods) |
| The emulator, and notes on how the players' hardware works | [cdj-850-emulator](https://github.com/FruityLemonade/cdj-850-emulator) |
| The computer app that plays a library over USB-B | [USBdjLink](https://github.com/FruityLemonade/USBdjLink) |

The CDJ-850 mods are developed separately. A fix here doesn't reach them by itself, so if yours touches code both decks use, such as the exFAT or FLAC core, mention it in the pull request.

## Report a problem

[Open an issue](https://github.com/FruityLemonade/cdj-350-mods/issues/new) with:

- what happened, what you expected, and the steps to make it happen again
- the version shown in the **UTILITY** menu
- the file type and the USB stick (size and format)

"Works on my deck" is a useful report too.

## Set up

You need Python 3.11 or newer.

```sh
git clone https://github.com/FruityLemonade/cdj-350-mods.git
cd cdj-350-mods
python3 -m pip install -r requirements-dev.txt
python3 -m pytest tests
```

Most tests skip, because they need one of these:

- **The SH-2A toolchain**, to compile mods: `tools/sh_elf_toolchain.sh` builds it once.
- **The emulator**, to boot a patched deck: set `CDJ_EMULATOR` to a [cdj-850-emulator](https://github.com/FruityLemonade/cdj-850-emulator) checkout that is set up with your own CDJ-350 firmware file.

If you change what a mod does, please run the tests with both. To try your mods in the emulator, start it with `CDJ_MODS` set to this folder.

## Where things go

| Path | What's in it |
|---|---|
| `mods/<name>/` | One folder per mod: `mod.conf` (its settings), usually a `README.md`, and `cdj350/patch.py` (what it changes) |
| `mods/<name>/cdj350/payload/` | The mod's C or assembly code, if it has any |
| `mods/payload/`, `mods/players/` | Code and addresses that several mods share |
| `tests/` | Tests, named `test_cdj350_<topic>.py` |
| `patcher.py` | Which mod is in which build, and what the site says about it |
| `web/` | The patcher site |
| `vendor/` | Copied from the emulator. Don't edit it here: change it in the emulator repository, then run `sync_vendor.py` |

## Add or change a mod

1. For something big, open an issue first, so nobody builds the same thing twice.
2. Use an existing mod as a pattern. [Adding a mod](https://github.com/FruityLemonade/cdj-850-mods/blob/main/docs/mods.md#adding-a-mod) in the CDJ-850 repository explains the files; here the folder is `cdj350/`. The [CDJ-350 firmware notes](https://github.com/FruityLemonade/cdj-850-emulator/blob/main/docs/cdj350.md) cover the deck itself.
3. Add tests for what it does.
4. Add it to `EXPERIMENTAL` in `patcher.py`, and describe it in `FEATURES` with `"emulatorOnly": True` until it has run on a real CDJ-350. The [site guide](https://github.com/FruityLemonade/cdj-850-mods/blob/main/docs/site-guide.md) of the CDJ-850 page has the fields and the tone. A mod moves to the Standard build (`PROVEN`) only after it has worked on a real CDJ-350, and the owner decides that.
5. If a build changes, raise its `version` and `versionLine` in `BUILDS` in `patcher.py` to a number no release has used, and write the notes in [CHANGELOG.md](CHANGELOG.md). The deck skips an update with the number it already runs. Changes to text, tests or the site alone don't need a number.

## Rules

- **Never commit Pioneer's firmware**, a patched update file, or anything else taken from them, such as a flash image. Don't attach them to issues either.
- **"Tested" means tested on a real CDJ-350.** The emulator doesn't count, and neither does a test of the same mod on a CDJ-850. Say exactly what you ran and where. "Not tested on a deck" is a fine answer.
- **Trust the code over the docs.** If you find a page that is wrong, fix it in the same pull request.
- **Start new source files** with an `SPDX-License-Identifier: GPL-2.0-or-later` comment, like the others.

## Open a pull request

Branch from `main` and keep each pull request to one topic. Two small ones are easier to review than one large one. Before you open it, run:

```sh
python3 -m pytest tests
```

In the description, say:

- what changes for the person using the deck
- how you tested it: tests, emulator, or a real deck
- what is still open

GitHub runs the tests. It doesn't check the version numbers here, so please check them yourself. Merging to `main` publishes the site, so only the owner merges.

By contributing, you agree that your work is released under this project's license, [GPL-2.0-or-later](LICENSE).
