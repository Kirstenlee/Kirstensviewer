/**
 * @file kvj2kgpu.cpp
 * @brief OpenCL JPEG2000 texture decoder: tier-1 and everything after, on the GPU
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 *
 * The tier-1 kernel embedded below is a port of the code-block decoder of
 * OpenJPEG 2.5.4 (t1.c, mqc.c) and remains under the OpenJPEG license:
 *
 *   The copyright in this software is being made available under the 2-clauses
 *   BSD License. This software may be subject to other third party and
 *   contributor rights, including patent rights, and no such rights are granted
 *   under this license.
 *
 *   Copyright (c) 2002-2014, Universite catholique de Louvain (UCL), Belgium
 *   Copyright (c) 2002-2014, Professor Benoit Macq
 *   Copyright (c) 2001-2003, David Janssens
 *   Copyright (c) 2002-2003, Yannick Verschueren
 *   Copyright (c) 2003-2007, Francois-Olivier Devaux
 *   Copyright (c) 2003-2014, Antonin Descampe
 *   Copyright (c) 2005, Herve Drolon, FreeImage Team
 *   Copyright (c) 2007, Callum Lerwick <seg@haxxed.com>
 *   Copyright (c) 2012, Carl Hetherington
 *   Copyright (c) 2017, IntoPIX SA <support@intopix.com>
 *   All rights reserved.
 *
 *   Redistribution and use in source and binary forms, with or without
 *   modification, are permitted provided that the following conditions
 *   are met:
 *   1. Redistributions of source code must retain the above copyright
 *      notice, this list of conditions and the following disclaimer.
 *   2. Redistributions in binary form must reproduce the above copyright
 *      notice, this list of conditions and the following disclaimer in the
 *      documentation and/or other materials provided with the distribution.
 *
 *   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS `AS IS'
 *   AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 *   IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 *   ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 *   LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 *   CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 *   SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 *   INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 *   CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 *   ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *   POSSIBILITY OF SUCH DAMAGE.
 */

#include "llviewerprecompiledheaders.h"

#include "kvj2kgpu.h"
#include "kvopencl.h"
#include "llimagej2coj.h"
#include "llviewercontrol.h"
#include "llerror.h"

#include <algorithm>
#include <chrono>
#include <cstring>

// +--------------------------------------------------------------------------+
// | KVJ2KGpu - OpenCL JPEG2000 decoder                                       |
// |                                                                          |
// | Origin tags:  [S24] S24-written. The tier-1 kernel text in KERNELS is    |
// |               derived from OpenJPEG (BSD-2, notice above).               |
// | Sections:     KERNELS | HELPERS | LIFETIME | DECODE | READBACK           |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | KERNELS - OpenCL C source, handed to clCreateProgramWithSource as an     |
// | array of pieces (each stays under the compiler's string literal limit)   |
// +--------------------------------------------------------------------------+

namespace
{
    constexpr size_t kNumKernelPieces = 4;

