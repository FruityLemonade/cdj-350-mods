# Loop load reset (CDJ-350)

Loading a track clears the previous track's loop. On stock firmware, `RELOOP` starts the old loop's points again after a load.

> Only run in the emulator so far. The [CDJ-850 version](https://github.com/FruityLemonade/cdj-850-mods/tree/main/mods/loop_load_reset) works on a real CDJ-850.

`player_track_load` (`0x0C0C985E`) ends with the loop exit `0x0C0CBF68`, called through pool word `0x0C0C9EC0`. That exit keeps the points for `RELOOP`. The payload calls it and then clears `0x0CD48BD0` (a loop point exists) and `0x0CD48BD2` (loop flag 2).

Emulator check with the whole Experimental build: set a loop, leave it, load another track from the list. Both bytes are 0 and a new loop works as before. Skipping with `TRACK SEARCH` does not go through that load, so there `RELOOP` still returns to the loop in the track it was set in, as on stock.
