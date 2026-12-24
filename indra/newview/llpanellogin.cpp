/**
 * @file llpanellogin.cpp
 * @brief Login dialog and logo display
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

#include "llviewerprecompiledheaders.h"
#include "kvpalette.h"

#include "llpanellogin.h"
#include "kvloginbackdrop.h"
#include "kvloginlive.h"
#include "kvuidraw.h"
#include "lllayoutstack.h"

#include "indra_constants.h"        // for key and mask constants
#include "llfloaterreg.h"
#include "DXFont.h"
#include "llmd5.h"
#include "v4color.h"

#include "llappviewer.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llcommandhandler.h"       // for secondlife:///app/login/
#include "llcombobox.h"
#include "llviewercontrol.h"
#include "llfocusmgr.h"
#include "lllineeditor.h"
#include "llnotificationsutil.h"
#include "llnotifications.h"
#include "llsecapi.h"
#include "llstartup.h"
#include "lltextbox.h"
#include "llui.h"
#include "llframetimer.h"
#include "lluiconstants.h"
#include "llslurl.h"
#include "llversioninfo.h"
#include "llviewerhelp.h"
#include "llviewertexturelist.h"
#include "llviewermenu.h"           // for handle_preferences()
#include "llviewernetwork.h"
#include "llviewerwindow.h"         // to link into child list
#include "lluictrlfactory.h"
#include "llweb.h"
#include "llmediactrl.h"
#include "llrootview.h"

#include "llfloaterjoin.h"
#include "llfloatertos.h"
#include "lltrans.h"
#include "llpanelloginlistener.h"
#include "stringize.h"

#if LL_WINDOWS
#pragma warning(disable: 4355)      // 'this' used in initializer list
#endif  // LL_WINDOWS

#include "llsdserialize.h"

LLPanelLogin *LLPanelLogin::sInstance = NULL;
bool LLPanelLogin::sCapslockDidNotification = false;
bool LLPanelLogin::sCredentialSet = false;

// Helper functions

LLPointer<LLCredential> load_user_credentials(std::string &user_key)
{
    if (gSecAPIHandler->hasCredentialMap("login_list", LLGridManager::getInstance()->getGrid()))
    {
        // user_key should be of "name Resident" format
        return gSecAPIHandler->loadFromCredentialMap("login_list", LLGridManager::getInstance()->getGrid(), user_key);
    }
    else
    {
        // legacy (or legacy^2, since it also tries to load from settings)
        return gSecAPIHandler->loadCredential(LLGridManager::getInstance()->getGrid());
    }
}

class LLLoginLocationAutoHandler : public LLCommandHandler
{
public:
    // don't allow from external browsers
    LLLoginLocationAutoHandler() : LLCommandHandler("location_login", UNTRUSTED_BLOCK) { }
    bool handle(const LLSD& tokens, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web)
    {
        if (LLStartUp::getStartupState() < STATE_LOGIN_CLEANUP)
        {
            if ( tokens.size() == 0 || tokens.size() > 4 )
                return false;

            // unescape is important - uris with spaces are escaped in this code path
            // (e.g. space -> %20) and the code to log into a region doesn't support that.
            const std::string region = LLURI::unescape( tokens[0].asString() );

            // just region name as payload
            if ( tokens.size() == 1 )
            {
                // region name only - slurl will end up as center of region
                LLSLURL slurl(region);
                LLPanelLogin::autologinToLocation(slurl);
            }
            else
            // region name and x coord as payload
            if ( tokens.size() == 2 )
            {
                // invalid to only specify region and x coordinate
                // slurl code will revert to same as region only, so do this anyway
                LLSLURL slurl(region);
                LLPanelLogin::autologinToLocation(slurl);
            }
            else
            // region name and x/y coord as payload
            if ( tokens.size() == 3 )
            {
                // region and x/y specified - default z to 0
                F32 xpos;
                std::istringstream codec(tokens[1].asString());
                codec >> xpos;

                F32 ypos;
                codec.clear();
                codec.str(tokens[2].asString());
                codec >> ypos;

                const LLVector3 location(xpos, ypos, 0.0f);
                LLSLURL slurl(region, location);

                LLPanelLogin::autologinToLocation(slurl);
            }
            else
            // region name and x/y/z coord as payload
            if ( tokens.size() == 4 )
            {
                // region and x/y/z specified - ok
                F32 xpos;
                std::istringstream codec(tokens[1].asString());
                codec >> xpos;

                F32 ypos;
                codec.clear();
                codec.str(tokens[2].asString());
                codec >> ypos;

                F32 zpos;
                codec.clear();
                codec.str(tokens[3].asString());
                codec >> zpos;

                const LLVector3 location(xpos, ypos, zpos);
                LLSLURL slurl(region, location);

                LLPanelLogin::autologinToLocation(slurl);
            };
        }
        return true;
    }
};
LLLoginLocationAutoHandler gLoginLocationAutoHandler;

std::string getShortGridLabel(const std::string& slurl_grid)
{
    if (slurl_grid == MAINGRID)
    {
        return LLTrans::getString("AgniGridLabelShort");
    }
    if (slurl_grid == BETAGRID)
    {
        return LLTrans::getString("AditiGridLabelShort");
    }
    return LLGridManager::getInstance()->getGridLabel(slurl_grid);
}

//---------------------------------------------------------------------------
// Public methods
//---------------------------------------------------------------------------
LLPanelLogin::LLPanelLogin(const LLRect &rect,
                         void (*callback)(S32 option, void* user_data),
                         void *cb_data)
:   LLPanel(),
    mCallback(callback),
    mCallbackData(cb_data),
    mListener(std::make_unique<LLPanelLoginListener>(this)),
    mUsernameLength(0),
    mPasswordLength(0),
    mLocationLength(0),
    mShowFavorites(false),
    mAlertNotif(false)
{
    setBackgroundVisible(false);
    setBackgroundOpaque(true);

    mPasswordModified = false;

    sInstance = this;

    LLView* login_holder = gViewerWindow->getLoginPanelHolder();
    if (login_holder)
    {
        login_holder->addChild(this);
    }

        buildFromFile( "panel_login.xml");
    // [S24] looked up once, before the first layout
    cacheControls();
    reshape(rect.getWidth(), rect.getHeight());

    KVLoginBackdrop::attach();
    KVLoginLive::attach();
    KVLoginMusic::attach();

    LLLineEditor* password_edit(getChild<LLLineEditor>("password_edit"));
    password_edit->setKeystrokeCallback(onPassKey, this);
    // STEAM-14: When user presses Enter with this field in focus, initiate login
    password_edit->setCommitCallback(boost::bind(&LLPanelLogin::onClickConnect, false));

    childSetAction("connect_btn", onClickConnect, this);
    childSetAction("sign_btn", onClickSignUp, this);

    mLoginBtn = getChild<LLButton>("connect_btn");
    setDefaultBtn(mLoginBtn);

    // change z sort of clickable text to be behind buttons
    sendChildToBack(getChildView("forgot_password_text"));

    mLoginStack = getChild<LLLayoutStack>("login_stack");
    mGridPanel = getChild<LLLayoutPanel>("grid_panel");

    std::string current_grid = LLGridManager::getInstance()->getGrid();

        LLComboBox* favorites_combo = getChild<LLComboBox>("start_location_combo");
        updateLocationSelectorsVisibility(); // separate so that it can be called from preferences
        favorites_combo->setReturnCallback(boost::bind(&LLPanelLogin::onClickConnect, false));
        favorites_combo->setFocusLostCallback(boost::bind(&LLPanelLogin::onLocationSLURL, this));

        LLComboBox* server_choice_combo = getChild<LLComboBox>("server_combo");
        server_choice_combo->setCommitCallback(boost::bind(&LLPanelLogin::onSelectServer, this));

        // Load all of the grids, sorted, and then add a bar and the current grid at the top
        server_choice_combo->removeall();

        std::map<std::string, std::string> known_grids = LLGridManager::getInstance()->getKnownGrids();
        for (std::map<std::string, std::string>::iterator grid_choice = known_grids.begin();
            grid_choice != known_grids.end();
            grid_choice++)
        {
            if (!grid_choice->first.empty() && current_grid != grid_choice->first)
            {
                LL_DEBUGS("AppInit") << "adding " << grid_choice->first << LL_ENDL;
                server_choice_combo->add(getShortGridLabel(grid_choice->first), grid_choice->first);
            }
        }
        server_choice_combo->sortByName();

        LL_DEBUGS("AppInit") << "adding current " << current_grid << LL_ENDL;
        server_choice_combo->add(getShortGridLabel(current_grid),
            current_grid,
            ADD_TOP);
        server_choice_combo->selectFirstItem();

    LLSLURL start_slurl(LLStartUp::getStartSLURL());
    // The StartSLURL might have been set either by an explicit command-line
    // argument (CmdLineLoginLocation) or by default.
    // current_grid might have been set either by an explicit command-line
    // argument (CmdLineGridChoice) or by default.
    // If the grid specified by StartSLURL is the same as current_grid, the
    // distinction is moot.
    // If we have an explicit command-line SLURL, use that.
    // If we DON'T have an explicit command-line SLURL but we DO have an
    // explicit command-line grid, which is different from the default SLURL's
    // -- do NOT override the explicit command-line grid with the grid from
    // the default SLURL!
    bool force_grid{ start_slurl.getGrid() != current_grid &&
                     gSavedSettings.getString("CmdLineLoginLocation").empty() &&
                   ! gSavedSettings.getString("CmdLineGridChoice").empty() };
    if (!start_slurl.isSpatial())  // No start location via command line or NextLoginLocation
    {
        // no, so get the preference setting
        std::string defaultStartLocation = gSavedSettings.getString("LoginLocation");
        LL_INFOS("AppInit")<<"default LoginLocation '"<<defaultStartLocation<<"'"<<LL_ENDL;
        LLSLURL defaultStart(defaultStartLocation);
        if (defaultStart.isSpatial() && !force_grid)
        {
            LLStartUp::setStartSLURL(defaultStart);
        }
        else
        {
            LL_INFOS("AppInit") << (force_grid? "--grid specified" : "no valid LoginLocation")
                                << ", using home" << LL_ENDL;
            LLSLURL homeStart(LLSLURL::SIM_LOCATION_HOME);
            LLStartUp::setStartSLURL(homeStart);
        }
    }
    else if (! force_grid)
    {
        onUpdateStartSLURL(start_slurl); // updates grid if needed
    }

    std::string channel = LLVersionInfo::instance().getChannel();
    std::string version = stringize(LLVersionInfo::instance().getShortVersion(), " (",
                                    LLVersionInfo::instance().getBuild(), ')');
    mVersionText = version;

    LLTextBox* forgot_password_text = getChild<LLTextBox>("forgot_password_text");
    forgot_password_text->setClickedCallback(onClickForgotPassword, NULL);

    // get the web browser control
    mWebBrowser = getChild<LLMediaCtrl>("login_html");
    mWebBrowser->addObserver(this);

    loadLoginPage();

    LLComboBox* username_combo(getChild<LLComboBox>("username_combo"));
    username_combo->setTextChangedCallback(boost::bind(&LLPanelLogin::onUserNameTextEnty, this));
    // STEAM-14: When user presses Enter with this field in focus, initiate login
    username_combo->setCommitCallback(boost::bind(&LLPanelLogin::onUserListCommit, this));
    username_combo->setReturnCallback(boost::bind(&LLPanelLogin::onClickConnect, this));
    username_combo->setKeystrokeOnEsc(true);


    LLCheckBoxCtrl* remember_name = getChild<LLCheckBoxCtrl>("remember_name");
    remember_name->setCommitCallback(boost::bind(&LLPanelLogin::onRememberUserCheck, this));
    getChild<LLCheckBoxCtrl>("remember_password")->setCommitCallback(boost::bind(&LLPanelLogin::onRememberPasswordCheck, this));

    mAlertListener = LLNotifications::instance().getChannel("Alerts")->connectChanged([this](const LLSD& notify){ return onUpdateNotification(notify); });

    // [S24] the grid selector and the links are settled now
    layoutCard();
}

void LLPanelLogin::addFavoritesToStartLocation()
{
    // Clear the combo.
    LLComboBox* combo = getChild<LLComboBox>("start_location_combo");
    if (!combo) return;
    int num_items = combo->getItemCount();
    for (int i = num_items - 1; i > 1; i--)
    {
        combo->remove(i);
    }

    // Load favorites into the combo.
    std::string user_defined_name = getChild<LLComboBox>("username_combo")->getSimple();
    LLStringUtil::trim(user_defined_name);
    LLStringUtil::toLower(user_defined_name);
    std::string filename = gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "stored_favorites_" + LLGridManager::getInstance()->getGrid() + ".xml");
    std::string old_filename = gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "stored_favorites.xml");
    mUsernameLength = static_cast<unsigned int>(user_defined_name.length());
    updateLoginButtons();

    std::string::size_type index = user_defined_name.find_first_of(" ._");
    if (index != std::string::npos)
    {
        std::string username = user_defined_name.substr(0, index);
        std::string lastname = user_defined_name.substr(index+1);
        if (lastname == "resident")
        {
            user_defined_name = username;
        }
        else
        {
            user_defined_name = username + " " + lastname;
        }
    }

    LLSD fav_llsd;
    llifstream file;
    file.open(filename.c_str());
    if (!file.is_open())
    {
        file.open(old_filename.c_str());
        if (!file.is_open()) return;
    }
    LLSDSerialize::fromXML(fav_llsd, file);

    for (LLSD::map_const_iterator iter = fav_llsd.beginMap();
        iter != fav_llsd.endMap(); ++iter)
    {
        // The account name in stored_favorites.xml has Resident last name even if user has
        // a single word account name, so it can be compared case-insensitive with the
        // user defined "firstname lastname".
        S32 res = LLStringUtil::compareInsensitive(user_defined_name, iter->first);
        if (res != 0)
        {
            LL_DEBUGS() << "Skipping favorites for " << iter->first << LL_ENDL;
            continue;
        }

        combo->addSeparator();
        LL_DEBUGS() << "Loading favorites for " << iter->first << LL_ENDL;
        LLSD user_llsd = iter->second;
        bool update_password_setting = true;
        for (LLSD::array_const_iterator iter1 = user_llsd.beginArray();
            iter1 != user_llsd.endArray(); ++iter1)
        {
            if ((*iter1).has("save_password"))
            {
                bool save_password = (*iter1)["save_password"].asBoolean();
                gSavedSettings.setBOOL("RememberPassword", save_password);
                if (!save_password)
                {
                    mLoginBtn->setEnabled(false);
                }
                update_password_setting = false;
            }

            std::string label = (*iter1)["name"].asString();
            std::string value = (*iter1)["slurl"].asString();
            if(label != "" && value != "")
            {
                mShowFavorites = true;
                combo->add(label, value);
                if ( LLStartUp::getStartSLURL().getSLURLString() == value)
                {
                    combo->selectByValue(value);
                }
            }
        }
        if (update_password_setting)
        {
            gSavedSettings.setBOOL("UpdateRememberPasswordSetting", true);
        }
        break;
    }
    if (combo->getValue().asString().empty())
    {
        combo->selectFirstItem();
        // Value 'home' or 'last' should have been taken from NextLoginLocation
        // but NextLoginLocation was not set, so init it from combo explicitly
        onLocationSLURL();
    }
}

LLPanelLogin::~LLPanelLogin()
{
    LLPanelLogin::sInstance = NULL;

    // [S24] stops the backdrop and frees its target
    KVLoginBackdrop::detach();
    // [S24] no more live information is asked for
    KVLoginLive::detach();
    // [S24] the music fades out and is freed on its own
    KVLoginMusic::detach();

    // Controls having keyboard focus by default
    // must reset it on destroy. (EXT-2748)
    gFocusMgr.setDefaultKeyboardFocus(NULL);
}

// virtual
void LLPanelLogin::setFocus(bool b)
{
    if(b != hasFocus())
    {
        if(b)
        {
            giveFocus();
        }
        else
        {
            LLPanel::setFocus(b);
        }
    }
}

// static
void LLPanelLogin::giveFocus()
{
    if( sInstance )
    {
        // Grab focus and move cursor to first blank input field
        std::string username = sInstance->getChild<LLUICtrl>("username_combo")->getValue().asString();
        std::string pass = sInstance->getChild<LLUICtrl>("password_edit")->getValue().asString();

        bool have_username = !username.empty();
        bool have_pass = !pass.empty();

        LLLineEditor* edit = NULL;
        LLComboBox* combo = NULL;
        if (have_username && !have_pass)
        {
            // User saved his name but not his password.  Move
            // focus to password field.
            edit = sInstance->getChild<LLLineEditor>("password_edit");
        }
        else
        {
            // User doesn't have a name, so start there.
            combo = sInstance->getChild<LLComboBox>("username_combo");
        }

        if (edit)
        {
            edit->setFocus(true);
            edit->selectAll();
        }
        else if (combo)
        {
            combo->setFocus(true);
        }
    }
}

// static
void LLPanelLogin::show(const LLRect &rect,
                        void (*callback)(S32 option, void* user_data),
                        void* callback_data)
{
    if (!LLPanelLogin::sInstance)
    {
        new LLPanelLogin(rect, callback, callback_data);
    }

    if( !gFocusMgr.getKeyboardFocus() )
    {
        // Grab focus and move cursor to first enabled control
        sInstance->setFocus(true);
    }

    // Make sure that focus always goes here (and use the latest sInstance that was just created)
    gFocusMgr.setDefaultKeyboardFocus(sInstance);
}

//static
void LLPanelLogin::reshapePanel()
{
    if (sInstance)
    {
        LLRect rect = sInstance->getRect();
        sInstance->reshape(rect.getWidth(), rect.getHeight());
    }
}

//static
void LLPanelLogin::setCredentialFields(const std::string& username, const std::string& password)
{
    if (!sInstance)
        return;
    sInstance->getChild<LLComboBox>("username_combo")->setLabel(username);
    sInstance->mUsernameLength = static_cast<unsigned int>(username.length());
    sInstance->getChild<LLUICtrl>("password_edit")->setValue(password);
    sInstance->mPasswordLength = static_cast<unsigned int>(password.length());
    sInstance->mPasswordModified = true;
    sInstance->updateLoginButtons();

    sInstance->getChild<LLUICtrl>("remember_name")->setValue(true);
    LLUICtrl* remember_password = sInstance->getChild<LLUICtrl>("remember_password");
    remember_password->setValue(true);
    remember_password->setEnabled(true);
}

//static
void LLPanelLogin::populateFields(LLPointer<LLCredential> credential, bool remember_user, bool remember_psswrd)
{
    if (!sInstance)
    {
        LL_WARNS() << "Attempted fillFields with no login view shown" << LL_ENDL;
        return;
    }

    sInstance->getChild<LLUICtrl>("remember_name")->setValue(remember_user);
    LLUICtrl* remember_password = sInstance->getChild<LLUICtrl>("remember_password");
    remember_password->setValue(remember_user && remember_psswrd);
    remember_password->setEnabled(remember_user);
    sInstance->populateUserList(credential);
}

//static
void LLPanelLogin::resetFields()
{
    if (!sInstance)
    {
        // class not existing at this point might happen since this
        // function is used to reset list in case of changes by external sources
        return;
    }
        LLPointer<LLCredential> cred = gSecAPIHandler->loadCredential(LLGridManager::getInstance()->getGrid());
        sInstance->populateUserList(cred);
}

// static
void LLPanelLogin::setFields(LLPointer<LLCredential> credential)
{
    if (!sInstance)
    {
        LL_WARNS() << "Attempted fillFields with no login view shown" << LL_ENDL;
        return;
    }
    sCredentialSet = true;
    LL_INFOS("Credentials") << "Setting login fields to " << *credential << LL_ENDL;

    LLSD identifier = credential.notNull() ? credential->getIdentifier() : LLSD();

    if(identifier.has("type") && (std::string)identifier["type"] == "agent")
    {
        // not nessesary for panel_login.xml, needed for panel_login_first.xml
        std::string firstname = identifier["first_name"].asString();
        std::string lastname = identifier["last_name"].asString();
        std::string login_id = firstname;
        if (!lastname.empty() && lastname != "Resident" && lastname != "resident")
        {
            // support traditional First Last name SLURLs
            login_id += " ";
            login_id += lastname;
        }
        sInstance->getChild<LLComboBox>("username_combo")->setLabel(login_id);
        sInstance->mUsernameLength = static_cast<unsigned int>(login_id.length());
    }
    else if(identifier.has("type") && (std::string)identifier["type"] == "account")
    {
        std::string login_id = identifier["account_name"].asString();
        sInstance->getChild<LLComboBox>("username_combo")->setLabel(login_id);
        sInstance->mUsernameLength = static_cast<unsigned int>(login_id.length());
    }
    else
    {
        sInstance->getChild<LLComboBox>("username_combo")->setLabel(std::string());
        sInstance->mUsernameLength = 0;
    }

    sInstance->addFavoritesToStartLocation();
    // Populate password field with placeholder stars if authenticator exists
    // a filler to get some stars
    LLSD authenticator = credential.notNull() ? credential->getAuthenticator() : LLSD();
    LL_INFOS("Credentials") << "Setting authenticator field " << authenticator["type"].asString() << LL_ENDL;
    if(authenticator.isMap() &&
       authenticator.has("secret") &&
       (authenticator["secret"].asString().size() > 0))
    {

        // This is a MD5 hex digest of a password.
        // We don't actually use the password input field,
        // fill it with MAX_PASSWORD characters so we get a
        // nice row of asterisks.
        const std::string filler("123456789!123456");
        sInstance->getChild<LLUICtrl>("password_edit")->setValue(filler);
        sInstance->mPasswordLength = static_cast<unsigned int>(filler.length());
        sInstance->updateLoginButtons();
    }
    else
    {
        sInstance->getChild<LLUICtrl>("password_edit")->setValue(std::string());
        sInstance->mPasswordLength = 0;
    }
}

// static
void LLPanelLogin::getFields(LLPointer<LLCredential>& credential,
                             bool& remember_user,
                             bool& remember_psswrd)
{
    if (!sInstance)
    {
        LL_WARNS() << "Attempted getFields with no login view shown" << LL_ENDL;
        return;
    }

    LLSD identifier = LLSD::emptyMap();
    LLSD authenticator = LLSD::emptyMap();

    std::string username = sInstance->getChild<LLComboBox>("username_combo")->getSimple();
    std::string password = sInstance->getChild<LLUICtrl>("password_edit")->getValue().asString();
    LLStringUtil::trim(username);

    LL_INFOS("Credentials", "Authentication") << "retrieving username:" << username << LL_ENDL;
    // Determine if username is in "first last" format
    size_t separator_index = username.find_first_of(' ');
    {
        // Be lenient in terms of what separators we allow for two-word names
        // and allow legacy users to login with firstname.lastname
        separator_index = username.find_first_of(" ._");
        std::string first = username.substr(0, separator_index);
        std::string last;
        if (separator_index != username.npos)
        {
            last = username.substr(separator_index+1, username.npos);
            LLStringUtil::trim(last);
        }
        else
        {
            // ...on Linden grids, single username users as considered to have
            // last name "Resident"
            // *TODO: Make login.cgi support "account_name" like above
            last = "Resident";
        }

        if (last.find_first_of(' ') == last.npos)
        {
            LL_INFOS("Credentials", "Authentication") << "agent: " << username << LL_ENDL;
            // Check if username is in traditional "firstname lastname" format
            identifier["type"] = CRED_IDENTIFIER_TYPE_AGENT;
            identifier["first_name"] = first;
            identifier["last_name"] = last;

            if (LLPanelLogin::sInstance->mPasswordModified)
            {
                authenticator = LLSD::emptyMap();
                authenticator["type"] = CRED_AUTHENTICATOR_TYPE_HASH;
                authenticator["algorithm"] = "md5";
                LLMD5 pass((const U8 *)password.c_str());
                char md5pass[33];               /* Flawfinder: ignore */
                pass.hex_digest(md5pass);
                authenticator["secret"] = md5pass;
            }
            else
            {
                std::string key = first + "_" + last;
                LLStringUtil::toLower(key);
                credential = load_user_credentials(key);
                if (credential.notNull())
                {
                    authenticator = credential->getAuthenticator();
                }
            }
        }
    }
    credential = gSecAPIHandler->createCredential(LLGridManager::getInstance()->getGrid(), identifier, authenticator);

    remember_psswrd = sInstance->getChild<LLUICtrl>("remember_password")->getValue();
    remember_user = sInstance->getChild<LLUICtrl>("remember_name")->getValue();
}


