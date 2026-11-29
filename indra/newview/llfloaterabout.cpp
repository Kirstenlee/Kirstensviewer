/** 
 * @file llfloaterabout.cpp
 * @author James Cook
 * @brief The about box from Help->About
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
 
#include "llviewerprecompiledheaders.h"
#include <iostream>
#include <fstream>

#include "llfloaterabout.h"

// Viewer includes
#include "llagent.h"
#include "llagentui.h"
#include "llappviewer.h"
#include "llnotificationsutil.h"
#include "llslurl.h"
#include "llvoiceclient.h"
#include "lluictrlfactory.h"
#include "llviewertexteditor.h"
#include "lltexteditor.h"
#include "llstring.h"
#include "llviewercontrol.h"
#include "llviewerstats.h"
#include "llviewerregion.h"
#include "llversioninfo.h"
#include "llweb.h"
#include "DXRender2DUtils.h"
#include "kvprogramcheck.h"
#include "kvuidraw.h"
#include "llfontdx.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "lltimer.h"
#include "llui.h"
#include "lluiimage.h"
#include "llview.h"
#include "llviewerwindow.h"

// Linden library includes
#include "llaudioengine.h"
#include "llbutton.h"
#include "llglheaders.h"
#include "llfloater.h"
#include "llfloaterreg.h"
#include "llimagej2c.h"
#include "llsys.h"
#include "lltrans.h"
#include "lluri.h"
#include "v3dmath.h"
#include "llwindow.h"
#include "stringize.h"
#include "llsdutil_math.h"
#include "lleventapi.h"
#include "llcorehttputil.h"
#include "lldir.h"

#if LL_WINDOWS
#include "lldxhardware.h"
#endif

extern LLMemoryInfo gSysMemory;
extern U32 gPacketsIn;

///----------------------------------------------------------------------------
/// Class LLFloaterAbout
///----------------------------------------------------------------------------
class LLFloaterAbout
	: public LLFloater
{
	friend class LLFloaterReg;
	friend class KVAboutView;
private:
	LLFloaterAbout(const LLSD& key);
	virtual ~LLFloaterAbout();

public:
    bool postBuild() override;
    void onOpen(const LLSD& key) override;
    void onClose(bool app_quitting) override;

	/// Obtain the data used to fill out the contents string. This is
	/// separated so that we can programmatically access the same info.
	static LLSD getInfo();
    static void setUpdateListener();

    // ---- what the view draws -------------------------------------------------
    const LLSD& info() const { return mInfo; }
    F64 openedAt() const { return mOpenedAt; }
    LLLineEditor* licenceFilter() const { return mLicenceFilter; }
    KVProgramInfo program();

    // ---- what the view does --------------------------------------------------
    void copySystemInfo();
    void copyHash();
    // the height of the layout at this width, with a section open or all closed
    S32 viewHeight(S32 width, bool open) const;
    // sets the window to that height, its top edge staying put and never past the screen
    void fitToSection();

private:
	// notifications for user requested checks
	static void showCheckUpdateNotification(S32 state);

	// callback method for manual checks
	static bool callbackCheckUpdate(LLSD const & event);

    // listener name for update checks
    static const std::string sCheckUpdateListenerName;

    static void startFetchServerReleaseNotes();
    static void fetchServerReleaseNotesCoro(const std::string cap_url);
    static void handleServerReleaseNotes(LLSD results);

    LLSD mInfo;
    F64 mOpenedAt = 0.0;
    LLLineEditor* mLicenceFilter = nullptr;
    std::unique_ptr<KVProgramCheck> mCheck;
    KVProgramInfo mProgram;
};


// Default constructor
LLFloaterAbout::LLFloaterAbout(const LLSD& key)
:	LLFloater(key)
{

}

// Destroys the object
LLFloaterAbout::~LLFloaterAbout()
{
    if (mCheck)
    {
        mCheck->shutdown();
        mCheck.reset();
    }
}

bool LLFloaterAbout::postBuild()
{
	center();

    // the licence filter is a real text field: the view decides when to show it and where
    mLicenceFilter = getChild<LLLineEditor>("licence_filter");
    mLicenceFilter->setVisible(false);

	if (gAgent.getRegion())
	{
		// start fetching server release notes URL
        startFetchServerReleaseNotes();
	}
	else // not logged in
	{
		LL_DEBUGS("ViewerInfo") << "cannot display region info when not connected" << LL_ENDL;
	}

    return true;
}

// S24: the information is read when the window opens; the program's signature and hash are worked out in the background
// once per session and kept
void LLFloaterAbout::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);

    mInfo = getInfo();
    mOpenedAt = (F64)LLTimer::getElapsedSeconds();

    KVProgramInfo cached;
    if (!KVProgramCheck::cachedResult(cached) && !mCheck)
    {
        mCheck = std::make_unique<KVProgramCheck>();
        mCheck->start();
    }

    // The width is fixed and the height follows the open section; a rect saved by the old window is replaced.
    fitToSection();
}

void LLFloaterAbout::onClose(bool app_quitting)
{
    if (mCheck)
    {
        mCheck->shutdown();
        mCheck.reset();
    }
}

KVProgramInfo LLFloaterAbout::program()
{
    if (mCheck)
    {
        mProgram = mCheck->snapshot();
        if (mProgram.finished)
        {
            mCheck->shutdown();
            mCheck.reset();
            KVProgramCheck::cachedResult(mProgram);
        }
    }
    else
    {
        KVProgramCheck::cachedResult(mProgram);
    }
    return mProgram;
}

LLSD LLFloaterAbout::getInfo()
{
	return LLAppViewer::instance()->getViewerInfo();
}

/*static*/
void LLFloaterAbout::startFetchServerReleaseNotes()
{
    LLViewerRegion* region = gAgent.getRegion();
    if (!region) return;

    // We cannot display the URL returned by the ServerReleaseNotes capability
    // because opening it in an external browser will trigger a warning about untrusted
    // SSL certificate.
    // So we query the URL ourselves, expecting to find
    // an URL suitable for external browsers in the "Location:" HTTP header.
    std::string cap_url = region->getCapability("ServerReleaseNotes");

    LLCoros::instance().launch("fetchServerReleaseNotesCoro", boost::bind(&LLFloaterAbout::fetchServerReleaseNotesCoro, cap_url));

}

