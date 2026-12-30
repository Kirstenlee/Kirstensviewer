/**
 * @file llimagej2coj.cpp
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

#ifndef OPJ_STATIC
#define OPJ_STATIC  // Force static linkage BEFORE any headers
#endif

#include "linden_common.h"
#include "llimagej2coj.h"

// ============================================================================
// Embedded OpenJPEG Integration (Default Mode)
// ============================================================================
// This implementation uses embedded, optimized OpenJPEG code compiled directly
// into llimagej2coj.lib. No external DLL is required.
//
// IMPORTANT: Embedded OpenJPEG is MORE STRICT than the old vcpkg DLL
// --------------------------------------------------------------------
// This exposes a pre-existing issue with RAM texture cache containing partial/
// truncated J2K data from interrupted downloads. The old DLL was more lenient
// and would attempt to decode partial data. The embedded version correctly 
// fails with "Stream too short" errors.
//
// MITIGATION: Dual opj_decoder_set_strict_mode(OPJ_FALSE) calls reduce false
// failures, but truly incomplete streams will still fail (correct behavior).
//
// USER WORKAROUND: Periodically clear RAM cache if textures don't appear after
// teleports (Advanced > Performance Tools > Clear Caches > RAM Cache).
// ============================================================================

#include "openjpeg/opj_config.h"  // Configuration
#include "openjpeg/sl_optimized/sl_config.h"  // SL-specific optimizations
#include "openjpeg/sl_optimized/sl_types.h"
#include "openjpeg/core/openjpeg.h"  // Embedded OpenJPEG API (from openjpeg/core/openjpeg.h)
#include "openjpeg/core/sl_gpu_capture.h"  // S24 : block table the GPU decode path captures
#include <atomic>
#include <vector>

#pragma message("=== BUILDING WITH EMBEDDED OPENJPEG (SL-OPTIMIZED) ===")

// ============================================================================
// OpenJPEG Threading - Conservative Tuning for Large Textures
// ============================================================================
// STRATEGY: Only use OpenJPEG internal threading for LARGE textures (1024x1024+)
// where wavelet decode parallelism provides real benefit.
// 
// RATIONALE:
//   - Small/medium textures (<=512): Single-threaded (threading overhead > benefit)
//   - Large textures (1024+): 2-3 threads for wavelet parallelism
//   - Very conservative to avoid over-subscription with viewer's ImageDecode pool
//
// MATH: 
//   - Viewer: 32 ImageDecode threads handling different textures
//   - Typically only 3-5 large textures decoding simultaneously 
//   - 5 large textures × 2 threads = 10 extra threads
//   - Total: 32 + 10 = 42 threads on 16-core system = reasonable
// ============================================================================
static int opj_get_optimal_threads_for_large_textures(U32 width, U32 height)
{
    // Only enable threading for genuinely large textures where it helps
    // 1024x1024 and above benefit from parallel wavelet decode
    if (width >= 1024 && height >= 1024)
    {
        // Conservative: use 2 threads to avoid over-subscription
        // Testing showed diminishing returns beyond 2 threads for JPEG2000
        return 2;
    }

    // All other textures: single-threaded (fast path, no overhead)
    return 0;  // 0 = disable OpenJPEG threading
}

// Factory function: see declaration in llimagej2c.cpp
LLImageJ2CImpl* fallbackCreateLLImageJ2CImpl()
{
    return new LLImageJ2COJ();
}

std::string LLImageJ2COJ::getEngineInfo() const
{
    return std::string("KV:" OPENJPEG_VERSION);
}

#if WANT_VERBOSE_OPJ_SPAM
// Return string from message, eliminating final \n if present
static std::string chomp(const char* msg)
{
    // stomp trailing \n
    std::string message = msg;
    if (!message.empty())
    {
        size_t last = message.size() - 1;
        if (message[last] == '\n')
        {
            message.resize(last);
        }
    }
    return message;
}
#endif

/**
sample error callback expecting a LLFILE* client object
*/
void error_callback(const char* msg, void*)
{
    // Error logging can be enabled for debugging by uncommenting below
    // Note: "Stream too short" errors are expected for incomplete cached textures
    // and are handled gracefully by the decoder's non-strict mode
    #if WANT_VERBOSE_OPJ_SPAM
    LL_WARNS("OpenJPEG") << "OpenJPEG ERROR: " << chomp(msg) << LL_ENDL;
    #endif
}
/**
sample warning callback expecting a LLFILE* client object
*/
void warning_callback(const char* msg, void*)
{
#if WANT_VERBOSE_OPJ_SPAM
    LL_WARNS("OpenJPEG") << "OpenJPEG WARNING: " << chomp(msg) << LL_ENDL;
#endif
}
/**
sample debug callback expecting no client object
*/
void info_callback(const char* msg, void*)
{
#if WANT_VERBOSE_OPJ_SPAM
    LL_INFOS() << "LLImageJ2COJ: " << chomp(msg) << LL_ENDL;
#endif
}

// Divide a by 2 to the power of b and round upwards
int ceildivpow2(int a, int b)
{
    return (a + (1 << b) - 1) >> b;
}

class JPEG2KBase
{
public:
    JPEG2KBase() = default;

    U8*        buffer = nullptr;
    OPJ_SIZE_T size = 0;
    OPJ_OFF_T  offset = 0;
};

