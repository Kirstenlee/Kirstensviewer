/**
 * @file lltoastalertpanel.cpp
 * @brief Panel for alert toasts.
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

#include "llviewerprecompiledheaders.h" // must be first include

#include "linden_common.h"

#include "llboost.h"

#include "lltoastalertpanel.h"
#include "kvbuttonpaint.h"
#include "DXFont.h"
#include "lltextbox.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llkeyboard.h"
#include "llfocusmgr.h"
#include "lliconctrl.h"
#include "llui.h"
#include "lllineeditor.h"
#include "lluictrlfactory.h"
#include "llnotifications.h"
#include "llrootview.h"
#include "lltransientfloatermgr.h"
#include "llviewercontrol.h" // for gSavedSettings
#include "llweb.h"

#include "DXDraw2D.h"
#include "kvuidraw.h"

#include <boost/algorithm/string.hpp>

const S32 MAX_ALLOWED_MSG_WIDTH = 400;
const F32 DEFAULT_BUTTON_DELAY = 0.5f;

/*static*/ LLControlGroup* LLToastAlertPanel::sSettings = NULL;

//-----------------------------------------------------------------------------
// Private methods

static const S32 VPAD = 16;
static const S32 HPAD = 25;
static const S32 BTN_HPAD = 8;

// [S24] the S24 look of the small dialogs: the icon plate, the cut corners, the colours that follow DISP
static const S32 ICON_SIZE = 30;
static const S32 ICON_GAP = 12;
static const S32 FRAME_RADIUS = 8;
static const S32 PLATE_RADIUS = 6;
static const S32 BTN_RADIUS = 4;
static const kvtheme::Themed kAlertBase(0.020f, 0.027f, 0.039f, 1.f);
static const LLColor4& kAlertText = kvpalette::tone(kvpalette::T_TEXT);
static const LLColor4& kAlertMute = kvpalette::tone(kvpalette::T_MUTE);

// the corner points of a rounded rectangle, counter-clockwise from the bottom left
static void alertRoundedPoints(const LLRect& r, S32 radius, std::vector<LLVector2>& pts, F32 inset = 0.f)
{
    const F32 rad = std::max(1.f, (F32)std::min(radius, std::min(r.getWidth(), r.getHeight()) / 2) - inset);
    const int steps = 12;
    // centre of each corner arc and the angle it starts at; an outline is drawn half a pixel inside the rectangle so that
    // it covers exactly one row or column of pixels on every side
    const F32 left = (F32)r.mLeft + inset, right = (F32)r.mRight - inset;
    const F32 bottom = (F32)r.mBottom + inset, top = (F32)r.mTop - inset;
    const F32 cx[4] = { left + rad, right - rad, right - rad, left + rad };
    const F32 cy[4] = { bottom + rad, bottom + rad, top - rad, top - rad };
    const F32 start[4] = { 180.f, 270.f, 0.f, 90.f };
    pts.clear();
    for (int c = 0; c < 4; ++c)
    {
        for (int i = 0; i <= steps; ++i)
        {
            const F32 ang = (start[c] + 90.f * (F32)i / (F32)steps) * 0.0174533f;
            pts.push_back(LLVector2(cx[c] + rad * std::cos(ang), cy[c] + rad * std::sin(ang)));
        }
    }
}

// a rounded rectangle filled from one colour at the top to another at the bottom
static void alertRoundedFill(const LLRect& r, S32 radius, const LLColor4& top, const LLColor4& bottom)
{
    std::vector<LLVector2> pts;
    alertRoundedPoints(r, radius, pts);
    const F32 h = (F32)std::max(1, r.getHeight());
    auto colour = [&](F32 y) { return kvui::mix(bottom, top, std::clamp(((y - (F32)r.mBottom) / h), 0.f, 1.f)); };
    const F32 cy = ((F32)r.mTop + (F32)r.mBottom) * 0.5f;
    const F32 cx = ((F32)r.mLeft + (F32)r.mRight) * 0.5f;
    gDX.begin(DXRender::TRIANGLES);
    for (size_t i = 0; i < pts.size(); ++i)
    {
        const LLVector2& p0 = pts[i];
        const LLVector2& p1 = pts[(i + 1) % pts.size()];
        gDX.color4fv(colour(cy).mV);
        gDX.vertex2f(cx, cy);
        gDX.color4fv(colour(p0.mV[1]).mV);
        gDX.vertex2f(p0.mV[0], p0.mV[1]);
        gDX.color4fv(colour(p1.mV[1]).mV);
        gDX.vertex2f(p1.mV[0], p1.mV[1]);
    }
    gDX.end();
}