    // [S24] the program text, split to stay under the MSVC string literal limit
    const char* kKernelPieces[kNumKernelPieces] = {
// ---- k0_head.cl ----
R"CLC(/* KVJ2KGpu OpenCL program: contraction off so the 9/7 float lifting rounds exactly like OpenJPEG */
#pragma OPENCL FP_CONTRACT OFF

/* one captured code-block as the kernels see it (host side builds it from sl_gpu_block_t) */
typedef struct { uint off, len, passes, numbps, orient, w, h, outoff, x, y, comp, stepbits; } rec_t;

)CLC",
// ---- k1_tables.cl ----
R"CLC(/* generated tables */
__constant ushort QE[94]={0x5601,0x5601,0x3401,0x3401,0x1801,0x1801,0x0ac1,0x0ac1,0x0521,0x0521,0x0221,0x0221,0x5601,0x5601,0x5401,0x5401,0x4801,0x4801,0x3801,0x3801,0x3001,0x3001,0x2401,0x2401,0x1c01,0x1c01,0x1601,0x1601,0x5601,0x5601,0x5401,0x5401,0x5101,0x5101,0x4801,0x4801,0x3801,0x3801,0x3401,0x3401,0x3001,0x3001,0x2801,0x2801,0x2401,0x2401,0x2201,0x2201,0x1c01,0x1c01,0x1801,0x1801,0x1601,0x1601,0x1401,0x1401,0x1201,0x1201,0x1101,0x1101,0x0ac1,0x0ac1,0x09c1,0x09c1,0x08a1,0x08a1,0x0521,0x0521,0x0441,0x0441,0x02a1,0x02a1,0x0221,0x0221,0x0141,0x0141,0x0111,0x0111,0x0085,0x0085,0x0049,0x0049,0x0025,0x0025,0x0015,0x0015,0x0009,0x0009,0x0005,0x0005,0x0001,0x0001,0x5601,0x5601};
__constant uchar NMPS[94]={2,3,4,5,6,7,8,9,10,11,76,77,14,15,16,17,18,19,20,21,22,23,24,25,26,27,58,59,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,59,60,61,62,63,64,65,66,67,68,69,70,71,72,73,74,75,76,77,78,79,80,81,82,83,84,85,86,87,88,89,90,91,90,91,92,93};
__constant uchar NLPS[94]={3,2,12,13,18,19,24,25,58,59,66,67,13,12,28,29,28,29,28,29,34,35,36,37,40,41,42,43,29,28,28,29,30,31,32,33,34,35,36,37,38,39,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,59,60,61,62,63,64,65,66,67,68,69,70,71,72,73,74,75,76,77,78,79,80,81,82,83,84,85,86,87,92,93};
__constant uchar LZC[2048]={
    0, 1, 3, 3, 1, 2, 3, 3, 5, 6, 7, 7, 6, 6, 7, 7, 0, 1, 3, 3, 1, 2, 3, 3, 5, 6, 7, 7, 6, 6, 7, 7,
    5, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 5, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    1, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7, 1, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7,
    6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7, 3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7, 3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    1, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7, 1, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7,
    6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    2, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7, 2, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7,
    6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7, 3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7, 3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    0, 1, 5, 6, 1, 2, 6, 6, 3, 3, 7, 7, 3, 3, 7, 7, 0, 1, 5, 6, 1, 2, 6, 6, 3, 3, 7, 7, 3, 3, 7, 7,
    3, 3, 7, 7, 3, 3, 7, 7, 4, 4, 7, 7, 4, 4, 7, 7, 3, 3, 7, 7, 3, 3, 7, 7, 4, 4, 7, 7, 4, 4, 7, 7,
    1, 2, 6, 6, 2, 2, 6, 6, 3, 3, 7, 7, 3, 3, 7, 7, 1, 2, 6, 6, 2, 2, 6, 6, 3, 3, 7, 7, 3, 3, 7, 7,
    3, 3, 7, 7, 3, 3, 7, 7, 4, 4, 7, 7, 4, 4, 7, 7, 3, 3, 7, 7, 3, 3, 7, 7, 4, 4, 7, 7, 4, 4, 7, 7,
    5, 6, 8, 8, 6, 6, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 5, 6, 8, 8, 6, 6, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8,
    7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8,
    6, 6, 8, 8, 6, 6, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 6, 6, 8, 8, 6, 6, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8,
    7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8,
    1, 2, 6, 6, 2, 2, 6, 6, 3, 3, 7, 7, 3, 3, 7, 7, 1, 2, 6, 6, 2, 2, 6, 6, 3, 3, 7, 7, 3, 3, 7, 7,
    3, 3, 7, 7, 3, 3, 7, 7, 4, 4, 7, 7, 4, 4, 7, 7, 3, 3, 7, 7, 3, 3, 7, 7, 4, 4, 7, 7, 4, 4, 7, 7,
    2, 2, 6, 6, 2, 2, 6, 6, 3, 3, 7, 7, 3, 3, 7, 7, 2, 2, 6, 6, 2, 2, 6, 6, 3, 3, 7, 7, 3, 3, 7, 7,
    3, 3, 7, 7, 3, 3, 7, 7, 4, 4, 7, 7, 4, 4, 7, 7, 3, 3, 7, 7, 3, 3, 7, 7, 4, 4, 7, 7, 4, 4, 7, 7,
    6, 6, 8, 8, 6, 6, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 6, 6, 8, 8, 6, 6, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8,
    7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8,
    6, 6, 8, 8, 6, 6, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 6, 6, 8, 8, 6, 6, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8,
    7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8, 7, 7, 8, 8,
    0, 1, 3, 3, 1, 2, 3, 3, 5, 6, 7, 7, 6, 6, 7, 7, 0, 1, 3, 3, 1, 2, 3, 3, 5, 6, 7, 7, 6, 6, 7, 7,
    5, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 5, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    1, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7, 1, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7,
    6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7, 3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7, 3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    1, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7, 1, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7,
    6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    2, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7, 2, 2, 3, 3, 2, 2, 3, 3, 6, 6, 7, 7, 6, 6, 7, 7,
    6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 6, 6, 7, 7, 6, 6, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7, 3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7, 3, 3, 4, 4, 3, 3, 4, 4, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8,
    0, 3, 1, 4, 3, 6, 4, 7, 1, 4, 2, 5, 4, 7, 5, 7, 0, 3, 1, 4, 3, 6, 4, 7, 1, 4, 2, 5, 4, 7, 5, 7,
    1, 4, 2, 5, 4, 7, 5, 7, 2, 5, 2, 5, 5, 7, 5, 7, 1, 4, 2, 5, 4, 7, 5, 7, 2, 5, 2, 5, 5, 7, 5, 7,
    3, 6, 4, 7, 6, 8, 7, 8, 4, 7, 5, 7, 7, 8, 7, 8, 3, 6, 4, 7, 6, 8, 7, 8, 4, 7, 5, 7, 7, 8, 7, 8,
    4, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8, 4, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8,
    1, 4, 2, 5, 4, 7, 5, 7, 2, 5, 2, 5, 5, 7, 5, 7, 1, 4, 2, 5, 4, 7, 5, 7, 2, 5, 2, 5, 5, 7, 5, 7,
    2, 5, 2, 5, 5, 7, 5, 7, 2, 5, 2, 5, 5, 7, 5, 7, 2, 5, 2, 5, 5, 7, 5, 7, 2, 5, 2, 5, 5, 7, 5, 7,
    4, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8, 4, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8,
    5, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8,
    3, 6, 4, 7, 6, 8, 7, 8, 4, 7, 5, 7, 7, 8, 7, 8, 3, 6, 4, 7, 6, 8, 7, 8, 4, 7, 5, 7, 7, 8, 7, 8,
    4, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8, 4, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8,
    6, 8, 7, 8, 8, 8, 8, 8, 7, 8, 7, 8, 8, 8, 8, 8, 6, 8, 7, 8, 8, 8, 8, 8, 7, 8, 7, 8, 8, 8, 8, 8,
    7, 8, 7, 8, 8, 8, 8, 8, 7, 8, 7, 8, 8, 8, 8, 8, 7, 8, 7, 8, 8, 8, 8, 8, 7, 8, 7, 8, 8, 8, 8, 8,
    4, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8, 4, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8,
    5, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8, 5, 7, 5, 7, 7, 8, 7, 8,
    7, 8, 7, 8, 8, 8, 8, 8, 7, 8, 7, 8, 8, 8, 8, 8, 7, 8, 7, 8, 8, 8, 8, 8, 7, 8, 7, 8, 8, 8, 8, 8,
    7, 8, 7, 8, 8, 8, 8, 8, 7, 8, 7, 8, 8, 8, 8, 8, 7, 8, 7, 8, 8, 8, 8, 8, 7, 8, 7, 8, 8, 8, 8, 8
};
__constant uchar LSC[256]={
    0x9, 0x9, 0xa, 0xa, 0x9, 0x9, 0xa, 0xa, 0xc, 0xc, 0xd, 0xb, 0xc, 0xc, 0xd, 0xb,
    0x9, 0x9, 0xa, 0xa, 0x9, 0x9, 0xa, 0xa, 0xc, 0xc, 0xb, 0xd, 0xc, 0xc, 0xb, 0xd,
    0xc, 0xc, 0xd, 0xd, 0xc, 0xc, 0xb, 0xb, 0xc, 0x9, 0xd, 0xa, 0x9, 0xc, 0xa, 0xb,
    0xc, 0xc, 0xb, 0xb, 0xc, 0xc, 0xd, 0xd, 0xc, 0x9, 0xb, 0xa, 0x9, 0xc, 0xa, 0xd,
    0x9, 0x9, 0xa, 0xa, 0x9, 0x9, 0xa, 0xa, 0xc, 0xc, 0xd, 0xb, 0xc, 0xc, 0xd, 0xb,
    0x9, 0x9, 0xa, 0xa, 0x9, 0x9, 0xa, 0xa, 0xc, 0xc, 0xb, 0xd, 0xc, 0xc, 0xb, 0xd,
    0xc, 0xc, 0xd, 0xd, 0xc, 0xc, 0xb, 0xb, 0xc, 0x9, 0xd, 0xa, 0x9, 0xc, 0xa, 0xb,
    0xc, 0xc, 0xb, 0xb, 0xc, 0xc, 0xd, 0xd, 0xc, 0x9, 0xb, 0xa, 0x9, 0xc, 0xa, 0xd,
    0xa, 0xa, 0xa, 0xa, 0xa, 0xa, 0xa, 0xa, 0xd, 0xb, 0xd, 0xb, 0xd, 0xb, 0xd, 0xb,
    0xa, 0xa, 0x9, 0x9, 0xa, 0xa, 0x9, 0x9, 0xd, 0xb, 0xc, 0xc, 0xd, 0xb, 0xc, 0xc,
    0xd, 0xd, 0xd, 0xd, 0xb, 0xb, 0xb, 0xb, 0xd, 0xa, 0xd, 0xa, 0xa, 0xb, 0xa, 0xb,
    0xd, 0xd, 0xc, 0xc, 0xb, 0xb, 0xc, 0xc, 0xd, 0xa, 0xc, 0x9, 0xa, 0xb, 0x9, 0xc,
    0xa, 0xa, 0x9, 0x9, 0xa, 0xa, 0x9, 0x9, 0xb, 0xd, 0xc, 0xc, 0xb, 0xd, 0xc, 0xc,
    0xa, 0xa, 0xa, 0xa, 0xa, 0xa, 0xa, 0xa, 0xb, 0xd, 0xb, 0xd, 0xb, 0xd, 0xb, 0xd,
    0xb, 0xb, 0xc, 0xc, 0xd, 0xd, 0xc, 0xc, 0xb, 0xa, 0xc, 0x9, 0xa, 0xd, 0x9, 0xc,
    0xb, 0xb, 0xb, 0xb, 0xd, 0xd, 0xd, 0xd, 0xb, 0xa, 0xb, 0xa, 0xa, 0xd, 0xa, 0xd
};
__constant uchar LSPB[256]={
    0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 1, 0, 1, 0, 1,
    0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 1, 1, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 1, 0, 1, 0, 1,
    0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 1, 1, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 1,
    0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 1,
    1, 1, 0, 0, 1, 1, 0, 0, 0, 1, 0, 1, 0, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 0, 1, 0, 1, 0, 1,
    0, 0, 0, 0, 1, 1, 1, 1, 0, 1, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 1, 0, 1, 1, 1, 1, 1
};

)CLC",
// ---- k2_t1.cl ----
R"CLC(/* Tier-1 (EBCOT) code-block decoder, one work-item per code-block, style 0 (MQ only).
 * Port of the OpenJPEG 2.5.4 stripe-flag decoder (BSD-2, see the notice in kvj2kgpu.cpp).
 * Output layout is identical to opj t1->data (magnitude*2 with the half bit set). */

#define SIGMA_0 (1u<<0)
#define SIGMA_1 (1u<<1)
#define SIGMA_2 (1u<<2)
#define SIGMA_3 (1u<<3)
#define SIGMA_4 (1u<<4)
#define SIGMA_5 (1u<<5)
#define SIGMA_6 (1u<<6)
#define SIGMA_7 (1u<<7)
#define SIGMA_8 (1u<<8)
#define SIGMA_15 (1u<<15)
#define SIGMA_16 (1u<<16)
#define SIGMA_17 (1u<<17)
#define CHI_0_I 18
#define CHI_1_I 19
#define CHI_2_I 22
#define CHI_5_I 31
#define MU_0 (1u<<20)
#define PI_0 (1u<<21)
#define PI_1 (1u<<24)
#define PI_2 (1u<<27)
#define PI_3 (1u<<30)
#define SIGMA_NEIGH (SIGMA_0|SIGMA_1|SIGMA_2|SIGMA_3|SIGMA_5|SIGMA_6|SIGMA_7|SIGMA_8)
#define SIGMA_THIS SIGMA_4
#define PI_THIS PI_0
#define MU_THIS MU_0
#define CTX_MAG 14
#define CTX_AGG 17
#define CTX_UNI 18

/* decoder state lives in these private variables; st[] holds the 19 context states */
#define DEC(d, ctxno) { \
    uint s_ = st[ctxno]; uint qe_ = QE[s_]; \
    a -= qe_; \
    if ((c >> 16) < qe_) { \
        if (a < qe_) { d = s_ & 1u; st[ctxno] = NMPS[s_]; } else { d = (s_ & 1u) ^ 1u; st[ctxno] = NLPS[s_]; } \
        a = qe_; \
        RENORM \
    } else { \
        c -= qe_ << 16; \
        if ((a & 0x8000u) == 0) { \
            if (a < qe_) { d = (s_ & 1u) ^ 1u; st[ctxno] = NLPS[s_]; } else { d = s_ & 1u; st[ctxno] = NMPS[s_]; } \
            RENORM \
        } else { d = s_ & 1u; } \
    } }

#define BYTEIN { \
    uint lc_ = bp[1]; \
    if (bp[0] == 0xff) { \
        if (lc_ > 0x8f) { c += 0xff00u; ct = 8; } else { bp++; c += lc_ << 9; ct = 7; } \
    } else { bp++; c += lc_ << 8; ct = 8; } }

#define RENORM { do { if (ct == 0) BYTEIN; a <<= 1; c <<= 1; ct--; } while (a < 0x8000u); }

