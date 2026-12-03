/**
 * @file llpanellogin.h
 * @brief Login username entry fields.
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

#ifndef LL_LLPANELLOGIN_H
#define LL_LLPANELLOGIN_H

#include "llpanel.h"
#include "llpointer.h"          // LLPointer<>
#include "llmediactrl.h"    // LLMediaCtrlObserver

class LLLineEditor;
class LLCheckBoxCtrl;
class LLComboBox;
class LLLayoutPanel;
class LLLayoutStack;
class LLTextBox;
class LLUIImage;
class LLPanelLoginListener;
class LLSLURL;
class LLCredential;

class LLPanelLogin:
    public LLPanel,
    public LLViewerMediaObserver
{
    LOG_CLASS(LLPanelLogin);
public:
    LLPanelLogin(const LLRect &rect,
                void (*callback)(S32 option, void* user_data),
                void *callback_data);
    ~LLPanelLogin();

    void draw();
    // [S24] lays the card and the web panel out again for the new size
    /*virtual*/ void reshape(S32 width, S32 height, bool called_from_parent = true);
    // [S24] the grid status and the notices under the card open the Grid Status window
    /*virtual*/ bool handleMouseDown(S32 x, S32 y, MASK mask);

    virtual void setFocus( bool b );

    static void show(const LLRect &rect,
        void (*callback)(S32 option, void* user_data),
        void* callback_data);
    static void reshapePanel();

    static void setCredentialFields(const std::string& username, const std::string& password);

    static void populateFields(LLPointer<LLCredential> credential, bool remember_user, bool remember_psswrd);
    static void resetFields();
    static void getFields(LLPointer<LLCredential>& credential, bool& remember_user, bool& remember_psswrd);

    static bool isCredentialSet() { return sCredentialSet; }

    static bool areCredentialFieldsDirty();
    static void setLocation(const LLSLURL& slurl);
    static void autologinToLocation(const LLSLURL& slurl);
    // [S24] outside link at the login screen: sets the destination only, never logs in
    static bool takeExternalLoginLocation(const std::string& url);

    /// Call when preferences that control visibility may have changed
    static void updateLocationSelectorsVisibility();

    static void closePanel();

    static void loadLoginPage();
    static void giveFocus();
    static void setAlwaysRefresh(bool refresh);

    // inherited from LLViewerMediaObserver
    /*virtual*/ void handleMediaEvent(LLPluginClassMedia* self, EMediaEvent event);
    static void updateServer();  // update the combo box, change the login page to the new server, clear the combo

    /// to be called from LLStartUp::setStartSLURL
    static void onUpdateStartSLURL(const LLSLURL& new_start_slurl);

    // called from prefs when initializing panel
    static bool getShowFavorites();

    // extract name from cred in a format apropriate for username field
    static std::string getUserName(LLPointer<LLCredential> &cred);

    void collapseGridPanel(bool collapse);

private:
    friend class LLPanelLoginListener;
    void addFavoritesToStartLocation();
    void onSelectServer();
    void onLocationSLURL();

    static void setFields(LLPointer<LLCredential> credential);

    static void onClickConnect(bool commit_fields = true);
    static void onClickVersion(void*);
    static void onClickForgotPassword(void*);
    static void onClickSignUp(void*);
    static void onUserNameTextEnty(void*);
    static void onUserListCommit(void*);
    static void onRememberUserCheck(void*);
    static void onRememberPasswordCheck(void*);
    static void onPassKey(LLLineEditor* caller, void* user_data);

    bool onUpdateNotification(const LLSD& notify);

private:
    std::unique_ptr<LLPanelLoginListener> mListener;
    LLTempBoundListener mAlertListener;

    void updateLoginButtons();
    void populateUserList(LLPointer<LLCredential> credential);

    void            (*mCallback)(S32 option, void *userdata);
    void*           mCallbackData;

    bool            mPasswordModified;
    bool            mShowFavorites;

    static LLPanelLogin* sInstance;
    static bool     sCapslockDidNotification;

    static bool sCredentialSet;

    unsigned int mUsernameLength;
    unsigned int mPasswordLength;
    unsigned int mLocationLength;

    LLTimer mForceRefreshTimer;
    bool mForceRefresh {false};

    bool mAlertNotif;
    LLButton* mLoginBtn;
    LLLayoutPanel* mGridPanel;
    LLLayoutStack* mLoginStack;

    LLMediaCtrl* mWebBrowser;

    // [S24] the drawn sign-in card and web frame. The XUI controls are the real ones: they are looked up once, placed by
    // layoutCard() whenever the panel's size or what it shows changes, and drawCard() paints the glass under them.
    void cacheControls();
    void layoutCard();
    void drawCard();
    LLRect panelRect(const LLView* view) const;
    // the music switch with a little room around it to click
    LLRect musicHitRect() const { return LLRect(mMusicRect.mLeft - 3, mMusicRect.mTop + 3, mMusicRect.mRight + 3, mMusicRect.mBottom - 3); }

    bool mControlsCached { false };
    bool mInLayout { false };       // placing a control must not start another layout
    LLLayoutStack* mMainStack { nullptr };
    LLLayoutStack* mUIStack { nullptr };
    LLLayoutPanel* mCenterStage { nullptr };
    LLLayoutPanel* mUIContainer { nullptr };
    LLLayoutPanel* mMiddleGutter { nullptr };
    LLLayoutPanel* mWebContainer { nullptr };
    LLLayoutPanel* mLoginPanel { nullptr };
    LLComboBox* mUsernameCombo { nullptr };
    LLLineEditor* mPasswordEdit { nullptr };
    LLCheckBoxCtrl* mRememberName { nullptr };
    LLCheckBoxCtrl* mRememberPassword { nullptr };
    LLTextBox* mLocationText { nullptr };
    LLComboBox* mLocationCombo { nullptr };
    LLTextBox* mGridText { nullptr };
    LLComboBox* mServerCombo { nullptr };
    LLTextBox* mForgotText { nullptr };
    LLButton* mSignBtn { nullptr };

    // what the last layout was made for
    bool mGridShown { false };
    bool mHelpShown { false };
    bool mWebShown { false };
    S32 mLoginLabelDark { -1 };     // -1 until the Log in label's colour has been chosen

    // in this panel's coordinates
    LLRect mCardRect;
    LLRect mBrandRect;
    LLRect mMusicRect;              // the login music switch (KVLoginMusic), in the card's top-right corner
    LLRect mWebFrame;
    LLRect mStripRect;              // under the card and the web frame for the live strip (KVLoginLive); empty when there is no room or nothing to show
    LLRect mNoticesRect;            // under the strip for the grid notices; empty unless the panel has height to spare
    S32 mNoticeRows { 0 };
    S32 mLiveLevel { -1 };          // KVLoginLive::level() the last layout was made for
    LLRect mUserLabelRect;
    LLRect mPassLabelRect;
    LLRect mUserField;
    LLRect mPassField;
    LLRect mLocationField;
    LLRect mServerField;
    LLRect mRememberNameRect;
    LLRect mRememberPasswordRect;
    LLRect mLoginRect;
    LLRect mSignRect;
    S32 mWebHeaderH { 0 };

    std::string mUserLabel;         // the fields' own (translated) labels, drawn above them
    std::string mPassLabel;
    std::string mWebTitle;          // the grid whose page is in the web frame
    std::string mVersionText;
};

#endif