static void alertRoundedOutline(const LLRect& r, S32 radius, const LLColor4& colour)
{
    std::vector<LLVector2> pts;
    alertRoundedPoints(r, radius, pts, 0.5f);
    gDX.begin(DXRender::LINE_STRIP);
    gDX.color4fv(colour.mV);
    for (size_t i = 0; i <= pts.size(); ++i)
    {
        const LLVector2& p = pts[i % pts.size()];
        gDX.vertex2f(p.mV[0], p.mV[1]);
    }
    gDX.end();
}

// the button text: small, bold and upper case, the way the S24 buttons read
static std::string alertButtonText(const std::string& label)
{
    std::string upper = label;
    LLStringUtil::toUpper(upper);
    return upper;
}

LLToastAlertPanel::LLToastAlertPanel( LLNotificationPtr notification, bool modal)
      : LLCheckBoxToastPanel(notification),
        mDefaultOption( 0 ),
        mCaution(notification->getPriority() >= NOTIFICATION_PRIORITY_HIGH),
        mLabel(notification->getName()),
        mLineEditor(NULL)
{
    // EXP-1822
    // save currently focused view, so that return focus to it
    // on destroying this toast.
    LLView* current_selection = dynamic_cast<LLView*>(gFocusMgr.getKeyboardFocus());
    while(current_selection)
    {
        if (current_selection->isFocusRoot())
        {
            mPreviouslyFocusedView = current_selection->getHandle();
            break;
        }
        current_selection = current_selection->getParent();
    }

    const DXFont* font = DXFont::getFontSansSerif();
    const S32 LINE_HEIGHT = font->getLineHeight();
    const S32 EDITOR_HEIGHT = 20;

    LLNotificationFormPtr form = mNotification->getForm();
    std::string edit_text_name;
    std::string edit_text_contents;
    S32 edit_text_max_chars = 0;
    bool is_password = false;
    bool allow_emoji = false;

    LLToastPanel::setBackgroundVisible(false);
    LLToastPanel::setBackgroundOpaque(true);


    typedef std::vector<std::pair<std::string, std::string> > options_t;
    options_t supplied_options;

    // for now, get LLSD to iterator over form elements
    LLSD form_sd = form->asLLSD();

    S32 option_index = 0;
    for (LLSD::array_const_iterator it = form_sd.beginArray(); it != form_sd.endArray(); ++it)
    {
        std::string type = (*it)["type"].asString();
        if (type == "button")
        {
            if((*it)["default"])
            {
                mDefaultOption = option_index;
            }

            supplied_options.push_back(std::make_pair((*it)["name"].asString(), (*it)["text"].asString()));

            ButtonData data;
            data.mRole = (*it)["role"].asString();
            if (option_index == mNotification->getURLOption())
            {
                data.mURL = mNotification->getURL();
                data.mURLExternal = mNotification->getURLOpenExternally();
            }

            if((*it).has("width"))
            {
                data.mWidth = (*it)["width"].asInteger();
            }

            mButtonData.push_back(data);
            option_index++;
        }
        else if (type == "text")
        {
            edit_text_contents = (*it)["value"].asString();
            edit_text_name = (*it)["name"].asString();
            edit_text_max_chars = (*it)["max_length_chars"].asInteger();
            allow_emoji = (*it)["allow_emoji"].asBoolean();
        }
        else if (type == "password")
        {
            edit_text_contents = (*it)["value"].asString();
            edit_text_name = (*it)["name"].asString();
            is_password = true;
        }
    }

    // Buttons
    options_t options;
    if (supplied_options.empty())
    {
        options.push_back(std::make_pair(std::string("close"), LLNotifications::instance().getGlobalString("implicitclosebutton")));

        // add data for ok button.
        ButtonData ok_button;
        mButtonData.push_back(ok_button);
        mDefaultOption = 0;
    }
    else
    {
        options = supplied_options;
    }

    auto num_options = options.size();

    // Calc total width of buttons
    S32 button_width = 0;
    S32 sp = font->getWidth(std::string("OO"));
    S32 btn_total_width = 0;
    S32 default_size_btns = 0;
    const DXFont* button_font = DXFont::getFontSansSerifSmallBold();
    for (size_t i = 0; i < num_options; i++)
    {
        S32 w = S32(button_font->getWidth( alertButtonText(options[i].second) ) + 0.99f) + sp + 2 * LLBUTTON_H_PAD;
        if (mButtonData[i].mWidth > w)
        {
            btn_total_width += mButtonData[i].mWidth;
        }
        else
        {
            button_width = llmax(w, button_width);
            default_size_btns++;
        }
    }

    if( num_options > 1 )
    {
        btn_total_width = btn_total_width + (button_width * default_size_btns) + ((static_cast<S32>(num_options) - 1) * BTN_HPAD);
    }
    else
    {
        btn_total_width = llmax(btn_total_width, button_width);
    }

    // Message: create text box using raw string, as text has been structure deliberately
    // Use size of created text box to generate dialog box size
    std::string msg = mNotification->getMessage();
    LL_DEBUGS() << "Alert: " << msg << LL_ENDL;
    LLTextBox::Params params;
    params.name("Alert message");
    params.font(font);
    params.tab_stop(false);
    params.wrap(true);
    params.follows.flags(FOLLOWS_LEFT | FOLLOWS_TOP);
    params.allow_scroll(true);
    params.force_urls_external(mNotification->getForceUrlsExternal());

    LLTextBox * msg_box = LLUICtrlFactory::create<LLTextBox> (params);
    // Compute max allowable height for the dialog text, so we can allocate
    // space before wrapping the text to fit.
    S32 max_allowed_msg_height =
            gFloaterView->getRect().getHeight()
            - LINE_HEIGHT           // title bar
            - 3*VPAD - BTN_HEIGHT;
    // reshape to calculate real text width and height
    msg_box->reshape( MAX_ALLOWED_MSG_WIDTH, max_allowed_msg_height );

    if ("GroupLimitInfo" == mNotification->getName() || "GroupLimitInfoPlus" == mNotification->getName())
    {
        msg_box->setSkipLinkUnderline(true);
    }
    msg_box->setValue(msg);

    S32 pixel_width = msg_box->getTextPixelWidth();
    S32 pixel_height = msg_box->getTextPixelHeight();

    // We should use some space to prevent set textbox's scroller visible when it is unnecessary.
    msg_box->reshape( llmin(MAX_ALLOWED_MSG_WIDTH,pixel_width + 2 * msg_box->getHPad() + HPAD),
        llmin(max_allowed_msg_height,pixel_height + 2 * msg_box->getVPad())  ) ;

    const LLRect& text_rect = msg_box->getRect();
    // every dialog carries an icon plate in front of its message
    S32 dialog_width = llmax( btn_total_width, text_rect.getWidth() + ICON_SIZE + ICON_GAP ) + 2 * HPAD;
    S32 dialog_height = llmax(text_rect.getHeight(), ICON_SIZE) + 3 * VPAD + BTN_HEIGHT;

    if (hasTitleBar())
    {
        dialog_height += LINE_HEIGHT; // room for title bar
    }

    // it's ok for the edit text body to be empty, but we want the name to exist if we're going to draw it
    if (!edit_text_name.empty())
    {
        dialog_height += EDITOR_HEIGHT + VPAD;
        dialog_width = llmax(dialog_width, (S32)(font->getWidth( edit_text_contents ) + 0.99f));
    }

    // the plate shows what kind of question this is
    mGlyph = mCaution ? "!" : (!edit_text_name.empty() ? "?" : (num_options > 1 ? "?" : "i"));

    LLToastPanel::reshape( dialog_width, dialog_height, false );

    S32 msg_y = LLToastPanel::getRect().getHeight() - VPAD;
    S32 msg_x = HPAD;
    if (hasTitleBar())
    {
        msg_y -= LINE_HEIGHT; // room for title
    }

    // the icon plate is drawn in draw(); the message sits beside it, in the light text colour of the S24 windows. A message
    // shorter than the plate is centred against it, a taller one hangs from the top beside it. The plate is kept as a
    // distance from the top, because a tick box added below makes the dialog taller afterwards.
    const S32 area_height = llmax(text_rect.getHeight(), ICON_SIZE);
    mIconFromTop = (LLToastPanel::getRect().getHeight() - msg_y) + (area_height - ICON_SIZE) / 2;
    msg_y -= (area_height - text_rect.getHeight()) / 2;
    msg_x += ICON_SIZE + ICON_GAP;
    msg_box->setColor( kAlertText );

    LLRect rect;
    rect.setLeftTopAndSize( msg_x, msg_y, text_rect.getWidth(), text_rect.getHeight() );
    msg_box->setRect( rect );
    LLToastPanel::addChild(msg_box);

    // (Optional) Edit Box
    if (!edit_text_name.empty())
    {
        S32 y = VPAD + BTN_HEIGHT + VPAD/2;
        if (form->getIgnoreType() != LLNotificationForm::IGNORE_NO)
        {
            y += EDITOR_HEIGHT;
        }
        mLineEditor = LLUICtrlFactory::getInstance()->createFromFile<LLLineEditor>("alert_line_editor.xml", this, LLPanel::child_registry_t::instance());

        if (mLineEditor)
        {
            LLRect leditor_rect = LLRect( HPAD + ICON_SIZE + ICON_GAP, y+EDITOR_HEIGHT, dialog_width-HPAD, y);
            mLineEditor->setName(edit_text_name);
            mLineEditor->reshape(leditor_rect.getWidth(), leditor_rect.getHeight());
            mLineEditor->setRect(leditor_rect);
            mLineEditor->setMaxTextChars(edit_text_max_chars);
            mLineEditor->setAllowEmoji(allow_emoji);
            mLineEditor->setText(edit_text_contents);

            std::string notif_name = mNotification->getName();
            if (("SaveOutfitAs" == notif_name) || ("SaveSettingAs" == notif_name) || ("CreateLandmarkFolder" == notif_name) ||
                ("CreateSubfolder" == notif_name) || ("SaveMaterialAs" == notif_name))
            {
                mLineEditor->setPrevalidate(&LLTextValidate::validateASCII);
            }

            // decrease limit of line editor of teleport offer dialog to avoid truncation of
            // location URL in invitation message, see EXT-6891
            if ("OfferTeleport" == notif_name)
            {
                mLineEditor->setMaxTextLength(gSavedSettings.getS32(
                        "teleport_offer_invitation_max_length"));
            }
            else
            {
                mLineEditor->setMaxTextLength(STD_STRING_STR_LEN - 1);
            }

            LLToastPanel::addChild(mLineEditor);

            mLineEditor->setDrawAsterixes(is_password);

            setEditTextArgs(notification->getSubstitutions());

            mLineEditor->setFollowsLeft();
            mLineEditor->setFollowsRight();

            // find form text input field
            LLSD form_text;
            for (LLSD::array_const_iterator it = form_sd.beginArray(); it != form_sd.endArray(); ++it)
            {
                std::string type = (*it)["type"].asString();
                if (type == "text")
                {
                    form_text = (*it);
                }
            }

            // if form text input field has width attribute
            if (form_text.has("width"))
            {
                // adjust floater width to fit line editor
                S32 editor_width = form_text["width"];
                LLRect editor_rect =  mLineEditor->getRect();
                U32 width_delta = editor_width  - editor_rect.getWidth();
                LLRect toast_rect = getRect();
                reshape(toast_rect.getWidth() +  width_delta, toast_rect.getHeight());
            }
        }
    }

    // Buttons
    S32 button_left = (LLToastPanel::getRect().getWidth() - btn_total_width) / 2;

    for( S32 i = 0; i < num_options; i++ )
    {
        LLRect button_rect;

        // [S24] the buttons are made here, not from a file: clear plates over the shape the panel draws, with the label on top
        LLButton::Params bp;
        bp.name(options[i].first);
        bp.rect(button_rect.setOriginAndSize( button_left, VPAD, (mButtonData[i].mWidth == 0) ? button_width : mButtonData[i].mWidth, BTN_HEIGHT ));
        bp.label(alertButtonText(options[i].second));
        bp.font(DXFont::getFontSansSerifSmallBold());
        bp.follows.flags(FOLLOWS_BOTTOM);
        bp.is_toggle(false);
        bp.use_ellipses(false);
        bp.commit_on_return(true);
        bp.label_shadow(false);
        // no skin glow or focus border on top of the plates the dialog draws: their colours follow DISP, those do not
        bp.hover_glow_amount(0.f);
        bp.draw_focus_border(false);
        bp.image_color(LLColor4::transparent);
        bp.image_color_disabled(LLColor4::transparent);
        bp.label_color(kAlertText);
        bp.label_color_selected(kAlertText);
        bp.label_color_disabled(kAlertMute);
        bp.label_color_disabled_selected(kAlertMute);
        LLButton* btn = LLUICtrlFactory::create<LLButton>(bp);
        if(btn)
        {

            btn->setClickedCallback(boost::bind(&LLToastAlertPanel::onButtonPressed, this, _2, i));
            btn->setRole(mButtonData[i].mRole);

            mButtonData[i].mButton = btn;

            LLToastPanel::addChild(btn);

            if( i == mDefaultOption )
            {
                btn->setFocus(true);
            }
        }
        button_left += ((mButtonData[i].mWidth == 0) ? button_width : mButtonData[i].mWidth) + BTN_HPAD;
    }

    setCheckBoxes(HPAD, VPAD);
    if (mCheck)
    {
        // the tick box lines up with the message, not with the icon plate
        LLRect check_rect = mCheck->getRect();
        check_rect.mLeft = HPAD + ICON_SIZE + ICON_GAP;
        check_rect.mRight = llmax(check_rect.mRight, check_rect.mLeft + 40);
        mCheck->setRect(check_rect);

        // its own button (a skin picture, a glow and a focus border) draws nothing: the dialog draws the box, and a click
        // must not take keyboard focus, which is what drew the blue block
        for (LLView* child : *mCheck->getChildList())
        {
            if (LLButton* check_button = dynamic_cast<LLButton*>(child))
            {
                check_button->setImageColor(LLColor4::transparent);
                check_button->setDisabledImageColor(LLColor4::transparent);
                check_button->setHoverGlowStrength(0.f);
                check_button->setFlashColor(LLColor4::transparent);
                check_button->setIsChrome(true);
            }
        }
    }

    // *TODO: check necessity of this code
    //gFloaterView->adjustToFitScreen(this, false);
    if (mLineEditor)
    {
        mLineEditor->selectAll();
        mLineEditor->setFocus(true);
    }
    if(mDefaultOption >= 0)
    {
        // delay before enabling default button
        mDefaultBtnTimer.start();
        mDefaultBtnTimer.setTimerExpirySec(DEFAULT_BUTTON_DELAY);
    }

    LLTransientFloaterMgr::instance().addControlView(
            LLTransientFloaterMgr::GLOBAL, this);
}