// static
bool LLPanelLogin::areCredentialFieldsDirty()
{
    if (!sInstance)
    {
        LL_WARNS() << "Attempted getServer with no login view shown" << LL_ENDL;
    }
    else
    {
        LLComboBox* combo = sInstance->getChild<LLComboBox>("username_combo");
        if (combo && combo->getCurrentIndex() == -1 && !combo->getValue().asString().empty())
        {
            return true;
        }
        LLLineEditor* ctrl = sInstance->getChild<LLLineEditor>("password_edit");
        if(ctrl && ctrl->isDirty())
        {
            return true;
        }
    }
    return false;
}


// static
void LLPanelLogin::updateLocationSelectorsVisibility()
{
    if (sInstance)
    {
        bool show_server = gSavedSettings.getBOOL("ForceShowGrid");
        LLComboBox* server_combo = sInstance->getChild<LLComboBox>("server_combo");
        if ( server_combo )
        {
            server_combo->setVisible(show_server);
        }
        if (LLTextBox* grid_txt = sInstance->getChild<LLTextBox>("grid_text"))
        {
            grid_txt->setVisible(show_server);
        }
        sInstance->collapseGridPanel(!show_server);
    }
}

// static - called from LLStartUp::setStartSLURL
void LLPanelLogin::onUpdateStartSLURL(const LLSLURL& new_start_slurl)
{
    if (!sInstance) return;

    LL_DEBUGS("AppInit")<<new_start_slurl.asString()<<LL_ENDL;

    LLComboBox* location_combo = sInstance->getChild<LLComboBox>("start_location_combo");
    /*
     * Determine whether or not the new_start_slurl modifies the grid.
     *
     * Note that some forms that could be in the slurl are grid-agnostic.,
     * such as "home".  Other forms, such as
     * https://grid.example.com/region/Party%20Town/20/30/5
     * specify a particular grid; in those cases we want to change the grid
     * and the grid selector to match the new value.
     */
    enum LLSLURL::SLURL_TYPE new_slurl_type = new_start_slurl.getType();
    switch ( new_slurl_type )
    {
    case LLSLURL::LOCATION:
      {
        std::string slurl_grid = LLGridManager::getInstance()->getGrid(new_start_slurl.getGrid());
        if ( ! slurl_grid.empty() ) // is that a valid grid?
        {
            if ( slurl_grid != LLGridManager::getInstance()->getGrid() ) // new grid?
            {
                // the slurl changes the grid, so update everything to match
                LLGridManager::getInstance()->setGridChoice(slurl_grid);

                // update the grid selector to match the slurl
                LLComboBox* server_combo = sInstance->getChild<LLComboBox>("server_combo");
                std::string server_label(getShortGridLabel(slurl_grid));
                server_combo->setSimple(server_label);

                updateServer(); // to change the links and splash screen
            }
            if ( new_start_slurl.getLocationString().length() )
            {

                location_combo->setLabel(new_start_slurl.getLocationString());
                sInstance->mLocationLength = static_cast<unsigned int>(new_start_slurl.getLocationString().length());
                sInstance->updateLoginButtons();
            }
        }
        else
        {
            // the grid specified by the slurl is not known
            LLNotificationsUtil::add("InvalidLocationSLURL");
            LL_WARNS("AppInit")<<"invalid LoginLocation:"<<new_start_slurl.asString()<<LL_ENDL;
            location_combo->setTextEntry(LLStringUtil::null);
        }
      }
    break;

    case LLSLURL::HOME_LOCATION:
        //location_combo->setCurrentByIndex(0); // home location
        break;

    case LLSLURL::INVALID:
        // Only INVALID is genuinely an error here; LAST_LOCATION/EMPTY/APP/HELP fall through to
        // default and are normal on an ordinary launch, not errors.
        LL_WARNS("AppInit")<<"invalid login slurl, using home"<<LL_ENDL;
        //location_combo->setCurrentByIndex(0); // home location
        break;

    default:
        // LAST_LOCATION/EMPTY/APP/HELP - all legitimate, routine SLURL
        // types this combo box just doesn't special-case; falls back to
        // home silently, same as before, just without the misleading
        // "invalid" warning.
        //location_combo->setCurrentByIndex(0); // home location
        break;
    }
}