#define SC_INDEX(lu, fX, pfX, nfX, ci) { \
    lu = ((fX) >> ((ci) * 3u)) & (SIGMA_1 | SIGMA_3 | SIGMA_5 | SIGMA_7); \
    lu |= ((pfX) >> (CHI_1_I + ((ci) * 3u))) & 1u; \
    lu |= ((nfX) >> (CHI_1_I - 2u + ((ci) * 3u))) & 4u; \
    if ((ci) == 0u) lu |= ((fX) >> (CHI_0_I - 4u)) & 16u; \
    else lu |= ((fX) >> (CHI_1_I - 4u + (((ci) - 1u) * 3u))) & 16u; \
    lu |= ((fX) >> (CHI_2_I - 6u + ((ci) * 3u))) & 64u; }

#define UPDATE_FLAGS(flags, flagsp, ci, s, stride) { \
    (flagsp)[-1] |= SIGMA_5 << (3u * (ci)); \
    flags |= (((s) << CHI_1_I) | SIGMA_4) << (3u * (ci)); \
    (flagsp)[1] |= SIGMA_3 << (3u * (ci)); \
    if ((ci) == 0u) { \
        FLP* north = (flagsp) - (stride); \
        *north |= ((s) << CHI_5_I) | SIGMA_16; north[-1] |= SIGMA_17; north[1] |= SIGMA_15; \
    } \
    if ((ci) == 3u) { \
        FLP* south = (flagsp) + (stride); \
        *south |= ((s) << CHI_0_I) | SIGMA_1; south[-1] |= SIGMA_2; south[1] |= SIGMA_0; \
    } }

#define SIGSTEP(ci) \
    if ((flags & ((SIGMA_THIS | PI_THIS) << ((ci) * 3u))) == 0u && (flags & (SIGMA_NEIGH << ((ci) * 3u))) != 0u) { \
        uint ctxt1 = LZC[zco + ((flags >> ((ci) * 3u)) & SIGMA_NEIGH)]; \
        uint v; DEC(v, ctxt1); \
        if (v) { \
            uint lu; SC_INDEX(lu, flags, flagsp[-1], flagsp[1], (ci)); \
            uint ctxt2 = LSC[lu]; uint spb = LSPB[lu]; \
            DEC(v, ctxt2); v ^= spb; \
            data[(ci) * w] = v ? -oneplushalf : oneplushalf; \
            UPDATE_FLAGS(flags, flagsp, (ci), v, stride); \
        } \
        flags |= PI_THIS << ((ci) * 3u); \
    }

#define REFSTEP(ci) \
    if ((flags & ((SIGMA_THIS | PI_THIS) << ((ci) * 3u))) == (SIGMA_THIS << ((ci) * 3u))) { \
        uint f_ = flags >> ((ci) * 3u); \
        uint ctxt = (f_ & MU_0) ? (CTX_MAG + 2) : ((f_ & SIGMA_NEIGH) ? (CTX_MAG + 1) : CTX_MAG); \
        uint v; DEC(v, ctxt); \
        int dv = data[(ci) * w]; \
        data[(ci) * w] = dv + ((v ^ (dv < 0)) ? poshalf : -poshalf); \
        flags |= MU_THIS << ((ci) * 3u); \
    }

#define CLNSTEP(check, partial, ci) \
    if (!(check) || !(flags & ((SIGMA_THIS | PI_THIS) << ((ci) * 3u)))) { \
        do { \
            uint v; \
            if (!(partial)) { \
                uint ctxt1 = LZC[zco + ((flags >> ((ci) * 3u)) & SIGMA_NEIGH)]; \
                DEC(v, ctxt1); \
                if (!v) break; \
            } \
            { \
                uint lu; SC_INDEX(lu, flags, flagsp[-1], flagsp[1], (ci)); \
                uint ctxt2 = LSC[lu]; \
                DEC(v, ctxt2); v ^= LSPB[lu]; \
                data[(ci) * w] = v ? -oneplushalf : oneplushalf; \
                UPDATE_FLAGS(flags, flagsp, (ci), v, stride); \
            } \
        } while (0); \
    }

#define FLP __global uint

__kernel void t1_decode(__global const rec_t* recs, __global const uchar* pool, __global int* out,
                        __global uint* fscratch, uint first, uint count)
{
    uint gid = get_global_id(0);
    if (gid >= count) return;
    uint bid = first + gid;
    rec_t r = recs[bid];
    uint w = r.w, h = r.h;
    __global int* base = out + r.outoff;
    uint stride = w + 2u;
    FLP* fl = fscratch + (size_t)gid * 1188u;     /* max (64/4+2)*66 */
    uint fh = (h + 3u) / 4u;
    uint fsize = (fh + 2u) * stride;
    uint i, k, j;
    for (i = 0; i < w * h; i++) base[i] = 0;
    for (i = 0; i < fsize; i++) fl[i] = 0;
    for (i = 0; i < stride; i++) { fl[i] = PI_0 | PI_1 | PI_2 | PI_3; fl[(fh + 1u) * stride + i] = PI_0 | PI_1 | PI_2 | PI_3; }
    if (h & 3u) {
        uint v = ((h & 3u) == 1u) ? (PI_1 | PI_2 | PI_3) : (((h & 3u) == 2u) ? (PI_2 | PI_3) : PI_3);
        for (i = 0; i < stride; i++) fl[fh * stride + i] = v;
    }

    uchar st[19];
    for (i = 0; i < 19; i++) st[i] = 0;
    st[CTX_UNI] = 92; st[CTX_AGG] = 6; st[0] = 8;

    __global const uchar* bp = pool + r.off;
    uint c, a, ct;
    c = (r.len == 0) ? (0xffu << 16) : ((uint)bp[0] << 16);
    BYTEIN
    c <<= 7; ct -= 7; a = 0x8000u;

    uint zco = r.orient << 9;
    int bpno = (int)r.numbps;
    uint passtype = 2;
    uint passno;
    for (passno = 0; passno < r.passes && bpno >= 1; ++passno) {
        int one = 1 << bpno, hf = one >> 1, oneplushalf = one | hf, poshalf = hf;
        if (passtype == 0) {
            __global int* data = base;
            FLP* flagsp = fl + stride + 1;
            for (k = 0; k < (h & ~3u); k += 4, data += 3 * w, flagsp += 2) {
                for (i = 0; i < w; ++i, ++data, ++flagsp) {
                    uint flags = *flagsp;
                    if (flags != 0) {
                        SIGSTEP(0u) SIGSTEP(1u) SIGSTEP(2u) SIGSTEP(3u)
                        *flagsp = flags;
                    }
                }
            }
            if (k < h) {
                for (i = 0; i < w; ++i, ++data, ++flagsp) {
                    uint flags = *flagsp;
                    for (j = 0; j < h - k; ++j) {
                        if (j == 0u) { SIGSTEP(0u) } else if (j == 1u) { SIGSTEP(1u) } else { SIGSTEP(2u) }
                    }
                    *flagsp = flags;
                }
            }
        } else if (passtype == 1) {
            __global int* data = base;
            FLP* flagsp = fl + stride + 1;
            for (k = 0; k < (h & ~3u); k += 4, data += 3 * w, flagsp += 2) {
                for (i = 0; i < w; ++i, ++data, ++flagsp) {
                    uint flags = *flagsp;
                    if (flags != 0) {
                        REFSTEP(0u) REFSTEP(1u) REFSTEP(2u) REFSTEP(3u)
                        *flagsp = flags;
                    }
                }
            }
            if (k < h) {
                for (i = 0; i < w; ++i, ++data, ++flagsp) {
                    uint flags = *flagsp;
                    for (j = 0; j < h - k; ++j) {
                        if (j == 0u) { REFSTEP(0u) } else if (j == 1u) { REFSTEP(1u) } else { REFSTEP(2u) }
                    }
                    *flagsp = flags;
                }
            }
        } else {
            __global int* data = base;
            FLP* flagsp = fl + stride + 1;
            for (k = 0; k < (h & ~3u); k += 4, data += 3 * w, flagsp += 2) {
                for (i = 0; i < w; ++i, ++data, ++flagsp) {
                    uint flags = *flagsp;
                    if (flags == 0) {
                        uint v, runlen;
                        DEC(v, CTX_AGG);
                        if (!v) continue;
                        DEC(runlen, CTX_UNI);
                        DEC(v, CTX_UNI);
                        runlen = (runlen << 1) | v;
                        if (runlen == 0u) { CLNSTEP(0, 1, 0u) CLNSTEP(0, 0, 1u) CLNSTEP(0, 0, 2u) CLNSTEP(0, 0, 3u) }
                        else if (runlen == 1u) { CLNSTEP(0, 1, 1u) CLNSTEP(0, 0, 2u) CLNSTEP(0, 0, 3u) }
                        else if (runlen == 2u) { CLNSTEP(0, 1, 2u) CLNSTEP(0, 0, 3u) }
                        else { CLNSTEP(0, 1, 3u) }
                    } else {
                        CLNSTEP(1, 0, 0u) CLNSTEP(1, 0, 1u) CLNSTEP(1, 0, 2u) CLNSTEP(1, 0, 3u)
                    }
                    *flagsp = flags & ~(PI_0 | PI_1 | PI_2 | PI_3);
                }
            }
            if (k < h) {
                for (i = 0; i < w; ++i, ++data, ++flagsp) {
                    uint flags = *flagsp;
                    for (j = 0; j < h - k; ++j) {
                        if (j == 0u) { CLNSTEP(1, 0, 0u) } else if (j == 1u) { CLNSTEP(1, 0, 1u) } else { CLNSTEP(1, 0, 2u) }
                    }
                    *flagsp = flags & ~(PI_0 | PI_1 | PI_2 | PI_3);
                }
            }
        }
        if (++passtype == 3) { passtype = 0; bpno--; }
    }
}

)CLC",
// ---- k3_post.cl ----
R"CLC(/* ---- post tier-1: zero, dequantise, inverse DWT per level, colour transform, DC shift, RGBA8 ---- */

