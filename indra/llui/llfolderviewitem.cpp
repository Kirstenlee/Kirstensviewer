/**
* @file llfolderviewitem.cpp
* @brief Items and folders that can appear in a hierarchical folder view
*
* $LicenseInfo:firstyear=2001&license=viewerlgpl$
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
#include "linden_common.h"
#include "kvpalette.h"

#include "llflashtimer.h"

#include "linden_common.h"
#include <ctime>
#include "llapp.h"
#include "llfolderviewitem.h"
#include "llfolderview.h"
#include "llfolderviewmodel.h"
#include "kvshape.h"
#include "llcallbacklist.h"
#include "llcriticaldamp.h"
#include "llclipboard.h"
#include "llfocusmgr.h"     // gFocusMgr
#include "llnotificationsutil.h"
#include "llpanel.h"
#include "lltrans.h"
#include "llwindow.h"
#include "llcontrol.h"
#include "DXDraw2D.h"

///----------------------------------------------------------------------------
/// Class LLFolderViewItem
///----------------------------------------------------------------------------

namespace
{
    // S24: same "image * vertex-tint" fix as LLFloater::draw()'s drawFloaterBackgroundImage()
    // (llfloater.cpp) - see its header comment for the full rationale. Folder/item type icons
    // are drawn directly here rather than through LLIconCtrl, so they need their own copy of the
    // shader swap. Reuses the Inventory category (RenderUIHueShiftInventory).
    void drawFolderIconImage(DXUIImage* image, S32 x, S32 y)
    {
        static LLCachedControl<F32> hue_shift_degrees(*LLUI::getInstance()->mSettingGroups["config"], "RenderUIHueShiftInventory", 0.f);
        F32 degrees = hue_shift_degrees;

        if (!LLUI::bindUIEffectsShader(degrees))
        {
            image->draw(x, y);
            return;
        }

        image->draw(x, y);

        LLUI::unbindUIEffectsShader();
    }

    // [S24] Colour of each drawn row icon kind (EKVIconKind order)
    // [S24] the row hues are pale for a dark ground: a light theme deepens them
    LLColor4 kvDeepen(LLColor4 c)
    {
        if (kvpalette::light()) { c.mV[VRED] *= 0.55f; c.mV[VGREEN] *= 0.55f; c.mV[VBLUE] *= 0.55f; }
        return c;
    }

    LLColor4 kvIconColor(S32 kind)
    {
        static const U32 rgb[KV_ICON_COUNT] = {
            0x9DB4D6, 0x97A3B6, 0xFFD166, 0xFF9D6A, 0x9DB4D6,      // folder, trash, favourites, lost and found, outfit
            0xFF9D6A, 0x7AD9FF, 0xC79BFF, 0xFFD166, 0xE8EDF7,      // texture, sound, animation, gesture, notecard
            0x5AD1FF, 0x3DDC97, 0xFF6AC8, 0xF4A6C4, 0xFF6B81,      // object, script, clothing, body part, landmark
            0xFFB454, 0xFFD98A, 0xA78BFF, 0x8FE3C8, 0x9DB4D6 };    // calling card, settings, material, mesh, other
        if (kind < 0 || kind >= KV_ICON_COUNT)
        {
            kind = KV_ICON_OTHER;
        }
        const U32 c = rgb[kind];
        return kvDeepen(LLColor4(((c >> 16) & 0xFF) / 255.f, ((c >> 8) & 0xFF) / 255.f, (c & 0xFF) / 255.f, 1.f));
    }

    // [S24] Smooth line through points given from (x, y): a soft halo under a thin core
    void kvWire(S32 x, S32 y, const std::vector<LLVector2>& pts, const LLColor4& c)
    {
        auto strip = [&](F32 half, F32 alpha)
        {
            gDX.begin(DXRender::TRIANGLE_STRIP);
            gDX.color4f(c.mV[VRED], c.mV[VGREEN], c.mV[VBLUE], c.mV[VALPHA] * alpha);
            for (size_t i = 0; i < pts.size(); ++i)
            {
                LLVector2 along = pts[i + 1 < pts.size() ? i + 1 : i] - pts[i == 0 ? 0 : i - 1];
                if (along.normVec() < 1e-4f) { along.set(1.f, 0.f); }    // closed path: the ends meet
                const F32 nx = -along.mV[1] * half, ny = along.mV[0] * half;
                gDX.vertex2f(x + pts[i].mV[0] + nx, y + pts[i].mV[1] + ny);
                gDX.vertex2f(x + pts[i].mV[0] - nx, y + pts[i].mV[1] - ny);
            }
            gDX.end();
        };
        strip(1.6f, 0.22f);
        strip(0.8f, 1.f);
    }

    // [S24] Vector type glyph in a 14 px box with its bottom-left at (x, y)
    void kvDrawGlyph(S32 kind, S32 x, S32 y, const LLColor4& c, bool open, bool link)
    {
        const LLColor4 dark(0.05f, 0.07f, 0.10f, 0.85f);
        const LLColor4 shade(c.mV[VRED] * 0.7f, c.mV[VGREEN] * 0.7f, c.mV[VBLUE] * 0.7f, c.mV[VALPHA]);
        const LLColor4 light(llmin(1.f, c.mV[VRED] * 1.2f + 0.05f), llmin(1.f, c.mV[VGREEN] * 1.2f + 0.05f), llmin(1.f, c.mV[VBLUE] * 1.2f + 0.05f), c.mV[VALPHA]);
        auto rect = [&](S32 l, S32 b, S32 r, S32 t, const LLColor4& col) { dx_rect_2d(x + l, y + t, x + r, y + b, col, true); };
        auto tri = [&](S32 x1, S32 y1, S32 x2, S32 y2, S32 x3, S32 y3, const LLColor4& col) { dx_triangle_2d(x + x1, y + y1, x + x2, y + y2, x + x3, y + y3, col, true); };
        auto circ = [&](F32 cx, F32 cy, F32 r, S32 steps, bool filled, const LLColor4& col) { gDX.color4fv(col.mV); dx_circle_2d(cx, cy, r, steps, filled); };
        auto line = [&](S32 x1, S32 y1, S32 x2, S32 y2, const LLColor4& col) { dx_line_2d(x + x1, y + y1, x + x2, y + y2, col); dx_line_2d(x + x1 + 1, y + y1, x + x2 + 1, y + y2, col); };

        switch (kind)
        {
        case KV_ICON_FOLDER:
        case KV_ICON_OUTFIT:
            // wire folder, as on the All items tab; open shows a leaning front flap
            if (open)
            {
                kvWire(x, y, { { 12.f, 7.f }, { 12.f, 9.5f }, { 7.f, 9.5f }, { 5.5f, 11.5f }, { 1.f, 11.5f }, { 1.f, 1.5f } }, c);
                kvWire(x, y, { { 1.f, 1.5f }, { 3.5f, 7.f }, { 14.5f, 7.f }, { 12.f, 1.5f }, { 1.f, 1.5f } }, c);
            }
            else
            {
                kvWire(x, y, { { 1.f, 1.5f }, { 1.f, 11.5f }, { 5.5f, 11.5f }, { 7.f, 9.5f }, { 13.f, 9.5f }, { 13.f, 1.5f }, { 1.f, 1.5f } }, c);
            }
            break;
        case KV_ICON_TRASH:
            rect(1, 11, 13, 12, c);
            rect(5, 12, 9, 13, c);
            rect(2, 0, 12, 10, c);
            rect(5, 2, 6, 8, dark);
            rect(8, 2, 9, 8, dark);
            break;
        case KV_ICON_FAVORITES:
            tri(7, 14, 0, 3, 14, 3, c);
            tri(7, 0, 0, 11, 14, 11, c);
            break;
        case KV_ICON_LOSTFOUND:
            circ((F32)x + 7.f, (F32)y + 7.f, 6.5f, 16, true, c);
            rect(6, 3, 8, 9, dark);
            rect(6, 10, 8, 11, dark);
            break;
        case KV_ICON_TEXTURE:
            rect(0, 1, 14, 13, c);
            tri(2, 3, 7, 10, 12, 3, dark);
            rect(9, 9, 11, 11, dark);
            break;
        case KV_ICON_SOUND:
            rect(1, 5, 4, 9, c);
            tri(4, 4, 10, 0, 10, 14, c);
            line(12, 4, 12, 10, c);
            break;
        case KV_ICON_ANIMATION:
            dx_rect_2d(x, y + 14, x + 14, y, c, false);
            tri(5, 3, 5, 11, 11, 7, c);
            break;
        case KV_ICON_GESTURE:
            circ((F32)x + 7.f, (F32)y + 7.f, 6.8f, 18, true, c);
            rect(4, 8, 6, 10, dark);
            rect(8, 8, 10, 10, dark);
            rect(4, 3, 10, 4, dark);
            break;
        case KV_ICON_NOTECARD:
            rect(1, 0, 13, 14, c);
            rect(3, 10, 11, 11, dark);
            rect(3, 7, 11, 8, dark);
            rect(3, 4, 8, 5, dark);
            break;
        case KV_ICON_OBJECT:
            rect(0, 0, 10, 10, c);
            rect(10, 0, 14, 10, shade);
            tri(0, 10, 10, 10, 4, 14, light);
            tri(10, 10, 14, 10, 4, 14, c);
            break;
        case KV_ICON_SCRIPT:
            line(5, 3, 1, 7, c);
            line(1, 7, 5, 11, c);
            line(9, 3, 13, 7, c);
            line(13, 7, 9, 11, c);
            line(8, 2, 6, 12, c);
            break;
        case KV_ICON_CLOTHING:
            rect(3, 0, 11, 10, c);
            rect(0, 6, 3, 10, c);
            rect(11, 6, 14, 10, c);
            tri(5, 10, 9, 10, 7, 7, dark);
            break;
        case KV_ICON_BODYPART:
            circ((F32)x + 7.f, (F32)y + 10.f, 3.6f, 14, true, c);
            rect(3, 0, 11, 6, c);
            break;
        case KV_ICON_LANDMARK:
            circ((F32)x + 7.f, (F32)y + 9.f, 5.f, 16, true, c);
            tri(3, 6, 11, 6, 7, 0, c);
            circ((F32)x + 7.f, (F32)y + 9.f, 2.f, 10, true, dark);
            break;
        case KV_ICON_CALLINGCARD:
            rect(0, 2, 14, 12, c);
            rect(2, 5, 6, 9, dark);
            rect(8, 8, 12, 9, dark);
            rect(8, 5, 12, 6, dark);
            break;
        case KV_ICON_SETTINGS:
            circ((F32)x + 7.f, (F32)y + 7.f, 4.f, 14, true, c);
            line(7, 0, 7, 3, c);
            line(7, 11, 7, 14, c);
            line(0, 7, 3, 7, c);
            line(11, 7, 14, 7, c);
            break;
        case KV_ICON_MATERIAL:
            circ((F32)x + 7.f, (F32)y + 7.f, 6.8f, 18, true, c);
            circ((F32)x + 7.f, (F32)y + 7.f, 3.f, 12, false, dark);
            break;
        case KV_ICON_MESH:
            tri(0, 0, 14, 0, 7, 13, c);
            tri(5, 0, 9, 0, 7, 6, dark);
            break;
        default:
            rect(1, 1, 13, 13, c);
            rect(5, 5, 9, 9, dark);
            break;
        }

        if (link)
        {
            tri(14, 0, 8, 0, 14, 6, kvpalette::veil(0.95f));
        }
    }
}

// [S24] the drawn type icons of the Inventory rows, for the windows that list the same types (the Filters window)
void kv_draw_type_glyph(S32 kind, S32 x, S32 y, const LLColor4& colour)
{
    kvDrawGlyph(kind, x, y, colour, false, false);
}

LLColor4 kv_type_colour(S32 kind)
{
    return kvIconColor(kind);
}

static LLDefaultChildRegistry::Register<LLFolderViewItem> r("folder_view_item");

// statics
std::map<U8, DXFont*> LLFolderViewItem::sFonts; // map of styles to fonts

LLUIColor LLFolderViewItem::sFgColor;
LLUIColor LLFolderViewItem::sHighlightBgColor;
LLUIColor LLFolderViewItem::sFlashBgColor;
LLUIColor LLFolderViewItem::sFocusOutlineColor;
LLUIColor LLFolderViewItem::sMouseOverColor;
LLUIColor LLFolderViewItem::sFilterBGColor;
LLUIColor LLFolderViewItem::sFilterTextColor;
LLUIColor LLFolderViewItem::sSuffixColor;
LLUIColor LLFolderViewItem::sSearchStatusColor;
S32 LLFolderViewItem::sTopPad = 0;
DXUIImagePtr LLFolderViewItem::sFolderArrowImg;
DXUIImagePtr LLFolderViewItem::sSelectionImg;
DXUIImagePtr LLFolderViewItem::sFavoriteImg;
DXUIImagePtr LLFolderViewItem::sFavoriteContentImg;
DXFont* LLFolderViewItem::sSuffixFont = nullptr;
LLUIColor LLFolderViewItem::sFavoriteColor;
bool LLFolderViewItem::sColorSetInitialized = false;

// only integers can be initialized in header
const F32 LLFolderViewItem::FOLDER_CLOSE_TIME_CONSTANT = 0.02f;
const F32 LLFolderViewItem::FOLDER_OPEN_TIME_CONSTANT = 0.03f;

const LLColor4U DEFAULT_WHITE(255, 255, 255);

constexpr S32 FAVORITE_IMAGE_SIZE = 14;
constexpr S32 FAVORITE_IMAGE_PAD = 3;


//static
DXFont* LLFolderViewItem::getLabelFontForStyle(U8 style)
{
    DXFont* rtn = sFonts[style];
    if (!rtn) // grab label font with this style, lazily
    {
        DXFontDescriptor labelfontdesc("SansSerif", "Small", style);
        rtn = DXFont::getFont(labelfontdesc);
        if (!rtn)
        {
            rtn = DXFont::getFontDefault();
        }
        sFonts[style] = rtn;
    }
    return rtn;
}


const DXFont* LLFolderViewItem::getLabelFont()
{
    if (!pLabelFont)
    {
        pLabelFont = getLabelFontForStyle(mLabelStyle);
    }
    return pLabelFont;
}
//static
void LLFolderViewItem::initClass()
{
    const Params& default_params = LLUICtrlFactory::getDefaultParams<LLFolderViewItem>();
    sTopPad = default_params.item_top_pad;
    sFolderArrowImg = default_params.folder_arrow_image;
    sSelectionImg = default_params.selection_image;
    sFavoriteImg = default_params.favorite_image;
    sFavoriteContentImg = default_params.favorite_content_image;
    sSuffixFont = getLabelFontForStyle(DXFont::NORMAL);

    sFgColor = LLUIColorTable::instance().getColor("MenuItemEnabledColor", DEFAULT_WHITE);
    sHighlightBgColor = LLUIColorTable::instance().getColor("MenuItemHighlightBgColor", DEFAULT_WHITE);
    sFlashBgColor = LLUIColorTable::instance().getColor("MenuItemFlashBgColor", DEFAULT_WHITE);
    sFocusOutlineColor = LLUIColorTable::instance().getColor("InventoryFocusOutlineColor", DEFAULT_WHITE);
    sMouseOverColor = LLUIColorTable::instance().getColor("InventoryMouseOverColor", DEFAULT_WHITE);
    sFilterBGColor = LLUIColorTable::instance().getColor("FilterBackgroundColor", DEFAULT_WHITE);
    sFilterTextColor = LLUIColorTable::instance().getColor("FilterTextColor", DEFAULT_WHITE);
    sSuffixColor = LLUIColorTable::instance().getColor("InventoryItemLinkColor", DEFAULT_WHITE);
    sSearchStatusColor = LLUIColorTable::instance().getColor("InventorySearchStatusColor", DEFAULT_WHITE);
}

//static
void LLFolderViewItem::cleanupClass()
{
    sFonts.clear();
    sFolderArrowImg = nullptr;
    sSelectionImg = nullptr;
    sFavoriteImg = nullptr;
    sFavoriteContentImg = nullptr;
    sSuffixFont = nullptr;
}


// NOTE: Optimize this, we call it a *lot* when opening a large inventory
LLFolderViewItem::Params::Params()
:   root(),
    listener(),
    favorite_image("favorite_image"),
    favorite_content_image("favorite_content_image"),
    folder_arrow_image("folder_arrow_image"),
    folder_indentation("folder_indentation"),
    selection_image("selection_image"),
    item_height("item_height"),
    item_top_pad("item_top_pad"),
    creation_date(),
    marketplace_item("marketplace_item", false),
    allow_drop("allow_drop", true),
    font_color("font_color"),
    font_highlight_color("font_highlight_color"),
    left_pad("left_pad", 0),
    icon_pad("icon_pad", 0),
    icon_width("icon_width", 0),
    text_pad("text_pad", 0),
    text_pad_right("text_pad_right", 0),
    text_pad_top("text_pad_top", 1),
    single_folder_mode("single_folder_mode", false),
    double_click_override("double_click_override", false),
    arrow_size("arrow_size", 0),
    arrow_pad_top("arrow_pad_top", 1),
    max_folder_item_overlap("max_folder_item_overlap", 0)
{ }

// Default constructor
LLFolderViewItem::LLFolderViewItem(const LLFolderViewItem::Params& p)
:   LLView(p),
    mLabelWidth(0),
    mLabelWidthDirty(false),
    mIsFavorite(false),
    mHasFavorites(false),
    mSuffixNeedsRefresh(false),
    mLabelPaddingRight(DEFAULT_LABEL_PADDING_RIGHT),
    mParentFolder( NULL ),
    mIsSelected( false ),
    mIsCurSelection( false ),
    mSelectPending(false),
    mIsItemCut(false),
    mCutGeneration(0),
    mLabelStyle( DXFont::NORMAL ),
    pLabelFont(nullptr),
    mHasVisibleChildren(false),
    mLocalIndentation(p.folder_indentation),
    mIndentation(0),
    mItemHeight(p.item_height),
    mControlLabelRotation(0.f),
    mDragAndDropTarget(false),
    mLabel(utf8str_to_wstring(p.name)), // will be immediately reset in postBuild()
    mRoot(p.root),
    mViewModelItem(p.listener),
    mIsMouseOverTitle(false),
    mMarketplaceItem(p.marketplace_item),
    mAllowDrop(p.allow_drop),
    mFontColor(p.font_color),
    mFontHighlightColor(p.font_highlight_color),
    mLeftPad(p.left_pad),
    mIconPad(p.icon_pad),
    mIconWidth(p.icon_width),
    mTextPad(p.text_pad),
    mTextPadRight(p.text_pad_right),
    mTextPadTop(p.text_pad_top),
    mArrowSize(p.arrow_size),
    mArrowPadTop(p.arrow_pad_top),
    mSingleFolderMode(p.single_folder_mode),
    mMaxFolderItemOverlap(p.max_folder_item_overlap),
    mDoubleClickOverride(p.double_click_override)
{
    if (!sColorSetInitialized)
    {
        sFgColor = LLUIColorTable::instance().getColor("MenuItemEnabledColor", DEFAULT_WHITE);
        sHighlightBgColor = LLUIColorTable::instance().getColor("MenuItemHighlightBgColor", DEFAULT_WHITE);
        sFlashBgColor = LLUIColorTable::instance().getColor("MenuItemFlashBgColor", DEFAULT_WHITE);
        sFocusOutlineColor = LLUIColorTable::instance().getColor("InventoryFocusOutlineColor", DEFAULT_WHITE);
        sMouseOverColor = LLUIColorTable::instance().getColor("InventoryMouseOverColor", DEFAULT_WHITE);
        sFilterBGColor = LLUIColorTable::instance().getColor("FilterBackgroundColor", DEFAULT_WHITE);
        sFilterTextColor = LLUIColorTable::instance().getColor("FilterTextColor", DEFAULT_WHITE);
        sSuffixColor = LLUIColorTable::instance().getColor("InventoryItemLinkColor", DEFAULT_WHITE);
        sSearchStatusColor = LLUIColorTable::instance().getColor("InventorySearchStatusColor", DEFAULT_WHITE);
        sFavoriteColor = LLUIColorTable::instance().getColor("InventoryFavoriteColor", DEFAULT_WHITE);
        sColorSetInitialized = true;
    }

    if (mViewModelItem)
    {
        mViewModelItem->setFolderViewItem(this);
    }
}

// Destroys the object
LLFolderViewItem::~LLFolderViewItem()
{
    // S24 : the view model item can outlive this view; clear its back-pointer so it
    // doesn't dangle
    if (mViewModelItem)
    {
        mViewModelItem->setFolderViewItem(nullptr);
        mViewModelItem = nullptr;
    }
    gFocusMgr.removeKeyboardFocusWithoutCallback(this);
}

bool LLFolderViewItem::postBuild()
{
    LLFolderViewModelItem* vmi = getViewModelItem();
    llassert(vmi); // not supposed to happen, if happens, find out why and fix
    if (vmi)
    {
        // First getDisplayName() is expensive due to internal
        // lazy getLabelSuffix(), it is however needed as it sets
        // search string, which can later determine visibility.
        // Refreshing a search string also requires a filter reset.
        mLabel = utf8str_to_wstring(vmi->getDisplayName());
        mIsFavorite = vmi->isFavorite() && !vmi->isItemInTrash();

        // Dirty the filter flag of the model from the view (CHUI-849)
        vmi->dirtyFilter();
    }

    // Don't do full refresh on constructor if it is possible to avoid,
    // it significantly slows down bulk view creation.
    mSuffixNeedsRefresh = true;
    mLabelWidthDirty = true;
    return true;
}

LLFolderView* LLFolderViewItem::getRoot()
{
    return mRoot;
}

const LLFolderView* LLFolderViewItem::getRoot() const
{
    return mRoot;
}
// Returns true if this object is a child (or grandchild, etc.) of potential_ancestor.
bool LLFolderViewItem::isDescendantOf( const LLFolderViewFolder* potential_ancestor )
{
    LLFolderViewItem* root = this;
    while( root->mParentFolder )
    {
        if( root->mParentFolder == potential_ancestor )
        {
            return true;
        }
        root = root->mParentFolder;
    }
    return false;
}

LLFolderViewItem* LLFolderViewItem::getNextOpenNode(bool include_children)
{
    if (!mParentFolder)
    {
        return NULL;
    }

    LLFolderViewItem* itemp = mParentFolder->getNextFromChild( this, include_children );
    while(itemp && !itemp->getVisible())
    {
        LLFolderViewItem* next_itemp = itemp->mParentFolder->getNextFromChild( itemp, include_children );
        if (itemp == next_itemp)
        {
            // hit last item
            return itemp->getVisible() ? itemp : this;
        }
        itemp = next_itemp;
    }

    return itemp;
}

LLFolderViewItem* LLFolderViewItem::getPreviousOpenNode(bool include_children)
{
    if (!mParentFolder)
    {
        return NULL;
    }

    LLFolderViewItem* itemp = mParentFolder->getPreviousFromChild( this, include_children );

    // Skip over items that are invisible or are hidden from the UI.
    while(itemp && !itemp->getVisible())
    {
        LLFolderViewItem* next_itemp = itemp->mParentFolder->getPreviousFromChild( itemp, include_children );
        if (itemp == next_itemp)
        {
            // hit first item
            return itemp->getVisible() ? itemp : this;
        }
        itemp = next_itemp;
    }

    return itemp;
}

bool LLFolderViewItem::passedFilter(S32 filter_generation)
{
    return getViewModelItem()->passedFilter(filter_generation);
}

bool LLFolderViewItem::isPotentiallyVisible(S32 filter_generation)
{
    if (filter_generation < 0)
    {
        filter_generation = getFolderViewModel()->getFilter().getFirstSuccessGeneration();
    }
    LLFolderViewModelItem* model = getViewModelItem();
    bool visible = model->passedFilter(filter_generation);
    if (model->getMarkedDirtyGeneration() >= filter_generation)
    {
        // unsure visibility state
        // retaining previous visibility until item is updated or filter generation changes
        visible |= getVisible();
    }
    return visible;
}

void LLFolderViewItem::refresh()
{
    LLFolderViewModelItem* vmi_ptr = getViewModelItem();
    if (!vmi_ptr)
    {
        return;
    }
    LLFolderViewModelItem& vmi = *vmi_ptr;

    mLabel = utf8str_to_wstring(vmi.getDisplayName());
    mLabelFontBuffer.reset();
    mIsFavorite = vmi.isFavorite() && !vmi.isItemInTrash();
    // icons are slightly expensive to get, can be optimized
    // see LLInventoryIcon::getIcon()
    mIcon = vmi.getIcon();
    mIconOpen = vmi.getIconOpen();
    mIconOverlay = vmi.getIconOverlay();

    if (mRoot->useLabelSuffix())
    {
        // Very Expensive!
        // Can do a number of expensive checks, like checking active motions, wearables or friend list
        mLabelStyle = vmi.getLabelStyle();
        pLabelFont = nullptr; // refresh can be called from a coro, don't use getLabelFontForStyle, coro trips font list tread safety
        mLabelSuffix = utf8str_to_wstring(vmi.getLabelSuffix());
        mSuffixFontBuffer.reset();
    }

    // Dirty the filter flag of the model from the view (CHUI-849)
    vmi.dirtyFilter();

    mLabelWidthDirty = true;
    mSuffixNeedsRefresh = false;
}

void LLFolderViewItem::refreshSuffix()
{
    LLFolderViewModelItem const* vmi = getViewModelItem();
    if (!vmi)
    {
        return;
    }

    // icons are slightly expensive to get, can be optimized
    // see LLInventoryIcon::getIcon()
    mIcon = vmi->getIcon();
    mIconOpen = vmi->getIconOpen();
    mIconOverlay = vmi->getIconOverlay();

    mIsFavorite = vmi->isFavorite() && !vmi->isItemInTrash();

    if (mRoot->useLabelSuffix())
    {
        // Very Expensive!
        // Can do a number of expensive checks, like checking active motions, wearables or friend list
        mLabelStyle = vmi->getLabelStyle();
        pLabelFont = nullptr;
        mLabelSuffix = utf8str_to_wstring(vmi->getLabelSuffix());
    }

    mLabelWidthDirty = true;
    mSuffixNeedsRefresh = false;
}

// Utility function for LLFolderView
void LLFolderViewItem::arrangeAndSet(bool set_selection,
                                     bool take_keyboard_focus)
{
    LLFolderView* root = getRoot();
    if (getParentFolder())
    {
    getParentFolder()->requestArrange();
    }
    if(set_selection)
    {
        getRoot()->setSelection(this, true, take_keyboard_focus);
        if(root)
        {
            root->scrollToShowSelection();
        }
    }
}


std::set<LLFolderViewItem*> LLFolderViewItem::getSelectionList() const
{
    std::set<LLFolderViewItem*> selection;
    return selection;
}

// addToFolder() returns true if it succeeds. false otherwise
void LLFolderViewItem::addToFolder(LLFolderViewFolder* folder)
{
    folder->addItem(this);

    // Compute indentation since parent folder changed
    mIndentation = (getParentFolder())
        ? getParentFolder()->getIndentation() + mLocalIndentation
        : 0;
}


// Finds width and height of this object and its children.  Also
// makes sure that this view and its children are the right size.
S32 LLFolderViewItem::arrange( S32* width, S32* height )
{
    // S24: the row height of the S24 inventory style; mItemHeight is what arrange, hit tests and highlights all use
    if (mRoot && mRoot->getKVStyle() && mRoot->getKVRowHeight() > 0)
    {
        mItemHeight = mRoot->getKVRowHeight();
    }
    // Only indent deeper items in hierarchy
    mIndentation = (getParentFolder())
        ? getParentFolder()->getIndentation() + mLocalIndentation
        : 0;
    if (mLabelWidthDirty)
    {
        if (mSuffixNeedsRefresh)
        {
            // Expensive. But despite refreshing label,
            // it is purely visual, so it is fine to do at our laisure
            refreshSuffix();
        }
        mLabelWidth = getLabelXPos() + getLabelFontForStyle(mLabelStyle)->getWidth(mLabel.c_str()) + getLabelFontForStyle(DXFont::NORMAL)->getWidth(mLabelSuffix.c_str()) + mLabelPaddingRight;
        mLabelWidthDirty = false;
        if (mIsFavorite)
        {
            mLabelWidth += FAVORITE_IMAGE_SIZE + FAVORITE_IMAGE_PAD;
        }
    }

    *width = llmax(*width, mLabelWidth);

    // determine if we need to use ellipses to avoid horizontal scroll. EXT-719
    bool use_ellipses = getRoot()->getUseEllipses();
    if (use_ellipses)
    {
        // limit to set rect to avoid horizontal scrollbar
        *width = llmin(*width, getRoot()->getRect().getWidth());
    }
    *height = getItemHeight();
    return *height;
}

S32 LLFolderViewItem::getItemHeight() const
{
    return mItemHeight;
}

S32 LLFolderViewItem::getLabelXPos()
{
    return getIndentation() + mArrowSize + mTextPad + mIconWidth + mIconPad;
}

S32 LLFolderViewItem::getIconPad()
{
    return mIconPad;
}

S32 LLFolderViewItem::getTextPad()
{
    return mTextPad;
}

// *TODO: This can be optimized a lot by simply recording that it is
// selected in the appropriate places, and assuming that set selection
// means 'deselect' for a leaf item. Do this optimization after
// multiple selection is implemented to make sure it all plays nice
// together.
bool LLFolderViewItem::setSelection(LLFolderViewItem* selection, bool openitem, bool take_keyboard_focus)
{
    if (selection == this && !mIsSelected)
    {
        selectItem();
    }
    else if (mIsSelected)   // Deselect everything else.
    {
        deselectItem();
    }
    return mIsSelected;
}

bool LLFolderViewItem::changeSelection(LLFolderViewItem* selection, bool selected)
{
    if (selection == this)
    {
        if (mIsSelected)
        {
            deselectItem();
        }
        else
        {
            selectItem();
        }
        return true;
    }
    return false;
}

void LLFolderViewItem::deselectItem(void)
{
    mIsSelected = false;
}

void LLFolderViewItem::selectItem(void)
{
    if (!mIsSelected)
    {
        mIsSelected = true;
        getViewModelItem()->selectItem();
    }
}

bool LLFolderViewItem::isMovable()
{
    return getViewModelItem()->isItemMovable();
}

bool LLFolderViewItem::isRemovable()
{
    return getViewModelItem()->isItemRemovable();
}

void LLFolderViewItem::destroyView()
{
    LLFolderView* root = getRoot();
    if (root)
    {
        root->removeFromSelectionList(this);
        if (root->getRenameItem() == this)
        {
            root->cancelRenaming();
        }
    }

    if (mParentFolder)
    {
        // removeView deletes me
        mParentFolder->extractItem(this);
    }
    delete this;
}

// Call through to the viewed object and return true if it can be
// removed.
//bool LLFolderViewItem::removeRecursively(bool single_item)
bool LLFolderViewItem::remove()
{
    if(!isRemovable())
    {
        return false;
    }
    return getViewModelItem()->removeItem();
}

// Build an appropriate context menu for the item.
void LLFolderViewItem::buildContextMenu(LLMenuGL& menu, U32 flags)
{
    getViewModelItem()->buildContextMenu(menu, flags);
}

void LLFolderViewItem::openItem( void )
{
    if (!mMarketplaceItem || !getViewModelItem()->isItemWearable())
    {
        getViewModelItem()->openItem();
    }
    else if (mMarketplaceItem)
    {
        // Wearing an object from any listing, active or not, is verbotten
        LLNotificationsUtil::add("AlertMerchantListingCannotWear");
    }
}

void LLFolderViewItem::rename(const std::string& new_name)
{
    if( !new_name.empty() )
    {
        getViewModelItem()->renameItem(new_name);
    }
}

const std::string& LLFolderViewItem::getName( void ) const
{
    static const std::string noName("");
    return getViewModelItem() ? getViewModelItem()->getName() : noName;
}

const std::string LLFolderViewItem::getToolTip() const
{
    // Return the item name as tooltip without storing it
    if (!LLView::sDebugUnicode)
    {
        if (const LLFolderViewModelItem* vmi = getViewModelItem())
        {
            return vmi->getName();
        }
    }
    return LLView::getToolTip();
}

// LLView functionality
bool LLFolderViewItem::handleRightMouseDown( S32 x, S32 y, MASK mask )
{
    if(!mIsSelected)
    {
        getRoot()->setSelection(this, false);
    }
    make_ui_sound("UISndClick");
    return true;
}

bool LLFolderViewItem::handleMouseDown( S32 x, S32 y, MASK mask )
{
    if (LLView::childrenHandleMouseDown(x, y, mask))
    {
        return true;
    }

    // No handler needed for focus lost since this class has no
    // state that depends on it.
    gFocusMgr.setMouseCapture( this );

    if (!mIsSelected)
    {
        if(mask & MASK_CONTROL)
        {
            getRoot()->changeSelection(this, !mIsSelected);
        }
        else if (mask & MASK_SHIFT)
        {
            getParentFolder()->extendSelectionTo(this);
        }
        else
        {
            getRoot()->setSelection(this, false);
        }
        make_ui_sound("UISndClick");
    }
    else
    {
        // If selected, we reserve the decision of deselecting/reselecting to the mouse up moment.
        // This is necessary so we maintain selection consistent when starting a drag.
        mSelectPending = true;
    }

    mDragStartX = x;
    mDragStartY = y;
    return true;
}

bool LLFolderViewItem::handleHover( S32 x, S32 y, MASK mask )
{
    mIsMouseOverTitle = (y > (getRect().getHeight() - mItemHeight));

    if( hasMouseCapture() && isMovable() )
    {
            LLFolderView* root = getRoot();

        if( (x - mDragStartX) * (x - mDragStartX) + (y - mDragStartY) * (y - mDragStartY) > DRAG_N_DROP_DISTANCE_THRESHOLD * DRAG_N_DROP_DISTANCE_THRESHOLD
            && root->getAllowDrag()
            && root->getCurSelectedItem()
            && root->startDrag())
        {
                    // RN: when starting drag and drop, clear out last auto-open
                    root->autoOpenTest(NULL);
                    root->setShowSelectionContext(true);

                    // Release keyboard focus, so that if stuff is dropped into the
                    // world, pressing the delete key won't blow away the inventory
                    // item.
                    gFocusMgr.setKeyboardFocus(NULL);

            getWindow()->setCursor(UI_CURSOR_ARROW);
        }
        else if (x != mDragStartX || y != mDragStartY)
        {
            getWindow()->setCursor(UI_CURSOR_NOLOCKED);
        }

        root->clearHoveredItem();
        return true;
    }
    else
    {
        LLFolderView* pRoot = getRoot();
        pRoot->setHoveredItem(this);
        pRoot->setShowSelectionContext(false);
        getWindow()->setCursor(UI_CURSOR_ARROW);
        // let parent handle this then...
        return false;
    }
}


bool LLFolderViewItem::handleDoubleClick( S32 x, S32 y, MASK mask )
{
    openItem();
    return true;
}

bool LLFolderViewItem::handleMouseUp( S32 x, S32 y, MASK mask )
{
    if (LLView::childrenHandleMouseUp(x, y, mask))
    {
        return true;
    }

    // if mouse hasn't moved since mouse down...
    if ( pointInView(x, y) && mSelectPending )
    {
        //...then select
        if(mask & MASK_CONTROL)
        {
            getRoot()->changeSelection(this, !mIsSelected);
        }
        else if (mask & MASK_SHIFT)
        {
            getParentFolder()->extendSelectionTo(this);
        }
        else
        {
            getRoot()->setSelection(this, false);
        }
    }

    mSelectPending = false;

    if( hasMouseCapture() )
    {
        if (getRoot())
        {
        getRoot()->setShowSelectionContext(false);
        }
        gFocusMgr.setMouseCapture( NULL );
    }
    return true;
}

void LLFolderViewItem::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mIsMouseOverTitle = false;

    // NOTE: LLViewerWindow::updateUI() calls "enter" before "leave"; if the mouse moved to another item, we can't just outright clear it
    LLFolderView* pRoot = getRoot();
    if (this == pRoot->getHoveredItem())
    {
        pRoot->clearHoveredItem();
    }
}

bool LLFolderViewItem::handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop,
                                         EDragAndDropType cargo_type,
                                         void* cargo_data,
                                         EAcceptance* accept,
                                         std::string& tooltip_msg)
{
    bool handled = false;
    bool accepted = getViewModelItem()->dragOrDrop(mask,drop,cargo_type,cargo_data, tooltip_msg);
        handled = accepted;
        if (accepted)
        {
            mDragAndDropTarget = true;
            *accept = ACCEPT_YES_MULTI;
        }
        else
        {
            *accept = ACCEPT_NO;
        }
    if(mParentFolder && !handled)
    {
        // store this item to get it in LLFolderBridge::dragItemIntoFolder on drop event.
        mRoot->setDraggingOverItem(this);
        handled = mParentFolder->handleDragAndDropFromChild(mask,drop,cargo_type,cargo_data,accept,tooltip_msg);
        mRoot->setDraggingOverItem(NULL);
    }
    if (handled)
    {
        LL_DEBUGS("UserInput") << "dragAndDrop handled by LLFolderViewItem" << LL_ENDL;
    }

    return handled;
}

void LLFolderViewItem::drawOpenFolderArrow()
{
    //--------------------------------------------------------------------------------//
    // Draw open folder arrow
    //

    if (hasVisibleChildren() || !isFolderComplete())
    {
        static LLCachedControl<F32> hue_shift_degrees(*LLUI::getInstance()->mSettingGroups["config"], "RenderUIHueShiftInventory", 0.f);
        bool shifted = LLUI::bindUIEffectsShader(hue_shift_degrees);

        // S24 rows centre the arrow in the taller row
        const S32 arrow_y = (mRoot && mRoot->getKVStyle())
            ? getRect().getHeight() - (mItemHeight + mArrowSize) / 2
            : getRect().getHeight() - mArrowSize - mArrowPadTop - sTopPad;
        // [S24] the chevron turns as the folder opens
        kvshape::Shape mark;
        mark.plate = kvshape::PLATE_NONE;
        mark.glyph = kvshape::GLYPH_CHEVRON;
        mark.angle = mControlLabelRotation;
        mark.ink = sFgColor;
        if (!kvshape::draw(LLRect(mIndentation, arrow_y + mArrowSize, mIndentation + mArrowSize, arrow_y), mark))
        {
        dx_draw_scaled_rotated_image(
            mIndentation, arrow_y,
            mArrowSize, mArrowSize, mControlLabelRotation, sFolderArrowImg->getImage(), sFgColor);
        }

        if (shifted)
        {
            LLUI::unbindUIEffectsShader();
        }
    }
}

void LLFolderViewItem::drawFavoriteIcon()
{
    // S24 rows colour the name instead and keep the right edge for the date / count
    if (mRoot && mRoot->getKVStyle())
    {
        return;
    }

    static LLUICachedControl<bool> draw_star("InventoryFavoritesUseStar", true);
    static LLUICachedControl<bool> draw_hollow_star("InventoryFavoritesUseHollowStar", true);

    DXUIImage* favorite_image = nullptr;
    if (draw_star && mIsFavorite)
    {
        favorite_image = sFavoriteImg;
    }
    else if (draw_hollow_star && mHasFavorites && !isOpen())
    {
        favorite_image = sFavoriteContentImg;
    }

    if (favorite_image)
    {
        S32 x_offset = 0;
        LLScrollContainer* scroll = mRoot->getScrollContainer();
        if (scroll)
        {
            S32 width = scroll->getVisibleContentRect().getWidth();
            S32 offset = scroll->getDocPosHorizontal();
            x_offset = width + offset;
        }
        else
        {
            x_offset = getRect().getWidth();
        }
        static LLCachedControl<F32> hue_shift_degrees(*LLUI::getInstance()->mSettingGroups["config"], "RenderUIHueShiftInventory", 0.f);
        bool shifted = LLUI::bindUIEffectsShader(hue_shift_degrees);

        dx_draw_scaled_image(
            x_offset - FAVORITE_IMAGE_SIZE - FAVORITE_IMAGE_PAD,
            getRect().getHeight() - mItemHeight + FAVORITE_IMAGE_PAD,
            FAVORITE_IMAGE_SIZE,
            FAVORITE_IMAGE_SIZE,
            favorite_image->getImage(),
            sFgColor);

        if (shifted)
        {
            LLUI::unbindUIEffectsShader();
        }
    }
}

/*virtual*/ bool LLFolderViewItem::isHighlightAllowed()
{
    return mIsSelected;
}