void LLPanelLogin::setLocation(const LLSLURL& slurl)
{
    LL_DEBUGS("AppInit")<<"setting Location "<<slurl.asString()<<LL_ENDL;
    LLStartUp::setStartSLURL(slurl); // calls onUpdateStartSLURL, above
}

// [S24] A web page's "Log in to Visit" sends app/location_login. From outside, that command stays
// blocked (it logs in by itself); at the login screen the destination alone is taken.
bool LLPanelLogin::takeExternalLoginLocation(const std::string& url)
{
    const LLSLURL link(url);
    if (!sInstance || LLStartUp::getStartupState() != STATE_LOGIN_WAIT
        || link.getType() != LLSLURL::APP || link.getAppCmd() != "location_login")
    {
        return false;
    }

    const LLSD path = link.getAppPath();
    if (path.size() < 1 || path.size() > 4)
    {
        return false;
    }
    const std::string region = LLURI::unescape(path[0].asString());
    if (region.empty())
    {
        return false;
    }

    LLVector3 position(128.f, 128.f, 0.f);
    for (S32 axis = 0; axis < 3 && axis + 1 < static_cast<S32>(path.size()); ++axis)
    {
        position.mV[axis] = static_cast<F32>(atof(path[axis + 1].asString().c_str()));
    }

    const LLSLURL destination(region, position);
    LLStartUp::setStartSLURL(destination);

    // one message at a time: a second press replaces the first
    LLNotifications::instance().cancelByName("LoginDestinationReceived");
    LLSD args;
    args["LOCATION"] = destination.getLocationString();
    LLNotificationsUtil::add("LoginDestinationReceived", args);
    return true;
}

