/**
 * @file kvitemprops.cpp
 * @brief S24 Item Properties: the body of the inventory item details window, one custom-drawn view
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
 */

#include "llviewerprecompiledheaders.h"

#include "kvitemprops.h"

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "kvlang.h"
#include "llassettype.h"
#include "llbutton.h"
#include "llcombobox.h"
#include "llfontdx.h"
#include "llinventory.h"
#include "llinventorymodel.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llsidepaneliteminfo.h"
#include "lltextbox.h"
#include "lltexteditor.h"
#include "lltextvalidate.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewerinventory.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"

#include <algorithm>
#include <cmath>
#include <map>

// +--------------------------------------------------------------------------+
// | S24 Item Properties                                                      |
// |                                                                          |
// | Cards for the item, the permissions and the sale. The panel keeps every  |
// | rule (who may change what, what is sent to the server) behind its own    |
// | classic controls; this view only reads them and presses them.            |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVItemView> r("kv_item_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);
    const LLColor4 kGood(0.24f, 0.86f, 0.59f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);

    enum HitKind { H_THEME = 1, H_TOGGLE, H_TYPE, H_IMAGE };

    // the switches, each tied to one classic check box of the panel
    enum Toggle { T_NEXT_MOD = 0, T_NEXT_COPY, T_NEXT_TRANS, T_ANYONE, T_GROUP, T_SALE, T_COUNT };
    const char* const kToggleName[T_COUNT] = {
        "CheckNextOwnerModify", "CheckNextOwnerCopy", "CheckNextOwnerTransfer", "CheckEveryoneCopy", "CheckShareWithGroup", "CheckPurchase"
    };

    // the sale types, as the classic combo holds them
    const S32 kSaleValue[3] = { 2, 3, 1 };
    const char* const kSaleName[3] = { KVTR_NOOP("COPY"), KVTR_NOOP("CONTENTS"), KVTR_NOOP("ORIGINAL") };

    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }

    // the type chip's word; a type not listed here keeps the asset dictionary's English
    std::string typeWord(LLAssetType::EType type)
    {
        switch (type)
        {
        case LLAssetType::AT_TEXTURE: return kvtr("TEXTURE");
        case LLAssetType::AT_SOUND: return kvtr("SOUND");
        case LLAssetType::AT_CALLINGCARD: return kvtr("CALLING CARD");
        case LLAssetType::AT_LANDMARK: return kvtr("LANDMARK");
        case LLAssetType::AT_CLOTHING: return kvtr("CLOTHING");
        case LLAssetType::AT_OBJECT: return kvtr("OBJECT");
        case LLAssetType::AT_NOTECARD: return kvtr("NOTECARD");
        case LLAssetType::AT_LSL_TEXT: return kvtr("SCRIPT");
        case LLAssetType::AT_BODYPART: return kvtr("BODY PART");
        case LLAssetType::AT_ANIMATION: return kvtr("ANIMATION");
        case LLAssetType::AT_GESTURE: return kvtr("GESTURE");
        case LLAssetType::AT_MESH: return kvtr("MESH");
        case LLAssetType::AT_SETTINGS: return kvtr("SETTINGS");
        case LLAssetType::AT_MATERIAL: return kvtr("MATERIAL");
        default:
        {
            std::string word = LLAssetType::lookupHumanReadable(type);
            LLStringUtil::toUpper(word);
            return word;
        }
        }
    }
}

struct KVItemView::Hit
{
    LLRect rect;
    S32 kind = 0;
    S32 a = 0;
};

// what the panel's controls say right now
struct ItemState
{
    LLSidepanelItemInfo* panel = nullptr;
    const LLInventoryItem* item = nullptr;
    bool nameOn = false;
    bool descSingle = false;
    bool expShown = false;
    bool hasNext = false;
    bool hasAnyone = false;
    bool hasGroup = false;
    bool hasSale = false;
    bool debug = false;
};

struct KVItemView::Impl
{
    explicit Impl(KVItemView& view) : v(view) {}