void LLToastAlertPanel::setVisible( bool visible )
{
    // only make the "ding" sound if it's newly visible
    if( visible && !LLToastPanel::getVisible() )
    {
        make_ui_sound("UISndAlert");
    }

    LLToastPanel::setVisible( visible );

}

LLToastAlertPanel::~LLToastAlertPanel()
{
    LLTransientFloaterMgr::instance().removeControlView(
            LLTransientFloaterMgr::GLOBAL, this);

    // EXP-1822
    // return focus to the previously focused view if the viewer is not exiting
    if (mPreviouslyFocusedView.get() && !LLApp::isExiting())
    {
        LLView* current_selection = dynamic_cast<LLView*>(gFocusMgr.getKeyboardFocus());
        while(current_selection)
        {
            if (current_selection->isFocusRoot())
            {
                break;
            }
            current_selection = current_selection->getParent();
        }
        if (current_selection)
        {
            // If the focus moved to some other view though, move the focus there
            current_selection->setFocus(true);
        }
        else
        {
            mPreviouslyFocusedView.get()->setFocus(true);
        }
    }
}

bool LLToastAlertPanel::hasTitleBar() const
{
    // *TODO: check necessity of this code
    /*
    return (getCurrentTitle() != "" && getCurrentTitle() != " ")    // has title
            || isMinimizeable()
            || isCloseable();
    */
    return false;
}

