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

// Replacements for the C library's functions that don't fit in an 8 KB code bank.

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

static double powi(double x, unsigned int n) {
    double r = 1;
    for (; n; n >>= 1) {
        if (n & 1) {
            r *= x;
        }
        x *= x;
    }
    return r;
}

float powf(float x, float y) {
    if (y == 0 || x == 1) {
        return 1;
    }
    if (isnan(x) || isnan(y)) {
        return NAN;
    }
    float ax = fabsf(x);
    if (isinf(y)) {
        return ax == 1 ? 1 : (ax > 1) == (y > 0) ? INFINITY : 0;
    }

    float ay = fabsf(y);
    float yi = truncf(ay);
    bool is_int = yi == ay;
    // Floats from 2**24 up are all even.
    bool is_odd = is_int && ay < 16777216.0f && ((uint32_t)ay & 1);
    float r;
    if (x == 0 || isinf(x)) {
        r = (x == 0) == (y > 0) ? 0 : INFINITY;
    } else if (x < 0 && !is_int) {
        return NAN;
    } else if (ay <= 1024) {
        // The integer part by multiplication, which is exact for small integers.
        double p = powi(ax, (unsigned int)yi);
        if (!is_int) {
            p *= expf((ay - yi) * logf(ax));
        }
        r = y < 0 ? 1 / p : p;
    } else {
        r = expf(y * logf(ax));
    }
    return signbit(x) && is_odd ? -r : r;
}

// Reduces x to y[0] + y[1] within pi/4 of 0, and returns the number of multiples of
// pi/2 taken away, for the C library's sinf, cosf and tanf.
int32_t __rem_pio2f(float x, float *y) {
    if (!(fabsf(x) < 4.0e8f)) {
        // A float this big is many times pi from the next one.
        y[0] = y[1] = NAN;
        return 0;
    }
    double n = (double)x * 6.36619772367581382433e-01;
    int32_t k = (int32_t)(n < 0 ? n - 0.5 : n + 0.5);
    // pi/2 in two parts, the first with few enough bits that k times it is exact.
    double r = (double)x - k * 1.57079631090164184570e+00 - k * 1.58932547735281966916e-08;
    y[0] = (float)r;
    y[1] = (float)(r - y[0]);
    return k;
}
