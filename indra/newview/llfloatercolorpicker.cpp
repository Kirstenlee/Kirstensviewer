/**
 * @file llfloatercolorpicker.cpp
 * @brief Generic system color picker
 *
 * $LicenseInfo:firstyear=2004&license=viewerlgpl$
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

#include "llviewerprecompiledheaders.h"
#include "kvlang.h"

#include "llfloatercolorpicker.h"

#include "DXRender2DUtils.h"
#include "kvpickers.h"
#include "kvscreenpick.h"
#include "llfloaterpopout.h"
#include "kvuidraw.h"
#include "lltooltip.h"

// Viewer project includes
#include "lltoolmgr.h"
#include "lltoolpipette.h"
#include "llviewercontrol.h"
#include "llviewerwindow.h"
#include "llworld.h"

// Linden library includes
#include "llfontdx.h"
#include "llsys.h"
#include "llgl.h"
#include "llrender.h"
#include "v3dmath.h"
#include "lldir.h"
#include "llui.h"
#include "lllineeditor.h"
#include "v4coloru.h"
#include "llbutton.h"
#include "llcombobox.h"
#include "lluictrlfactory.h"
#include "llgl.h"
#include "llpointer.h"
#include "llimage.h"
#include "llmousehandler.h"
#include "llglheaders.h"
#include "llcheckboxctrl.h"
#include "lltextbox.h"
#include "lluiconstants.h"
#include "llfocusmgr.h"
#include "lldraghandle.h"
#include "llwindow.h"

// System includes
#include <sstream>
#include <iomanip>

namespace
{
    const S32 CONTENT_H = 622;      // the height in floater_color_picker.xml
}

//////////////////////////////////////////////////////////////////////////////
//
// Class LLFloaterColorPicker
//
//////////////////////////////////////////////////////////////////////////////

LLFloaterColorPicker::LLFloaterColorPicker (LLColorSwatchCtrl* swatch, bool show_apply_immediate )
    : LLFloater(LLSD()),
      mComponents           ( 3 ),
      mMouseDownInLumRegion ( false ),
      mMouseDownInHueRegion ( false ),
      mMouseDownInSwatch    ( false ),
      // [S24] the drawn areas, to match floater_color_picker.xml (content 560 x CONTENT_H)
      mRGBViewerImageLeft   ( 16 ),
      mRGBViewerImageTop    ( CONTENT_H - 54 ),
      mRGBViewerImageWidth  ( 256 ),
      mRGBViewerImageHeight ( 256 ),
      mLumRegionLeft        ( mRGBViewerImageLeft + mRGBViewerImageWidth + 14 ),
      mLumRegionTop         ( mRGBViewerImageTop ),
      mLumRegionWidth       ( 16 ),
      mLumRegionHeight      ( mRGBViewerImageHeight ),
      mLumMarkerSize        ( 6 ),
      // the "now" half of the was / now pair; it is also what is dragged onto the palette
      mSwatchRegionLeft     ( 435 ),
      mSwatchRegionTop      ( CONTENT_H - 54 ),
      mSwatchRegionWidth    ( 109 ),
      mSwatchRegionHeight   ( 56 ),
      mSwatchView           ( NULL ),
      numPaletteColumns     ( 16 ),
      numPaletteRows        ( 9 ),
      highlightEntry        ( -1 ),
      mPaletteRegionLeft    ( 16 ),
      mPaletteRegionTop     ( CONTENT_H - 396 ),
      mPaletteRegionWidth   ( 528 ),
      mPaletteRegionHeight  ( 9 * 20 + 2 * 5 ),
      mSwatch               ( swatch ),
      mActive               ( true ),
      mCanApplyImmediately  ( show_apply_immediate ),
      mContextConeOpacity   ( 0.f ),
      mContextConeInAlpha   (CONTEXT_CONE_IN_ALPHA),
      mContextConeOutAlpha   (CONTEXT_CONE_OUT_ALPHA),
      mContextConeFadeTime   (CONTEXT_CONE_FADE_TIME)
{
    buildFromFile ( "floater_color_picker.xml");

    // create user interface for this picker
    createUI ();
}

LLFloaterColorPicker::~LLFloaterColorPicker()
{
    // destroy the UI we created
    destroyUI ();
}

//////////////////////////////////////////////////////////////////////////////
//
void LLFloaterColorPicker::createUI ()
{
    // create RGB type area (not really RGB but it's got R,G & B in it.,..

    LLPointer<LLImageRaw> raw = new LLImageRaw ( mRGBViewerImageWidth, mRGBViewerImageHeight, mComponents );
    LLImageDataLock lock(raw);

    U8* bits = raw->getData();
    S32 linesize = mRGBViewerImageWidth * mComponents;
    for ( S32 y = 0; y < mRGBViewerImageHeight; ++y )
    {
        for ( S32 x = 0; x < linesize; x += mComponents )
        {
            F32 rVal, gVal, bVal;

            hslToRgb ( (F32)x / (F32) ( linesize - 1 ),
                       (F32)y / (F32) ( mRGBViewerImageHeight - 1 ),
                       0.5f,
                       rVal,
                       gVal,
                       bVal );

            * ( bits + x + y * linesize + 0 ) = ( U8 )( rVal * 255.0f );
            * ( bits + x + y * linesize + 1 ) = ( U8 )( gVal * 255.0f );
            * ( bits + x + y * linesize + 2 ) = ( U8 )( bVal * 255.0f );
        }
    }
    mRGBImage = LLViewerTextureManager::getLocalTexture( (LLImageRaw*)raw, false );
    gDX.getTexUnit(0)->bind(mRGBImage);
    mRGBImage->setAddressMode(LLTexUnit::TAM_CLAMP);

    // [S24] places in screen order. The entry numbers keep anything already saved in the standard 64 where it was
    std::vector<S32> entries;
    for (S32 n = 1; n <= 32; ++n) { entries.push_back(n); }
    for (S32 n = 65; n <= 128; ++n) { entries.push_back(n); }
    for (S32 n = 33; n <= 64; ++n) { entries.push_back(n); }
    for (S32 n = 129; n <= 144; ++n) { entries.push_back(n); }
    for (S32 n : entries)
    {
        mPaletteNames.push_back(llformat("ColorPaletteEntry%02d", n));
        mPalette.push_back(new LLColor4(LLUIColorTable::instance().getColor(mPaletteNames.back(), LLColor4::grey)));
    }
}

//////////////////////////////////////////////////////////////////////////////
//
void LLFloaterColorPicker::showUI ()
{
    openFloater(getKey());
    // [S24] popped out, opening has brought its window forward: it must not show here as well
    if (!isHostedElsewhere())
    {
        setVisible ( true );
        setFocus ( true );
    }

    // HACK: if system color picker is required - close the SL one we made and use default system dialog
    if ( gSavedSettings.getBOOL ( "UseDefaultColorPicker" ) )
    {
        LLColorSwatchCtrl* swatch = getSwatch ();

        setVisible ( false );

        // code that will get switched in for default system color picker
        if ( swatch )
        {
            // Todo: this needs to be threaded for viewer not to timeout
            LLColor4 curCol = swatch->get ();
            send_agent_pause();
            bool commit = getWindow()->dialogColorPicker( &curCol [ 0 ], &curCol [ 1 ], &curCol [ 2 ] );
            send_agent_resume();

            if (commit)
            {
                setOrigRgb(curCol[0], curCol[1], curCol[2]);
                setCurRgb(curCol[0], curCol[1], curCol[2]);

                LLColorSwatchCtrl::onColorChanged(swatch, LLColorSwatchCtrl::COLOR_SELECT);
            }
            else
            {
                LLColorSwatchCtrl::onColorChanged(swatch, LLColorSwatchCtrl::COLOR_CANCEL);
            }
        }

        closeFloater();
    }
}

//////////////////////////////////////////////////////////////////////////////
// called after the dialog is rendered
bool LLFloaterColorPicker::postBuild()
{
    mCancelBtn = getChild<LLButton>( "cancel_btn" );
    mCancelBtn->setClickedCallback ( onClickCancel, this );

    mSelectBtn = getChild<LLButton>( "select_btn");
    mSelectBtn->setClickedCallback ( onClickSelect, this );
    mSelectBtn->setFocus ( true );

    mPipetteBtn = getChild<LLButton>("color_pipette" );

    mPipetteBtn->setImages(std::string("eye_button_inactive.tga"), std::string("eye_button_active.tga"));

    mPipetteBtn->setCommitCallback( boost::bind(&LLFloaterColorPicker::onClickPipette, this ));

    mApplyImmediateCheck = getChild<LLCheckBoxCtrl>("apply_immediate");
    mApplyImmediateCheck->set(gSavedSettings.getBOOL("ApplyColorImmediately"));
    mApplyImmediateCheck->setCommitCallback(onImmediateCheck, this);

    if (!mCanApplyImmediately)
    {
        mApplyImmediateCheck->setEnabled(false);
        mApplyImmediateCheck->set(false);
    }

    childSetCommitCallback("rspin", onTextCommit, (void*)this );
    childSetCommitCallback("gspin", onTextCommit, (void*)this );
    childSetCommitCallback("bspin", onTextCommit, (void*)this );
    childSetCommitCallback("hspin", onTextCommit, (void*)this );
    childSetCommitCallback("sspin", onTextCommit, (void*)this );
    childSetCommitCallback("lspin", onTextCommit, (void*)this );
    childSetCommitCallback("hex_color", onTextCommit, (void*)this );

    mPipetteConnection = LLToolPipette::getInstance()->setToolSelectCallback(
        [this](LLPointer<LLViewerObject> object, S32 te_index)
    {
        const LLTextureEntry* entry = object->getTE(te_index);
        if (entry)
        {
            onColorSelect(entry->getColor());
        }
    });

    // [S24] the redrawn parts. The drop-down and the eye button are parked; chips stand for them
    mCopyColorAsCombo = getChild<LLComboBox>("copy_color_combobox");
    for (LLView* parked : { static_cast<LLView*>(mCopyColorAsCombo), static_cast<LLView*>(mPipetteBtn),
                            findChild<LLView>("hash_text"), findChild<LLView>("Current color:"), findChild<LLView>("(Drag below to save.)") })
    {
        if (parked) { parked->setOrigin(-4000, parked->getRect().mBottom); }
    }
    setTitle(std::string("S24 Color Picker"));
    mPickView = getChild<KVPickView>("pick_view");
    mPickView->setTitleText("S24 COLOR PICKER");
    mPickView->addChip(kvtr("EYEDROPPER"), 326, 222, 84, 22, [this]() { toggleScreenPick(); }, kvtr("Take any colour seen in the main view"),
                       [this]() { return KVScreenPick::getInstance()->isPicking(this) ? 1 : 0; });
    mPickView->addChip(kvtr("FACE TINT"), 414, 222, 72, 22, [this]() { onClickPipette(); }, kvtr("Take the colour tint set on an object's face"),
                       [this]() { return mPipetteBtn->getToggleState() ? 1 : 0; });
    mPickView->addChip(kvtr("PASTE"), 490, 222, 54, 22, [this]() { pasteColor(); }, kvtr("Read a colour from the clipboard: hex, RGB or an LSL vector"));
    static const char* const kFormat[5] = { "LSL", "HEX", "RGB", "HSL", "CMYK" };
    for (S32 i = 0; i < 5; ++i)
    {
        mPickView->addChip(kFormat[i], 16 + i * 62, 344, 56, 22, [this, i]() { copyColor(i + 1); },
                           std::string("Copy the colour to the clipboard as ") + kFormat[i]);
    }
    mPickView->addFace(mSelectBtn, KVPickView::FACE_MONEY);
    mPickView->addFace(mCancelBtn);
    mPickView->addCheck(mApplyImmediateCheck);
    LLFloaterPopoutManager::adopt(this, "color_picker");

    return true;
}

//////////////////////////////////////////////////////////////////////////////
//
void LLFloaterColorPicker::initUI ( F32 rValIn, F32 gValIn, F32 bValIn )
{
    // under some circumstances, we get rogue values that can be calmed by clamping...
    rValIn = llclamp ( rValIn, 0.0f, 1.0f );
    gValIn = llclamp ( gValIn, 0.0f, 1.0f );
    bValIn = llclamp ( bValIn, 0.0f, 1.0f );

    // store initial value in case cancel or revert is selected
    setOrigRgb ( rValIn, gValIn, bValIn );

    // starting point for current value to
    setCurRgb ( rValIn, gValIn, bValIn );

    // unpdate text entry fields
    updateTextEntry ();
}

//////////////////////////////////////////////////////////////////////////////
//
void LLFloaterColorPicker::destroyUI ()
{
    // shut down pipette tool if active
    stopUsingPipette();

    // delete palette we created
    std::vector < LLColor4* >::iterator iter = mPalette.begin ();
    while ( iter != mPalette.end () )
    {
        delete ( *iter );
        ++iter;
    }

    if ( mSwatchView )
    {
        this->removeChild ( mSwatchView );
        mSwatchView->die();;
        mSwatchView = NULL;
    }
}


//////////////////////////////////////////////////////////////////////////////
//
F32 LLFloaterColorPicker::hueToRgb ( F32 val1In, F32 val2In, F32 valHUeIn )
{
    if ( valHUeIn < 0.0f ) valHUeIn += 1.0f;
    if ( valHUeIn > 1.0f ) valHUeIn -= 1.0f;
    if ( ( 6.0f * valHUeIn ) < 1.0f ) return ( val1In + ( val2In - val1In ) * 6.0f * valHUeIn );
    if ( ( 2.0f * valHUeIn ) < 1.0f ) return ( val2In );
    if ( ( 3.0f * valHUeIn ) < 2.0f ) return ( val1In + ( val2In - val1In ) * ( ( 2.0f / 3.0f ) - valHUeIn ) * 6.0f );
    return ( val1In );
}

//////////////////////////////////////////////////////////////////////////////
//
void LLFloaterColorPicker::hslToRgb ( F32 hValIn, F32 sValIn, F32 lValIn, F32& rValOut, F32& gValOut, F32& bValOut )
{
    if ( sValIn < 0.00001f )
    {
        rValOut = lValIn;
        gValOut = lValIn;
        bValOut = lValIn;
    }
    else
    {
        F32 interVal1;
        F32 interVal2;

        if ( lValIn < 0.5f )
            interVal2 = lValIn * ( 1.0f + sValIn );
        else
            interVal2 = ( lValIn + sValIn ) - ( sValIn * lValIn );

        interVal1 = 2.0f * lValIn - interVal2;

        rValOut = hueToRgb ( interVal1, interVal2, hValIn + ( 1.f / 3.f ) );
        gValOut = hueToRgb ( interVal1, interVal2, hValIn );
        bValOut = hueToRgb ( interVal1, interVal2, hValIn - ( 1.f / 3.f ) );
    }
}

//////////////////////////////////////////////////////////////////////////////
// mutator for original RGB value
void LLFloaterColorPicker::setOrigRgb ( F32 origRIn, F32 origGIn, F32 origBIn )
{
    origR = origRIn;
    origG = origGIn;
    origB = origBIn;
}

//////////////////////////////////////////////////////////////////////////////
// accessor for original RGB value
void LLFloaterColorPicker::getOrigRgb ( F32& origROut, F32& origGOut, F32& origBOut )
{
    origROut = origR;
    origGOut = origG;
    origBOut = origB;
}

//////////////////////////////////////////////////////////////////////////////
// mutator for current RGB value
void LLFloaterColorPicker::setCurRgb ( F32 curRIn, F32 curGIn, F32 curBIn )
{
    // save current RGB
    curR = curRIn;
    curG = curGIn;
    curB = curBIn;

    // update corresponding HSL values and
    LLColor3(curRIn, curGIn, curBIn).calcHSL(&curH, &curS, &curL);

    // color changed so update text fields
    updateTextEntry();
}

//////////////////////////////////////////////////////////////////////////////
// accessor for current RGB value
void LLFloaterColorPicker::getCurRgb ( F32& curROut, F32& curGOut, F32& curBOut )
{
    curROut = curR;
    curGOut = curG;
    curBOut = curB;
}

//////////////////////////////////////////////////////////////////////////////
// mutator for current HSL value
void LLFloaterColorPicker::setCurHsl ( F32 curHIn, F32 curSIn, F32 curLIn )
{
    // save current HSL
    curH = curHIn;
    curS = curSIn;
    curL = curLIn;

    // update corresponding RGB values and
    hslToRgb ( curH, curS, curL, curR, curG, curB );
}

//////////////////////////////////////////////////////////////////////////////
// accessor for current HSL value
void LLFloaterColorPicker::getCurHsl ( F32& curHOut, F32& curSOut, F32& curLOut )
{
    curHOut = curH;
    curSOut = curS;
    curLOut = curL;
}

//////////////////////////////////////////////////////////////////////////////
// called when 'cancel' clicked
void LLFloaterColorPicker::onClickCancel ( void* data )
{
    if (data)
    {
        LLFloaterColorPicker* self = ( LLFloaterColorPicker* )data;

        if ( self )
        {
            self->cancelSelection();
            self->closeFloater();
        }
    }
}

//////////////////////////////////////////////////////////////////////////////
// called when 'select' clicked
void LLFloaterColorPicker::onClickSelect ( void* data )
{
    if (data)
    {
        LLFloaterColorPicker* self = ( LLFloaterColorPicker* )data;

        if ( self )
        {
            // apply to selection
            LLColorSwatchCtrl::onColorChanged ( self->getSwatch (), LLColorSwatchCtrl::COLOR_SELECT );
            self->closeFloater();
        }
    }
}

void LLFloaterColorPicker::onClickPipette( )
{
    bool pipette_active = mPipetteBtn->getToggleState();
    pipette_active = !pipette_active;
    if (pipette_active)
    {
        LLToolMgr::getInstance()->setTransientTool(LLToolPipette::getInstance());
    }
    else
    {
        LLToolMgr::getInstance()->clearTransientTool();
    }
}

//////////////////////////////////////////////////////////////////////////////
// called when 'text is committed' - i,e. focus moves from a text field
void LLFloaterColorPicker::onTextCommit ( LLUICtrl* ctrl, void* data )
{
    if ( data )
    {
        LLFloaterColorPicker* self = ( LLFloaterColorPicker* )data;
        if ( self )
        {
            self->onTextEntryChanged ( ctrl );
        }
    }
}

void LLFloaterColorPicker::onImmediateCheck( LLUICtrl* ctrl, void* data)
{
    LLFloaterColorPicker* self = ( LLFloaterColorPicker* )data;
    if (self)
    {
        gSavedSettings.setBOOL("ApplyColorImmediately", self->mApplyImmediateCheck->get());
        if (self->mApplyImmediateCheck->get() && self->isColorChanged())
        {
            LLColorSwatchCtrl::onColorChanged ( self->getSwatch (), LLColorSwatchCtrl::COLOR_CHANGE );
        }
    }
}

// From pipette
void LLFloaterColorPicker::onColorSelect( const LLColor4 &color )
{
    selectCurRgb(color.mV[VRED], color.mV[VGREEN], color.mV[VBLUE]);
    updateTextEntry();      // [S24] or the hex and number fields keep the old colour
}

void LLFloaterColorPicker::onMouseCaptureLost()
{
    setMouseDownInHueRegion(false);
    setMouseDownInLumRegion(false);
}

F32 LLFloaterColorPicker::getSwatchTransparency()
{
    // If the floater is focused, don't apply its alpha to the color swatch (STORM-676).
    return getTransparencyType() == TT_ACTIVE ? 1.f : LLFloater::getCurrentTransparency();
}

bool LLFloaterColorPicker::isColorChanged()
{
    return ((getOrigR() != getCurR()) || (getOrigG() != getCurG()) || (getOrigB() != getCurB()));
}

//////////////////////////////////////////////////////////////////////////////
//
void LLFloaterColorPicker::draw()
{
    static LLCachedControl<F32> max_opacity(gSavedSettings, "PickerContextOpacity", 0.4f);
    if (!isHostedElsewhere())
    {
        drawConeToOwner(mContextConeOpacity, max_opacity, mSwatch, mContextConeFadeTime, mContextConeInAlpha, mContextConeOutAlpha);
    }

    mPipetteBtn->setToggleState(LLToolMgr::getInstance()->getCurrentTool() == LLToolPipette::getInstance());
    mApplyImmediateCheck->setEnabled(mActive && mCanApplyImmediately);
    mSelectBtn->setEnabled(mActive);

    // base floater stuff
    LLFloater::draw ();
    if (isMinimized()) { return; }

    const F32 alpha = getSwatchTransparency();
    const LLRect field = fieldRect();
    const LLRect lum = lumRect();

    // draw image for RGB area (not really RGB but you'll see what I mean...
    dx_draw_image ( field.mLeft, field.mBottom, mRGBImage, LLColor4::white % alpha);

    // the cursor in the RGB section, ringed twice so that it shows on any colour
    const F32 cx = (F32)field.mLeft + (F32)mRGBViewerImageWidth * getCurH ();
    const F32 cy = (F32)field.mBottom + (F32)mRGBViewerImageHeight * getCurS ();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    gDX.color4fv(LLColor4::black.mV);
    dx_circle_2d(cx, cy, 6.f, 20, false);
    gDX.color4fv(LLColor4::white.mV);
    dx_circle_2d(cx, cy, 7.f, 20, false);
    dx_rect_2d ( field.mLeft, field.mBottom, field.mRight + 1, field.mTop, LLColor4 ( 0.0f, 0.0f, 0.0f, alpha ), false );

    // draw luminance slider
    for ( S32 y = 0; y < mLumRegionHeight; ++y )
    {
        F32 rValSlider, gValSlider, bValSlider;
        hslToRgb ( getCurH (), getCurS (), ( F32 )y / ( F32 )mLumRegionHeight, rValSlider, gValSlider, bValSlider );
        dx_rect_2d( lum.mLeft, lum.mBottom + y, lum.mRight, lum.mBottom + y - 1, LLColor4 ( rValSlider, gValSlider, bValSlider, alpha ) );
    }
    const S32 markY = lum.mBottom + ( S32 ) ( mLumRegionHeight * getCurL () );
    dx_triangle_2d ( lum.mRight, markY, lum.mRight + mLumMarkerSize, markY - mLumMarkerSize, lum.mRight + mLumMarkerSize, markY + mLumMarkerSize,
                     LLColor4 ( 0.9f, 0.9f, 0.9f, 1.0f ), true );
    dx_rect_2d ( lum.mLeft, lum.mBottom, lum.mRight + 1, lum.mTop, LLColor4 ( 0.0f, 0.0f, 0.0f, 1.0f ), false );

    // was and now, side by side
    const LLRect was = wasRect(), now = nowRect();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d ( was, LLColor4 ( getOrigR (), getOrigG (), getOrigB (), alpha ), true );
    const LLColor4 shown = mPreviewing ? mPreviewColor : LLColor4(getCurR(), getCurG(), getCurB(), 1.f);
    dx_rect_2d ( now, shown % alpha, true );
    dx_rect_2d ( was.mLeft, was.mTop, now.mRight, was.mBottom, LLColor4 ( 0.0f, 0.0f, 0.0f, 1.0f ), false );

    drawPalette ();

    kvui::TextList text;
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    auto ink = [](F32 r, F32 g, F32 b) { return (0.299f * r + 0.587f * g + 0.114f * b) > 0.55f ? LLColor4::black : LLColor4::white; };
    kvui::addText(text, "was", sm, (was.mLeft + was.mRight) / 2, was.mBottom + 10, ink(getOrigR(), getOrigG(), getOrigB()), LLFontDX::HCENTER, LLFontDX::VCENTER);
    kvui::addText(text, mPreviewing ? "click to take" : "now", sm, (now.mLeft + now.mRight) / 2, now.mBottom + 10,
                  ink(shown.mV[VRED], shown.mV[VGREEN], shown.mV[VBLUE]), LLFontDX::HCENTER, LLFontDX::VCENTER);
    kvui::addText(text, "drag \"now\" onto a cell to save it", sm, 544, mPaletteRegionTop + 13, LLColor4(0.59f, 0.64f, 0.71f, 1.f), LLFontDX::RIGHT, LLFontDX::VCENTER);
    kvui::flushText(text);
}

LLRect LLFloaterColorPicker::fieldRect() const
{
    return LLRect(mRGBViewerImageLeft, mRGBViewerImageTop, mRGBViewerImageLeft + mRGBViewerImageWidth, mRGBViewerImageTop - mRGBViewerImageHeight);
}

LLRect LLFloaterColorPicker::lumRect() const
{
    return LLRect(mLumRegionLeft, mLumRegionTop, mLumRegionLeft + mLumRegionWidth, mLumRegionTop - mLumRegionHeight);
}

LLRect LLFloaterColorPicker::nowRect() const
{
    return LLRect(mSwatchRegionLeft, mSwatchRegionTop, mSwatchRegionLeft + mSwatchRegionWidth, mSwatchRegionTop - mSwatchRegionHeight);
}

LLRect LLFloaterColorPicker::wasRect() const
{
    return LLRect(mSwatchRegionLeft - mSwatchRegionWidth, mSwatchRegionTop, mSwatchRegionLeft, mSwatchRegionTop - mSwatchRegionHeight);
}

// [S24] 16 across; a small gap sets the two preset groups and the spares apart
LLRect LLFloaterColorPicker::paletteCell(S32 position) const
{
    const S32 column = position % numPaletteColumns, row = position / numPaletteColumns;
    const S32 width = mPaletteRegionWidth / numPaletteColumns;
    const S32 left = mPaletteRegionLeft + column * width;
    const S32 top = mPaletteRegionTop - row * 20 - (row >= 2 ? 5 : 0) - (row >= 6 ? 5 : 0);
    return LLRect(left + 1, top, left + width - 2, top - 17);
}

S32 LLFloaterColorPicker::paletteCellAt(S32 x, S32 y) const
{
    for (S32 i = 0; i < (S32)mPalette.size(); ++i)
    {
        if (paletteCell(i).pointInRect(x, y)) { return i; }
    }
    return -1;
}

//////////////////////////////////////////////////////////////////////////////
// find a complimentary color to the one passed in that can be used to highlight
const LLColor4& LLFloaterColorPicker::getComplimentaryColor ( const LLColor4& backgroundColor )
{
    // going to base calculation on luminance
    F32 hVal, sVal, lVal;
    backgroundColor.calcHSL(&hVal, &sVal, &lVal);
    hVal *= 360.f;
    sVal *= 100.f;
    lVal *= 100.f;

    // fairly simple heuristic for now...!
    if ( lVal < 0.5f )
    {
        return LLColor4::white;
    }

    return LLColor4::black;
}

//////////////////////////////////////////////////////////////////////////////
// set current RGB and rise change event if needed.
void LLFloaterColorPicker::selectCurRgb ( F32 curRIn, F32 curGIn, F32 curBIn )
{
    setCurRgb(curRIn, curGIn, curBIn);
    if (mApplyImmediateCheck->get())
    {
        LLColorSwatchCtrl::onColorChanged ( getSwatch (), LLColorSwatchCtrl::COLOR_CHANGE );
    }
}

//////////////////////////////////////////////////////////////////////////////
// set current HSL and rise change event if needed.
void LLFloaterColorPicker::selectCurHsl ( F32 curHIn, F32 curSIn, F32 curLIn )
{
    setCurHsl(curHIn, curSIn, curLIn);
    if (mApplyImmediateCheck->get())
    {
        LLColorSwatchCtrl::onColorChanged ( getSwatch (), LLColorSwatchCtrl::COLOR_CHANGE );
    }
}

//////////////////////////////////////////////////////////////////////////////
// draw color palette
void LLFloaterColorPicker::drawPalette ()
{
    const F32 alpha = getSwatchTransparency();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    for (S32 i = 0; i < (S32)mPalette.size(); ++i)
    {
        const LLRect cell = paletteCell(i);
        dx_rect_2d ( cell, *mPalette[i] % alpha, true );
        dx_rect_2d ( cell, i == highlightEntry ? getComplimentaryColor(*mPalette[i]) : LLColor4::black, false );
    }
    // the entry a dragged colour would replace
    if (highlightEntry >= 0 && highlightEntry < (S32)mPalette.size())
    {
        const LLRect cell = paletteCell(highlightEntry);
        const LLColor4 mark = getComplimentaryColor(*mPalette[highlightEntry]);
        const S32 x = (cell.mLeft + cell.mRight) / 2, y = (cell.mTop + cell.mBottom) / 2;
        dx_line_2d ( x - 4, y - 4, x + 4, y + 4, mark );
        dx_line_2d ( x + 4, y - 4, x - 4, y + 4, mark );
    }
}

//////////////////////////////////////////////////////////////////////////////
// Convert input RGB (0..1.0) to a hex color string
std::string rgbFloatToHex(float r, float g, float b)
{
    auto toUint8 = [](float val) -> unsigned char {
        return static_cast<unsigned char>(std::round(std::clamp(val * 255.0f, 0.0f, 255.0f)));
    };

    std::ostringstream oss;
    oss << std::hex << std::uppercase << std::setfill('0');
    oss << std::setw(2) << static_cast<int>(toUint8(r));
    oss << std::setw(2) << static_cast<int>(toUint8(g));
    oss << std::setw(2) << static_cast<int>(toUint8(b));

    return oss.str();
}

//////////////////////////////////////////////////////////////////////////////
// Boolean test if input string is a valid hex color string
bool LLFloaterColorPicker::isValidHexColor(std::string& hex_color, F32& hr, F32& hg, F32& hb)
{
    // Strip any whitespace and a leading # character if present
    // (Often included in hex color strings from other places)
    LLStringUtil::trim(hex_color);
    if (!hex_color.empty() && hex_color.front() == '#')
    {
        hex_color = hex_color.substr(1);
    }

    // Make sure it's a real string and valid hex - we can't use the
    // hex to dec code because that coerces invalid hex into decimal 0
    if (hex_color.length() ==0 || hex_color.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
    {
        return false;
    }

    // Convert the hex string to a decimal number
    std::stringstream oss;
    oss << std::hex << hex_color;
    unsigned int dec_val;
    oss >> dec_val;

    // Break out the RGB values in 0..1.0 range and pass back
    // (They will only be used if this function returns true.)
    hr = F32(((dec_val >> 16) & 0xff)) / 255.0f;
    hg = F32(((dec_val >> 8) & 0xff)) / 255.0f;
    hb = F32(((dec_val >> 0) & 0xff)) / 255.0f;

    // The max chars in the field is more than 6 now so we can paste in
    // poorly formatted color strings and reformat them on commit.
    // TODO: there must be a way to to the preformat when the string
    // is pasted into the line editor control.
    return dec_val > 0xffffff ? false : true;
}

//////////////////////////////////////////////////////////////////////////////
// update text entry values for RGB/HSL (can't be done in ::draw () since this overwrites input
void LLFloaterColorPicker::updateTextEntry ()
{
    // set values in spinners
    getChild<LLUICtrl>("rspin")->setValue(( getCurR () * 255.0f ) );
    getChild<LLUICtrl>("gspin")->setValue(( getCurG () * 255.0f ) );
    getChild<LLUICtrl>("bspin")->setValue(( getCurB () * 255.0f ) );
    getChild<LLUICtrl>("hspin")->setValue(( getCurH () * 360.0f ) );
    getChild<LLUICtrl>("sspin")->setValue(( getCurS () * 100.0f ) );
    getChild<LLUICtrl>("lspin")->setValue(( getCurL () * 100.0f ) );

    getChild<LLUICtrl>("hex_color")->setValue(rgbFloatToHex(curR, curG, curB));
}

//////////////////////////////////////////////////////////////////////////////
//
void LLFloaterColorPicker::onTextEntryChanged ( LLUICtrl* ctrl )
{
    // value in RGB boxes changed
    std::string name = ctrl->getName();
    if ( ( name == "rspin" ) || ( name == "gspin" ) || ( name == "bspin" ) )
    {
        // get current RGB
        F32 rVal, gVal, bVal;
        getCurRgb ( rVal, gVal, bVal );

        // update component value with new value from text
        if ( name == "rspin" )
        {
            rVal = (F32)ctrl->getValue().asReal() / 255.0f;
        }
        else
        if ( name == "gspin" )
        {
            gVal = (F32)ctrl->getValue().asReal() / 255.0f;
        }
        else
        if ( name == "bspin" )
        {
            bVal = (F32)ctrl->getValue().asReal() / 255.0f;
        }

        // update current RGB (and implicitly HSL)
        selectCurRgb ( rVal, gVal, bVal );

        updateTextEntry ();
    }
    else
    // value in HSL boxes changed
    if ( ( name == "hspin" ) || ( name == "sspin" ) || ( name == "lspin" ) )
    {
        // get current HSL
        F32 hVal, sVal, lVal;
        getCurHsl ( hVal, sVal, lVal );

        // update component value with new value from text
        if ( name == "hspin" )
            hVal = (F32)ctrl->getValue().asReal() / 360.0f;
        else
        if ( name == "sspin" )
            sVal = (F32)ctrl->getValue().asReal() / 100.0f;
        else
        if ( name == "lspin" )
            lVal = (F32)ctrl->getValue().asReal() / 100.0f;

        // update current HSL (and implicitly RGB)
        selectCurHsl ( hVal, sVal, lVal );

        updateTextEntry ();
    } else
    if (name == "hex_color")
    {
        F32 rVal, gVal, bVal;
        std::string hex = ctrl->getValue().asString();
        if (isValidHexColor(hex, rVal, gVal, bVal))
        {
            // Valid hex color - update the picker with specified value
            selectCurRgb ( rVal, gVal, bVal );
            updateTextEntry ();
        }
        else
        {
            // Invalid hex color provided - update the hex color field with current color
            updateTextEntry ();
        }
    }
}

//////////////////////////////////////////////////////////////////////////////
//
bool LLFloaterColorPicker::updateRgbHslFromPoint ( S32 xPosIn, S32 yPosIn )
{
    if ( xPosIn >= mRGBViewerImageLeft &&
         xPosIn <= mRGBViewerImageLeft + mRGBViewerImageWidth &&
         yPosIn <= mRGBViewerImageTop &&
         yPosIn >= mRGBViewerImageTop - mRGBViewerImageHeight )
    {
        // update HSL (and therefore RGB) based on new H & S and current L
        selectCurHsl ( ( ( F32 )xPosIn - ( F32 )mRGBViewerImageLeft ) / ( F32 )mRGBViewerImageWidth,
                    ( ( F32 )yPosIn - ( ( F32 )mRGBViewerImageTop - ( F32 )mRGBViewerImageHeight ) ) / ( F32 )mRGBViewerImageHeight,
                    getCurL () );

        // indicate a value changed
        return true;
    }
    else
    if ( xPosIn >= mLumRegionLeft &&
         xPosIn <= mLumRegionLeft + mLumRegionWidth &&
         yPosIn <= mLumRegionTop &&
         yPosIn >= mLumRegionTop - mLumRegionHeight )
    {

        // update HSL (and therefore RGB) based on current HS and new L
         selectCurHsl ( getCurH (),
                     getCurS (),
                    ( ( F32 )yPosIn - ( ( F32 )mRGBViewerImageTop - ( F32 )mRGBViewerImageHeight ) ) / ( F32 )mRGBViewerImageHeight );

        // indicate a value changed
        return true;
    }

    return false;
}

//////////////////////////////////////////////////////////////////////////////
//
bool LLFloaterColorPicker::handleMouseDown ( S32 x, S32 y, MASK mask )
{
    // make it the frontmost
    gFloaterView->bringToFront(this);
    if (isMinimized()) { return LLFloater::handleMouseDown ( x, y, mask ); }

    if ( fieldRect().pointInRect ( x, y ) )
    {
        gFocusMgr.setMouseCapture(this);
        setMouseDownInHueRegion ( true );
        updateRgbHslFromPoint ( x, y );
        updateTextEntry ();
        return true;
    }

    LLRect lum = lumRect();
    lum.mRight += mLumMarkerSize;
    if ( lum.pointInRect ( x, y ) )
    {
        gFocusMgr.setMouseCapture(this);
        setMouseDownInLumRegion ( true );
        updateRgbHslFromPoint ( llmin(x, mLumRegionLeft + mLumRegionWidth), y );
        updateTextEntry ();
        return true;
    }

    setMouseDownInSwatch( false );
    if ( nowRect().pointInRect ( x, y ) )
    {
        gFocusMgr.setMouseCapture(this);
        setMouseDownInSwatch( true );
        // required - dont drag windows here.
        return true;
    }

    // "was" puts the starting colour back
    if ( wasRect().pointInRect ( x, y ) )
    {
        if (gFocusMgr.childHasKeyboardFocus(this)) { mSelectBtn->setFocus(true); }
        selectCurRgb ( getOrigR (), getOrigG (), getOrigB () );
        updateTextEntry ();
        return true;
    }

    const S32 cell = paletteCellAt(x, y);
    if ( cell >= 0 )
    {
        // release keyboard focus so we can change text values
        if (gFocusMgr.childHasKeyboardFocus(this))
        {
            mSelectBtn->setFocus(true);
        }
        const LLColor4 selected = *mPalette[cell];
        selectCurRgb ( selected [ 0 ], selected [ 1 ], selected [ 2 ] );
        updateTextEntry ();
        return true;
    }

    // dispatch to base class for the rest of things
    return LLFloater::handleMouseDown ( x, y, mask );
}

//////////////////////////////////////////////////////////////////////////////
//
bool LLFloaterColorPicker::handleHover ( S32 x, S32 y, MASK mask )
{
    // if we're the front most window
    // [S24] a popped-out window is never "frontmost" in the main viewer
    if ( isFrontmost () || isHostedElsewhere() )
    {
        // mouse was pressed within region
        if ( getMouseDownInHueRegion() || getMouseDownInLumRegion())
        {
            const LLRect area = getMouseDownInHueRegion() ? fieldRect() : lumRect();
            // update the stored RGB/HSL values using the mouse position - returns true if RGB was updated
            if ( updateRgbHslFromPoint ( llclamp(x, area.mLeft, area.mRight), llclamp(y, area.mBottom, area.mTop) ) )
            {
                // update text entry fields
                updateTextEntry ();
            }
        }

        highlightEntry = -1;

        if ( mMouseDownInSwatch )
        {
            getWindow()->setCursor ( UI_CURSOR_ARROWDRAG );
            highlightEntry = paletteCellAt(x, y);
            return true;
        }
    }

    // dispatch to base class for the rest of things
    return LLFloater::handleHover ( x, y, mask );
}

bool LLFloaterColorPicker::handleToolTip ( S32 x, S32 y, MASK mask )
{
    std::string tip;
    LLRect area;
    const S32 cell = paletteCellAt(x, y);
    if (cell >= 0)
    {
        area = paletteCell(cell);
        tip = "#" + rgbFloatToHex(mPalette[cell]->mV[VRED], mPalette[cell]->mV[VGREEN], mPalette[cell]->mV[VBLUE]);
    }
    else if (wasRect().pointInRect(x, y))
    {
        area = wasRect();
        tip = "The colour you started with. Click to go back to it";
    }
    else if (nowRect().pointInRect(x, y))
    {
        area = nowRect();
        tip = "The colour now. Drag it onto a cell below to save it";
    }
    if (tip.empty()) { return LLFloater::handleToolTip(x, y, mask); }
    LLRect screen;
    localRectToScreen(area, &screen);
    LLToolTip::Params params;
    params.message = tip;
    params.sticky_rect = screen;
    LLToolTipMgr::instance().show(params);
    return true;
}

//////////////////////////////////////////////////////////////////////////////
// reverts state once mouse button is released
bool LLFloaterColorPicker::handleMouseUp ( S32 x, S32 y, MASK mask )
{
    getWindow()->setCursor ( UI_CURSOR_ARROW );

    if (getMouseDownInHueRegion() || getMouseDownInLumRegion())
    {
        if (mApplyImmediateCheck->get())
        {
            LLColorSwatchCtrl::onColorChanged ( getSwatch (), LLColorSwatchCtrl::COLOR_CHANGE );
        }
    }

    const S32 cell = mMouseDownInSwatch ? paletteCellAt(x, y) : -1;
    if (cell >= 0)
    {
        *mPalette[cell] = LLColor4 ( getCurR (), getCurG (), getCurB (), 1.0f );
        // save off color
        LLUIColorTable::instance().setColor(mPaletteNames[cell], *mPalette[cell]);
    }
    highlightEntry = -1;

    // mouse button not down anymore
    setMouseDownInHueRegion ( false );
    setMouseDownInLumRegion ( false );

    // mouse button not down in color swatch anymore
    mMouseDownInSwatch = false;

    if (hasMouseCapture())
    {
        gFocusMgr.setMouseCapture(NULL);
    }

    // dispatch to base class for the rest of things
    return LLFloater::handleMouseUp ( x, y, mask );
}

//////////////////////////////////////////////////////////////////////////////
// cancel current color selection, revert to original and close picker
void LLFloaterColorPicker::cancelSelection ()
{
    // restore the previous color selection
    setCurRgb ( getOrigR (), getOrigG (), getOrigB () );

    // update in world item with original color via current swatch
    LLColorSwatchCtrl::onColorChanged( getSwatch(), LLColorSwatchCtrl::COLOR_CANCEL );

    // hide picker dialog
    this->setVisible ( false );
}

void LLFloaterColorPicker::setMouseDownInHueRegion ( bool mouse_down_in_region )
{
    mMouseDownInHueRegion = mouse_down_in_region;
    if (mouse_down_in_region)
    {
        if (gFocusMgr.childHasKeyboardFocus(this))
        {
            // get focus out of spinners so that they can update freely
            mSelectBtn->setFocus(true);
        }
    }
}

void LLFloaterColorPicker::setMouseDownInLumRegion ( bool mouse_down_in_region )
{
    mMouseDownInLumRegion = mouse_down_in_region;
    if (mouse_down_in_region)
    {
        if (gFocusMgr.childHasKeyboardFocus(this))
        {
            // get focus out of spinners so that they can update freely
            mSelectBtn->setFocus(true);
        }
    }
}

void LLFloaterColorPicker::setMouseDownInSwatch (bool mouse_down_in_swatch)
{
    mMouseDownInSwatch = mouse_down_in_swatch;
    if (mouse_down_in_swatch)
    {
        if (gFocusMgr.childHasKeyboardFocus(this))
        {
            // get focus out of spinners so that they can update freely
            mSelectBtn->setFocus(true);
        }
    }
}

void LLFloaterColorPicker::setActive(bool active)
{
    // shut down pipette tool if active
    if (!active && mPipetteBtn->getToggleState())
    {
        stopUsingPipette();
    }
    mActive = active;
}

void LLFloaterColorPicker::toggleScreenPick()
{
    KVScreenPick* picker = KVScreenPick::getInstance();
    if (picker->isPicking(this))
    {
        picker->cancel(this);
        mPreviewing = false;
        return;
    }
    if (gFocusMgr.childHasKeyboardFocus(this)) { mSelectBtn->setFocus(true); }
    // cancelled before the window goes, in stopUsingPipette(), so "this" outlives the pick
    picker->begin(this, [this](const LLColor4& color, KVScreenPick::State state)
    {
        mPreviewing = state == KVScreenPick::PREVIEW;
        mPreviewColor = color;
        if (state == KVScreenPick::TAKEN)
        {
            selectCurRgb(color.mV[VRED], color.mV[VGREEN], color.mV[VBLUE]);
            updateTextEntry();
        }
    });
}

void LLFloaterColorPicker::stopUsingPipette()
{
    if (KVScreenPick::instanceExists()) { KVScreenPick::getInstance()->cancel(this); }
    mPreviewing = false;
    if (LLToolMgr::getInstance()->getCurrentTool() == LLToolPipette::getInstance())
    {
        LLToolMgr::getInstance()->clearTransientTool();
    }
}

// [S24] hex, "r, g, b" (0-255) or an LSL vector "<r, g, b>" (0-1)
void LLFloaterColorPicker::pasteColor()
{
    LLWString wide;
    if (!gViewerWindow->getWindow()->pasteTextFromClipboard(wide)) { return; }
    std::string s = wstring_to_utf8str(wide);
    LLStringUtil::trim(s);
    if (s.empty() || s.size() > 64 || s.find('%') != std::string::npos) { return; }

    F32 r = 0.f, g = 0.f, b = 0.f;
    const bool vector = s.front() == '<';
    if (vector || s.find(',') != std::string::npos)
    {
        for (char& ch : s) { if (ch == '<' || ch == '>' || ch == '(' || ch == ')' || ch == ',') { ch = ' '; } }
        std::istringstream in(s);
        if (!(in >> r >> g >> b)) { return; }
        if (!vector) { r /= 255.f; g /= 255.f; b /= 255.f; }
    }
    else if (!isValidHexColor(s, r, g, b))
    {
        return;
    }
    if (gFocusMgr.childHasKeyboardFocus(this)) { mSelectBtn->setFocus(true); }
    selectCurRgb(llclamp(r, 0.f, 1.f), llclamp(g, 0.f, 1.f), llclamp(b, 0.f, 1.f));
    updateTextEntry();
}

void LLFloaterColorPicker::copyColor(S32 combo_val)
{

    std::ostringstream to_copy;

    // LSL - e.g. <0.571, 0.929, 0.585>
    if (combo_val == 1)
    {
        to_copy << "<";
        to_copy << std::setfill('0') << std::setprecision(3) << ((getCurR() < 0.001) ? 0.0 : getCurR());
        to_copy << ", ";
        to_copy << std::setfill('0') << std::setprecision(3) << ((getCurG() < 0.001) ? 0.0 : getCurG());
        to_copy << ", ";
        to_copy << std::setfill('0') << std::setprecision(3) << ((getCurB() < 0.001) ? 0.0 : getCurB());
        to_copy << ">";
    } else
    // HEX e.g. #92ED95
    if (combo_val == 2)
    {
        to_copy << "#";
        to_copy << rgbFloatToHex(getCurR(), getCurG(), getCurB());
    } else
    // RGB e.g. (146, 237, 149)
    if (combo_val == 3)
    {
        to_copy << "(";
        to_copy << (S32)(getCurR() * 255.0f + 0.5f);
        to_copy << ", ";
        to_copy << (S32)(getCurG() * 255.0f + 0.5f);
        to_copy << ", ";
        to_copy << (S32)(getCurB() * 255.0f + 0.5f);
        to_copy << ")";
    } else
    // HSL e.g. (122°, 71%, 75%)
    if (combo_val == 4)
    {
        to_copy << "(";
        to_copy << (S32)(getCurH() * 360.0f + 0.5f);
        to_copy << "\xC2\xB0, ";
        to_copy << (S32)(getCurS() * 100.0f + 0.5f);
        to_copy << "%, ";
        to_copy << (S32)(getCurL() * 100.0f + 0.5f);
        to_copy << "%)";
    }
    // CMYK e.g. (38%, 0%, 37%, 7%)
    if (combo_val == 5)
    {
        F32 k = 1.0f - std::max({getCurR(), getCurG(), getCurB()});
        F32 c = (k == 1.0f) ? 0.0f : (1.0f - getCurR() - k) / (1.0f - k);
        F32 m = (k == 1.0f) ? 0.0f : (1.0f - getCurG() - k) / (1.0f - k);
        F32 y = (k == 1.0f) ? 0.0f : (1.0f - getCurB() - k) / (1.0f - k);
        to_copy << "(";
        to_copy << (S32)(c * 100.0f + 0.5f);
        to_copy << "%, ";
        to_copy << (S32)(m * 100.0f + 0.5f);
        to_copy << "%, ";
        to_copy << (S32)(y * 100.0f + 0.5f);
        to_copy << "%, ";
        to_copy << (S32)(k * 100.0f + 0.5f);
        to_copy << "%";
        to_copy << ")";
    }

    if (! to_copy.str().empty())
    {
        gViewerWindow->getWindow()->copyTextToClipboard(utf8str_to_wstring(to_copy.str()));
    }
}