    KVItemView& v;
    TextList text;
    std::vector<Hit> hits;
    LLColor4 colA, colB;
    S32 lh = 12;
    S32 W = 0;
    S32 H = 0;
    S32 mouseX = -1;
    S32 mouseY = -1;
    bool inside = false;
    bool pressed = false;
    F64 pressAt = -10.0;
    bool priceWired = false;

    // ---- sizes, from the line height ----
    S32 pad() const { return 12; }
    S32 width() const { return 420; }
    S32 headRow() const { return lh + 8; }
    S32 fieldHeight() const { return lh + 10; }
    S32 rowH() const { return lh + 8; }
    S32 thumbSize() const { return 96; }
    S32 foot() const { return lh + 10; }
    S32 itemCardHeight(const ItemState& s) const
    {
        const S32 name_block = lh + 3 + fieldHeight();
        const S32 fields = name_block + 8 + rowH() * 3;
        const S32 top = std::max(thumbSize(), fields);
        const S32 desc = s.descSingle ? fieldHeight() : lh * 3 + 12;
        return 10 + top + 8 + lh + 3 + desc + (s.expShown ? 8 + rowH() : 0) + 10;
    }
    S32 permRows(const ItemState& s) const { return (s.hasNext ? 1 : 0) + (s.hasAnyone ? 1 : 0) + (s.hasGroup ? 1 : 0); }
    S32 permCardHeight(const ItemState& s) const
    {
        return 10 + lh + 8 + lh + 10 + (permRows(s) ? lh + 6 + permRows(s) * (lh + 22) : 0) + 10;
    }
    S32 saleCardHeight() const { return 10 + lh + 8 + 30 + 8 + (lh + 14) + 10; }
    S32 debugCardHeight() const { return 10 + lh + 6 + 5 * (lh + 2) + 10; }
    S32 contentHeight(const ItemState& s) const
    {
        S32 h = pad() + headRow() + 10 + itemCardHeight(s) + 10 + permCardHeight(s);
        if (s.hasSale) { h += 10 + saleCardHeight(); }
        if (s.debug) { h += 10 + debugCardHeight(); }
        return h + 10 + foot();
    }

    bool over(const LLRect& rc) const { return inside && rc.pointInRect(mouseX, mouseY); }
    void addHit(const LLRect& rc, S32 kind, S32 a = 0)
    {
        Hit h;
        h.rect = rc;
        h.kind = kind;
        h.a = a;
        hits.push_back(h);
    }

    LLSidepanelItemInfo* panel() { return v.getParentByType<LLSidepanelItemInfo>(); }
    // [S24] a control of the panel: searched for by name until found, then reached by handle
    std::map<std::string, LLHandle<LLView>, std::less<>> kept;
    LLView* child(LLSidepanelItemInfo* p, const char* name)
    {
        if (!p) { return nullptr; }
        auto it = kept.find(name);
        if (it != kept.end()) { if (LLView* c = it->second.get()) { return c; } }
        LLView* c = p->findChild<LLView>(name);
        if (c) { kept[name] = c->getHandle(); }
        return c;
    }
    LLUICtrl* ctl(LLSidepanelItemInfo* p, const char* name) { return dynamic_cast<LLUICtrl*>(child(p, name)); }
    ItemState read();
    void card(const LLRect& rc, const std::string& title);
    void chip(const LLRect& rc, const std::string& label, bool filled, S32 kind, S32 a = 0);
    void place(LLView* c, const LLRect& rc, bool show);
    void toggle(S32 index);
    void sale(S32 index);
    void wirePrice(LLSidepanelItemInfo* p);
    void press(const Hit& h);
};

KVItemView::KVItemView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVItemView::~KVItemView()
{
    delete mImpl;
}

S32 KVItemView::desiredWidth()
{
    return mImpl->width();
}

S32 KVItemView::desiredHeight()
{
    mImpl->lh = std::max(LLFontDX::getFontSansSerifSmall()->getLineHeight(), 10);
    return mImpl->contentHeight(mImpl->read());
}

