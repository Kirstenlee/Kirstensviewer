/**
 * @file DXFontFreetype.h
 * @brief Font library wrapper
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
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

#ifndef LL_LLFONTFREETYPE_H
#define LL_LLFONTFREETYPE_H

#include "llpointer.h"
#include "llstl.h"

#include "DXImage.h"
#include "DXFontBitmapCache.h"

#include <unordered_map>

// Hack.  FT_Face is just a typedef for a pointer to a struct,
// but there's no simple forward declarations file for FreeType,
// and the main include file is 200K.
// We'll forward declare the struct here.  JC
struct FT_FaceRec_;
typedef struct FT_FaceRec_* LLFT_Face;
struct FT_StreamRec_;
typedef struct FT_StreamRec_ LLFT_Stream;
enum class EFontHinting : S32;

namespace ll
{
    namespace fonts
    {
        class LoadedFont;
    }
}

class DXFontManager
{
public:
    static void initClass();
    static void cleanupClass();

    U8 const *loadFont( std::string const &aFilename, long &a_Size );

private:
    DXFontManager();
    ~DXFontManager();

    void unloadAllFonts();
    std::map< std::string, std::shared_ptr<ll::fonts::LoadedFont> > m_LoadedFonts;
};

struct DXFontGlyphInfo
{
    DXFontGlyphInfo(U32 index, EFontGlyphType glyph_type);
    DXFontGlyphInfo(const DXFontGlyphInfo& fgi);

    U32 mGlyphIndex;
    EFontGlyphType mGlyphType;
    llwchar mChar;


    // Metrics
    S32 mWidth;         // In pixels
    S32 mHeight;        // In pixels
    F32 mXAdvanceRaw;   // In pixels, don't use directly, use getXAdvance() for tabular numbers to work correctly.
    F32 mYAdvance;      // In pixels

    // Information for actually rendering
    S32 mXBitmapOffset; // Offset to the origin in the bitmap
    S32 mYBitmapOffset; // Offset to the origin in the bitmap
    S32 mXBearing;  // Distance from baseline to left in pixels
    S32 mYBearing;  // Distance from baseline to top in pixels
    S32 mLsbDelta;  // FreeType subpixel left side bearing delta (26.6 units)
    S32 mRsbDelta;  // FreeType subpixel right side bearing delta (26.6 units)
    std::pair<EFontGlyphType, S32> mBitmapEntry; // Which bitmap in the bitmap cache contains this glyph
};

extern DXFontManager *gFontManagerp;

class DXFontFreetype : public LLRefCount
{
public:
    DXFontFreetype();
    ~DXFontFreetype();

    // is_fallback should be true for fallback fonts that aren't used
    // to render directly (Unicode backup, primarily)
    bool loadFace(const std::string& filename, F32 point_size, F32 vert_dpi, F32 horz_dpi, S32 weight, bool is_fallback, S32 face_n, EFontHinting hinting, S32 flags);

    S32 getNumFaces(const std::string& filename);

    typedef std::function<bool(llwchar)> char_functor_t;
    void addFallbackFont(const LLPointer<DXFontFreetype>& fallback_font, const char_functor_t& functor = nullptr);

    // Global font metrics - in units of pixels
    F32 getLineHeight() const;
    F32 getAscenderHeight() const;
    F32 getDescenderHeight() const;


// For a lowercase "g":
//
//  ------------------------------
//                       ^     ^
//                       |     |
//              xxx x    |Ascender
//             x   x     v     |
//  ---------   xxxx-------------- Baseline
//  ^              x           |
//  | Descender    x           |
//  v           xxxx           |LineHeight
//  -----------------------    |
//                             v
//  ------------------------------

    enum
    {
        FIRST_CHAR = 32,
        NUM_CHARS = 127 - 32,
        LAST_CHAR_BASIC = 127,

        // Need full 8-bit ascii range for spanish
        NUM_CHARS_FULL = 255 - 32,
        LAST_CHAR_FULL = 255
    };

    F32 getXAdvance(llwchar wc) const;
    F32 getXAdvance(const DXFontGlyphInfo* glyph) const;
    F32 getXKerning(llwchar char_left, llwchar char_right) const; // Get the kerning between the two characters
    F32 getXKerning(const DXFontGlyphInfo* left_glyph_info, const DXFontGlyphInfo* right_glyph_info) const; // Get the kerning between the two characters

    F32 getMaxDigitWidth() const { return mMaxDigitWidth; }
    S32 getFontWeight() const { return mWeight; }

    DXFontGlyphInfo* getGlyphInfo(llwchar wch, EFontGlyphType glyph_type) const;

    void reset(F32 vert_dpi, F32 horz_dpi);

    void destroyDX();

    const std::string& getName() const;

    void       dumpFontBitmaps() const;
    const DXFontBitmapCache* getFontBitmapCache() const;

    void setStyle(U8 style);
    U8 getStyle() const;

private:
    void resetBitmapCache();
    void setSubImageLuminanceAlpha(U32 x, U32 y, U32 bitmap_num, U32 width, U32 height, U8 *data, S32 stride = 0) const;
    bool setSubImageBGRA(U32 x, U32 y, U32 bitmap_num, U16 width, U16 height, const U8* data, U32 stride) const;
    bool setVariationAxis(const std::string& axis_tag, F32 value);
    bool hasGlyph(llwchar wch) const;       // Has a glyph for this character
    DXFontGlyphInfo* addGlyph(llwchar wch, EFontGlyphType glyph_type) const;        // Add a new character to the font if necessary
    DXFontGlyphInfo* addGlyphFromFont(
        const DXFontFreetype *fontp,
        llwchar wch,
        U32 glyph_index,
        EFontGlyphType bitmap_type) const; // Add a glyph from this font to the other (returns the glyph_index, 0 if not found)
    void renderGlyph(EFontGlyphType bitmap_type, U32 glyph_index, llwchar wch) const;
    void insertGlyphInfo(llwchar wch, DXFontGlyphInfo* gi) const;

    std::string mName;

    U8 mStyle;

    F32 mPointSize;
    F32 mAscender;
    F32 mDescender;
    F32 mLineHeight;
    mutable F32 mMaxDigitWidth;

    LLFT_Face mFTFace;

    bool mIsFallback;
    EFontHinting mHinting;
    S32 mFontFlags;
    S32 mWeight = -1;
    typedef std::pair<LLPointer<DXFontFreetype>, char_functor_t> fallback_font_t;
    typedef std::vector<fallback_font_t> fallback_font_vector_t;
    fallback_font_vector_t mFallbackFonts; // A list of fallback fonts to look for glyphs in (for Unicode chars)

    // *NOTE: the same glyph can be present with multiple representations (but the pointer is always unique)
    typedef std::unordered_multimap<llwchar, DXFontGlyphInfo*> char_glyph_info_map_t;
    mutable char_glyph_info_map_t mCharGlyphInfoMap; // Information about glyph location in bitmap

    mutable DXFontBitmapCache* mFontBitmapCachep;

    mutable S32 mRenderGlyphCount;
};

#endif // LL_FONTFREETYPE_H