static OPJ_SIZE_T opj_read(void * buffer, OPJ_SIZE_T bytes, void* user_data)
{
    llassert(user_data && buffer);

    JPEG2KBase* jpeg_codec = static_cast<JPEG2KBase*>(user_data);

    if (jpeg_codec->offset < 0 || static_cast<OPJ_SIZE_T>(jpeg_codec->offset) >= jpeg_codec->size)
    {
        jpeg_codec->offset = jpeg_codec->size;
        return static_cast<OPJ_SIZE_T>(-1); // Indicate EOF
    }

    OPJ_SIZE_T remainder = jpeg_codec->size - static_cast<OPJ_SIZE_T>(jpeg_codec->offset);
    OPJ_SIZE_T to_read = (bytes < remainder) ? bytes : remainder;

    memcpy(buffer, jpeg_codec->buffer + jpeg_codec->offset, to_read);
    jpeg_codec->offset += to_read;

    return to_read;
}

static OPJ_SIZE_T opj_write(void * buffer, OPJ_SIZE_T bytes, void* user_data)
{
    llassert(user_data && buffer);

    JPEG2KBase* jpeg_codec = static_cast<JPEG2KBase*>(user_data);
    OPJ_OFF_T required_offset = jpeg_codec->offset + static_cast<OPJ_OFF_T>(bytes);

    // Overflow check
    if (required_offset < jpeg_codec->offset)
        return 0; // Overflow detected

    // Resize if needed (exponential growth)
    if (required_offset > static_cast<OPJ_OFF_T>(jpeg_codec->size))
    {
        OPJ_SIZE_T new_size = jpeg_codec->size ? jpeg_codec->size : 1024;
        while (required_offset > static_cast<OPJ_OFF_T>(new_size))
            new_size *= 2;

        const OPJ_SIZE_T MAX_BUFFER_SIZE = 512 * 1024 * 1024; // 512 MB, increase if needed
        if (new_size > MAX_BUFFER_SIZE) return 0;

        U8* new_buffer = (U8*)ll_aligned_malloc_16(new_size);
        if (!new_buffer) return 0; // Allocation failed

        if (jpeg_codec->offset > 0)
            memcpy(new_buffer, jpeg_codec->buffer, static_cast<size_t>(jpeg_codec->offset));

        ll_aligned_free_16(jpeg_codec->buffer);
        jpeg_codec->buffer = new_buffer;
        jpeg_codec->size = new_size;
    }

    memcpy(jpeg_codec->buffer + jpeg_codec->offset, buffer, static_cast<size_t>(bytes));
    jpeg_codec->offset = required_offset;
    return bytes;
}

static OPJ_OFF_T opj_skip(OPJ_OFF_T bytes, void* user_data)
{
    llassert(user_data);
    JPEG2KBase* jpeg_codec = static_cast<JPEG2KBase*>(user_data);

    OPJ_OFF_T new_offset = jpeg_codec->offset + bytes;

    if (new_offset < 0 || new_offset > static_cast<OPJ_OFF_T>(jpeg_codec->size))
    {
        // Clamp and indicate EOF or error
        jpeg_codec->offset = llclamp<OPJ_OFF_T>(new_offset, 0, static_cast<OPJ_OFF_T>(jpeg_codec->size));
        return (OPJ_OFF_T)-1;
    }

    jpeg_codec->offset = new_offset;
    return bytes;
}

static OPJ_BOOL opj_seek(OPJ_OFF_T offset, void * user_data)
{
    llassert(user_data);
    JPEG2KBase* jpeg_codec = static_cast<JPEG2KBase*>(user_data);

    if (offset < 0 || offset > static_cast<OPJ_OFF_T>(jpeg_codec->size))
        return OPJ_FALSE;

    jpeg_codec->offset = offset;
    return OPJ_TRUE;
}

static void opj_free_user_data(void * user_data)
{
    llassert(user_data);

    JPEG2KBase* jpeg_codec = static_cast<JPEG2KBase*>(user_data);
    // Don't free, data is managed externally
    jpeg_codec->buffer = nullptr;
    jpeg_codec->size = 0;
    jpeg_codec->offset = 0;
}

static void opj_free_user_data_write(void * user_data)
{
    llassert(user_data);

    JPEG2KBase* jpeg_codec = static_cast<JPEG2KBase*>(user_data);
    // Free, data was allocated here
    if (jpeg_codec->buffer)
    {
    ll_aligned_free_16(jpeg_codec->buffer);
    jpeg_codec->buffer = nullptr;
    }
    jpeg_codec->size = 0;
    jpeg_codec->offset = 0;
}

/**
 * Estimates the number of layers necessary depending on the image surface (w x h)
 */
static U32 estimate_num_layers(U32 surface)
{
    if      (surface <= 1024)    return 2;  // Tiny (≤32×32)
    else if (surface <= 16384)   return 3;  // Small (≤128×128)
    else if (surface <= 262144)  return 4;  // Medium (≤512×512)
    else if (surface <= 1048576) return 5;  // Up to ~1MP
    else                         return 6;  // Up to ~1.5–2MP
}

/**
 * Sets the parameters.tcp_rates according to the number of layers and a last tcp_rate value (which equals to the final compression ratio).
 *
 * Example for 6 layers:
 *
 *  i = 5, parameters.tcp_rates[6 - 1 - 5] = 8.0f * (1 << (5 << 1)) = 8192  // Layer 5 (lowest quality)
 *  i = 4, parameters.tcp_rates[6 - 1 - 4] = 8.0f * (1 << (4 << 1)) = 2048  // Layer 4
 *  i = 3, parameters.tcp_rates[6 - 1 - 3] = 8.0f * (1 << (3 << 1)) =  512  // Layer 3
 *  i = 2, parameters.tcp_rates[6 - 1 - 2] = 8.0f * (1 << (2 << 1)) =  128  // Layer 2
 *  i = 1, parameters.tcp_rates[6 - 1 - 1] = 8.0f * (1 << (1 << 1)) =   32  // Layer 1
 *  i = 0, parameters.tcp_rates[6 - 1 - 0] = 8.0f * (1 << (0 << 1)) =    8  // Layer 0 (highest quality)
 *
 */