#define K97      1.230174105f
#define TWOINVK  1.625732422f
#define ALPHA   -1.586134342f
#define BETA    -0.052980118f
#define GAMMA    0.882911075f
#define DELTA    0.443506852f

__kernel void zero_u32(__global uint* p, uint n)
{
    uint i = get_global_id(0);
    if (i < n) p[i] = 0u;
}

/* place every block into the Mallat-layout plane of its component, scaled like OpenJPEG:
 * 9/7 -> float(v) * (0.5f * step); 5/3 -> v / 2 (truncating) */
__kernel void dequant_place(__global const rec_t* recs, __global const int* t1out, __global uchar* planes,
                            uint tileW, uint planeElems, uint irrev)
{
    uint b = get_group_id(0), lane = get_local_id(0), ls = get_local_size(0);
    rec_t r = recs[b];
    uint n = r.w * r.h, i;
    size_t pbase = (size_t)r.comp * planeElems;
    if (irrev) {
        float step = 0.5f * as_float(r.stepbits);
        __global float* pl = (__global float*)planes + pbase;
        for (i = lane; i < n; i += ls) {
            uint yy = i / r.w, xx = i - yy * r.w;
            pl[(size_t)(r.y + yy) * tileW + r.x + xx] = (float)t1out[r.outoff + i] * step;
        }
    } else {
        __global int* pl = (__global int*)planes + pbase;
        for (i = lane; i < n; i += ls) {
            uint yy = i / r.w, xx = i - yy * r.w;
            pl[(size_t)(r.y + yy) * tileW + r.x + xx] = t1out[r.outoff + i] / 2;
        }
    }
}

/* lifting on an interleaved line X (even = low, odd = high), cas 0, OpenJPEG order */
#define LIFT_EVEN(X, ST, sn, dn, c, i) { \
    if ((i) < (sn)) { \
        if ((i) < min(sn, dn)) { float l_ = (i) == 0 ? X[1 * (ST)] : X[(2 * (i) - 1) * (ST)]; \
            X[2 * (i) * (ST)] = X[2 * (i) * (ST)] + ((l_ + X[(2 * (i) + 1) * (ST)]) * (c)); } \
        else if ((i) == (dn)) { X[2 * (i) * (ST)] = X[2 * (i) * (ST)] + X[(2 * (i) - 1) * (ST)] * ((c) + (c)); } } }
#define LIFT_ODD(X, ST, sn, dn, c, i) { \
    if ((i) < (dn)) { \
        if ((i) < min(dn, (sn) - 1)) X[(2 * (i) + 1) * (ST)] = X[(2 * (i) + 1) * (ST)] + ((X[2 * (i) * (ST)] + X[(2 * (i) + 2) * (ST)]) * (c)); \
        else if ((i) == (sn) - 1) X[(2 * (i) + 1) * (ST)] = X[(2 * (i) + 1) * (ST)] + X[2 * (i) * (ST)] * ((c) + (c)); } }

/* 9/7 horizontal: one work-group per (row, comp); X is rw floats of local memory */
__kernel void h97(__global float* base, int compstride, int stride, int rw, __local float* X)
{
    int row = get_group_id(0), comp = get_group_id(1), t = get_local_id(0), nt = get_local_size(0);
    __global float* a = base + (size_t)comp * compstride + (size_t)row * stride;
    int sn = (rw + 1) >> 1, dn = rw >> 1, i;
    if (!(dn > 0 || sn > 1)) return;
    for (i = t; i < sn; i += nt) X[2 * i] = a[i] * K97;
    for (i = t; i < dn; i += nt) X[2 * i + 1] = a[sn + i] * TWOINVK;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (i = t; i < sn; i += nt) LIFT_EVEN(X, 1, sn, dn, -DELTA, i);
    barrier(CLK_LOCAL_MEM_FENCE);
    for (i = t; i < dn; i += nt) LIFT_ODD(X, 1, sn, dn, -GAMMA, i);
    barrier(CLK_LOCAL_MEM_FENCE);
    for (i = t; i < sn; i += nt) LIFT_EVEN(X, 1, sn, dn, -BETA, i);
    barrier(CLK_LOCAL_MEM_FENCE);
    for (i = t; i < dn; i += nt) LIFT_ODD(X, 1, sn, dn, -ALPHA, i);
    barrier(CLK_LOCAL_MEM_FENCE);
    for (i = t; i < rw; i += nt) a[i] = X[i];
}

/* 9/7 vertical: one work-item per (column, comp); tmpb holds the interleaved column */
__kernel void v97(__global float* base, __global float* tmpb, int compstride, int stride, int rw, int rh)
{
    int x = get_global_id(0), comp = get_global_id(1), i;
    __global float* a; __global float* X;
    int sn = (rh + 1) >> 1, dn = rh >> 1;
    if (x >= rw) return;
    if (!(dn > 0 || sn > 1)) return;
    a = base + (size_t)comp * compstride + x;
    X = tmpb + (size_t)comp * compstride + x;
    for (i = 0; i < sn; i++) X[2 * i * stride] = a[i * stride] * K97;
    for (i = 0; i < dn; i++) X[(2 * i + 1) * stride] = a[(sn + i) * stride] * TWOINVK;
    for (i = 0; i < sn; i++) LIFT_EVEN(X, stride, sn, dn, -DELTA, i);
    for (i = 0; i < dn; i++) LIFT_ODD(X, stride, sn, dn, -GAMMA, i);
    for (i = 0; i < sn; i++) LIFT_EVEN(X, stride, sn, dn, -BETA, i);
    for (i = 0; i < dn; i++) LIFT_ODD(X, stride, sn, dn, -ALPHA, i);
    for (i = 0; i < rh; i++) a[i * stride] = X[i * stride];
}

