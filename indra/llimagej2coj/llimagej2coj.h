/** 
 * @file llimagej2coj.h
 * @brief This is an implementation of JPEG2000 encode/decode using OpenJPEG.
 *
 * $LicenseInfo:firstyear=2006&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 * 
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * 
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 * 
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 * 
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#ifndef LL_LLIMAGEJ2COJ_H
#define LL_LLIMAGEJ2COJ_H

#include "llimagej2c.h"

#include <memory>
#include <vector>

const F32 LAST_TCP_RATE = 1.f/DEFAULT_COMPRESSION_RATE; // should be 8, giving a 1:8 ratio

struct sl_gpu_capture;

// S24 : a GPU tier-1 + wavelet decoder that lives above this library (newview/kvj2kgpu). Given the block table
// the OpenJPEG hook captured, it returns the decoded image as RGBA8, rows top-down, width * height * 4 bytes.
// false = could not decode on the GPU; the caller then decodes the stream on the CPU exactly as before.
// gpuSource may also come back holding the decoded mips still in GPU memory (the caller attaches it to the raw image).
typedef bool (*LLImageJ2COJGpuDecodeFn)(const sl_gpu_capture& table, std::vector<U8>& rgba, std::shared_ptr<void>& gpuSource);

class LLImageJ2COJ : public LLImageJ2CImpl
{	
public:
	LLImageJ2COJ();
	virtual ~LLImageJ2COJ() override;
protected:
	virtual bool getMetadata(LLImageJ2C &base) override;
	virtual bool decodeImpl(LLImageJ2C &base, LLImageRaw &raw_image, F32 decode_time, S32 first_channel, S32 max_channel_count) override;
	virtual bool encodeImpl(LLImageJ2C &base, const LLImageRaw &raw_image, const char* comment_text, F32 encode_time=0.0,
								bool reversible = false) override;
	virtual bool initDecode(LLImageJ2C &base, LLImageRaw &raw_image, int discard_level = -1, int* region = NULL) override;
	virtual bool initEncode(LLImageJ2C &base, LLImageRaw &raw_image, int blocks_size = -1, int precincts_size = -1, int levels = 0) override;
    virtual std::string getEngineInfo() const override;

public:
    // [S24] installs (or, with nullptr, removes) the GPU decoder; textures of at least minPixels use it. Thread-safe.
    static void setGpuDecoder(LLImageJ2COJGpuDecodeFn fn, U32 minPixels);
    // [S24] how many GPU decodes may run at once (1-4); further big textures decode on the CPU
    static void setGpuMaxInFlight(S32 maxInFlight);
};

#endif