void LLPanelLogin::autologinToLocation(const LLSLURL& slurl)
{
    LL_DEBUGS("AppInit")<<"automatically logging into Location "<<slurl.asString()<<LL_ENDL;
    LLStartUp::setStartSLURL(slurl); // calls onUpdateStartSLURL, above

    if ( LLPanelLogin::sInstance != NULL )
    {
        void* unused_parameter = 0;
        LLPanelLogin::sInstance->onClickConnect(unused_parameter);
    }
}


// static
void LLPanelLogin::closePanel()
{
    if (sInstance)
    {
        if (LLPanelLogin::sInstance->getParent())
        {
            LLPanelLogin::sInstance->getParent()->removeChild(LLPanelLogin::sInstance);
        }

        delete sInstance;
        sInstance = NULL;
    }
}

// static
void LLPanelLogin::setAlwaysRefresh(bool refresh)
{
    if (sInstance && LLStartUp::getStartupState() < STATE_LOGIN_CLEANUP)
    {
        if (sInstance->mWebBrowser)
        {
            sInstance->mWebBrowser->setAlwaysRefresh(refresh);
        }
    }
}



void LLPanelLogin::loadLoginPage()
{
    if (!sInstance) return;

    LLURI login_page = LLURI(LLGridManager::getInstance()->getLoginPage());
    LLSD params(login_page.queryMap());

    LL_DEBUGS("AppInit") << "login_page: " << login_page << LL_ENDL;

    // allow users (testers really) to specify a different login content URL
    std::string force_login_url = gSavedSettings.getString("ForceLoginURL");
    if ( force_login_url.length() > 0 )
    {
        login_page = LLURI(force_login_url);
    }

    // Language
    params["lang"] = LLUI::getLanguage();

    // First Login?
    if (gSavedSettings.getBOOL("FirstLoginThisInstall"))
    {
        params["firstlogin"] = "true"; // not bool: server expects string true
    }

    // Channel and Version
    params["version"] = stringize(LLVersionInfo::instance().getShortVersion(), " (",
                                  LLVersionInfo::instance().getBuild(), ')');
    params["channel"] = LLVersionInfo::instance().getChannel();

    // Grid
    params["grid"] = LLGridManager::getInstance()->getGridId();

    // add OS info
    params["os"] = LLOSInfo::instance().getOSStringSimple();

    // sourceid
    params["sourceid"] = gSavedSettings.getString("sourceid");

    // login page (web) content version
    params["login_content_version"] = gSavedSettings.getString("LoginContentVersion");

    // Make an LLURI with this augmented info
    std::string url = login_page.scheme().empty()? login_page.authority() : login_page.scheme() + "://" + login_page.authority();
    LLURI login_uri(LLURI::buildHTTP(url,
                                     login_page.path(),
                                     params));

    // [S24] the web frame's header names the grid whose page it shows
    sInstance->mWebTitle = LLGridManager::getInstance()->getGridLabel();
    // [S24] the live figures are the main grid's and are shown for no other
    KVLoginLive::setGrid(LLGridManager::getInstance()->getGrid());

    if (sInstance->mWebBrowser)
    {
        if (sInstance->mWebBrowser->getCurrentNavUrl() != login_uri.asString())
        {
            LL_DEBUGS("AppInit") << "loading:    " << login_uri << LL_ENDL;
            sInstance->mWebBrowser->navigateTo(login_uri.asString(), "text/html");
        }
    }
    else
    {
        LL_WARNS("AppInit") << "No web browser control for login panel" << LL_ENDL;
    }
}

void LLPanelLogin::handleMediaEvent(LLPluginClassMedia* self, EMediaEvent event)
{
    // #5607: Workaround for CEF black screen after resize
    constexpr F32 REFRESH_DELAY = 2.f;
    switch (event)
    {
        case MEDIA_EVENT_SIZE_CHANGED:
        {
            mForceRefreshTimer.reset();
            mForceRefreshTimer.setTimerExpirySec(REFRESH_DELAY);
            mForceRefresh = true;
            break;
        }
        default:
            break;
    }
}

//---------------------------------------------------------------------------
// Protected methods
//---------------------------------------------------------------------------
// static
void LLPanelLogin::onClickConnect(bool commit_fields)
{
    if (sInstance && sInstance->mCallback && !sInstance->mAlertNotif)
    {
        if (commit_fields)
        {
            // JC - Make sure the fields all get committed.
            sInstance->setFocus(false);
        }

        LLComboBox* combo = sInstance->getChild<LLComboBox>("server_combo");
        LLSD combo_val = combo->getSelectedValue();

        // the grid definitions may come from a user-supplied grids.xml, so they may not be good
        LL_DEBUGS("AppInit")<<"grid "<<combo_val.asString()<<LL_ENDL;
        try
        {
            LLGridManager::getInstance()->setGridChoice(combo_val.asString());
        }
        catch (LLInvalidGridName ex)
        {
            LLSD args;
            args["GRID"] = ex.name();
            LLNotificationsUtil::add("InvalidGrid", args);
            return;
        }

        // The start location SLURL has already been sent to LLStartUp::setStartSLURL

        std::string username = sInstance->getChild<LLUICtrl>("username_combo")->getValue().asString();
        std::string password = sInstance->getChild<LLUICtrl>("password_edit")->getValue().asString();

        if(username.empty())
        {
            // user must type in something into the username field
            LLNotificationsUtil::add("MustHaveAccountToLogIn");
        }
        else if(password.empty())
        {
            LLNotificationsUtil::add("MustEnterPasswordToLogIn");
        }
        else
        {
            sCredentialSet = false;
            LLPointer<LLCredential> cred;
            bool remember_1, remember_2;
            getFields(cred, remember_1, remember_2);
            std::string identifier_type;
            cred->identifierType(identifier_type);
            LLSD allowed_credential_types;
            LLGridManager::getInstance()->getLoginIdentifierTypes(allowed_credential_types);

            // check the typed in credential type against the credential types expected by the server.
            for(LLSD::array_iterator i = allowed_credential_types.beginArray();
                i != allowed_credential_types.endArray();
                i++)
            {

                if(i->asString() == identifier_type)
                {
                    // yay correct credential type
                    sInstance->mCallback(0, sInstance->mCallbackData);
                    return;
                }
            }

            // Right now, maingrid is the only thing that is picky about
            // credential format, as it doesn't yet allow account (single username)
            // format creds.  - Rox.  James, we wanna fix the message when we change
            // this.
            LLNotificationsUtil::add("InvalidCredentialFormat");
        }
    }
}

// static
void LLPanelLogin::onClickVersion(void*)
{
    LLFloaterReg::showInstance("sl_about");
}

//static
void LLPanelLogin::onClickForgotPassword(void*)
{
    if (sInstance )
    {
        LLWeb::loadURLExternal(sInstance->getString( "forgot_password_url" ));
    }
}

//static
void LLPanelLogin::onClickSignUp(void*)
{
    LLFloaterReg::showInstance("join");
}

// static
void LLPanelLogin::onUserNameTextEnty(void*)
{
    sInstance->mPasswordModified = true;
    sInstance->getChild<LLUICtrl>("password_edit")->setValue(std::string());
    sInstance->mPasswordLength = 0;
    sInstance->addFavoritesToStartLocation(); //will call updateLoginButtons()
}

// static
void LLPanelLogin::onUserListCommit(void*)
{
    if (sInstance)
    {
        LLComboBox* username_combo(sInstance->getChild<LLComboBox>("username_combo"));
        static S32 ind = -1;
        if (ind != username_combo->getCurrentIndex())
        {
            std::string user_key = username_combo->getSelectedValue();
            LLPointer<LLCredential> cred = gSecAPIHandler->loadFromCredentialMap("login_list", LLGridManager::getInstance()->getGrid(), user_key);
            setFields(cred);
            sInstance->mPasswordModified = false;
        }
        else
        {
           std::string pass = sInstance->getChild<LLUICtrl>("password_edit")->getValue().asString();
           if (pass.empty())
           {
               sInstance->giveFocus();
           }
           else
           {
               onClickConnect();
           }
        }
    }
}

// static
void LLPanelLogin::onRememberUserCheck(void*)
{
    if (sInstance)
    {
        LLCheckBoxCtrl* remember_name(sInstance->getChild<LLCheckBoxCtrl>("remember_name"));
        LLCheckBoxCtrl* remember_psswrd(sInstance->getChild<LLCheckBoxCtrl>("remember_password"));
        LLComboBox* user_combo(sInstance->getChild<LLComboBox>("username_combo"));

        bool remember = remember_name->getValue().asBoolean();
        if (user_combo->getCurrentIndex() != -1
            && !remember)
        {
            remember = true;
            remember_name->setValue(true);
            LLNotificationsUtil::add("LoginCantRemoveUsername");
        }
        if (!remember)
        {
            remember_psswrd->setValue(false);
        }
        remember_psswrd->setEnabled(remember);
    }
}

void LLPanelLogin::onRememberPasswordCheck(void*)
{
    if (sInstance)
    {
        gSavedSettings.setBOOL("UpdateRememberPasswordSetting", true);

        LLPointer<LLCredential> cred;
        bool remember_user, remember_password;
        getFields(cred, remember_user, remember_password);

        std::string grid(LLGridManager::getInstance()->getGridId());
        std::string user_id(cred->userID());
    }
}

