/**
 * @file kvenvironment.h
 * @brief S24 Environment: one window for the library, sky and water editing and personal lighting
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

#ifndef LL_KVENVIRONMENT_H
#define LL_KVENVIRONMENT_H

#include "llfloater.h"
#include "llinventoryobserver.h"
#include "llsettingsbase.h"
#include "llsettingsdaycycle.h"
#include "llsettingssky.h"
#include "llsettingswater.h"

#include <boost/signals2.hpp>

#include <memory>
#include <string>
#include <vector>

class LLFilterEditor;
class KVEnvironmentView;

class KVFloaterEnvironment : public LLFloater
{
public:
    KVFloaterEnvironment(const LLSD& key);

    bool postBuild() override;
    void onOpen(const LLSD& key) override;
    void onClose(bool app_quitting) override;
    void onClickCloseBtn(bool app_quitting = false) override;

    // edit the day cycle of the parcel or region, to be applied back to it
    void editLand(bool region, S32 parcel_id, const LLSettingsDay::ptr_t& day, const std::string& name);

private:
    KVEnvironmentView* mView = nullptr;
};

// Draws the whole window and owns the working copy of the sky and water. The colour swatches, texture pickers,
// trackballs and search box are real controls placed over it.
class KVEnvironmentView : public LLView, public LLInventoryObserver
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    ~KVEnvironmentView() override;

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;
    void onMouseCaptureLost() override;
    void changed(U32 mask) override;

    void bindControls(LLFloater* floater);
    void opened();
    void closed();
    bool confirmClose();    // true when the window may close now
    void openItem(const LLUUID& item_id);
    void editLand(bool region, S32 parcel_id, const LLSettingsDay::ptr_t& day, const std::string& name);

    enum Control
    {
        C_AMBIENT, C_SUNLIGHT, C_BLUE_HORIZON, C_BLUE_DENSITY, C_CLOUD_COLOR, C_FOG_COLOR,
        C_CLOUD_MAP, C_SUN_IMAGE, C_MOON_IMAGE, C_NORMAL_MAP,
        C_SUN_BALL, C_MOON_BALL, C_SEARCH, C_COUNT
    };

protected:
    friend class LLUICtrlFactory;
    KVEnvironmentView(const Params& p);

private:
    enum Kind { K_SKY, K_WATER, K_DAY };
    enum Source { S_NOW, S_INVENTORY, S_PRESET, S_FILE, S_NEW, S_LAND };
    enum Action
    {
        A_NONE, A_DISP, A_QUICK, A_SOURCE, A_KINDFILTER, A_ROW, A_NOWKIND, A_TAB, A_SLIDER,
        A_SHARED, A_REVERT, A_COMPARE, A_SAVE, A_SAVEAS, A_APPLY, A_PARCEL, A_REGION, A_HIDELIB, A_MINE,
        A_RAIL, A_FRAME, A_ADDFRAME, A_DELFRAME, A_PLAY, A_IMPORT, A_EXPORT, A_REMOVE, A_NEW, A_KEEP,
        A_RENAME, A_COPYTRACK, A_PASTETRACK, A_CLEARTRACK, A_SUNBEACON, A_MOONBEACON
    };
    struct Hit { LLRect rect; Action action = A_NONE; S32 index = 0; };
    struct Entry
    {
        Source source = S_NOW;
        Kind kind = K_SKY;
        std::string name;
        std::string path;       // preset or imported file
        LLUUID item;            // inventory item
        bool library = false;
        bool mine = false;      // made by this avatar
    };
    struct Rights { bool mod = false; bool copy = false; bool trans = false; };

    void gather();
    void request(S32 entry);
    void select(S32 entry);
    void loaded(const LLSettingsBase::ptr_t& settings, const LLUUID& item);
    void captureNow();
    void touched(bool water);
    void requestNew(Kind kind);
    void startNew(Kind kind);
    void preview(const LLSettingsBase::ptr_t& settings);
    void endPreview();
    void pushLocal();
    void applyToMe();
    void revert();
    void save();
    void saveAs();
    void compare(bool on);
    void setQuick(bool quick);
    void controlChanged(Control c);
    void refreshControls();
    void slide(S32 slider, S32 x);
    bool canSave() const;
    bool canSaveAs() const;
    Kind editKind() const;
    LLSettingsBase::ptr_t editSettings() const;     // the sky or water under the controls
    LLSettingsBase::ptr_t rootSettings() const;     // what Save and Apply act on
    bool isDay() const;
    bool editable() const;
    bool canApplyToLand(bool region) const;
    void applyToLand(bool region);
    void showDay();
    void selectFrame(S32 track, F32 position);
    void insertFrame(S32 track, F32 position, const LLSettingsBase::ptr_t& settings);
    void moveFrame(F32 position);
    void deleteFrame();
    void dropEntry(S32 entry, S32 track, F32 position);
    F32 railPosition(S32 track, S32 x) const;
    void gatherFiles();
    void importFrom(const std::string& filename);
    void removeFile();
    bool canExport() const;
    void rename();
    void loadLand();
    void copyTrack();
    void pasteTrack();
    void clearTrack();
    void loadTrack(S32 track, const LLSettingsBase::ptr_t& day);
    void exportSettings();

    LLView* mCtrl[C_COUNT] = {};
    bool mShown[C_COUNT] = {};
    bool mStale = true;         // the controls need the working values

    std::vector<Entry> mEntries;
    std::vector<S32> mList;     // the entries passing the filters
    std::vector<Entry> mFiles;  // imported environments
    bool mGather = true;
    S32 mSourceFilter = 0;
    S32 mKindFilter = 0;
    S32 mScroll = 0;
    S32 mScrollMax = 0;
    LLRect mListRect;

    Entry mCurrent;             // what the editor holds
    LLSettingsSky::ptr_t mSky;
    LLSettingsWater::ptr_t mWater;
    LLSettingsDay::ptr_t mDay;
    Rights mRights;             // of a library item
    LLUUID mExpecting;          // inventory item whose asset is on the way

    // what was there before the first personal change, for Revert
    bool mTouched = false;      // either half
    bool mTouchedSky = false;
    bool mTouchedWater = false;
    bool mHadLocal = false;
    LLSettingsSky::ptr_t mOrigSky;
    LLSettingsWater::ptr_t mOrigWater;
    LLSettingsDay::ptr_t mOrigDay;

    bool mOpen = false;
    bool mReveal = false;       // scroll the list to what is chosen

    // the land a day cycle was taken from
    bool mLandRegion = false;
    S32 mLandParcel = -1;
    LLUUID mLandRegionId;
    LLSettingsDay::ptr_t mLandDay;

    LLSettingsDay::CycleTrack_t mTrackCopy;
    bool mCopyWater = false;

    bool mDirty = false;
    bool mPreviewing = false;   // ENV_EDIT is ours
    bool mComparing = false;
    S32 mCompareFrom = 0;
    bool mQuick = false;
    S32 mNowKind = K_SKY;
    S32 mTab = 0;
    F64 mNextCapture = 0.0;
    std::string mNote;

    // day cycle timeline
    S32 mTrack = 1;             // 0 is water, 1 ground, 2 to 4 the higher sky tracks
    F32 mFrame = -1.f;          // position of the chosen frame, below 0 for none
    F32 mTime = 0.5f;           // where the cursor is, 0 to 1
    bool mPlaying = false;
    F64 mPlayClock = 0.0;
    bool mFrameDrag = false;
    bool mScrub = false;
    LLSettingsSky::ptr_t mScratchSky;       // blended values between frames
    LLSettingsWater::ptr_t mScratchWater;
    const void* mEnvSky = nullptr;          // what the preview layer holds
    const void* mEnvWater = nullptr;
    LLRect mRail[5];
    std::vector<std::pair<S32, F32>> mDots; // track and position of each drawn frame

    // a library row pressed, and perhaps being dragged to the timeline
    S32 mPress = -1;
    S32 mPressX = 0;
    S32 mPressY = 0;
    bool mRowDrag = false;

    std::vector<Hit> mHits;
    std::vector<LLRect> mTracks;    // slider tracks, by slider
    S32 mDrag = -1;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;

    boost::signals2::scoped_connection mEnvConnection;
};

#endif  // LL_KVENVIRONMENT_H
