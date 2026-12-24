/**
 * @file DXFontRegistry.h
 * @author Brad Payne
 * @brief Storage for fonts.
 *
 * $LicenseInfo:firstyear=2008&license=viewerlgpl$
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

#ifndef LL_LLFONTREGISTRY_H
#define LL_LLFONTREGISTRY_H

#include "llpointer.h"

class DXFont;

typedef std::vector<std::string> string_vec_t;

enum class EFontHinting : S32
{
    DEFAULT = 0,
    NO_HINTING = 0x8000U,
    FORCE_AUTOHINT = 0x20,
};

struct DXFontFileInfo
{
    DXFontFileInfo(const std::string& file_name, EFontHinting hinting, S32 flags, F32 size_delta, S32 weight, const std::function<bool(llwchar)>& char_functor = nullptr)
        : FileName(file_name)
        , CharFunctor(char_functor)
        , mHinting(hinting)
        , mFlags(flags)
        , mSizeDelta(size_delta)
        , mWeight(weight)
    {
    }

    DXFontFileInfo(const DXFontFileInfo& ffi, EFontHinting hinting, S32 flags, F32 size_delta, S32 weight)
        : FileName(ffi.FileName)
        , CharFunctor(ffi.CharFunctor)
        , mHinting(hinting)
        , mFlags(flags)
        , mSizeDelta(size_delta)
        , mWeight(weight)
    {
    }

    std::string FileName;
    std::function<bool(llwchar)> CharFunctor;
    EFontHinting mHinting;
    S32 mFlags;
    S32 mWeight; // -1 - default, whatever is in the file.

    // Not all fonts are the same size, Ex: dejavu is bigger than inter,
    // so in some cases we want to adjust relative sizes to make characters
    // from different files match.
    F32 mSizeDelta;
};
typedef std::vector<DXFontFileInfo> font_file_info_vec_t;

class DXFontDescriptor
{
public:
    DXFontDescriptor();
    DXFontDescriptor(const std::string& name, const std::string& size, const U8 style);
    DXFontDescriptor(const std::string& name, const std::string& size, const U8 style, const font_file_info_vec_t& font_list);
    DXFontDescriptor(const std::string& name, const std::string& size, const U8 style, const font_file_info_vec_t& font_list, const font_file_info_vec_t& font_collection_list);
    DXFontDescriptor normalize() const;

    bool operator<(const DXFontDescriptor& b) const;

    bool isTemplate() const;

    const std::string& getName() const { return mName; }
    void setName(const std::string& name) { mName = name; }
    const std::string& getSize() const { return mSize; }
    void setSize(const std::string& size) { mSize = size; }

    void addFontFile(const std::string& file_name, EFontHinting hinting, S32 flags, F32 size_delta, S32 weight, const std::string& char_functor = LLStringUtil::null);
    const font_file_info_vec_t & getFontFiles() const { return mFontFiles; }
    void setFontFiles(const font_file_info_vec_t& font_files) { mFontFiles = font_files; }
    void addFontCollectionFile(const std::string& file_name, EFontHinting hinting, S32 flags, F32 size_delta, S32 weight, const std::string& char_functor = LLStringUtil::null);
    const font_file_info_vec_t& getFontCollectionFiles() const { return mFontCollectionFiles; }
    void setFontCollectionFiles(const font_file_info_vec_t& font_collection_files) { mFontCollectionFiles = font_collection_files; }

    const U8 getStyle() const { return mStyle; }
    void setStyle(U8 style) { mStyle = style; }

private:
    std::string mName;
    std::string mSize;
    font_file_info_vec_t mFontFiles;
    font_file_info_vec_t mFontCollectionFiles;
    U8 mStyle;

    typedef std::map<std::string, std::function<bool(llwchar)>> char_functor_map_t;
    static char_functor_map_t mCharFunctors;
};

class DXFontRegistry
{
public:
    friend bool init_from_xml(DXFontRegistry*, LLPointer<class LLXMLNode>);
    // create_textures - set to false for test apps with no window,
    // such as llui_libtest
    DXFontRegistry(bool create_textures);
    ~DXFontRegistry();

    // Load standard font info from XML file(s).
    bool parseFontInfo(const std::string& xml_filename);

    // Clear cached glyphs for all fonts.
    void reset();

    // Destroy all fonts.
    void clear();

    // GL cleanup
    void destroyDX();

    DXFont *getFont(const DXFontDescriptor& desc);
    const DXFontDescriptor *getMatchingFontDesc(const DXFontDescriptor& desc);
    const DXFontDescriptor *getClosestFontTemplate(const DXFontDescriptor& desc);

    bool nameToSize(const std::string& size_name, F32& size);

    void dump();
    void dumpTextures();

    const string_vec_t& getUltimateFallbackList() const;

private:
    DXFontRegistry(const DXFontRegistry& other); // no-copy
    DXFont *createFont(const DXFontDescriptor& desc);
    typedef std::map<DXFontDescriptor,DXFont*> font_reg_map_t;
    typedef std::map<std::string,F32> font_size_map_t;

    // Given a descriptor, look up specific font instantiation.
    font_reg_map_t mFontMap;
    // Given a size name, look up the point size.
    font_size_map_t mFontSizes;

    string_vec_t mUltimateFallbackList;
    bool mCreateTextures;
};

#endif // LL_LLFONTREGISTRY_H
