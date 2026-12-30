/**
 * @file llwindowwin32.h
 * @brief Windows implementation of LLWindow class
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

#ifndef LL_LLWINDOWWIN32_H
#define LL_LLWINDOWWIN32_H

 // Limit Windows API to small and manageable set.
#include "llwin32headers.h"

#include "llwindow.h"
#include "llwindowcallbacks.h"
#include "lldragdropwin32.h"
#include "llthread.h"
#include "llthreadsafequeue.h"
#include "llmutex.h"
#include "workqueue.h"
#include <thread>

#pragma once
#include "llwin32headers.h" // S24

// -----------------------------------------------------------------------------
// S24: UIPI shim � allow WM_CLOSE + custom shutdown msg on Win11+
// -----------------------------------------------------------------------------
void AllowShutdownMessages(HWND hwnd);

// S24 Define custom message for async hostname resolution
constexpr UINT LL_WM_HOST_RESOLVED = WM_APP + 1;

// S24 Function pointer type for message callbacks
using LLW32MsgCallback = void(*)(const MSG&);

// S24 Function prototype for handling window messages
void processWindowMessage(const MSG& msg, LLW32MsgCallback callback);

struct LLImeCompositionSnapshot;

class LLWindowWin32 : public LLWindow
{
public:
    void show() override;
    void hide() override;
    void close() override;
    bool getVisible() override;
    bool getMinimized() override;
	bool getMaximized() override;
	bool maximize() override;
	void minimize() override;
	void restore() override;
	/*virtual*/ bool getFullscreen();
	bool getBorderless() override { return mBorderless; } // S24: Return borderless mode status
	bool getPosition(LLCoordScreen *position) override;
    bool getSize(LLCoordScreen *size) override;
    bool getSize(LLCoordWindow *size) override;
    bool setPosition(LLCoordScreen position) override;
    bool setSizeImpl(LLCoordScreen size) override;
    bool setSizeImpl(LLCoordWindow size) override;
    bool switchContext(bool fullscreen, const LLCoordScreen &size, bool enable_vsync, const LLCoordScreen * const posp = NULL) override;
    void setTitle(const std::string title) override;
    void toggleVSync(bool enable_vsync) override;
    void setMainThreadMMCSSBoost(bool high) override;
    bool setCursorPosition(LLCoordWindow position) override;
    bool getCursorPosition(LLCoordWindow *position) override;
    bool getCursorDelta(LLCoordCommon* delta) override;
    /*virtual*/ bool isWrapMouse() const override { return !mAbsoluteCursorPosition; };
    void showCursor() override;
    void hideCursor() override;
    void showCursorFromMouseMove() override;
    void hideCursorUntilMouseMove() override;
    bool isCursorHidden() override;
    void updateCursor() override;
    ECursorType getCursor() const override;
    void captureMouse() override;
    void releaseMouse() override;
    void setMouseClipping( bool b ) override;
    bool isClipboardTextAvailable() override;
    bool pasteTextFromClipboard(LLWString &dst) override;
    bool copyTextToClipboard(const LLWString &src) override;
    void flashIcon(F32 seconds) override;
    F32 getGamma() override;
    bool setGamma(const F32 gamma) override; // Set the gamma
    void setFSAASamples(const U32 fsaa_samples) override;
    U32 getFSAASamples() override;
    bool restoreGamma() override;            // Restore original gamma table (before updating gamma)
    ESwapMethod getSwapMethod() override { return mSwapMethod; }
    void gatherInput(bool app_has_focus) override;
    void delayInputProcessing() override;
    void swapBuffers() override;

	// handy coordinate space conversion routines
    bool convertCoords(LLCoordScreen from, LLCoordWindow *to) override;
    bool convertCoords(LLCoordWindow from, LLCoordScreen *to) override;
    bool convertCoords(LLCoordWindow from, LLCoordYUp *to) override;
    bool convertCoords(LLCoordYUp from, LLCoordWindow *to) override;
    bool convertCoords(LLCoordScreen from, LLCoordYUp *to) override;
    bool convertCoords(LLCoordYUp from, LLCoordScreen *to) override;

    LLWindowResolution* getSupportedResolutions(S32 &num_resolutions) override;
    F32 getNativeAspectRatio() override;
    F32 getPixelAspectRatio() override;
    void setNativeAspectRatio(F32 ratio) override { mOverrideAspectRatio = ratio; }

    bool dialogColorPicker(F32 *r, F32 *g, F32 *b ) override;

	void *getPlatformWindow() override;
	void bringToFront() override;
	void focusClient() override;

	void allowLanguageTextInput(LLPreeditor *preeditor, bool b) override;
    void setLanguageTextInput( const LLCoordYUp & pos ) override;
    void updateLanguageTextInputArea() override;
    void interruptLanguageTextInput() override;
    void spawnWebBrowser(const std::string& escaped_url, bool async) override;

    F32 getSystemUISize() override;

	LLWindowCallbacks::DragNDropResult completeDragNDropRequest(const LLCoordYUp gl_coord, const MASK mask, LLWindowCallbacks::DragNDropAction action, const std::string url);

    static std::vector<std::string> getDisplaysResolutionList();
    static std::vector<std::string> getDynamicFallbackFontList();
    static void setDPIAwareness();

    void* getDirectInput8() override;
	/*virtual*/ bool getInputDevices(U32 device_type_filter,
		std::function<bool(std::string&, LLSD&, void*)> osx_callback,
		void* win_callback,
                                     void* userdata) override;

	U32 getRawWParam() { return mRawWParam; }