/* 5/3 reversible (integer), OpenJPEG opj_dwt_decode_1_ semantics, cas 0 */
__kernel void h53(__global int* base, int compstride, int stride, int rw, __local int* X)
{
    int row = get_group_id(0), comp = get_group_id(1), t = get_local_id(0), nt = get_local_size(0);
    __global int* a = base + (size_t)comp * compstride + (size_t)row * stride;
    int sn = (rw + 1) >> 1, dn = rw >> 1, i;
    if (!(dn > 0 || sn > 1)) return;
    for (i = t; i < sn; i += nt) X[2 * i] = a[i];
    for (i = t; i < dn; i += nt) X[2 * i + 1] = a[sn + i];
    barrier(CLK_LOCAL_MEM_FENCE);
    for (i = t; i < sn; i += nt) {
        int dl = X[2 * clamp(i - 1, 0, dn - 1) + 1], dr = X[2 * clamp(i, 0, dn - 1) + 1];
        X[2 * i] -= (dl + dr + 2) >> 2;
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    for (i = t; i < dn; i += nt) X[2 * i + 1] += (X[2 * clamp(i, 0, sn - 1)] + X[2 * clamp(i + 1, 0, sn - 1)]) >> 1;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (i = t; i < rw; i += nt) a[i] = X[i];
}

__kernel void v53(__global int* base, __global int* tmpb, int compstride, int stride, int rw, int rh)
{
    int x = get_global_id(0), comp = get_global_id(1), i;
    __global int* a; __global int* X;
    int sn = (rh + 1) >> 1, dn = rh >> 1;
    if (x >= rw) return;
    if (!(dn > 0 || sn > 1)) return;
    a = base + (size_t)comp * compstride + x;
    X = tmpb + (size_t)comp * compstride + x;
    for (i = 0; i < sn; i++) X[2 * i * stride] = a[i * stride];
    for (i = 0; i < dn; i++) X[(2 * i + 1) * stride] = a[(sn + i) * stride];
    for (i = 0; i < sn; i++) {
        int dl = X[(2 * clamp(i - 1, 0, dn - 1) + 1) * stride], dr = X[(2 * clamp(i, 0, dn - 1) + 1) * stride];
        X[2 * i * stride] -= (dl + dr + 2) >> 2;
    }
    for (i = 0; i < dn; i++) X[(2 * i + 1) * stride] += (X[2 * clamp(i, 0, sn - 1) * stride] + X[2 * clamp(i + 1, 0, sn - 1) * stride]) >> 1;
    for (i = 0; i < rh; i++) a[i * stride] = X[i * stride];
}

/* one mip: inverse colour transform (ICT float / RCT int) + DC shift + clamp -> RGBA8 at mip[moff + y*rw + x].
 * 1 comp -> (L,L,L,255); 2 comps -> (L,L,L,A); 3 -> (R,G,B,255); 4 -> (R,G,B,A) */
__kernel void emit(__global const float* base, int compstride, int stride, int rw, int rh,
                   int ncomp, int mct, int irrev, int4 dc, __global uint* mip, uint moff)
{
    int x = get_global_id(0), y = get_global_id(1);
    int v[4] = { 0, 0, 0, 255 }, c;
    int dcs[4] = { dc.x, dc.y, dc.z, dc.w };
    size_t o = (size_t)y * stride + x;
    if (x >= rw || y >= rh) return;
    if (irrev) {
        float f[4] = { 0.f, 0.f, 0.f, 0.f };
        for (c = 0; c < ncomp; c++) f[c] = base[(size_t)c * compstride + o];
        if (mct && ncomp >= 3) {
            float Y = f[0], U = f[1], V = f[2];
            f[0] = Y + (V * 1.402f);
            f[1] = Y - (U * 0.34413f) - (V * (0.71414f));
            f[2] = Y + (U * 1.772f);
        }
        for (c = 0; c < ncomp; c++) v[c] = clamp(clamp(convert_int_sat_rte(f[c]), -65536, 65535) + dcs[c], 0, 255);
    } else {
        __global const int* bi = (__global const int*)base;
        int iv[4] = { 0, 0, 0, 0 };
        for (c = 0; c < ncomp; c++) iv[c] = bi[(size_t)c * compstride + o];
        if (mct && ncomp >= 3) {
            int Y = iv[0], U = iv[1], V = iv[2];
            int g = Y - ((U + V) >> 2);
            iv[0] = V + g; iv[1] = g; iv[2] = U + g;
        }
        for (c = 0; c < ncomp; c++) v[c] = clamp(iv[c] + dcs[c], 0, 255);
    }
    if (ncomp < 3) { v[3] = (ncomp == 2) ? v[1] : 255; v[1] = v[0]; v[2] = v[0]; }
    mip[moff + (size_t)y * rw + x] = (uint)v[0] | ((uint)v[1] << 8) | ((uint)v[2] << 16) | ((uint)v[3] << 24);
}

/* swaps row y with row h-1-y of the (w x h) mip at byte offset off (4-aligned): top-down <-> bottom-up */
__kernel void flip_rows(__global uint* buf, ulong off, int w, int h)
{
    int x = get_global_id(0), y = get_global_id(1);
    if (x >= w || y >= h / 2) return;
    size_t a = (size_t)(off / 4) + (size_t)y * w + x;
    size_t b = (size_t)(off / 4) + (size_t)(h - 1 - y) * w + x;
    uint t = buf[a]; buf[a] = buf[b]; buf[b] = t;
}

/* box-filter mip: the (dw x dh) mip at dstOff is the floor average of 2x2 texels of the (2dw x 2dh) mip at srcOff, per
 * channel - the arithmetic of LLImageBase::generateMip(), so BC7 keeps the mip chain it always had */
__kernel void box2(__global uchar* buf, ulong srcOff, ulong dstOff, int dw, int dh)
{
    int x = get_global_id(0), y = get_global_id(1), c;
    if (x >= dw || y >= dh) return;
    int sw = dw * 2;
    __global const uchar* s = buf + srcOff + ((size_t)(y * 2) * sw + (size_t)(x * 2)) * 4;
    __global uchar* d = buf + dstOff + ((size_t)y * dw + x) * 4;
    for (c = 0; c < 4; c++) d[c] = (uchar)(((uint)s[c] + s[4 + c] + s[sw * 4 + c] + s[sw * 4 + 4 + c]) >> 2);
}

)CLC"
    };
}

// +--------------------------------------------------------------------------+
// | HELPERS - file-local                                                     |
// +--------------------------------------------------------------------------+

// [S24] shared instance, like gCL
KVJ2KGpu gKVJ2KGpu;

namespace
{
    // [S24] a code-block as the t1/dequant kernels read it (matches rec_t in k0_head.cl)
    struct DevRec
    {
        uint32_t off, len, passes, numbps, orient, w, h, outoff, x, y, comp, stepbits;
    };
    static_assert(sizeof(DevRec) == 48, "DevRec must match rec_t");

    constexpr size_t kT1ScratchWords = 1188;   // (64/4 + 2) * (64 + 2) flag words per block
    constexpr size_t kPoolPad = 16;            // keep a pool buffer non-empty
    constexpr size_t kKeepWorkBytes = 96u * 1024u * 1024u;   // cached working buffers kept between decodes

    // [S24] releases every cl_mem it was given when it goes out of scope
    struct MemList
    {
        std::vector<cl_mem> mems;
        cl_mem add(cl_mem m) { if (m) mems.push_back(m); return m; }
        ~MemList() { for (cl_mem m : mems) clReleaseMemObject(m); }
    };

    // [S24] rounds n up to a multiple of m
    inline size_t roundUp(size_t n, size_t m) { return ((n + m - 1) / m) * m; }

    // [S24] sets *reason and returns false, for one-line refusals in decode()
    bool refuse(KVJ2KGpu::Result& out, const char* reason)
    {
        out = KVJ2KGpu::Result();
        out.failReason = reason;
        return false;
    }

    // [S24] OpenCL failure: logs the call site and code, fills the reason
    bool clFail(KVJ2KGpu::Result& out, const char* what, cl_int err)
    {
        LL_WARNS("KVJ2KGpu") << what << " failed, OpenCL error " << err << LL_ENDL;
        return refuse(out, "opencl error");
    }

    // [S24] start-to-end time of a profiled event in ms
    double eventMs(cl_event ev)
    {
        cl_ulong a = 0, b = 0;
        clGetEventProfilingInfo(ev, CL_PROFILING_COMMAND_START, sizeof(a), &a, nullptr);
        clGetEventProfilingInfo(ev, CL_PROFILING_COMMAND_END, sizeof(b), &b, nullptr);
        return (b - a) / 1.0e6;
    }
}

// +--------------------------------------------------------------------------+
// | LIFETIME                                                                 |
// +--------------------------------------------------------------------------+

// [S24] nothing is touched until ensureInit()
KVJ2KGpu::KVJ2KGpu()
{
}

// [S24] releases kernels, buffers and the queue (the context belongs to KVOpenCL)
KVJ2KGpu::~KVJ2KGpu()
{
    releaseWork();
    releaseKernels();
    if (mQueue) clReleaseCommandQueue(mQueue);
}

// [S24] drops the cached working buffers; queued work that still uses them finishes first
void KVJ2KGpu::releaseWork()
{
    cl_mem* ms[] = { &mPlanes, &mT1Out, &mScratch };
    for (cl_mem* m : ms)
    {
        if (*m) clReleaseMemObject(*m);
        *m = nullptr;
    }
    mPlanesCap = mT1OutCap = mScratchCap = 0;
}

// [S24] public form of releaseWork()
void KVJ2KGpu::trim()
{
    std::lock_guard<std::mutex> lock(mMutex);
    releaseWork();
}

// [S24] grows a cached buffer to at least `need` bytes (contents are not preserved)
bool KVJ2KGpu::ensureWork(cl_mem& m, size_t& cap, size_t need, cl_int& err)
{
    if (m && cap >= need) return true;
    if (m) clReleaseMemObject(m);
    m = clCreateBuffer(mContext, CL_MEM_READ_WRITE, need, nullptr, &err);
    cap = 0;
    if (!m || err != CL_SUCCESS)
    {
        m = nullptr;
        return false;
    }
    cap = need;
    return true;
}

// [S24] drops program and kernel objects
void KVJ2KGpu::releaseKernels()
{
    cl_kernel* ks[] = { &mKZero, &mKT1, &mKDequant, &mKH97, &mKV97, &mKH53, &mKV53, &mKEmit, &mKBox, &mKFlip };
    for (cl_kernel* k : ks)
    {
        if (*k) clReleaseKernel(*k);
        *k = nullptr;
    }
    if (mProgram) clReleaseProgram(mProgram);
    mProgram = nullptr;
}

// [S24] compiles the embedded kernels and creates the kernel objects
bool KVJ2KGpu::buildProgram()
{
    size_t lens[kNumKernelPieces];
    for (size_t i = 0; i < kNumKernelPieces; ++i)
    {
        lens[i] = std::strlen(kKernelPieces[i]);
    }

    cl_int err = CL_SUCCESS;
    mProgram = clCreateProgramWithSource(mContext, (cl_uint)kNumKernelPieces, kKernelPieces, lens, &err);
    if (!mProgram || err != CL_SUCCESS)
    {
        mProgram = nullptr;
        return false;
    }

    err = clBuildProgram(mProgram, 1, &mDevice, "-cl-std=CL1.2", nullptr, nullptr);
    if (err != CL_SUCCESS)
    {
        char log[8192] = {};
        clGetProgramBuildInfo(mProgram, mDevice, CL_PROGRAM_BUILD_LOG, sizeof(log) - 1, log, nullptr);
        LL_WARNS("KVJ2KGpu") << "kernel build failed:\n" << log << LL_ENDL;
        releaseKernels();
        return false;
    }

    struct { cl_kernel* k; const char* name; } table[] = {
        { &mKZero, "zero_u32" }, { &mKT1, "t1_decode" }, { &mKDequant, "dequant_place" },
        { &mKH97, "h97" }, { &mKV97, "v97" }, { &mKH53, "h53" }, { &mKV53, "v53" }, { &mKEmit, "emit" }, { &mKBox, "box2" }, { &mKFlip, "flip_rows" } };
    for (auto& e : table)
    {
        *e.k = clCreateKernel(mProgram, e.name, &err);
        if (!*e.k || err != CL_SUCCESS)
        {
            *e.k = nullptr;
            LL_WARNS("KVJ2KGpu") << "clCreateKernel(" << e.name << ") failed, error " << err << LL_ENDL;
            releaseKernels();
            return false;
        }
    }
    return true;
}