/*virtual*/ bool LLFolderViewItem::isHighlightActive()
{
    return mIsCurSelection;
}

/*virtual*/ bool LLFolderViewItem::isFadeItem()
{
    static const LLClipboard& clipboard = LLClipboard::instance(); // Make it a 'simpleton'?
    if (mCutGeneration != clipboard.getGeneration())
    {
        mCutGeneration = clipboard.getGeneration();
        mIsItemCut = clipboard.isCutMode()
                     && ((getParentFolder() && getParentFolder()->isFadeItem())
                        || getViewModelItem()->isCutToClipboard());
    }
    return mIsItemCut;
}

void LLFolderViewItem::drawHighlight(bool showContent, bool hasKeyboardFocus,
    const LLUIColor& selectColor, const LLUIColor& flashColor,
    const LLUIColor& focusOutlineColor, const LLUIColor& mouseOverColor)
{
    const S32 focus_top = getRect().getHeight();
    const S32 focus_bottom = getRect().getHeight() - mItemHeight;
    const bool folder_open = (getRect().getHeight() > mItemHeight + 4);
    const S32 FOCUS_LEFT = 1;

    // Determine which background color to use for highlighting
    const LLUIColor& bgColor = isFlashing() ? flashColor : selectColor;

    //--------------------------------------------------------------------------------//
    // Draw highlight for selected items
    // Note: Always render "current" item or flashing item, only render other selected
    // items if mShowSingleSelection is false.
    //
    if (isHighlightAllowed())
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);

        // Highlight for selected but not current items
        if (!isHighlightActive() && !isFlashing())
        {
            LLColor4 bg_color = bgColor;
            // do time-based fade of extra objects
            F32 fade_time = getRoot() ? getRoot()->getSelectionFadeElapsedTime() : 0.f;
            if (getRoot() && getRoot()->getShowSingleSelection())
            {
                // fading out
                bg_color.mV[VALPHA] = clamp_rescale(fade_time, 0.f, 0.4f, bg_color.mV[VALPHA], 0.f);
            }
            else
            {
                // fading in
                bg_color.mV[VALPHA] = clamp_rescale(fade_time, 0.f, 0.4f, 0.f, bg_color.mV[VALPHA]);
            }
            dx_rect_2d(FOCUS_LEFT,
                       focus_top,
                       getRect().getWidth() - 2,
                       focus_bottom,
                       bg_color, hasKeyboardFocus);
        }

        // Highlight for currently selected or flashing item
        if (isHighlightActive())
        {
            // Background
            dx_rect_2d(FOCUS_LEFT,
                focus_top,
                getRect().getWidth() - 2,
                focus_bottom,
                bgColor, hasKeyboardFocus);
            // Outline
            dx_rect_2d(FOCUS_LEFT,
                focus_top,
                getRect().getWidth() - 2,
                focus_bottom,
                focusOutlineColor, false);
        }

        if (folder_open)
        {
            dx_rect_2d(FOCUS_LEFT,
                focus_bottom + 1, // overlap with bottom edge of above rect
                getRect().getWidth() - 2,
                0,
                focusOutlineColor, false);
            if (showContent && !isFlashing())
            {
                dx_rect_2d(FOCUS_LEFT,
                    focus_bottom + 1,
                    getRect().getWidth() - 2,
                    0,
                    bgColor, true);
            }
        }
    }
    else if (mIsMouseOverTitle)
    {
        dx_rect_2d(FOCUS_LEFT,
            focus_top,
            getRect().getWidth() - 2,
            focus_bottom,
            mouseOverColor, false);
    }

    //--------------------------------------------------------------------------------//
    // Draw DragNDrop highlight
    //
    if (mDragAndDropTarget)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(FOCUS_LEFT,
            focus_top,
            getRect().getWidth() - 2,
            focus_bottom,
            bgColor, false);
        if (folder_open)
        {
            dx_rect_2d(FOCUS_LEFT,
                focus_bottom + 1, // overlap with bottom edge of above rect
                getRect().getWidth() - 2,
                0,
                bgColor, false);
        }
        mDragAndDropTarget = false;
    }
}

