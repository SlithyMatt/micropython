#!/usr/bin/env python3
"""Run the toolchain's bank packer, r88-bank, and work around three problems.

    bank.py path/to/r88-bank [r88-bank's arguments]

1. Function pointers.  A pointer to a function in a code bank must be the address of
   its stub, in the main bank, so that it can be called with any bank mapped, and so
   that all pointers to the function are equal.  But r88-elf-ld uses the function's own
   address if the code that takes it is in the same bank.  It decides what is "the same
   bank" by output section, so this puts the code that takes such an address in a second
   output section, ".bank0<P>", that follows ".bank<P>" in the same page.

2. Reproducible builds.  r88-bank breaks ties by the addresses of Python objects, so
   its output changes from run to run.  This gives it serial numbers instead.

3. Far data.  r88-bank counts data in .far sections, which the linker puts after the code
   banks, as part of the main bank.
"""

import importlib.machinery
import importlib.util
import re
import sys


def load_packer(path):
    sys.dont_write_bytecode = True
    loader = importlib.machinery.SourceFileLoader("r88_bank", path)
    module = importlib.util.module_from_spec(importlib.util.spec_from_loader("r88_bank", loader))
    loader.exec_module(module)
    return module


def make_reproducible(packer):
    serials = {}
    keep = []  # so that no address is used again

    def serial(obj):
        if id(obj) not in serials:
            serials[id(obj)] = len(serials)
            keep.append(obj)
        return serials[id(obj)]

    packer.id = serial
    packer.Unit.__hash__ = serial


def choose_sections(packer, objs):
    """Returns the units to move to the second output section of their bank."""
    conflicts = {}
    for obj in objs:
        for unit in obj.units.values():
            if not unit.code or unit.place in (None, "main"):
                continue
            for kind, target, _, is_func, name in unit.refs:
                if (
                    is_func
                    and target.place == unit.place
                    and kind in (packer.R_16, packer.R_LO8, packer.R_HI8)
                ):
                    if packer.find(unit) is packer.find(target):
                        raise packer.Error(
                            "%s takes the address of %s, which can't be separated from it: put"
                            " one of them in the main bank" % (unit.label(), name)
                        )
                    conflicts.setdefault(packer.find(unit), set()).add(packer.find(target))
                    conflicts.setdefault(packer.find(target), set()).add(packer.find(unit))

    # Two-colour the graph of conflicts.
    moved = {}
    for first in conflicts:
        if first in moved:
            continue
        moved[first] = True
        todo = [first]
        while todo:
            group = todo.pop()
            for other in conflicts[group]:
                if other not in moved:
                    moved[other] = not moved[group]
                    todo.append(other)
                elif moved[other] == moved[group]:
                    raise packer.Error("can't separate %s and %s" % (group.label(), other.label()))
    return {
        unit
        for obj in objs
        for unit in obj.units.values()
        if unit.code and moved.get(packer.find(unit))
    }


def split_banks(packer, objs, text):
    lines = {}
    for unit in choose_sections(packer, objs):
        line = "    %s(%s)\n" % (unit.obj.pattern, unit.name)
        lines.setdefault(unit.place, []).append(line)

    for page, moved in sorted(lines.items()):
        pattern = r"  \.bank%d (0x\w+) : AT \((0x\w+)\)\n  \{\n(.*?)  \}\n" % page
        match = re.search(pattern, text, re.S)
        if not match:
            raise packer.Error("bank.py doesn't understand the script for bank %d" % page)
        vma, lma, body = match.groups()
        second = ""
        for line in sorted(moved):
            if body.count(line) != 1:
                raise packer.Error("bank.py can't find %s in bank %d" % (line.strip(), page))
            body = body.replace(line, "")
            second += line
        size = "SIZEOF(.bank%d)" % page
        text = (
            text[: match.start()]
            + "  .bank%d %s : AT (%s)\n  {\n%s  }\n" % (page, vma, lma, body)
            + "  .bank0%d %s + %s : AT (%s + %s)\n  {\n%s  }\n"
            % (page, vma, size, lma, size, second)
            + text[match.end() :]
        )
    return text


def main():
    packer = load_packer(sys.argv[1])
    make_reproducible(packer)
    original_script = packer.script

    def script(objs, banks, *args):
        text = original_script(objs, banks, *args)
        if banks is not None:
            text = split_banks(packer, objs, text)
        # The sdram module uses the rest of the SDRAM: see SDRAM_START in sdram.c.
        return text + 'ASSERT(__data_load + __data_size + SIZEOF(.far.rodata) <= 0x100000, "the program is over 1 MB")\n'

    packer.script = script
    original_plan = packer.plan

    def plan(objs, *args):
        for obj in objs:
            for unit in obj.units.values():
                if unit.name.startswith(".far."):
                    unit.data = False
        return original_plan(objs, *args)

    packer.plan = plan
    return packer.main(sys.argv[2:])


if __name__ == "__main__":
    sys.exit(main())
