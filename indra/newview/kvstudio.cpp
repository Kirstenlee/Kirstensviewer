/**
 * @file kvstudio.cpp
 * @brief S24 Theme Studio - the window, and the drawing kit its tabs use
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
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

#include "kvstudio.h"

#include "kvlang.h"
#include "kvthemefile.h"
#include "llfocusmgr.h"
#include "lllineeditor.h"
#include "llui.h"
#include "lluictrlfactory.h"
#include "v3color.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// kvstudio: the Canvas drawing kit, the view that hosts the tabs, and the
// floater with Keep / Revert. The tabs themselves are in kvstudio_*.cpp.
using namespace kvui;

namespace
{
    // [S24] how far a slider takes a press past each end of its track: the knob overhangs by 7
    const S32 SLIDER_REACH = 8;
}

// +-------------------------------------------------------------------------+
// | CANVAS                                                                  |
// +-------------------------------------------------------------------------+
kvstudio::Canvas::Canvas(State& s, kvui::TextList& text) : state(s), mText(text)
{
    themeColors(0, accent, second);     // the Studio always shows the theme itself
}

DXFont* kvstudio::Canvas::font(bool bold) const { return bold ? DXFont::getFontSansSerifSmallBold() : DXFont::getFontSansSerifSmall(); }

S32 kvstudio::Canvas::lineHeight() const { return (S32)font()->getLineHeight(); }

void kvstudio::Canvas::text(S32 x, S32 y, const std::string& s, const LLColor4& c, bool bold, S32 max_w, DXFont::HAlign h)
{
    DXFont* f = font(bold);
    addText(mText, max_w > 0 ? fitText(f, s, max_w) : s, f, x, y, c, h, DXFont::TOP);
}

S32 kvstudio::Canvas::wrapped(S32 x, S32 y, S32 w, const std::string& s, const LLColor4& c)
{
    const std::vector<std::string> lines = wrapUtf8(font(), s, w);
    S32 at = y;
    for (const std::string& line : lines) { text(x, at, line, c); at -= lineHeight() + 2; }
    return y - at;
}

void kvstudio::Canvas::heading(S32 x, S32 y, const std::string& s) { text(x, y, s, accent, true); }

void kvstudio::Canvas::fill(const LLRect& r, const LLColor4& c) { dx_rect_2d(r, c, true); }

void kvstudio::Canvas::card(const LLRect& r)
{
    fillChamfer(r, 8, kvpalette::veil(0.05f), kvpalette::veil(0.025f));
    outlineChamfer(r, 8, kvpalette::veil(0.12f));
}

void kvstudio::Canvas::outline(const LLRect& r, const LLColor4& c) { outlineChamfer(r, 5, c); }

bool kvstudio::Canvas::hovered(const LLRect& r) const { return r.pointInRect(state.mouseX, state.mouseY); }

void kvstudio::Canvas::clickable(const LLRect& r, Click click) { state.hits.push_back({ r, std::move(click), Drag() }); }

void kvstudio::Canvas::button(const LLRect& r, const std::string& label, bool on, Click click, bool primary, bool enabled)
{
    const bool hover = enabled && hovered(r);
    if (!plate(r, accent, enabled, hover, false, on, primary, false))
    {
        const LLColor4 fill_c = on || primary ? withAlpha(accent, hover ? 0.55f : 0.40f) : kvpalette::veil(hover ? 0.18f : 0.09f);
        fillChamfer(r, 5, fill_c, fill_c);
        outlineChamfer(r, 5, on ? accent : kvpalette::veil(0.2f));
    }
    const LLColor4& ink = kvpalette::tone(enabled ? kvpalette::T_TEXT : kvpalette::T_MUTE);
    addText(mText, fitText(font(), label, r.getWidth() - 8), font(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, ink, DXFont::HCENTER, DXFont::VCENTER);
    if (enabled) { clickable(r, std::move(click)); }
}

void kvstudio::Canvas::check(S32 x, S32 y, const std::string& label, bool on, Click click)
{
    drawSwitch(x + 36, y - 11, on, kvpalette::tone(kvpalette::T_INK), accent);
    text(x + 46, y - 4, label, kvpalette::tone(kvpalette::T_TEXT));
    clickable(LLRect(x, y, x + 46 + font()->getWidth(label), y - 22), std::move(click));
}

void kvstudio::Canvas::swatch(const LLRect& r, const LLColor4& c, bool selected, Click click)
{
    fillChamfer(r, 4, c, c);
    outlineChamfer(r, 4, selected ? accent : kvpalette::veil(0.3f));
    if (click) { clickable(r, std::move(click)); }
}

void kvstudio::Canvas::slider(const LLRect& r, F32 frac, Drag drag)
{
    const S32 mid = (r.mTop + r.mBottom) / 2;
    const S32 at = r.mLeft + ll_round(llclamp(frac, 0.f, 1.f) * (F32)r.getWidth());
    fill(LLRect(r.mLeft, mid + 2, r.mRight, mid - 2), kvpalette::veil(0.14f));
    fill(LLRect(r.mLeft, mid + 2, at, mid - 2), withAlpha(accent, 0.8f));
    const LLRect press(r.mLeft - SLIDER_REACH, r.mTop, r.mRight + SLIDER_REACH, r.mBottom);
    sliderKnob(LLRect(at - 7, mid + 7, at + 7, mid - 7), accent, true, hovered(press));
    state.hits.push_back({ press, Click(), std::move(drag) });
}

void kvstudio::Canvas::labelledSlider(S32 x, S32 y, S32 w, const std::string& label, F32 value, F32 min, F32 max, int decimals, std::function<void(F32)> set)
{
    text(x, y - 5, label, kvpalette::tone(kvpalette::T_TEXT), false, 116);
    const F32 span = llmax(max - min, 0.0001f);
    slider(LLRect(x + 122, y - 2, x + w - 56, y - 22), (value - min) / span, [set, min, span](F32 f) { set(min + f * span); });
    text(x + w, y - 5, llformat("%.*f", decimals, value), kvpalette::tone(kvpalette::T_DIM), false, 0, DXFont::RIGHT);
}

S32 kvstudio::Canvas::colourEditor(S32 x, S32 y, S32 w, const LLColor4& colour, bool alpha, std::function<void(const LLColor4&)> set)
{
    F32 h, s, l;
    LLColor3(colour.mV[0], colour.mV[1], colour.mV[2]).calcHSL(&h, &s, &l);
    const F32 a = colour.mV[3];
    swatch(LLRect(x, y, x + 46, y - 22), colour, false, Click());
    text(x + 56, y - 4, llformat("#%02X%02X%02X", ll_round(colour.mV[0] * 255.f), ll_round(colour.mV[1] * 255.f), ll_round(colour.mV[2] * 255.f)),
         kvpalette::tone(kvpalette::T_DIM));
    auto make = [set](F32 hue, F32 sat, F32 light, F32 op)
    {
        LLColor3 rgb;
        rgb.setHSL(llmin(hue, 0.999f), sat, light);
        set(LLColor4(rgb.mV[0], rgb.mV[1], rgb.mV[2], op));
    };
    S32 at = y - 28;
    labelledSlider(x, at, w, kvtr("Hue"), h * 360.f, 0.f, 360.f, 0, [=](F32 v) { make(v / 360.f, s, l, a); });
    at -= 24;
    labelledSlider(x, at, w, kvtr("Saturation"), s * 100.f, 0.f, 100.f, 0, [=](F32 v) { make(h, v / 100.f, l, a); });
    at -= 24;
    labelledSlider(x, at, w, kvtr("Lightness"), l * 100.f, 0.f, 100.f, 0, [=](F32 v) { make(h, s, v / 100.f, a); });
    at -= 24;
    if (alpha)
    {
        labelledSlider(x, at, w, kvtr("Opacity"), a * 100.f, 0.f, 100.f, 0, [=](F32 v) { make(h, s, l, v / 100.f); });
        at -= 24;
    }
    return y - at;
}

S32 kvstudio::Canvas::choices(S32 x, S32 y, S32 w, S32 label_w, const std::string& label, const std::string& setting, const std::vector<Choice>& list,
                                std::function<void()> picked, bool enabled)
{
    LLControlVariable* control = gSavedSettings.getControl(setting);
    if (!control) { return 0; }
    text(x, y - 5, label, kvpalette::tone(enabled ? kvpalette::T_TEXT : kvpalette::T_MUTE), false, label_w - 8);
    const std::string now = control->getValue().asString();
    S32 cx = x + label_w;
    S32 cy = y;
    for (const Choice& choice : list)
    {
        const std::string name = kvtr(choice.label);
        const S32 bw = font()->getWidth(name) + 22;
        if (cx + bw > x + w && cx > x + label_w) { cx = x + label_w; cy -= 28; }
        const LLSD value = choice.value;
        button(LLRect(cx, cy, cx + bw, cy - 23), name, value.asString() == now, [setting, value, picked]()
        {
            if (LLControlVariable* v = gSavedSettings.getControl(setting)) { v->setValue(value); }
            if (picked) { picked(); }
        }, false, enabled);
        cx += bw + 4;
    }
    return y - (cy - 28);
}

S32 kvstudio::Canvas::scrollRegion(const std::string& key, const LLRect& r, S32 content)
{
    Scroll& s = state.scrolls[key];
    s.rect = r;
    s.content = content;
    s.offset = llclamp(s.offset, 0, llmax(0, content - r.getHeight()));
    if (content > r.getHeight())
    {
        const S32 thumb = llmax(20, r.getHeight() * r.getHeight() / content);
        const S32 top = r.mTop - (r.getHeight() - thumb) * s.offset / llmax(1, content - r.getHeight());
        scrollThumb(LLRect(r.mRight - 7, top, r.mRight, top - thumb), accent, false);
    }
    return s.offset;
}

namespace
{
    std::string placed(LLLineEditor* edit, const LLRect& r)
    {
        if (!edit) { return std::string(); }
        edit->setRect(r);
        edit->reshape(r.getWidth(), r.getHeight());
        edit->setVisible(true);
        return edit->getText();
    }
}

std::string kvstudio::Canvas::nameBox(const LLRect& r) { return placed(state.name, r); }

std::string kvstudio::Canvas::searchBox(const LLRect& r) { return placed(state.search, r); }

// +-------------------------------------------------------------------------+
// | VIEW - tab bar, the page, Keep / Revert                                 |
// +-------------------------------------------------------------------------+
namespace
{
    class KVThemeStudioView : public LLView
    {
    public:
        struct Params : public LLInitParam::Block<Params, LLView::Params> { Params() {} };

        kvstudio::State mState;

        void draw() override
        {
            const LLRect r = getLocalRect();
            const kvtheme::Themed ground(0.039f, 0.067f, 0.110f, 1.f);
            TextList text;
            mState.hits.clear();
            mState.scrolls.clear();
            if (mState.name) { mState.name->setVisible(false); }
            if (mState.search) { mState.search->setVisible(false); }
            for (auto& kept : mOffsets) { mState.scrolls[kept.first].offset = kept.second; }
            kvstudio::Canvas c(mState, text);
            softBackdrop(r, ground, c.accent, c.second);

            static const struct { const char* name; void (*page)(kvstudio::Canvas&, const LLRect&); } kTabs[] = {
                { KVTR_NOOP("Themes"), kvstudio::drawThemesPage }, { KVTR_NOOP("Windows"), kvstudio::drawColourPage },
                { KVTR_NOOP("All colours"), kvstudio::drawItemsPage }, { KVTR_NOOP("Shape"), kvstudio::drawShapePage },
                { KVTR_NOOP("Effects"), kvstudio::drawEffectsPage },
               
            };
            const S32 count = (S32)(sizeof(kTabs) / sizeof(kTabs[0]));
            const S32 tab_w = llmin(140, (r.getWidth() - 20) / count - 4);
            kvstudio::State* state = &mState;
            for (S32 i = 0; i < count; ++i)
            {
                const S32 x = 10 + i * (tab_w + 4);
                c.button(LLRect(x, r.mTop - 6, x + tab_w, r.mTop - 32), kvtr(kTabs[i].name), i == mState.tab,
                         [state, i]() { state->tab = i; state->status.clear(); });
            }
            mState.tab = llclamp(mState.tab, 0, count - 1);
            kTabs[mState.tab].page(c, LLRect(10, r.mTop - 42, r.mRight - 10, 44));

            KVFloaterThemeStudio* floater = getParentByType<KVFloaterThemeStudio>();
            c.text(12, 26, mState.status.empty() ? kvtr("Changes show at once. Closing without Apply puts the old look back.") : mState.status,
                   kvpalette::tone(kvpalette::T_DIM), false, r.getWidth() - 240);
            // [S24] both are dim until there is something to apply or take back
            const bool changed = floater && floater->hasChanges();
            auto* shown = &mState;
            if (changed && shown->status == kvtr("Applied. Closing now keeps this look.")) { shown->status.clear(); }
            c.button(LLRect(r.mRight - 210, 34, r.mRight - 114, 8), kvtr("Revert"), false, [floater]() { if (floater) { floater->revert(); } }, false, changed);
            c.button(LLRect(r.mRight - 106, 34, r.mRight - 10, 8), kvtr("Apply"), false, [floater, shown]()
            {
                if (floater) { floater->keep(); shown->status = kvtr("Applied. Closing now keeps this look."); }
            }, changed, changed);
            flushText(text);

            mOffsets.clear();
            for (auto& s : mState.scrolls) { mOffsets[s.first] = s.second.offset; }
        }

        bool handleMouseDown(S32 x, S32 y, MASK mask) override
        {
            // the scroll bars first: rows can reach under them
            for (auto& kept : mState.scrolls)
            {
                const LLRect& r = kept.second.rect;
                if (kept.second.content <= r.getHeight() || !LLRect(r.mRight - 10, r.mTop, r.mRight + 2, r.mBottom).pointInRect(x, y)) { continue; }
                mBar = kept.first;
                const S32 thumb = thumbHeight(kept.second);
                const S32 top = r.mTop - (r.getHeight() - thumb) * kept.second.offset / llmax(1, kept.second.content - r.getHeight());
                mGrab = (y <= top && y >= top - thumb) ? top - y : thumb / 2;     // a press off the thumb brings it there
                gFocusMgr.setMouseCapture(this);
                dragBar(y);
                return true;
            }
            for (auto it = mState.hits.rbegin(); it != mState.hits.rend(); ++it)
            {
                if (!it->rect.pointInRect(x, y)) { continue; }
                const kvstudio::Hit hit = *it;      // the callback may rebuild the list
                if (hit.drag)
                {
                    mDrag = hit.drag;
                    mDragRect = hit.rect;
                    gFocusMgr.setMouseCapture(this);
                    drag(x);
                }
                else if (hit.click) { hit.click(); }
                return true;
            }
            return true;
        }

        bool handleMouseUp(S32 x, S32 y, MASK mask) override
        {
            if (hasMouseCapture()) { gFocusMgr.setMouseCapture(nullptr); }
            mDrag = kvstudio::Drag();
            mBar.clear();
            return true;
        }

        bool handleHover(S32 x, S32 y, MASK mask) override
        {
            mState.mouseX = x;
            mState.mouseY = y;
            if (mDrag && hasMouseCapture()) { drag(x); }
            if (!mBar.empty() && hasMouseCapture()) { dragBar(y); }
            return true;
        }

        void onMouseCaptureLost() override { mDrag = kvstudio::Drag(); mBar.clear(); }

        void onMouseLeave(S32 x, S32 y, MASK mask) override { mState.mouseX = mState.mouseY = -1; }

        bool handleScrollWheel(S32 x, S32 y, S32 clicks) override
        {
            for (auto& kept : mState.scrolls)
            {
                if (kept.second.rect.pointInRect(x, y))
                {
                    mOffsets[kept.first] = llclamp(kept.second.offset + clicks * 30, 0, llmax(0, kept.second.content - kept.second.rect.getHeight()));
                    return true;
                }
            }
            return true;
        }

    protected:
        friend class LLUICtrlFactory;
        KVThemeStudioView(const Params& p) : LLView(p) {}

    private:
        // the control's ends are taken at the press, so it keeps working while the value under it moves
        void drag(S32 x)
        {
            const kvstudio::Drag d = mDrag;
            d(llclamp((F32)(x - mDragRect.mLeft - SLIDER_REACH) / (F32)llmax(1, mDragRect.getWidth() - 2 * SLIDER_REACH), 0.f, 1.f));
        }

        static S32 thumbHeight(const kvstudio::Scroll& s) { return llmax(20, s.rect.getHeight() * s.rect.getHeight() / llmax(1, s.content)); }

        void dragBar(S32 y)
        {
            const auto it = mState.scrolls.find(mBar);
            if (it == mState.scrolls.end()) { return; }
            const kvstudio::Scroll& s = it->second;
            const S32 travel = llmax(1, s.rect.getHeight() - thumbHeight(s));
            const F32 frac = llclamp((F32)(s.rect.mTop - (y + mGrab)) / (F32)travel, 0.f, 1.f);
            mOffsets[mBar] = ll_round(frac * (F32)llmax(0, s.content - s.rect.getHeight()));
        }

        std::map<std::string, S32> mOffsets;
        std::string mBar;           // the region whose scroll bar is being dragged
        S32 mGrab = 0;              // pointer to thumb top at the press
        kvstudio::Drag mDrag;
        LLRect mDragRect;
    };

    static LLDefaultChildRegistry::Register<KVThemeStudioView> r("kv_theme_studio_view");
}

// +-------------------------------------------------------------------------+
// | FLOATER                                                                 |
// +-------------------------------------------------------------------------+
bool KVFloaterThemeStudio::postBuild()
{
    if (KVThemeStudioView* view = findChild<KVThemeStudioView>("studio_view"))
    {
        view->mState.name = findChild<LLLineEditor>("name_edit");
        view->mState.search = findChild<LLLineEditor>("search_edit");
    }
    return true;
}

void KVFloaterThemeStudio::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);
    if (!mKept.isMap()) { keep(); }     // asked to open while open: unapplied changes stay unapplied
}

void KVFloaterThemeStudio::onClose(bool app_quitting)
{
    revert();
    mKept = LLSD();
    mChanged = false;
    LLFloater::onClose(app_quitting);
}

void KVFloaterThemeStudio::keep()
{
    mKept = kvthemefile::capture(kvthemefile::currentName(), false);
    mChanged = false;
}

bool KVFloaterThemeStudio::hasChanges()
{
    // capture() walks every setting a theme carries: looked at a few times a second, not every frame
    if (mKept.isMap() && mChangeCheck.getElapsedTimeF32() > 0.25f)
    {
        mChangeCheck.reset();
        mChanged = !llsd_equals(kvthemefile::capture(kvthemefile::currentName(), false), mKept);
    }
    return mChanged;
}

void KVFloaterThemeStudio::revert()
{
    if (!mKept.isMap()) { return; }
    const LLSD now = kvthemefile::capture(kvthemefile::currentName(), false);
    if (!llsd_equals(now, mKept)) { kvthemefile::apply(mKept); }
}
