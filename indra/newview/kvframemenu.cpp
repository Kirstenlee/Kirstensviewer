/**
 * @file kvframemenu.cpp
 * @brief S24 window frames in the viewer: colours, pop-outs and the title bar menu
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

#include "kvframemenu.h"

#include "kvframe.h"
#include "kvtheme.h"
#include "kvuidraw.h"
#include "llfloater.h"
#include "llfloaterpopout.h"
#include "llfloatertoybox.h"
#include "llviewercontrol.h"
#include "llmenugl.h"
#include "lluictrlfactory.h"
#include "llviewermenu.h"

// +--------------------------------------------------------------------------+
// | Legend                                                                   |
// +--------------------------------------------------------------------------+
// +--------------------------------------------------------------------------+
// |   colours    the window DISP colourway over the theme ground             |
// +--------------------------------------------------------------------------+
// +--------------------------------------------------------------------------+
// |   menu       right-click on a title bar                                  |
// +--------------------------------------------------------------------------+

namespace
{
    LLHandle<LLView> sOpenMenu;

    // +--------------------------------------------------------------------------+
    // | Colours                                                                  |
    // +--------------------------------------------------------------------------+

    // [S24]
    void colours(const LLView* view, LLColor4& accent, LLColor4& second, LLColor4& ground)
    {
        // the Toybox's DISP is the toolbar colourway
        const S32 theme = dynamic_cast<const LLFloaterToybox*>(view)
            ? std::clamp(gSavedSettings.getS32("KVToolbarTheme"), 0, kvui::kThemeCount - 1) : view ? kvui::windowTheme(view) : 0;
        kvui::themeColors(theme, accent, second);
        ground = kvtheme::themed(LLColor4(0.016f, 0.027f, 0.047f, 1.f));
    }

    // [S24]
    bool flat(const LLView* view)
    {
        return view && LLFloaterPopoutManager::isViewPoppedOut(view);
    }

    // +--------------------------------------------------------------------------+
    // | Menu                                                                     |
    // +--------------------------------------------------------------------------+

    // [S24] parameters read "element|value"
    void open(LLFloater* floater, S32 x, S32 y)
    {
        if (LLView* old = sOpenMenu.get()) { old->die(); }

        const std::string window = kvframe::windowKey(floater);
        LLUICtrl::CommitCallbackRegistry::ScopedRegistrar commit;
        LLUICtrl::EnableCallbackRegistry::ScopedRegistrar enable;
        commit.add("KVFrame.Set", [window](LLUICtrl*, const LLSD& param)
        {
            const std::string text = param.asString();
            const size_t bar = text.find('|');
            if (bar != std::string::npos) { kvframe::choose(window, text.substr(0, bar), text.substr(bar + 1)); }
        });
        commit.add("KVFrame.ForAll", [window](LLUICtrl*, const LLSD&) { kvframe::useForAll(window); });
        commit.add("KVFrame.Reset", [window](LLUICtrl*, const LLSD&) { kvframe::reset(window); });
        enable.add("KVFrame.Check", [window](LLUICtrl*, const LLSD& param)
        {
            const std::string text = param.asString();
            const size_t bar = text.find('|');
            if (bar == std::string::npos) { return false; }
            const std::string element = text.substr(0, bar), wanted = text.substr(bar + 1);
            if (element == "design" && wanted == "default") { return !kvframe::hasOwnDesign(window); }
            if (element == "design" && !kvframe::hasOwnDesign(window)) { return false; }
            return kvframe::value(window, element) == wanted;
        });

        LLContextMenu* menu = LLUICtrlFactory::getInstance()->createFromFile<LLContextMenu>(
            "menu_window_frame.xml", LLMenuGL::sMenuContainer, LLViewerMenuHolderGL::child_registry_t::instance());
        if (!menu) { return; }
        sOpenMenu = menu->getHandle();
        menu->show(x, y);
        LLMenuGL::showPopup(floater, menu, x, y);
    }
}

// [S24]
void kvframemenu::install()
{
    kvframe::setHooks(colours, flat, open);
}