static void set_tcp_rates(opj_cparameters_t* parameters, U32 num_layers = 1, F32 last_tcp_rate = LAST_TCP_RATE)
{
    parameters->tcp_numlayers = num_layers;

    for (int i = num_layers - 1; i >= 0; i--)
    {
        parameters->tcp_rates[num_layers - 1 - i] = last_tcp_rate * static_cast<F32>(1 << (i << 1));
    }
}

// S24 : the GPU decoder, set from newview. Written rarely, read by every decode thread.
static std::atomic<LLImageJ2COJGpuDecodeFn> sGpuDecodeFn{ nullptr };
static std::atomic<U32> sGpuMinPixels{ 512u * 512u };
// [S24] GPU decodes in flight. The GPU runs one decode at a time, so more than a couple would only park decode
// threads on it while the CPU sits idle and small textures wait for a free thread (DecUpdate). Past this many,
// a texture is decoded on the CPU instead, so the GPU and the CPU work side by side.
static std::atomic<int> sGpuInFlight{ 0 };
static std::atomic<int> sGpuMaxInFlight{ 2 };

class JPEG2KDecode : public JPEG2KBase
{
public:

    JPEG2KDecode(S8 discardLevel)
    {
        memset(&parameters, 0, sizeof(opj_dparameters_t));
        opj_set_default_decoder_parameters(&parameters);
        parameters.cp_reduce = discardLevel;
        sl_gpu_capture_init(&gpuTable);
    }

    ~JPEG2KDecode()
    {
        sl_gpu_capture_free(&gpuTable);
        releaseGpuSlot();
        if (decoder)
        {
            opj_destroy_codec(decoder);
        }
        decoder = nullptr;

        if (image)
        {
            opj_image_destroy(image);
        }
        image = nullptr;

        if (stream)
        {
            opj_stream_destroy(stream);
        }
        stream = nullptr;

        if (codestream_info)
        {
            opj_destroy_cstr_info(&codestream_info);
        }
        codestream_info = nullptr;
    }

    bool readHeader(
        U8* data,
        U32 dataSize,
        S32& widthOut,
        S32& heightOut,
        S32& components,
        S32& discard_level)
    {
        parameters.flags |= OPJ_DPARAMETERS_DUMP_FLAG;
        // Clean up any existing decoder/stream/image before creating new ones
        if (decoder)
        {
            opj_destroy_codec(decoder);
            decoder = nullptr;
        }
        if (image)
        {
            opj_image_destroy(image);
            image = nullptr;
        }

        decoder = opj_create_decompress(OPJ_CODEC_J2K);

        /* catch events using our callbacks and give a local context */
        opj_set_error_handler(decoder, error_callback, nullptr);
        opj_set_warning_handler(decoder, warning_callback, nullptr);
        opj_set_info_handler(decoder, info_callback, nullptr);

        if (!opj_setup_decoder(decoder, &parameters))
        {
            return false;
        }

        if (stream)
        {
            opj_stream_destroy(stream);
        }

        stream = opj_stream_create(dataSize, true);
        if (!stream)
        {
            return false;
        }

        opj_stream_set_user_data(stream, this, opj_free_user_data);
        opj_stream_set_user_data_length(stream, dataSize);
        opj_stream_set_read_function(stream, opj_read);
        opj_stream_set_write_function(stream, opj_write);
        opj_stream_set_skip_function(stream, opj_skip);
        opj_stream_set_seek_function(stream, opj_seek);

        buffer = data;
        size = dataSize;
        offset = 0;

        // enable decoding partially loaded images
        opj_decoder_set_strict_mode(decoder, OPJ_FALSE);

        /* Read the main header of the codestream and if necessary the JP2 boxes*/
        if (!opj_read_header((opj_stream_t*)stream, decoder, &image))
        {
            return false;
        }

        codestream_info = opj_get_cstr_info(decoder);

        if (!codestream_info)
        {
            return false;
        }

        U32 tileDimX = codestream_info->tdx;
        U32 tileDimY = codestream_info->tdy;
        U32 tilesW = codestream_info->tw;
        U32 tilesH = codestream_info->th;

        widthOut = S32(tilesW * tileDimX);
        heightOut = S32(tilesH * tileDimY);
        components = codestream_info->nbcomps;

        discard_level = 0;
        while (tilesW > 1 && tilesH > 1 && discard_level < MAX_DISCARD_LEVEL)
        {
            discard_level++;
            tilesW >>= 1;
            tilesH >>= 1;
        }

        return true;
    }

