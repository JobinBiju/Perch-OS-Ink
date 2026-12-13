#pragma once
// Waveform tables for the Sticky's SSD1677 that come from elsewhere.
//
// stickyText: the FreeInk SDK's one-pass reader text table for the Sticky (lut_sticky_text in
// libs/display/FreeInkDisplay/src/lut/Ssd1677Luts.h, at commit 58ee439d of github.com/ma-r-s/freeink-sdk), unchanged.
// Every pixel is driven to where it should end, in one refresh, by its pair of bits: (new frame, other plane)
//   00 black   10 white that was white (held, a touch only)   01 grey   11 white that was dark (driven white)
// Bytes 0..49 the levels of five rows, 50..99 the frame counts of ten groups, 100..104 frame rates, then the drive
// voltages (gate, source high 1 and 2, source low, common) that the SDK writes with it; here they are sent only when
// asked for ("lut volts 1"), since this driver otherwise leaves the voltages as the factory waveform sets them.
//
// Copyright (c) 2026 FreeInk. MIT License:
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
// documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
// rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
// permit persons to whom the Software is furnished to do so, subject to the following conditions:
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
// Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
// OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#include <stdint.h>

namespace luts {

constexpr uint8_t stickyText[110] = {
    0x15, 0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xA9, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0A, 0xAA, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x03, 0x01, 0x02, 0x02, 0x00, 0x02, 0x08, 0x02, 0x08, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x33, 0x33, 0x33, 0x33, 0x33, 0x17, 0x41, 0xA8, 0x32, 0x30,
};

}  // namespace luts