protected:
	LLWindowWin32(LLWindowCallbacks* callbacks,
		const std::string& title, const std::string& name, int x, int y, int width, int height, U32 flags,
		bool fullscreen, bool clearBg, bool enable_vsync, bool use_gl,
		bool ignore_pixel_depth, U32 fsaa_samples, U32 max_cores, F32 max_gl_version, bool borderless = false);
	~LLWindowWin32();

	void    initCursors();
	HCURSOR loadColorCursor(LPCTSTR name);
	bool    isValid();
    void    setThreadPriorityHigh();
    void    setThreadPriorityNormal();
	void    moveWindow(const LLCoordScreen& position, const LLCoordScreen& size);
	virtual LLSD    getNativeKeyData();

	// Changes display resolution. Returns true if successful
	bool    setDisplayResolution(S32 width, S32 height, S32 refresh);

	// Go back to last fullscreen display resolution.
	bool    setFullscreenResolution();

	// Restore the display resolution to its value before we ran the app.
	bool    resetDisplayResolution();

	bool    shouldPostQuit() { return mPostQuit; }

	void    fillCandidateForm(const LLCoordYUp& caret, const LLRect& bounds, CANDIDATEFORM* form);
	void    fillCharPosition(const LLCoordYUp& caret, const LLRect& bounds, const LLRect& control, IMECHARPOSITION* char_position);
	void    fillCompositionLogfont(LOGFONT* logfont);
	U32     fillReconvertString(const LLWString& text, S32 focus, S32 focus_length, RECONVERTSTRING* reconvert_string);
	void    handleStartCompositionMessage();
	void    handleCompositionMessage(const LLImeCompositionSnapshot& snapshot);
    bool    handleImeRequests(WPARAM request, LPARAM param, LRESULT* result);
    bool    rememberImeCaret();    // [S24] main thread
    bool    getImeCaret(LLCoordYUp& caret, LLRect& bounds, LLRect& control);

	// #5611: Discrete GPU selection for hybrid graphics systems
	static void selectHighPerformanceAdapter();
	bool detectGPUChange() const;