    // [S24] allowGpu: let the GPU decoder take tier-1 and the wavelet stages (see gpuCaptured()); the image then
    // holds no pixel data. Falls back to the plain CPU decode inside this call for any stream the GPU cannot take.
    bool decode(U8* data, U32 dataSize, U32* channels, U8 discard_level, bool allowGpu = false)
    {
        parameters.flags &= ~OPJ_DPARAMETERS_DUMP_FLAG;
        gpuActive = false;
        // Clean up any existing decoder/stream/image before creating new ones
        if (decoder)
        {
            opj_destroy_codec(decoder);
            decoder = nullptr;
        }
        if (image)
        {
            opj_image_destroy(image);
            image = nullptr;
        }

        decoder = opj_create_decompress(OPJ_CODEC_J2K);

        // Enable decoding of partially loaded/truncated images BEFORE setup
        // This must be set early to initialize internal state correctly
        opj_decoder_set_strict_mode(decoder, OPJ_FALSE);

        opj_setup_decoder(decoder, &parameters);

        opj_set_info_handler(decoder, info_callback, this);
        opj_set_warning_handler(decoder, warning_callback, this);
        opj_set_error_handler(decoder, error_callback, this);

        if (stream)
        {
            opj_stream_destroy(stream);
        }

        stream = opj_stream_create(dataSize, true);
        if (!stream)
        {
            return false;
        }

        opj_stream_set_user_data(stream, this, opj_free_user_data);
        opj_stream_set_user_data_length(stream, dataSize);
        opj_stream_set_read_function(stream, opj_read);
        opj_stream_set_write_function(stream, opj_write);
        opj_stream_set_skip_function(stream, opj_skip);
        opj_stream_set_seek_function(stream, opj_seek);

        buffer = data;
        size = dataSize;
        offset = 0;

        if (image)
        {
            opj_image_destroy(image);
            image = nullptr;
        }

        // needs to happen before opj_read_header and opj_decode...
        opj_set_decoded_resolution_factor(decoder, discard_level);

        // Redundant strict mode setting here as well (belt and suspenders)
        // to ensure partial/truncated textures can decode
        opj_decoder_set_strict_mode(decoder, OPJ_FALSE);

        if (!opj_read_header(stream, decoder, &image))
        {
            return false;
        }

        // Conservative threading: ONLY enable for large textures (1024x1024+)
        // Small/medium textures stay single-threaded (fast path, no overhead)
        // Note: opj_codec_set_threads() failure is non-fatal - decoder continues single-threaded
        // TEMPORARILY DISABLED FOR TESTING - isolate fetch vs decode issue
        /*
        if (image && image->x1 >= 1024 && image->y1 >= 1024)
        {
            int num_threads = opj_get_optimal_threads_for_large_textures(image->x1, image->y1);
            if (num_threads > 0)
            {
                // If thread setup fails, decoder automatically falls back to single-threaded
                opj_codec_set_threads(decoder, num_threads);
            }
        }
        */

        // needs to happen before decode which may fail
        if (channels)
        {
            *channels = image->numcomps;
        }

        // [S24] reject sizes LLImageRaw cannot hold: U16 dimensions, and the byte
        // limit in LLImageBase::allocateData (its S32 size product can wrap).
        if (image->numcomps)
        {
            constexpr U64 MAX_RAW_BYTES = U64(MAX_IMAGE_AREA) * 16;
            const U32 w = image->comps[0].w; // full resolution until opj_decode
            const U32 h = image->comps[0].h;
            oversize = w > U16_MAX || h > U16_MAX || U64(w) * h * llmin(image->numcomps, 4u) > MAX_RAW_BYTES;
            if (oversize)
            {
                LL_WARNS("Texture") << "Rejecting J2C image, unsupported size " << w << "x" << h << LL_ENDL;
                return false;
            }
        }

        // [S24] capture the code-blocks for the GPU instead of running tier-1 on the CPU. Only for big 3 and 4
        // channel textures; small ones are as fast on the CPU.
        releaseGpuSlot();
        bool gpuWanted = allowGpu && sGpuDecodeFn.load() && (image->numcomps == 3 || image->numcomps == 4) &&
            U64(image->comps[0].w) * image->comps[0].h >= sGpuMinPixels.load();
        if (gpuWanted)
        {
            if (sGpuInFlight.fetch_add(1) < sGpuMaxInFlight.load())
            {
                gpuSlot = true;
            }
            else
            {
                sGpuInFlight.fetch_sub(1);
                gpuWanted = false; // GPU busy: this one decodes on the CPU
            }
        }
        if (gpuWanted)
        {
            sl_gpu_capture_reset(&gpuTable);
            opj_sl_set_gpu_capture(decoder, &gpuTable);
        }

        OPJ_BOOL decoded = opj_decode(decoder, stream, image);
        gpuActive = gpuWanted && decoded && gpuTable.active;

        // count was zero.  The latter is just a sanity check before we
        // dereference the array.
        if (!decoded || !image || !image->numcomps)
        {
            opj_end_decompress(decoder, stream);
            return false;
        }

        opj_end_decompress(decoder, stream);

        return true;
    }

    opj_image_t* getImage() { return image; }

    bool isOversize() const { return oversize; }

    // [S24] gives back this decode's GPU admission slot (safe to call twice)
    void releaseGpuSlot()
    {
        if (gpuSlot)
        {
            gpuSlot = false;
            sGpuInFlight.fetch_sub(1);
        }
    }

    // [S24] true when the last decode() captured a block table for the GPU instead of producing pixels
    bool gpuCaptured() const { return gpuActive; }
    const sl_gpu_capture_t& gpuTableRef() const { return gpuTable; }

private:
    bool                      oversize = false;
    bool                      gpuActive = false;
    bool                      gpuSlot = false;
    sl_gpu_capture_t          gpuTable;
    opj_dparameters_t         parameters;
    opj_image_t*              image = nullptr;
    opj_codec_t*              decoder = nullptr;
    opj_stream_t*             stream = nullptr;
    opj_codestream_info_v2_t* codestream_info = nullptr;
};

class JPEG2KEncode : public JPEG2KBase
{
public:
    const OPJ_UINT32 TILE_SIZE = 64 * 64 * 3;