// [S24] Row highlight of the S24 inventory style: tab-coloured tint with an accent bar on the left, faint white on hover,
// green while it is the drop target
void LLFolderViewItem::drawKVHighlight()
{
    const S32 top = getRect().getHeight() - 1;
    const S32 bottom = getRect().getHeight() - mItemHeight + 1;
    const S32 right = getRect().getWidth() - 2;
    const LLColor4& acc = mRoot->getKVAccent();

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (isHighlightAllowed())
    {
        const F32 alpha = isFlashing() ? 0.34f : (isHighlightActive() ? 0.20f : 0.13f);
        dx_rect_2d(1, top, right, bottom, LLColor4(acc.mV[VRED], acc.mV[VGREEN], acc.mV[VBLUE], alpha), true);
        dx_rect_2d(1, top, 4, bottom, acc, true);
    }
    else if (mIsMouseOverTitle)
    {
        dx_rect_2d(1, top, right, bottom, kvpalette::veil(0.05f), true);
    }

    if (mDragAndDropTarget)
    {
        dx_rect_2d(1, top, right, bottom, LLColor4(0.239f, 0.863f, 0.592f, 0.22f), true);
        dx_rect_2d(1, top, right, bottom, LLColor4(0.239f, 0.863f, 0.592f, 0.9f), false);
        mDragAndDropTarget = false;
    }
}