/*static*/
void LLFloaterAbout::fetchServerReleaseNotesCoro(const std::string cap_url)
{
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
        httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("fetchServerReleaseNotesCoro", LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
    LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();

    httpOpts->setWantHeaders(true);
    httpOpts->setFollowRedirects(false);
    httpOpts->setSSLVerifyPeer(false); // We want this data even if SSL verification fails

    LLSD result = httpAdapter->getAndSuspend(httpRequest, cap_url, httpOpts);

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

    if (!status)
    {
        handleServerReleaseNotes(httpResults);
    }
    else
    {
        handleServerReleaseNotes(result);
    }
}

/*static*/
void LLFloaterAbout::handleServerReleaseNotes(LLSD results)
{
    LLSD http_headers;
    if (results.has(LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS))
    {
        LLSD http_results = results[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
        http_headers = http_results[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_HEADERS];
    }
    else
    {
        http_headers = results[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_HEADERS];
    }

    std::string location = http_headers[HTTP_IN_HEADER_LOCATION].asString();
    if (location.empty())
    {
        location = LLTrans::getString("ErrorFetchingServerReleaseNotesURL");
    }
    LLAppViewer::instance()->setServerReleaseNotesURL(location);
}

class LLFloaterAboutListener: public LLEventAPI
{
public:
	LLFloaterAboutListener():
		LLEventAPI("LLFloaterAbout",
                   "LLFloaterAbout listener to retrieve About box info")
	{
		add("getInfo",
            "Request an LLSD::Map containing information used to populate About box",
            &LLFloaterAboutListener::getInfo,
            LLSD().with("reply", LLSD()));
	}

private:
	void getInfo(const LLSD& request) const
	{
		LLReqID reqid(request);
		LLSD reply(LLFloaterAbout::getInfo());
		reqid.stamp(reply);
		LLEventPumps::instance().obtain(request["reply"]).post(reply);
	}
};

static LLFloaterAboutListener floaterAboutListener;

// S24: the same text the old Copy to Clipboard button gave: everything the viewer knows about itself and the session
void LLFloaterAbout::copySystemInfo()
{
    getWindow()->copyTextToClipboard(utf8str_to_wstring(LLAppViewer::instance()->getViewerInfoString()));
}

void LLFloaterAbout::copyHash()
{
    const KVProgramInfo p = program();
    if (!p.sha256.empty())
    {
        getWindow()->copyTextToClipboard(utf8str_to_wstring(p.sha256));
    }
}

// [S24] the window is 540 wide and as tall as its layout needs: short with every section closed, taller by the panel when
// one is open. The top-left corner stays where it is; the height never passes the screen (the panel then gets what is left).
void LLFloaterAbout::fitToSection()
{
    const S32 width = 540;
    const bool open = gSavedSettings.getS32("KVAboutSection") >= 0;
    S32 height = viewHeight(width, open) + 22;
    if (gViewerWindow)
    {
        height = std::min(height, std::max(260, gViewerWindow->getWindowHeightScaled() - 60));
    }
    const LLRect r = getRect();
    setShape(LLRect(r.mLeft, r.mTop, r.mLeft + width, r.mTop - height), true);
}

//This is bound as a callback in postBuild()
void LLFloaterAbout::setUpdateListener()
{
    typedef std::vector<std::string> vec;
    
    //There are four possibilities:
    //no downloads directory or version directory in "getOSUserAppDir()/downloads"
    //   => no update
    //version directory exists and .done file is not present
    //   => download in progress
    //version directory exists and .done file exists
    //   => update ready for install
    //version directory, .done file and either .skip or .next file exists
    //   => update deferred
    bool downloads = false;
    std::string downloadDir = "";
    bool done = false;
    bool next = false;
    bool skip = false;
    
    LLSD info(LLFloaterAbout::getInfo());
    std::string version = info["VIEWER_VERSION_STR"].asString();
    std::string appDir = gDirUtilp->getOSUserAppDir();
    
    //drop down two directory levels so we aren't searching for markers among the log files and crash dumps
    //or among other possible viewer upgrade directories if the resident is running multiple viewer versions
    //we should end up with a path like ../downloads/1.2.3.456789
    vec file_vec = gDirUtilp->getFilesInDir(appDir);
    
    for(vec::const_iterator iter=file_vec.begin(); iter!=file_vec.end(); ++iter)
    {
        if ( (iter->rfind("downloads") ) )
        {
            vec dir_vec = gDirUtilp->getFilesInDir(*iter);
            for(vec::const_iterator dir_iter=dir_vec.begin(); dir_iter!=dir_vec.end(); ++dir_iter)
            {
                if ( (dir_iter->rfind(version)))
                {
                    downloads = true;
                    downloadDir = *dir_iter;
                }
            }
        }
    }
    
    if ( downloads )
    {
        for(vec::const_iterator iter=file_vec.begin(); iter!=file_vec.end(); ++iter)
        {
            if ( (iter->rfind(version)))
            {
                if ( (iter->rfind(".done") ) )
                {
                    done = true;
                }
                else if ( (iter->rfind(".next") ) )
                {
                    next = true;
                }
                else if ( (iter->rfind(".skip") ) )
                {
                    skip = true;
                }
            }
        }
    }
    
    if ( !downloads )
    {
        LLNotificationsUtil::add("UpdateViewerUpToDate");
    }
    else
    {
        if ( !done )
        {
            LLNotificationsUtil::add("UpdateDownloadInProgress");
        }
        else if ( (!next) && (!skip) )
        {
            LLNotificationsUtil::add("UpdateDownloadComplete");
        }
        else //done and there is a next or skip
        {
            LLNotificationsUtil::add("UpdateDeferred");
        }
    }
}


// +--------------------------------------------------------------------------+
// | VIEW - the custom-drawn About window                                     |
// |                                                                          |
// | A compact window of fixed width. The brand block at the top never moves  |
// | or scrolls: the name, the version tiles, the signature, the copyright    |
// | and the links. Under it three buttons, one per section (this              |
// | installation, the program's digital signature and SHA-256, the           |
// | licences). A button opens its section in a panel below and the window    |
// | grows downward to make room; the same button closes it and the window    |
// | shrinks back. The panel scrolls inside itself.                           |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.020f, 0.027f, 0.039f, 1.f);
    const kvtheme::Themed kBar(0.045f, 0.060f, 0.085f, 1.f);
    const kvtheme::Themed kGlass(0.043f, 0.071f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.58f, 0.64f, 0.72f, 1.f);
    const LLColor4 kMute(0.38f, 0.43f, 0.50f, 1.f);
    const LLColor4 kGood(0.31f, 0.89f, 0.64f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);
    const LLColor4 kCrit(1.f, 0.365f, 0.424f, 1.f);

    constexpr S32 kPad = 10;
    constexpr S32 kGap = 8;
    constexpr S32 kSectionCount = 3;        // this installation, program signature, licences
    constexpr S32 kWindowWidth = 540;

    const char* const kProjectUrl = "https://sourceforge.net/projects/kirstensviewers/";
    const char* const kDownloadsUrl = "https://sourceforge.net/projects/kirstensviewers/files/";
    const char* const kSectionNames[kSectionCount] = { "This installation", "Program signature", "Licences" };

    struct LicenceRow
    {
        const char* name;
        const char* notice;
        const char* tag;
    };

    // third-party components, as listed in the viewer's licence notice. Full texts: licenses.txt.
    const LicenceRow kLicences[] =
    {
        { "3Dconnexion SDK",     "\xC2\xA9 1992\xE2\x80\x93" "2009 3Dconnexion", "Vendor SDK" },
        { "APR",                 "\xC2\xA9 2011 The Apache Software Foundation", "Apache-2.0" },
        { "Collada DOM",         "\xC2\xA9 2006 Sony Computer Entertainment Inc.", "SCEA Shared Source" },
        { "cURL",                "\xC2\xA9 1996\xE2\x80\x93" "2010 Daniel Stenberg", "curl" },
        { "expat",               "\xC2\xA9 1998\xE2\x80\x93" "2000 Thai Open Source Software Center Ltd.", "MIT" },
        { "FreeType",            "\xC2\xA9 1996\xE2\x80\x93" "2002, 2006 David Turner, Robert Wilhelm, Werner Lemberg", "FreeType" },
        { "Mesa GL",             "\xC2\xA9 1999\xE2\x80\x93" "2004 Brian Paul", "MIT" },
        { "meshoptimizer",       "\xC2\xA9 2016\xE2\x80\x93" "2021 Arseny Kapoulkine", "MIT" },
        { "Ogg / Vorbis",        "\xC2\xA9 2002 Xiphophorus", "BSD" },
        { "OpenJPEG",            "\xC2\xA9 2002 The OpenJPEG Project", "BSD" },
        { "OpenSSL",             "\xC2\xA9 1998\xE2\x80\x93" "2008 The OpenSSL Project", "OpenSSL" },
        { "PCRE",                "\xC2\xA9 1997\xE2\x80\x93" "2012 University of Cambridge", "BSD" },
        { "SDL",                 "\xC2\xA9 1997\xE2\x80\x93" "2002 Sam Lantinga", "zlib" },
        { "SSLeay",              "\xC2\xA9 1995\xE2\x80\x93" "1998 Eric Young", "SSLeay" },
        { "V-HACD",              "\xC2\xA9 2011 Khaled Mamou", "BSD" },
        { "libjpeg",             "\xC2\xA9 1991\xE2\x80\x93" "1998 Thomas G. Lane", "IJG" },
        { "xxHash",              "\xC2\xA9 2012\xE2\x80\x93" "2020 Yann Collet", "BSD" },
        { "zlib",                "\xC2\xA9 1995\xE2\x80\x93" "2012 Jean-loup Gailly and Mark Adler", "zlib" },
        { "AMD source code",     "Advanced Micro Devices, Inc.", "see licenses.txt" },
        { "NVIDIA source code",  "NVIDIA Corporation", "see licenses.txt" },
    };

    // a paragraph wrapped to a width in pixels
    std::vector<std::string> wrapText(const LLFontDX* font, const std::string& text, S32 max_w)
    {
        std::vector<std::string> lines;
        std::string line;
        size_t pos = 0;
        while (pos < text.size())
        {
            size_t end = text.find(' ', pos);
            if (end == std::string::npos) { end = text.size(); }
            const std::string word = text.substr(pos, end - pos);
            const std::string trial = line.empty() ? word : line + " " + word;
            if (!line.empty() && font->getWidth(trial) > max_w)
            {
                lines.push_back(line);
                line = word;
            }
            else
            {
                line = trial;
            }
            pos = end + 1;
        }
        if (!line.empty()) { lines.push_back(line); }
        return lines;
    }

    enum HitKind { HIT_THEME, HIT_TAB, HIT_LINK, HIT_COPY_SYSTEM, HIT_COPY_HASH };

    struct Hit
    {
        LLRect rect;
        HitKind kind;
        S32 arg = 0;
    };

    // the rows of the installation grid: a label and where its value is in the viewer info
    struct InfoRow
    {
        const char* label;
        const char* key;
        const char* suffix;
    };
    const InfoRow kInfoRows[] =
    {
        { "Viewer", "VIEWER_VERSION_STR", "" },
        { "Operating system", "OS_VERSION", "" },
        { "Processor", "CPU", "" },
        { "Memory", "MEMORY_MB", " MB" },
        { "Graphics", "GRAPHICS_CARD", "" },
        { "Driver", "GRAPHICS_DRIVER_VERSION", "" },
        { "Renderer", "OPENGL_VERSION", "" },
        { "Video memory", "TEXTURE_MEMORY", " MB" },
        { "Audio", "AUDIO_DRIVER_VERSION", "" },
        { "Images", "J2C_VERSION", "" },
        { "Web engine", "WEB_ENGINE", "" },
        { "Region", "REGION", "" },
        { "Server", "SERVER_VERSION", "" },
    };

    // the sizes of the whole window, from the fonts: the toolbar, the brand block, the section buttons, the panel and the
    // foot. The drawing and the size the window is given both use them, so the layout always fits.
    struct AboutMetrics
    {
        S32 lh = 13;
        S32 toolbar_h = 25;
        S32 inner = 0;
        S32 vers_cols = 4;
        S32 vtile_h = 0;
        S32 vers_h = 0;
        S32 sig_h = 64;
        S32 by_h = 0;
        S32 links_h = 0;
        S32 hero_h = 0;
        S32 tabs_h = 0;
        S32 panel_h = 0;
        S32 foot_h = 0;
        S32 base_h = 0;         // the window with every section closed
        S32 total_h = 0;        // the window with a section open
    };

    AboutMetrics aboutMetrics(S32 width)
    {
        AboutMetrics m;
        m.lh = std::max(LLFontDX::getFontSansSerifSmall()->getLineHeight(), 10);
        m.toolbar_h = m.lh + 12;
        m.inner = width - 2 * kPad - 32;
        m.vers_cols = m.inner >= 400 ? 4 : 2;
        m.vtile_h = 6 + m.lh + 2 + m.lh + 6;
        const S32 rows = 4 / m.vers_cols;
        m.vers_h = rows * m.vtile_h + (rows - 1) * 6;
        m.by_h = std::max(m.sig_h, 2 * m.lh + 8);
        m.links_h = m.lh + 12;
        m.hero_h = 14 + 56 + 12 + m.vers_h + 10 + m.by_h + 4 + 10 + m.links_h + 12;
        m.tabs_h = m.lh + 16;
        m.panel_h = std::max(220, m.lh * 17);
        m.foot_h = m.lh + 10;
        m.base_h = m.toolbar_h + kPad + m.hero_h + kGap + m.tabs_h + kGap + m.foot_h + kPad;
        m.total_h = m.base_h + 6 + m.panel_h;
        return m;
    }
}

class KVAboutView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVAboutView(const Params& p) : LLView(p) {}

private:
    S32 drawHero(LLFloaterAbout& about, S32 y, S32 width, const AboutMetrics& M);
    void drawTabs(S32 y, S32 width, const AboutMetrics& M, S32 active);
    void drawPanel(LLFloaterAbout& about, const LLRect& panel, S32 active);
    S32 drawInstallation(LLFloaterAbout& about, const LLRect& panel, S32 scroll);
    S32 drawSignature(LLFloaterAbout& about, const LLRect& panel, S32 scroll);
    S32 drawLicences(LLFloaterAbout& about, const LLRect& panel, S32 scroll);
    void drawFoot(S32 y, S32 width, const AboutMetrics& M);
    void drawChip(const LLRect& r, const std::string& label, bool on, bool hover);
    void placeEditor(LLLineEditor* editor, const LLRect& area, const LLRect& clip);
    const Hit* hitAt(S32 x, S32 y) const;
    bool over(const LLRect& r) const { return mMouseInside && r.pointInRect(mMouseX, mMouseY); }

    std::vector<Hit> mHits;
    TextList mText;
    TextList mPanelText;
    LLColor4 mA;
    LLColor4 mB;
    S32 mLh = 13;
    S32 mBigH = 17;
    S32 mHugeH = 30;
    S32 mToolbarH = 25;
    S32 mViewH = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
    LLRect mPanelArea;
    S32 mPanelScroll[kSectionCount] = { 0, 0, 0 };
    S32 mPanelContentH = 0;
    S32 mLastActive = -2;
    F64 mToastUntil = 0.0;
    std::string mToast;
};