// [S24] one-time setup on the shared context; a failure is remembered, not retried
bool KVJ2KGpu::ensureInit()
{
    if (mReady.load(std::memory_order_acquire)) return true;

    std::lock_guard<std::mutex> lock(mInitMutex);
    if (mReady.load(std::memory_order_relaxed)) return true;
    if (mInitTried) return false;
    mInitTried = true;

    if (!gCL.ensureInit()) return false;
    mContext = gCL.getContext();
    mDevice = gCL.getDevice();
    if (!mContext || !mDevice) return false;

    cl_ulong localMem = 0, maxAlloc = 0;
    size_t maxWg = 0;
    cl_uint alignBits = 0;
    clGetDeviceInfo(mDevice, CL_DEVICE_MEM_BASE_ADDR_ALIGN, sizeof(alignBits), &alignBits, nullptr);
    mSubBufferAlign = std::max<size_t>(alignBits / 8u, 4u);
    clGetDeviceInfo(mDevice, CL_DEVICE_LOCAL_MEM_SIZE, sizeof(localMem), &localMem, nullptr);
    clGetDeviceInfo(mDevice, CL_DEVICE_MAX_MEM_ALLOC_SIZE, sizeof(maxAlloc), &maxAlloc, nullptr);
    clGetDeviceInfo(mDevice, CL_DEVICE_MAX_WORK_GROUP_SIZE, sizeof(maxWg), &maxWg, nullptr);
    mLocalMemBytes = (size_t)localMem;
    mMaxAllocBytes = (size_t)maxAlloc;
    mMaxWorkGroup = maxWg;
    if (mMaxWorkGroup < 64) return false;

    // Own queue: the BC7 queue and the main-thread queue never wait behind a decode
    cl_int err = CL_SUCCESS;
    mQueue = clCreateCommandQueue(mContext, mDevice, mProfiling ? CL_QUEUE_PROFILING_ENABLE : 0, &err);
    if (!mQueue || err != CL_SUCCESS)
    {
        mQueue = nullptr;
        return false;
    }

    if (!buildProgram()) return false;

    mReady.store(true, std::memory_order_release);
    return true;
}

// [S24] frees a Result's buffer and clears it
void KVJ2KGpu::release(Result& r)
{
    if (r.buffer) clReleaseMemObject(r.buffer);
    r = Result();
}

// +--------------------------------------------------------------------------+
// | DECODE                                                                   |
// +--------------------------------------------------------------------------+