// [S24] Drawn type icon of the S24 inventory style, with the small link mark; the kind comes from the bridge
void LLFolderViewItem::drawKVIcon(S32 icon_x, S32 rect_height, bool open)
{
    S32 kind = mViewModelItem->getKVIconKind();
    if (kind == KV_ICON_NONE)
    {
        return;
    }
    if (mKVLibrary < 0)
    {
        mKVLibrary = mViewModelItem->isKVLibrary() ? 1 : 0;
    }
    const bool link = (kind & KV_ICON_LINK_FLAG) != 0;
    kind &= ~KV_ICON_LINK_FLAG;
    LLColor4 color = (mKVLibrary == 1) ? kvDeepen(LLColor4(0.717f, 0.608f, 1.f, 1.f)) : kvIconColor(kind);
    if (isFadeItem())
    {
        color.mV[VALPHA] *= 0.5f;
    }
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    kvDrawGlyph(kind, icon_x + 1, rect_height - (mItemHeight + 14) / 2, color, open, link);
}

void LLFolderViewItem::drawLabel(const DXFont * font, const F32 x, const F32 y, const LLColor4& color, F32 &right_x, S32 extra_right)
{
    //--------------------------------------------------------------------------------//
    // Draw the actual label text
    //
    mLabelFontBuffer.render(font, mLabel, 0, x, y, color,
        DXFont::LEFT, DXFont::BOTTOM, DXFont::NORMAL, DXFont::NO_SHADOW,
        S32_MAX, getRect().getWidth() - (S32) x - mLabelPaddingRight - extra_right, &right_x, /*use_ellipses*/true);
}

