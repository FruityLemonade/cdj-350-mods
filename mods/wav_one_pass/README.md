# WAV decode in one pass (CDJ-350)

The USB WAV decoder reads each block of file PCM once and writes it to the decode buffer once, as big-endian 16-bit stereo, with one 32-bit store per frame. Stock firmware copies the block into the uncached buffer and then byte-swaps that buffer in place. The decoded audio does not change.

> Only run in the emulator and the SH-2A interpreter so far, not on a real CDJ-350. The CDJ-850 version plays on a real CDJ-850. How much time it saves on a deck has not been measured.

This is the port of [the CDJ-850's `wav_one_pass`](https://github.com/FruityLemonade/cdj-850-mods/tree/main/mods/wav_one_pass), whose README explains the stock decoder and the loops. The CDJ-350 addresses (MAIN 1.14):

| What | Address |
|---|---|
| `wav_decode_block`, redirected at its entry (10 bytes) | `0x0C0563EA`, continues at `0x0C0563F4` |
| pointer to the file record | `0x0C9B4670` |
| file position, file handle | `0x0C9B473C`, `0x0C9B46EC` |
| helpers called in the stock order | `0x0C0566EC`, `0x0C05668E`, `0x0C0566FC` |
| channels, bits in the record | `+826`, `+73` |

16- and 24-bit, mono and stereo, take the new loops (`payload/wav1_loops.s`). Every other format and an unaligned destination go to the moved stock entry (`payload/stock.S`), and so does every call in the service modes.

`tests/test_cdj350_wav_one_pass.py` runs the stock and the patched function on the interpreter with the USB read stubbed and compares the result, the frame count, the file position and every decoded byte. It also checks that the payload never loads from the uncached buffer.