    JPEG2KEncode(const char* comment_text_in, bool reversible)
    {
        memset(&parameters, 0, sizeof(opj_cparameters_t));

        opj_set_default_encoder_parameters(&parameters);
        parameters.cod_format = OPJ_CODEC_J2K;
        parameters.prog_order = OPJ_RLCP; // should be the default, but, just in case
        parameters.cp_disto_alloc = 1;
        parameters.max_cs_size = 0;       // do not cap max size because we're using tcp_rates and also irrelevant with lossless.

        if (reversible)
        {
            parameters.irreversible = 0; // should be the default, but, just in case
            parameters.tcp_numlayers = 1;
            /* documentation seems to be wrong, should be 0.0f for lossless, not 1.0f
               see https://github.com/uclouvain/openjpeg/blob/39e8c50a2f9bdcf36810ee3d41bcbf1cc78968ae/src/lib/openjp2/j2k.c#L7755
            */
            parameters.tcp_rates[0] = 0.0f;
        }
        else
        {
            parameters.irreversible = 1;
        }

        if (comment_text)
        {
            free(comment_text);
        }
        comment_text = comment_text_in ? strdup(comment_text_in) : nullptr;

        parameters.cp_comment = comment_text ? comment_text : (char*)"no comment";
        llassert(parameters.cp_comment);
    }

    ~JPEG2KEncode()
    {
        if (encoder)
        {
            opj_destroy_codec(encoder);
        }
        encoder = nullptr;

        if (image)
        {
            opj_image_destroy(image);
        }
        image = nullptr;

        if (stream)
        {
            opj_stream_destroy(stream);
        }
        stream = nullptr;

        if (comment_text)
        {
            free(comment_text);
        }
        comment_text = nullptr;
    }

    bool encode(const LLImageRaw& rawImageIn, LLImageJ2C &compressedImageOut)
    {
        LLImageDataSharedLock lockIn(&rawImageIn);
        LLImageDataLock lockOut(&compressedImageOut);

        setImage(rawImageIn);

        encoder = opj_create_compress(OPJ_CODEC_J2K);

        /* catch events using our callbacks and give a local context */
        opj_set_error_handler(encoder, error_callback, nullptr);
        opj_set_warning_handler(encoder, warning_callback, nullptr);
        opj_set_info_handler(encoder, info_callback, nullptr);

        parameters.tcp_mct = (image->numcomps >= 3) ? 1 : 0;


        // if not lossless compression, computes tcp_numlayers and max_cs_size depending on the image dimensions
        if( parameters.irreversible )
        {

            // computes a number of layers
            U32 surface = rawImageIn.getWidth() * rawImageIn.getHeight();

            // gets the necessary number of layers
            U32 nb_layers = estimate_num_layers(surface);

            // for each subsequent layer, computes its rate and adds surface * numcomps * 1/rate to the max_cs_size
            set_tcp_rates(&parameters, nb_layers, LAST_TCP_RATE);

        }

        U32 width_tiles = (rawImageIn.getWidth() >> 6);
        U32 height_tiles = (rawImageIn.getHeight() >> 6);

        // Allow images with a width or height that are MIN_IMAGE_SIZE <= x < 64
        if (width_tiles == 0 && (rawImageIn.getWidth() >= MIN_IMAGE_SIZE))
        {
            width_tiles = 1;
        }
        if (height_tiles == 0 && (rawImageIn.getHeight() >= MIN_IMAGE_SIZE))
        {
            height_tiles = 1;
        }

        if (width_tiles == 1 || height_tiles == 1)
        {
            // Images with either dimension less than 32 need less number of resolutions otherwise they error
            int min_dim = rawImageIn.getWidth() < rawImageIn.getHeight() ? rawImageIn.getWidth() : rawImageIn.getHeight();
            int max_res = 1 + (int)floor(log2(min_dim));
            parameters.numresolution = max_res;
        }

        if (!opj_setup_encoder(encoder, &parameters, image))
        {
            return false;
        }

        U32 tile_count = width_tiles * height_tiles;
        U32 data_size_guess = tile_count * TILE_SIZE;

        // will be freed in opj_free_user_data_write
        buffer = (U8*)ll_aligned_malloc_16(data_size_guess);
        size = data_size_guess;
        offset = 0;

        memset(buffer, 0, data_size_guess);

        if (stream)
        {
            opj_stream_destroy(stream);
        }

        stream = opj_stream_create(data_size_guess, OPJ_FALSE);
        if (!stream)
        {
            return false;
        }

        opj_stream_set_user_data(stream, this, opj_free_user_data_write);
        opj_stream_set_user_data_length(stream, data_size_guess);
        opj_stream_set_read_function(stream, opj_read);
        opj_stream_set_write_function(stream, opj_write);
        opj_stream_set_skip_function(stream, opj_skip);
        opj_stream_set_seek_function(stream, opj_seek);

        OPJ_BOOL started = opj_start_compress(encoder, image, stream);
        
        if (!started)
        {
            return false;
        }

        if (!opj_encode(encoder, stream))
        {
            return false;
        }

        OPJ_BOOL encoded = opj_end_compress(encoder, stream);

        // if we successfully encoded, then stream out the compressed data...
        if (encoded)
        {
            // "append" (set) the data we "streamed" (memcopied) for writing to the formatted image
            // with side-effect of setting the actually encoded size  to same
            compressedImageOut.allocateData((S32)offset);
            memcpy(compressedImageOut.getData(), buffer, offset);
            compressedImageOut.updateData(); // update width, height etc from header
        }
        return encoded;
    }