void LLFolderViewItem::draw()
{
    const bool show_context = (getRoot() ? getRoot()->getShowSelectionContext() : false);
    const bool filled = show_context || (getRoot() ? getRoot()->getParentPanel()->hasFocus() : false); // If we have keyboard focus, draw selection filled

    const DXFont* font = getLabelFont();
    S32 line_height = font->getLineHeight();

    getViewModelItem()->update();

    if (!mSingleFolderMode)
    {
        drawOpenFolderArrow();
    }
    drawFavoriteIcon();

    const bool kv = (mRoot && mRoot->getKVStyle());
    if (kv)
    {
        drawKVHighlight();
    }
    else
    {
        drawHighlight(show_context, filled, sHighlightBgColor, sFlashBgColor, sFocusOutlineColor, sMouseOverColor);
    }

    //--------------------------------------------------------------------------------//
    // Draw open icon
    //
    const S32 icon_x = mIndentation + mArrowSize + mTextPad;
    const S32 rect_height = getRect().getHeight();
    if (kv)
    {
        drawKVIcon(icon_x, rect_height, !mIconOpen.isNull() && (llabs(mControlLabelRotation) > 80));
    }
    else if (!mIconOpen.isNull() && (llabs(mControlLabelRotation) > 80)) // For open folders
    {
        drawFolderIconImage(mIconOpen, icon_x, rect_height - mIconOpen->getHeight() - sTopPad + 1);
    }
    else if (mIcon)
    {
        drawFolderIconImage(mIcon, icon_x, rect_height - mIcon->getHeight() - sTopPad + 1);
    }

    if (!kv && mIconOverlay && getRoot()->showItemLinkOverlays())
    {
        drawFolderIconImage(mIconOverlay, icon_x, rect_height - mIcon->getHeight() - sTopPad + 1);
    }

    //--------------------------------------------------------------------------------//
    // Exit if no label to draw
    //
    if (mLabel.empty())
    {
        return;
    }

    // [S24] the name box sits over the row while it is renamed; the label under it would show as a second copy
    if (kv && mRoot->getRenameItem() == this)
    {
        return;
    }

    S32 filter_string_length = mViewModelItem->hasFilterStringMatch() ? (S32)mViewModelItem->getFilterStringSize() : 0;
    // S24 rows centre the text vertically in the row; the legacy pad is textPadTop + sTopPad
    const F32 top_pad = kv ? (F32)((mItemHeight - line_height) / 2) : (F32)mTextPadTop + (F32)sTopPad;
    const S32 match_pad = (S32)(top_pad - (F32)mTextPadTop);   // legacy: sTopPad
    F32 right_x  = 0;
    F32 y = (F32)rect_height - line_height - top_pad;
    F32 text_left = (F32)getLabelXPos();
    // S24: only built when actually needed below (both filter-highlight blocks that use it are
    // gated on filter_string_length > 0, already known here) - this used to run unconditionally on
    // every visible row, every draw, regardless of whether an inventory filter was even active.
    LLWString combined_string;
    if (filter_string_length > 0)
    {
        combined_string = mLabel + mLabelSuffix;
    }

    S32 filter_offset = static_cast<S32>(mViewModelItem->getFilterStringOffset());
    if (filter_string_length > 0)
    {
        S32 bottom = rect_height - line_height - 3 - match_pad;
        S32 top = rect_height - match_pad;
        if(mLabelSuffix.empty() || (font == sSuffixFont))
        {
            S32 left = ll_round(text_left) + font->getWidth(combined_string.c_str(), 0, filter_offset) - 2;
            S32 right = left + font->getWidth(combined_string.c_str(), filter_offset, filter_string_length) + 2;

            LLRect box_rect(left, top, right, bottom);
            sSelectionImg->draw(box_rect, sFilterBGColor);
        }
        else
        {
            S32 label_filter_length = llmin((S32)mLabel.size() - filter_offset, (S32)filter_string_length);
            if(label_filter_length > 0)
            {
                S32 left = (S32)(ll_round(text_left) + font->getWidthF32(mLabel.c_str(), 0, llmin(filter_offset, (S32)mLabel.size()))) - 2;
                S32 right = left + (S32)font->getWidthF32(mLabel.c_str(), filter_offset, label_filter_length) + 2;
                LLRect box_rect(left, top, right, bottom);
                sSelectionImg->draw(box_rect, sFilterBGColor);
            }
            S32 suffix_filter_length = label_filter_length > 0 ? filter_string_length - label_filter_length : filter_string_length;
            if(suffix_filter_length > 0)
            {
                S32 suffix_offset = llmax(0, filter_offset - (S32)mLabel.size());
                S32 left = (S32)(ll_round(text_left) + font->getWidthF32(mLabel.c_str(), 0, static_cast<S32>(mLabel.size())) + sSuffixFont->getWidthF32(mLabelSuffix.c_str(), 0, suffix_offset)) - 2;
                S32 right = left + (S32)sSuffixFont->getWidthF32(mLabelSuffix.c_str(), suffix_offset, suffix_filter_length) + 2;
                LLRect box_rect(left, top, right, bottom);
                sSelectionImg->draw(box_rect, sFilterBGColor);
            }
        }
    }

    static LLUICachedControl<bool> highlight_color("InventoryFavoritesColorText", true);
    LLColor4 color;
    if (kv)
    {
        // S24: Library names violet, favourites amber, everything else the soft white of the S24 windows
        if (mKVLibrary < 0)
        {
            mKVLibrary = mViewModelItem->isKVLibrary() ? 1 : 0;
        }
        if (mKVLibrary == 1)
        {
            color = kvDeepen(LLColor4(0.804f, 0.737f, 1.f, 1.f));
        }
        else if (mIsFavorite && highlight_color)
        {
            color = kvDeepen(sFavoriteColor);
        }
        else
        {
            color = kvpalette::tone(kvpalette::T_TEXT);
        }
    }
    else if (mIsSelected && filled)
    {
        color = mFontHighlightColor;
    }
    else if (mIsFavorite && highlight_color)
    {
        color = sFavoriteColor;
    }
    else
    {
        color = mFontColor;
    }

    if (isFadeItem())
    {
         // Fade out item color to indicate it's being cut
         color.mV[VALPHA] *= 0.5f;
    }

    // S24 rows: date (items) or child count (folders) right-aligned, LIBRARY mark on the Library root
    S32 right_reserve = 0;
    std::string kv_right;
    if (kv)
    {
        const S32 count = getKVChildCount();
        if (count >= 0)
        {
            if (count > 0)
            {
                kv_right = std::to_string(count);
            }
        }
        else
        {
            const time_t when = mViewModelItem->getKVDate();
            if (when > 0)
            {
                std::tm tmv = {};
                const time_t now = time(nullptr);
                if (localtime_s(&tmv, &when) == 0)
                {
                    char buf[16];
                    std::tm nowtm = {};
                    const bool today = (localtime_s(&nowtm, &now) == 0 && nowtm.tm_yday == tmv.tm_yday && nowtm.tm_year == tmv.tm_year);
                    if (today)
                    {
                        strftime(buf, sizeof(buf), "%H:%M", &tmv);
                    }
                    else
                    {
                        strftime(buf, sizeof(buf), "%m-%d", &tmv);
                    }
                    kv_right = buf;
                }
            }
        }
        const S32 width = getRect().getWidth();
        S32 right_edge = width - 8;
        LLScrollContainer* scroll = mRoot->getScrollContainer();
        if (scroll)
        {
            right_edge = scroll->getVisibleContentRect().getWidth() + scroll->getDocPosHorizontal() - 8;
        }
        const DXFont* small_font = sSuffixFont;
        {
            LLColor4 tag_color;
            const std::string tag = getViewModelItem()->getKVTag(tag_color);
            if (!tag.empty() && right_edge - (S32)text_left > 120)
            {
                const S32 w = (S32)small_font->getWidthF32(tag);
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                small_font->renderUTF8(tag, 0, (F32)(right_edge - w), y, tag_color,
                    DXFont::LEFT, DXFont::BOTTOM, DXFont::NORMAL, DXFont::NO_SHADOW);
                right_edge -= w + 10;
                right_reserve += w + 10;
            }
        }
        if (!kv_right.empty() && right_edge - (S32)text_left > 190)
        {
            const S32 w = (S32)small_font->getWidthF32(kv_right);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            small_font->renderUTF8(kv_right, 0, (F32)(right_edge - w), y, kvpalette::tone(kvpalette::T_DIM),
                DXFont::LEFT, DXFont::BOTTOM, DXFont::NORMAL, DXFont::NO_SHADOW);
            right_edge -= w + 10;
            right_reserve += w + 10;
        }
        if (mKVLibrary == 1 && getParentFolder() == mRoot && right_edge - (S32)text_left > 120)
        {
            const std::string mark = "LIBRARY";
            const S32 w = (S32)small_font->getWidthF32(mark);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(right_edge - w - 6, rect_height - (mItemHeight - 14) / 2, right_edge, rect_height - (mItemHeight + 14) / 2,
                LLColor4(0.717f, 0.608f, 1.f, 0.22f), true);
            small_font->renderUTF8(mark, 0, (F32)(right_edge - w - 3), y, kvDeepen(LLColor4(0.804f, 0.737f, 1.f, 1.f)),
                DXFont::LEFT, DXFont::BOTTOM, DXFont::NORMAL, DXFont::NO_SHADOW);
            right_reserve += w + 12;
        }
    }
    drawLabel(font, text_left, y, color, right_x, right_reserve);

    //--------------------------------------------------------------------------------//
    // Draw label suffix
    //
    if (!mLabelSuffix.empty())
    {
        LLColor4 suffix_color = sSuffixColor.get();
        if (kv)
        {
            // S24: worn green, online / active amber, the permission and link words muted
            std::string lower = wstring_to_utf8str(mLabelSuffix);
            LLStringUtil::toLower(lower);
            if (lower.find("worn") != std::string::npos)
            {
                suffix_color = kvpalette::tone(kvpalette::T_GOOD);
            }
            else if (lower.find("online") != std::string::npos || lower.find("active") != std::string::npos || lower.find("new") != std::string::npos)
            {
                suffix_color = kvpalette::tone(kvpalette::T_WARN);
            }
            else
            {
                suffix_color = kvpalette::tone(kvpalette::T_DIM);
            }
        }
        mSuffixFontBuffer.render(sSuffixFont, mLabelSuffix, 0, right_x, y, isFadeItem() ? color : suffix_color,
            DXFont::LEFT, DXFont::BOTTOM, DXFont::NORMAL, DXFont::NO_SHADOW,
            S32_MAX, S32_MAX, &right_x);
    }

    //--------------------------------------------------------------------------------//
    // Highlight string match
    //
    if (filter_string_length > 0)
    {
        if(mLabelSuffix.empty() || (font == sSuffixFont))
        {
            F32 match_string_left = text_left + font->getWidthF32(combined_string.c_str(), 0, filter_offset + filter_string_length) - font->getWidthF32(combined_string.c_str(), filter_offset, filter_string_length);
            F32 yy = (F32)rect_height - line_height - top_pad;
            font->render(combined_string, filter_offset, match_string_left, yy,
                sFilterTextColor, DXFont::LEFT, DXFont::BOTTOM, DXFont::NORMAL, DXFont::NO_SHADOW,
                filter_string_length, S32_MAX, &right_x);
        }
        else
        {
            S32 label_filter_length = llmin((S32)mLabel.size() - filter_offset, (S32)filter_string_length);
            if(label_filter_length > 0)
            {
                F32 match_string_left = text_left + font->getWidthF32(mLabel.c_str(), 0, filter_offset + label_filter_length) - font->getWidthF32(mLabel.c_str(), filter_offset, label_filter_length);
                F32 yy = (F32)rect_height - line_height - top_pad;
                font->render(mLabel, filter_offset, match_string_left, yy,
                    sFilterTextColor, DXFont::LEFT, DXFont::BOTTOM, DXFont::NORMAL, DXFont::NO_SHADOW,
                    label_filter_length, S32_MAX, &right_x);
            }

            S32 suffix_filter_length = label_filter_length > 0 ? filter_string_length - label_filter_length : filter_string_length;
            if(suffix_filter_length > 0)
            {
                S32 suffix_offset = llmax(0, filter_offset - (S32)mLabel.size());
                F32 match_string_left = text_left + font->getWidthF32(mLabel.c_str(), 0, static_cast<S32>(mLabel.size())) + sSuffixFont->getWidthF32(mLabelSuffix.c_str(), 0, suffix_offset + suffix_filter_length) - sSuffixFont->getWidthF32(mLabelSuffix.c_str(), suffix_offset, suffix_filter_length);
                F32 yy = (F32)rect_height - sSuffixFont->getLineHeight() - top_pad;
                sSuffixFont->render(mLabelSuffix, suffix_offset, match_string_left, yy, sFilterTextColor,
                    DXFont::LEFT, DXFont::BOTTOM, DXFont::NORMAL, DXFont::NO_SHADOW,
                    suffix_filter_length, S32_MAX, &right_x);
            }
        }

    }

    //Gilbert Linden 9-20-2012: Although this should be legal, removing it because it causes the mLabelSuffix rendering to
    //be distorted...oddly. I initially added this in but didn't need it after all. So removing to prevent unnecessary bug.
    //LLView::draw();
}

const LLFolderViewModelInterface* LLFolderViewItem::getFolderViewModel( void ) const
{
    return getRoot()->getFolderViewModel();
}

LLFolderViewModelInterface* LLFolderViewItem::getFolderViewModel( void )
{
    return getRoot()->getFolderViewModel();
}

bool LLFolderViewItem::isInSelection() const
{
    return mIsSelected || (mParentFolder && mParentFolder->isInSelection());
}



///----------------------------------------------------------------------------
/// Class LLFolderViewFolder
///----------------------------------------------------------------------------

LLFolderViewFolder::LLFolderViewFolder( const LLFolderViewItem::Params& p ):
    LLFolderViewItem( p ),
    mIsOpen(false),
    mExpanderHighlighted(false),
    mCurHeight(0.f),
    mTargetHeight(0.f),
    mAutoOpenCountdown(0.f),
    mIsFolderComplete(false), // folder might have children that are not loaded yet.
    mAreChildrenInited(false), // folder might have children that are not built yet.
    mLastArrangeGeneration( -1 ),
    mLastCalculatedWidth(0),
    mFavoritesDirtyFlags(0)
{
}

void LLFolderViewFolder::updateLabelRotation()
{
    if (mAutoOpenCountdown != 0.f)
    {
        mControlLabelRotation = mAutoOpenCountdown * -90.f;
    }
    else if (isOpen())
    {
        mControlLabelRotation = lerp(mControlLabelRotation, -90.f, LLSmoothInterpolation::getInterpolant(0.04f));
    }
    else
    {
        mControlLabelRotation = lerp(mControlLabelRotation, 0.f, LLSmoothInterpolation::getInterpolant(0.025f));
    }
}