// static
void LLPanelLogin::onPassKey(LLLineEditor* caller, void* user_data)
{
    LLPanelLogin *self = (LLPanelLogin *)user_data;
    self->mPasswordModified = true;
    if (gKeyboard->getKeyDown(KEY_CAPSLOCK) && !sCapslockDidNotification)
    {
        // *TODO: use another way to notify user about enabled caps lock, see EXT-6858
        sCapslockDidNotification = true;
    }

    LLLineEditor* password_edit(self->getChild<LLLineEditor>("password_edit"));
    self->mPasswordLength = static_cast<unsigned int>(password_edit->getText().length());
    self->updateLoginButtons();
}


void LLPanelLogin::updateServer()
{
    if (sInstance)
    {
        try
        {
            // if they've selected another grid, we should load the credentials
            // for that grid and set them to the UI. But if there were any modifications to
            // fields, modifications should carry over.
            // Not sure if it should carry over password but it worked like this before login changes
            // Example: you started typing in and found that your are under wrong grid,
            // you switch yet don't lose anything
            if (sInstance->areCredentialFieldsDirty())
            {
                // save modified creds
                LLComboBox* user_combo = sInstance->getChild<LLComboBox>("username_combo");
                LLLineEditor* pswd_edit = sInstance->getChild<LLLineEditor>("password_edit");
                std::string username = user_combo->getSimple();
                LLStringUtil::trim(username);
                std::string password = pswd_edit->getValue().asString();

                // populate dropbox and setFields
                // Note: following call is related to initializeLoginInfo()
                LLPointer<LLCredential> credential = gSecAPIHandler->loadCredential(LLGridManager::getInstance()->getGrid());
                sInstance->populateUserList(credential);

                // restore creds
                user_combo->setTextEntry(username);
                pswd_edit->setValue(password);
                sInstance->mUsernameLength = static_cast<unsigned int>(username.length());
                sInstance->mPasswordLength = static_cast<unsigned int>(password.length());
            }
            else
            {
                // populate dropbox and setFields
                // Note: following call is related to initializeLoginInfo()
                LLPointer<LLCredential> credential = gSecAPIHandler->loadCredential(LLGridManager::getInstance()->getGrid());
                sInstance->populateUserList(credential);
            }

            // update the login panel links
            bool system_grid = LLGridManager::getInstance()->isSystemGrid();

            // Want to vanish not only create_new_account_btn, but also the
            // title text over it, so turn on/off the whole layout_panel element.
            sInstance->getChild<LLLayoutPanel>("links")->setVisible(system_grid);
            sInstance->getChildView("forgot_password_text")->setVisible(system_grid);

            // grid changed so show new splash screen (possibly)
            loadLoginPage();
        }
        catch (LLInvalidGridName ex)
        {
            LL_WARNS("AppInit")<<"server '"<<ex.name()<<"' selection failed"<<LL_ENDL;
            LLSD args;
            args["GRID"] = ex.name();
            LLNotificationsUtil::add("InvalidGrid", args);
            return;
        }
    }
}

void LLPanelLogin::updateLoginButtons()
{
    mLoginBtn->setEnabled(mUsernameLength != 0 && mPasswordLength != 0 && !mAlertNotif);

        LLComboBox* user_combo = getChild<LLComboBox>("username_combo");
        LLCheckBoxCtrl* remember_name = getChild<LLCheckBoxCtrl>("remember_name");
        if (user_combo->getCurrentIndex() != -1)
        {
            remember_name->setValue(true);
            LLCheckBoxCtrl* remember_pass = getChild<LLCheckBoxCtrl>("remember_password");
            remember_pass->setEnabled(true);
    }
}

void LLPanelLogin::populateUserList(LLPointer<LLCredential> credential)
{
    LLComboBox* user_combo = getChild<LLComboBox>("username_combo");
    user_combo->removeall();
    user_combo->clear();
    user_combo->setValue(std::string());
    getChild<LLUICtrl>("password_edit")->setValue(std::string());
    mUsernameLength = 0;
    mPasswordLength = 0;

    if (gSecAPIHandler->hasCredentialMap("login_list", LLGridManager::getInstance()->getGrid()))
    {
        LLSecAPIHandler::credential_map_t credencials;
        gSecAPIHandler->loadCredentialMap("login_list", LLGridManager::getInstance()->getGrid(), credencials);

        LLSecAPIHandler::credential_map_t::iterator cr_iter = credencials.begin();
        LLSecAPIHandler::credential_map_t::iterator cr_end = credencials.end();
        while (cr_iter != cr_end)
        {
            if (cr_iter->second.notNull()) // basic safety in case of future changes
            {
                // cr_iter->first == user_id , to be able to be find it in case we select it
                user_combo->add(LLPanelLogin::getUserName(cr_iter->second), cr_iter->first, ADD_BOTTOM, true);
            }
            cr_iter++;
        }

        if (credential.isNull() || !user_combo->setSelectedByValue(LLSD(credential->userID()), true))
        {
            // selection failed, fields will be mepty
            updateLoginButtons();
        }
        else
        {
            setFields(credential);
        }
    }
    else
    {
        if (credential.notNull())
        {
            const LLSD &ident = credential->getIdentifier();
            if (ident.isMap() && ident.has("type"))
            {
                // this llsd might hold invalid credencial (failed login), so
                // do not add to the list, just set field.
                setFields(credential);
            }
            else
            {
                updateLoginButtons();
            }
        }
        else
        {
            updateLoginButtons();
        }
    }
}


void LLPanelLogin::onSelectServer()
{
    // The user twiddled with the grid choice ui.
    // The user interacted with the grid selection UI � apply the chosen value
    LLComboBox* server_combo = getChild<LLComboBox>("server_combo");
    LLSD server_combo_val = server_combo->getSelectedValue();
    LL_INFOS("AppInit") << "grid "<<server_combo_val.asString()<< LL_ENDL;
    LLGridManager::getInstance()->setGridChoice(server_combo_val.asString());
    addFavoritesToStartLocation();

    /*
     * Determine whether or not the value in the start_location_combo makes sense
     * with the new grid value.
     *
     * Note that some forms that could be in the location combo are grid-agnostic,
     * such as "MyRegion/128/128/0".  There could be regions with that name on any
     * number of grids, so leave them alone.  Other forms, such as
     * https://grid.example.com/region/Party%20Town/20/30/5 specify a particular
     * grid; in those cases we want to clear the location.
     */
    LLComboBox* location_combo = getChild<LLComboBox>("start_location_combo");
    S32 index = location_combo->getCurrentIndex();
    switch (index)
    {
    case 0: // last location
        LLStartUp::setStartSLURL(LLSLURL(LLSLURL::SIM_LOCATION_LAST));
        break;
    case 1: // home location
        LLStartUp::setStartSLURL(LLSLURL(LLSLURL::SIM_LOCATION_HOME));
        break;

    default:
        {
            std::string location = location_combo->getValue().asString();
            LLSLURL slurl(location); // generata a slurl from the location combo contents
            if (location.empty()
                || (slurl.getType() == LLSLURL::LOCATION
                    && slurl.getGrid() != LLGridManager::getInstance()->getGrid())
                   )
            {
                // the grid specified by the location is not this one, so clear the combo
                location_combo->setCurrentByIndex(0); // last location on the new grid
                onLocationSLURL();
            }
        }
        break;
    }

    updateServer();
}

void LLPanelLogin::onLocationSLURL()
{
    LLComboBox* location_combo = getChild<LLComboBox>("start_location_combo");
    std::string location = location_combo->getValue().asString();
    LL_DEBUGS("AppInit")<<location<<LL_ENDL;

    LLStartUp::setStartSLURL(location); // calls onUpdateStartSLURL, above
}

// static
bool LLPanelLogin::getShowFavorites()
{
    return gSavedPerAccountSettings.getBOOL("ShowFavoritesOnLogin");
}

// static
std::string LLPanelLogin::getUserName(LLPointer<LLCredential> &cred)
{
    if (cred.isNull())
    {
        return "unknown";
    }
    const LLSD &ident = cred->getIdentifier();

    if (!ident.isMap())
    {
        return "unknown";
    }
    else if ((std::string)ident["type"] == "agent")
    {
        std::string second_name = ident["last_name"];
        if (second_name == "resident" || second_name == "Resident")
        {
            return (std::string)ident["first_name"];
        }
        return (std::string)ident["first_name"] + " " + (std::string)ident["last_name"];
    }
    else if ((std::string)ident["type"] == "account")
    {
        return LLCacheName::cleanFullName((std::string)ident["account_name"]);
    }

    return "unknown";
}

bool LLPanelLogin::onUpdateNotification(const LLSD& notify)
{
    // disable Login button while alert notification is displayed
    LLNotificationPtr notifyp = LLNotifications::instance().find(notify["id"].asUUID());
    if (notifyp && notifyp->getName() == "PromptOptionalUpdate")
    {
        std::string sigtype = notify["sigtype"].asString();
        if (sigtype == "add")
        {
            mAlertNotif = true;
        }
        else if (sigtype == "delete")
        {
            mAlertNotif = false;
        }
        updateLoginButtons();
    }
    return false;
}

void LLPanelLogin::collapseGridPanel(bool collapse)
{
    if (mGridPanel->isCollapsed() == collapse)
    {
        return;
    }
    mLoginStack->collapsePanel(mGridPanel, collapse);
    mLoginStack->updateLayout();
}

// +--------------------------------------------------------------------------+
// | [S24] SIGN-IN CARD                                                       |
// |                                                                          |
// | The card, the field and button grounds and the web frame are drawn here, |
// | under the XUI controls, which keep their names, callbacks and tab order  |
// | and are only placed. Two forms: a tall card beside the web page, and a   |
// | two-column card for short panels. Sizes are in UI units, so the whole    |
// | layout follows the UI scale.                                             |
// +--------------------------------------------------------------------------+

