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
folder = "/"  # the one that names without a "/" at the start are in
found = ""
crlf = False  # whether the file has Windows line endings
cols = 80


def bars(
    title=None,
    help1="^G Help ^O Save ^W Find ^K Cut   F5 Run",
    help2="^X Exit ^R Read ^T Line ^U Paste",
):
    m.vram_fill(0, 76800, 0)
    m.rect(0, 0, 640, 8, 3, True)
    m.text(1, 0, title or name or "New file")
    row = 58 if cols == 80 else 28
    m.text(0, row, help1)
    m.text(0, row + 1, help2)


def full(path):
    # The path from the root, without any "..".
    parts = []
    for part in (path if path[0] == "/" else folder + "/" + path).split("/"):
        if part == "..":
            if parts:
                parts.pop()
        elif part and part != ".":
            parts.append(part)
    return "/" + "/".join(parts)


def is_folder(path):
    try:
        return os.stat(path)[0] == 0x4000
    except OSError:
        return False


def pick(last):
    # Choose a file.  Returns its path, "" for a new file with no name yet, or None to exit.
    global folder
    folder = os.getcwd()
    if last:
        last = full(last)
        folder, last = last.rsplit("/", 1)
        folder = folder or "/"
        if not is_folder(folder):
            folder = "/"
    while True:
        m.cls()
        bars(folder, "Arrows, Enter: open   ^X Exit", "Or type a name, which can be a new one")
        # The list goes where the text will, as there can be more names than fit in the heap.
        _edit.clear()
        _edit.insert("(New file)")
        count = at = 1
        message = ""
        try:
            if folder != "/":
                _edit.insert("\n../")
                count = 2
            for kind in (0x4000, 0x8000):  # folders, then files
                for entry in os.ilistdir(folder):
                    if entry[1] == kind:
                        _edit.insert("\n" + entry[0] + ("/" if kind == 0x4000 else ""))
                        count += 1
                        if entry[0] == last:
                            at = count
        except OSError as e:
            message = "Can't read it: error %d" % e.errno
        _edit.goto(at)
        while True:
            key, path = _edit.pick(message)
            message = ""
            if key == 24 or key == 3:  # ^X, ^C
                return None
            if key == 13 or key == 10:
                if _edit.state()[1] == 1:
                    return ""
            elif 32 < key < 127:
                path = _edit.ask("File name: ", chr(key))
                if not path:
                    continue
            else:
                continue
            path = full(path)
            if not is_folder(path):
                return path
            # Coming back from a folder, start at it.
            last = folder.rsplit("/", 1)[-1]
            folder = path
            break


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
    return "Can't read it: it's a folder" if is_folder(path) else "New file"


def save(path=None):
    # Returns whether it was saved, and a message.
    global name
    path = path or _edit.ask("Save as: ", name)
    if not path:
        return False, "Not saved"
    path = full(path)
    if is_folder(path):
        return False, "That's a folder"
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
    # sys.argv has the last file, so that Enter opens it again after running it.
    name = pick(sys.argv[0] if sys.argv else "")
    if name is None:
        return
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
                message = load(full(path))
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