// +--------------------------------------------------------------------------+
// | STATE                                                                    |
// +--------------------------------------------------------------------------+

ItemState KVItemView::Impl::read()
{
    ItemState s;
    s.panel = panel();
    if (!s.panel) { return s; }
    // the item, found the way the panel finds it
    if (s.panel->getObjectID().isNull())
    {
        s.item = gInventory.getItem(s.panel->getItemID());
    }
    else if (LLViewerObject* object = gObjectList.findObject(s.panel->getObjectID()))
    {
        s.item = dynamic_cast<const LLInventoryItem*>(object->getInventoryObject(s.panel->getItemID()));
    }
    auto shown = [&](const char* name) { LLUICtrl* c = ctl(s.panel, name); return c && c->getVisible(); };
    LLUICtrl* name = ctl(s.panel, "LabelItemName");
    s.nameOn = name && name->getEnabled();
    LLUICtrl* single = ctl(s.panel, "LabelItemDescSingleLine");
    s.descSingle = single && single->getVisible();
    s.expShown = shown("LabelItemExperience");
    s.hasNext = shown("CheckNextOwnerModify");
    s.hasAnyone = shown("CheckEveryoneCopy");
    s.hasGroup = shown("CheckShareWithGroup");
    s.hasSale = shown("CheckPurchase");
    s.debug = shown("layout_debug_permissions");
    return s;
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVItemView::Impl::card(const LLRect& rc, const std::string& title)
{
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.025f), true);
    dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
    if (!title.empty()) { addText(text, title, bold, rc.mLeft + 10, rc.mTop - 10, colA, LLFontDX::LEFT, LLFontDX::TOP); }
}