    void setImage(const LLImageRaw& raw)
    {
        S32 numcomps = raw.getComponents();
        S32 width = raw.getWidth();
        S32 height = raw.getHeight();

        std::vector<opj_image_cmptparm_t> cmptparm(numcomps);

        for (S32 c = 0; c < numcomps; c++)
        {
            cmptparm[c].prec = 8;
            cmptparm[c].sgnd = 0;
            cmptparm[c].dx = parameters.subsampling_dx;
            cmptparm[c].dy = parameters.subsampling_dy;
            cmptparm[c].w = width;
            cmptparm[c].h = height;
        }

        image = opj_image_create(numcomps, cmptparm.data(), OPJ_CLRSPC_SRGB);

        image->x1 = width;
        image->y1 = height;

        const U8 *src_datap = raw.getData();

        S32 i = 0;
        for (S32 y = height - 1; y >= 0; y--)
        {
            for (S32 x = 0; x < width; x++)
            {
                const U8 *pixel = src_datap + (y*width + x) * numcomps;
                for (S32 c = 0; c < numcomps; c++)
                {
                    image->comps[c].data[i] = *pixel;
                    pixel++;
                }
                i++;
            }
        }

        // This likely works, but there seems to be an issue openjpeg side
        // check over after gixing that.

        // De-interleave to component plane data
        /*
        switch (numcomps)
        {
        case 0:
        default:
            break;

        case 1:
        {
            U32 rBitDepth = image->comps[0].bpp;
            U32 bytesPerPixel = rBitDepth >> 3;
            memcpy(image->comps[0].data, src, width * height * bytesPerPixel);
        }
        break;

        case 2:
        {
            U32 rBitDepth = image->comps[0].bpp;
            U32 gBitDepth = image->comps[1].bpp;
            U32 totalBitDepth = rBitDepth + gBitDepth;
            U32 bytesPerPixel = totalBitDepth >> 3;
            U32 stride = width * bytesPerPixel;
            U32 offset = 0;
            for (S32 y = height - 1; y >= 0; y--)
            {
                const U8* component = src + (y * stride);
                for (S32 x = 0; x < width; x++)
                {
                    image->comps[0].data[offset] = *component++;
                    image->comps[1].data[offset] = *component++;
                    offset++;
                }
            }
        }
        break;

        case 3:
        {
            U32 rBitDepth = image->comps[0].bpp;
            U32 gBitDepth = image->comps[1].bpp;
            U32 bBitDepth = image->comps[2].bpp;
            U32 totalBitDepth = rBitDepth + gBitDepth + bBitDepth;
            U32 bytesPerPixel = totalBitDepth >> 3;
            U32 stride = width * bytesPerPixel;
            U32 offset = 0;
            for (S32 y = height - 1; y >= 0; y--)
            {
                const U8* component = src + (y * stride);
                for (S32 x = 0; x < width; x++)
                {
                    image->comps[0].data[offset] = *component++;
                    image->comps[1].data[offset] = *component++;
                    image->comps[2].data[offset] = *component++;
                    offset++;
                }
            }
        }
        break;


        case 4:
        {
            U32 rBitDepth = image->comps[0].bpp;
            U32 gBitDepth = image->comps[1].bpp;
            U32 bBitDepth = image->comps[2].bpp;
            U32 aBitDepth = image->comps[3].bpp;

            U32 totalBitDepth = rBitDepth + gBitDepth + bBitDepth + aBitDepth;
            U32 bytesPerPixel = totalBitDepth >> 3;

            U32 stride = width * bytesPerPixel;
            U32 offset = 0;
            for (S32 y = height - 1; y >= 0; y--)
            {
                const U8* component = src + (y * stride);
                for (S32 x = 0; x < width; x++)
                {
                    image->comps[0].data[offset] = *component++;
                    image->comps[1].data[offset] = *component++;
                    image->comps[2].data[offset] = *component++;
                    image->comps[3].data[offset] = *component++;
                    offset++;
                }
            }
        }
        break;
        }*/
    }

    opj_image_t* getImage() { return image; }

private:
    opj_cparameters_t   parameters;
    opj_image_t*        image = nullptr;
    opj_codec_t*        encoder = nullptr;
    opj_stream_t*       stream = nullptr;
    char*               comment_text = nullptr;
};


LLImageJ2COJ::LLImageJ2COJ()
    : LLImageJ2CImpl()
{
}


LLImageJ2COJ::~LLImageJ2COJ()
{
}

// [S24] see the header
void LLImageJ2COJ::setGpuMaxInFlight(S32 maxInFlight)
{
    sGpuMaxInFlight.store(llclamp(maxInFlight, 1, 4));
}

// [S24] see the header
void LLImageJ2COJ::setGpuDecoder(LLImageJ2COJGpuDecodeFn fn, U32 minPixels)
{
    sGpuMinPixels.store(minPixels);
    sGpuDecodeFn.store(fn);
}

bool LLImageJ2COJ::initDecode(LLImageJ2C &base, LLImageRaw &raw_image, int discard_level, int* region)
{
    base.mDiscardLevel = discard_level;
    return false;
}

bool LLImageJ2COJ::initEncode(LLImageJ2C &base, LLImageRaw &raw_image, int blocks_size, int precincts_size, int levels)
{
    // No specific implementation for this method in the OpenJpeg case
    return false;
}

#if defined(__AVX2__)
#include <immintrin.h>