namespace
{
    const kvtheme::Themed kCardGlass(0.043f, 0.071f, 0.110f, 1.f);
    const LLColor4& kCardText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kCardDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4 kCardEdge(0.59f, 0.71f, 0.90f, 1.f);
    constexpr F32 kCardAlpha = 0.70f;       // enough of the sky shows through, and the words stay readable over it

    constexpr S32 kGap = 18;                // between the card and the web frame: the width of middle_gutter
    constexpr S32 kFieldH = 28;
    constexpr S32 kCheckH = 24;
    constexpr S32 kLoginH = 36;
    constexpr S32 kSignH = 30;
    constexpr S32 kGridGap = 12;            // above the grid selector's label
    constexpr S32 kPadTall = 24;            // the tall card
    constexpr S32 kBrandTall = 44;
    constexpr S32 kPadWide = 20;            // the two-column card
    constexpr S32 kBrandWide = 36;
    constexpr S32 kWebMinW = 240;           // a narrower web frame is not shown
    constexpr S32 kWebMaxW = 960;           // on wide screens the card and the web frame are centred, not stretched
    constexpr S32 kBlockMaxH = 720;
    constexpr S32 kNoticesMinW = 560;       // the notices panel is not shown under a narrower block
    constexpr S32 kMusicSize = 14;          // the music switch; with its 4 above it stays inside the smaller padding (20)

    // the music switch: a speaker, with two waves when on and a cross when off
    void cardSpeaker(const LLRect& r, bool on, const LLColor4& color)
    {
        const F32 L = (F32)r.mLeft;
        const F32 cy = (F32)(r.mTop + r.mBottom) * 0.5f;
        const F32 s = (F32)r.getWidth();
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4fv(color.mV);
        // the box and the cone
        gDX.vertex2f(L + s * 0.05f, cy + s * 0.16f); gDX.vertex2f(L + s * 0.05f, cy - s * 0.16f); gDX.vertex2f(L + s * 0.28f, cy - s * 0.16f);
        gDX.vertex2f(L + s * 0.05f, cy + s * 0.16f); gDX.vertex2f(L + s * 0.28f, cy - s * 0.16f); gDX.vertex2f(L + s * 0.28f, cy + s * 0.16f);
        gDX.vertex2f(L + s * 0.28f, cy + s * 0.16f); gDX.vertex2f(L + s * 0.28f, cy - s * 0.16f); gDX.vertex2f(L + s * 0.52f, cy - s * 0.42f);
        gDX.vertex2f(L + s * 0.28f, cy + s * 0.16f); gDX.vertex2f(L + s * 0.52f, cy - s * 0.42f); gDX.vertex2f(L + s * 0.52f, cy + s * 0.42f);
        gDX.end();

        std::vector<LLVector2> line;
        if (on)
        {
            for (const F32 radius : { 0.22f, 0.40f })
            {
                line.clear();
                for (int i = -4; i <= 4; ++i)
                {
                    const F32 a = 0.17f * (F32)i;
                    line.push_back(LLVector2(L + s * 0.52f + std::cos(a) * s * radius, cy + std::sin(a) * s * radius));
                }
                kvui::ribbon(line, 0.75f, color);
            }
        }
        else
        {
            line.push_back(LLVector2(L + s * 0.64f, cy + s * 0.22f));
            line.push_back(LLVector2(L + s * 0.98f, cy - s * 0.22f));
            kvui::ribbon(line, 0.75f, color);
            line.clear();
            line.push_back(LLVector2(L + s * 0.64f, cy - s * 0.22f));
            line.push_back(LLVector2(L + s * 0.98f, cy + s * 0.22f));
            kvui::ribbon(line, 0.75f, color);
        }
    }

    void cardField(const LLRect& r, bool focus, bool hover, const LLColor4& accent)
    {
        dx_rect_2d(r, LLColor4(0.f, 0.f, 0.f, 0.38f), true);
        dx_rect_2d(r, focus ? kvui::withAlpha(accent, 0.95f) : kvui::withAlpha(kCardEdge, hover ? 0.45f : 0.22f), false);
    }

    // the mark of a drop-down list at the right of a field
    void cardChevron(const LLRect& r, const LLColor4& color)
    {
        const F32 cx = (F32)r.mRight - 14.f;
        const F32 cy = (F32)(r.mTop + r.mBottom) * 0.5f;
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4fv(color.mV);
        gDX.vertex2f(cx - 4.f, cy + 2.f);
        gDX.vertex2f(cx, cy - 3.f);
        gDX.vertex2f(cx + 4.f, cy + 2.f);
        gDX.end();
    }

    void cardFocusRing(const LLRect& r, S32 cut)
    {
        kvui::outlineChamfer(LLRect(r.mLeft - 2, r.mTop + 2, r.mRight + 2, r.mBottom - 2), cut, LLColor4(1.f, 1.f, 1.f, 0.80f));
    }
}

// [S24] every control the layout places or the drawing reads, looked up once
void LLPanelLogin::cacheControls()
{
    mMainStack = getChild<LLLayoutStack>("main_stack");
    mUIStack = getChild<LLLayoutStack>("ui_stack");
    mLoginStack = getChild<LLLayoutStack>("login_stack");
    mCenterStage = getChild<LLLayoutPanel>("center_stage");
    mUIContainer = getChild<LLLayoutPanel>("ui_container");
    mMiddleGutter = getChild<LLLayoutPanel>("middle_gutter");
    mWebContainer = getChild<LLLayoutPanel>("web_container");
    mGridPanel = getChild<LLLayoutPanel>("grid_panel");
    mLoginPanel = getChild<LLLayoutPanel>("login_panel");
    mUsernameCombo = getChild<LLComboBox>("username_combo");
    mPasswordEdit = getChild<LLLineEditor>("password_edit");
    mRememberName = getChild<LLCheckBoxCtrl>("remember_name");
    mRememberPassword = getChild<LLCheckBoxCtrl>("remember_password");
    mLocationText = getChild<LLTextBox>("location_text");
    mLocationCombo = getChild<LLComboBox>("start_location_combo");
    mGridText = getChild<LLTextBox>("grid_text");
    mServerCombo = getChild<LLComboBox>("server_combo");
    mForgotText = getChild<LLTextBox>("forgot_password_text");
    mLoginBtn = getChild<LLButton>("connect_btn");
    mSignBtn = getChild<LLButton>("sign_btn");
    mWebBrowser = getChild<LLMediaCtrl>("login_html");

    // the username and password fields' own labels move from inside the fields to above them
    if (LLLineEditor* entry = mUsernameCombo->findChild<LLLineEditor>("Combo Text Entry"))
    {
        mUserLabel = entry->getLabel();
        entry->setLabel(LLStringExplicit(std::string()));
    }
    mPassLabel = mPasswordEdit->getLabel();
    mPasswordEdit->setLabel(LLStringExplicit(std::string()));

    mLocationText->setColor(kCardDim);
    mGridText->setColor(kCardDim);

    mControlsCached = true;
}

// [S24] a view's rectangle in this panel's coordinates
LLRect LLPanelLogin::panelRect(const LLView* view) const
{
    LLRect r;
    view->localRectToOtherView(view->getLocalRect(), &r, this);
    return r;
}

void LLPanelLogin::reshape(S32 width, S32 height, bool called_from_parent)
{
    LLPanel::reshape(width, height, called_from_parent);
    layoutCard();
}