void KVItemView::Impl::chip(const LLRect& rc, const std::string& label, bool filled, S32 kind, S32 a)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool hov = kind && over(rc);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rc, filled ? withAlpha(colA, hov ? 0.34f : 0.2f) : (hov ? withAlpha(colA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
    dx_rect_2d(rc, filled || hov ? withAlpha(colA, 0.85f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
    addText(text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, filled || hov ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
    if (kind) { addHit(rc, kind, a); }
}

// a real widget of the panel, put where the layout wants it; the widget's own visibility (which the panel decides) is left alone
void KVItemView::Impl::place(LLView* c, const LLRect& rc, bool show)
{
    if (!c) { return; }
    LLRect r = rc;
    r.translate(v.getRect().mLeft, v.getRect().mBottom);
    if (!(c->getRect() == r)) { c->setShape(r); }
    (void)show;
}

// the price box is a real text box of the view's own: it hands its value to the classic spinner and presses it
void KVItemView::Impl::wirePrice(LLSidepanelItemInfo* p)
{
    LLLineEditor* price = dynamic_cast<LLLineEditor*>(child(p, "kv_price"));
    if (!price || priceWired) { return; }
    priceWired = true;
    price->setPrevalidate(&LLTextValidate::validateNonNegativeS32);
    LLHandle<LLView> handle = p->getHandle();
    price->setCommitCallback([handle](LLUICtrl* box, const LLSD&)
    {
        LLSidepanelItemInfo* panel = dynamic_cast<LLSidepanelItemInfo*>(handle.get());
        LLUICtrl* cost = panel ? panel->findChild<LLUICtrl>("Edit Cost") : nullptr;
        if (!cost || !cost->getEnabled()) { return; }
        cost->setValue(LLSD((S32)std::atoi(box->getValue().asString().c_str())));
        cost->onCommit();
    });
}

void KVItemView::Impl::toggle(S32 index)
{
    LLUICtrl* c = ctl(panel(), kToggleName[std::clamp(index, 0, (S32)T_COUNT - 1)]);
    if (!c || !c->getEnabled()) { return; }
    c->setValue(LLSD(!c->getValue().asBoolean()));
    c->onCommit();
}

void KVItemView::Impl::sale(S32 index)
{
    LLComboBox* combo = dynamic_cast<LLComboBox*>(child(panel(), "ComboBoxSaleType"));
    if (!combo || !combo->getEnabled()) { return; }
    combo->setValue(LLSD(kSaleValue[std::clamp(index, 0, 2)]));
    combo->onCommit();
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVItemView::draw()
{
    Impl& m = *mImpl;
    const S32 theme = std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1);
    themeColors(theme, m.colA, m.colB);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    LLFontDX* mono = LLFontDX::getFontMonospace();
    m.lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    m.W = rect.getWidth();
    m.H = rect.getHeight();
    m.hits.clear();
    setToolTip(LLStringExplicit(std::string()));

    const ItemState s = m.read();
    if (!s.panel) { return; }
    m.wirePrice(s.panel);

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    const S32 pad = m.pad();
    S32 y = m.H - pad;
    const S32 cw = m.W - pad * 2;

    // ---- header: the S24 mark, the type chip, read only, DISP ----
    {
        const S32 h = m.headRow();
        addText(m.text, "S24 " + kvtr("ITEM"), bold, pad, y - h / 2, m.colA, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(theme);
        S32 right = m.W - pad;
        const S32 dw = sm->getWidth(disp) + 16;
        const LLRect dispRect(right - dw, y - 2, right, y - h + 2);
        m.chip(dispRect, disp, false, H_THEME);
        right -= dw + 8;
        if (!s.nameOn)
        {
            const S32 w = sm->getWidth(kvtr("READ ONLY")) + 16;
            const LLRect ro(right - w, y - 2, right, y - h + 2);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(ro, withAlpha(kWarn, 0.14f), true);
            dx_rect_2d(ro, withAlpha(kWarn, 0.55f), false);
            addText(m.text, kvtr("READ ONLY"), sm, (ro.mLeft + ro.mRight) / 2, (ro.mTop + ro.mBottom) / 2, kWarn, LLFontDX::HCENTER, LLFontDX::VCENTER);
            right -= w + 8;
        }
        if (s.item)
        {
            const std::string kind = typeWord(s.item->getType());
            const S32 w = sm->getWidth(kind) + 16;
            m.chip(LLRect(right - w, y - 2, right, y - h + 2), kind, true, 0);
        }
        y -= h + 10;
    }

    // ---- the item card ----
    {
        const S32 ch = m.itemCardHeight(s);
        const LLRect card(pad, y, pad + cw, y - ch);
        m.card(card, std::string());
        const S32 left = card.mLeft + 10;
        S32 top = card.mTop - 10;

        // the picture, then the name and who made and owns it
        const S32 ts = m.thumbSize();
        m.place(m.child(s.panel, "item_thumbnail"), LLRect(left, top, left + ts, top - ts), true);
        const S32 fx = left + ts + 12;
        const S32 fw = card.mRight - 10 - fx;

        addText(m.text, kvtr("NAME"), sm, fx, top, kMute, LLFontDX::LEFT, LLFontDX::TOP);
        const S32 name_top = top - m.lh - 3;
        m.place(m.child(s.panel, "LabelItemName"), LLRect(fx, name_top, fx + fw, name_top - m.fieldHeight()), true);
        // the small icon of the item type sits at the front of the header line of the name box
        if (LLView* icon = m.child(s.panel, "item_type_icon"))
        {
            m.place(icon, LLRect(fx + fw - 16, top - 1, fx + fw, top - 17), true);
        }
        S32 ry = name_top - m.fieldHeight() - 8;
        auto kv = [&](const std::string& key, const std::string& value, const char* widget)
        {
            const S32 mid = ry - m.rowH() / 2;
            addText(m.text, fitText(sm, key, 62), sm, fx, mid, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
            if (widget)
            {
                m.place(m.child(s.panel, widget), LLRect(fx + 62, ry - 1, fx + fw, ry - m.rowH() + 1), true);
            }
            else
            {
                addText(m.text, fitText(sm, value, fw - 62), sm, fx + 62, mid, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
            }
            ry -= m.rowH();
        };
        kv(kvtr("OWNER"), std::string(), "LabelOwnerName");
        kv(kvtr("CREATOR"), std::string(), "LabelCreatorName");
        std::string acquired;
        if (LLUICtrl* a = m.ctl(s.panel, "LabelAcquiredDate")) { acquired = a->getValue().asString(); }
        kv(kvtr("ACQUIRED"), acquired, nullptr);

        // the description, one line for an object and several for everything else
        top -= std::max(ts, m.lh + 3 + m.fieldHeight() + 8 + m.rowH() * 3) + 8;
        addText(m.text, kvtr("DESCRIPTION"), sm, left, top, kMute, LLFontDX::LEFT, LLFontDX::TOP);
        top -= m.lh + 3;
        const S32 dh = s.descSingle ? m.fieldHeight() : m.lh * 3 + 12;
        const LLRect desc(left, top, card.mRight - 10, top - dh);
        m.place(m.child(s.panel, "LabelItemDescSingleLine"), desc, s.descSingle);
        m.place(m.child(s.panel, "LabelItemDescMultiLine"), desc, !s.descSingle);
        top -= dh;
        if (s.expShown)
        {
            top -= 8;
            addText(m.text, fitText(sm, kvtr("EXPERIENCE"), 82), sm, left, top - m.rowH() / 2, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
            m.place(m.child(s.panel, "LabelItemExperience"), LLRect(left + 82, top, card.mRight - 10, top - m.rowH()), true);
        }
        y -= ch + 10;
    }

    // ---- the permissions card ----
    {
        const S32 ch = m.permCardHeight(s);
        const LLRect card(pad, y, pad + cw, y - ch);
        m.card(card, kvtr("PERMISSIONS"));
        S32 cy = card.mTop - 10 - m.lh - 8;

        // what you can do with it, from the owner's check boxes
        {
            const S32 mid = cy - (m.lh + 10) / 2;
            addText(m.text, fitText(sm, kvtr("YOU CAN"), 62), sm, card.mLeft + 10, mid, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
            S32 x = card.mLeft + 10 + 62;
            const char* const names[3] = { KVTR_NOOP("MODIFY"), KVTR_NOOP("COPY"), KVTR_NOOP("TRANSFER") };
            const char* const boxes[3] = { "CheckOwnerModify", "CheckOwnerCopy", "CheckOwnerTransfer" };
            for (int i = 0; i < 3; ++i)
            {
                LLUICtrl* c = m.ctl(s.panel, boxes[i]);
                const bool can = c && c->getValue().asBoolean();
                const S32 w = sm->getWidth(kvtr(names[i])) + 12;
                const LLRect pr(x, mid + m.lh / 2 + 2, x + w, mid - m.lh / 2 - 2);
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_rect_2d(pr, can ? withAlpha(kGood, 0.12f) : LLColor4(1.f, 1.f, 1.f, 0.03f), true);
                dx_rect_2d(pr, can ? withAlpha(kGood, 0.5f) : LLColor4(1.f, 1.f, 1.f, 0.14f), false);
                addText(m.text, kvtr(names[i]), sm, (pr.mLeft + pr.mRight) / 2, mid, can ? kGood : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
                x += w + 4;
            }
            cy -= m.lh + 10;
        }

        if (m.permRows(s))
        {
            // the switch columns: the right edge of each switch
            const S32 colw = 66;
            const S32 c3 = card.mRight - 10 - colw / 2 + 17;
            const S32 c2 = c3 - colw;
            const S32 c1 = c2 - colw;
            const char* const heads[3] = { KVTR_NOOP("MODIFY"), KVTR_NOOP("COPY"), KVTR_NOOP("TRANSFER") };
            const S32 centers[3] = { c1 - 17, c2 - 17, c3 - 17 };
            for (int i = 0; i < 3; ++i)
            {
                addText(m.text, fitText(sm, kvtr(heads[i]), colw - 2), sm, centers[i], cy - m.lh / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
            }
            cy -= m.lh + 6;
            const S32 rowh = m.lh + 22;
            auto swtch = [&](S32 rightEdge, S32 midY, S32 index)
            {
                LLUICtrl* c = m.ctl(s.panel, kToggleName[index]);
                if (!c) { return; }
                const bool on = c->getValue().asBoolean();
                const bool enabled = c->getEnabled();
                const bool mixed = c->getTentative();
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                drawSwitch(rightEdge, midY, on, kGlass, enabled ? m.colA : mix(m.colA, kMute, 0.6f));
                if (mixed) { addText(m.text, "~", sm, rightEdge - 17, midY, kBg, LLFontDX::HCENTER, LLFontDX::VCENTER); }
                if (enabled) { m.addHit(LLRect(rightEdge - 36, midY + 11, rightEdge + 2, midY - 11), H_TOGGLE, index); }
            };
            auto label = [&](const std::string& title, const std::string& sub, S32 rowTop)
            {
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_line_2d(card.mLeft + 10, rowTop, card.mRight - 10, rowTop, LLColor4(1.f, 1.f, 1.f, 0.08f));
                addText(m.text, fitText(bold, title, c1 - 40 - (card.mLeft + 10)), bold, card.mLeft + 10, rowTop - rowh / 2 + 6, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
                addText(m.text, fitText(sm, sub, c1 - 40 - (card.mLeft + 10)), sm, card.mLeft + 10, rowTop - rowh / 2 - 7, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
            };
            if (s.hasNext)
            {
                label(kvtr("NEXT OWNER"), kvtr("who gets it from you"), cy);
                const S32 mid = cy - rowh / 2;
                swtch(c1, mid, T_NEXT_MOD);
                swtch(c2, mid, T_NEXT_COPY);
                swtch(c3, mid, T_NEXT_TRANS);
                cy -= rowh;
            }
            if (s.hasAnyone)
            {
                label(kvtr("ANYONE"), kvtr("can copy it, no need to ask"), cy);
                swtch(c3, cy - rowh / 2, T_ANYONE);
                cy -= rowh;
            }
            if (s.hasGroup)
            {
                label(kvtr("GROUP"), kvtr("share: modify, move and copy"), cy);
                swtch(c3, cy - rowh / 2, T_GROUP);
                cy -= rowh;
            }
        }
        y -= ch + 10;
    }

    // ---- the sale card ----
    LLLineEditor* price = dynamic_cast<LLLineEditor*>(m.child(s.panel, "kv_price"));
    if (s.hasSale)
    {
        const S32 ch = m.saleCardHeight();
        const LLRect card(pad, y, pad + cw, y - ch);
        m.card(card, kvtr("SALE"));
        S32 cy = card.mTop - 10 - m.lh - 8;
        LLUICtrl* purchase = m.ctl(s.panel, "CheckPurchase");
        const bool for_sale = purchase && purchase->getValue().asBoolean();
        LLComboBox* combo = dynamic_cast<LLComboBox*>(m.child(s.panel, "ComboBoxSaleType"));
        LLUICtrl* cost = m.ctl(s.panel, "Edit Cost");
        const bool type_on = combo && combo->getEnabled();
        const bool cost_on = cost && cost->getEnabled();

        // the switch and the type chips
        {
            const S32 mid = cy - 15;
            if (purchase)
            {
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                const bool enabled = purchase->getEnabled();
                drawSwitch(card.mLeft + 10 + 34, mid, for_sale, kGlass, enabled ? m.colA : mix(m.colA, kMute, 0.6f));
                if (enabled) { m.addHit(LLRect(card.mLeft + 8, mid + 11, card.mLeft + 48, mid - 11), H_TOGGLE, T_SALE); }
            }
            addText(m.text, kvtr("FOR SALE"), bold, card.mLeft + 10 + 34 + 10, mid, for_sale ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
            const S32 cur = combo ? combo->getValue().asInteger() : 0;
            S32 x = card.mRight - 10;
            for (int i = 2; i >= 0; --i)
            {
                const S32 w = sm->getWidth(kvtr(kSaleName[i])) + 18;
                const LLRect cr(x - w, mid + 11, x, mid - 11);
                const bool on = cur == kSaleValue[i];
                if (type_on) { m.chip(cr, kvtr(kSaleName[i]), on, H_TYPE, i); }
                else
                {
                    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                    dx_rect_2d(cr, on ? withAlpha(m.colA, 0.10f) : LLColor4(1.f, 1.f, 1.f, 0.02f), true);
                    dx_rect_2d(cr, LLColor4(1.f, 1.f, 1.f, 0.08f), false);
                    addText(m.text, kvtr(kSaleName[i]), sm, (cr.mLeft + cr.mRight) / 2, (cr.mTop + cr.mBottom) / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
                }
                x -= w + 4;
            }
            cy -= 30 + 8;
        }
        // the price
        {
            const S32 ph = m.lh + 14;
            const S32 mid = cy - ph / 2;
            addText(m.text, fitText(bold, kvtr("PRICE  L$"), 82), bold, card.mLeft + 10, mid, cost_on ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
            const S32 bx = card.mLeft + 10 + 82;
            if (price)
            {
                m.place(price, LLRect(bx, cy - 1, bx + 110, cy - ph + 1), true);
                if (!price->hasFocus() && cost) { price->setText(LLStringExplicit(llformat("%d", cost->getValue().asInteger()))); }
                price->setEnabled(cost_on);
                if (!price->getVisible()) { price->setVisible(true); }
            }
            if (for_sale && cost && cost->getValue().asInteger() == 0)
            {
                addText(m.text, kvtr("Price is L$0: this gives it away"), sm, card.mRight - 10, mid, kWarn, LLFontDX::RIGHT, LLFontDX::VCENTER);
            }
        }
        y -= ch + 10;
    }
    else if (price && price->getVisible())
    {
        price->setVisible(false);
    }

    // ---- the debug masks, behind the same setting as before ----
    if (s.debug)
    {
        const S32 ch = m.debugCardHeight();
        const LLRect card(pad, y, pad + cw, y - ch);
        m.card(card, "DEBUG PERMISSIONS");
        S32 cy = card.mTop - 10 - m.lh - 6;
        const char* const names[5] = { "BaseMaskDebug", "OwnerMaskDebug", "GroupMaskDebug", "EveryoneMaskDebug", "NextMaskDebug" };
        for (int i = 0; i < 5; ++i)
        {
            LLUICtrl* c = m.ctl(s.panel, names[i]);
            addText(m.text, c ? c->getValue().asString() : std::string(), mono, card.mLeft + 10, cy - (m.lh + 2) / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
            cy -= m.lh + 2;
        }
        y -= ch + 10;
    }

    // ---- state line ----
    {
        const S32 h = m.foot();
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_line_2d(0, h, m.W, h, LLColor4(1.f, 1.f, 1.f, 0.10f));
        const bool ro = !s.nameOn;
        const std::string line = !s.item ? kvtr("Loading the item") : (ro ? kvtr("You cannot modify this item: what is locked stays locked") : kvtr("Changes save as you make them"));
        fillCircle(pad + 4.f, (F32)(h / 2), 3.5f, ro || !s.item ? kWarn : kGood);
        addText(m.text, fitText(sm, line, m.W - pad * 2 - 14), sm, pad + 14, h / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
    }

    flushText(m.text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVItemView::Impl::press(const Hit& h)
{
    switch (h.kind)
    {
    case H_THEME:
        gSavedSettings.setS32("KVPrefsTheme", (std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1) + 1) % kThemeCount);
        break;
    case H_TOGGLE: toggle(h.a); break;
    case H_TYPE: sale(h.a); break;
    default: break;
    }
}

bool KVItemView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.pressed = true;
    m.pressAt = nowSec();
    m.mouseX = x;
    m.mouseY = y;
    for (auto it = m.hits.rbegin(); it != m.hits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        m.press(h);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVItemView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mImpl->pressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVItemView::handleHover(S32 x, S32 y, MASK mask)
{
    mImpl->mouseX = x;
    mImpl->mouseY = y;
    mImpl->inside = true;
    return true;
}

void KVItemView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