// [S24] Interleaves three or four decoded components into the raw image eight pixels at a time: rows
// flipped, low byte kept, exactly as the scalar loop in decodeImpl() does. Returns false for any other
// channel count so the caller uses that loop.
static bool interleaveComponentsAVX2(const opj_image_t* image, S32 first_channel, S32 channels, U32 width, U32 height, U32 comp_width, U8* rawp)
{
    if (channels != 3 && channels != 4)
    {
        return false;
    }

    const __m256i low = _mm256_set1_epi32(0xFF);
    const __m256i pack3 = _mm256_setr_epi8(0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14, -1, -1, -1, -1,
                                           0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14, -1, -1, -1, -1);
    const S32* src[4] = { nullptr, nullptr, nullptr, nullptr };
    for (S32 c = 0; c < channels; c++)
    {
        src[c] = image->comps[first_channel + c].data;
    }

    for (U32 row = 0; row < height; row++)
    {
        const size_t so = (size_t)(height - 1 - row) * comp_width;
        U8* d = rawp + (size_t)row * width * channels;
        U32 x = 0;
        if (channels == 4)
        {
            for (; x + 8 <= width; x += 8)
            {
                __m256i p = _mm256_and_si256(_mm256_loadu_si256((const __m256i*)(src[0] + so + x)), low);
                p = _mm256_or_si256(p, _mm256_slli_epi32(_mm256_and_si256(_mm256_loadu_si256((const __m256i*)(src[1] + so + x)), low), 8));
                p = _mm256_or_si256(p, _mm256_slli_epi32(_mm256_and_si256(_mm256_loadu_si256((const __m256i*)(src[2] + so + x)), low), 16));
                p = _mm256_or_si256(p, _mm256_slli_epi32(_mm256_loadu_si256((const __m256i*)(src[3] + so + x)), 24));
                _mm256_storeu_si256((__m256i*)(d + (size_t)x * 4), p);
            }
        }
        else
        {
            // each block writes 28 bytes for 24 of pixel data, so stop two pixels short of the row end
            for (; x + 10 <= width; x += 8)
            {
                __m256i p = _mm256_and_si256(_mm256_loadu_si256((const __m256i*)(src[0] + so + x)), low);
                p = _mm256_or_si256(p, _mm256_slli_epi32(_mm256_and_si256(_mm256_loadu_si256((const __m256i*)(src[1] + so + x)), low), 8));
                p = _mm256_or_si256(p, _mm256_slli_epi32(_mm256_and_si256(_mm256_loadu_si256((const __m256i*)(src[2] + so + x)), low), 16));
                p = _mm256_shuffle_epi8(p, pack3);
                _mm_storeu_si128((__m128i*)(d + (size_t)x * 3), _mm256_castsi256_si128(p));
                _mm_storeu_si128((__m128i*)(d + (size_t)x * 3 + 12), _mm256_extracti128_si256(p, 1));
            }
        }
        for (; x < width; x++)
        {
            for (S32 c = 0; c < channels; c++)
            {
                d[(size_t)x * channels + c] = (U8)src[c][so + x];
            }
        }
    }
    return true;
}
#endif