// [S24] sizes the card and the web frame for the panel as it is now and places every control. Runs when the panel is
// reshaped (window size, UI scale) and when the grid selector or the help link appears or goes: never per frame.
void LLPanelLogin::layoutCard()
{
    if (!mControlsCached || mInLayout)
    {
        return;
    }
    const S32 W = getRect().getWidth();
    const S32 H = getRect().getHeight();
    if (W <= 0 || H <= 0)
    {
        return;
    }
    mInLayout = true;

    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* med = DXFont::getFontSansSerifMedium();
    const S32 lh = llmax(sm->getLineHeight(), 10);
    const S32 label_h = lh + 5;                     // a label and the space under it
    const S32 block = label_h + kFieldH;            // a label and its field
    const S32 check = 3 + kCheckH;                  // a check box under a field
    const S32 help_h = llmax(med->getLineHeight(), 12) + 2;
    const S32 grid_h = kGridGap + block;

    const bool grid = !mGridPanel->isCollapsed();
    const bool help = mForgotText->getVisible();
    mGridShown = grid;
    mHelpShown = help;

    // the widest words set the column: translations run longer than the English
    S32 words_w = llmax(med->getWidth(mRememberName->getLabel()), med->getWidth(mRememberPassword->getLabel())) + 32;
    words_w = llmax(words_w, med->getWidth(mForgotText->getText()) + 8);

    // tall card: everything in one column, the help link and Create account at its foot
    const S32 fw_tall = llclamp(words_w, 252, 340);
    const S32 cw_tall = fw_tall + 2 * kPadTall;
    const S32 foot_tall = (help ? help_h + 10 : 0) + kSignH;
    const S32 login_tall = 20 + kLoginH + 16 + foot_tall;
    const S32 tall_h = kPadTall + kBrandTall + 18 + block + check + 10 + block + check + 12 + block
                     + (grid ? grid_h : 0) + login_tall + kPadTall;

    // two-column card: name and password on the left; start location, grid and the buttons on the right
    const S32 fw_wide = llclamp(words_w, 220, 300);
    const S32 cw_wide = 2 * fw_wide + 3 * kPadWide;
    const S32 login_wide = 14 + kLoginH + 8 + (help ? help_h + 6 : 0) + kSignH;
    const S32 left_h = block + check + 8 + block + check;
    const S32 right_h = block + (grid ? grid_h : 0) + login_wide;
    const S32 wide_h = kPadWide + kBrandWide + 12 + llmax(left_h, right_h) + kPadWide;

    // the tall card when it fits with the strip under it, the two-column card when the panel is short; the strip's
    // room is the first thing given up, the margin the last
    S32 margin = llclamp(llmin(W, H) / 36, 12, 32);
    const S32 strip_h = 2 * lh + 26;
    // no room is kept for a strip that has nothing to show (switched off, another grid)
    const S32 live = KVLoginLive::level();
    mLiveLevel = live;
    auto fits = [&](S32 w, S32 h, bool with_strip)
    {
        return W >= w + 2 * margin && H >= h + 2 * margin + (with_strip && live > 0 ? kGap + strip_h : 0);
    };
    bool wide = false;
    bool strip = true;
    if (fits(cw_tall, tall_h, true))
    {
    }
    else if (fits(cw_wide, wide_h, true))
    {
        wide = true;
    }
    else if (fits(cw_tall, tall_h, false))
    {
        strip = false;
    }
    else if (fits(cw_wide, wide_h, false))
    {
        wide = true;
        strip = false;
    }
    else
    {
        // smaller than either card: whichever loses least
        strip = false;
        margin = 4;
        wide = W >= cw_wide + 2 * margin && H < tall_h + 2 * margin;
    }
    strip = strip && live > 0;

    const S32 cw = wide ? cw_wide : cw_tall;
    const S32 fw = wide ? fw_wide : fw_tall;
    const S32 natural_h = wide ? wide_h : tall_h;
    const S32 web_room = W - 2 * margin - cw - kGap;
    const bool web = web_room >= kWebMinW;
    const S32 web_w = web ? llmin(web_room, kWebMaxW) : 0;
    const S32 block_w = cw + (web ? kGap + web_w : 0);

    // the grid notices go under the strip only where the block is already as tall as it gets and the panel still has
    // height to spare for three rows or more: large displays, never a laptop
    const S32 notice_head_h = lh + 14;
    const S32 notice_row_h = lh + 10;
    S32 notice_rows = 0;
    if (strip && live >= 2 && block_w >= kNoticesMinW)
    {
        const S32 spare = H - 2 * margin - (kGap + strip_h) - llmax(natural_h, kBlockMaxH) - kGap - notice_head_h - 6;
        if (spare >= 3 * notice_row_h)
        {
            notice_rows = llmin(5, spare / notice_row_h);
        }
    }
    const S32 notices_h = notice_rows > 0 ? notice_head_h + notice_rows * notice_row_h + 6 : 0;
    const S32 below = strip ? kGap + strip_h + (notice_rows > 0 ? kGap + notices_h : 0) : 0;
    const S32 block_h = llclamp(H - 2 * margin - below, natural_h, llmax(natural_h, kBlockMaxH));
    const S32 top = llmin(H - margin, (H + block_h + below) / 2);
    const S32 bottom = top - block_h;
    mWebShown = web;

    // the stacks centre the block and set the columns; rows are placed below
    if (mMiddleGutter->getVisible() != web)
    {
        mMiddleGutter->setVisible(web);
    }
    if (mWebContainer->getVisible() != web)
    {
        mWebContainer->setVisible(web);
    }
    mCenterStage->reshape(block_w, mCenterStage->getRect().getHeight());
    mMainStack->updateLayout();
    mUIContainer->reshape(cw, mUIContainer->getRect().getHeight());
    if (web)
    {
        mWebContainer->reshape(web_w, mWebContainer->getRect().getHeight());
    }
    mUIStack->updateLayout();

    // the card's column in this panel's coordinates
    S32 ox = 0;
    S32 oy = 0;
    mUIContainer->localPointToOtherView(0, 0, &ox, &oy, this);
    auto place = [&](LLView* view, LLRect r)
    {
        r.translate(-ox, -oy);
        view->setShape(r);
    };

    mCardRect = LLRect(ox, top, ox + cw, bottom);
    // the music switch sits in the card's top-right corner, inside the padding above the wordmark in both forms
    mMusicRect = LLRect(ox + cw - 6 - kMusicSize, top - 4, ox + cw - 6, top - 4 - kMusicSize);

    S32 stack_left = 0;
    S32 stack_top = 0;
    S32 login_h = 0;
    if (!wide)
    {
        const S32 x = ox + kPadTall;
        S32 y = top - kPadTall;
        mBrandRect = LLRect(x, y, x + fw, y - kBrandTall);
        y -= kBrandTall + 18;
        mUserLabelRect = LLRect(x, y, x + fw, y - lh);
        place(mUsernameCombo, LLRect(x, y - label_h, x + fw, y - block));
        y -= block;
        place(mRememberName, LLRect(x, y - 3, x + fw, y - check));
        y -= check + 10;
        mPassLabelRect = LLRect(x, y, x + fw, y - lh);
        place(mPasswordEdit, LLRect(x, y - label_h, x + fw, y - block));
        y -= block;
        place(mRememberPassword, LLRect(x, y - 3, x + fw, y - check));
        y -= check + 12;
        place(mLocationText, LLRect(x, y, x + fw, y - lh - 2));
        place(mLocationCombo, LLRect(x, y - label_h, x + fw, y - block));
        y -= block;
        stack_left = x;
        stack_top = y;
        // whatever height the card has to spare goes between Log in and the foot
        login_h = llmax(login_tall, y - (grid ? grid_h : 0) - (bottom + kPadTall));
    }
    else
    {
        const S32 x = ox + kPadWide;
        const S32 x2 = x + fw + kPadWide;
        S32 y = top - (block_h - wide_h) / 2 - kPadWide;
        mBrandRect = LLRect(x, y, ox + cw - kPadWide, y - kBrandWide);
        y -= kBrandWide + 12;
        S32 yl = y;
        mUserLabelRect = LLRect(x, yl, x + fw, yl - lh);
        place(mUsernameCombo, LLRect(x, yl - label_h, x + fw, yl - block));
        yl -= block;
        place(mRememberName, LLRect(x, yl - 3, x + fw, yl - check));
        yl -= check + 8;
        mPassLabelRect = LLRect(x, yl, x + fw, yl - lh);
        place(mPasswordEdit, LLRect(x, yl - label_h, x + fw, yl - block));
        yl -= block;
        place(mRememberPassword, LLRect(x, yl - 3, x + fw, yl - check));
        place(mLocationText, LLRect(x2, y, x2 + fw, y - lh - 2));
        place(mLocationCombo, LLRect(x2, y - label_h, x2 + fw, y - block));
        stack_left = x2;
        stack_top = y - block;
        login_h = login_wide;
    }

    // the grid selector and the buttons stay in their own stack, which closes the grid's row when it is hidden
    const S32 foot_gap = wide ? 6 : 10;
    place(mLoginStack, LLRect(stack_left, stack_top, stack_left + fw, stack_top - (grid ? grid_h : 0) - login_h));
    mGridPanel->reshape(fw, grid_h);
    mLoginPanel->reshape(fw, login_h);
    mLoginStack->updateLayout();
    mGridText->setShape(LLRect(0, grid_h - kGridGap, fw, grid_h - kGridGap - lh - 2));
    mServerCombo->setShape(LLRect(0, kFieldH, fw, 0));
    const S32 login_top = login_h - (wide ? 14 : 20);
    mLoginBtn->setShape(LLRect(0, login_top, fw, login_top - kLoginH));
    // the link is only as wide as its words, so that only they take the click
    const S32 help_w = llmin(fw, med->getWidth(mForgotText->getText()) + 16);
    mForgotText->setShape(LLRect((fw - help_w) / 2, kSignH + foot_gap + help_h, (fw + help_w) / 2, kSignH + foot_gap));
    mSignBtn->setShape(LLRect(0, kSignH, fw, 0));

    // the web page in its frame, under a header
    if (web)
    {
        S32 wx = 0;
        S32 wy = 0;
        mWebContainer->localPointToOtherView(0, 0, &wx, &wy, this);
        mWebFrame = LLRect(wx, top, wx + web_w, bottom);
        mWebHeaderH = lh + 14;
        LLRect page(mWebFrame.mLeft + 1, mWebFrame.mTop - mWebHeaderH, mWebFrame.mRight - 1, mWebFrame.mBottom + 1);
        page.translate(-wx, -wy);
        // only when it changed: a reshape resizes the page's texture
        if (mWebBrowser->getRect() != page)
        {
            mWebBrowser->setShape(page);
        }
    }
    else
    {
        mWebFrame = LLRect();
    }

    // the live strip goes under the card and the web frame and is as wide as both; the grid notices under that
    mStripRect = strip ? LLRect(ox, bottom - kGap, ox + block_w, bottom - kGap - strip_h) : LLRect();
    mNoticeRows = notice_rows;
    mNoticesRect = notice_rows > 0 ? LLRect(ox, mStripRect.mBottom - kGap, ox + block_w, mStripRect.mBottom - kGap - notices_h) : LLRect();

    // the drawing follows where the controls really are
    mUserField = panelRect(mUsernameCombo);
    mPassField = panelRect(mPasswordEdit);
    mLocationField = panelRect(mLocationCombo);
    mServerField = panelRect(mServerCombo);
    mRememberNameRect = panelRect(mRememberName);
    mRememberPasswordRect = panelRect(mRememberPassword);
    mLoginRect = panelRect(mLoginBtn);
    mSignRect = panelRect(mSignBtn);
    mInLayout = false;
}