static LLDefaultChildRegistry::Register<KVAboutView> r("kv_about_view");

const Hit* KVAboutView::hitAt(S32 x, S32 y) const
{
    if (y > mViewH - mToolbarH)
    {
        for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
        {
            if (it->kind == HIT_THEME && it->rect.pointInRect(x, y)) { return &*it; }
        }
        return nullptr;
    }
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->rect.pointInRect(x, y)) { return &*it; }
    }
    return nullptr;
}

void KVAboutView::drawChip(const LLRect& r, const std::string& label, bool on, bool hover)
{
    dx_rect_2d(r, on ? withAlpha(mA, 0.22f) : (hover ? withAlpha(mA, 0.20f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
    dx_rect_2d(r, on || hover ? withAlpha(mA, 0.7f) : LLColor4(1.f, 1.f, 1.f, 0.14f), false);
    addText(mText, label, LLFontDX::getFontSansSerifSmall(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, on || hover ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

// shows a text field at area when that is fully inside clip, else hides it
void KVAboutView::placeEditor(LLLineEditor* editor, const LLRect& area, const LLRect& clip)
{
    if (!editor) { return; }
    const bool fits = area.getWidth() > 20 && area.mBottom >= clip.mBottom && area.mTop <= clip.mTop;
    if (!fits)
    {
        if (editor->getVisible()) { editor->setVisible(false); }
        return;
    }
    LLRect r = area;
    r.translate(getRect().mLeft, getRect().mBottom);
    if (!(editor->getRect() == r)) { editor->setRect(r); }
    if (!editor->getVisible()) { editor->setVisible(true); }
}

// +--------------------------------------------------------------------------+
// | HERO                                                                     |
// +--------------------------------------------------------------------------+

// [S24] the brand block: the mark and the name, the version tiles, "brought to you by" with the signature drawn in, and
// along the bottom the links to the project page and the copyright. It is always the same size and in the same place.
S32 KVAboutView::drawHero(LLFloaterAbout& about, S32 y, S32 width, const AboutMetrics& M)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    LLFontDX* huge = LLFontDX::getFontSansSerifHuge();
    const S32 lh = mLh;

    const LLRect box(kPad, y, width - kPad, y - M.hero_h);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(box, kvui::glassFill(kGlass), true);
    // a soft wash of the two accent colours in opposite corners
    gDX.begin(LLRender::TRIANGLES);
    gDX.color4f(mA.mV[0], mA.mV[1], mA.mV[2], 0.16f); gDX.vertex2f((F32)box.mLeft, (F32)box.mTop);
    gDX.color4f(mA.mV[0], mA.mV[1], mA.mV[2], 0.f); gDX.vertex2f((F32)box.mLeft + box.getWidth() * 0.6f, (F32)box.mTop);
    gDX.color4f(mA.mV[0], mA.mV[1], mA.mV[2], 0.f); gDX.vertex2f((F32)box.mLeft, (F32)box.mTop - M.hero_h * 0.7f);
    gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], 0.14f); gDX.vertex2f((F32)box.mRight, (F32)box.mBottom);
    gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], 0.f); gDX.vertex2f((F32)box.mRight - box.getWidth() * 0.6f, (F32)box.mBottom);
    gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], 0.f); gDX.vertex2f((F32)box.mRight, (F32)box.mBottom + M.hero_h * 0.7f);
    gDX.end();
    dx_rect_2d(box, withAlpha(mA, 0.30f), false);

    const S32 x0 = box.mLeft + 16;
    const S32 x1 = box.mRight - 16;
    S32 ty = box.mTop - 14;

    // the mark and the name
    {
        const LLRect mark(x0, ty, x0 + 56, ty - 56);
        fillChamfer(LLRect(mark.mLeft - 3, mark.mTop + 3, mark.mRight + 3, mark.mBottom - 3), 12, withAlpha(mA, 0.10f), withAlpha(mA, 0.10f));
        fillChamfer(mark, 10, withAlpha(mA, 0.40f), withAlpha(mB, 0.20f));
        outlineChamfer(mark, 10, withAlpha(mA, 0.75f));
        addText(mText, "S24", bold, (mark.mLeft + mark.mRight) / 2, (mark.mTop + mark.mBottom) / 2, LLColor4(1.f, 1.f, 1.f, 1.f), LLFontDX::HCENTER, LLFontDX::VCENTER);

        const LLVersionInfo& version = LLVersionInfo::instance();
        const S32 nx = mark.mRight + 16;
        addText(mText, fitText(huge, "Kirstens S24", x1 - nx), huge, nx, ty - 2, kText);
        const std::string code = std::string("S24(8)  \xC2\xB7  ") + version.getCodename();
        addText(mText, fitText(sm, code, x1 - nx), sm, nx, ty - 2 - mHugeH - 2, mA);
    }
    ty -= 56 + 12;

    // Core, Patch, Build and Version
    {
        const LLVersionInfo& version = LLVersionInfo::instance();
        const std::string labels[4] = { "CORE", "PATCH", "BUILD", "VERSION" };
        const std::string values[4] = { "S-Series", llformat("20%d.%02d", version.getMajor(), version.getMinor()), version.getVersion(), version.getLabel() };
        const S32 tw = (M.inner - (M.vers_cols - 1) * 6) / M.vers_cols;
        for (S32 i = 0; i < 4; ++i)
        {
            const S32 x = x0 + (i % M.vers_cols) * (tw + 6);
            const S32 top = ty - (i / M.vers_cols) * (M.vtile_h + 6);
            const LLRect tile(x, top, x + tw, top - M.vtile_h);
            dx_rect_2d(tile, kvtheme::themed(LLColor4(0.02f, 0.035f, 0.06f, 0.75f)), true);
            dx_rect_2d(tile, withAlpha(mA, 0.22f), false);
            addText(mText, labels[i], sm, x + 8, top - 6, kMute);
            addText(mText, fitText(bold, values[i], tw - 14), bold, x + 8, top - 6 - lh - 2, kText);
        }
    }
    ty -= M.vers_h + 10;

    // "brought to you by" on the left, the signature on the right, drawn in with a sweep when the window opens
    {
        addText(mText, "A Second Life client,", sm, x0, ty - M.by_h + 2 * lh + 4, kDim);
        addText(mText, "brought to you by Kirstenlee", sm, x0, ty - M.by_h + lh + 4, kDim);

        const F64 elapsed = (F64)LLTimer::getElapsedSeconds() - about.openedAt();
        const F32 reveal = (F32)std::clamp((elapsed - 0.25) / 2.0, 0.0, 1.0);
        LLUIImage* sig = LLUI::getUIImage("kv_signature.png");
        const S32 slot_w = x1 - (x0 + sm->getWidth("brought to you by Kirstenlee") + 20);
        if (sig && sig->getWidth() > 0 && sig->getHeight() > 0)
        {
            const F32 aspect = (F32)sig->getWidth() / (F32)sig->getHeight();
            S32 sh = M.sig_h;
            S32 sw = (S32)((F32)sh * aspect);
            if (sw > slot_w) { sw = std::max(slot_w, 60); sh = (S32)((F32)sw / aspect); }
            const S32 sx = x1 - sw;
            const S32 sy = ty - M.by_h + (M.by_h - sh) / 2;
            LLLocalClipRect sweep(LLRect(sx - 2, sy + sh + 4, sx + (S32)((F32)sw * reveal) + 2, sy - 4));
            // a faint glow of the accent colour behind the strokes, then the signature in white
            sig->draw(sx - 1, sy, sw, sh, withAlpha(mA, 0.30f));
            sig->draw(sx + 1, sy, sw, sh, withAlpha(mA, 0.30f));
            sig->draw(sx, sy - 1, sw, sh, withAlpha(mA, 0.30f));
            sig->draw(sx, sy + 1, sw, sh, withAlpha(mA, 0.30f));
            sig->draw(sx, sy, sw, sh, LLColor4(1.f, 1.f, 1.f, 1.f));
        }
        else
        {
            addText(mText, "KLCinquetti", huge, x1, ty - M.by_h / 2 - mHugeH / 2, kText, LLFontDX::RIGHT);
        }
        ty -= M.by_h + 4;

        // the underline sweeps across with the signature
        const S32 lw = (S32)((F32)(x1 - x0) * reveal);
        if (lw > 1)
        {
            gDX.begin(LLRender::TRIANGLE_STRIP);
            gDX.color4f(mA.mV[0], mA.mV[1], mA.mV[2], 0.f); gDX.vertex2f((F32)x0, (F32)ty); gDX.vertex2f((F32)x0, (F32)ty - 2.f);
            gDX.color4fv(mA.mV); gDX.vertex2f((F32)x0 + lw * 0.3f, (F32)ty); gDX.vertex2f((F32)x0 + lw * 0.3f, (F32)ty - 2.f);
            gDX.color4fv(mB.mV); gDX.vertex2f((F32)x0 + lw * 0.8f, (F32)ty); gDX.vertex2f((F32)x0 + lw * 0.8f, (F32)ty - 2.f);
            gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], 0.f); gDX.vertex2f((F32)x0 + lw, (F32)ty); gDX.vertex2f((F32)x0 + lw, (F32)ty - 2.f);
            gDX.end();
        }
        ty -= 10;
    }

    // the links on the left, the copyright on the right
    {
        S32 x = x0;
        const struct { const char* label; S32 id; } links[] = { { "Project page", 0 }, { "Downloads", 1 } };
        for (const auto& l : links)
        {
            const S32 w = sm->getWidth(l.label) + 26;
            const LLRect r(x, ty, x + w, ty - M.links_h);
            drawChip(r, l.label, false, over(r));
            Hit hit;
            hit.rect = r;
            hit.kind = HIT_LINK;
            hit.arg = l.id;
            mHits.push_back(hit);
            x += w + 6;
        }
        const std::string copyright = "\xC2\xA9 2008\xE2\x80\x93" "2026 Kirstenlee Cinquetti";
        addText(mText, fitText(sm, copyright, x1 - (x + 8)), sm, x1, ty - M.links_h / 2, kDim, LLFontDX::RIGHT, LLFontDX::VCENTER);
    }
    return y - M.hero_h - kGap;
}