bool LLImageJ2COJ::decodeImpl(LLImageJ2C &base, LLImageRaw &raw_image, F32 decode_time, S32 first_channel, S32 max_channel_count)
{
    LLImageDataLock lockIn(&base);
    LLImageDataLock lockOut(&raw_image);

    JPEG2KDecode decoder(0);

    U32 image_channels = 0;
    S32 data_size = base.getDataSize();
    S32 max_bytes = (base.getMaxBytes() ? base.getMaxBytes() : data_size);
    bool decoded = decoder.decode(base.getData(), max_bytes, &image_channels, base.mDiscardLevel, true);

    // [S24] hard failure: decodeChannels() drops the raw data and returns false
    if (decoder.isOversize())
    {
        base.decodeFailed();
        return true;
    }

    // set correct channel count early so failed decodes don't miss it...
    S32 channels = (S32)image_channels - first_channel;
    channels = llmin(channels, max_channel_count);

    if (!decoded)
    {
        // Decode failed - typically due to incomplete/truncated stream data in cache
        // 
        // ROOT CAUSE: RAM texture cache can contain partial/truncated J2K data from 
        // interrupted downloads. The embedded OpenJPEG is stricter than the old vcpkg 
        // DLL and correctly fails on "Stream too short, expected SOT" errors.
        //
        // SYMPTOMS: Invisible textures after teleport that appear after cache clear
        //
        // WORKAROUND: Users should periodically clear RAM cache (Advanced > Performance 
        // Tools > Clear Caches > RAM Cache) if textures fail to appear after teleports.
        //
        // FUTURE FIX: Need cache invalidation mechanism to automatically discard bad 
        // entries and re-fetch from server. This requires upstream changes to texture 
        // fetch/cache system to detect "incomplete data" decode failures vs "corrupt data".

        // reset the channel count if necessary
        if (raw_image.getComponents() != channels)
        {
            raw_image.resize(raw_image.getWidth(), raw_image.getHeight(), S8(channels));
        }

        // [LL] reported, so the bad cached copy is dropped and fetched again
        base.decodeFailed();
        LL_DEBUGS("Texture") << "ERROR -> decodeImpl: failed to decode image!" << LL_ENDL;
        return true; // done (decode attempt complete, even though it failed)
    }

    opj_image_t *image = decoder.getImage();

    // [S24] the GPU path: tier-1 and the wavelet ran on the GPU, so the image holds no pixels. The result is
    // rebuilt from the GPU's RGBA8 here, in the order and channel count the CPU path below produces. Any failure
    // (device lost, unsupported stream) re-decodes the same bytes on the CPU.
    if (decoder.gpuCaptured())
    {
        const sl_gpu_capture_t& table = decoder.gpuTableRef();
        std::vector<U8> rgba;
        LLImageJ2COJGpuDecodeFn gpuFn = sGpuDecodeFn.load();
        const S32 gpuChannels = S32(image_channels) - first_channel;
        const bool shapeOk = first_channel == 0 && gpuChannels == S32(table.numComps) && max_channel_count >= gpuChannels &&
            image->comps[0].w == table.width && image->comps[0].h == table.height;
        std::shared_ptr<void> gpuSource;
        const bool gpuOk = gpuFn && shapeOk && gpuFn(table, rgba, gpuSource);
        decoder.releaseGpuSlot();
        if (gpuOk && rgba.size() == size_t(table.width) * table.height * 4)
        {
            const U32 width = table.width;
            const U32 height = table.height;
            if (!raw_image.resize(U16(width), U16(height), S8(gpuChannels)))
            {
                base.decodeFailed();
                return true;
            }
            U8* dst = raw_image.getData();
            for (U32 row = 0; row < height; row++)
            {
                const U8* src = rgba.data() + size_t(height - 1 - row) * width * 4;
                U8* d = dst + size_t(row) * width * gpuChannels;
                if (gpuChannels == 4)
                {
                    memcpy(d, src, size_t(width) * 4);
                }
                else
                {
                    for (U32 x = 0; x < width; x++)
                    {
                        d[x * 3 + 0] = src[x * 4 + 0];
                        d[x * 3 + 1] = src[x * 4 + 1];
                        d[x * 3 + 2] = src[x * 4 + 2];
                    }
                }
            }
            raw_image.setGpuSource(std::move(gpuSource)); // after the resize above, which drops any old handle
            raw_image.setFromGpu(true);
            base.setDiscardLevel(image->comps[0].factor);
            return true; // done
        }

        // GPU could not finish: decode again on the CPU
        LL_WARNS_ONCE("Texture") << "GPU J2K decode did not complete (shape ok " << shapeOk << "), decoding on the CPU" << LL_ENDL;
        decoded = decoder.decode(base.getData(), max_bytes, &image_channels, base.mDiscardLevel, false);
        if (!decoded)
        {
            base.decodeFailed();
            return true;
        }
        image = decoder.getImage();
    }

    // Component buffers are allocated in an image width by height buffer.
    // The image placed in that buffer is ceil(width/2^factor) by
    // ceil(height/2^factor) and if the factor isn't zero it will be at the
    // top left of the buffer with black filled in the rest of the pixels.
    // It is integer math so the formula is written in ceildivpo2.
    // (Assuming all the components have the same width, height and
    // factor.)
    U32 comp_width = image->comps[0].w; // leave this unshifted by 'f' discard factor, the strides are always for the full buffer width
    U32 f = image->comps[0].factor;

    // do size the texture to the mem we'll acrually use...
    U32 width = image->comps[0].w;
    U32 height = image->comps[0].h;

    // [S24] the copy below reads every channel with comps[0]'s size and stride
    for (S32 comp = first_channel; comp < first_channel + channels; comp++)
    {
        const opj_image_comp_t& c = image->comps[comp];
        if (c.w != width || c.h != height || c.factor != f || !c.data)
        {
            LL_WARNS_ONCE("Texture") << "Rejecting J2C image, mismatched or missing channel data" << LL_ENDL;
            base.decodeFailed();
            return true;
        }
    }

    if (!raw_image.resize(U16(width), U16(height), S8(channels)))
    {
        base.decodeFailed();
        return true;
    }

    U8 *rawp = raw_image.getData();

#if defined(__AVX2__)
    if (interleaveComponentsAVX2(image, first_channel, channels, width, height, comp_width, rawp))
    {
        base.setDiscardLevel(f);
        return true; // done
    }
#endif

    // first_channel is what channel to start copying from
    // dest is what channel to copy to.  first_channel comes from the
    // argument, dest always starts writing at channel zero.
    for (S32 comp = first_channel, dest = 0; comp < first_channel + channels; comp++, dest++)
    {
        llassert(image->comps[comp].data);
        if (image->comps[comp].data)
        {
            S32 offset = dest;
            for (S32 y = (height - 1); y >= 0; y--)
            {
                for (U32 x = 0; x < width; x++)
                {
                    rawp[offset] = image->comps[comp].data[y*comp_width + x];
                    offset += channels;
                }
            }
        }
        else // Some rare OpenJPEG versions have this bug.
        {
            LL_DEBUGS("Texture") << "ERROR -> decodeImpl: failed! (OpenJPEG bug)" << LL_ENDL;
        }
    }

    base.setDiscardLevel(f);

    return true; // done
}


bool LLImageJ2COJ::encodeImpl(LLImageJ2C &base, const LLImageRaw &raw_image, const char* comment_text, F32 encode_time, bool reversible)
{
    if (raw_image.isBufferInvalid())
    {
        base.setLastError("Invalid input, no buffer");
        return false;
    }

    JPEG2KEncode encode(comment_text, reversible);
    bool encoded = encode.encode(raw_image, base);
    if (!encoded)
    {
        LL_WARNS() << "Openjpeg encoding was unsuccessful, returning false" << LL_ENDL;
    }
    return encoded;
}

bool LLImageJ2COJ::getMetadata(LLImageJ2C &base)
{
    LLImageDataLock lock(&base);

    JPEG2KDecode decode(0);

    S32 width = 0;
    S32 height = 0;
    S32 components = 0;
    S32 discard_level = 0;

    U32 dataSize = base.getDataSize();
    U8* data = base.getData();
    bool header_read = decode.readHeader(data, dataSize, width, height, components, discard_level);
    if (!header_read)
    {
        return false;
    }

    base.mDiscardLevel = discard_level;
    base.setSize(width, height, components);
    return true;
}


