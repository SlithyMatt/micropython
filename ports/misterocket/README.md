MicroPython port to the MiSTeRocket
===================================

This is a port of MicroPython to the [MiSTeRocket](https://github.com/SlithyMatt/misterocket),
a console core for the MiSTer with a Rocket88 8-bit CPU. It is built with the C SDK and the GCC
backend from [r88-backends](https://github.com/SlithyMatt/r88-backends), and gives a REPL on the
screen, with a PS/2 keyboard.

Building
--------

The Makefile looks for the toolchain in `../r88-build/install`, next to the MicroPython
repository. Set `R88_TOOLCHAIN` if it is somewhere else:

    $ make -j8 R88_TOOLCHAIN=/path/to/r88-gcc

This makes `build/micropython.R88`.

Running
-------

On the MiSTer, copy `micropython.R88` to `games/MiSTeRocket` and choose it with "Load Program"
in the core's menu. In the emulator:

    $ make run

If you start the emulator yourself, give it `--keyboard`, or press F9, or some of the keys will be
the controller's buttons.

`make run DISK=file.dat` also mounts a data disk.

`make test` runs MicroPython's test suite in the emulator. `MREMU` is the path of the emulator.

80 columns
----------

The text starts with 40 columns and 30 rows. For 80 columns and 60 rows, at 640x480, which is VGA's
resolution and timing:

    >>> import misterocket
    >>> misterocket.hires(True)

`misterocket.hires(False)` goes back. Both clear the screen. To always start with 80 columns, put those
two lines in `boot.py` on the data disk. Programs that call `misterocket.reset()`, like the example game,
go back to 40; press Ctrl-D to run `boot.py` again.

Over HDMI, integer scaling works better for 80-column text: every pixel is the same size, so the letters
are even. It's the default for 640x480 from v1.0-beta.5 of the core. The picture is then smaller than the
screen, at twice its size on a 1080p display. For a full-screen picture, set "640x480 Scale" to "Fit" in
the core's menu, but the pixels may be distorted.

Files
-----

If a data disk is mounted, with "Mount Data" in the core's menu, its FAT filesystem is at `/` when
MicroPython starts. `boot.py` and then `main.py` run from it if they are there, and `import` looks in
`/` and `/lib`. To use a disk that was mounted later, press Ctrl-D to restart MicroPython.

The easiest way to get a disk is to download `python.DAT` from the
[releases](https://github.com/SlithyMatt/micropython/releases). It's a 16 MB disk, already
formatted, with a text editor and an example game. Put it in `games/MiSTeRocket`. If you already have a `python.DAT`
there, don't replace it, or you'll lose the files on it.

The editor is described [below](#the-text-editor). The game is [Catch the falling stars](examples/stars.py), for one player with a controller. It takes
about 5 seconds to start:

    >>> import stars

Press Ctrl-C to leave it. Its source is also on the disk, as `/src/stars.py`.

If you want a different size, you can make a disk and format it yourself. The core can't make the
file, so make an empty one on a computer, of at least 64 KB, and put it in `games/MiSTeRocket`. For
example, for 64 MB on macOS or Linux:

    $ truncate -s 64M mydisk.DAT

or on Windows, with the size in bytes:

    > fsutil file createnew mydisk.DAT 67108864

Mount it, and format it in MicroPython. This erases everything in the file, so check that it isn't
another program's data:

    >>> import misterocket
    >>> misterocket.format_disk()

The file is an ordinary disk image with no partition table, so a computer can read and write it too.
On macOS (use a copy, or unmount it from the MiSTer first):

    $ hdiutil attach -imagekey diskimage-class=CRawDiskImage python.DAT

and on Linux, `sudo mount -o loop python.DAT /mnt`. FAT12, FAT16 and FAT32 images made elsewhere work
as well, with 512-byte sectors.

Close files that you write, or use `with`: the end of a file that is still open isn't on the disk
yet. Don't choose another file with "Mount Data" while one is open for writing.

The text editor
---------------

`edit`, on the data disk in the releases, is a text editor that works like nano:

    >>> import edit

It starts with a list of the files and folders on the disk. Choose one with the up and down arrows, and
press Enter to open it. `../` goes back to the folder before. Or type a name, which can be a new file in
that folder, or a path like `/games/game.py`. The next time, the list starts at the last file, so just
Enter opens it again.

Then type the text, and use these keys, where ^ is Ctrl:

| Key | |
|---|---|
| Arrows, Home, End, Page Up, Page Down | Move |
| F5 | Run the program: save it, exit, and run it at the prompt |
| ^O or ^S | Save |
| ^X | Exit. It asks first if there are changes to save. |
| ^W | Find. With nothing typed, find the last text again. |
| ^K, ^U | Cut a line, and paste. Several ^K in a row cut several lines. |
| ^T | Go to a line |
| ^R | Insert another file |
| ^C | Show where the cursor is |
| ^G | Help, with the other keys |

Unlike nano, it has no undo. After Enter, a new line is indented like the one before, and more after a
colon. It works with 40 or 80 columns. Files can be up to 256 KB, as the text is in SDRAM and not in
Python's memory.

F5 types `execfile("game.py")` at the prompt, which you can also do yourself. It runs a source file every
time, from any folder, and the program's variables are still there afterwards. Press Up and Enter to run it
again. Short programs need no `.mpy` file. `import game` works too, but only runs a program the first time,
or after the editor has saved it again.

When it exits, it clears the screen. To get back all of the memory it used, type `del edit` or press
Ctrl-D. F5 does that for you.

Its source is [`examples/edit.py`](examples/edit.py), which is also on the disk, as `/src/edit.py`.

Bigger programs: .mpy files
---------------------------

Compiling a `.py` file needs much more memory than running it. To import bigger modules, compile them
on a computer with MicroPython's `mpy-cross`, from this repository, and put the `.mpy` files on the
data disk:

    $ make -C ../../mpy-cross
    $ ../../mpy-cross/build/mpy-cross -msmall-int-bits=14 game.py

The option is needed: without it, `import` says "incompatible .mpy file". `main.py` must be a `.py`
file, but it can be just `import game`. If `game.py` is also on the disk, it's used instead of
`game.mpy`.

Characters outside ASCII in strings become UTF-8 when `mpy-cross` compiles them, so use `bytes`
for binary data.

Data in SDRAM
-------------

The `sdram` module stores bytes in the 30 MB of SDRAM that MicroPython doesn't use. Addresses start
from 0.

- `sdram.size()`: the size in bytes
- `sdram.read(address, n)`: returns `n` bytes
- `sdram.readinto(address, buf)`: fills a `bytearray`, an `array` or a
  `memoryview`, with no new memory
- `sdram.write(address, buf)`: writes `bytes`, a `str`, a `bytearray`, an `array` or a
  `memoryview`

Use a `memoryview` for part of a buffer: `sdram.readinto(0, memoryview(buf)[100:200])`.

It holds bytes, not Python objects; use `struct` for numbers. It isn't cleared at the start, and it
keeps its contents when MicroPython restarts (Ctrl-D).

Graphics, sprites, sound and controllers
----------------------------------------

These are in the `misterocket` module. This example moves a sprite with the controller, and plays a
note when A is pressed:

    import misterocket as m

    # A 16x16 sprite with 16 colors is 128 bytes: here, all of color 1.
    m.vram_fill(0x20000, 128, 0x11)
    m.palette(1, b"\xff\xc0\x00")
    m.rect(0, 200, 320, 40, 0x1c, True)

    x = 150
    while True:
        m.wait_frame()
        m.sprite(0, x, 184, 0x20000)
        buttons = m.joy()
        if buttons & m.LEFT:
            x -= 2
        if buttons & m.RIGHT:
            x += 2
        if m.pressed() & m.A:
            m.fm(0, 60)

[`examples/stars.py`](examples/stars.py) is a whole game.

Press Ctrl-C to stop it, and Ctrl-D or `m.reset()` to clear its graphics and sounds. In the emulator
with no game controller, press F9 to use the keyboard as one.

In the lists below, arguments with `=` can be left out, but they can't be given by name. A value out
of range raises `ValueError`. The [programmer's reference][io] has the details of the hardware.

[io]: https://github.com/SlithyMatt/misterocket/blob/main/docs/IO.md

**The screen** is 320x240 pixels. It has three layers, 0 to 2, with 0 at the back. At the start, layer 0
is a bitmap with 256 colors and layer 2 is the text. Color 0 is transparent in the layers and the
sprites.

- `wait_frame(n=1)`: waits for the start of the next frame, or the `n`th. There are 60 a second.
- `pixel(x, y, color)`: draws a pixel. `pixel(x, y)` returns its color, or `None` off the screen.
- `line(x1, y1, x2, y2, color)`
- `rect(x, y, width, height, color, fill=False)`
- `text(column, row, string, color=15)`: writes on the text layer, which has 40 columns and 30 rows, or
  80 and 60 with `hires(True)`, without moving the cursor. The color is entry `color * 16 + 1` of the palette.
- `cls()`: clears the text.
- `palette(first, colors)`: changes colors from number `first`, with three bytes for each: red, green and
  blue. At the start, a color's number is red (0-7) * 32 + green (0-7) * 4 + blue (0-3).
- `backdrop(color)`: the color behind everything
- `show(layer, on=True)`: shows or hides a layer, or the sprites with `show(SPRITES, on)`.
- `scroll(layer, x, y)`: scrolls a tile map. Bitmaps don't scroll.
- `bitmap(layer, address=0, bpp=8, palette=0)`: makes a layer a bitmap with 1, 2, 4 or 8 bits per pixel,
  for `pixel`, `line` and `rect` to draw on. With fewer than 8, its colors start from number
  `palette * 16`. It isn't cleared.
- `tilemap(layer, map, tiles, bpp=4, width=64, height=32, size=8)`: makes a layer a map of 8x8 or 16x16
  tiles, with the addresses of the map and of the tiles. The width and height are 32, 64 or 128 tiles.
- `hires(on)`: changes to 640x480 pixels, or back to 320x240, and clears the screen. At 640x480, layer 0
  is a bitmap with 2 bits per pixel, so it has colors 1 to 3 of the palette, which are blues until you
  change them.

**Video memory** is 256 KB, for the bitmap, tiles, maps and sprites. The bitmap uses 0 to 0x12BFF at the
start, and the text uses 0x1EC00 to 0x1FFFF, or 0x1AC00 to 0x1FFFF at 640x480. The rest is free.

- `vram_write(address, buf)`
- `vram_readinto(address, buf)`
- `vram_fill(address, length, value)`
- `vram_load(address, sdram_address, length)`: copies from the memory of the `sdram` module, which is the
  way to show big pictures: 75 KB takes 20 ms.

**Sprites** are numbered 0 to 511, with the lower ones in front.

- `sprite(n, x, y, address, width=16, height=16, bpp=4, palette=0, priority=2, flip=0)`: shows a sprite.
  Its graphics are at an address in video memory, which must be a multiple of 32. The sizes are 8, 16, 32
  or 64, with 4 or 8 bits per pixel. The priority is 0 for behind all the layers, 1 or 2 for in front of
  layer 0 or 1, and 3 for in front of the text. `flip` is 1 for left to right, 2 for upside down, or 3 for
  both.
- `sprite_move(n, x, y)`: this is faster than `sprite`.
- `sprite_hide(n)`, or `sprite_hide()` for all of them
- `collision()`: whether any two sprites touched in the last frame

**Sound** comes from 16 simple voices, 8 FM channels (a YM2151), and 8 channels for samples. Notes are MIDI
numbers: 60 is middle C.

- `psg(voice, frequency, volume=48, wave=PULSE, width=128, pan=0)`: plays a tone in Hz until it's changed,
  or stopped with `psg(voice)`. The volume is 0 to 63, and the wave is `PULSE`, `SAW`, `TRIANGLE` or
  `NOISE`. `pan` is -1 for the left, 1 for the right, or 0 for both.
- `hz(note)`: the frequency of a note
- `fm(channel, note)`: plays a note, from 13 to 108. `fm(channel)` releases it.
- `fm_patch(channel, patch)`: changes the instrument, with pairs of bytes: a YM2151 register for channel 0,
  and its value. `fm_patch(channel)` goes back to the first one, an electric piano.
- `fm_write(register, value)`
- `pcm(channel, sdram_address, length, rate=8000, volume=255, loop=None, bits=8, pan=0)`: plays signed
  samples, 8 or 16 bits, from the memory of the `sdram` module. The length is in samples. `loop` is the
  sample to go back to at the end. `pcm(channel)` stops it.
- `playing(channel)`: whether a channel is playing samples
- `mixer(psg, fm, pcm)`: the volumes of the three kinds of sound, 0 to 255

**Controllers** are numbered 0 to 5.

- `joy(player=0)`: the buttons held, as a sum of `UP`, `DOWN`, `LEFT`, `RIGHT`, `A`, `B`, `X`, `Y`, `L`, `R`,
  `SELECT` and `START`
- `pressed(player=0)`: the buttons pressed since the last call, even if they were released since
- `stick(player=0)`: the analog stick, as `(x, y)` from -127 to 127

`reset()` sets the graphics and sound to how they were at the start, and so does Ctrl-D.

**Speed:** each of these calls takes 3 or 4 ms, nearly all of it in Python, so a program can make about
four in a frame. A game with more to do can wait for two or three frames each time. The hardware does
the rest, so use sprites and scrolling for what moves. To clear the bitmap, `vram_fill(0, 76800, 0)` is
much faster than `rect`.

What's different here
---------------------

- `int` in C is 16 bits. Integers from -8192 to 8191 are small ints; larger ones are allocated on
  the heap, but there is no limit to their size. Indexes and lengths are at most 32767.
- Floats are single precision.
- The heap is about 12.4 KB, or 12 KB with a disk.
- `array` and `struct` use the C compiler's native sizes, so `"i"` and `"I"` are 2 bytes, and `"l"`
  and `"L"` are 4. Nothing is padded.
- Strings are bytes, not Unicode.
- File names can be up to 64 characters, from Latin-1. Files with other names show their short
  (8.3) names. There is no clock, so files are dated 1 January 2018.
- `time` has a resolution of one video frame.
- At the prompt, one blank line ends an indented block, as in standard Python. Other ports need three.

How it fits
-----------

The CPU sees 64 KB. Constants, the bank stubs and part of the heap are in the main bank,
`$0000-$9FFF`. Nearly all the code is in 8 KB banks that are mapped at `$A000` as they are called. The
SDK's window, `$C000-$DFFF`, has the rest of the heap, so don't give the SDK functions that use the
window a pointer into the heap. `$E000-$FDFF` has the C variables and the stack.

- A function can't be bigger than a bank, so `vmpart*.c` compile `py/vm.c` in three parts, each
  with some of the opcodes, and `mathport.c` has smaller versions of two C library functions.
- The program file can be up to 1 MB, as `sdram.c` uses the SDRAM after that.
- `disk.c` connects FatFs to the data disk. It also has the formatter, because FatFs's is bigger
  than a bank, and `ffunicode.c` replaces one with large tables.
- `editor.c` is the part of the text editor that has to be quick. Its text is in the last 1 MB of the
  SDRAM.
- `setjmp.s` has a `setjmp` and `longjmp` that save and restore the mapped bank.
- `bank.py` runs the toolchain's bank packer, `r88-bank`, and works around problems with it and
  the linker. They are described there.
- `MAIN_BANK_RESERVE` is the space to leave in the main bank for the heap. A smaller value leaves
  less memory, but more of the code in the main bank, where it is quicker to call.