// +--------------------------------------------------------------------------+
// | SECTION BUTTONS AND THE PANEL                                            |
// +--------------------------------------------------------------------------+

// [S24] one button for each section; the open one is lit and joined to the panel under it
void KVAboutView::drawTabs(S32 y, S32 width, const AboutMetrics& M, S32 active)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 avail = width - 2 * kPad;
    const S32 w = (avail - (kSectionCount - 1) * 6) / kSectionCount;
    for (S32 i = 0; i < kSectionCount; ++i)
    {
        const S32 x = kPad + i * (w + 6);
        const LLRect r(x, y, x + w, y - M.tabs_h);
        const bool on = i == active;
        const bool hover = over(r);
        fillChamfer(r, 4, withAlpha(on ? mA : kDim, on ? 0.30f : (hover ? 0.24f : 0.14f)), withAlpha(on ? mA : kDim, on ? 0.10f : 0.05f));
        outlineChamfer(r, 4, withAlpha(on ? mA : kDim, on ? 0.9f : (hover ? 0.6f : 0.30f)));
        addText(mText, fitText(sm, kSectionNames[i], w - 30), sm, r.mLeft + 12, (r.mTop + r.mBottom) / 2, on || hover ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        // a small arrow: down when closed, up when open
        const S32 ax = r.mRight - 14;
        const S32 ay = (r.mTop + r.mBottom) / 2;
        if (on) { dx_triangle_2d(ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3, mA, true); }
        else { dx_triangle_2d(ax - 4, ay + 2, ax + 4, ay + 2, ax, ay - 3, kDim, true); }
        Hit hit;
        hit.rect = r;
        hit.kind = HIT_TAB;
        hit.arg = i;
        mHits.push_back(hit);
    }
}

