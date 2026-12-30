# Auto standby with a paused track (CDJ-350)

The deck also goes to standby when a USB track has been paused or cued for the time set in `UTILITY` > `AUTO STANDBY` (20, 40 or 60 minutes). Stock firmware only counts while nothing is loaded or playback has ended.

> Only run in the emulator so far, not on a real CDJ-350.

The stock timer reads the setting through `0x0C085554` once per 1 ms tick (pool `0x0C0DC820`), and every key press reads it through pool `0x0C0DCA04`. The payload redirects both. It keeps its own millisecond count in player states 5 (paused) and 6 (cued) on USB, clears it on a key press or in any other state, and makes the stock standby request at the stock limit (table `0x0C177A88`). There is no `UTILITY` item of its own: `AUTO STANDBY` OFF switches it off too. The CDJ-850 mod of the same name also changes the times and adds settings; that part is not ported.

Emulator check: the count runs while paused, returns to 0 on a key press and while playing, and with the count set near the limit the display shows `STANDBY`.
