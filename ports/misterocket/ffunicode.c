/*
 * This file is part of the MicroPython project, http://micropython.org/
 *
 * The MIT License (MIT)
 *
 * Copyright (c) 2026 SlithyMatt
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */


// FatFs's character conversions for Latin-1 only, where a character is its Unicode value,
// instead of lib/oofatfs/ffunicode.c, which has more than 1 KB of tables that would come
// out of the Python heap.  FatFs gives a file with other characters in its long name by
// its short name instead.

#include "lib/oofatfs/ff.h"

WCHAR ff_uni2oem(DWORD uni, WORD cp) {
    return uni < 0x100 ? uni : 0;
}

WCHAR ff_oem2uni(WCHAR oem, WORD cp) {
    return oem < 0x100 ? oem : 0;
}

DWORD ff_wtoupper(DWORD uni) {
    if ((uni >= 'a' && uni <= 'z') || (uni >= 0xe0 && uni <= 0xfe && uni != 0xf7)) {
        uni -= 0x20;
    }
    return uni;
}