// the panel under the buttons: a fixed rectangle, with the chosen section inside it
void KVAboutView::drawPanel(LLFloaterAbout& about, const LLRect& panel, S32 active)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(panel, kvui::glassFill(kGlass), true);
    dx_rect_2d(panel, withAlpha(mA, active >= 0 ? 0.30f : 0.16f), false);
    mPanelArea = panel;

    if (active != mLastActive)
    {
        mLastActive = active;
        if (active >= 0) { mPanelScroll[active] = 0; }
    }

    if (active < 0)
    {
        mPanelContentH = 0;
        placeEditor(about.licenceFilter(), LLRect(), LLRect());
        addText(mText, "Choose a section above", sm, (panel.mLeft + panel.mRight) / 2, (panel.mTop + panel.mBottom) / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
        return;
    }

    S32 content = 0;
    switch (active)
    {
    case 0: content = drawInstallation(about, panel, mPanelScroll[0]); break;
    case 1: content = drawSignature(about, panel, mPanelScroll[1]); break;
    default: content = drawLicences(about, panel, mPanelScroll[2]); break;
    }
    mPanelContentH = content;
    if (active != 2)
    {
        placeEditor(about.licenceFilter(), LLRect(), LLRect());
    }

    // a thin scroll bar when the section is taller than the panel
    const S32 visible = panel.getHeight() - 2 - (active != 2 ? mLh + 22 : 0);
    if (content > visible && active != 2)
    {
        const S32 max_scroll = content - visible;
        mPanelScroll[active] = std::clamp(mPanelScroll[active], 0, max_scroll);
        const S32 track_h = visible - 6;
        const S32 bar_h = std::max(18, track_h * visible / content);
        const S32 bar_top = panel.mTop - 4 - (track_h - bar_h) * mPanelScroll[active] / std::max(1, max_scroll);
        dx_rect_2d(LLRect(panel.mRight - 5, bar_top, panel.mRight - 3, bar_top - bar_h), withAlpha(mA, 0.55f), true);
    }
}