// [S24] the glass under the controls: the card with the wordmark and the field labels, the grounds of the fields and
// the two buttons with their hover, pressed and focus states, and the frame of the web page
void LLPanelLogin::drawCard()
{
    LLColor4 a;
    LLColor4 b;
    kvui::themeColors(0, a, b, true);
    const LLColor4 white(1.f, 1.f, 1.f, 1.f);
    const LLColor4 glass = kvui::withAlpha(kCardGlass.get(), kCardAlpha);
    const LLColor4 edge = kvui::withAlpha(kCardEdge, 0.22f);

    S32 mx = 0;
    S32 my = 0;
    LLUI::getInstance()->getMousePositionLocal(this, &mx, &my);
    auto over = [&](const LLRect& r) { return r.pointInRect(mx, my); };

    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    kvui::TextList text;

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);

    // the card: glass, a soft wash of the two accents in opposite corners, an edge and a line of the accents on top
    {
        const LLRect& c = mCardRect;
        const F32 L = (F32)c.mLeft, R = (F32)c.mRight, T = (F32)c.mTop, B = (F32)c.mBottom;
        dx_rect_2d(c, glass, true);
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4f(a.mV[0], a.mV[1], a.mV[2], 0.14f); gDX.vertex2f(L, T);
        gDX.color4f(a.mV[0], a.mV[1], a.mV[2], 0.f); gDX.vertex2f(L + (R - L) * 0.8f, T);
        gDX.color4f(a.mV[0], a.mV[1], a.mV[2], 0.f); gDX.vertex2f(L, T - (T - B) * 0.45f);
        gDX.color4f(b.mV[0], b.mV[1], b.mV[2], 0.12f); gDX.vertex2f(R, B);
        gDX.color4f(b.mV[0], b.mV[1], b.mV[2], 0.f); gDX.vertex2f(R - (R - L) * 0.8f, B);
        gDX.color4f(b.mV[0], b.mV[1], b.mV[2], 0.f); gDX.vertex2f(R, B + (T - B) * 0.45f);
        gDX.end();
        dx_rect_2d(c, edge, false);
        gDX.begin(DXRender::TRIANGLE_STRIP);
        gDX.color4fv(a.mV); gDX.vertex2f(L, T); gDX.vertex2f(L, T - 2.f);
        gDX.color4fv(b.mV); gDX.vertex2f(R, T); gDX.vertex2f(R, T - 2.f);
        gDX.end();
    }

    // the music switch, only when there is audio to switch
    if (KVLoginMusic::available())
    {
        static LLCachedControl<bool> music(gSavedSettings, "LoginMusic", true);
        const bool hover = over(musicHitRect());
        cardSpeaker(mMusicRect, music, hover ? kCardText : kvui::withAlpha(kCardDim, music ? 0.85f : 0.55f));
    }

    // the wordmark: the mark, the name and the version
    {
        const S32 h = mBrandRect.getHeight();
        const LLRect mark(mBrandRect.mLeft, mBrandRect.mTop, mBrandRect.mLeft + h, mBrandRect.mBottom);
        kvui::fillChamfer(mark, 8, kvui::withAlpha(a, 0.40f), kvui::withAlpha(b, 0.20f));
        kvui::outlineChamfer(mark, 8, kvui::withAlpha(a, 0.75f));
        kvui::addText(text, "S24", bold, (mark.mLeft + mark.mRight) / 2, (mark.mTop + mark.mBottom) / 2, white, DXFont::HCENTER, DXFont::VCENTER);

        DXFont* name_font = h >= kBrandTall ? DXFont::getFontSansSerifHuge() : DXFont::getFontSansSerifBig();
        const S32 nx = mark.mRight + 12;
        const S32 room = mBrandRect.mRight - nx;
        const S32 name_h = name_font->getLineHeight();
        const S32 lh = sm->getLineHeight();
        const std::string name = kvui::fitText(name_font, "Kirstens S24", room);
        if (name_h + lh <= h + 4)
        {
            const S32 ty = mBrandRect.mTop - (h - name_h - lh) / 2;
            kvui::addText(text, name, name_font, nx, ty, kCardText);
            kvui::addText(text, kvui::fitText(sm, mVersionText, room), sm, nx, ty - name_h, kCardDim);
        }
        else
        {
            kvui::addText(text, name, name_font, nx, (mBrandRect.mTop + mBrandRect.mBottom) / 2, kCardText, DXFont::LEFT, DXFont::VCENTER);
        }
    }

    // the labels over the username and password fields
    kvui::addText(text, kvui::fitText(sm, mUserLabel, mUserLabelRect.getWidth()), sm, mUserLabelRect.mLeft, mUserLabelRect.mTop, kCardDim);
    kvui::addText(text, kvui::fitText(sm, mPassLabel, mPassLabelRect.getWidth()), sm, mPassLabelRect.mLeft, mPassLabelRect.mTop, kCardDim);

    // the fields; the lists get their mark
    cardField(mUserField, gFocusMgr.childHasKeyboardFocus(mUsernameCombo), over(mUserField), a);
    cardChevron(mUserField, kCardDim);
    cardField(mPassField, gFocusMgr.childHasKeyboardFocus(mPasswordEdit), over(mPassField), a);
    cardField(mLocationField, gFocusMgr.childHasKeyboardFocus(mLocationCombo), over(mLocationField), a);
    cardChevron(mLocationField, kCardDim);
    if (mServerCombo->getVisible())
    {
        cardField(mServerField, gFocusMgr.childHasKeyboardFocus(mServerCombo), over(mServerField), a);
        cardChevron(mServerField, kCardDim);
    }

    // a check box with the keyboard focus is outlined
    if (gFocusMgr.childHasKeyboardFocus(mRememberName))
    {
        dx_rect_2d(mRememberNameRect, kvui::withAlpha(a, 0.80f), false);
    }
    if (gFocusMgr.childHasKeyboardFocus(mRememberPassword))
    {
        dx_rect_2d(mRememberPasswordRect, kvui::withAlpha(a, 0.80f), false);
    }

    // Log in: the accent, solid
    {
        const bool enabled = mLoginBtn->getEnabled();
        const bool hover = enabled && over(mLoginRect);
        const bool down = hover && mLoginBtn->hasMouseCapture();
        LLColor4 top = a;
        LLColor4 foot = kvui::mix(a, b, 0.45f);
        if (!enabled)
        {
            top = foot = kvui::withAlpha(kvui::mix(kCardGlass.get(), a, 0.22f), 0.85f);
        }
        else if (down)
        {
            top = kvui::mix(top, LLColor4(0.f, 0.f, 0.f, 1.f), 0.18f);
            foot = kvui::mix(foot, LLColor4(0.f, 0.f, 0.f, 1.f), 0.18f);
        }
        else if (hover)
        {
            top = kvui::mix(top, white, 0.14f);
            foot = kvui::mix(foot, white, 0.14f);
        }
        if (!kvui::plate(mLoginRect, a, enabled, hover, down, false, false, true))
        {
            kvui::fillChamfer(mLoginRect, 6, top, foot);
        }
        if (mLoginBtn->hasFocus())
        {
            cardFocusRing(mLoginRect, 7);
        }

        // the label is dark on a light accent and white on a dark one
        const LLColor4 mid = kvui::mix(a, b, 0.22f);
        const S32 dark = (0.299f * mid.mV[0] + 0.587f * mid.mV[1] + 0.114f * mid.mV[2]) > 0.55f ? 1 : 0;
        if (dark != mLoginLabelDark)
        {
            mLoginLabelDark = dark;
            mLoginBtn->setUnselectedLabelColor(dark ? LLColor4(0.05f, 0.04f, 0.12f, 1.f) : white);
        }
    }

    // Create account: the accent as an outline
    if (mSignBtn->getVisible())
    {
        const bool hover = mSignBtn->getEnabled() && over(mSignRect);
        const LLColor4 fill = kvui::withAlpha(a, hover ? 0.24f : 0.10f);
        if (!kvui::plate(mSignRect, a, true, hover, false, false))
        {
            kvui::fillChamfer(mSignRect, 6, fill, fill);
            kvui::outlineChamfer(mSignRect, 6, kvui::withAlpha(a, hover ? 0.90f : 0.55f));
        }
        if (mSignBtn->hasFocus())
        {
            cardFocusRing(mSignRect, 7);
        }
    }

    // the web page's frame and its header
    if (mWebShown)
    {
        const LLRect& f = mWebFrame;
        dx_rect_2d(f, glass, true);
        dx_line_2d(f.mLeft, f.mTop - mWebHeaderH, f.mRight, f.mTop - mWebHeaderH, edge);
        dx_rect_2d(f, edge, false);
        kvui::fillCircle((F32)f.mLeft + 16.f, (F32)f.mTop - (F32)mWebHeaderH * 0.5f, 3.f, a);
        kvui::addText(text, kvui::fitText(sm, mWebTitle, f.getWidth() - 40), sm, f.mLeft + 26, f.mTop - mWebHeaderH / 2, kCardDim, DXFont::LEFT, DXFont::VCENTER);
    }

    kvui::flushText(text);
}

// [S24] the strip and the notices lie outside the card and the web frame, where no control is
bool LLPanelLogin::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (KVLoginLive::handleClick(x, y))
    {
        return true;
    }
    // [S24] the music switch; the setting is saved with the others
    if (KVLoginMusic::available() && musicHitRect().pointInRect(x, y))
    {
        gSavedSettings.setBOOL("LoginMusic", !gSavedSettings.getBOOL("LoginMusic"));
        return true;
    }
    return LLPanel::handleMouseDown(x, y, mask);
}

void LLPanelLogin::draw()
{
    const S32 width = getRect().getWidth();
    const S32 height = getRect().getHeight();

    // [S24] the backdrop is this panel's ground; on any frame it cannot be drawn the ground is plain black, as it was
    if (!KVLoginBackdrop::draw(width, height))
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(0, height, width, 0, LLColor4(0.f, 0.f, 0.f, 1.f), true);
    }

    // [S24] the grid selector or the help link came or went (preferences, a change of grid), or the live strip did
    KVLoginLive::update();
    if (mGridShown != !mGridPanel->isCollapsed() || mHelpShown != mForgotText->getVisible() || mLiveLevel != KVLoginLive::level())
    {
        layoutCard();
    }
    drawCard();
    {
        S32 mx = 0;
        S32 my = 0;
        LLUI::getInstance()->getMousePositionLocal(this, &mx, &my);
        KVLoginLive::draw(mStripRect, mNoticesRect, mNoticeRows, mx, my);
    }

    LLPanel::draw();

    // Workaround for the black screen issue (see #5607)
    // Should be removed after the proper fix for resizing is implemented
    if (mForceRefresh && mForceRefreshTimer.hasExpired())
    {
        if (mWebBrowser->getMediaPlugin())
        {
            mWebBrowser->getMediaPlugin()->forceRenderRefresh();
        }
        mForceRefresh = false;
    }
}