// Destroys the object
LLFolderViewFolder::~LLFolderViewFolder( void )
{
    // The LLView base class takes care of object destruction. make sure that we
    // don't have mouse or keyboard focus
    gFocusMgr.releaseFocusIfNeeded( this ); // calls onCommit()

    if (mFavoritesDirtyFlags)
    {
        gIdleCallbacks.deleteFunction(&LLFolderViewFolder::onIdleUpdateFavorites, this);
    }
}

// addToFolder() returns true if it succeeds. false otherwise
void LLFolderViewFolder::addToFolder(LLFolderViewFolder* folder)
{
    folder->addFolder(this);

    // Compute indentation since parent folder changed
    mIndentation = (getParentFolder())
        ? getParentFolder()->getIndentation() + mLocalIndentation
        : 0;

    if(isOpen() && folder->isOpen())
    {
        requestArrange();
    }
}

static LLTrace::BlockTimerStatHandle FTM_ARRANGE("Arrange");

// Make everything right and in the right place ready for drawing (CHUI-849)
// * Sort everything correctly if necessary
// * Turn widgets visible/invisible according to their model filtering state
// * Takes animation state into account for opening/closing of folders (this makes widgets visible/invisible)
// * Reposition visible widgets so that they line up correctly with no gap
// * Compute the width and height of the current folder and its children
// * Makes sure that this view and its children are the right size
S32 LLFolderViewFolder::arrange( S32* width, S32* height )
{
    // Sort before laying out contents
    // Note that we sort from the root (CHUI-849)
    if (mAreChildrenInited)
    {
        getRoot()->getFolderViewModel()->sort(this);
    }

    LL_RECORD_BLOCK_TIME(FTM_ARRANGE);

    // evaluate mHasVisibleChildren
    mHasVisibleChildren = false;
    if (mAreChildrenInited && getViewModelItem()->descendantsPassedFilter())
    {
        // We have to verify that there's at least one child that's not filtered out
        bool found = false;
        // Try the items first
        for (items_t::iterator iit = mItems.begin(); iit != mItems.end(); ++iit)
        {
            LLFolderViewItem* itemp = (*iit);
            found = itemp->isPotentiallyVisible();
            if (found)
                break;
        }
        if (!found)
        {
            // If no item found, try the folders
            for (folders_t::iterator fit = mFolders.begin(); fit != mFolders.end(); ++fit)
            {
                LLFolderViewFolder* folderp = (*fit);
                found = folderp->isPotentiallyVisible();
                if (found)
                    break;
            }
        }

        mHasVisibleChildren = found;
    }
    if (!mIsFolderComplete && mAreChildrenInited)
    {
        mIsFolderComplete = getFolderViewModel()->isFolderComplete(this);
    }



    // calculate height as a single item (without any children), and reshapes rectangle to match
    LLFolderViewItem::arrange( width, height );

    // clamp existing animated height so as to never get smaller than a single item
    mCurHeight = llmax((F32)*height, mCurHeight);

    // initialize running height value as height of single item in case we have no children
    F32 running_height = (F32)*height;
    F32 target_height = (F32)*height;

    // are my children visible?
    if (needsArrange())
    {
        // set last arrange generation first, in case children are animating
        // and need to be arranged again
        mLastArrangeGeneration = getRoot()->getArrangeGeneration();
        if (isOpen())
        {
            // Add sizes of children
            S32 parent_item_height = getRect().getHeight();

            for(folders_t::iterator fit = mFolders.begin(); fit != mFolders.end(); ++fit)
            {
                LLFolderViewFolder* folderp = (*fit);
                folderp->setVisible(folderp->isPotentiallyVisible());

                if (folderp->getVisible())
                {
                    S32 child_width = *width;
                    S32 child_height = 0;
                    S32 child_top = parent_item_height - ll_round(running_height);

                    target_height += folderp->arrange( &child_width, &child_height );

                    running_height += (F32)child_height;
                    *width = llmax(*width, child_width);
                    folderp->setOrigin( 0, child_top - folderp->getRect().getHeight() );
                }
            }
            for(items_t::iterator iit = mItems.begin();
                iit != mItems.end(); ++iit)
            {
                LLFolderViewItem* itemp = (*iit);
                itemp->setVisible(itemp->isPotentiallyVisible());

                if (itemp->getVisible())
                {
                    S32 child_width = *width;
                    S32 child_height = 0;
                    S32 child_top = parent_item_height - ll_round(running_height);

                    target_height += itemp->arrange( &child_width, &child_height );
                    // don't change width, as this item is as wide as its parent folder by construction
                    itemp->reshape( itemp->getRect().getWidth(), child_height);

                    running_height += (F32)child_height;
                    *width = llmax(*width, child_width);
                    itemp->setOrigin( 0, child_top - itemp->getRect().getHeight() );
                }
            }
        }

        mTargetHeight = target_height;
        // cache this width so next time we can just return it
        mLastCalculatedWidth = *width;
    }
    else
    {
        // just use existing width
        *width = mLastCalculatedWidth;
    }

    // animate current height towards target height
    if (llabs(mCurHeight - mTargetHeight) > 1.f)
    {
        mCurHeight = lerp(mCurHeight, mTargetHeight, LLSmoothInterpolation::getInterpolant(isOpen() ? FOLDER_OPEN_TIME_CONSTANT : FOLDER_CLOSE_TIME_CONSTANT));

        requestArrange();

        // hide child elements that fall out of current animated height
        for (folders_t::iterator iter = mFolders.begin();
            iter != mFolders.end();)
        {
            folders_t::iterator fit = iter++;
            // number of pixels that bottom of folder label is from top of parent folder
            if (getRect().getHeight() - (*fit)->getRect().mTop + (*fit)->getItemHeight()
                > ll_round(mCurHeight) + mMaxFolderItemOverlap)
            {
                // hide if beyond current folder height
                (*fit)->setVisible(false);
            }
        }

        for (items_t::iterator iter = mItems.begin();
            iter != mItems.end();)
        {
            items_t::iterator iit = iter++;
            // number of pixels that bottom of item label is from top of parent folder
            if (getRect().getHeight() - (*iit)->getRect().mBottom
                > ll_round(mCurHeight) + mMaxFolderItemOverlap)
            {
                (*iit)->setVisible(false);
            }
        }
    }
    else
    {
        mCurHeight = mTargetHeight;
    }

    // don't change width as this item is already as wide as its parent folder
    reshape(getRect().getWidth(),ll_round(mCurHeight));

    // pass current height value back to parent
    *height = ll_round(mCurHeight);

    return ll_round(mTargetHeight);
}

bool LLFolderViewFolder::needsArrange()
{
    return mLastArrangeGeneration < getRoot()->getArrangeGeneration();
}

bool LLFolderViewFolder::descendantsPassedFilter(S32 filter_generation)
{
    return getViewModelItem()->descendantsPassedFilter(filter_generation);
}

// Passes selection information on to children and record selection
// information if necessary.
bool LLFolderViewFolder::setSelection(LLFolderViewItem* selection, bool openitem,
                                      bool take_keyboard_focus)
{
    bool rv = false;
    if (selection == this)
    {
        if (!isSelected())
        {
            selectItem();
        }
        rv = true;
    }
    else
    {
        if (isSelected())
        {
            deselectItem();
        }
        rv = false;
    }
    bool child_selected = false;

    for (folders_t::iterator iter = mFolders.begin();
        iter != mFolders.end();)
    {
        folders_t::iterator fit = iter++;
        if((*fit)->setSelection(selection, openitem, take_keyboard_focus))
        {
            rv = true;
            child_selected = true;
        }
    }
    for (items_t::iterator iter = mItems.begin();
        iter != mItems.end();)
    {
        items_t::iterator iit = iter++;
        if((*iit)->setSelection(selection, openitem, take_keyboard_focus))
        {
            rv = true;
            child_selected = true;
        }
    }
    if(openitem && child_selected && !mSingleFolderMode)
    {
        setOpenArrangeRecursively(true);
    }
    return rv;
}

// This method is used to change the selection of an item.
// Recursively traverse all children; if 'selection' is 'this' then change
// the select status if necessary.
// Returns true if the selection state of this folder, or of a child, was changed.
bool LLFolderViewFolder::changeSelection(LLFolderViewItem* selection, bool selected)
{
    bool rv = false;
    if(selection == this)
    {
        if (isSelected() != selected)
        {
            rv = true;
            if (selected)
            {
                selectItem();
            }
            else
            {
                deselectItem();
            }
        }
    }

    for (folders_t::iterator iter = mFolders.begin();
        iter != mFolders.end();)
    {
        folders_t::iterator fit = iter++;
        if((*fit)->changeSelection(selection, selected))
        {
            rv = true;
        }
    }
    for (items_t::iterator iter = mItems.begin();
        iter != mItems.end();)
    {
        items_t::iterator iit = iter++;
        if((*iit)->changeSelection(selection, selected))
        {
            rv = true;
        }
    }
    return rv;
}

LLFolderViewFolder* LLFolderViewFolder::getCommonAncestor(LLFolderViewItem* item_a, LLFolderViewItem* item_b, bool& reverse)
{
    if (!item_a->getParentFolder() || !item_b->getParentFolder()) return NULL;

    std::deque<LLFolderViewFolder*> item_a_ancestors;

    LLFolderViewFolder* parent = item_a->getParentFolder();
    while(parent)
    {
        item_a_ancestors.push_back(parent);
        parent = parent->getParentFolder();
    }

    std::deque<LLFolderViewFolder*> item_b_ancestors;

    parent = item_b->getParentFolder();
    while(parent)
    {
        item_b_ancestors.push_back(parent);
        parent = parent->getParentFolder();
    }

    LLFolderViewFolder* common_ancestor = item_a->getRoot();

    while(item_a_ancestors.size() > item_b_ancestors.size())
    {
        item_a = item_a_ancestors.front();
        item_a_ancestors.pop_front();
    }

    while(item_b_ancestors.size() > item_a_ancestors.size())
    {
        item_b = item_b_ancestors.front();
        item_b_ancestors.pop_front();
    }

    while(item_a_ancestors.size())
    {
        common_ancestor = item_a_ancestors.front();

        if (item_a_ancestors.front() == item_b_ancestors.front())
        {
            // which came first, sibling a or sibling b?
            for (folders_t::iterator it = common_ancestor->mFolders.begin(), end_it = common_ancestor->mFolders.end();
                it != end_it;
                ++it)
            {
                LLFolderViewItem* item = *it;

                if (item == item_a)
                {
                    reverse = false;
                    return common_ancestor;
                }
                if (item == item_b)
                {
                    reverse = true;
                    return common_ancestor;
                }
            }

            for (items_t::iterator it = common_ancestor->mItems.begin(), end_it = common_ancestor->mItems.end();
                it != end_it;
                ++it)
            {
                LLFolderViewItem* item = *it;

                if (item == item_a)
                {
                    reverse = false;
                    return common_ancestor;
                }
                if (item == item_b)
                {
                    reverse = true;
                    return common_ancestor;
                }
            }
            break;
        }

        item_a = item_a_ancestors.front();
        item_a_ancestors.pop_front();
        item_b = item_b_ancestors.front();
        item_b_ancestors.pop_front();
    }

    return NULL;
}

void LLFolderViewFolder::gatherChildRangeExclusive(LLFolderViewItem* start, LLFolderViewItem* end, bool reverse, std::vector<LLFolderViewItem*>& items)
{
    bool selecting = start == NULL;
    if (reverse)
    {
        for (items_t::reverse_iterator it = mItems.rbegin(), end_it = mItems.rend();
            it != end_it;
            ++it)
        {
            if (*it == end)
            {
                return;
            }
            if (selecting && (*it)->getVisible())
            {
                items.push_back(*it);
            }

            if (*it == start)
            {
                selecting = true;
            }
        }
        for (folders_t::reverse_iterator it = mFolders.rbegin(), end_it = mFolders.rend();
            it != end_it;
            ++it)
        {
            if (*it == end)
            {
                return;
            }

            if (selecting && (*it)->getVisible())
            {
                items.push_back(*it);
            }

            if (*it == start)
            {
                selecting = true;
            }
        }
    }
    else
    {
        for (folders_t::iterator it = mFolders.begin(), end_it = mFolders.end();
            it != end_it;
            ++it)
        {
            if (*it == end)
            {
                return;
            }

            if (selecting && (*it)->getVisible())
            {
                items.push_back(*it);
            }

            if (*it == start)
            {
                selecting = true;
            }
        }
        for (items_t::iterator it = mItems.begin(), end_it = mItems.end();
            it != end_it;
            ++it)
        {
            if (*it == end)
            {
                return;
            }

            if (selecting && (*it)->getVisible())
            {
                items.push_back(*it);
            }

            if (*it == start)
            {
                selecting = true;
            }
        }
    }
}