// [S24] this installation: the viewer's own information as a grid, and a button that copies all of it
S32 KVAboutView::drawInstallation(LLFloaterAbout& about, const LLRect& panel, S32 scroll)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    // the copy button is pinned in a strip at the bottom of the panel; only what is above it scrolls and is clipped
    const S32 fh = mLh + 22;
    const LLRect clip_rect(panel.mLeft + 1, panel.mTop - 1, panel.mRight - 1, panel.mBottom + fh + 1);
    std::unique_ptr<LLLocalClipRect> clip(new LLLocalClipRect(clip_rect));

    std::vector<std::pair<std::string, std::string>> rows;
    const LLSD& info = about.info();
    for (const InfoRow& r : kInfoRows)
    {
        if (!info.has(r.key)) { continue; }
        std::string v = info[r.key].asString();
        if (v.empty()) { continue; }
        rows.push_back({ r.label, v + r.suffix });
    }
    if (info.has("PACKETS_IN") && info["PACKETS_IN"].asReal() > 0.0)
    {
        rows.push_back({ "Packets lost", llformat("%.0f / %.0f (%.1f%%)", info["PACKETS_LOST"].asReal(), info["PACKETS_IN"].asReal(), info["PACKETS_PCT"].asReal()) });
    }

    const S32 row_h = mLh + 4;
    S32 label_w = 0;
    for (const auto& r : rows) { label_w = std::max(label_w, sm->getWidth(r.first)); }
    S32 y = panel.mTop - 10 + scroll;
    for (const auto& r : rows)
    {
        addText(mPanelText, r.first, sm, panel.mLeft + 14, y, kMute);
        addText(mPanelText, fitText(sm, r.second, panel.getWidth() - label_w - 52), sm, panel.mLeft + 14 + label_w + 16, y, kText);
        y -= row_h;
    }
    y -= 6;
    const S32 content = panel.mTop - 10 + scroll - y;
    flushText(mPanelText);
    clip.reset();

    // the strip at the bottom: a rule, the copy button and a note when it has copied
    const S32 rule_y = panel.mBottom + fh;
    dx_line_2d(panel.mLeft + 1, rule_y, panel.mRight - 1, rule_y, LLColor4(1.f, 1.f, 1.f, 0.08f));
    const S32 h = mLh + 10;
    const std::string label = "Copy system information";
    const S32 w = sm->getWidth(label) + 24;
    const LLRect copy(panel.mLeft + 14, rule_y - 6, panel.mLeft + 14 + w, rule_y - 6 - h);
    drawChip(copy, label, false, over(copy));
    Hit hit;
    hit.rect = copy;
    hit.kind = HIT_COPY_SYSTEM;
    mHits.push_back(hit);
    if ((F64)LLTimer::getElapsedSeconds() < mToastUntil && mToast != "Hash copied")
    {
        addText(mText, mToast, sm, panel.mRight - 14, copy.mTop - h / 2, kGood, LLFontDX::RIGHT, LLFontDX::VCENTER);
    }
    return content;
}