// [S24] full GPU decode of a captured table; see the header for the contract
bool KVJ2KGpu::decode(const BlockTable& t, const Options& opts, Result& out, cl_event* done)
{
    out = Result();
    if (done) *done = nullptr;
    const auto hostStart = std::chrono::steady_clock::now();

    // ---- what the kernels can take ----
    if (!t.active)                                              return refuse(out, "capture inactive");
    if (t.numComps < 1 || t.numComps > SL_GPU_MAXCOMP)         return refuse(out, "components");
    if (t.precision != 8)                                       return refuse(out, "precision");
    if (t.numRes < 1 || t.numRes > SL_GPU_MAXRES)               return refuse(out, "resolutions");
    if (t.width < 1 || t.height < 1)                            return refuse(out, "empty image");
    if (t.resW[t.numRes - 1] != t.width || t.resH[t.numRes - 1] != t.height)
                                                                return refuse(out, "geometry");
    for (uint32_t r = 0; r < t.numRes; ++r)
    {
        if (t.resW[r] < 1 || t.resH[r] < 1 || t.resW[r] > t.width || t.resH[r] > t.height)
            return refuse(out, "geometry");
    }
    if (!ensureInit()) return refuse(out, "no opencl");

    const size_t planeElems = (size_t)t.width * t.height;
    const size_t planesBytes = planeElems * 4u * t.numComps;
    // the horizontal pass keeps a whole row in local memory
    if ((size_t)t.width * 4u > mLocalMemBytes) return refuse(out, "row wider than local memory");
    if (planesBytes > mMaxAllocBytes)           return refuse(out, "plane larger than device allocation limit");

    // ---- validate every block before the GPU sees it (an out-of-range block would write wild) ----
    std::vector<DevRec> recs(t.numBlocks);
    size_t areaSum = 0;
    for (uint32_t i = 0; i < t.numBlocks; ++i)
    {
        const sl_gpu_block_t& b = t.blocks[i];
        if (b.w < 1 || b.h < 1 || b.w > 64 || b.h > 64 || b.orient > 3 || b.numbps > 30 ||
            b.comp >= t.numComps || (size_t)b.x + b.w > t.width || (size_t)b.y + b.h > t.height ||
            (size_t)b.dataOff + b.dataLen + 8u > t.poolSize)
            return refuse(out, "block out of range");
        DevRec& d = recs[i];
        d.off = b.dataOff; d.len = b.dataLen; d.passes = b.passes; d.numbps = b.numbps;
        d.orient = b.orient; d.w = b.w; d.h = b.h; d.outoff = (uint32_t)areaSum;
        d.x = b.x; d.y = b.y; d.comp = b.comp; d.stepbits = b.stepBits;
        areaSum += (size_t)b.w * b.h;
        if (areaSum > planeElems * t.numComps) return refuse(out, "blocks exceed the image area");
    }

    // ---- tier-1 slices: cut on compressed bytes (a proxy for time) ----
    struct Slice { uint32_t first, count; };
    std::vector<Slice> slices;
    uint32_t maxSliceBlocks = 0;
    {
        uint32_t first = 0;
        size_t acc = 0;
        for (uint32_t i = 0; i < t.numBlocks; ++i)
        {
            acc += (size_t)t.blocks[i].dataLen + 64u;
            const uint32_t n = i + 1 - first;
            const bool cut = (n >= std::max(1u, opts.maxSliceBlocks)) || (opts.sliceBytes != 0 && acc >= opts.sliceBytes);
            if (cut || i + 1 == t.numBlocks)
            {
                slices.push_back({ first, n });
                maxSliceBlocks = std::max(maxSliceBlocks, n);
                first = i + 1;
                acc = 0;
            }
        }
    }

    // ---- output layout: mip 0 = top decoded resolution, then each lower level ----
    out.numMips = t.numRes;
    out.numComps = t.numComps;
    for (uint32_t m = 0; m < t.numRes; ++m)
    {
        const uint32_t r = t.numRes - 1 - m;
        out.width[m] = t.resW[r];
        out.height[m] = t.resH[r];
        if (opts.alignMips) out.totalBytes = roundUp(out.totalBytes, mSubBufferAlign);
        out.offset[m] = out.totalBytes;
        out.totalBytes += (size_t)t.resW[r] * t.resH[r] * 4u;
    }

    // ---- memory budget ----
    const size_t scratchBytes = (size_t)maxSliceBlocks * kT1ScratchWords * 4u;
    const size_t poolBytes = std::max<size_t>(t.poolSize, kPoolPad);
    const size_t recBytes = std::max<size_t>(recs.size() * sizeof(DevRec), sizeof(DevRec));
    const size_t temp = planesBytes * 2u + scratchBytes + poolBytes + recBytes;   // worst case: nothing cached
    out.stats.tempBytes = temp;
    if (temp + out.totalBytes > opts.memoryCapBytes) return refuse(out, "memory cap");
    if (scratchBytes > mMaxAllocBytes || out.totalBytes > mMaxAllocBytes) return refuse(out, "allocation limit");

    std::lock_guard<std::mutex> lock(mMutex);

    cl_int err = CL_SUCCESS;
    MemList tmp;
    cl_mem outBuf = clCreateBuffer(mContext, CL_MEM_READ_WRITE, out.totalBytes, nullptr, &err);
    if (!outBuf || err != CL_SUCCESS) return clFail(out, "clCreateBuffer(output)", err);
    // t1out doubles as the vertical-pass scratch once dequantisation has consumed it
    cl_mem scratch = nullptr, poolBuf = nullptr, recBuf = nullptr;
    if (!ensureWork(mPlanes, mPlanesCap, planesBytes, err) || !ensureWork(mT1Out, mT1OutCap, planesBytes, err) ||
        (t.numBlocks && !ensureWork(mScratch, mScratchCap, scratchBytes, err)))
    {
        clReleaseMemObject(outBuf);
        return clFail(out, "clCreateBuffer(work)", err);
    }
    cl_mem planes = mPlanes, t1out = mT1Out;
    if (t.numBlocks)
    {
        scratch = mScratch;
        poolBuf = tmp.add(clCreateBuffer(mContext, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, poolBytes,
                                         (void*)t.pool, &err));
        recBuf  = tmp.add(clCreateBuffer(mContext, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, recBytes,
                                         recs.data(), &err));
        if (!poolBuf || !recBuf) { clReleaseMemObject(outBuf); return clFail(out, "clCreateBuffer(blocks)", err); }
    }

    std::vector<cl_event> t1Events;
    cl_event postFirst = nullptr, lastEv = nullptr;
    bool ok = true;
    const cl_uint planeElemsU = (cl_uint)planeElems;
    const cl_uint tileW = t.width;
    const cl_uint irrev = t.irreversible ? 1u : 0u;
    const size_t lsz1 = std::min<size_t>(256, mMaxWorkGroup);

    // ---- 1. zero the planes (blocks that carry no data must read as zero) ----
    {
        const cl_uint n = (cl_uint)(planeElems * t.numComps);
        size_t g = roundUp(n, lsz1);
        err = clSetKernelArg(mKZero, 0, sizeof(cl_mem), &planes);
        err |= clSetKernelArg(mKZero, 1, sizeof(cl_uint), &n);
        if (err == CL_SUCCESS)
            err = clEnqueueNDRangeKernel(mQueue, mKZero, 1, nullptr, &g, &lsz1, 0, nullptr, mProfiling ? &postFirst : nullptr);
        ok = (err == CL_SUCCESS);
    }

    // ---- 2. tier-1, sliced: one work-item per block, one active lane per warp ----
    for (size_t s = 0; ok && s < slices.size(); ++s)
    {
        const cl_uint first = slices[s].first, count = slices[s].count;
        size_t g = count, l = 1;
        err = clSetKernelArg(mKT1, 0, sizeof(cl_mem), &recBuf);
        err |= clSetKernelArg(mKT1, 1, sizeof(cl_mem), &poolBuf);
        err |= clSetKernelArg(mKT1, 2, sizeof(cl_mem), &t1out);
        err |= clSetKernelArg(mKT1, 3, sizeof(cl_mem), &scratch);
        err |= clSetKernelArg(mKT1, 4, sizeof(cl_uint), &first);
        err |= clSetKernelArg(mKT1, 5, sizeof(cl_uint), &count);
        cl_event ev = nullptr;
        if (err == CL_SUCCESS)
            err = clEnqueueNDRangeKernel(mQueue, mKT1, 1, nullptr, &g, &l, 0, nullptr, mProfiling ? &ev : nullptr);
        ok = (err == CL_SUCCESS);
        if (ev) t1Events.push_back(ev);
        if (ok && opts.flushEachSlice) clFlush(mQueue);
    }
    out.stats.slices = (uint32_t)slices.size();
    out.stats.blocks = t.numBlocks;

    // ---- 3. dequantise and place into the component planes ----
    if (ok && t.numBlocks)
    {
        size_t g = (size_t)t.numBlocks * 64u, l = 64u;
        err = clSetKernelArg(mKDequant, 0, sizeof(cl_mem), &recBuf);
        err |= clSetKernelArg(mKDequant, 1, sizeof(cl_mem), &t1out);
        err |= clSetKernelArg(mKDequant, 2, sizeof(cl_mem), &planes);
        err |= clSetKernelArg(mKDequant, 3, sizeof(cl_uint), &tileW);
        err |= clSetKernelArg(mKDequant, 4, sizeof(cl_uint), &planeElemsU);
        err |= clSetKernelArg(mKDequant, 5, sizeof(cl_uint), &irrev);
        if (err == CL_SUCCESS)
            err = clEnqueueNDRangeKernel(mQueue, mKDequant, 1, nullptr, &g, &l, 0, nullptr, nullptr);
        ok = (err == CL_SUCCESS);
    }

    // ---- 4. per level: inverse DWT, then emit that level as a mip ----
    cl_int4 dc4;
    for (int c = 0; c < 4; ++c) dc4.s[c] = (c < (int)t.numComps) ? t.dcShift[c] : 0;
    const cl_int compStride = (cl_int)planeElems, stride = (cl_int)t.width;
    const cl_int nComp = (cl_int)t.numComps, mct = (cl_int)t.mct, irrevI = (cl_int)irrev;
    const size_t hl = std::min<size_t>(128, mMaxWorkGroup);
    const size_t eml = (mMaxWorkGroup >= 256) ? 16 : 8;

    for (uint32_t r = 0; ok && r < t.numRes; ++r)
    {
        const cl_int rw = (cl_int)t.resW[r], rh = (cl_int)t.resH[r];
        if (r > 0)
        {
            cl_kernel kh = irrev ? mKH97 : mKH53, kv = irrev ? mKV97 : mKV53;
            size_t g2[2] = { (size_t)rh * hl, (size_t)t.numComps }, l2[2] = { hl, 1 };
            err = clSetKernelArg(kh, 0, sizeof(cl_mem), &planes);
            err |= clSetKernelArg(kh, 1, sizeof(cl_int), &compStride);
            err |= clSetKernelArg(kh, 2, sizeof(cl_int), &stride);
            err |= clSetKernelArg(kh, 3, sizeof(cl_int), &rw);
            err |= clSetKernelArg(kh, 4, (size_t)rw * 4u, nullptr);
            if (err == CL_SUCCESS)
                err = clEnqueueNDRangeKernel(mQueue, kh, 2, nullptr, g2, l2, 0, nullptr, nullptr);
            ok = (err == CL_SUCCESS);
            if (ok)
            {
                size_t gv[2] = { roundUp((size_t)rw, 64), (size_t)t.numComps }, lv[2] = { 64, 1 };
                err = clSetKernelArg(kv, 0, sizeof(cl_mem), &planes);
                err |= clSetKernelArg(kv, 1, sizeof(cl_mem), &t1out);
                err |= clSetKernelArg(kv, 2, sizeof(cl_int), &compStride);
                err |= clSetKernelArg(kv, 3, sizeof(cl_int), &stride);
                err |= clSetKernelArg(kv, 4, sizeof(cl_int), &rw);
                err |= clSetKernelArg(kv, 5, sizeof(cl_int), &rh);
                if (err == CL_SUCCESS)
                    err = clEnqueueNDRangeKernel(mQueue, kv, 2, nullptr, gv, lv, 0, nullptr, nullptr);
                ok = (err == CL_SUCCESS);
            }
        }
        if (ok)
        {
            const cl_uint moff = (cl_uint)(out.offset[t.numRes - 1 - r] / 4u);
            size_t ge[2] = { roundUp((size_t)rw, eml), roundUp((size_t)rh, eml) }, le[2] = { eml, eml };
            err = clSetKernelArg(mKEmit, 0, sizeof(cl_mem), &planes);
            err |= clSetKernelArg(mKEmit, 1, sizeof(cl_int), &compStride);
            err |= clSetKernelArg(mKEmit, 2, sizeof(cl_int), &stride);
            err |= clSetKernelArg(mKEmit, 3, sizeof(cl_int), &rw);
            err |= clSetKernelArg(mKEmit, 4, sizeof(cl_int), &rh);
            err |= clSetKernelArg(mKEmit, 5, sizeof(cl_int), &nComp);
            err |= clSetKernelArg(mKEmit, 6, sizeof(cl_int), &mct);
            err |= clSetKernelArg(mKEmit, 7, sizeof(cl_int), &irrevI);
            err |= clSetKernelArg(mKEmit, 8, sizeof(cl_int4), &dc4);
            err |= clSetKernelArg(mKEmit, 9, sizeof(cl_mem), &outBuf);
            err |= clSetKernelArg(mKEmit, 10, sizeof(cl_uint), &moff);
            const bool last = (r + 1 == t.numRes);
            if (err == CL_SUCCESS)
                err = clEnqueueNDRangeKernel(mQueue, mKEmit, 2, nullptr, ge, le, 0, nullptr,
                                             (last && (done || mProfiling)) ? &lastEv : nullptr);
            ok = (err == CL_SUCCESS);
            if (ok && opts.flushEachSlice) clFlush(mQueue);
        }
    }

    // ---- 5. completion ----
    if (!ok)
    {
        // anything already queued still drains safely; the buffers are released by MemList
        clFlush(mQueue);
        clFinish(mQueue);
        for (cl_event e : t1Events) clReleaseEvent(e);
        if (postFirst) clReleaseEvent(postFirst);
        if (lastEv) clReleaseEvent(lastEv);
        clReleaseMemObject(outBuf);
        return clFail(out, "enqueue", err);
    }

    if (done)
    {
        clFlush(mQueue);
        *done = lastEv;
        lastEv = nullptr;
    }
    else
    {
        err = clFinish(mQueue);
        if (err != CL_SUCCESS)
        {
            for (cl_event e : t1Events) clReleaseEvent(e);
            if (postFirst) clReleaseEvent(postFirst);
            if (lastEv) clReleaseEvent(lastEv);
            clReleaseMemObject(outBuf);
            return clFail(out, "clFinish", err);
        }
        if (mProfiling && lastEv)
        {
            cl_ulong tEnd = 0, tStart = 0;
            clGetEventProfilingInfo(lastEv, CL_PROFILING_COMMAND_END, sizeof(tEnd), &tEnd, nullptr);
            if (postFirst) clGetEventProfilingInfo(postFirst, CL_PROFILING_COMMAND_START, sizeof(tStart), &tStart, nullptr);
            double t1Total = 0;
            for (cl_event e : t1Events)
            {
                const double ms = eventMs(e);
                t1Total += ms;
                out.stats.gpuMaxSliceMs = std::max(out.stats.gpuMaxSliceMs, ms);
            }
            out.stats.gpuT1Ms = t1Total;
            // everything between the zero fill and the last emit, minus tier-1
            out.stats.gpuPostMs = (tEnd - tStart) / 1.0e6 - t1Total;
            if (out.stats.gpuPostMs < 0) out.stats.gpuPostMs = 0;
        }
    }
    for (cl_event e : t1Events) clReleaseEvent(e);
    if (postFirst) clReleaseEvent(postFirst);
    if (lastEv) clReleaseEvent(lastEv);

    out.buffer = outBuf;
    // keep small working sets for the next call, give big ones back
    if (mPlanesCap + mT1OutCap + mScratchCap > kKeepWorkBytes) releaseWork();
    out.stats.hostMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - hostStart).count();
    return true;
}