protected:
	//
	// Platform specific methods
	//

	bool    getClientRectInScreenSpace(RECT* rectp);

	static LRESULT CALLBACK mainWindowProc(HWND h_wnd, UINT u_msg, WPARAM w_param, LPARAM l_param);

	//
	// Platform specific variables
	//
	WCHAR* mWindowTitle;
	WCHAR* mWindowClassName;

	HWND        mWindowHandle = 0;  // window handle
	HDC         mhDC = 0;           // Windows Device context handle
	HINSTANCE   mhInstance;     // handle to application instance
	RECT        mOldMouseClip;  // Screen rect to which the mouse cursor was globally constrained before we changed it in clipMouse()
	WPARAM      mLastSizeWParam;
	F32         mOverrideAspectRatio;
	F32         mNativeAspectRatio;

	HCURSOR     mCursor[UI_CURSOR_COUNT];  // Array of all mouse cursors
	LLCoordWindow mCursorPosition;  // mouse cursor position, should only be mutated on main thread
    bool        mAbsoluteCursorPosition; // true if last position was received in absolute coordinates.
	LLMutex mRawMouseMutex;
	RAWINPUTDEVICE mRawMouse;
	LLCoordWindow mLastCursorPosition; // mouse cursor position from previous frame
	LLCoordCommon mRawMouseDelta; // raw mouse delta according to window thread
	LLCoordCommon mMouseFrameDelta; // how much the mouse moved between the last two calls to gatherInput

	MASK        mMouseMask;

	static bool sIsClassRegistered; // has the window class been registered?

	F32         mCurrentGamma;
	U32         mFSAASamples;
	U32         mMaxCores; // for debugging only -- maximum number of CPU cores to use, or 0 for no limit
	F32         mMaxGLVersion; // maximum OpenGL version to attempt to use (clamps to 3.2 - 4.6)
	WORD        mPrevGammaRamp[3][256];
	WORD        mCurrentGammaRamp[3][256];
	bool        mCustomGammaSet;

	LPWSTR      mIconResource;
    LPWSTR      mIconSmallResource;
	bool        mInputProcessingPaused;

	// The following variables are for Language Text Input control.
	// They are all static, since one context is shared by all LLWindowWin32
	// instances.
	static bool     sLanguageTextInputAllowed;
	static bool     sWinIMEOpened;
	static HKL      sWinInputLocale;
	static DWORD    sWinIMEConversionMode;
	static DWORD    sWinIMESentenceMode;
	static LLCoordWindow sWinIMEWindowPosition;
	// [S24] text cursor as last measured on the main thread, read by the window thread for IME
	// requests: measuring text there can create glyphs on the graphics device
	LLMutex          mImeCaretMutex;
	LLCoordYUp       mLanguageTextInputPoint;
	LLRect          mLanguageTextInputArea;
	LLRect          mLanguageTextInputControl;
	bool             mImeCaretValid = false;

	LLPreeditor* mPreeditor;

	LLDragDropWin32* mDragDrop;

	U32             mKeyCharCode;
	U32             mKeyScanCode;
	U32             mKeyVirtualKey;
	U32             mRawMsg;
	U32             mRawWParam;
	U32             mRawLParam;

	bool            mMouseVanish;


    // Cached values of GetWindowRect and GetClientRect to be used by app thread
    void updateWindowRect();
    RECT mRect;
    RECT mClientRect;

	void updateWindowTheme();
	bool isSystemAppDarkMode();
	void setCustomIcon();
	bool mCurrentDarkMode { false };
	bool mBorderless { false }; // S24: Borderless window mode

	// S24: Borderless window maximize/restore
	void maximizeBorderless();
	void restoreBorderless();
	RECT mRestoreRect { 0, 0, 0, 0 }; // Saved position for restoring from maximized
	bool mBorderlessMaximized { false }; // Track if borderless window is "maximized"

	HANDLE      mMMCSSHandle = nullptr; // MMCSS registration for the main/render thread; reverted in destructor

	// S24: CPU Sets core reservation (RenderReserveCoresForMainThread /
	// RenderPreferredCoresOverride) lives in llwindowwin32.cpp's free
	// functions (resolvePreferredCores()/reserveCpuSetsForThread()) rather
	// than as members here - no per-instance state needed, see constructor.

	struct LLWindowWin32Thread;
	LLWindowWin32Thread* mWindowThread = nullptr;
	LLThreadSafeQueue<std::function<void()>> mFunctionQueue;
	LLThreadSafeQueue<std::function<void()>> mMouseQueue;
	void post(const std::function<void()>& func);
	void postMouseButtonEvent(const std::function<void()>& func);
	void recreateWindow(RECT window_rect, DWORD dw_ex_style, DWORD dw_style);
	void kickWindowThread(HWND windowHandle = 0);
	// Sets up the DX11 device/swapchain for mWindowHandle. See DXDevice,
	// DXSwapChain, DXContext (indra/dxrender/device).
	bool initDX11Context(const LLCoordScreen& size, bool enable_vsync);

	friend class LLWindowManager;
};

class LLSplashScreenWin32 : public LLSplashScreen
{
public:
	LLSplashScreenWin32();
	virtual ~LLSplashScreenWin32();

	/*virtual*/ void showImpl();
	/*virtual*/ void updateImpl(const std::string& mesg);
	/*virtual*/ void hideImpl();

#if LL_WINDOWS
	static LRESULT CALLBACK windowProc(HWND h_wnd, UINT u_msg,
		WPARAM w_param, LPARAM l_param);
#endif

private:
#if LL_WINDOWS
	HWND mWindow;
	// S24: dedicated message-pump thread for this one window, decoupled
	// from LLAppViewer::init()'s long synchronous startup work on the
	// calling thread - see showImpl()/hideImpl() in the .cpp for why.
	std::thread mSplashThread;
#endif
};

extern LLW32MsgCallback gAsyncMsgCallback;
extern LPWSTR gIconResource;
extern LPWSTR gIconSmallResource;

S32 OSMessageBoxWin32(const std::string& text, const std::string& caption, U32 type);

#endif //LL_LLWINDOWWIN32_H