// [S24] the program's digital signature: the badge, the certificate's details, and the SHA-256 with its progress bar
S32 KVAboutView::drawSignature(LLFloaterAbout& about, const LLRect& panel, S32 scroll)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    // the copy button is pinned in a strip at the bottom of the panel; only what is above it scrolls and is clipped
    const S32 fh = mLh + 22;
    const LLRect clip_rect(panel.mLeft + 1, panel.mTop - 1, panel.mRight - 1, panel.mBottom + fh + 1);
    std::unique_ptr<LLLocalClipRect> clip(new LLLocalClipRect(clip_rect));

    const KVProgramInfo p = about.program();
    std::vector<std::pair<std::string, std::string>> rows;
    LLColor4 valid_color = kText;
    LLColor4 badge_color = kMute;
    std::string badge;
    switch (p.signature)
    {
    case KVProgramInfo::Signature::Verified:
        badge = "Signature verified"; badge_color = kGood;
        rows.push_back({ "Publisher", p.publisher.empty() ? "-" : p.publisher });
        rows.push_back({ "Issued by", p.issuer.empty() ? "-" : p.issuer });
        {
            // the certificate's dates, and how long it has left: amber under sixty days, red once it has ended
            std::string valid = p.validFrom.empty() ? std::string("-") : p.validFrom + " to " + p.validUntil;
            if (p.haveDaysLeft)
            {
                valid += p.daysLeft >= 0 ? llformat("  (%d days left)", p.daysLeft) : std::string("  (ended)");
                valid_color = p.daysLeft < 0 ? kCrit : (p.daysLeft < 60 ? kWarn : kText);
            }
            rows.push_back({ "Valid", valid });
        }
        if (!p.keyInfo.empty()) { rows.push_back({ "Key", p.keyInfo }); }
        if (!p.serial.empty()) { rows.push_back({ "Serial", p.serial }); }
        break;
    case KVProgramInfo::Signature::Unsigned:
        badge = "Not signed"; badge_color = kWarn;
        rows.push_back({ "Note", p.note });
        break;
    case KVProgramInfo::Signature::Invalid:
        badge = "Signature not accepted"; badge_color = kCrit;
        if (!p.publisher.empty()) { rows.push_back({ "Publisher", p.publisher }); }
        rows.push_back({ "Note", p.note });
        break;
    default:
        badge = "Checking..."; badge_color = kDim;
        break;
    }

    const S32 x0 = panel.mLeft + 14;
    const S32 x1 = panel.mRight - 14;
    S32 ty = panel.mTop - 12 + scroll;
    const S32 top = ty;

    {
        const S32 bw = bold->getWidth(badge) + 28;
        const LLRect b(x0, ty, x0 + bw, ty - (mLh + 8));
        dx_rect_2d(b, withAlpha(badge_color, 0.10f), true);
        dx_rect_2d(b, withAlpha(badge_color, 0.7f), false);
        fillCircle((F32)b.mLeft + 11.f, (F32)(b.mTop + b.mBottom) * 0.5f, 3.5f, badge_color);
        addText(mPanelText, badge, bold, b.mLeft + 21, (b.mTop + b.mBottom) / 2, badge_color, LLFontDX::LEFT, LLFontDX::VCENTER);
    }
    ty -= mLh + 8 + 8;

    const S32 row_h = mLh + 4;
    S32 label_w = 0;
    for (const auto& r : rows) { label_w = std::max(label_w, sm->getWidth(r.first)); }
    for (const auto& r : rows)
    {
        addText(mPanelText, r.first, sm, x0, ty, kMute);
        addText(mPanelText, fitText(sm, r.second, x1 - x0 - label_w - 16), sm, x0 + label_w + 16, ty, r.first == "Valid" ? valid_color : kText);
        ty -= row_h;
    }
    ty -= 8;

    // the SHA-256 of the program, in groups of eight, with a bar while it is being worked out
    addText(mPanelText, "SHA-256 OF THE PROGRAM", sm, x0, ty, kMute);
    ty -= mLh + 3;
    const S32 hash_lines = 2;
    const LLRect hash_box(x0, ty, x1, ty - (hash_lines * mLh + 12));
    dx_rect_2d(hash_box, kvtheme::themed(LLColor4(0.02f, 0.035f, 0.06f, 0.75f)), true);
    dx_rect_2d(hash_box, LLColor4(1.f, 1.f, 1.f, 0.08f), false);
    if (!p.sha256.empty())
    {
        std::string grouped;
        for (size_t i = 0; i < p.sha256.size(); i += 8) { grouped += p.sha256.substr(i, 8) + (i + 8 < p.sha256.size() ? " " : ""); }
        const std::vector<std::string> lines = wrapText(sm, grouped, hash_box.getWidth() - 16);
        S32 hy = hash_box.mTop - 6;
        for (size_t i = 0; i < lines.size() && (S32)i < hash_lines; ++i)
        {
            addText(mPanelText, lines[i], sm, hash_box.mLeft + 8, hy, kDim);
            hy -= mLh;
        }
    }
    else
    {
        addText(mPanelText, p.finished ? "unavailable" : "working it out...", sm, hash_box.mLeft + 8, hash_box.mTop - 6, kMute);
    }
    ty -= hash_lines * mLh + 12 + 6;
    const LLRect bar(x0, ty, x1, ty - 3);
    dx_rect_2d(bar, LLColor4(1.f, 1.f, 1.f, 0.08f), true);
    if (p.hashProgress > 0.f)
    {
        const S32 fw = std::max(1, (S32)(p.hashProgress * (F32)bar.getWidth()));
        gDX.begin(LLRender::TRIANGLE_STRIP);
        gDX.color4fv(mA.mV); gDX.vertex2f((F32)bar.mLeft, (F32)bar.mTop); gDX.vertex2f((F32)bar.mLeft, (F32)bar.mBottom);
        gDX.color4fv(mB.mV); gDX.vertex2f((F32)(bar.mLeft + fw), (F32)bar.mTop); gDX.vertex2f((F32)(bar.mLeft + fw), (F32)bar.mBottom);
        gDX.end();
    }
    ty -= 3 + 8;
    const S32 content = top - ty + 4;
    flushText(mPanelText);
    clip.reset();

    // the strip at the bottom: a rule, the copy button and a note when it has copied
    const S32 rule_y = panel.mBottom + fh;
    dx_line_2d(panel.mLeft + 1, rule_y, panel.mRight - 1, rule_y, LLColor4(1.f, 1.f, 1.f, 0.08f));
    const S32 h = mLh + 10;
    const std::string label = "Copy hash";
    const S32 w = sm->getWidth(label) + 24;
    const LLRect copy(x0, rule_y - 6, x0 + w, rule_y - 6 - h);
    drawChip(copy, label, false, over(copy) && !p.sha256.empty());
    if (!p.sha256.empty())
    {
        Hit hit;
        hit.rect = copy;
        hit.kind = HIT_COPY_HASH;
        mHits.push_back(hit);
    }
    if ((F64)LLTimer::getElapsedSeconds() < mToastUntil && mToast == "Hash copied")
    {
        addText(mText, mToast, sm, x1, copy.mTop - h / 2, kGood, LLFontDX::RIGHT, LLFontDX::VCENTER);
    }
    return content;
}

// [S24] the licences: the two statements and a filter pinned at the top, then the third-party components in a list that
// scrolls under them
S32 KVAboutView::drawLicences(LLFloaterAbout& about, const LLRect& panel, S32 scroll)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 x0 = panel.mLeft + 14;
    const S32 x1 = panel.mRight - 14;

    // pinned: the licence statements and the filter field
    const std::string para = "The S24 files written for this viewer are released under the MIT licence. The rest derives from the "
        "Second Life Viewer, copyright Linden Research, Inc., under the GNU Lesser General Public License, version 2.1, "
        "with the Linden Lab FLOSS exception. Full texts: licenses.txt in the viewer's folder.";
    const std::vector<std::string> lines = wrapText(sm, para, x1 - x0 - 4);
    S32 ty = panel.mTop - 10;
    for (const std::string& l : lines)
    {
        addText(mPanelText, l, sm, x0, ty, kDim);
        ty -= mLh;
    }
    ty -= 6;
    const LLRect clip_all(0, mViewH - mToolbarH, kWindowWidth * 4, 0);
    placeEditor(about.licenceFilter(), LLRect(x0, ty, x1, ty - 24), clip_all);
    ty -= 24 + 6;
    flushText(mPanelText);

    std::string needle = about.licenceFilter() ? about.licenceFilter()->getText() : std::string();
    LLStringUtil::toLower(needle);
    std::vector<const LicenceRow*> shown;
    for (const LicenceRow& r : kLicences)
    {
        if (!needle.empty())
        {
            std::string hay = std::string(r.name) + " " + r.notice + " " + r.tag;
            LLStringUtil::toLower(hay);
            if (hay.find(needle) == std::string::npos) { continue; }
        }
        shown.push_back(&r);
    }

    // the scrolling list under them
    const LLRect list(panel.mLeft + 1, ty, panel.mRight - 1, panel.mBottom + 1);
    const S32 row_h = 2 * mLh + 10;
    const S32 content = (S32)shown.size() * row_h;
    const S32 visible = list.getHeight();
    mPanelScroll[2] = std::clamp(mPanelScroll[2], 0, std::max(0, content - visible));
    {
        LLLocalClipRect list_clip(list);
        dx_line_2d(list.mLeft, list.mTop, list.mRight, list.mTop, LLColor4(1.f, 1.f, 1.f, 0.08f));
        if (shown.empty())
        {
            addText(mPanelText, "No component matches the filter", sm, (list.mLeft + list.mRight) / 2, list.mTop - 16, kMute, LLFontDX::HCENTER);
        }
        S32 ry = list.mTop + mPanelScroll[2];
        for (const LicenceRow* r : shown)
        {
            const LLRect row(list.mLeft, ry, list.mRight, ry - row_h);
            ry -= row_h;
            if (row.mTop < list.mBottom || row.mBottom > list.mTop) { continue; }
            dx_line_2d(row.mLeft, row.mBottom, row.mRight, row.mBottom, LLColor4(1.f, 1.f, 1.f, 0.06f));
            const S32 tag_w = sm->getWidth(r->tag) + 14;
            addText(mPanelText, r->name, bold, row.mLeft + 13, row.mTop - 5, kText);
            addText(mPanelText, fitText(sm, r->notice, row.getWidth() - 26 - tag_w - 8), sm, row.mLeft + 13, row.mTop - 5 - mLh - 1, kMute);
            const LLRect tag(row.mRight - 14 - tag_w, row.mTop - 6, row.mRight - 14, row.mTop - 6 - (mLh + 4));
            dx_rect_2d(tag, withAlpha(mB, 0.10f), true);
            dx_rect_2d(tag, withAlpha(mB, 0.5f), false);
            addText(mPanelText, r->tag, sm, (tag.mLeft + tag.mRight) / 2, (tag.mTop + tag.mBottom) / 2, mB, LLFontDX::HCENTER, LLFontDX::VCENTER);
        }
        flushText(mPanelText);
    }
    if (content > visible)
    {
        const S32 max_scroll = content - visible;
        const S32 track_h = list.getHeight() - 8;
        const S32 bar_h = std::max(18, track_h * visible / content);
        const S32 bar_top = list.mTop - 4 - (track_h - bar_h) * mPanelScroll[2] / std::max(1, max_scroll);
        dx_rect_2d(LLRect(panel.mRight - 5, bar_top, panel.mRight - 3, bar_top - bar_h), withAlpha(mA, 0.55f), true);
    }
    return 0;   // this section scrolls its list, not the whole panel
}