void LLFolderViewFolder::extendSelectionTo(LLFolderViewItem* new_selection)
{
    if (!getRoot()->getAllowMultiSelect())
        return;

    LLFolderViewItem* cur_selected_item = getRoot()->getCurSelectedItem();
    if (cur_selected_item == NULL)
    {
        cur_selected_item = new_selection;
    }


    bool reverse = false;
    LLFolderViewFolder* common_ancestor = getCommonAncestor(cur_selected_item, new_selection, reverse);
    if (!common_ancestor)
        return;

    LLFolderViewItem* last_selected_item_from_cur = cur_selected_item;
    LLFolderViewFolder* cur_folder = cur_selected_item->getParentFolder();

    std::vector<LLFolderViewItem*> items_to_select_forward;

    while (cur_folder != common_ancestor)
    {
        cur_folder->gatherChildRangeExclusive(last_selected_item_from_cur, NULL, reverse, items_to_select_forward);

        last_selected_item_from_cur = cur_folder;
        cur_folder = cur_folder->getParentFolder();
    }

    std::vector<LLFolderViewItem*> items_to_select_reverse;

    LLFolderViewItem* last_selected_item_from_new = new_selection;
    cur_folder = new_selection->getParentFolder();
    while (cur_folder != common_ancestor)
    {
        cur_folder->gatherChildRangeExclusive(last_selected_item_from_new, NULL, !reverse, items_to_select_reverse);

        last_selected_item_from_new = cur_folder;
        cur_folder = cur_folder->getParentFolder();
    }

    common_ancestor->gatherChildRangeExclusive(last_selected_item_from_cur, last_selected_item_from_new, reverse, items_to_select_forward);

    for (std::vector<LLFolderViewItem*>::reverse_iterator it = items_to_select_reverse.rbegin(), end_it = items_to_select_reverse.rend();
        it != end_it;
        ++it)
    {
        items_to_select_forward.push_back(*it);
    }

    LLFolderView* root = getRoot();

    bool selection_reverse = new_selection->isSelected(); //indication that some elements are being deselected

    // array always go from 'will be selected' to ' will be unselected', iterate
    // in opposite direction to simplify identification of 'point of origin' in
    // case it is in the list we are working with
    for (std::vector<LLFolderViewItem*>::reverse_iterator it = items_to_select_forward.rbegin(), end_it = items_to_select_forward.rend();
        it != end_it;
        ++it)
    {
        LLFolderViewItem* item = *it;
        bool selected = item->isSelected();
        if (!selection_reverse && selected)
        {
            // it is our 'point of origin' where we shift/expand from
            // don't deselect it
            selection_reverse = true;
        }
        else
        {
            root->changeSelection(item, !selected);
        }
    }

    if (selection_reverse)
    {
        // at some point we reversed selection, first element should be deselected
        root->changeSelection(last_selected_item_from_cur, false);
    }

    // element we expand to should always be selected
    root->changeSelection(new_selection, true);
}


void LLFolderViewFolder::destroyView()
{
    // S24 : each child is popped off these lists before its own destroyView() runs, so while this teardown is
    // going on extractItem() has nothing to search for (it used to scan both lists, and miss, for every child)
    mDestroying = true;

    while (!mItems.empty())
    {
        LLFolderViewItem *itemp = mItems.back();
        mItems.pop_back();
        itemp->destroyView(); // LLFolderViewItem::destroyView() removes entry from mItems
    }

    while (!mFolders.empty())
    {
        LLFolderViewFolder *folderp = mFolders.back();
        mFolders.pop_back();
        folderp->destroyView(); // LLFolderVievFolder::destroyView() removes entry from mFolders
    }

    LLFolderViewItem::destroyView();
}

// extractItem() removes the specified item from the folder, but
// doesn't delete it.
void LLFolderViewFolder::extractItem( LLFolderViewItem* item, bool deparent_model )
{
    if (item->isSelected())
        getRoot()->clearSelection();
    if (getRoot() && getRoot()->getRenameItem() == item)
        getRoot()->cancelRenaming();
    if (!mDestroying)
    {
        items_t::iterator it = std::find(mItems.begin(), mItems.end(), item);
        if(it == mItems.end())
        {
            // S24 : plain pointer comparison, no downcast needed
            folders_t::iterator ft;
            ft = std::find(mFolders.begin(), mFolders.end(), item);
            if (ft != mFolders.end())
            {
                mFolders.erase(ft);
            }
        }
        else
        {
            mItems.erase(it);
        }
    }
    //item has been removed, need to update filter
    if (deparent_model)
    {
        // in some cases model does not belong to parent view, is shared between views
        getViewModelItem()->removeChild(item->getViewModelItem());
    }
    //because an item is going away regardless of filter status, force rearrange
    requestArrange();
    removeChild(item);
}

bool LLFolderViewFolder::isMovable()
{
    if( !(getViewModelItem()->isItemMovable()) )
    {
            return false;
        }

        for (items_t::iterator iter = mItems.begin();
            iter != mItems.end();)
        {
            items_t::iterator iit = iter++;
            if(!(*iit)->isMovable())
            {
                return false;
            }
        }

        for (folders_t::iterator iter = mFolders.begin();
            iter != mFolders.end();)
        {
            folders_t::iterator fit = iter++;
            if(!(*fit)->isMovable())
            {
                return false;
            }
        }
    return true;
}

void LLFolderViewFolder::updateHasFavorites(bool new_childs_value)
{
    if (mFavoritesDirtyFlags == 0)
    {
        gIdleCallbacks.addFunction(&LLFolderViewFolder::onIdleUpdateFavorites, this);
    }
    if (new_childs_value)
    {
        mFavoritesDirtyFlags |= FAVORITE_ADDED;
    }
    else
    {
        mFavoritesDirtyFlags |= FAVORITE_REMOVED;
    }
}

void LLFolderViewFolder::onIdleUpdateFavorites(void* data)
{
    LLFolderViewFolder* self = reinterpret_cast<LLFolderViewFolder*>(data);
    if (gDisconnected || !self)
    {
        return;
    }

    if (self->mFavoritesDirtyFlags == FAVORITE_CLEANUP)
    {
        // parent or child already processed the update, clean the callback
        self->mFavoritesDirtyFlags = 0;
        gIdleCallbacks.deleteFunction(&LLFolderViewFolder::onIdleUpdateFavorites, data);
        return;
    }

    if (self->mFavoritesDirtyFlags == 0)
    {
        llassert(false); // should not happen, everything that sets to 0 should clean callback
        gIdleCallbacks.deleteFunction(&LLFolderViewFolder::onIdleUpdateFavorites, data);
        return;
    }

    if (self->getViewModelItem()->isItemInTrash())
    {
        // do not display favorite-stars in trash
        self->mFavoritesDirtyFlags = 0;
        gIdleCallbacks.deleteFunction(&LLFolderViewFolder::onIdleUpdateFavorites, self);
        return;
    }

    if (self->mFavoritesDirtyFlags == FAVORITE_ADDED)
    {
        if (!self->mHasFavorites)
        {
            // propagate up, exclude root
            LLFolderViewFolder* parent = self;
            while (parent
                && (!parent->hasFavorites() || parent->mFavoritesDirtyFlags)
                && !parent->getViewModelItem()->isAgentInventoryRoot())
            {
                parent->setHasFavorites(true);
                if (parent->mFavoritesDirtyFlags)
                {
                    // Parent will remove onIdleUpdateFavorites later, don't remove now,
                    // We are inside gIdleCallbacks. Removing 'self' callback is safe,
                    // but removing 'parent' can invalidate following iterator
                    parent->mFavoritesDirtyFlags = FAVORITE_CLEANUP;
                }
                parent = parent->getParentFolder();
            }
        }
        else
        {
            // already up to date
            self->mFavoritesDirtyFlags = 0;
            gIdleCallbacks.deleteFunction(&LLFolderViewFolder::onIdleUpdateFavorites, self);
        }
    }
    else if (self->mFavoritesDirtyFlags > FAVORITE_ADDED)
    {
        // full check
        LLFolderViewFolder* parent = self;
        while (parent && !parent->getViewModelItem()->isAgentInventoryRoot())
        {
            bool has_favorites = false;
            for (items_t::iterator iter = parent->mItems.begin();
                iter != parent->mItems.end();)
            {
                items_t::iterator iit = iter++;
                if ((*iit)->isFavorite())
                {
                    has_favorites = true;
                    break;
                }
            }

            for (folders_t::iterator iter = parent->mFolders.begin();
                iter != parent->mFolders.end() && !has_favorites;)
            {
                folders_t::iterator fit = iter++;
                if ((*fit)->isFavorite() || (*fit)->hasFavorites())
                {
                    has_favorites = true;
                    break;
                }
            }

            if (!has_favorites)
            {
                if (parent->hasFavorites())
                {
                    parent->setHasFavorites(false);
                }
                else
                {
                    // Nothing changed
                    break;
                }
            }
            else
            {
                // propagate up, exclude root
                while (parent
                    && (!parent->hasFavorites() || parent->mFavoritesDirtyFlags)
                    && !parent->getViewModelItem()->isAgentInventoryRoot())
                {
                    parent->setHasFavorites(true);
                    if (parent->mFavoritesDirtyFlags)
                    {
                        // Parent will remove onIdleUpdateFavorites later, don't remove now,
                        // We are inside gIdleCallbacks. Removing 'self' callback is safe,
                        // but removing 'parent' can invalidate following iterator
                        parent->mFavoritesDirtyFlags = FAVORITE_CLEANUP;
                    }
                    parent = parent->getParentFolder();
                }
                break;
            }
            if (parent->mFavoritesDirtyFlags)
            {
                // Parent will remove onIdleUpdateFavorites later, don't remove now.
                // We are inside gIdleCallbacks. Removing 'self' callback is safe,
                // but removing 'parent' can invalidate following iterator
                parent->mFavoritesDirtyFlags = FAVORITE_CLEANUP;
            }
            parent = parent->getParentFolder();
        }
    }
}


bool LLFolderViewFolder::isRemovable()
{
    if( !(getViewModelItem()->isItemRemovable()) )
    {
            return false;
        }

        for (items_t::iterator iter = mItems.begin();
            iter != mItems.end();)
        {
            items_t::iterator iit = iter++;
            if(!(*iit)->isRemovable())
            {
                return false;
            }
        }

        for (folders_t::iterator iter = mFolders.begin();
            iter != mFolders.end();)
        {
            folders_t::iterator fit = iter++;
            if(!(*fit)->isRemovable())
            {
                return false;
            }
        }
    return true;
}

void LLFolderViewFolder::destroyRoot()
{
    delete this;
}

// this is an internal method used for adding items to folders.
void LLFolderViewFolder::addItem(LLFolderViewItem* item)
{
    if (item->getParentFolder())
    {
        item->getParentFolder()->extractItem(item);
    }
    item->setParentFolder(this);

    mItems.push_back(item);

    item->setRect(LLRect(0, 0, getRect().getWidth(), 0));
    item->setVisible(false);

    addChild(item);

    // When the model is already hooked into a hierarchy (i.e. has a parent), do not reparent it
    // Note: this happens when models are created before views or shared between views
    if (!item->getViewModelItem()->hasParent())
    {
        getViewModelItem()->addChild(item->getViewModelItem());
    }
}

// this is an internal method used for adding items to folders.
void LLFolderViewFolder::addFolder(LLFolderViewFolder* folder)
{
    if (folder->mParentFolder)
    {
        folder->mParentFolder->extractItem(folder);
    }
    folder->mParentFolder = this;
    mFolders.push_back(folder);
    folder->setOrigin(0, 0);
    folder->reshape(getRect().getWidth(), 0);
    folder->setVisible(false);
    // rearrange all descendants too, as our indentation level might have changed
    //folder->requestArrange();
    //requestSort();

    addChild(folder);

    // When the model is already hooked into a hierarchy (i.e. has a parent), do not reparent it
    // Note: this happens when models are created before views or shared between views
    if (!folder->getViewModelItem()->hasParent())
    {
        getViewModelItem()->addChild(folder->getViewModelItem());
    }
}

void LLFolderViewFolder::requestArrange()
{
    mLastArrangeGeneration = -1;
    // flag all items up to root
    if (mParentFolder)
    {
        mParentFolder->requestArrange();
    }
}

void LLFolderViewFolder::toggleOpen()
{
    setOpen(!isOpen());
}

