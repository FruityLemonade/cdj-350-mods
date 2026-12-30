# track_list (CDJ-350 MAIN 1.14): BPM, key, match marks and a filter in the track lists

> Only run in the emulator so far.

Needs `browse`, and `info_order` for the keys. On USB tracks from a rekordbox export:

- A list sorted by BPM shows the BPM before each title (`128 Title`), one sorted by key shows the key (`8A Title`). In the list's own order only the marks show.
- Keys sort around the Camelot wheel instead of by rekordbox's key IDs.
- A mark before the title compares the track with the loaded one: `=` the key fits, `:` the BPM fits, `+` both. A BPM fits within 6 % of the BPM that is playing, tempo fader included. A key fits when it is the same, one step around the wheel, or the same number's other letter.
- Played tracks get the display's filled star instead of `*`.

The marks are made when the list is built or scrolled, so they follow another track or tempo from then on.

## Filter

Hold `BPM LOCK` and press `BACK` for `FILTER BPM`, `FILTER KEY`, `FILTER BOTH` and `FILTER OFF`. Every USB track list then has only the tracks a mark would stand in front of, in the order `SORT` gives. Needs `beat_jump`, which reads the buttons.

- The loaded track always stays in the list. When no track fits, the list stays whole and the display says `NONE FIT`.
- A filter the loaded track has no BPM or key for is skipped. Without a loaded track the display says `NO TRACK`.
- After you load another track, the open list is compared with that one and starts at the top. The tempo fader changes the marks, but the list only at the next filter step or load.
- `SEARCH` follows the filtered list the track was loaded from.
- Not saved: off after power-on.

The stock handlers count a list's rows before the filter takes some out, so the reply to the browser is corrected (`browse_reply`). Otherwise the knob scrolls past the end.

The code is in `browse` (`browse.c`, `title_label`), because it reads the open list that `browse` keeps for `SORT`. This mod switches it on, so a build without it is unchanged.

Based on [list-view and match-filter](https://github.com/irvingjrrr-debug/cdjs-350-mod/tree/main/src/library/list-view) by irvingjrrr-debug (GPL-2.0-or-later).