void KVAboutView::drawFoot(S32 y, S32 width, const AboutMetrics& M)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 x1 = width - kPad;
    const std::string link = "sourceforge.net/projects/kirstensviewers";
    const S32 lw = sm->getWidth(link) + 22;
    const LLRect r(x1 - lw, y, x1, y - M.foot_h);
    drawChip(r, link, false, over(r));
    Hit hit;
    hit.rect = r;
    hit.kind = HIT_LINK;
    hit.arg = 0;
    mHits.push_back(hit);
    addText(mText, fitText(sm, "Free and open source software", r.mLeft - kPad - 12), sm, kPad + 2, y - M.foot_h / 2, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
}

// +--------------------------------------------------------------------------+
// | FRAME AND INPUT                                                          |
// +--------------------------------------------------------------------------+

void KVAboutView::draw()
{
    LLFloaterAbout* about = getParentByType<LLFloaterAbout>();
    if (!about)
    {
        LLView::draw();
        return;
    }

    static LLCachedControl<S32> theme_pref(gSavedSettings, "KVAboutTheme", 0);
    static LLCachedControl<S32> section_pref(gSavedSettings, "KVAboutSection", -1);
    const S32 theme_ix = std::clamp((S32)theme_pref, 0, kThemeCount - 1);
    const S32 active = std::clamp((S32)section_pref, -1, kSectionCount - 1);
    themeColors(theme_ix, mA, mB);

    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const AboutMetrics M = aboutMetrics(getLocalRect().getWidth());
    mLh = M.lh;
    mBigH = LLFontDX::getFontSansSerifBig()->getLineHeight();
    mHugeH = LLFontDX::getFontSansSerifHuge()->getLineHeight();
    mToolbarH = M.toolbar_h;

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mViewH = H;
    mHits.clear();

    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    // everything is placed from the top, at fixed sizes: nothing here scrolls except inside the panel
    S32 y = H - M.toolbar_h - kPad;
    y = drawHero(*about, y, W, M);
    drawTabs(y, W, M, active);
    if (active >= 0)
    {
        y -= M.tabs_h + 6;
        // the panel takes what is between the buttons and the foot, which is its own height unless the screen was too short
        const S32 panel_h = std::max(60, y - (M.foot_h + kGap + kPad));
        const LLRect panel(kPad, y, W - kPad, y - panel_h);
        flushText(mText);
        drawPanel(*about, panel, active);
        y -= panel_h + kGap;
    }
    else
    {
        y -= M.tabs_h + kGap;
        mPanelArea = LLRect();
        mPanelContentH = 0;
        placeEditor(about->licenceFilter(), LLRect(), LLRect());
    }
    drawFoot(y, W, M);
    flushText(mText);

    // toolbar on top
    {
        const LLRect bar(0, H, W, H - M.toolbar_h);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(bar, kvui::glassFill(kBar), true);
        dx_line_2d(0, H - M.toolbar_h, W, H - M.toolbar_h, withAlpha(mA, 0.35f));
        const std::string theme_label = std::string("DISP: ") + themeName(theme_ix);
        const S32 tw = sm->getWidth(theme_label) + 16;
        addText(mText, "S24 About", bold, kPad, H - M.toolbar_h / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        const LLRect r(W - kPad - tw, H - 5, W - kPad, H - M.toolbar_h + 5);
        drawChip(r, theme_label, false, over(r));
        Hit hit;
        hit.rect = r;
        hit.kind = HIT_THEME;
        mHits.push_back(hit);
        flushText(mText);
    }

    LLView::draw();
}

bool KVAboutView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    LLFloaterAbout* about = getParentByType<LLFloaterAbout>();
    const Hit* h = hitAt(x, y);
    if (!about || !h)
    {
        return LLView::handleMouseDown(x, y, mask);
    }
    const F64 now = (F64)LLTimer::getElapsedSeconds();
    switch (h->kind)
    {
    case HIT_THEME:
        gSavedSettings.setS32("KVAboutTheme", (gSavedSettings.getS32("KVAboutTheme") + 1) % kThemeCount);
        break;
    case HIT_TAB:
        // the button of the open section closes it
        gSavedSettings.setS32("KVAboutSection", gSavedSettings.getS32("KVAboutSection") == h->arg ? -1 : h->arg);
        about->fitToSection();
        break;
    case HIT_LINK:
        LLWeb::loadURLExternal(h->arg == 1 ? kDownloadsUrl : kProjectUrl);
        break;
    case HIT_COPY_SYSTEM:
        about->copySystemInfo();
        mToast = "Copied to the clipboard";
        mToastUntil = now + 1.8;
        break;
    case HIT_COPY_HASH:
        about->copyHash();
        mToast = "Hash copied";
        mToastUntil = now + 1.8;
        break;
    }
    return true;
}

bool KVAboutView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    return true;
}

void KVAboutView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    LLView::onMouseLeave(x, y, mask);
}

// the wheel scrolls inside the panel, and only there: the rest of the window stays where it is
bool KVAboutView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    const S32 active = gSavedSettings.getS32("KVAboutSection");
    if (active >= 0 && active < kSectionCount && mPanelArea.getWidth() > 0 && mPanelArea.pointInRect(x, y))
    {
        mPanelScroll[active] = std::max(0, mPanelScroll[active] + clicks * 3 * (mLh + 4));
        return true;
    }
    return true;
}

// [S24] the height the window is given: all closed, or with the panel open
S32 LLFloaterAbout::viewHeight(S32 width, bool open) const
{
    const AboutMetrics m = aboutMetrics(width);
    return open ? m.total_h : m.base_h;
}

///----------------------------------------------------------------------------
/// LLFloaterAboutUtil
///----------------------------------------------------------------------------
void LLFloaterAboutUtil::registerFloater()
{
	LLFloaterReg::add("sl_about", "floater_about.xml",
		&LLFloaterReg::build<LLFloaterAbout>);
}

void LLFloaterAboutUtil::checkUpdatesAndNotify()
{
    LLFloaterAbout::setUpdateListener();
}