// Force a folder open or closed
void LLFolderViewFolder::setOpen(bool openitem)
{
    if(mSingleFolderMode)
    {
        // navigateToFolder can destroy this view
        // delay it in case setOpen was called from click or key processing
        LLPointer<LLFolderViewModelItem> view_model_item = mViewModelItem;
        doOnIdleOneTime([view_model_item]()
                        {
            if (view_model_item.notNull())
            {
                view_model_item.get()->navigateToFolder();
            }
                        });
    }
    else
    {
        setOpenArrangeRecursively(openitem);
    }
}

void LLFolderViewFolder::setOpenArrangeRecursively(bool openitem, ERecurseType recurse)
{
    bool was_open = isOpen();
    mIsOpen = openitem;
        if(!was_open && openitem)
        {
            getViewModelItem()->openItem();
            // openItem() will request content, it won't be incomplete
            mIsFolderComplete = true;
        }
        else if(was_open && !openitem)
        {
        getViewModelItem()->closeItem();
    }

    if (recurse == RECURSE_DOWN || recurse == RECURSE_UP_DOWN)
    {
        for (folders_t::iterator iter = mFolders.begin();
            iter != mFolders.end();)
        {
            folders_t::iterator fit = iter++;
            (*fit)->setOpenArrangeRecursively(openitem, RECURSE_DOWN);      /* Flawfinder: ignore */
        }
    }
    if (mParentFolder
        &&  (recurse == RECURSE_UP
            || recurse == RECURSE_UP_DOWN))
    {
        mParentFolder->setOpenArrangeRecursively(openitem, RECURSE_UP);
    }

    if (was_open != isOpen())
    {
        requestArrange();
    }
}

bool LLFolderViewFolder::handleDragAndDropFromChild(MASK mask,
                                                    bool drop,
                                                    EDragAndDropType c_type,
                                                    void* cargo_data,
                                                    EAcceptance* accept,
                                                    std::string& tooltip_msg)
{
    bool accepted = mViewModelItem->dragOrDrop(mask,drop,c_type,cargo_data, tooltip_msg);
    if (accepted)
    {
        mDragAndDropTarget = true;
        *accept = ACCEPT_YES_MULTI;
    }
    else
    {
        *accept = ACCEPT_NO;
    }

    // drag and drop to child item, so clear pending auto-opens
    getRoot()->autoOpenTest(NULL);

    return true;
}

void LLFolderViewFolder::openItem( void )
{
    toggleOpen();
}

void LLFolderViewFolder::applyFunctorToChildren(LLFolderViewFunctor& functor)
{
    for (folders_t::iterator iter = mFolders.begin();
        iter != mFolders.end();)
    {
        folders_t::iterator fit = iter++;
        functor.doItem((*fit));
    }
    for (items_t::iterator iter = mItems.begin();
        iter != mItems.end();)
    {
        items_t::iterator iit = iter++;
        functor.doItem((*iit));
    }
}

void LLFolderViewFolder::applyFunctorRecursively(LLFolderViewFunctor& functor)
{
    functor.doFolder(this);

    for (folders_t::iterator iter = mFolders.begin();
        iter != mFolders.end();)
    {
        folders_t::iterator fit = iter++;
        (*fit)->applyFunctorRecursively(functor);
    }
    for (items_t::iterator iter = mItems.begin();
        iter != mItems.end();)
    {
        items_t::iterator iit = iter++;
        functor.doItem((*iit));
    }
}

// LLView functionality
bool LLFolderViewFolder::handleDragAndDrop(S32 x, S32 y, MASK mask,
                                           bool drop,
                                           EDragAndDropType cargo_type,
                                           void* cargo_data,
                                           EAcceptance* accept,
                                           std::string& tooltip_msg)
{
    bool handled = false;

    if (isOpen())
    {
        handled = (childrenHandleDragAndDrop(x, y, mask, drop, cargo_type, cargo_data, accept, tooltip_msg) != NULL);
    }

    if (!handled)
    {
        handleDragAndDropToThisFolder(mask, drop, cargo_type, cargo_data, accept, tooltip_msg);

        LL_DEBUGS("UserInput") << "dragAndDrop handled by LLFolderViewFolder" << LL_ENDL;
    }

    return true;
}

bool LLFolderViewFolder::handleDragAndDropToThisFolder(MASK mask,
                                                       bool drop,
                                                       EDragAndDropType cargo_type,
                                                       void* cargo_data,
                                                       EAcceptance* accept,
                                                       std::string& tooltip_msg)
{
    if (!mAllowDrop)
    {
        *accept = ACCEPT_NO;
        tooltip_msg = LLTrans::getString("TooltipOutboxCannotDropOnRoot");
        return true;
    }

    bool accepted = getViewModelItem()->dragOrDrop(mask,drop,cargo_type,cargo_data, tooltip_msg);

    if (accepted)
    {
        mDragAndDropTarget = true;
        *accept = ACCEPT_YES_MULTI;
    }
    else
    {
        *accept = ACCEPT_NO;
    }

    if (!drop && accepted)
    {
        getRoot()->autoOpenTest(this);
    }

    return true;
}


bool LLFolderViewFolder::handleRightMouseDown( S32 x, S32 y, MASK mask )
{
    bool handled = false;

    if( isOpen() )
    {
        handled = childrenHandleRightMouseDown( x, y, mask ) != NULL;
    }
    if (!handled)
    {
        handled = LLFolderViewItem::handleRightMouseDown( x, y, mask );
    }
    return handled;
}


bool LLFolderViewFolder::handleHover(S32 x, S32 y, MASK mask)
{
    mIsMouseOverTitle = (y > (getRect().getHeight() - mItemHeight));

    bool handled = LLView::handleHover(x, y, mask);

    if (!handled)
    {
        // this doesn't do child processing
        handled = LLFolderViewItem::handleHover(x, y, mask);
    }

    return handled;
}

bool LLFolderViewFolder::handleMouseDown( S32 x, S32 y, MASK mask )
{
    bool handled = false;
    if( isOpen() )
    {
        handled = childrenHandleMouseDown(x,y,mask) != NULL;
    }
    if( !handled )
    {
        if((mIndentation < x && x < mIndentation + (isCollapsed() ? 0 : mArrowSize) + mTextPad)
           && !mSingleFolderMode)
        {
            toggleOpen();
            handled = true;
        }
        else
        {
            // do normal selection logic
            handled = LLFolderViewItem::handleMouseDown(x, y, mask);
        }
    }

    return handled;
}

bool LLFolderViewFolder::handleDoubleClick( S32 x, S32 y, MASK mask )
{
    bool handled = false;
    if(mSingleFolderMode)
    {
        static LLUICachedControl<bool> double_click_new_window("SingleModeDoubleClickOpenWindow", false);
        if (double_click_new_window)
        {
            getViewModelItem()->navigateToFolder(true);
        }
        else
        {
            // navigating is going to destroy views and change children
            // delay it untill handleDoubleClick processing is complete
            LLPointer<LLFolderViewModelItem> view_model_item = getViewModelItem();
            doOnIdleOneTime([view_model_item]() mutable
                            {;
                                view_model_item->navigateToFolder(false);
                            });
        }
        return true;
    }

    if( isOpen() )
    {
        handled = childrenHandleDoubleClick( x, y, mask ) != NULL;
    }
    if( !handled )
    {
        if(mDoubleClickOverride)
        {
            static LLUICachedControl<U32> double_click_action("MultiModeDoubleClickFolder", false);
            if (double_click_action == 1)
            {
                getViewModelItem()->navigateToFolder(true);
                return true;
            }
            if (double_click_action == 2)
            {
                getViewModelItem()->navigateToFolder(false, true);
                return true;
            }
        }
        if(mIndentation < x && x < mIndentation + (isCollapsed() ? 0 : mArrowSize) + mTextPad)
        {
            // don't select when user double-clicks plus sign
            // so as not to contradict single-click behavior
            toggleOpen();
        }
        else
        {
            getRoot()->setSelection(this, false);
            toggleOpen();
        }
        handled = true;
    }
    return handled;
}

void LLFolderViewFolder::draw()
{
    updateLabelRotation();

    LLFolderViewItem::draw();

    // draw children if root folder, or any other folder that is open or animating to closed state
    if( getRoot() == this || (isOpen() || mCurHeight != mTargetHeight ))
    {
        LLView::draw();
    }

    mExpanderHighlighted = false;
}

// this does prefix traversal, as folders are listed above their contents
LLFolderViewItem* LLFolderViewFolder::getNextFromChild( LLFolderViewItem* item, bool include_children )
{
    bool found_item = false;

    LLFolderViewItem* result = NULL;
    // when not starting from a given item, start at beginning
    if(item == NULL)
    {
        found_item = true;
    }

    // find current item among children
    folders_t::iterator fit = mFolders.begin();
    folders_t::iterator fend = mFolders.end();

    items_t::iterator iit = mItems.begin();
    items_t::iterator iend = mItems.end();

    // if not trivially starting at the beginning, we have to find the current item
    if (!found_item)
    {
        // first, look among folders, since they are always above items
        for(; fit != fend; ++fit)
        {
            if(item == (*fit))
            {
                found_item = true;
                // if we are on downwards traversal
                if (include_children && (*fit)->isOpen())
                {
                    // look for first descendant
                    return (*fit)->getNextFromChild(NULL, true);
                }
                // otherwise advance to next folder
                ++fit;
                include_children = true;
                break;
            }
        }

        // didn't find in folders?  Check items...
        if (!found_item)
        {
            for(; iit != iend; ++iit)
            {
                if(item == (*iit))
                {
                    found_item = true;
                    // point to next item
                    ++iit;
                    break;
                }
            }
        }
    }

    if (!found_item)
    {
        // you should never call this method with an item that isn't a child
        // so we should always find something
        llassert(false);
        return NULL;
    }

    // at this point, either iit or fit point to a candidate "next" item
    // if both are out of range, we need to punt up to our parent

    // now, starting from found folder, continue through folders
    // searching for next visible folder
    while(fit != fend && !(*fit)->getVisible())
    {
        // turn on downwards traversal for next folder
        ++fit;
    }

    if (fit != fend)
    {
        result = (*fit);
    }
    else
    {
        // otherwise, scan for next visible item
        while(iit != iend && !(*iit)->getVisible())
        {
            ++iit;
        }

        // check to see if we have a valid item
        if (iit != iend)
        {
            result = (*iit);
        }
    }

    if( !result && mParentFolder )
    {
        // If there are no siblings or children to go to, recurse up one level in the tree
        // and skip children for this folder, as we've already discounted them
        result = mParentFolder->getNextFromChild(this, false);
    }

    return result;
}

// this does postfix traversal, as folders are listed above their contents
LLFolderViewItem* LLFolderViewFolder::getPreviousFromChild( LLFolderViewItem* item, bool include_children )
{
    bool found_item = false;

    LLFolderViewItem* result = NULL;
    // when not starting from a given item, start at end
    if(item == NULL)
    {
        found_item = true;
    }

    // find current item among children
    folders_t::reverse_iterator fit = mFolders.rbegin();
    folders_t::reverse_iterator fend = mFolders.rend();

    items_t::reverse_iterator iit = mItems.rbegin();
    items_t::reverse_iterator iend = mItems.rend();

    // if not trivially starting at the end, we have to find the current item
    if (!found_item)
    {
        // first, look among items, since they are always below the folders
        for(; iit != iend; ++iit)
        {
            if(item == (*iit))
            {
                found_item = true;
                // point to next item
                ++iit;
                break;
            }
        }

        // didn't find in items?  Check folders...
        if (!found_item)
        {
            for(; fit != fend; ++fit)
            {
                if(item == (*fit))
                {
                    found_item = true;
                    // point to next folder
                    ++fit;
                    break;
                }
            }
        }
    }

    if (!found_item)
    {
        // you should never call this method with an item that isn't a child
        // so we should always find something
        llassert(false);
        return NULL;
    }

    // at this point, either iit or fit point to a candidate "next" item
    // if both are out of range, we need to punt up to our parent

    // now, starting from found item, continue through items
    // searching for next visible item
    while(iit != iend && !(*iit)->getVisible())
    {
        ++iit;
    }

    if (iit != iend)
    {
        // we found an appropriate item
        result = (*iit);
    }
    else
    {
        // otherwise, scan for next visible folder
        while(fit != fend && !(*fit)->getVisible())
        {
            ++fit;
        }

        // check to see if we have a valid folder
        if (fit != fend)
        {
            // try selecting child element of this folder
            if ((*fit)->isOpen() && include_children)
            {
                result = (*fit)->getPreviousFromChild(NULL);
            }
            else
            {
                result = (*fit);
            }
        }
    }

    if( !result )
    {
        // If there are no siblings or children to go to, recurse up one level in the tree
        // which gets back to this folder, which will only be visited if it is a valid, visible item
        result = this;
    }

    return result;
}