bool LLToastAlertPanel::handleKeyHere(KEY key, MASK mask )
{
    if( KEY_RETURN == key && mask == MASK_NONE )
    {
        LLButton* defaultBtn = getDefaultButton();
        if(defaultBtn && defaultBtn->getVisible() && defaultBtn->getEnabled())
        {
            // If we have a default button, click it when return is pressed
            defaultBtn->onCommit();
        }
        return true;
    }
    else if (KEY_RIGHT == key)
    {
        LLToastPanel::focusNextItem(false);
        return true;
    }
    else if (KEY_LEFT == key)
    {
        LLToastPanel::focusPrevItem(false);
        return true;
    }
    else if (KEY_TAB == key && mask == MASK_NONE)
    {
        LLToastPanel::focusNextItem(false);
        return true;
    }
    else if (KEY_TAB == key && mask == MASK_SHIFT)
    {
        LLToastPanel::focusPrevItem(false);
        return true;
    }
    else
    {
        return true;
    }
}

// virtual
void LLToastAlertPanel::draw()
{
    // if the default button timer has just expired, activate the default button
    if(mDefaultBtnTimer.hasExpired() && mDefaultBtnTimer.getStarted())
    {
        mDefaultBtnTimer.stop();  // prevent this block from being run more than once
        LLToastPanel::setDefaultBtn(mButtonData[mDefaultOption].mButton);
    }

    static LLUIColor shadow_color = LLUIColorTable::instance().getColor("ColorDropShadow");

    dx_drop_shadow( 0, LLToastPanel::getRect().getHeight(), LLToastPanel::getRect().getWidth(), 0,
        shadow_color, DROP_SHADOW_FLOATER);

    drawS24Frame();

    LLToastPanel::draw();

    // over the real check box, so nothing of its own picture can show through or appear when it is pressed
    drawS24Check();
}

