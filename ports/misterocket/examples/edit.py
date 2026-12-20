# A text editor with nano's keys.
#
# The data disk in the releases has it already: start it with "import edit". If you change
# it, compile it with mpy-cross and put edit.mpy on the disk, as the README describes.
#
# The _edit module, which is built in, has the text, draws it and does the keys for moving and
# typing. This does the rest: the files and the other keys.

import _edit
import micropython
import misterocket as m
import os
import sys

HELP = """Editing
  Arrows, Home, End, PgUp, PgDn
  ^A ^E  Start or end of the line
  ^Y ^V  Page up or down
  ^K     Cut the line. Repeat for more.
  ^U     Paste what was cut
  ^D     Delete the next character
  Tab    4 spaces

Files
  ^O ^S  Save
  ^R     Insert another file
  ^X     Exit
  F5     Save, exit and run

Finding
  ^W     Find. Empty: the last one again
  ^T     Go to a line
  ^C     Where the cursor is

^ is the Ctrl key."""

name = ""
found = ""
crlf = False  # whether the file has Windows line endings
cols = 80


def bars():
    m.vram_fill(0, 76800, 0)
    m.rect(0, 0, 640, 8, 3, True)
    m.text(1, 0, name or "New file")
    row = 58 if cols == 80 else 28
    m.text(0, row, "^G Help ^O Save ^W Find ^K Cut   F5 Run")
    m.text(0, row + 1, "^X Exit ^R Read ^T Line ^U Paste")


def load(path):
    # Insert a file at the cursor, and return a message.
    global crlf
    try:
        with open(path, "rb") as f:
            while True:
                buf = f.read(512)
                if not buf:
                    return "Read " + path
                if b"\r\n" in buf:
                    crlf = True
                if crlf:
                    buf = buf.replace(b"\r", b"")
                if not _edit.insert(buf):
                    return "Too big: only the start was read"
    except OSError as e:
        if e.errno != 2:
            return "Can't read it: error %d" % e.errno
    try:
        os.stat(path)
        return "Can't read it: it's a folder"
    except OSError:
        return "New file"


def save(path=None):
    # Returns whether it was saved, and a message.
    global name
    path = path or _edit.ask("Save as: ", name)
    if not path:
        return False, "Not saved"
    # Write another file first, so that the old one is still there if the disk is full.
    temp = path + ".tmp"
    try:
        with open(temp, "wb") as f:
            pos = 0
            end = b"\n"
            while True:
                buf = _edit.read(pos, 512)
                if not buf:
                    break
                pos += len(buf)
                end = buf[-1:]
                f.write(buf.replace(b"\n", b"\r\n") if crlf else buf)
            if end != b"\n":
                f.write(b"\r\n" if crlf else b"\n")
        try:
            os.remove(path)
        except OSError:
            pass
        os.rename(temp, path)
    except OSError as e:
        try:
            os.remove(temp)
        except OSError:
            pass
        return False, "The disk is full" if e.errno == 28 else "Can't save it: error %d" % e.errno
    name = path
    _edit.state(False)
    # So that the next import of it runs the new version.
    sys.modules.pop(path.rsplit("/", 1)[-1].rsplit(".", 1)[0], None)
    return True, "Saved"


def key_in(prompt, keys):
    m.text(0, 57 if cols == 80 else 27, "%-39s" % prompt)
    while True:
        key = sys.stdin.read(1).lower()
        if key in keys:
            return key


def edit():
    global name, found, cols
    try:
        m.text(40, 0, "")
    except ValueError:
        cols = 40
    m.cls()
    try:
        print("\n\nFiles here:\n")
        print("  ".join(os.listdir()))
    except OSError:
        print("There is no disk, so nothing can be saved.")
    # sys.argv has the last file, so that Enter opens it again after running it.
    last = sys.argv[0] if sys.argv else ""
    name = _edit.ask("File to edit%s: " % (last and " [%s]" % last), "")
    if name is None:
        return
    name = name or last
    _edit.clear()
    message = load(name) if name else "New file"
    if message[0] == "C":  # it can't be read, so don't write to it either
        name = ""
    _edit.goto(1)
    _edit.state(message[0] == "T")  # don't lose the rest of a big file without asking
    m.cls()
    bars()
    while True:
        key = _edit.run(message)
        message = ""
        if key == 24:  # ^X
            if not _edit.state()[0]:
                return
            key = key_in("Save the changes? Y, N or ^C: ", "yn\x03")
            if key == "n":
                return
            if key == "y":
                ok, message = save()
                if ok:
                    return
                bars()
        elif key == 338:  # F5
            ok = True
            if not name or _edit.state()[0]:
                ok, message = save(name)
            if ok:
                # At the prompt, this module's memory can be freed first.
                _edit.type("del edit\rexecfile(%r)\r" % name)
                return
            bars()
        elif key == 15 or key == 19:  # ^O, ^S
            message = save()[1]
            bars()
        elif key == 18:  # ^R
            path = _edit.ask("File to insert: ", "")
            if path:
                message = load(path)
        elif key == 23:  # ^W
            text = _edit.ask("Find: ", "")
            if text is not None:
                found = text or found
                if not _edit.find(found):
                    message = "Not found"
        elif key == 20:  # ^T
            try:
                _edit.goto(int(_edit.ask("Go to line: ", "")))
            except (TypeError, ValueError):
                pass
        elif key == 3:  # ^C
            message = "Line %d of %d, column %d" % (_edit.state()[1], _edit.state()[3], _edit.state()[2])
        elif key == 21:  # ^U
            message = "There's no room"
        elif key == 7:  # ^G
            m.cls()
            print(HELP)
            key_in("Press Enter", "\r\n")
            m.cls()
            bars()


micropython.kbd_intr(-1)  # Ctrl-C is a key here
try:
    edit()
finally:
    if name:
        sys.argv[:] = [name]
    micropython.kbd_intr(3)
    m.vram_fill(0, 76800, 0)
    m.cls()

# Free the memory, and let "import edit" start it again.
sys.modules.pop(__name__, None)
globals().clear()