// [S24] makes the buffer the mip chain BC7 should compress: mip 0 flipped to bottom-up rows (the order LLImageRaw and so
// every CPU-side BC7 source has; the decoder itself writes top-down), then mips 1.. as the 2x2 box-filter chain of it,
// as the CPU mip chain does. The decoder's own mips are wavelet low-pass images, half a texel per level out of place.
// Needs power-of-two mips (each exactly half the one before); false otherwise, and the buffer is left as it was.
bool KVJ2KGpu::buildBoxMips(const Result& r)
{
    if (!r.buffer || r.numMips == 0 || !mQueue || !mKBox || !mKFlip) return false;
    for (uint32_t m = 1; m < r.numMips; ++m)
    {
        if (r.width[m] * 2 != r.width[m - 1] || r.height[m] * 2 != r.height[m - 1]) return false;
    }
    std::lock_guard<std::mutex> lock(mMutex);
    {
        const cl_ulong off0 = (cl_ulong)r.offset[0];
        const cl_int w0 = (cl_int)r.width[0], h0 = (cl_int)r.height[0];
        cl_int err = clSetKernelArg(mKFlip, 0, sizeof(cl_mem), &r.buffer);
        err |= clSetKernelArg(mKFlip, 1, sizeof(cl_ulong), &off0);
        err |= clSetKernelArg(mKFlip, 2, sizeof(cl_int), &w0);
        err |= clSetKernelArg(mKFlip, 3, sizeof(cl_int), &h0);
        const size_t global0[2] = { (size_t)w0, (size_t)(h0 / 2) };
        if (err == CL_SUCCESS && h0 >= 2) err = clEnqueueNDRangeKernel(mQueue, mKFlip, 2, nullptr, global0, nullptr, 0, nullptr, nullptr);
        if (err != CL_SUCCESS)
        {
            LL_WARNS("KVJ2KGpu") << "mip flip failed, OpenCL error " << err << LL_ENDL;
            clFinish(mQueue);
            return false;
        }
    }
    for (uint32_t m = 1; m < r.numMips; ++m)
    {
        const cl_ulong srcOff = (cl_ulong)r.offset[m - 1];
        const cl_ulong dstOff = (cl_ulong)r.offset[m];
        const cl_int dw = (cl_int)r.width[m], dh = (cl_int)r.height[m];
        cl_int err = clSetKernelArg(mKBox, 0, sizeof(cl_mem), &r.buffer);
        err |= clSetKernelArg(mKBox, 1, sizeof(cl_ulong), &srcOff);
        err |= clSetKernelArg(mKBox, 2, sizeof(cl_ulong), &dstOff);
        err |= clSetKernelArg(mKBox, 3, sizeof(cl_int), &dw);
        err |= clSetKernelArg(mKBox, 4, sizeof(cl_int), &dh);
        const size_t global[2] = { (size_t)dw, (size_t)dh };
        if (err == CL_SUCCESS) err = clEnqueueNDRangeKernel(mQueue, mKBox, 2, nullptr, global, nullptr, 0, nullptr, nullptr);
        if (err != CL_SUCCESS)
        {
            LL_WARNS("KVJ2KGpu") << "box mip build failed, OpenCL error " << err << LL_ENDL;
            clFinish(mQueue);
            return false;
        }
    }
    return clFinish(mQueue) == CL_SUCCESS;
}

// +--------------------------------------------------------------------------+
// | READBACK                                                                 |
// +--------------------------------------------------------------------------+

// [S24] blocking copy of one mip to the CPU, for consumers that still need raw pixels
bool KVJ2KGpu::readMip(const Result& r, uint32_t mip, std::vector<uint8_t>& rgba)
{
    if (!r.buffer || mip >= r.numMips || !mQueue) return false;
    const size_t bytes = (size_t)r.width[mip] * r.height[mip] * 4u;
    rgba.resize(bytes);
    std::lock_guard<std::mutex> lock(mMutex);
    const cl_int err = clEnqueueReadBuffer(mQueue, r.buffer, CL_TRUE, r.offset[mip], bytes, rgba.data(), 0, nullptr, nullptr);
    if (err != CL_SUCCESS)
    {
        LL_WARNS("KVJ2KGpu") << "readMip failed, OpenCL error " << err << LL_ENDL;
        rgba.clear();
        return false;
    }
    return true;
}

// +--------------------------------------------------------------------------+
// | VIEWER ADAPTER                                                           |
// +--------------------------------------------------------------------------+

namespace
{
    // Consecutive GPU failures after which the path switches itself off for the session
    constexpr int kMaxGpuFailures = 5;
    std::atomic<int> sGpuFailures{ 0 };
    // GPU memory kept for BC7 after decode; past this a texture is not retained and BC7 works from the CPU copy
    constexpr size_t kMaxRetainedBytes = 384u * 1024u * 1024u;
    std::atomic<size_t> sRetainedBytes{ 0 };

    // [S24] decode callback for LLImageJ2COJ: block table in, top-down RGBA8 of the top mip out
    bool gpuDecodeToRgba(const sl_gpu_capture& table, std::vector<U8>& rgba, std::shared_ptr<void>& gpuSource)
    {
        if (!gKVJ2KGpu.ensureInit())
        {
            LL_WARNS_ONCE("KVJ2KGpu") << "GPU J2K decode: no usable OpenCL device, using the CPU" << LL_ENDL;
            return false;
        }
        KVJ2KGpu::Options opts;
        KVJ2KGpu::Result res;
        if (!gKVJ2KGpu.decode(table, opts, res))
        {
            LL_WARNS_ONCE("KVJ2KGpu") << "GPU J2K decode refused or failed: "
                << (res.failReason ? res.failReason : "unknown") << ", using the CPU" << LL_ENDL;
            if (++sGpuFailures >= kMaxGpuFailures)
            {
                LL_WARNS("KVJ2KGpu") << "GPU J2K decode failed " << kMaxGpuFailures << " times in a row, switching it off" << LL_ENDL;
                kvJ2KGpuDisable();
            }
            return false;
        }
        const bool ok = gKVJ2KGpu.readMip(res, 0, rgba);
        if (ok)
        {
            sGpuFailures = 0;
        }
        // keep the mips for BC7 while there is room (as a box-filter chain); otherwise free them now
        if (ok && sRetainedBytes.load() + res.totalBytes <= kMaxRetainedBytes && gKVJ2KGpu.buildBoxMips(res))
        {
            auto hold = std::make_shared<KVJ2KGpuHold>();
            hold->bytes = res.totalBytes;
            hold->result = res;
            sRetainedBytes += hold->bytes;
            gpuSource = std::move(hold);
        }
        else
        {
            KVJ2KGpu::release(res);
        }
        return ok;
    }
}

// [S24] see the header
KVJ2KGpuHold::~KVJ2KGpuHold()
{
    sRetainedBytes -= bytes;
    KVJ2KGpu::release(result);
}

// [S24] see the header
const KVJ2KGpuHold* kvJ2KGpuHoldOf(const std::shared_ptr<void>& handle)
{
    return static_cast<const KVJ2KGpuHold*>(handle.get());
}

// [S24] see the header
void kvJ2KGpuApplySettings()
{
    const bool on = gSavedSettings.getBOOL("KVGpuJ2KDecode");
    if (on)
    {
        sGpuFailures = 0;
    }
    const S32 side = llclamp(gSavedSettings.getS32("KVGpuJ2KMinSize"), 512, 2048);
    LLImageJ2COJ::setGpuMaxInFlight(gSavedSettings.getS32("KVGpuJ2KInFlight"));
    LLImageJ2COJ::setGpuDecoder(on ? &gpuDecodeToRgba : nullptr, U32(side) * U32(side));
}

// [S24] see the header
void kvJ2KGpuDisable()
{
    LLImageJ2COJ::setGpuDecoder(nullptr, 0);
}