// [S24] the tick box: the real check box keeps the logic and the label; this draws its box, on top of everything
void LLToastAlertPanel::drawS24Check()
{
    using namespace kvui;
    if (!mCheck || !mCheck->getVisible())
    {
        return;
    }
    LLColor4 a, b;
    if (mCaution)
    {
        a = LLColor4(1.f, 0.706f, 0.329f, 1.f);
    }
    else
    {
        themeColors(kvui::windowTheme(this), a, b);
    }
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    const LLRect cr = mCheck->getRect();
    const S32 line = mCheck->getFont()->getLineHeight();
    const S32 size = 16;
    // centred on the middle of the first line of the label, found from the label's own box
    S32 centre = cr.mTop - line / 2 - 1;
    for (LLView* child : *mCheck->getChildList())
    {
        if (LLTextBox* label = dynamic_cast<LLTextBox*>(child))
        {
            centre = cr.mBottom + label->getRect().mTop - label->getFont()->getLineHeight() / 2;
            break;
        }
    }
    const S32 top = centre + size / 2;
    const LLRect box(cr.mLeft + 1, top, cr.mLeft + 1 + size, top - size);
    const bool on = mCheck->getValue().asBoolean();
    // a solid dark base first, then the state on it: a bright double edge on a light field when off, the accent with a white
    // tick when on
    alertRoundedFill(box, 3, kvtheme::themed(LLColor4(0.03f, 0.05f, 0.08f, 1.f)), kvtheme::themed(LLColor4(0.03f, 0.05f, 0.08f, 1.f)));
    const LLColor4 edge = on ? a : kAlertText;
    alertRoundedFill(box, 3, on ? withAlpha(a, 0.80f) : kvpalette::veil(0.16f), on ? withAlpha(a, 0.60f) : kvpalette::veil(0.08f));
    alertRoundedOutline(box, 3, withAlpha(edge, 1.f));
    if (on)
    {
        const LLColor4 tick(1.f, 1.f, 1.f, 1.f);
        for (int d = 0; d < 2; ++d)
        {
            dx_line_2d(box.mLeft + 3, box.mBottom + 8 - d, box.mLeft + 6, box.mBottom + 5 - d, tick);
            dx_line_2d(box.mLeft + 6, box.mBottom + 5 - d, box.mRight - 3, box.mTop - 4 - d, tick);
        }
    }
}

