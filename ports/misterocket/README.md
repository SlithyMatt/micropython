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

Files
-----

If a data disk is mounted, with "Mount Data" in the core's menu, its FAT filesystem is at `/` when
MicroPython starts. `boot.py` and then `main.py` run from it if they are there, and `import` looks in
`/` and `/lib`. To use a disk that was mounted later, press Ctrl-D to restart MicroPython.

The easiest way to get a disk is to download `python.DAT` from the
[releases](https://github.com/SlithyMatt/micropython/releases). It's an empty 16 MB disk, already
formatted. Put it in `games/MiSTeRocket`. If you already have a `python.DAT` there, don't replace it,
or you'll lose the files on it.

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

The `sdram` module stores bytes in the 31 MB of SDRAM that MicroPython doesn't use. Addresses start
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

What's different here
---------------------

- `int` in C is 16 bits. Integers from -8192 to 8191 are small ints; larger ones are allocated on
  the heap, but there is no limit to their size. Indexes and lengths are at most 32767.
- Floats are single precision.
- The heap is about 14 KB, or 13.5 KB with a disk.
- `array` and `struct` use the C compiler's native sizes, so `"i"` and `"I"` are 2 bytes, and `"l"`
  and `"L"` are 4. Nothing is padded.
- Strings are bytes, not Unicode.
- File names can be up to 64 characters, from Latin-1. Files with other names show their short
  (8.3) names. There is no clock, so files are dated 1 January 2018.
- `time` has a resolution of one video frame.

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
- `setjmp.s` has a `setjmp` and `longjmp` that save and restore the mapped bank.
- `bank.py` runs the toolchain's bank packer, `r88-bank`, and works around problems with it and
  the linker. They are described there.
- `MAIN_BANK_RESERVE` is the space to leave in the main bank for the heap. A smaller value leaves
  less memory, but more of the code in the main bank, where it is quicker to call.