// [S24] the About window's background in the DISP colours, cut corners, the icon plate and the shapes of the buttons; the
// buttons themselves and the text are the real controls, drawn over this
void LLToastAlertPanel::drawS24Frame()
{
    using namespace kvui;
    LLColor4 a, b;
    if (mCaution)
    {
        // a warning keeps its own colours whatever DISP says, so it cannot be taken for a notice
        a = LLColor4(1.f, 0.706f, 0.329f, 1.f);
        b = LLColor4(1.f, 0.42f, 0.506f, 1.f);
    }
    else
    {
        themeColors(kvui::windowTheme(this), a, b);
    }

    // rounded corners all round, like the dialog frames around it
    const LLRect rect = LLToastPanel::getLocalRect();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    // glass: the ink is see-through, so the viewer shows faintly behind, like the tabs and cards of the other windows
    alertRoundedFill(rect, FRAME_RADIUS, withAlpha(mix(kAlertBase, a, 0.10f), 0.80f), withAlpha(mix(kAlertBase, b, 0.08f), 0.86f));
    // one outline, one pixel wide all the way round (no second line along the top)
    alertRoundedOutline(rect, FRAME_RADIUS, withAlpha(a, 0.75f));

    // the icon plate, centred on the message
    const S32 plate_top = LLToastPanel::getRect().getHeight() - mIconFromTop;
    const LLRect plate(HPAD, plate_top, HPAD + ICON_SIZE, plate_top - ICON_SIZE);
    alertRoundedFill(plate, PLATE_RADIUS, withAlpha(a, 0.24f), withAlpha(a, 0.10f));
    alertRoundedOutline(plate, PLATE_RADIUS, withAlpha(a, 0.70f));
    DXFont::getFontSansSerifBig()->renderUTF8(mGlyph, 0, (plate.mLeft + plate.mRight) / 2, (plate.mTop + plate.mBottom) / 2 - 1,
        a, DXFont::HCENTER, DXFont::VCENTER);

    // the buttons: a plate under each with a clear edge, brighter for the default one, the one the pointer is on and a
    // pressed one
    S32 mx = -1, my = -1;
    LLUI::getInstance()->getMousePositionLocal(this, &mx, &my);
    // the glyph above was text, which leaves the font picture bound: plain shapes need it cleared or they do not show
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    for (const ButtonData& data : mButtonData)
    {
        LLButton* btn = data.mButton;
        if (!btn || !btn->getVisible()) { continue; }
        const LLRect r = btn->getRect();
        const bool enabled = btn->getEnabled();
        const bool hover = enabled && r.pointInRect(mx, my);
        const bool down = hover && btn->hasMouseCapture();
        const bool is_default = enabled && btn->hasFocus();
        // [S24] under a drawn style the plate comes from the button painter, with the dialog's accent and the role
        if (kvbutton::style() != kvbutton::STYLE_CLASSIC)
        {
            kvbutton::State state;
            state.enabled = enabled;
            state.hover = hover;
            state.pressed = down;
            state.primary = is_default;
            state.accent = a;
            state.role = data.mRole == "danger" ? kvbutton::ROLE_DANGER
                : data.mRole == "caution" ? kvbutton::ROLE_CAUTION : kvbutton::ROLE_NORMAL;
            kvbutton::paint(r, kvbutton::style(), state);
            continue;
        }
        // a glass plate in the DISP colour, like the chips of the other windows: clear tint, stronger when it is the default,
        // under the pointer or pressed
        const F32 fill = down ? 0.55f : (hover ? 0.30f : (is_default ? 0.24f : 0.12f));
        alertRoundedFill(r, BTN_RADIUS, withAlpha(a, fill), withAlpha(a, fill * 0.55f));
        // a firm one-pixel outline: the edge that keeps the plate sharp
        alertRoundedOutline(r, BTN_RADIUS, withAlpha(a, !enabled ? 0.25f : (hover || is_default ? 1.f : 0.80f)));
    }
}

void LLToastAlertPanel::setEditTextArgs(const LLSD& edit_args)
{
    if (mLineEditor)
    {
        std::string msg = mLineEditor->getText();
        mLineEditor->setText(msg);
    }
    else
    {
        LL_WARNS() << "LLToastAlertPanel::setEditTextArgs called on dialog with no line editor" << LL_ENDL;
    }
}

void LLToastAlertPanel::onButtonPressed( const LLSD& data, S32 button )
{
    ButtonData* button_data = &mButtonData[button];

    LLSD response = mNotification->getResponseTemplate();
    if (mLineEditor)
    {
        response[mLineEditor->getName()] = mLineEditor->getValue();
    }
    if (mNotification->getForm()->getIgnoreType() != LLNotificationForm::IGNORE_NO)
    {
        response["ignore"] = mNotification->isIgnored();
    }
    response[button_data->mButton->getName()] = true;

    // If we declared a URL and chose the URL option, go to the url
    if (!button_data->mURL.empty())
    {
        if (button_data->mURLExternal)
        {
            LLWeb::loadURLExternal(button_data->mURL);
        }
        else
        {
            LLWeb::loadURL(button_data->mURL);
        }
    }

    mNotification->respond(response); // new notification reponse
}
