/**
 * @file llwindowwin32.cpp
 * @brief Platform-dependent implementation of llwindow
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * !!! Furthur Enhanced and Modernised S24 - Kirstenlee Cinquetti !!!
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

#include "linden_common.h"
#define WIN32_LEAN_AND_MEAN  // Prevents extra headers, including old Winsock
#include "llwin32headers.h"
#include <winbase.h>
#include <winsock2.h>
#include <vector>
#include <unordered_map>
#include <set>
#include <cstring>

#if LL_WINDOWS && !LL_MESA_HEADLESS

#include "llwindowwin32.h"
#include "llgamecontrol.h"

 // LLWindow library includes
#include "llkeyboardwin32.h"
#include "lldragdropwin32.h"
#include "llpreeditor.h"
#include "llwindowcallbacks.h"

// Linden library includes
#include "llerror.h"
#include "llexception.h"
#include "llfasttimer.h"
#include "llgl.h"
#include "llstring.h"
#include "lldir.h"
#include "llsdutil.h"
#include "llsys.h"
#include "llhlslshader.h"
#include "llthreadsafequeue.h"
#include "stringize.h"
#include "llframetimer.h"

// System includes
#include <commdlg.h>
#include <WinUser.h>
#include <mapi.h>
#include <process.h>    // for _spawn
#include <shellapi.h>
#include <fstream>
#include <Imm.h>
#include <iomanip>
#include <future>
#include <thread>
#include <sstream>
#include <utility>                  // std::pair
#include <cstring>                  // std::memcpy (IME composition snapshot)
#include <chrono>

#include <dxgi1_4.h>  // DXGI VRAM query (checkDXMem)
#include <d3d11.h>    // D3D11 for discrete GPU selection (#5611)
#include "DXDevice.h"
#include "DXSwapChain.h"
#include "DXContext.h"
#include <timeapi.h>
#include <avrt.h>       // MMCSS (Multimedia Class Scheduler Service)

#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "d3d11.lib")

// Require DirectInput version 8
#define DIRECTINPUT_VERSION 0x0800

#include <dinput.h>
#include <Dbt.h>
#include <InitGuid.h> // needed for llurlentry test to build on some systems
#pragma comment(lib, "dxguid.lib") // needed for llurlentry test to build on some systems
#pragma comment(lib, "dinput8")

#pragma comment(lib, "UxTheme.lib")
#pragma comment(lib, "Dwmapi.lib")
#include <Uxtheme.h>
#include <dwmapi.h> // needed for DwmSetWindowAttribute to set window theme

const S32   MAX_MESSAGE_PER_UPDATE = 20;
const S32   BITS_PER_PIXEL = 32;
const S32   MAX_NUM_RESOLUTIONS = 32;
const F32   ICON_FLASH_TIME = 0.5f;

#ifndef USER_DEFAULT_SCREEN_DPI
#define USER_DEFAULT_SCREEN_DPI 96 // Win7
#endif

#ifndef WM_DWMCOLORIZATIONCOLORCHANGED
#define WM_DWMCOLORIZATIONCOLORCHANGED 0x0320
#endif

// Private WM_USER sub-messages used for inter-thread signalling
const UINT WM_DUMMY_         = WM_USER + 0x0017; // wake window thread out of GetMessage()
const UINT WM_POST_FUNCTION_ = WM_USER + 0x0018; // dispatch a posted std::function<void()>

extern bool gDebugWindowProc;

static std::thread::id sWindowThreadId;
static std::thread::id sMainThreadId;

#if 1 // flip to zero to enable assertions for functions being called from wrong thread
#define ASSERT_MAIN_THREAD()
#define ASSERT_WINDOW_THREAD()
#else
#define ASSERT_MAIN_THREAD() llassert(LLThread::currentID() == sMainThreadId)
#define ASSERT_WINDOW_THREAD() llassert(LLThread::currentID() == sWindowThreadId)
#endif


LPWSTR gIconResource = IDI_APPLICATION;
LPWSTR gIconSmallResource = IDI_APPLICATION;

namespace
{
	LPDIRECTINPUT8 gDirectInput8 = nullptr; // DirectInput8 interface, initialised in LLWindowWin32 ctor
}

// #5611: D3D11 discrete GPU selection globals
namespace
{
	HMODULE gD3D11Library = nullptr;
	ID3D11Device* gD3D11Device = nullptr;
	ID3D11DeviceContext* gD3D11Context = nullptr;
	LUID gExpectedAdapterLUID = { 0, 0 };
}

LLW32MsgCallback gAsyncMsgCallback = NULL;

#ifndef DPI_ENUMS_DECLARED

typedef enum PROCESS_DPI_AWARENESS {
	PROCESS_DPI_UNAWARE = 0,
	PROCESS_SYSTEM_DPI_AWARE = 1,
	PROCESS_PER_MONITOR_DPI_AWARE = 2
} PROCESS_DPI_AWARENESS;

typedef enum MONITOR_DPI_TYPE {
	MDT_EFFECTIVE_DPI = 0,
	MDT_ANGULAR_DPI = 1,
	MDT_RAW_DPI = 2,
	MDT_DEFAULT = MDT_EFFECTIVE_DPI
} MONITOR_DPI_TYPE;

#endif

typedef HRESULT(STDAPICALLTYPE* SetProcessDpiAwarenessType)(_In_ PROCESS_DPI_AWARENESS value);

typedef HRESULT(STDAPICALLTYPE* GetProcessDpiAwarenessType)(
	_In_ HANDLE hprocess,
	_Out_ PROCESS_DPI_AWARENESS* value);

typedef HRESULT(STDAPICALLTYPE* GetDpiForMonitorType)(
	_In_ HMONITOR hmonitor,
	_In_ MONITOR_DPI_TYPE dpiType,
	_Out_ UINT* dpiX,
	_Out_ UINT* dpiY);

typedef enum PREFERRED_APP_MODE
{
    DEFAULT,
    ALLOW_DARK,
    FORCE_DARK,
    FORCE_LIGHT,
    MAX
} PREFERRED_APP_MODE;

typedef PREFERRED_APP_MODE(WINAPI* fnSetPreferredAppMode)(PREFERRED_APP_MODE mode);

// S24: CPU Sets core-reservation settings, same extern-global pattern as
// gRenderProcessQoS (declared further below, same reason - llwindow can't
// see gSavedSettings). gRenderPreferredCoresOverride is a comma/range
// core-index list (e.g. "16-31") that takes absolute precedence over
// auto-detection when non-empty - see resolvePreferredCores() below. Needed
// because detectPreferredCores() has no reliable way to confirm AMD
// dual-CCD X3D V-Cache placement without user verification; see
// RenderPreferredCoresOverride's settings comment.
extern bool gRenderReserveCoresForMainThread;
extern std::string gRenderPreferredCoresOverride;

//
// Helper: CPUID vendor-string check. Used to decide which preferred-core
// heuristic actually applies - see detectPreferredCores() below.
//
static bool isAmdVendor()
{
	int cpu_info[4] = { 0 };
	__cpuid(cpu_info, 0);
	char vendor[13];
	memcpy(vendor, &cpu_info[1], 4);
	memcpy(vendor + 4, &cpu_info[3], 4);
	memcpy(vendor + 8, &cpu_info[2], 4);
	vendor[12] = 0;
	return memcmp(vendor, "AuthenticAMD", 12) == 0;
}

//
// Helper: AMD dual-CCD 3D V-Cache detection. Unlike Intel's P-core/E-core
// split, both CCDs on an X3D part (e.g. 7950X3D/9950X3D) have IDENTICAL
// cores - the asymmetry is pure L3 cache size (e.g. ~96MB vs ~32MB), not
// microarchitecture, so EfficiencyClass (which Microsoft documents as only
// meaningful on "a heterogeneous set of cores") is not a confirmed signal
// for this. Windows exposes CCD boundaries for free via L3 cache-sharing
// domains instead: each RelationCache/Level-3 record's GroupMask is exactly
// the set of logical processors sharing that physical L3 instance, which on
// Zen is one CCD. Compare CacheSize across the resulting domains - no CPUID
// leaf-parsing or AMD chipset driver required. Returns empty if there's no
// clear two-domain size asymmetry (non-X3D Ryzen, single-CCD X3D like the
// 7800X3D/9800X3D, EPYC, etc.) - caller falls back to the EfficiencyClass
// heuristic in that case.
//
static std::vector<DWORD> detectAmdVCacheCores()
{
	std::vector<DWORD> result;

	DWORD buffer_size = 0;
	GetLogicalProcessorInformationEx(RelationCache, nullptr, &buffer_size);
	if (buffer_size == 0) return result;

	std::vector<BYTE> buffer(buffer_size);
	auto* info = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data());

	if (!GetLogicalProcessorInformationEx(RelationCache, info, &buffer_size))
		return result;

	struct L3Group { DWORD cache_size; std::vector<DWORD> cores; };
	std::vector<L3Group> groups;

	DWORD offset = 0;
	while (offset < buffer_size)
	{
		auto* current = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + offset);

		if (current->Relationship == RelationCache && current->Cache.Level == 3)
		{
			L3Group group;
			group.cache_size = current->Cache.CacheSize;

			WORD group_count = current->Cache.GroupCount;
			if (group_count <= 1)
			{
				KAFFINITY mask = current->Cache.GroupMask.Mask;
				for (int bit = 0; bit < 64; bit++)
				{
					if (mask & (1ULL << bit))
						group.cores.push_back((DWORD)bit);
				}
			}
			else
			{
				// Multi-group (>64 logical processors total) systems - not the
				// consumer-desktop X3D case this targets; best-effort only,
				// same simplifying scope as detectPreferredCores() below.
				for (WORD g = 0; g < group_count; ++g)
				{
					KAFFINITY mask = current->Cache.GroupMasks[g].Mask;
					for (int bit = 0; bit < 64; bit++)
					{
						if (mask & (1ULL << bit))
							group.cores.push_back((DWORD)bit);
					}
				}
			}

			if (!group.cores.empty())
				groups.push_back(group);
		}

		offset += current->Size;
	}

	// Exactly two L3 domains with a meaningfully larger one (>25% bigger) =
	// the dual-CCD X3D pattern. One domain, or two near-equal domains, means
	// there's nothing to prefer.
	if (groups.size() == 2 && groups[0].cache_size > 0 && groups[1].cache_size > 0)
	{
		const L3Group& bigger = (groups[0].cache_size >= groups[1].cache_size) ? groups[0] : groups[1];
		const L3Group& smaller = (groups[0].cache_size >= groups[1].cache_size) ? groups[1] : groups[0];
		if ((F32)bigger.cache_size / (F32)smaller.cache_size > 1.25f)
		{
			result = bigger.cores;
		}
	}

	return result;
}

//
// Helper: Detect preferred cores (P-cores on Intel, V-Cache CCD on AMD)
//
static std::vector<DWORD> detectPreferredCores()
{
	if (isAmdVendor())
	{
		std::vector<DWORD> amd_cores = detectAmdVCacheCores();
		if (!amd_cores.empty())
			return amd_cores;
		// No confirmed dual-CCD size asymmetry - fall through to the
		// EfficiencyClass heuristic below (harmless on AMD: all cores
		// typically report EfficiencyClass 0, so it returns "everything",
		// i.e. no meaningful restriction, same as today).
	}

	std::vector<DWORD> preferred_cores;
	preferred_cores.reserve(16); // Reserve space to avoid reallocs

	DWORD buffer_size = 0;
	GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &buffer_size);
	if (buffer_size == 0) return preferred_cores;

	std::vector<BYTE> buffer(buffer_size);
	auto* info = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data());

	if (!GetLogicalProcessorInformationEx(RelationProcessorCore, info, &buffer_size))
		return preferred_cores;

	DWORD offset = 0;
	DWORD logical_processor_index = 0;

	while (offset < buffer_size)
	{
		auto* current = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + offset);

		if (current->Relationship == RelationProcessorCore)
		{
			// EfficiencyClass: 0 = P-core/V-Cache, 1 = E-core
			BYTE efficiency_class = current->Processor.EfficiencyClass;

			for (WORD group = 0; group < current->Processor.GroupCount; group++)
			{
				KAFFINITY mask = current->Processor.GroupMask[group].Mask;
				for (int bit = 0; bit < 64; bit++)
				{
					if (mask & (1ULL << bit))
					{
						if (efficiency_class == 0)
							preferred_cores.push_back(logical_processor_index);
						logical_processor_index++;
					}
				}
			}
		}

		offset += current->Size;
	}

	return preferred_cores;
}

//
// Helper: parses a comma/range core-index list, e.g. "16-31,40" ->
// {16,17,...,31,40}. Used by RenderPreferredCoresOverride.
//
static std::vector<DWORD> parseCoreList(const std::string& spec)
{
	std::vector<DWORD> cores;
	size_t pos = 0;
	while (pos < spec.size())
	{
		size_t comma = spec.find(',', pos);
		std::string token = spec.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
		size_t dash = token.find('-');
		if (dash != std::string::npos)
		{
			int lo = atoi(token.substr(0, dash).c_str());
			int hi = atoi(token.substr(dash + 1).c_str());
			for (int i = llmin(lo, hi); i <= llmax(lo, hi); ++i)
			{
				cores.push_back((DWORD)i);
			}
		}
		else if (!token.empty())
		{
			cores.push_back((DWORD)atoi(token.c_str()));
		}
		if (comma == std::string::npos) break;
		pos = comma + 1;
	}
	return cores;
}

//
// Helper: resolves the final preferred-core list - RenderPreferredCoresOverride
// takes absolute precedence over auto-detection when it parses to at least
// one core index.
//
static std::vector<DWORD> resolvePreferredCores()
{
	if (!gRenderPreferredCoresOverride.empty())
	{
		std::vector<DWORD> overridden = parseCoreList(gRenderPreferredCoresOverride);
		if (!overridden.empty())
		{
			LL_INFOS("Window") << "Using RenderPreferredCoresOverride: " << gRenderPreferredCoresOverride << LL_ENDL;
			return overridden;
		}
		LL_WARNS("Window") << "RenderPreferredCoresOverride is set but did not parse to any core indices - falling back to auto-detection" << LL_ENDL;
	}
	return detectPreferredCores();
}

//
// Helper: reserves `preferred_cores` (logical processor indices) for `thread`
// via the Windows CPU Sets API, and pushes every other thread in the process
// (including SMT siblings of the reserved cores) onto the remaining cores as
// the process default. Structural, not priority-based: this does not fight
// for scheduling priority, it constrains which logical processors each
// thread is eligible to run on. Non-fatal no-op on any failure (older
// Windows, or any API error) - never blocks startup.
//
static void reserveCpuSetsForThread(HANDLE thread, const std::vector<DWORD>& preferred_cores)
{
	if (preferred_cores.empty())
		return;

	ULONG len = 0;
	GetSystemCpuSetInformation(nullptr, 0, &len, GetCurrentProcess(), 0);
	if (len == 0)
		return;

	std::vector<BYTE> buffer(len);
	auto* info = reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buffer.data());
	if (!GetSystemCpuSetInformation(info, len, &len, GetCurrentProcess(), 0))
		return;

	// Map logical processor index -> {CpuSet.Id, CoreIndex} (CoreIndex is
	// what lets us exclude SMT siblings of the reserved cores below).
	std::unordered_map<DWORD, ULONG> lp_to_id;
	std::unordered_map<DWORD, BYTE> lp_to_core;

	DWORD offset = 0;
	while (offset < len)
	{
		auto* cur = reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buffer.data() + offset);
		if (cur->Type == CpuSetInformation)
		{
			lp_to_id[cur->CpuSet.LogicalProcessorIndex] = cur->CpuSet.Id;
			lp_to_core[cur->CpuSet.LogicalProcessorIndex] = cur->CpuSet.CoreIndex;
		}
		offset += cur->Size;
	}

	std::vector<ULONG> reserved_ids;
	std::set<BYTE> reserved_core_indices;
	for (DWORD lp : preferred_cores)
	{
		auto it = lp_to_id.find(lp);
		if (it != lp_to_id.end())
		{
			reserved_ids.push_back(it->second);
			reserved_core_indices.insert(lp_to_core[lp]);
		}
	}

	if (reserved_ids.empty())
		return;

	if (!SetThreadSelectedCpuSets(thread, reserved_ids.data(), (ULONG)reserved_ids.size()))
	{
		LL_WARNS("Window") << "SetThreadSelectedCpuSets failed: 0x" << std::hex << GetLastError() << LL_ENDL;
		return;
	}

	std::vector<ULONG> background_ids;
	for (auto& kv : lp_to_id)
	{
		DWORD lp = kv.first;
		if (reserved_core_indices.count(lp_to_core[lp]))
			continue; // reserved core, or its SMT sibling
		background_ids.push_back(kv.second);
	}

	if (!background_ids.empty())
	{
		if (!SetProcessDefaultCpuSets(GetCurrentProcess(), background_ids.data(), (ULONG)background_ids.size()))
		{
			LL_WARNS("Window") << "SetProcessDefaultCpuSets failed: 0x" << std::hex << GetLastError() << LL_ENDL;
		}
	}
}

//
// LLWindowWin32
//

void show_window_creation_error(const std::string& title)
{
	LL_WARNS("Window") << title << LL_ENDL;
}

// S24: identifies whether a WM_ACTIVATEAPP deactivation (l_param's thread id)
// belongs to this same process - i.e. a native dialog on its own worker
// thread, not another application. Used to keep the viewer window from
// reacting to focus moving to its own owned dialogs.
static bool is_thread_from_current_process(DWORD thread_id)
{
	HANDLE thread_handle = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, thread_id);
	if (!thread_handle)
	{
		return false;
	}

	const DWORD process_id = GetProcessIdOfThread(thread_handle);
	CloseHandle(thread_handle);
	return process_id == GetCurrentProcessId();
}

HGLRC SafeCreateContext(HDC& hdc)
{
	__try
	{
		return wglCreateContext(hdc);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return NULL;
	}
}

GLuint SafeChoosePixelFormat(HDC& hdc, const PIXELFORMATDESCRIPTOR* ppfd)
{
	__try
	{
		return ChoosePixelFormat(hdc, ppfd);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		// convert to C++ styled exception
		// C exception don't allow classes, so it's a regular char array
		char integer_string[32];
		sprintf(integer_string, "SEH, code: %lu\n", GetExceptionCode());
		throw std::exception(integer_string);
	}
}

//static
bool LLWindowWin32::sIsClassRegistered = false;

bool    LLWindowWin32::sLanguageTextInputAllowed = true;
bool    LLWindowWin32::sWinIMEOpened = false;
HKL     LLWindowWin32::sWinInputLocale = 0;
DWORD   LLWindowWin32::sWinIMEConversionMode = IME_CMODE_NATIVE;
DWORD   LLWindowWin32::sWinIMESentenceMode = IME_SMODE_AUTOMATIC;
LLCoordWindow LLWindowWin32::sWinIMEWindowPosition(-1,-1);
HMODULE LLWindowWin32::sGLDLLHandle = nullptr;

static HWND sWindowHandleForMessageBox = NULL;

// S24: real process/thread QoS tier (0=Eco/1=Normal/2=High), set by
// LLAppViewerWin32::initWindow() from RenderProcessQoS (gSavedSettings)
// before this window is constructed - llwindow can't see gSavedSettings
// directly (newview links against llwindow, not the reverse), so this is
// a plain extern global rather than threading a new parameter through
// LLWindowManager::createWindow()'s cross-platform signature.
extern S32 gRenderProcessQoS;

// The following class LLWinImm delegates Windows IMM APIs.
// It was originally introduced to support US Windows XP, on which we needed
// to dynamically load IMM32.DLL and use GetProcAddress to resolve its entry
// points. Now that that's moot, we retain this wrapper only for hooks for
// metrics.

class LLWinImm
{
public:
	static bool     isAvailable() { return true; }

public:
	// Wrappers for IMM API.
	static bool     isIME(HKL hkl);
	static HIMC     getContext(HWND hwnd);
	static bool     releaseContext(HWND hwnd, HIMC himc);
	static bool     getOpenStatus(HIMC himc);
	static bool     setOpenStatus(HIMC himc, bool status);
	static bool     getConversionStatus(HIMC himc, LPDWORD conversion, LPDWORD sentence);
	static bool     setConversionStatus(HIMC himc, DWORD conversion, DWORD sentence);
	static bool     getCompositionWindow(HIMC himc, LPCOMPOSITIONFORM form);
	static bool     setCompositionWindow(HIMC himc, LPCOMPOSITIONFORM form);
	static LONG     getCompositionString(HIMC himc, DWORD index, LPVOID data, DWORD length);
	static bool     setCompositionString(HIMC himc, DWORD index, LPVOID pComp, DWORD compLength, LPVOID pRead, DWORD readLength);
	static bool     setCompositionFont(HIMC himc, LPLOGFONTW logfont);
	static bool     setCandidateWindow(HIMC himc, LPCANDIDATEFORM candidate_form);
	static bool     notifyIME(HIMC himc, DWORD action, DWORD index, DWORD value);
};

// static
bool    LLWinImm::isIME(HKL hkl)
{
	return ImmIsIME(hkl);
}

// static
HIMC        LLWinImm::getContext(HWND hwnd)
{
	return ImmGetContext(hwnd);
}

//static
bool        LLWinImm::releaseContext(HWND hwnd, HIMC himc)
{
	return ImmReleaseContext(hwnd, himc);
}

// static
bool        LLWinImm::getOpenStatus(HIMC himc)
{
	return ImmGetOpenStatus(himc);
}

// static
bool        LLWinImm::setOpenStatus(HIMC himc, bool status)
{
	return ImmSetOpenStatus(himc, status);
}

// static
bool        LLWinImm::getConversionStatus(HIMC himc, LPDWORD conversion, LPDWORD sentence)
{
	return ImmGetConversionStatus(himc, conversion, sentence);
}

// static
bool        LLWinImm::setConversionStatus(HIMC himc, DWORD conversion, DWORD sentence)
{
	return ImmSetConversionStatus(himc, conversion, sentence);
}

// static
bool        LLWinImm::getCompositionWindow(HIMC himc, LPCOMPOSITIONFORM form)
{
	return ImmGetCompositionWindow(himc, form);
}

// static
bool        LLWinImm::setCompositionWindow(HIMC himc, LPCOMPOSITIONFORM form)
{
	return ImmSetCompositionWindow(himc, form);
}

// static
LONG        LLWinImm::getCompositionString(HIMC himc, DWORD index, LPVOID data, DWORD length)
{
	return ImmGetCompositionString(himc, index, data, length);
}

// static
bool        LLWinImm::setCompositionString(HIMC himc, DWORD index, LPVOID pComp, DWORD compLength, LPVOID pRead, DWORD readLength)
{
	return ImmSetCompositionString(himc, index, pComp, compLength, pRead, readLength);
}

// static
bool        LLWinImm::setCompositionFont(HIMC himc, LPLOGFONTW pFont)
{
	return ImmSetCompositionFont(himc, pFont);
}

// static
bool        LLWinImm::setCandidateWindow(HIMC himc, LPCANDIDATEFORM form)
{
	return ImmSetCandidateWindow(himc, form);
}

// static
bool        LLWinImm::notifyIME(HIMC himc, DWORD action, DWORD index, DWORD value)
{
	return ImmNotifyIME(himc, action, index, value);
}

// S24 BACKPORT (upstream #6406): capture IME composition data while handling
// WM_IME_COMPOSITION. IMM32 composition state is mutable, so reading it later
// from the queued application-thread callback can associate a notification
// with newer state than the one that actually triggered it.
enum class LLImeFieldStatus
{
    Absent,
    NoContext,
    Error,
    Empty,
    Value
};

struct LLImeField
{
    LLImeFieldStatus status = LLImeFieldStatus::Absent;
    bool available = false;
    std::vector<U8> bytes;
};

struct LLImeScalar
{
    LLImeFieldStatus status = LLImeFieldStatus::Absent;
    LONG value = 0;
};

struct LLImeCompositionSnapshot
{
    U32 indexes = 0;
    LLImeField result;
    LLImeField composition;
    LLImeField attributes;
    LLImeField clauses;
    LLImeScalar cursor;
};

namespace
{
LLImeField captureImeField(HIMC himc, U32 indexes, DWORD flag)
{
    LLImeField field;

    if (!(indexes & flag))
    {
        return field;
    }

    if (!himc)
    {
        field.status = LLImeFieldStatus::NoContext;
        return field;
    }

    LONG size = LLWinImm::getCompositionString(himc, flag, nullptr, 0);
    if (size < 0)
    {
        field.status = LLImeFieldStatus::Error;
        return field;
    }

    field.available = true;

    if (size == 0)
    {
        field.status = LLImeFieldStatus::Empty;
        return field;
    }

    field.bytes.resize(static_cast<size_t>(size));
    const LONG received = LLWinImm::getCompositionString(
        himc, flag, field.bytes.data(), static_cast<DWORD>(field.bytes.size()));
    if (received != size)
    {
        field.bytes.clear();
        field.available = false;
        field.status = LLImeFieldStatus::Error;
        return field;
    }

    field.bytes.resize(static_cast<size_t>(received));
    field.status = received == 0 ? LLImeFieldStatus::Empty : LLImeFieldStatus::Value;
    return field;
}

LLImeScalar captureImeCursor(HIMC himc, U32 indexes)
{
    LLImeScalar cursor;

    if (!(indexes & GCS_CURSORPOS))
    {
        return cursor;
    }

    if (!himc)
    {
        cursor.status = LLImeFieldStatus::NoContext;
        return cursor;
    }

    cursor.value = LLWinImm::getCompositionString(himc, GCS_CURSORPOS, nullptr, 0);
    cursor.status = cursor.value < 0 ? LLImeFieldStatus::Error : LLImeFieldStatus::Value;
    return cursor;
}

LLImeCompositionSnapshot captureImeCompositionSnapshot(HWND window, U32 indexes)
{
    LLImeCompositionSnapshot snapshot;
    snapshot.indexes = indexes;

    HIMC himc = LLWinImm::getContext(window);
    snapshot.result = captureImeField(himc, indexes, GCS_RESULTSTR);
    snapshot.composition = captureImeField(himc, indexes, GCS_COMPSTR);
    snapshot.clauses = captureImeField(himc, indexes, GCS_COMPCLAUSE);
    snapshot.attributes = captureImeField(himc, indexes, GCS_COMPATTR);
    snapshot.cursor = captureImeCursor(himc, indexes);

    if (himc)
    {
        LLWinImm::releaseContext(window, himc);
    }

    return snapshot;
}

bool imeFieldCaptureSucceeded(const LLImeField& field)
{
    return field.available;
}

std::wstring imeFieldAsWideString(const LLImeField& field)
{
    if (field.bytes.empty() || (field.bytes.size() % sizeof(WCHAR)) != 0)
    {
        return std::wstring();
    }

    std::wstring result(field.bytes.size() / sizeof(WCHAR), L'\0');
    std::memcpy(result.data(), field.bytes.data(), field.bytes.size());
    return result;
}

std::vector<DWORD> imeFieldAsDwords(const LLImeField& field)
{
    if (field.bytes.empty() || (field.bytes.size() % sizeof(DWORD)) != 0)
    {
        return std::vector<DWORD>();
    }

    std::vector<DWORD> result(field.bytes.size() / sizeof(DWORD));
    std::memcpy(result.data(), field.bytes.data(), field.bytes.size());
    return result;
}
} // anonymous namespace

class LLMonitorInfo
{
public:

	std::vector<std::string> getResolutionsList() { return mResList; }

	LLMonitorInfo()
	{
		EnumDisplayMonitors(0, 0, MonitorEnum, (LPARAM)this);
	}

private:

	static BOOL CALLBACK MonitorEnum(HMONITOR hMon, HDC hdc, LPRECT lprcMonitor, LPARAM pData)
	{
		int monitor_width = lprcMonitor->right - lprcMonitor->left;
		int monitor_height = lprcMonitor->bottom - lprcMonitor->top;

		std::ostringstream sstream;
		sstream << monitor_width << "x" << monitor_height;
		std::string res = sstream.str();

		LLMonitorInfo* pThis = reinterpret_cast<LLMonitorInfo*>(pData);
		pThis->mResList.push_back(res);

		return TRUE;
	}

	std::vector<std::string> mResList;
};

static LLMonitorInfo sMonitorInfo;


// Thread that owns the Window Handle
// This whole struct is private to LLWindowWin32, which needs to mess with its
// members, which is why it's a struct rather than a class. In effect, we make
// the containing class a friend.
struct LLWindowWin32::LLWindowWin32Thread : public LL::ThreadPool
{
    static constexpr int MAX_QUEUE_SIZE = 2048;

	LLThreadSafeQueue<MSG> mMessageQueue;

	LLWindowWin32Thread();

	void run() override;

    // Detroys handles and window
    // Either post to or call from window thread
    void destroyWindow();

    // Closes queue, wakes thread, waits until thread closes.
    // Call from main thread
    bool wakeAndDestroy();

	void glReady()
	{
		mGLReady = true;
	}

	// Use DXGI to check memory (because WMI doesn't report more than 4Gb)
	void checkDXMem();

	// Live VRAM budget notification. Refreshes gDXDeviceInfo.mVRAMBudget/mVRAMCurrentUsage
	// from the cached adapter.
	void updateVRAMInfo(IDXGIAdapter3* adapter);
	// One-time: cache the adapter and register for budget-change notifications.
	void setupVRAMBudgetNotification(IDXGIAdapter3* adapter);
	// Called every loop iteration: non-blocking check of the notification event.
	void pollVRAMBudgetChange();
	// Called once on thread shutdown, before destroyWindow().
	void teardownVRAMBudgetNotification();

	/// called by main thread to post work to this window thread
	template <typename CALLABLE>
	void post(CALLABLE&& func)
	{
		// Ignore bool return. Shutdown timing is tricky: the main thread can
		// end up trying to post a cursor position after having closed the
		// WorkQueue.
		getQueue().post(std::forward<CALLABLE>(func));
	}

	/**
	 * Like post(), Post() is a way of conveying a single work item to this
	 * thread. Its virtue is that it will definitely be executed "soon" rather
	 * than potentially waiting for the next frame: it uses PostMessage() to
	 * break us out of the window thread's blocked GetMessage() call. It's
	 * more expensive, though, not only from the Windows API latency of
	 * PostMessage() and GetMessage(), but also because it involves heap
	 * allocation and release.
	 *
	 * Require HWND from caller, even though we store an HWND locally.
	 * Otherwise, if our mWindowHandle was accessed from both threads, we'd
	 * have to protect it with a mutex.
	 */
	template <typename CALLABLE>
	void Post(HWND windowHandle, CALLABLE&& func)
	{
		// Move func to the heap. If we knew FuncType could fit into LPARAM,
		// we could simply instantiate FuncType and pass it by value. But
		// since we don't, we must put that on the heap as well as the
		// internal heap allocation it likely requires to store func.
		auto ptr = new FuncType(std::move(func));
		WPARAM wparam{ 0xF1C };
		LL_DEBUGS("Window") << "PostMessage(" << std::hex << windowHandle
			<< ", " << WM_POST_FUNCTION_
			<< ", " << wparam << std::dec << LL_ENDL;
		PostMessage(windowHandle, WM_POST_FUNCTION_, wparam, LPARAM(ptr));
	}

	using FuncType = std::function<void()>;
	// call GetMessage() and pull enqueue messages for later processing
	HWND mWindowHandleThrd = NULL;
	HDC mhDCThrd = 0;

	// *HACK: Attempt to prevent startup crashes by deferring memory accounting
	// until after some graphics setup. See SL-20177. -Cosmic,2023-09-18
	bool mGLReady = false;
	bool mGotGLBuffer = false;
    LLAtomicBool mDeleteOnExit = false;

	// Live VRAM budget notification state.
	IDXGIAdapter3* mDXGIAdapter = nullptr;
	HANDLE mVRAMBudgetChangeEvent = nullptr;
	DWORD mVRAMBudgetChangeCookie = 0;
};


LLWindowWin32::LLWindowWin32(LLWindowCallbacks* callbacks,
	const std::string& title, const std::string& name, S32 x, S32 y, S32 width,
	S32 height, U32 flags,
	bool fullscreen, bool clearBg,
	bool enable_vsync, bool use_gl,
	bool ignore_pixel_depth,
	U32 fsaa_samples,
	U32 max_cores,
	F32 max_gl_version,
	bool borderless)
	:
	LLWindow(callbacks, fullscreen, flags),
	mAbsoluteCursorPosition(false),
	mMaxGLVersion(max_gl_version),
	mMaxCores(max_cores),
	mBorderless(borderless)
{
	sMainThreadId = LLThread::currentID();

	// #5611: Select discrete GPU early (before window creation)
	selectHighPerformanceAdapter();

	mWindowThread = new LLWindowWin32Thread();

    //MAINT-516 -- force a load of opengl32.dll just in case windows went sideways
    sGLDLLHandle = LoadLibrary(L"opengl32.dll");

	if (mMaxCores != 0)
	{
		HANDLE hProcess = GetCurrentProcess();
		mMaxCores = llmin(mMaxCores, (U32)64);

		// Build affinity mask for the first mMaxCores logical processors.
		DWORD_PTR mask = 0;
		for (U32 i = 0; i < mMaxCores; ++i)
		{
			mask |= ((DWORD_PTR)1) << i;
		}

		// Apply process affinity (safe, reversible). This tends to prevent
		// excessive core parking by keeping the process active on more cores.
		if (!SetProcessAffinityMask(hProcess, mask))
		{
			LL_WARNS("Window") << "SetProcessAffinityMask failed: 0x" << std::hex << GetLastError() << LL_ENDL;
		}
		else
		{
			LL_INFOS("Window") << "Set process affinity to first " << mMaxCores << " logical processors." << LL_ENDL;
		}

		// Hint the main thread to prefer core 0 (doesn't _force_ it, just hints).
		SetThreadIdealProcessor(GetCurrentThread(), 0);

		// Detect preferred cores (P-cores/V-Cache) and hint scheduler
		std::vector<DWORD> preferred_cores = detectPreferredCores();
		if (!preferred_cores.empty())
		{
			SetThreadIdealProcessor(GetCurrentThread(), preferred_cores[0]);
		}

		// Conservative per-thread tweaks are opt-in via environment variable
		// LL_PERF_TWEAKS=1. This avoids surprising behaviour for normal users.
		const char* env = getenv("LL_PERF_TWEAKS");
		if (env && env[0] == '1')
		{
			// Raise process class one step to HIGH (NOT REALTIME) to reduce the chance
			// of being preempted under load while avoiding system lock-ups.
			if (!SetPriorityClass(hProcess, HIGH_PRIORITY_CLASS))
			{
				LL_WARNS("Window") << "SetPriorityClass(HIGH) failed: 0x" << std::hex << GetLastError() << LL_ENDL;
			}
			else
			{
				LL_INFOS("Window") << "Process priority set to HIGH_PRIORITY_CLASS (opt-in)" << LL_ENDL;
			}

			// Raise current thread a notch (HIGHEST). Avoid THREAD_PRIORITY_TIME_CRITICAL
			// which can starve other system threads.
			if (!SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST))
			{
				LL_WARNS("Window") << "SetThreadPriority(HIGHEST) failed: 0x" << std::hex << GetLastError() << LL_ENDL;
			}
			else
			{
				LL_INFOS("Window") << "Main thread priority set to THREAD_PRIORITY_HIGHEST (opt-in)" << LL_ENDL;
			}

			// Disable dynamic priority boosting: prevents the scheduler from
			// unexpectedly demoting this thread after a brief high-priority burst.
			if (!SetThreadPriorityBoost(GetCurrentThread(), TRUE))
			{
				LL_WARNS("Window") << "SetThreadPriorityBoost(TRUE) failed: 0x" << std::hex << GetLastError() << LL_ENDL;
			}

			// Hint ideal processor to keep the render thread on core 0 where cache locality is best.
			SetThreadIdealProcessor(GetCurrentThread(), 0);

			// Optional: register with MMCSS or disable power throttling — kept in the
			// advanced block below so you can enable/experiment as needed.
		}
	}

	// S24: CPU Sets - reserve the detected/overridden preferred cores for
	// the main/render thread. Deliberately independent of the mMaxCores
	// block above (that's a total-core-count debugging cap, this is
	// preferred-core pinning) - structural scheduling constraint, not a
	// priority fight, see reserveCpuSetsForThread()'s comment.
	if (gRenderReserveCoresForMainThread)
	{
		std::vector<DWORD> preferred_cores = resolvePreferredCores();
		if (!preferred_cores.empty())
		{
			if (mMaxCores != 0)
			{
				for (DWORD c : preferred_cores)
				{
					if (c >= mMaxCores)
					{
						LL_WARNS("Window") << "Preferred core " << c << " falls outside the MaxCores="
							<< mMaxCores << " affinity mask - CPU Sets reservation will have no effect for it." << LL_ENDL;
					}
				}
			}
			reserveCpuSetsForThread(GetCurrentThread(), preferred_cores);
		}
	}

#if 0
	// Advanced / potentially risky tweaks kept disabled by default.
	// Enable only after thorough testing and with explicit opt-in.
	if (env && env[0] == '1')
	{
		// Example: register render/main thread with MMCSS (Pro Audio) for better latency.
		// Requires including <avrt.h> and linking avrt.lib.
		DWORD mmcssTaskIndex = 0;
		HANDLE mmcssHandle = AvSetMmThreadCharacteristicsA("Pro Audio", &mmcssTaskIndex);
		if (mmcssHandle)
		{
			LL_INFOS("Window") << "MMCSS registered (taskIndex=" << mmcssTaskIndex << ")" << LL_ENDL;
			// Store mmcssHandle to revert via AvRevertMmThreadCharacteristics on shutdown.
		}

		// Example: attempt to disable power-throttling for the process.
		// This is system-dependent and can require elevated privileges on some OS versions.
		// PROCESS_POWER_THROTTLING_STATE pptState = { sizeof(pptState), PROCESS_POWER_THROTTLING_EXECUTION_SPEED, TRUE };
		// SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pptState, sizeof(pptState));

		// Example: pin to P‑cores on hybrid CPUs (requires GetLogicalProcessorInformationEx parsing)
		// and/or use SetThreadGroupAffinity. Implement only if you detect CPU topology and validate.
	}
#endif

	// Register main/render thread with MMCSS for consistent low-latency scheduling.
	// Use "Games" task for render thread (lighter than "Pro Audio").
	DWORD mmcssTaskIndex = 0;
	mMMCSSHandle = AvSetMmThreadCharacteristicsA("Games", &mmcssTaskIndex);
	if (!mMMCSSHandle)
	{
		LL_WARNS("Window") << "Failed to register main thread with MMCSS: " << GetLastError() << LL_ENDL;
	}

	// S24 (RenderProcessQoS, repurposed from the old GL-era "CPU basis" GPU-
	// class bias slider - see llfeaturemanager.cpp for that unrelated,
	// still-live usage of RenderCPUBasis): real Windows process/thread QoS
	// tier, set by LLAppViewerWin32::initWindow() before this constructor
	// runs. 0=Eco (EcoQoS power throttling enabled, background-friendly),
	// 1=Normal (default OS scheduling), 2=High (throttling disabled, main
	// thread + process priority boosted). Defaults to Normal if unset.
	switch (gRenderProcessQoS)
	{
	case 0: // Eco
	{
		PROCESS_POWER_THROTTLING_STATE pptState;
		RtlZeroMemory(&pptState, sizeof(pptState));
		pptState.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
		pptState.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
		pptState.StateMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED; // set bit = enable throttling (EcoQoS)
		SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pptState, sizeof(pptState));
		setThreadPriorityNormal();
		break;
	}
	case 2: // High
	{
		PROCESS_POWER_THROTTLING_STATE pptState;
		RtlZeroMemory(&pptState, sizeof(pptState));
		pptState.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
		pptState.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
		pptState.StateMask = 0; // clear bit = disable throttling
		SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pptState, sizeof(pptState));
		if (!SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS))
		{
			LL_WARNS("Window") << "SetPriorityClass(ABOVE_NORMAL) failed: 0x" << std::hex << GetLastError() << LL_ENDL;
		}
		setThreadPriorityHigh();
		break;
	}
	default: // Normal
	{
		PROCESS_POWER_THROTTLING_STATE pptState;
		RtlZeroMemory(&pptState, sizeof(pptState));
		pptState.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
		pptState.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
		pptState.StateMask = 0; // clear bit = disable throttling
		SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pptState, sizeof(pptState));
		setThreadPriorityNormal();
		break;
	}
	}

	mFSAASamples = fsaa_samples;
	mIconResource = gIconResource;
    mIconSmallResource = gIconSmallResource;
	mOverrideAspectRatio = 0.f;
	mNativeAspectRatio = 0.f;
	mInputProcessingPaused = false;
	mPreeditor = NULL;
	mKeyCharCode = 0;
	mKeyScanCode = 0;
	mKeyVirtualKey = 0;
	mhDC = NULL;
	mhRC = NULL;
	memset(mCurrentGammaRamp, 0, sizeof(mCurrentGammaRamp));
	memset(mPrevGammaRamp, 0, sizeof(mPrevGammaRamp));
	mCustomGammaSet = false;
	mWindowHandle = NULL;

	mRect = { 0, 0, 0, 0 };
	mClientRect = { 0, 0, 0, 0 };

	if (!SystemParametersInfo(SPI_GETMOUSEVANISH, 0, &mMouseVanish, 0))
	{
		mMouseVanish = true;
	}

	// Initialize the keyboard
	gKeyboard = new LLKeyboardWin32();
	gKeyboard->setCallbacks(callbacks);

	// Initialize the Drag and Drop functionality
	mDragDrop = new LLDragDropWin32;

	// Initialize (boot strap) the Language text input management,
	// based on the system's (user's) default settings.
	allowLanguageTextInput(mPreeditor, false);

	WNDCLASS        wc;
	RECT            window_rect;

	// Set the window title
	if (title.empty())
	{
		mWindowTitle = new WCHAR[50];
		wsprintf(mWindowTitle, L"OpenGL Window");
	}
	else
	{
		mWindowTitle = new WCHAR[256]; // Assume title length < 255 chars.
		mbstowcs(mWindowTitle, title.c_str(), 255);
		mWindowTitle[255] = 0;
	}

	// Set the window class name
	if (name.empty())
	{
		mWindowClassName = new WCHAR[50];
		wsprintf(mWindowClassName, L"OpenGL Window");
	}
	else
	{
		mWindowClassName = new WCHAR[256]; // Assume title length < 255 chars.
		mbstowcs(mWindowClassName, name.c_str(), 255);
		mWindowClassName[255] = 0;
	}

	// We're not clipping yet
	SetRect(&mOldMouseClip, 0, 0, 0, 0);

	// Make an instance of our window then define the window class
	mhInstance = GetModuleHandle(NULL);

	// Init Direct Input - needed for joystick / Spacemouse

	LPDIRECTINPUT8 di8_interface;
	HRESULT status = DirectInput8Create(
		mhInstance, // HINSTANCE hinst,
		DIRECTINPUT_VERSION, // DWORD dwVersion,
		IID_IDirectInput8, // REFIID riidltf,
		(LPVOID*)&di8_interface, // LPVOID * ppvOut,
		NULL                     // LPUNKNOWN punkOuter
	);
	if (status == DI_OK)
	{
		gDirectInput8 = di8_interface;
	}

	mSwapMethod = SWAP_METHOD_UNDEFINED;

	// No WPARAM yet.
	mLastSizeWParam = 0;

	// Windows GDI rects don't include rightmost pixel
	window_rect.left = (long)0;
	window_rect.right = (long)width;
	window_rect.top = (long)0;
	window_rect.bottom = (long)height;

	// Grab screen size to sanitize the window
	S32 window_border_y = GetSystemMetrics(SM_CYBORDER);
	S32 virtual_screen_x = GetSystemMetrics(SM_XVIRTUALSCREEN);
	S32 virtual_screen_y = GetSystemMetrics(SM_YVIRTUALSCREEN);
	S32 virtual_screen_width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
	S32 virtual_screen_height = GetSystemMetrics(SM_CYVIRTUALSCREEN);

	// S24: keeps the titlebar accessible - prevents the window being stuck offscreen
	// after switching from borderless maximized to windowed.
	if (!borderless && !fullscreen)
	{
		// Get primary monitor work area (excludes taskbar)
		RECT workArea;
		SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0);

		S32 titlebar_height = GetSystemMetrics(SM_CYCAPTION) + GetSystemMetrics(SM_CYFRAME);
		S32 min_visible_y = workArea.top + titlebar_height;

		// Ensure window isn't positioned offscreen or with titlebar above visible area
		if (x < workArea.left) x = workArea.left;
		if (y < min_visible_y) y = min_visible_y;

		// Ensure window isn't too far right or bottom (allow some overhang but keep usable)
		if (x + 100 > workArea.right) x = workArea.right - 100;
		if (y > workArea.bottom - titlebar_height) y = workArea.bottom - titlebar_height;

		// Sanity check window size doesn't exceed work area
		if (width > workArea.right - workArea.left)
		{
			width = workArea.right - workArea.left;
			window_rect.right = width;
		}
		if (height > workArea.bottom - workArea.top)
		{
			height = workArea.bottom - workArea.top;
			window_rect.bottom = height;
		}

		LL_INFOS("Window") << "S24: Window position sanitized to x=" << x << " y=" << y 
			<< " (work area: " << workArea.left << "," << workArea.top 
			<< " to " << workArea.right << "," << workArea.bottom << ")" << LL_ENDL;
	}
	else
	{
		// Original sanitization for borderless/fullscreen
		if (x < virtual_screen_x) x = virtual_screen_x;
		if (y < virtual_screen_y - window_border_y) y = virtual_screen_y - window_border_y;

		if (x + width > virtual_screen_x + virtual_screen_width) x = virtual_screen_x + virtual_screen_width - width;
		if (y + height > virtual_screen_y + virtual_screen_height) y = virtual_screen_y + virtual_screen_height - height;
	}

	if (!sIsClassRegistered)
	{
		// Force redraw when resized and create a private device context

		// Makes double click messages.
		wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC | CS_DBLCLKS;

		// Set message handler function
		wc.lpfnWndProc = (WNDPROC)mainWindowProc;

		// unused
		wc.cbClsExtra = 0;
		wc.cbWndExtra = 0;

		wc.hInstance = mhInstance;
		wc.hIcon = LoadIcon(mhInstance, mIconResource);

		// We will set the cursor ourselves
		wc.hCursor = NULL;

		// background color is not used
		if (clearBg)
		{
			wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
		}
		else
		{
			wc.hbrBackground = (HBRUSH)NULL;
		}

		// we don't use windows menus
		wc.lpszMenuName = NULL;

		wc.lpszClassName = mWindowClassName;

		if (!RegisterClass(&wc))
		{
			OSMessageBox(mCallbacks->translateString("MBRegClassFailed"),
				mCallbacks->translateString("MBError"), OSMB_OK);
			return;
		}
		sIsClassRegistered = true;
	}

	//-----------------------------------------------------------------------
	// Get the current refresh rate
	//-----------------------------------------------------------------------

	DEVMODE dev_mode;
	::ZeroMemory(&dev_mode, sizeof(DEVMODE));
	dev_mode.dmSize = sizeof(DEVMODE);
	DWORD current_refresh;
	if (EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &dev_mode))
	{
		current_refresh = dev_mode.dmDisplayFrequency;
		mNativeAspectRatio = ((F32)dev_mode.dmPelsWidth) / ((F32)dev_mode.dmPelsHeight);
	}
	else
	{
		current_refresh = 75;
	}
	mRefreshRate = current_refresh;
	//-----------------------------------------------------------------------
	// Drop resolution and go fullscreen
	// use a display mode with our desired size and depth, with a refresh
	// rate as close at possible to the users' default
	//-----------------------------------------------------------------------
	if (mFullscreen)
	{
		bool success = false;
		DWORD closest_refresh = 0;

		for (S32 mode_num = 0;; mode_num++)
		{
			if (!EnumDisplaySettings(NULL, mode_num, &dev_mode))
			{
				break;
			}

			if (dev_mode.dmPelsWidth == width &&
				dev_mode.dmPelsHeight == height)
			{
				success = true;
				if ((dev_mode.dmDisplayFrequency - current_refresh)
					< (closest_refresh - current_refresh))
				{
					closest_refresh = dev_mode.dmDisplayFrequency;
				}
			}
		}

		if (closest_refresh == 0)
		{
			LL_WARNS("Window") << "Couldn't find display mode " << width << " by " << height << " at " << BITS_PER_PIXEL << " bits per pixel" << LL_ENDL;
			//success = false;

			if (!EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &dev_mode))
			{
				success = false;
			}
			else
			{
				if (dev_mode.dmBitsPerPel == BITS_PER_PIXEL)
				{
					LL_WARNS("Window") << "Current BBP is OK falling back to that" << LL_ENDL;
					window_rect.right = width = dev_mode.dmPelsWidth;
					window_rect.bottom = height = dev_mode.dmPelsHeight;
					success = true;
				}
				else
				{
					LL_WARNS("Window") << "Current BBP is BAD" << LL_ENDL;
					success = false;
				}
			}
		}

		// If we found a good resolution, use it.
		if (success)
		{
			success = setDisplayResolution(width, height, closest_refresh);
		}

		// Keep a copy of the actual current device mode in case we minimize
		// and change the screen resolution.   JC
		EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &dev_mode);

		// If it failed, we don't want to run fullscreen
		if (success)
		{
			mFullscreen = true;
			mFullscreenWidth = dev_mode.dmPelsWidth;
			mFullscreenHeight = dev_mode.dmPelsHeight;
			mFullscreenRefresh = dev_mode.dmDisplayFrequency;

			LL_INFOS("Window") << "Running at " << dev_mode.dmPelsWidth
				<< "x" << dev_mode.dmPelsHeight
				<< "x" << dev_mode.dmBitsPerPel
				<< " @ " << dev_mode.dmDisplayFrequency
				<< LL_ENDL;
		}
		else
		{
			mFullscreen = false;
			mFullscreenWidth = -1;
			mFullscreenHeight = -1;
			mFullscreenRefresh = -1;

			std::map<std::string, std::string> args;
			args["[WIDTH]"] = llformat("%d", width);
			args["[HEIGHT]"] = llformat("%d", height);
			OSMessageBox(mCallbacks->translateString("MBFullScreenErr", args),
				mCallbacks->translateString("MBError"), OSMB_OK);
		}
	}

	// TODO: add this after resolving _WIN32_WINNT issue
	//  if (!fullscreen)
	//  {
	//      TRACKMOUSEEVENT track_mouse_event;
	//      track_mouse_event.cbSize = sizeof( TRACKMOUSEEVENT );
	//      track_mouse_event.dwFlags = TME_LEAVE;
	//      track_mouse_event.hwndTrack = mWindowHandle;
	//      track_mouse_event.dwHoverTime = HOVER_DEFAULT;
	//      TrackMouseEvent( &track_mouse_event );
	//  }

	// SL-12971 dual GPU display
    DISPLAY_DEVICE display_device;
	int             display_index = -1;
	DWORD           display_flags = 0; // EDD_GET_DEVICE_INTERFACE_NAME ?
	const size_t    display_bytes = sizeof(display_device);

	do
	{
		if (display_index >= 0)
		{
			// CHAR DeviceName  [ 32] Adapter name
			// CHAR DeviceString[128]
            WCHAR text[256];

            size_t name_len = lstrlen(display_device.DeviceName  );
            size_t desc_len = lstrlen(display_device.DeviceString);

            const WCHAR *name = name_len ? display_device.DeviceName   : TEXT("???");
            const WCHAR *desc = desc_len ? display_device.DeviceString : TEXT("???");

            wsprintf(text, TEXT("Display Device %d: %s, %s"), display_index, name, desc);
            LL_INFOS("Window") << ll_convert<std::string>(std::wstring(text)) << LL_ENDL;
		}

		::ZeroMemory(&display_device, display_bytes);
		display_device.cb = display_bytes;

		display_index++;
    }  while( EnumDisplayDevices(NULL, display_index, &display_device, display_flags ));

	LL_INFOS("Window") << "Total Display Devices: " << display_index << LL_ENDL;

	//-----------------------------------------------------------------------
	// Create GL drawing context
	//-----------------------------------------------------------------------
	LLCoordScreen windowPos(x, y);
	LLCoordScreen windowSize(window_rect.right - window_rect.left,
		window_rect.bottom - window_rect.top);
	if (!switchContext(mFullscreen, windowSize, enable_vsync, &windowPos))
	{
		return;
	}

	// S24: If borderless mode, start maximized to fill screen like Fortnite
	if (mBorderless && !mFullscreen)
	{
		maximizeBorderless();
	}

	//start with arrow cursor
	initCursors();
	setCursor(UI_CURSOR_ARROW);

	mRawMouse.usUsagePage = 0x01;          // HID_USAGE_PAGE_GENERIC
	mRawMouse.usUsage = 0x02;              // HID_USAGE_GENERIC_MOUSE
	mRawMouse.dwFlags = 0;    // adds mouse and also ignores legacy mouse messages
	mRawMouse.hwndTarget = 0;

	RegisterRawInputDevices(&mRawMouse, 1, sizeof(mRawMouse));

	// Initialize (boot strap) the Language text input management,
	// based on the system's (or user's) default settings.
	allowLanguageTextInput(NULL, false);
    updateWindowTheme();
    setCustomIcon();
}

LLWindowWin32::~LLWindowWin32()
{
	// Restore main thread priority before reverting MMCSS
	setThreadPriorityNormal();

	// Revert MMCSS registration for main thread
	if (mMMCSSHandle)
	{
		AvRevertMmThreadCharacteristics(mMMCSSHandle);
		mMMCSSHandle = nullptr;
	}

	if (sWindowHandleForMessageBox == mWindowHandle)
	{
		sWindowHandleForMessageBox = NULL;
	}

	delete mDragDrop;
	mDragDrop = NULL;

    delete [] mWindowTitle;
    mWindowTitle = NULL;

	delete[] mSupportedResolutions;
	mSupportedResolutions = NULL;

    delete [] mWindowClassName;
    mWindowClassName = NULL;

	delete mWindowThread;
    mWindowThread = NULL;
}

void LLWindowWin32::show()
{
	LL_DEBUGS("Window") << "Setting window to show" << LL_ENDL;
	ShowWindow(mWindowHandle, SW_SHOW);
	SetForegroundWindow(mWindowHandle);
	SetFocus(mWindowHandle);
}

void LLWindowWin32::hide()
{
	setMouseClipping(false);
	ShowWindow(mWindowHandle, SW_HIDE);
}

//virtual
void LLWindowWin32::minimize()
{
	setMouseClipping(false);
	showCursor();
	ShowWindow(mWindowHandle, SW_MINIMIZE);
}

//virtual
void LLWindowWin32::restore()
{
	ShowWindow(mWindowHandle, SW_RESTORE);
	SetForegroundWindow(mWindowHandle);
	SetFocus(mWindowHandle);
}

// S24: Maximize borderless window to fill entire monitor (over taskbar like Fortnite)
void LLWindowWin32::maximizeBorderless()
{
	if (!mWindowHandle || !mBorderless) return;

	// Save current window position for restore
	if (!mBorderlessMaximized)
	{
		GetWindowRect(mWindowHandle, &mRestoreRect);
	}

	// Get monitor info for the monitor containing the window
	HMONITOR monitor = MonitorFromWindow(mWindowHandle, MONITOR_DEFAULTTONEAREST);
	MONITORINFO mi = { sizeof(MONITORINFO) };

	if (GetMonitorInfo(monitor, &mi))
	{
		// Use full monitor (rcMonitor) not work area - covers taskbar like true borderless fullscreen
		RECT& screen = mi.rcMonitor;

		SetWindowPos(mWindowHandle, HWND_TOP,
			screen.left, screen.top,
			screen.right - screen.left, screen.bottom - screen.top,
			SWP_FRAMECHANGED);

		mBorderlessMaximized = true;
		LL_INFOS("Window") << "S24: Borderless window maximized to full monitor "
			<< (screen.right - screen.left) << "x" << (screen.bottom - screen.top) << LL_ENDL;
	}
}

// S24: Restore borderless window to previous size/position
void LLWindowWin32::restoreBorderless()
{
	if (!mWindowHandle || !mBorderless || !mBorderlessMaximized) return;

	SetWindowPos(mWindowHandle, HWND_TOP,
		mRestoreRect.left, mRestoreRect.top,
		mRestoreRect.right - mRestoreRect.left, mRestoreRect.bottom - mRestoreRect.top,
		SWP_FRAMECHANGED);

	mBorderlessMaximized = false;
	LL_INFOS("Window") << "S24: Borderless window restored" << LL_ENDL;
}

// See SL-12170
// According to callstack "c0000005 Access violation" happened inside __try block,
// deep in DestroyWindow and crashed viewer, which shouldn't be possible.
// I tried manually causing this exception and it was caught without issues, so
// I'm turning off optimizations for this part to be sure code executes as intended
// (it is a straw, but I have no idea why else __try can get overruled)
#pragma optimize("", off)
bool destroy_window_handler(HWND hWnd)
{
	bool res;
	__try
	{
		res = DestroyWindow(hWnd);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		res = false;
	}
	return res;
}
#pragma optimize("", on)

// close() destroys all OS-specific code associated with a window.
// Usually called from LLWindowManager::destroyWindow()
void LLWindowWin32::close()
{
	LL_DEBUGS("Window") << "Closing LLWindowWin32" << LL_ENDL;
	// Is window is already closed?
	if (!mWindowHandle)
	{
		return;
	}

	mDragDrop->reset();


	// Go back to screen mode written in the registry.
	if (mFullscreen)
	{
		resetDisplayResolution();
	}

	// Make sure cursor is visible and we haven't mangled the clipping state.
	showCursor();
	setMouseClipping(false);
	if (gKeyboard)
	{
		gKeyboard->resetKeys();
	}

	LL_DEBUGS("Window") << "Releasing DX11 device/swapchain" << LL_ENDL;
	gDXSwapChain.destroy();
	gDXDevice.shutdown();

	// Clean up remaining GL state
	if (gDXDeviceInfo.mInited)
	{
		LL_INFOS("Window") << "Cleaning up GL" << LL_ENDL;
		gDXDeviceInfo.shutdownGL();
	}

	LL_DEBUGS("Window") << "Releasing Context" << LL_ENDL;
	if (mhRC)
	{
		if (!wglMakeCurrent(NULL, NULL))
		{
			LL_WARNS("Window") << "Release of DC and RC failed" << LL_ENDL;
		}

		if (!wglDeleteContext(mhRC))
		{
			LL_WARNS("Window") << "Release of rendering context failed" << LL_ENDL;
		}

		mhRC = NULL;
	}

	// Restore gamma to the system values.
	restoreGamma();

    LL_INFOS("Window") << "Cleanup and destruction of Window Thread" << LL_ENDL;

	if (sWindowHandleForMessageBox == mWindowHandle)
	{
		sWindowHandleForMessageBox = NULL;
	}

	mhDC = NULL;
	mWindowHandle = NULL;

    if (mWindowThread->wakeAndDestroy())
    {
        // thread will delete itselfs once done
        mWindowThread = NULL;
    }
}

bool LLWindowWin32::isValid()
{
	return (mWindowHandle != NULL);
}

bool LLWindowWin32::getVisible()
{
	return (mWindowHandle && IsWindowVisible(mWindowHandle));
}

bool LLWindowWin32::getMinimized()
{
	return (mWindowHandle && IsIconic(mWindowHandle));
}

bool LLWindowWin32::getMaximized()
{
	// S24: a borderless-fullscreen window is resized via maximizeBorderless()'s
	// raw SetWindowPos() - it never actually enters Win32's real "zoomed"/
	// maximized state, so IsZoomed() alone always reads false here while
	// borderless fullscreen is active. LLViewerWindow::reshape() calls this to
	// decide whether to persist the current size as the new WindowWidth/
	// WindowHeight (only when NOT maximized) - getting that wrong meant every
	// reshape() while in borderless fullscreen persisted the full monitor
	// resolution as the plain window size. On the next launch, the window is
	// created at that now-monitor-sized WindowWidth/WindowHeight directly, in
	// initWindow() - BEFORE DXPipeline::init() runs (deliberately deferred,
	// see initWindow()'s own comment about maximize() being called late to
	// avoid exactly this) - leaving a huge, completely unpainted borderless
	// window on screen for the whole synchronous startup block: the "black
	// screen on relaunch" symptom, with no crash and nothing to log because
	// nothing was actually going wrong - there was just nothing drawn yet.
	// mBorderlessMaximized already tracks the correct state (set by
	// maximizeBorderless()/restoreBorderless()); IsZoomed() only applies to
	// the legacy exclusive-fullscreen/normal-maximize case.
	if (mBorderless)
	{
		return mBorderlessMaximized;
	}
	return (mWindowHandle && IsZoomed(mWindowHandle));
}

bool LLWindowWin32::maximize()
{
	ASSERT_MAIN_THREAD();

	bool success = false;
	if (!mWindowHandle) return success;

	if (mBorderless)
	{
		maximizeBorderless();
		return true;
	}

	// S24: the WM_SIZE triggered by SetWindowPlacement() relays through
	// mFunctionQueue (WINDOW_IMP_POST -> handleResize() -> reshape() ->
	// gDXSwapChain.resize()), which is only drained inside gatherInput() from the
	// main frame loop - a loop that doesn't run during LLAppViewer::init()'s long
	// synchronous startup block. Block here until SetWindowPlacement() completes
	// and drain the queue once immediately, so the swap chain resizes before that
	// startup block begins (otherwise: blank DWM-filled gap until first real frame).
	std::promise<void> promise;
	auto future = promise.get_future();

	mWindowThread->post([=, &promise]
		{
			WINDOWPLACEMENT placement;
			placement.length = sizeof(WINDOWPLACEMENT);

			if (GetWindowPlacement(mWindowHandle, &placement))
			{
				placement.showCmd = SW_MAXIMIZE;
				SetWindowPlacement(mWindowHandle, &placement);
			}

			promise.set_value();
		});

	future.wait();

	// Drain the function queue once: SetWindowPlacement() above sends
	// WM_SIZE synchronously to the window thread's own WndProc, so the
	// resulting resize callback is already queued by the time future.wait()
	// returns.
	std::function<void()> curFunc;
	while (mFunctionQueue.tryPopBack(curFunc))
	{
		curFunc();
	}

	return true;
}

bool LLWindowWin32::getFullscreen()
{
	return mFullscreen;
}

bool LLWindowWin32::getPosition(LLCoordScreen* position)
{
	position->mX = mRect.left;
	position->mY = mRect.top;
	return true;
}

bool LLWindowWin32::getSize(LLCoordScreen* size)
{
	size->mX = mRect.right - mRect.left;
	size->mY = mRect.bottom - mRect.top;
	return true;
}

bool LLWindowWin32::getSize(LLCoordWindow* size)
{
	size->mX = mClientRect.right - mClientRect.left;
	size->mY = mClientRect.bottom - mClientRect.top;
	return true;
}

bool LLWindowWin32::setPosition(const LLCoordScreen position)
{
	LLCoordScreen size;

	if (!mWindowHandle)
	{
		return false;
	}
	getSize(&size);
	moveWindow(position, size);
	return true;
}

bool LLWindowWin32::setSizeImpl(const LLCoordScreen size)
{
	LLCoordScreen position;

	getPosition(&position);
	if (!mWindowHandle)
	{
		return false;
	}

	mWindowThread->post([=]()
		{
			WINDOWPLACEMENT placement;
			placement.length = sizeof(WINDOWPLACEMENT);

			if (GetWindowPlacement(mWindowHandle, &placement))
			{
				placement.showCmd = SW_RESTORE;
				SetWindowPlacement(mWindowHandle, &placement);
			}
		});

	moveWindow(position, size);
	return true;
}

bool LLWindowWin32::setSizeImpl(const LLCoordWindow size)
{
	RECT window_rect = { 0, 0, size.mX, size.mY };
	DWORD dw_ex_style = WS_EX_APPWINDOW | WS_EX_WINDOWEDGE;
	DWORD dw_style = WS_OVERLAPPEDWINDOW;

	AdjustWindowRectEx(&window_rect, dw_style, FALSE, dw_ex_style);

	return setSizeImpl(LLCoordScreen(window_rect.right - window_rect.left, window_rect.bottom - window_rect.top));
}

// Called after recreateWindow() has already given us a valid mWindowHandle -
// this function's only job is to stand up a DX11 device + swap chain for it.
bool LLWindowWin32::initDX11Context(const LLCoordScreen& size, bool enable_vsync)
{
	// gD3D11Device/gD3D11Context (this file, anonymous namespace above) may
	// already exist courtesy of selectHighPerformanceAdapter()'s GPU-selection
	// probe on multi-adapter systems; DXDevice::initialize() adopts them if so,
	// or creates its own device if not (e.g. single-adapter systems).
	if (!gDXDevice.initialize(gD3D11Device, gD3D11Context))
	{
		LL_WARNS("Window") << "DXDevice::initialize failed" << LL_ENDL;
		return false;
	}

	if (!gDXSwapChain.create(mWindowHandle, size.mX, size.mY, enable_vsync))
	{
		LL_WARNS("Window") << "DXSwapChain::create failed" << LL_ENDL;
		return false;
	}

	LL_INFOS("Window") << "DX11 device and swap chain created (feature level 0x"
		<< std::hex << gDXDevice.getFeatureLevel() << std::dec << ")" << LL_ENDL;

	return true;
}

// changing fullscreen resolution
bool LLWindowWin32::switchContext(bool fullscreen, const LLCoordScreen& size, bool enable_vsync, const LLCoordScreen* const posp)
{
	//called from main thread
	DEVMODE dev_mode;
	::ZeroMemory(&dev_mode, sizeof(DEVMODE));
	dev_mode.dmSize = sizeof(DEVMODE);
	DWORD   current_refresh;
	DWORD   dw_ex_style;
	DWORD   dw_style;
	RECT    window_rect = { 0, 0, 0, 0 };
	S32 width = size.mX;
	S32 height = size.mY;
	bool auto_show = false;

	if (mhRC)
	{
		auto_show = true;
		resetDisplayResolution();
	}

	if (EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &dev_mode))
	{
		current_refresh = dev_mode.dmDisplayFrequency;
	}
	else
	{
		current_refresh = 75;
	}
	mRefreshRate = current_refresh;

	gDXDeviceInfo.shutdownGL();
	//destroy gl context
	if (mhRC)
	{
		if (!wglMakeCurrent(NULL, NULL))
		{
			LL_WARNS("Window") << "Release of DC and RC failed" << LL_ENDL;
		}

		if (!wglDeleteContext(mhRC))
		{
			LL_WARNS("Window") << "Release of rendering context failed" << LL_ENDL;
		}

		mhRC = NULL;
	}

	if (fullscreen)
	{
		mFullscreen = true;
		bool success = false;
		DWORD closest_refresh = 0;

		for (S32 mode_num = 0;; mode_num++)
		{
			if (!EnumDisplaySettings(NULL, mode_num, &dev_mode))
			{
				break;
			}

			if (dev_mode.dmPelsWidth == width &&
				dev_mode.dmPelsHeight == height &&
				dev_mode.dmBitsPerPel == BITS_PER_PIXEL)
			{
				success = true;
				if ((dev_mode.dmDisplayFrequency - current_refresh)
					< (closest_refresh - current_refresh))
				{
					closest_refresh = dev_mode.dmDisplayFrequency;
				}
			}
		}

		if (closest_refresh == 0)
		{
			LL_WARNS("Window") << "Couldn't find display mode " << width << " by " << height << " at " << BITS_PER_PIXEL << " bits per pixel" << LL_ENDL;
			return false;
		}

		// If we found a good resolution, use it.
		if (success)
		{
			success = setDisplayResolution(width, height, closest_refresh);
		}

		// Keep a copy of the actual current device mode in case we minimize
		// and change the screen resolution.   JC
		EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &dev_mode);

		if (success)
		{
			mFullscreen = true;
			mFullscreenWidth = dev_mode.dmPelsWidth;
			mFullscreenHeight = dev_mode.dmPelsHeight;
			mFullscreenRefresh = dev_mode.dmDisplayFrequency;

			LL_INFOS("Window") << "Running at " << dev_mode.dmPelsWidth
				<< "x" << dev_mode.dmPelsHeight
				<< "x" << dev_mode.dmBitsPerPel
				<< " @ " << dev_mode.dmDisplayFrequency
				<< LL_ENDL;

			window_rect.left = (long)0;
			window_rect.right = (long)width;            // Windows GDI rects don't include rightmost pixel
			window_rect.top = (long)0;
			window_rect.bottom = (long)height;
			dw_ex_style = WS_EX_APPWINDOW;
			dw_style = WS_POPUP;

			// Move window borders out not to cover window contents.
			// This converts client rect to window rect, i.e. expands it by the window border size.
			AdjustWindowRectEx(&window_rect, dw_style, FALSE, dw_ex_style);
		}
		// If it failed, we don't want to run fullscreen
		else
		{
			mFullscreen = false;
			mFullscreenWidth = -1;
			mFullscreenHeight = -1;
			mFullscreenRefresh = -1;

			LL_INFOS("Window") << "Unable to run fullscreen at " << width << "x" << height << LL_ENDL;
			return false;
		}
	}
	else
	{
		mFullscreen = false;
		window_rect.left = (long)(posp ? posp->mX : 0);
		window_rect.right = (long)width + window_rect.left;         // Windows GDI rects don't include rightmost pixel
		window_rect.top = (long)(posp ? posp->mY : 0);
		window_rect.bottom = (long)height + window_rect.top;

		if (mBorderless)
		{
			// Borderless windowed mode - no titlebar/frame
			dw_ex_style = WS_EX_APPWINDOW;
			dw_style = WS_POPUP;
		}
		else
		{
			// Window with an edge (normal windowed mode)
			dw_ex_style = WS_EX_APPWINDOW | WS_EX_WINDOWEDGE;
			dw_style = WS_OVERLAPPEDWINDOW;
		}
	}


	// don't post quit messages when destroying old windows
	mPostQuit = false;


	// create window
	LL_DEBUGS("Window") << "Creating window with X: " << window_rect.left
		<< " Y: " << window_rect.top
		<< " Width: " << (window_rect.right - window_rect.left)
		<< " Height: " << (window_rect.bottom - window_rect.top)
		<< " Fullscreen: " << mFullscreen
		<< LL_ENDL;

	recreateWindow(window_rect, dw_ex_style, dw_style);

	if (mWindowHandle)
	{
		LL_INFOS("Window") << "window is created." << LL_ENDL;
	}
	else
	{
		LL_WARNS("Window") << "Window creation failed, code: " << GetLastError() << LL_ENDL;
		// S24 : nothing below works without a window handle
		close();
		return false;
	}

	if (!initDX11Context(size, enable_vsync))
	{
		close();
		return false;
	}

	// S24: real DXGI-based GPU detection - see DXDeviceInfo::initGLDX()'s
	// comment (llgl.h/.cpp): without this, LLFeatureManager silently masks
	// real features off with no real GPU data to work from.
	gDXDeviceInfo.initGLDX();

	SetWindowLongPtr(mWindowHandle, GWLP_USERDATA, (LONG_PTR)this);

	// register this window as handling drag/drop events from the OS
	DragAcceptFiles(mWindowHandle, TRUE);

	mDragDrop->init(mWindowHandle);

	//register joystick timer callback
	SetTimer(mWindowHandle, 0, 1000 / 30, NULL); // 30 fps timer

	// ok to post quit messages now
	mPostQuit = true;

	// *HACK: Attempt to prevent startup crashes by deferring memory accounting
	// until after some graphics setup. See SL-20177. -Cosmic,2023-09-18
	mWindowThread->post([=] ()
		{
			mWindowThread->glReady();
		});

	if (auto_show)
	{
		show();
	}

	return true;
}

void LLWindowWin32::recreateWindow(RECT window_rect, DWORD dw_ex_style, DWORD dw_style)
{
    auto oldWindowHandle = mWindowHandle;
    auto oldDCHandle = mhDC;

	if (sWindowHandleForMessageBox == mWindowHandle)
	{
        sWindowHandleForMessageBox = NULL;
	}

    // zero out mWindowHandle and mhDC before destroying window so window
	// Pre-clear local handles so fallback message loop kicks in
    mWindowHandle = NULL;
    mhDC = NULL;

	std::promise<std::pair<HWND, HDC>> promise;

    auto window_work =
        [this,
		self = mWindowThread,
		oldWindowHandle,
		oldDCHandle,
         // bind CreateWindowEx() parameters by value instead of
         // back-referencing LLWindowWin32 members
		windowClassName = mWindowClassName,
		windowTitle = mWindowTitle,
		hInstance = mhInstance,
		window_rect,
		dw_ex_style,
		dw_style,
         &promise]
        ()
		{
            LL_DEBUGS("Window") << "recreateWindow(): window_work entry" << LL_ENDL;
            self->mWindowHandleThrd = 0;
            self->mhDCThrd = 0;

			if (oldWindowHandle)
			{
				if (oldDCHandle && !ReleaseDC(oldWindowHandle, oldDCHandle))
				{
                    LL_WARNS("Window") << "Failed to ReleaseDC" << LL_ENDL;
				}

                // important to call DestroyWindow() from the window thread
				if (!destroy_window_handler(oldWindowHandle))
				{

                    LL_WARNS("Window") << "Failed to properly close window before recreating it!"
                        << LL_ENDL;
				}
			}

            auto handle = CreateWindowEx(dw_ex_style,
                windowClassName,
                windowTitle,
				WS_CLIPSIBLINGS | WS_CLIPCHILDREN | dw_style,
				window_rect.left,
				window_rect.top,
				window_rect.right - window_rect.left,
				window_rect.bottom - window_rect.top,
                NULL,
                NULL,
				hInstance,
                NULL);

            if (! handle)
			{
                // Failed to create window: clear the variables. This
                // assignment is valid because we're running on mWindowThread.
                self->mWindowHandleThrd = NULL;
                self->mhDCThrd = 0;
			}
            else
			{
                // Update mWindowThread's own mWindowHandle and mhDC.
                self->mWindowHandleThrd = handle;
                self->mhDCThrd = GetDC(handle);

                // S24: ghosting/"(Not Responding)" tracking is per-thread, so this must run
                // on this window's own creation thread, not wherever LLWindowWin32's ctor
                // happens to run. Real, documented Win32 API for exactly this case: a known,
                // intentional, bounded main-thread stall (e.g. a full shader reload
                // triggered by toggling SSR/Mirrors/HDR/Water in Preferences, which blocks
                // the message pump for real seconds) that isn't an actual hang. Without this,
                // Windows paints the grey "ghost window"/Not Responding overlay a few seconds
                // in, which has led users to conclude the viewer crashed and kill it via Task
                // Manager mid-reload - losing nothing technically, but a bad, confusing
                // experience for something that was always going to finish on its own.
                DisableProcessWindowsGhosting();
			}

			updateWindowRect();  // Possibly realign sizing

            // It's important to wake up the future either way.
            promise.set_value(std::make_pair(self->mWindowHandleThrd, self->mhDCThrd));
            LL_DEBUGS("Window") << "recreateWindow(): window_work done" << LL_ENDL;
		};
	// 🚚 Dispatch window_work to window thread via appropriate method
    // already have a window handle.
	if (!oldWindowHandle)
	{
        // Pass window_work using the WorkQueue: without an existing window
        // handle, the window thread can't call GetMessage().
        LL_DEBUGS("Window") << "posting window_work to WorkQueue" << LL_ENDL;
        mWindowThread->post(window_work);
	}
	else
    {
        // Pass window_work using PostMessage(). We can still
        // PostMessage(oldHandle) because oldHandle won't be destroyed until
        // the window thread has retrieved and executed window_work.
        LL_DEBUGS("Window") << "posting window_work to message queue" << LL_ENDL;
        mWindowThread->Post(oldWindowHandle, window_work);
    }

    auto future = promise.get_future();
    // This blocks until mWindowThread processes CreateWindowEx() and calls
    // promise.set_value().
    auto pair = future.get();
    mWindowHandle = pair.first;
    mhDC = pair.second;

	sWindowHandleForMessageBox = mWindowHandle;
}

// S24: real WGL shared-context creation used to live here; both call sites
// (switchContext()'s non-DX_RENDER #else branch, LLImageDXThread's ctor in
// llimagedx.cpp) are GL-only and dead under DX_RENDER. Stubbed to match
// LLWindowHeadless::createSharedContext()'s "no shared context available"
// convention (llwindowheadless.h).
void* LLWindowWin32::createSharedContext()
{
	return nullptr;
}

void LLWindowWin32::makeContextCurrent(void* contextPtr)
{
	wglMakeCurrent(mhDC, (HGLRC)contextPtr);
}

void LLWindowWin32::destroySharedContext(void* contextPtr)
{
	wglDeleteContext((HGLRC)contextPtr);
}

void LLWindowWin32::toggleVSync(bool enable_vsync)
{
	// S24: mhDC/mhRC are never populated under DX_RENDER (this build is
	// DX_RENDER-only). gDXSwapChain.setVSync() takes effect on the next
	// Present() call.
	gDXSwapChain.setVSync(enable_vsync);
	LL_INFOS("Window") << "VSync " << (enable_vsync ? "enabled" : "disabled") << " (DXGI present interval = " << (enable_vsync ? 1 : 0) << ")" << LL_ENDL;
}

void LLWindowWin32::setMainThreadMMCSSBoost(bool high)
{
	// S24 : the main thread is registered with the "Games" MMCSS task in the constructor; this moves it between that
	// task's normal and high priority
	if (!mMMCSSHandle)
	{
		return;
	}
	if (!AvSetMmThreadPriority(mMMCSSHandle, high ? AVRT_PRIORITY_HIGH : AVRT_PRIORITY_NORMAL))
	{
		LL_WARNS("Window") << "AvSetMmThreadPriority failed: " << GetLastError() << LL_ENDL;
		return;
	}
	LL_INFOS("Window") << "Main thread MMCSS priority " << (high ? "HIGH" : "NORMAL") << LL_ENDL;
}

void LLWindowWin32::moveWindow(const LLCoordScreen& position, const LLCoordScreen& size)
{
	if (mIsMouseClipping)
	{
		RECT client_rect_in_screen_space;
		if (getClientRectInScreenSpace(&client_rect_in_screen_space))
		{
			ClipCursor(&client_rect_in_screen_space);
		}
	}

	// if the window was already maximized, MoveWindow seems to still set the maximized flag even if
	// the window is smaller than maximized.
	// So we're going to do a restore first (which is a ShowWindow call) (SL-44655).

	// THIS CAUSES DEV-15484 and DEV-15949
	//ShowWindow(mWindowHandle, SW_RESTORE);
	// NOW we can call MoveWindow
	mWindowThread->post([=]()
		{
			MoveWindow(mWindowHandle, position.mX, position.mY, size.mX, size.mY, TRUE);
		});
}

void LLWindowWin32::setTitle(const std::string title)
{
	// TODO: Do we need to use the wide string version of this call
	// to support non-ascii usernames (and region names?)
	mWindowThread->post([=]()
		{
            SetWindowText(mWindowHandle, ll_convert<std::wstring>(title).c_str());
		});
}

bool LLWindowWin32::setCursorPosition(const LLCoordWindow position)
{
	ASSERT_MAIN_THREAD();

	if (!mWindowHandle)
	{
		return false;
	}

	LLCoordScreen screen_pos(position.convert());

	// instantly set the cursor position from the app's point of view
	mCursorPosition = position;
	mLastCursorPosition = position;

	// Inform the application of the new mouse position (needed for per-frame
	// hover/picking to function).
	mCallbacks->handleMouseMove(this, position.convert(), (MASK)0);

	// actually set the cursor position on the window thread
	mWindowThread->post([=]()
		{
			// actually set the OS cursor position
			SetCursorPos(screen_pos.mX, screen_pos.mY);
		});

	return true;
}

bool LLWindowWin32::getCursorPosition(LLCoordWindow* position)
{
	ASSERT_MAIN_THREAD();
	if (!position)
	{
		return false;
	}

	*position = mCursorPosition;
	return true;
}

bool LLWindowWin32::getCursorDelta(LLCoordCommon* delta)
{
	if (delta == nullptr)
	{
		return false;
	}

	*delta = mMouseFrameDelta;

	return true;
}

void LLWindowWin32::hideCursor()
{
	ASSERT_MAIN_THREAD();

	mWindowThread->post([=]()
		{
			while (ShowCursor(FALSE) >= 0)
			{
				// nothing, wait for cursor to push down
			}
		});

	mCursorHidden = true;
	mHideCursorPermanent = true;
}

void LLWindowWin32::showCursor()
{

	ASSERT_MAIN_THREAD();

	mWindowThread->post([=]()
		{
			// makes sure the cursor shows up
			while (ShowCursor(TRUE) < 0)
			{
				// do nothing, wait for cursor to pop out
			}
		});

	mCursorHidden = false;
	mHideCursorPermanent = false;
}

void LLWindowWin32::showCursorFromMouseMove()
{
	if (!mHideCursorPermanent)
	{
		showCursor();
	}
}

void LLWindowWin32::hideCursorUntilMouseMove()
{
	if (!mHideCursorPermanent && mMouseVanish)
	{
		hideCursor();
		mHideCursorPermanent = false;
	}
}

bool LLWindowWin32::isCursorHidden()
{
	return mCursorHidden;
}

HCURSOR LLWindowWin32::loadColorCursor(LPCTSTR name)
{
	return (HCURSOR)LoadImage(mhInstance,
		name,
		IMAGE_CURSOR,
		0,    // default width
		0,    // default height
		LR_DEFAULTCOLOR);
}

void LLWindowWin32::initCursors()
{
	mCursor[UI_CURSOR_ARROW] = LoadCursor(NULL, IDC_ARROW);
	mCursor[UI_CURSOR_WAIT] = LoadCursor(NULL, IDC_WAIT);
	mCursor[UI_CURSOR_HAND] = LoadCursor(NULL, IDC_HAND);
	mCursor[UI_CURSOR_IBEAM] = LoadCursor(NULL, IDC_IBEAM);
	mCursor[UI_CURSOR_CROSS] = LoadCursor(NULL, IDC_CROSS);
	mCursor[UI_CURSOR_SIZENWSE] = LoadCursor(NULL, IDC_SIZENWSE);
	mCursor[UI_CURSOR_SIZENESW] = LoadCursor(NULL, IDC_SIZENESW);
	mCursor[UI_CURSOR_SIZEWE] = LoadCursor(NULL, IDC_SIZEWE);
	mCursor[UI_CURSOR_SIZENS] = LoadCursor(NULL, IDC_SIZENS);
	mCursor[UI_CURSOR_SIZEALL] = LoadCursor(NULL, IDC_SIZEALL);
	mCursor[UI_CURSOR_NO] = LoadCursor(NULL, IDC_NO);
	mCursor[UI_CURSOR_WORKING] = LoadCursor(NULL, IDC_APPSTARTING);

	HMODULE module = GetModuleHandle(NULL);
	mCursor[UI_CURSOR_TOOLGRAB] = LoadCursor(module, TEXT("TOOLGRAB"));
	mCursor[UI_CURSOR_TOOLLAND] = LoadCursor(module, TEXT("TOOLLAND"));
	mCursor[UI_CURSOR_TOOLFOCUS] = LoadCursor(module, TEXT("TOOLFOCUS"));
	mCursor[UI_CURSOR_TOOLCREATE] = LoadCursor(module, TEXT("TOOLCREATE"));
	mCursor[UI_CURSOR_ARROWDRAG] = LoadCursor(module, TEXT("ARROWDRAG"));
	mCursor[UI_CURSOR_ARROWCOPY] = LoadCursor(module, TEXT("ARROWCOPY"));
	mCursor[UI_CURSOR_ARROWDRAGMULTI] = LoadCursor(module, TEXT("ARROWDRAGMULTI"));
	mCursor[UI_CURSOR_ARROWCOPYMULTI] = LoadCursor(module, TEXT("ARROWCOPYMULTI"));
	mCursor[UI_CURSOR_NOLOCKED] = LoadCursor(module, TEXT("NOLOCKED"));
	mCursor[UI_CURSOR_ARROWLOCKED] = LoadCursor(module, TEXT("ARROWLOCKED"));
	mCursor[UI_CURSOR_GRABLOCKED] = LoadCursor(module, TEXT("GRABLOCKED"));
	mCursor[UI_CURSOR_TOOLTRANSLATE] = LoadCursor(module, TEXT("TOOLTRANSLATE"));
	mCursor[UI_CURSOR_TOOLROTATE] = LoadCursor(module, TEXT("TOOLROTATE"));
	mCursor[UI_CURSOR_TOOLSCALE] = LoadCursor(module, TEXT("TOOLSCALE"));
	mCursor[UI_CURSOR_TOOLCAMERA] = LoadCursor(module, TEXT("TOOLCAMERA"));
	mCursor[UI_CURSOR_TOOLPAN] = LoadCursor(module, TEXT("TOOLPAN"));
	mCursor[UI_CURSOR_TOOLZOOMIN] = LoadCursor(module, TEXT("TOOLZOOMIN"));
	mCursor[UI_CURSOR_TOOLZOOMOUT] = LoadCursor(module, TEXT("TOOLZOOMOUT"));
	mCursor[UI_CURSOR_TOOLPICKOBJECT3] = LoadCursor(module, TEXT("TOOLPICKOBJECT3"));
	mCursor[UI_CURSOR_PIPETTE] = LoadCursor(module, TEXT("TOOLPIPETTE"));
	mCursor[UI_CURSOR_TOOLSIT] = LoadCursor(module, TEXT("TOOLSIT"));
	mCursor[UI_CURSOR_TOOLBUY] = LoadCursor(module, TEXT("TOOLBUY"));
	mCursor[UI_CURSOR_TOOLOPEN] = LoadCursor(module, TEXT("TOOLOPEN"));
	mCursor[UI_CURSOR_TOOLPATHFINDING] = LoadCursor(module, TEXT("TOOLPATHFINDING"));
	mCursor[UI_CURSOR_TOOLPATHFINDING_PATH_START_ADD] = LoadCursor(module, TEXT("TOOLPATHFINDINGPATHSTARTADD"));
	mCursor[UI_CURSOR_TOOLPATHFINDING_PATH_START] = LoadCursor(module, TEXT("TOOLPATHFINDINGPATHSTART"));
	mCursor[UI_CURSOR_TOOLPATHFINDING_PATH_END] = LoadCursor(module, TEXT("TOOLPATHFINDINGPATHEND"));
	mCursor[UI_CURSOR_TOOLPATHFINDING_PATH_END_ADD] = LoadCursor(module, TEXT("TOOLPATHFINDINGPATHENDADD"));
	mCursor[UI_CURSOR_TOOLNO] = LoadCursor(module, TEXT("TOOLNO"));

	// Color cursors
	mCursor[UI_CURSOR_TOOLPLAY] = loadColorCursor(TEXT("TOOLPLAY"));
	mCursor[UI_CURSOR_TOOLPAUSE] = loadColorCursor(TEXT("TOOLPAUSE"));
	mCursor[UI_CURSOR_TOOLMEDIAOPEN] = loadColorCursor(TEXT("TOOLMEDIAOPEN"));

	// Note: custom cursors that are not found make LoadCursor() return NULL.
	for (S32 i = 0; i < UI_CURSOR_COUNT; i++)
	{
		if (!mCursor[i])
		{
			mCursor[i] = LoadCursor(NULL, IDC_ARROW);
		}
	}
}

void LLWindowWin32::updateCursor()
{
	ASSERT_MAIN_THREAD();
	if (mNextCursor == UI_CURSOR_ARROW
		&& mBusyCount > 0)
	{
		mNextCursor = UI_CURSOR_WORKING;
	}

	if (mCurrentCursor != mNextCursor)
	{
		mCurrentCursor = mNextCursor;
		auto nextCursor = mCursor[mNextCursor];
		mWindowThread->post([=]()
			{
				SetCursor(nextCursor);
			});
	}
}

ECursorType LLWindowWin32::getCursor() const
{
	return mCurrentCursor;
}

void LLWindowWin32::captureMouse()
{
	SetCapture(mWindowHandle);
}

void LLWindowWin32::releaseMouse()
{
	ReleaseCapture();
}

void LLWindowWin32::delayInputProcessing()
{
	mInputProcessingPaused = true;
}

void LLWindowWin32::gatherInput(bool app_has_focus)
{
	ASSERT_MAIN_THREAD();
	MSG msg;

	{
		LLMutexLock lock(&mRawMouseMutex);
		mMouseFrameDelta = mRawMouseDelta;

		mRawMouseDelta.mX = 0;
		mRawMouseDelta.mY = 0;
	}

	if (mWindowThread->getQueue().size())
	{
		kickWindowThread();
	}

	while (mWindowThread->mMessageQueue.tryPopBack(msg))
	{
		if (mInputProcessingPaused)
		{
			continue;
		}

		// For async host by name support.  Really hacky.
		if (gAsyncMsgCallback && (LL_WM_HOST_RESOLVED == msg.message))
		{
			gAsyncMsgCallback(msg);
		}
	}

	{
		S32 msg_count = 0;
		while ((msg_count < MAX_MESSAGE_PER_UPDATE) && PeekMessage(&msg, NULL, WM_USER, WM_USER, PM_REMOVE))
		{
			TranslateMessage(&msg);
			DispatchMessage(&msg);
			msg_count++;
		}
	}

	{
		//process any pending functions
		std::function<void()> curFunc;
		while (mFunctionQueue.tryPopBack(curFunc))
		{
			curFunc();
		}
	}

	// send one and only one mouse move event per frame BEFORE handling mouse button presses
	if (mLastCursorPosition != mCursorPosition)
	{
		mCallbacks->handleMouseMove(this, mCursorPosition.convert(), mMouseMask);
	}

	mLastCursorPosition = mCursorPosition;

	{
		// handle mouse button presses AFTER updating mouse cursor position
		std::function<void()> curFunc;
		while (mMouseQueue.tryPopBack(curFunc))
		{
			curFunc();
		}
	}

	mInputProcessingPaused = false;

	updateCursor();

	// S24 : SDL game controller events, main thread once per frame
	LLGameControl::processEvents(app_has_focus);
}

static LLTrace::BlockTimerStatHandle FTM_MOUSEHANDLER("Handle Mouse");

#define WINDOW_IMP_POST(x) window_imp->post([=]() { x; })

LRESULT CALLBACK LLWindowWin32::mainWindowProc(HWND h_wnd, UINT u_msg, WPARAM w_param, LPARAM l_param)
{
	ASSERT_WINDOW_THREAD();

	if (u_msg == WM_POST_FUNCTION_)
	{
		// from LLWindowWin32Thread::Post()
		// Cast l_param back to the pointer to the heap FuncType
		// allocated by Post(). Capture in unique_ptr so we'll delete
		// once we're done with it.
		std::unique_ptr<LLWindowWin32Thread::FuncType>
			ptr(reinterpret_cast<LLWindowWin32Thread::FuncType*>(l_param));
		(*ptr)();
		return 0;
	}

	// Ignore clicks not originated in the client area, i.e. mouse-up events not preceded with a WM_LBUTTONDOWN.
	// This helps prevent avatar walking after maximizing the window by double-clicking the title bar.
	static bool sHandleLeftMouseUp = true;

	// Ignore the double click received right after activating app.
	// This is to avoid triggering double click teleport after returning focus (see MAINT-3786).
	static bool sHandleDoubleClick = true;

	LLWindowWin32* window_imp = (LLWindowWin32*)GetWindowLongPtr(h_wnd, GWLP_USERDATA);

	if (NULL != window_imp)
	{
		// Juggle to make sure we can get negative positions for when
		// mouse is outside window.
		LLCoordWindow window_coord((S32)(S16)LOWORD(l_param), (S32)(S16)HIWORD(l_param));

		// pass along extended flag in mask
		MASK mask = (l_param >> 16 & KF_EXTENDED) ? MASK_EXTENDED : 0x0;
		bool eat_keystroke = true;

		switch (u_msg)
		{
			RECT    update_rect;
			S32     update_width;
			S32     update_height;

		case WM_TIMER:
		{
			WINDOW_IMP_POST(window_imp->mCallbacks->handleTimerEvent(window_imp));
			break;
		}

		case WM_DEVICECHANGE:
		{
			if (w_param == DBT_DEVNODES_CHANGED || w_param == DBT_DEVICEARRIVAL)
			{
				WINDOW_IMP_POST(window_imp->mCallbacks->handleDeviceChange(window_imp));

				return 1;
			}
			break;
		}

		case WM_PAINT:
		{
			GetUpdateRect(window_imp->mWindowHandle, &update_rect, FALSE);
			update_width = update_rect.right - update_rect.left + 1;
			update_height = update_rect.bottom - update_rect.top + 1;

			WINDOW_IMP_POST(window_imp->mCallbacks->handlePaint(window_imp, update_rect.left, update_rect.top,
				update_width, update_height));
			break;
		}
		case WM_PARENTNOTIFY:
		{
			break;
		}

		case WM_SETCURSOR:
		{
			// This message is sent whenever the cursor is moved in a window.
			// You need to set the appropriate cursor appearance.

			// Only take control of cursor over client region of window
			// This allows Windows(tm) to handle resize cursors, etc.
			if (LOWORD(l_param) == HTCLIENT)
			{
				SetCursor(window_imp->mCursor[window_imp->mCurrentCursor]);
				return 0;
			}
			break;
		}
		case WM_ENTERMENULOOP:
		{
			WINDOW_IMP_POST(window_imp->mCallbacks->handleWindowBlock(window_imp));
			break;
		}

		case WM_EXITMENULOOP:
		{
			WINDOW_IMP_POST(window_imp->mCallbacks->handleWindowUnblock(window_imp));
			break;
		}

		case WM_ACTIVATEAPP:
		{
			// S24: resolve ownership now, not inside the deferred lambda - thread
			// ids can be reused once a thread exits.
			const bool losing_focus_to_own_process =
				!w_param && is_thread_from_current_process(static_cast<DWORD>(l_param));

			window_imp->post([=]()
				{
					// This message should be sent whenever the app gains or loses focus.
					BOOL activating = (BOOL)w_param;

					// S24: a native file dialog runs on its own worker thread in this
					// same process. Focus moving to one of those must not be treated
					// as switching to another application: mFullscreen (legacy
					// exclusive display-mode fullscreen) would otherwise minimize the
					// viewer and drop the display resolution, burying the dialog it
					// just opened. WindowBorderless (S24's actual fullscreen mode)
					// never runs the block below in the first place, so this guard
					// only matters for the legacy path, but skipping unconditionally
					// also avoids spurious double-click/joystick-reset churn for it.
					if (losing_focus_to_own_process)
					{
						return;
					}

					if (window_imp->mFullscreen)
					{
						// When we run fullscreen, restoring or minimizing the app needs
						// to switch the screen resolution
						if (activating)
						{
							window_imp->setFullscreenResolution();
							window_imp->restore();
						}
						else
						{
							window_imp->minimize();
							window_imp->resetDisplayResolution();
						}
					}

					if (!activating)
					{
						sHandleDoubleClick = false;
					}

					window_imp->mCallbacks->handleActivateApp(window_imp, activating);
				});
			break;
		}
		case WM_ACTIVATE:
		{
			window_imp->post([=]()
				{
					// Can be one of WA_ACTIVE, WA_CLICKACTIVE, or WA_INACTIVE
					BOOL activating = (LOWORD(w_param) != WA_INACTIVE);

					if (!activating && LLWinImm::isAvailable() && window_imp->mPreeditor)
					{
						window_imp->interruptLanguageTextInput();
					}
				});

			break;
		}

		case WM_QUERYOPEN:
			// TODO: use this to return a nice icon
			break;

		case WM_SYSCOMMAND:
		{
			switch (w_param)
			{
			case SC_KEYMENU:
				// Disallow the ALT key from triggering the default system menu.
				return 0;

			case SC_SCREENSAVE:
			case SC_MONITORPOWER:
				// eat screen save messages and prevent them!
				return 0;

			// S24: Handle maximize/restore for borderless windows
			case SC_MAXIMIZE:
				if (window_imp->mBorderless)
				{
					window_imp->post([=]() { window_imp->maximizeBorderless(); });
					return 0;
				}
				break;

			case SC_RESTORE:
				if (window_imp->mBorderless)
				{
					window_imp->post([=]() { window_imp->restoreBorderless(); });
					return 0;
				}
				break;
			}
			break;
		}
		case WM_CLOSE:
		{
			window_imp->post([=]()
				{
					// Will the app allow the window to close?
                    if (window_imp->mCallbacks->handleCloseRequest(window_imp, true))
					{
						// Get the app to initiate cleanup.
						window_imp->mCallbacks->handleQuit(window_imp);
						// The app is responsible for calling destroyWindow when done with GL
					}
				});
			return 0;
		}
		case WM_DESTROY:
		{
			if (window_imp->shouldPostQuit())
			{
				PostQuitMessage(0);  // Posts WM_QUIT with an exit code of 0
			}
            return 0;
        }
        case WM_QUERYENDSESSION:
        {
            // Generally means that OS is going to shut down or user is going to log off.
            // Can use ShutdownBlockReasonCreate here.
            LL_INFOS("Window") << "Received WM_QUERYENDSESSION with wParam: " << (U32)w_param << " lParam: " << (U32)l_param << LL_ENDL;
            return TRUE; // 1 = ok to end session. 0 no longer works by itself, use ShutdownBlockReasonCreate
        }
        case WM_ENDSESSION:
        {
            // OS session is shutting down, initiate cleanup.
            // Comes after WM_QUERYENDSESSION
            LL_INFOS("Window") << "Received WM_ENDSESSION with wParam: " << (U32)w_param << " lParam: " << (U32)l_param << LL_ENDL;
            unsigned int end_session_flags = (U32)l_param;

            if (w_param == TRUE // if true, session is ending
                || end_session_flags == 0 // not possible to determine type of the event
                // || (end_session_flags & ENDSESSION_CLOSEAPP)) system update or low resources, must be acompanied by w_param == TRUE
                || (end_session_flags & ENDSESSION_CRITICAL) // will shutdown regardless of app state
                || (end_session_flags & ENDSESSION_LOGOFF)) // logoff, can delay shutdown
            {
                window_imp->post([=]()
                {
                    // Check if app needs cleanup or can be closed immediately.
                    if (window_imp->mCallbacks->handleSessionExit(window_imp))
                    {
                        // Get the app to initiate cleanup.
                        window_imp->mCallbacks->handleQuit(window_imp);
                    }
                });
                // Give app a second to finish up. That's not enough for a clean exit,
                // but better than nothing.
                // Todo: sync this better, some kind of waitForResult? Can't wait forever,
                // but for ENDSESSION_LOGOFF can potentially use ShutdownBlockReasonCreate
                // for a bigger delay.
                ms_sleep(1000);
            }
            // Don't need to post quit or destroy window,
            // if session is ending OS is going to take care of it.
			return 0;
		}
		case WM_COMMAND:
		{
			if (!HIWORD(w_param)) // this message is from a menu
			{
				WINDOW_IMP_POST(window_imp->mCallbacks->handleMenuSelect(window_imp, LOWORD(w_param)));
			}
			break;
		}
		case WM_SYSKEYDOWN:
		{
			// allow system keys, such as ALT-F4 to be processed by Windows
			eat_keystroke = false;
			// intentional fall-through here
			[[fallthrough]];
		}
		case WM_KEYDOWN:
		{
			window_imp->post([=]()
				{
					window_imp->mKeyCharCode = 0; // don't know until wm_char comes in next
					window_imp->mKeyScanCode = (l_param >> 16) & 0xff;
					window_imp->mKeyVirtualKey = (U32)w_param;
					window_imp->mRawMsg = u_msg;
					window_imp->mRawWParam = (U32)w_param;
					window_imp->mRawLParam = (U32)l_param;

					gKeyboard->handleKeyDown((U16)w_param, mask);
				});
			if (eat_keystroke) return 0;    // skip DefWindowProc() handling if we're consuming the keypress
			break;
		}
		case WM_SYSKEYUP:
			eat_keystroke = false;
			// intentional fall-through here
			[[fallthrough]];
		case WM_KEYUP:
		{
			window_imp->post([=]()
				{
					window_imp->mKeyScanCode = (l_param >> 16) & 0xff;
					window_imp->mKeyVirtualKey = (U32)w_param;
					window_imp->mRawMsg = u_msg;
					window_imp->mRawWParam = (U32)w_param;
					window_imp->mRawLParam = (U32)l_param;

					{
						gKeyboard->handleKeyUp((U16)w_param, mask);
					}
				});
			if (eat_keystroke) return 0;    // skip DefWindowProc() handling if we're consuming the keypress
			break;
		}
		case WM_IME_SETCONTEXT:
		{
			if (LLWinImm::isAvailable() && window_imp->mPreeditor)
			{
				l_param &= ~ISC_SHOWUICOMPOSITIONWINDOW;
				// Invoke DefWinProc with the modified LPARAM.
			}
			break;
		}
		case WM_IME_STARTCOMPOSITION:
		{
			if (LLWinImm::isAvailable() && window_imp->mPreeditor)
			{
				WINDOW_IMP_POST(window_imp->handleStartCompositionMessage());
				return 0;
			}
			break;
		}
		case WM_IME_ENDCOMPOSITION:
		{
			if (LLWinImm::isAvailable() && window_imp->mPreeditor)
			{
				return 0;
			}
			break;
		}
		case WM_IME_COMPOSITION:
		{
			if (LLWinImm::isAvailable() && window_imp->mPreeditor)
			{
				// S24 BACKPORT (#6406): capture the composition snapshot now,
				// on the window thread, not later inside the deferred callback.
				LLImeCompositionSnapshot snapshot =
					captureImeCompositionSnapshot(h_wnd, static_cast<U32>(l_param));
				window_imp->post([window_imp, snapshot = std::move(snapshot)]()
				{
					window_imp->handleCompositionMessage(snapshot);
				});
				return 0;
			}
			break;
		}
		case WM_IME_REQUEST:
		{
			if (LLWinImm::isAvailable() && window_imp->mPreeditor)
			{
				LRESULT result;
				window_imp->handleImeRequests(w_param, l_param, &result);
				return result;
			}
			break;
		}
		case WM_CHAR:
		{
			window_imp->post([=]()
				{
					window_imp->mKeyCharCode = (U32)w_param;
					window_imp->mRawMsg = u_msg;
					window_imp->mRawWParam = (U32)w_param;
					window_imp->mRawLParam = (U32)l_param;

					// Should really use WM_UNICHAR eventually, but it requires a specific Windows version and I need
					// to figure out how that works. - Doug
					//
					// ... Well, I don't think so.
					// How it works is explained in Win32 API document, but WM_UNICHAR didn't work
					// as specified at least on Windows XP SP1 Japanese version.  I have never used
					// it since then, and I'm not sure whether it has been fixed now, but I don't think
					// it is worth trying.  The good old WM_CHAR works just fine even for supplementary
					// characters.  We just need to take care of surrogate pairs sent as two WM_CHAR's
					// by ourselves.  It is not that tough.  -- Alissa Sabre @ SL

					// Even if LLWindowCallbacks::handleUnicodeChar(llwchar, bool) returned false,
					// we *did* processed the event, so I believe we should not pass it to DefWindowProc...
					window_imp->handleUnicodeUTF16((U16)w_param, gKeyboard->currentMask(false));
				});
			return 0;
		}
		case WM_NCLBUTTONDOWN:
		{
			{
				// A click in a non-client area, e.g. title bar or window border.
				window_imp->post([=]()
					{
						sHandleLeftMouseUp = false;
						sHandleDoubleClick = true;
					});
			}
			break;
		}
		case WM_LBUTTONDOWN:
		{
			{
				LL_RECORD_BLOCK_TIME(FTM_MOUSEHANDLER);
				window_imp->postMouseButtonEvent([=]()
					{
						sHandleLeftMouseUp = true;

						if (LLWinImm::isAvailable() && window_imp->mPreeditor)
						{
							window_imp->interruptLanguageTextInput();
						}

						MASK mask = gKeyboard->currentMask(true);
						auto gl_coord = window_imp->mCursorPosition.convert();
						window_imp->mCallbacks->handleMouseMove(window_imp, gl_coord, mask);
						window_imp->mCallbacks->handleMouseDown(window_imp, gl_coord, mask);
					});

				return 0;
			}
			break;
		}

		case WM_LBUTTONDBLCLK:
		{
			window_imp->postMouseButtonEvent([=]()
				{
					if (!sHandleDoubleClick)
					{
						sHandleDoubleClick = true;
						return;
					}
					MASK mask = gKeyboard->currentMask(true);

					// generate move event to update mouse coordinates
					window_imp->mCursorPosition = window_coord;
					window_imp->mCallbacks->handleLeftMouseDoubleClick(window_imp, window_imp->mCursorPosition.convert(), mask);
				});

			return 0;
		}
		case WM_LBUTTONUP:
		{
			{
				window_imp->postMouseButtonEvent([=]()
					{
						LL_RECORD_BLOCK_TIME(FTM_MOUSEHANDLER);
						if (!sHandleLeftMouseUp)
						{
							sHandleLeftMouseUp = true;
							return;
						}
						sHandleDoubleClick = true;

						MASK mask = gKeyboard->currentMask(true);
						// generate move event to update mouse coordinates
						window_imp->mCursorPosition = window_coord;
						window_imp->mCallbacks->handleMouseUp(window_imp, window_imp->mCursorPosition.convert(), mask);
					});
			}
			return 0;
		}
		case WM_RBUTTONDBLCLK:
		{
			window_imp->postMouseButtonEvent([=]()
				{
					if (!sHandleDoubleClick)
					{
						sHandleDoubleClick = true;
						return;
					}
					MASK mask = gKeyboard->currentMask(true);

					// generate move event to update mouse coordinates
					window_imp->mCursorPosition = window_coord;
					window_imp->mCallbacks->handleRightMouseDoubleClick(window_imp, window_imp->mCursorPosition.convert(), mask);
				});

			return 0;
		}
		case WM_RBUTTONDOWN:
		{
			{
				LL_RECORD_BLOCK_TIME(FTM_MOUSEHANDLER);
				window_imp->post([=]()
					{
						if (LLWinImm::isAvailable() && window_imp->mPreeditor)
						{
							WINDOW_IMP_POST(window_imp->interruptLanguageTextInput());
						}

						MASK mask = gKeyboard->currentMask(true);
						// generate move event to update mouse coordinates
						auto gl_coord = window_imp->mCursorPosition.convert();
						window_imp->mCallbacks->handleMouseMove(window_imp, gl_coord, mask);
						window_imp->mCallbacks->handleRightMouseDown(window_imp, gl_coord, mask);
					});
			}
			return 0;
		}
		break;

		case WM_RBUTTONUP:
		{
			{
				LL_RECORD_BLOCK_TIME(FTM_MOUSEHANDLER);
				window_imp->postMouseButtonEvent([=]()
					{
						MASK mask = gKeyboard->currentMask(true);
						window_imp->mCallbacks->handleRightMouseUp(window_imp, window_imp->mCursorPosition.convert(), mask);
					});
			}
		}
		break;

		case WM_MBUTTONDBLCLK:
		{
			window_imp->postMouseButtonEvent([=]()
				{
					if (!sHandleDoubleClick)
					{
						sHandleDoubleClick = true;
						return;
					}
					MASK mask = gKeyboard->currentMask(true);

					// generate move event to update mouse coordinates
					window_imp->mCursorPosition = window_coord;
					window_imp->mCallbacks->handleMiddleMouseDoubleClick(window_imp, window_imp->mCursorPosition.convert(), mask);
				});
			return 0;
		}

		case WM_MBUTTONDOWN:
		{
			{
				LL_RECORD_BLOCK_TIME(FTM_MOUSEHANDLER);
				window_imp->postMouseButtonEvent([=]()
					{
						if (LLWinImm::isAvailable() && window_imp->mPreeditor)
						{
							window_imp->interruptLanguageTextInput();
						}

						MASK mask = gKeyboard->currentMask(true);
						window_imp->mCallbacks->handleMiddleMouseDown(window_imp, window_imp->mCursorPosition.convert(), mask);
					});
			}
			return 0;
		}
		break;

		case WM_MBUTTONUP:
		{
			{
				LL_RECORD_BLOCK_TIME(FTM_MOUSEHANDLER);
				window_imp->postMouseButtonEvent([=]()
					{
						MASK mask = gKeyboard->currentMask(true);
						window_imp->mCallbacks->handleMiddleMouseUp(window_imp, window_imp->mCursorPosition.convert(), mask);
					});
			}
		}
		break;
		case WM_XBUTTONDBLCLK:
			// TODO: not supported yet.
			// Fall through to WM_XBUTTONDOWN for now.
		case WM_XBUTTONDOWN:
		{
			window_imp->postMouseButtonEvent([=]()
				{
					LL_RECORD_BLOCK_TIME(FTM_MOUSEHANDLER);
					S32 button = GET_XBUTTON_WPARAM(w_param);
					if (LLWinImm::isAvailable() && window_imp->mPreeditor)
					{
						window_imp->interruptLanguageTextInput();
					}

					MASK mask = gKeyboard->currentMask(true);
					// Windows uses numbers 1 and 2 for buttons, remap to 4, 5
					window_imp->mCallbacks->handleOtherMouseDown(window_imp, window_imp->mCursorPosition.convert(), mask, button + 3);
				});
		}
		break;

		case WM_XBUTTONUP:
		{
			window_imp->postMouseButtonEvent([=]()
				{
					LL_RECORD_BLOCK_TIME(FTM_MOUSEHANDLER);

					S32 button = GET_XBUTTON_WPARAM(w_param);
					MASK mask = gKeyboard->currentMask(true);
					// Windows uses numbers 1 and 2 for buttons, remap to 4, 5
					window_imp->mCallbacks->handleOtherMouseUp(window_imp, window_imp->mCursorPosition.convert(), mask, button + 3);
				});
		}
		break;

		case WM_MOUSEWHEEL:
		{
			static short z_delta = 0;

			RECT    client_rect;

			// eat scroll events that occur outside our window, since we use mouse position to direct scroll
			// instead of keyboard focus
			// NOTE: mouse_coord is in *window* coordinates for scroll events
			POINT mouse_coord = { (S32)(S16)LOWORD(l_param), (S32)(S16)HIWORD(l_param) };

			if (ScreenToClient(window_imp->mWindowHandle, &mouse_coord)
				&& GetClientRect(window_imp->mWindowHandle, &client_rect))
			{
				// we have a valid mouse point and client rect
				if (mouse_coord.x < client_rect.left || client_rect.right < mouse_coord.x
					|| mouse_coord.y < client_rect.top || client_rect.bottom < mouse_coord.y)
				{
					// mouse is outside of client rect, so don't do anything
					return 0;
				}
			}

			S16 incoming_z_delta = HIWORD(w_param);
			z_delta += incoming_z_delta;
			// cout << "z_delta " << z_delta << endl;

			// current mouse wheels report changes in increments of zDelta (+120, -120)
			// Future, higher resolution mouse wheels may report smaller deltas.
			// So we sum the deltas and only act when we've exceeded WHEEL_DELTA
			//
			// If the user rapidly spins the wheel, we can get messages with
			// large deltas, like 480 or so.  Thus we need to scroll more quickly.
			if (z_delta <= -WHEEL_DELTA || WHEEL_DELTA <= z_delta)
			{
				short clicks = -z_delta / WHEEL_DELTA;
				WINDOW_IMP_POST(window_imp->mCallbacks->handleScrollWheel(window_imp, clicks));
				z_delta = 0;
			}
			return 0;
		}
		/*
		// TODO: add this after resolving _WIN32_WINNT issue
		case WM_MOUSELEAVE:
		{
		window_imp->mCallbacks->handleMouseLeave(window_imp);

		//              TRACKMOUSEEVENT track_mouse_event;
		//              track_mouse_event.cbSize = sizeof( TRACKMOUSEEVENT );
		//              track_mouse_event.dwFlags = TME_LEAVE;
		//              track_mouse_event.hwndTrack = h_wnd;
		//              track_mouse_event.dwHoverTime = HOVER_DEFAULT;
		//              TrackMouseEvent( &track_mouse_event );
		return 0;
		}
		*/
		case WM_MOUSEHWHEEL:
		{
			static short h_delta = 0;

			RECT    client_rect;

			// eat scroll events that occur outside our window, since we use mouse position to direct scroll
			// instead of keyboard focus
			// NOTE: mouse_coord is in *window* coordinates for scroll events
			POINT mouse_coord = { (S32)(S16)LOWORD(l_param), (S32)(S16)HIWORD(l_param) };

			if (ScreenToClient(window_imp->mWindowHandle, &mouse_coord)
				&& GetClientRect(window_imp->mWindowHandle, &client_rect))
			{
				// we have a valid mouse point and client rect
				if (mouse_coord.x < client_rect.left || client_rect.right < mouse_coord.x
					|| mouse_coord.y < client_rect.top || client_rect.bottom < mouse_coord.y)
				{
					// mouse is outside of client rect, so don't do anything
					return 0;
				}
			}

			S16 incoming_h_delta = HIWORD(w_param);
			h_delta += incoming_h_delta;

			// If the user rapidly spins the wheel, we can get messages with
			// large deltas, like 480 or so.  Thus we need to scroll more quickly.
			if (h_delta <= -WHEEL_DELTA || WHEEL_DELTA <= h_delta)
			{
				WINDOW_IMP_POST(window_imp->mCallbacks->handleScrollHWheel(window_imp, h_delta / WHEEL_DELTA));
				h_delta = 0;
			}
			return 0;
		}
		// Handle mouse movement within the window
		case WM_MOUSEMOVE:
		{
			// DO NOT use mouse event queue for move events to ensure cursor position is updated
			// when button events are handled
			WINDOW_IMP_POST(
				{

					MASK mask = gKeyboard->currentMask(true);
					window_imp->mMouseMask = mask;
					window_imp->mCursorPosition = window_coord;
				});
			return 0;
		}

		case WM_GETMINMAXINFO:
		{
			LPMINMAXINFO min_max = (LPMINMAXINFO)l_param;
			min_max->ptMinTrackSize.x = window_imp->mMinWindowWidth;
			min_max->ptMinTrackSize.y = window_imp->mMinWindowHeight;
			return 0;
		}

		case WM_MOVE:
		{
			window_imp->updateWindowRect();
			return 0;
		}
		case WM_SIZE:
		{
			window_imp->updateWindowRect();

			// There's an odd behavior with WM_SIZE that I would call a bug. If
			// the window is maximized, and you call MoveWindow() with a size smaller
			// than a maximized window, it ends up sending WM_SIZE with w_param set
			// to SIZE_MAXIMIZED -- which isn't true. So the logic below doesn't work.
			// (SL-44655). Fixed it by calling ShowWindow(SW_RESTORE) first (see
			// LLWindowWin32::moveWindow in this file).

			// If we are now restored, but we weren't before, this
			// means that the window was un-minimized.
			if (w_param == SIZE_RESTORED && window_imp->mLastSizeWParam != SIZE_RESTORED)
			{
				WINDOW_IMP_POST(window_imp->mCallbacks->handleActivate(window_imp, true));
			}

			// handle case of window being maximized from fully minimized state
			if (w_param == SIZE_MAXIMIZED && window_imp->mLastSizeWParam != SIZE_MAXIMIZED)
			{
				WINDOW_IMP_POST(window_imp->mCallbacks->handleActivate(window_imp, true));
			}

			// Also handle the minimization case
			if (w_param == SIZE_MINIMIZED && window_imp->mLastSizeWParam != SIZE_MINIMIZED)
			{
				WINDOW_IMP_POST(window_imp->mCallbacks->handleActivate(window_imp, false));
			}

			// S24: LL's visual_polish patch #321a6e962b adds setThreadPriorityHigh/Normal
			// calls here to save power when minimized - intentionally not applied. This
			// build's MMCSS "Pro Audio" registration already owns thread priority (for
			// max performance, not power-saving), and manual priority changes here would
			// conflict with the MMCSS scheduler.

			// Actually resize all of our views
			if (w_param != SIZE_MINIMIZED)
			{
				// Ignore updates for minimizing and minimized "windows"
				WINDOW_IMP_POST(window_imp->mCallbacks->handleResize(window_imp,
					LOWORD(l_param),
					HIWORD(l_param)));
			}

			window_imp->mLastSizeWParam = w_param;

			return 0;
		}

		case WM_DPICHANGED:
		{
			LPRECT lprc_new_scale;
			F32 new_scale = F32(LOWORD(w_param)) / F32(USER_DEFAULT_SCREEN_DPI);
			lprc_new_scale = (LPRECT)l_param;
			S32 new_width = lprc_new_scale->right - lprc_new_scale->left;
			S32 new_height = lprc_new_scale->bottom - lprc_new_scale->top;
			WINDOW_IMP_POST(window_imp->mCallbacks->handleDPIChanged(window_imp, new_scale, new_width, new_height));

			SetWindowPos(h_wnd,
				HWND_TOP,
				lprc_new_scale->left,
				lprc_new_scale->top,
				new_width,
				new_height,
				SWP_NOZORDER | SWP_NOACTIVATE);

			return 0;
		}

		case WM_DISPLAYCHANGE:
		{
			WINDOW_IMP_POST(window_imp->mCallbacks->handleDisplayChanged());
			break;
		}

		case WM_SETFOCUS:
		{
			WINDOW_IMP_POST(window_imp->mCallbacks->handleFocus(window_imp));
			return 0;
		}

		case WM_KILLFOCUS:
		{
			// S24: same-process guard, mirroring WM_ACTIVATEAPP's own
			// is_thread_from_current_process() check just above - resolved
			// synchronously here for the same reason that comment gives
			// (a handle/id can be reused later). w_param is the HWND
			// gaining keyboard focus (NULL if focus isn't going to any
			// window at all, e.g. a real Alt-Tab away). Without this
			// guard, ANY same-process window taking OS focus - e.g.
			// LLFloaterPopoutManager's popped-out floater host window
			// (newview/llfloaterpopout.cpp) - fires this on the main
			// window, and LLViewerWindow::handleFocusLost() unconditionally
			// calls gFocusMgr.setMouseCapture(NULL): that wipes out a
			// popped-out widget's OWN mouse capture (e.g. mid text drag-
			// select) through that same single global, even though focus
			// never actually left this process. Confirmed live as text
			// selection never being able to extend/highlight while popped
			// out.
			DWORD other_window_process_id = 0;
			const bool losing_focus_to_own_process = w_param &&
				GetWindowThreadProcessId((HWND)w_param, &other_window_process_id) &&
				other_window_process_id == GetCurrentProcessId();
			if (!losing_focus_to_own_process)
			{
				WINDOW_IMP_POST(window_imp->mCallbacks->handleFocusLost(window_imp));
			}
			return 0;
		}

		case WM_COPYDATA:
		{
			{
				// received a URL
				PCOPYDATASTRUCT myCDS = (PCOPYDATASTRUCT)l_param;
				void* data = new U8[myCDS->cbData];
				memcpy(data, myCDS->lpData, myCDS->cbData);
				auto myType = myCDS->dwData;

				window_imp->post([=]()
					{
						window_imp->mCallbacks->handleDataCopy(window_imp, (S32)myType, data);
						delete[] data;
					});
			};
			return 0;
		}
		case WM_SETTINGCHANGE:
		{
			if (w_param == SPI_SETMOUSEVANISH)
			{
				if (!SystemParametersInfo(SPI_GETMOUSEVANISH, 0, &window_imp->mMouseVanish, 0))
				{
					WINDOW_IMP_POST(window_imp->mMouseVanish = true);
				}
			}
            // Check if theme-related settings changed
            else if (l_param && (wcscmp((LPCWSTR)l_param, L"ImmersiveColorSet") == 0))
            {
                WINDOW_IMP_POST(window_imp->updateWindowTheme());
            }
        }
        break;

        case WM_DWMCOLORIZATIONCOLORCHANGED:
        {
            WINDOW_IMP_POST(window_imp->updateWindowTheme());
		}
		break;

		case WM_INPUT:
		{

			UINT dwSize = 0;
			GetRawInputData((HRAWINPUT)l_param, RID_INPUT, NULL, &dwSize, sizeof(RAWINPUTHEADER));
			llassert(dwSize < 1024);

			U8 lpb[1024];

			if (GetRawInputData((HRAWINPUT)l_param, RID_INPUT, (void*)lpb, &dwSize, sizeof(RAWINPUTHEADER)) == dwSize)
			{
				RAWINPUT* raw = (RAWINPUT*)lpb;

				if (raw->header.dwType == RIM_TYPEMOUSE)
				{
					LLMutexLock lock(&window_imp->mRawMouseMutex);

					bool absolute_coordinates = (raw->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE);

					if (absolute_coordinates)
					{
						static S32 prev_absolute_x = 0;
						static S32 prev_absolute_y = 0;
						S32 absolute_x;
						S32 absolute_y;

						if ((raw->data.mouse.usFlags & 0x10) == 0x10) // touch screen? touch? Not defined in header
						{
							// touch screen spams (0,0) coordinates in a number of situations
							// (0,0) might need to be filtered
							absolute_x = raw->data.mouse.lLastX;
							absolute_y = raw->data.mouse.lLastY;
						}
						else
						{
							bool v_desktop = (raw->data.mouse.usFlags & MOUSE_VIRTUAL_DESKTOP) == MOUSE_VIRTUAL_DESKTOP;

							S32 width = GetSystemMetrics(v_desktop ? SM_CXVIRTUALSCREEN : SM_CXSCREEN);
							S32 height = GetSystemMetrics(v_desktop ? SM_CYVIRTUALSCREEN : SM_CYSCREEN);

							absolute_x = (S32)((raw->data.mouse.lLastX / 65535.0f) * width);
							absolute_y = (S32)((raw->data.mouse.lLastY / 65535.0f) * height);
						}

						window_imp->mRawMouseDelta.mX += absolute_x - prev_absolute_x;
						window_imp->mRawMouseDelta.mY -= absolute_y - prev_absolute_y;

						prev_absolute_x = absolute_x;
						prev_absolute_y = absolute_y;
                        window_imp->mAbsoluteCursorPosition = true;
					}
					else
					{
						S32 speed;
						const S32 DEFAULT_SPEED(10);
						SystemParametersInfo(SPI_GETMOUSESPEED, 0, &speed, 0);
						if (speed == DEFAULT_SPEED)
						{
							window_imp->mRawMouseDelta.mX += raw->data.mouse.lLastX;
							window_imp->mRawMouseDelta.mY -= raw->data.mouse.lLastY;
						}
						else
						{
							window_imp->mRawMouseDelta.mX += (S32)round((F32)raw->data.mouse.lLastX * (F32)speed / DEFAULT_SPEED);
							window_imp->mRawMouseDelta.mY -= (S32)round((F32)raw->data.mouse.lLastY * (F32)speed / DEFAULT_SPEED);
						}
                        window_imp->mAbsoluteCursorPosition = false;
					}
				}
			}
		}
		break;

		//list of messages we get often that we don't care to log about
		case WM_NCHITTEST:
		case WM_NCMOUSEMOVE:
		case WM_NCMOUSELEAVE:
		case WM_MOVING:
		case WM_WINDOWPOSCHANGING:
		case WM_WINDOWPOSCHANGED:
			break;

		default:
		{
			LL_DEBUGS("Window") << "Unhandled windows message code: 0x" << std::hex << U32(u_msg) << LL_ENDL;
		}
		break;
		}
	}
	else
	{
		LL_DEBUGS("Window") << "No window implementation to handle message with, message code: " << U32(u_msg) << LL_ENDL;
        if (u_msg == WM_DESTROY)
        {
            PostQuitMessage(0);  // Posts WM_QUIT with an exit code of 0
            return 0;
	}
    }

	// pass unhandled messages down to Windows
	LRESULT ret;
	{
		ret = DefWindowProc(h_wnd, u_msg, w_param, l_param);
	}
	return ret;
}

bool LLWindowWin32::convertCoords(LLCoordYUp from, LLCoordWindow* to)
{
	S32     client_height;
	RECT    client_rect;
	LLCoordWindow window_position;

	if (!mWindowHandle ||
		!GetClientRect(mWindowHandle, &client_rect) ||
		NULL == to)
	{
		return false;
	}

	to->mX = from.mX;
	client_height = client_rect.bottom - client_rect.top;
	to->mY = client_height - from.mY - 1;

	return true;
}

bool LLWindowWin32::convertCoords(LLCoordWindow from, LLCoordYUp* to)
{
	S32     client_height;
	RECT    client_rect;

	if (!mWindowHandle ||
		!GetClientRect(mWindowHandle, &client_rect) ||
		NULL == to)
	{
		return false;
	}

	to->mX = from.mX;
	client_height = client_rect.bottom - client_rect.top;
	to->mY = client_height - from.mY - 1;

	return true;
}

bool LLWindowWin32::convertCoords(LLCoordScreen from, LLCoordWindow* to)
{
	POINT mouse_point;

	mouse_point.x = from.mX;
	mouse_point.y = from.mY;
	bool result = ScreenToClient(mWindowHandle, &mouse_point);

	if (result)
	{
		to->mX = mouse_point.x;
		to->mY = mouse_point.y;
	}

	return result;
}

bool LLWindowWin32::convertCoords(LLCoordWindow from, LLCoordScreen* to)
{
	POINT mouse_point;

	mouse_point.x = from.mX;
	mouse_point.y = from.mY;
	bool result = ClientToScreen(mWindowHandle, &mouse_point);

	if (result)
	{
		to->mX = mouse_point.x;
		to->mY = mouse_point.y;
	}

	return result;
}

bool LLWindowWin32::convertCoords(LLCoordScreen from, LLCoordYUp* to)
{
	LLCoordWindow window_coord;

	if (!mWindowHandle || (NULL == to))
	{
		return false;
	}

	convertCoords(from, &window_coord);
	convertCoords(window_coord, to);
	return true;
}

bool LLWindowWin32::convertCoords(LLCoordYUp from, LLCoordScreen* to)
{
	LLCoordWindow window_coord;

	if (!mWindowHandle || (NULL == to))
	{
		return false;
	}

	convertCoords(from, &window_coord);
	convertCoords(window_coord, to);
	return true;
}

bool LLWindowWin32::isClipboardTextAvailable()
{
	return IsClipboardFormatAvailable(CF_UNICODETEXT);
}

bool LLWindowWin32::pasteTextFromClipboard(LLWString& dst)
{
	bool success = false;

	if (IsClipboardFormatAvailable(CF_UNICODETEXT))
	{
		if (OpenClipboard(mWindowHandle))
		{
			HGLOBAL h_data = GetClipboardData(CF_UNICODETEXT);
			if (h_data)
			{
				WCHAR* utf16str = (WCHAR*)GlobalLock(h_data);
				if (utf16str)
				{
                    // [S24] another process owns the data: don't read past the allocation for a NUL
                    dst = ll_convert<LLWString>(std::wstring(utf16str, wcsnlen(utf16str, GlobalSize(h_data) / sizeof(WCHAR))));
					LLWStringUtil::removeWindowsCR(dst);
					GlobalUnlock(h_data);
					success = true;
				}
			}
			CloseClipboard();
		}
	}

	return success;
}


bool LLWindowWin32::copyTextToClipboard(const LLWString& wstr)
{
	bool success = false;

	if (OpenClipboard(mWindowHandle))
	{
		EmptyClipboard();

		// Provide a copy of the data in Unicode format.
		LLWString sanitized_string(wstr);
		LLWStringUtil::addCRLF(sanitized_string);
        std::wstring out_utf16 = ll_convert<std::wstring>(sanitized_string);
        const size_t size_utf16 = (out_utf16.length() + 1) * sizeof(wchar_t);

		// Memory is allocated and then ownership of it is transfered to the system.
		HGLOBAL hglobal_copy_utf16 = GlobalAlloc(GMEM_MOVEABLE, size_utf16);
		if (hglobal_copy_utf16)
		{
			WCHAR* copy_utf16 = (WCHAR*)GlobalLock(hglobal_copy_utf16);
			if (copy_utf16)
			{
				memcpy(copy_utf16, out_utf16.c_str(), size_utf16);  /* Flawfinder: ignore */
				GlobalUnlock(hglobal_copy_utf16);

				if (SetClipboardData(CF_UNICODETEXT, hglobal_copy_utf16))
				{
					success = true;
				}
			}
		}

		CloseClipboard();
	}

	return success;
}

// Constrains the mouse to the window.
void LLWindowWin32::setMouseClipping(bool b)
{
	ASSERT_MAIN_THREAD();
	if (b != mIsMouseClipping)
	{
		bool success = false;

		if (b)
		{
			GetClipCursor(&mOldMouseClip);

			RECT client_rect_in_screen_space;
			if (getClientRectInScreenSpace(&client_rect_in_screen_space))
			{
				success = ClipCursor(&client_rect_in_screen_space);
			}
		}
		else
		{
			// Must restore the old mouse clip, which may be set by another window.
			success = ClipCursor(&mOldMouseClip);
			SetRect(&mOldMouseClip, 0, 0, 0, 0);
		}

		if (success)
		{
			mIsMouseClipping = b;
		}
	}
}

bool LLWindowWin32::getClientRectInScreenSpace(RECT* rectp)
{
	bool success = false;

	RECT client_rect;
	if (mWindowHandle && GetClientRect(mWindowHandle, &client_rect))
	{
		POINT top_left;
		top_left.x = client_rect.left;
		top_left.y = client_rect.top;
		ClientToScreen(mWindowHandle, &top_left);

		POINT bottom_right;
		bottom_right.x = client_rect.right;
		bottom_right.y = client_rect.bottom;
		ClientToScreen(mWindowHandle, &bottom_right);

		SetRect(rectp,
			top_left.x,
			top_left.y,
			bottom_right.x,
			bottom_right.y);

		success = true;
	}

	return success;
}

void LLWindowWin32::flashIcon(F32 seconds)
{
	mWindowThread->post([=]()
		{
			FLASHWINFO flash_info;

			flash_info.cbSize = sizeof(FLASHWINFO);
			flash_info.hwnd = mWindowHandle;
			flash_info.dwFlags = FLASHW_TRAY;
			flash_info.uCount = UINT(seconds / ICON_FLASH_TIME);
			flash_info.dwTimeout = DWORD(1000.f * ICON_FLASH_TIME); // milliseconds
			FlashWindowEx(&flash_info);
		});
}

F32 LLWindowWin32::getGamma()
{
	return mCurrentGamma;
}

bool LLWindowWin32::restoreGamma()
{
	ASSERT_MAIN_THREAD();
	if (mCustomGammaSet)
	{
		LL_DEBUGS("Window") << "Restoring gamma" << LL_ENDL;
		mCustomGammaSet = false;
		return SetDeviceGammaRamp(mhDC, mPrevGammaRamp);
	}
	return true;
}

bool LLWindowWin32::setGamma(const F32 gamma)
{
	ASSERT_MAIN_THREAD();
	mCurrentGamma = gamma;

	//Get the previous gamma ramp to restore later.
	if (!mCustomGammaSet)
	{
		if (!gDXDeviceInfo.mIsIntel) // skip for Intel GPUs (see SL-11341)
		{
			LL_DEBUGS("Window") << "Getting the previous gamma ramp to restore later" << LL_ENDL;
			if (!GetDeviceGammaRamp(mhDC, mPrevGammaRamp))
			{
				LL_WARNS("Window") << "Failed to get the previous gamma ramp" << LL_ENDL;
				return false;
			}
		}
		mCustomGammaSet = true;
	}

	LL_DEBUGS("Window") << "Setting gamma to " << gamma << LL_ENDL;

	for (int i = 0; i < 256; ++i)
	{
		int mult = 256 - (int)((gamma - 1.0f) * 128.0f);

		int value = mult * i;

		if (value > 0xffff)
			value = 0xffff;

		mCurrentGammaRamp[0][i] =
			mCurrentGammaRamp[1][i] =
			mCurrentGammaRamp[2][i] = (WORD)value;
	};

	return SetDeviceGammaRamp(mhDC, mCurrentGammaRamp);
}

void LLWindowWin32::setFSAASamples(const U32 fsaa_samples)
{
	ASSERT_MAIN_THREAD();
	mFSAASamples = fsaa_samples;
}

U32 LLWindowWin32::getFSAASamples()
{
	return mFSAASamples;
}

LLWindow::LLWindowResolution* LLWindowWin32::getSupportedResolutions(S32& num_resolutions)
{
	ASSERT_MAIN_THREAD();
	if (!mSupportedResolutions)
	{
		mSupportedResolutions = new LLWindowResolution[MAX_NUM_RESOLUTIONS];
		DEVMODE dev_mode;
		::ZeroMemory(&dev_mode, sizeof(DEVMODE));
		dev_mode.dmSize = sizeof(DEVMODE);

		mNumSupportedResolutions = 0;
		for (S32 mode_num = 0; mNumSupportedResolutions < MAX_NUM_RESOLUTIONS; mode_num++)
		{
			if (!EnumDisplaySettings(NULL, mode_num, &dev_mode))
			{
				break;
			}

			if (dev_mode.dmBitsPerPel == BITS_PER_PIXEL &&
				dev_mode.dmPelsWidth >= 800 &&
				dev_mode.dmPelsHeight >= 600)
			{
				bool resolution_exists = false;
				for (S32 i = 0; i < mNumSupportedResolutions; i++)
				{
					if (mSupportedResolutions[i].mWidth == dev_mode.dmPelsWidth &&
						mSupportedResolutions[i].mHeight == dev_mode.dmPelsHeight)
					{
						resolution_exists = true;
					}
				}
				if (!resolution_exists)
				{
					mSupportedResolutions[mNumSupportedResolutions].mWidth = dev_mode.dmPelsWidth;
					mSupportedResolutions[mNumSupportedResolutions].mHeight = dev_mode.dmPelsHeight;
					mNumSupportedResolutions++;
				}
			}
		}
	}

	num_resolutions = mNumSupportedResolutions;
	return mSupportedResolutions;
}

F32 LLWindowWin32::getNativeAspectRatio()
{
	if (mOverrideAspectRatio > 0.f)
	{
		return mOverrideAspectRatio;
	}
	else if (mNativeAspectRatio > 0.f)
	{
		// we grabbed this value at startup, based on the user's desktop settings
		return mNativeAspectRatio;
	}
	// RN: this hack presumes that the largest supported resolution is monitor-limited
	// and that pixels in that mode are square, therefore defining the native aspect ratio
	// of the monitor...this seems to work to a close approximation for most CRTs/LCDs
	S32 num_resolutions;
	LLWindowResolution* resolutions = getSupportedResolutions(num_resolutions);

	return ((F32)resolutions[num_resolutions - 1].mWidth / (F32)resolutions[num_resolutions - 1].mHeight);
}

F32 LLWindowWin32::getPixelAspectRatio()
{
	F32 pixel_aspect = 1.f;
	if (getFullscreen())
	{
		LLCoordScreen screen_size;
		getSize(&screen_size);
		pixel_aspect = getNativeAspectRatio() * (F32)screen_size.mY / (F32)screen_size.mX;
	}

	return pixel_aspect;
}

// Change display resolution.  Returns true if successful.
// protected
bool LLWindowWin32::setDisplayResolution(S32 width, S32 height, S32 refresh)
{
	DEVMODE dev_mode;
	::ZeroMemory(&dev_mode, sizeof(DEVMODE));
	dev_mode.dmSize = sizeof(DEVMODE);
	bool success = false;

	// Don't change anything if we don't have to
	if (EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &dev_mode))
	{
		if (dev_mode.dmPelsWidth == width &&
			dev_mode.dmPelsHeight == height &&
			dev_mode.dmDisplayFrequency == refresh)
		{
			// ...display mode identical, do nothing
			return true;
		}
	}

	memset(&dev_mode, 0, sizeof(dev_mode));
	dev_mode.dmSize = sizeof(dev_mode);
	dev_mode.dmPelsWidth = width;
	dev_mode.dmPelsHeight = height;
	dev_mode.dmDisplayFrequency = refresh;
	dev_mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;

	// CDS_FULLSCREEN indicates that this is a temporary change to the device mode.
	LONG cds_result = ChangeDisplaySettings(&dev_mode, CDS_FULLSCREEN);

	success = (DISP_CHANGE_SUCCESSFUL == cds_result);

	if (!success)
	{
		LL_WARNS("Window") << "setDisplayResolution failed, "
			<< width << "x" << height << " @ " << refresh << LL_ENDL;
	}

	return success;
}

// protected
bool LLWindowWin32::setFullscreenResolution()
{
	if (mFullscreen)
	{
		return setDisplayResolution(mFullscreenWidth, mFullscreenHeight, mFullscreenRefresh);
	}
	else
	{
		return false;
	}
}

// protected
bool LLWindowWin32::resetDisplayResolution()
{
	LL_DEBUGS("Window") << "resetDisplayResolution START" << LL_ENDL;

	LONG cds_result = ChangeDisplaySettings(NULL, 0);

	bool success = (DISP_CHANGE_SUCCESSFUL == cds_result);

	if (!success)
	{
		LL_WARNS("Window") << "resetDisplayResolution failed" << LL_ENDL;
	}

	LL_DEBUGS("Window") << "resetDisplayResolution END" << LL_ENDL;

	return success;
}

void LLWindowWin32::swapBuffers()
{
	{
		// S24: present() must come before beginFrame() - beginFrame() clears/rebinds
		// the back buffer for the *next* frame, so doing it first would wipe out
		// this frame's render before it's presented.
		gDXSwapChain.present();

		if (gDXSwapChain.isDeviceLost())
		{
			// S24: no recovery attempted (TDR/driver-crash/eGPU-unplug device+swapchain
			// recreation is out of scope) - every further D3D11 call would also fail, so
			// terminate immediately rather than continuing into beginFrame() (which would
			// itself fail against the dead device) and rendering garbage/nothing forever
			// with no diagnostic.
			OSMessageBox(mCallbacks->translateString("MBDeviceLost"),
				mCallbacks->translateString("MBError"), OSMB_OK);
			TerminateProcess(GetCurrentProcess(), 1);
		}

		gDXContext.beginFrame();
	}

	{
	}
}

//
// LLSplashScreenImp
//
LLSplashScreenWin32::LLSplashScreenWin32()
	: mWindow(NULL)
{
}

LLSplashScreenWin32::~LLSplashScreenWin32()
{
}

void LLSplashScreenWin32::showImpl()
{
	// S24: a plain CreateDialog() on the main thread has no message loop of its own,
	// so once LLAppViewer::init()'s long synchronous startup work begins, any input
	// to the splash window queues and never drains until startup finishes - Windows
	// then marks it "(Not Responding)" even though startup is proceeding fine. Same
	// class of bug as the main window's own mWindowThread (see maximize()'s comment
	// on gatherInput() not running during this startup block) - give the splash
	// dialog its own dedicated thread to pump its message queue independently.
	std::promise<void> ready;
	auto ready_future = ready.get_future();

	mSplashThread = std::thread([this, &ready]
		{
			HINSTANCE hinst = GetModuleHandle(NULL);

			mWindow = CreateDialog(hinst,
				TEXT("SPLASHSCREEN"),
				NULL,   // no parent
				(DLGPROC)LLSplashScreenWin32::windowProc);
			ShowWindow(mWindow, SW_SHOW);

			// Should set taskbar text without creating a header for the window (caption)
			SetWindowText(mWindow, TEXT("Kirstens Viewer"));

			// Signal the caller once the window genuinely exists, matching
			// the previous synchronous showImpl() contract that
			// updateImpl()/hideImpl() rely on (mWindow valid on return).
			ready.set_value();

			MSG msg;
			BOOL got_msg;
			while ((got_msg = GetMessage(&msg, NULL, 0, 0)) != 0)
			{
				if (got_msg == -1)
				{
					break;
				}
				TranslateMessage(&msg);
				DispatchMessage(&msg);
			}
		});

	ready_future.wait();
}


void LLSplashScreenWin32::updateImpl(const std::string& mesg)
{
	if (!mWindow) return;

	int output_str_len = MultiByteToWideChar(CP_UTF8, 0, mesg.c_str(), static_cast<int>(mesg.length()), NULL, 0);
	if (output_str_len > 1024)
		return;

	WCHAR w_mesg[1025];//big enought to keep null terminatos

	MultiByteToWideChar(CP_UTF8, 0, mesg.c_str(), static_cast<int>(mesg.length()), w_mesg, output_str_len);

	//looks like MultiByteToWideChar didn't add null terminator to converted string, see EXT-4858
	w_mesg[output_str_len] = 0;

	SendDlgItemMessage(mWindow,
		666,        // HACK: text id
		WM_SETTEXT,
		FALSE,
		(LPARAM)w_mesg);
}


void LLSplashScreenWin32::hideImpl()
{
	if (mWindow)
	{
		// S24: mWindow is owned by mSplashThread, not this thread - DestroyWindow()
		// must be called by a window's owning thread, so ask it to close itself via
		// WM_CLOSE (handled in windowProc below) instead of destroying it directly.
		// Joining afterwards keeps the "window is gone by the time this returns"
		// contract intact.
		PostMessage(mWindow, WM_CLOSE, 0, 0);

		if (mSplashThread.joinable())
		{
			mSplashThread.join();
		}

		mWindow = NULL;
	}
}


// static
LRESULT CALLBACK LLSplashScreenWin32::windowProc(HWND h_wnd, UINT u_msg,
	WPARAM w_param, LPARAM l_param)
{
	switch (u_msg)
	{
	case WM_CTLCOLORDLG:
	case WM_CTLCOLORSTATIC:
		{
			HDC hdcStatic = (HDC)w_param;
			// Dark background (#1a1a1a)
			SetBkColor(hdcStatic, RGB(26, 26, 26));
			// Light text (#e0e0e0)
			SetTextColor(hdcStatic, RGB(224, 224, 224));
			// Return dark brush for dialog background
			static HBRUSH hbrBkgnd = CreateSolidBrush(RGB(26, 26, 26));
			return (INT_PTR)hbrBkgnd;
		}
	// S24: this window runs its own dedicated message loop (see showImpl()) -
	// WM_CLOSE lets hideImpl() ask that loop to tear itself down cleanly from its
	// own thread, then exit via PostQuitMessage() so GetMessage() returns 0.
	case WM_CLOSE:
		if (!destroy_window_handler(h_wnd))
		{
			LL_WARNS("Window") << "Failed to properly close splash screen window!" << LL_ENDL;
		}
		PostQuitMessage(0);
		return 0;
	}

	// Just give it to windows
	return DefWindowProc(h_wnd, u_msg, w_param, l_param);
}

//
// Helper Funcs
//

S32 OSMessageBoxWin32(const std::string& text, const std::string& caption, U32 type)
{
	UINT uType;

	switch (type)
	{
	case OSMB_OK:
		uType = MB_OK;
		break;
	case OSMB_OKCANCEL:
		uType = MB_OKCANCEL;
		break;
	case OSMB_YESNO:
		uType = MB_YESNO;
		break;
	default:
		uType = MB_OK;
		break;
	}

	// AG: Of course, the using of the static global variable sWindowHandleForMessageBox
	// instead of using the field mWindowHandle of the class LLWindowWin32 looks strange.
	// But in fact, the function OSMessageBoxWin32() doesn't have access to gViewerWindow
	// because the former is implemented in the library llwindow which is abstract enough.
	//
	// "This is why I'm doing it this way, instead of what you would think would be more obvious..."
	// (C) Nat Goodspeed
	if (!IsWindow(sWindowHandleForMessageBox))
	{
		sWindowHandleForMessageBox = NULL;
	}
	int retval_win = MessageBoxW(sWindowHandleForMessageBox, // HWND
		ll_convert_string_to_wide(text).c_str(),
		ll_convert_string_to_wide(caption).c_str(),
		uType);
	S32 retval;

	switch (retval_win)
	{
	case IDYES:
		retval = OSBTN_YES;
		break;
	case IDNO:
		retval = OSBTN_NO;
		break;
	case IDOK:
		retval = OSBTN_OK;
		break;
	case IDCANCEL:
		retval = OSBTN_CANCEL;
		break;
	default:
		retval = OSBTN_CANCEL;
		break;
	}

	return retval;
}


void LLWindowWin32::spawnWebBrowser(const std::string& escaped_url, bool async)
{
	bool found = false;
	S32 i;
	for (i = 0; i < gURLProtocolWhitelistCount; i++)
	{
		if (escaped_url.find(gURLProtocolWhitelist[i]) == 0)
		{
			found = true;
			break;
		}
	}

	if (!found)
	{
		LL_WARNS("Window") << "spawn_web_browser() called for url with protocol not on whitelist: " << escaped_url << LL_ENDL;
		return;
	}

	LL_INFOS("Window") << "Opening URL " << escaped_url << LL_ENDL;

	// replaced ShellExecute code with ShellExecuteEx since ShellExecute doesn't work
	// reliablly on Vista.

	// this is madness.. no, this is..
    std::wstring url_utf16 = ll_convert<std::wstring>(escaped_url);

	// let the OS decide what to use to open the URL
	SHELLEXECUTEINFO sei = { sizeof(sei) };
	// NOTE: this assumes that SL will stick around long enough to complete the DDE message exchange
	// necessary for ShellExecuteEx to complete
	if (async)
	{
		sei.fMask = SEE_MASK_ASYNCOK;
	}
	sei.nShow = SW_SHOWNORMAL;
	sei.lpVerb = L"open";
	sei.lpFile = url_utf16.c_str();
	ShellExecuteEx(&sei);
}

/*
	Make the raw keyboard data available - used to poke through to LLQtWebKit so
	that Qt/Webkit has access to the virtual keycodes etc. that it needs
*/
LLSD LLWindowWin32::getNativeKeyData()
{
	LLSD result = LLSD::emptyMap();

	result["scan_code"] = (S32)mKeyScanCode;
	result["virtual_key"] = (S32)mKeyVirtualKey;
	result["msg"] = ll_sd_from_U32(mRawMsg);
	result["w_param"] = ll_sd_from_U32(mRawWParam);
	result["l_param"] = ll_sd_from_U32(mRawLParam);

	return result;
}

bool LLWindowWin32::dialogColorPicker(F32* r, F32* g, F32* b)
{
	bool retval = false;

	static CHOOSECOLOR cc;
	static COLORREF crCustColors[16];
	cc.lStructSize = sizeof(CHOOSECOLOR);
	cc.hwndOwner = mWindowHandle;
	cc.hInstance = NULL;
	cc.rgbResult = RGB((*r * 255.f), (*g * 255.f), (*b * 255.f));
	//cc.rgbResult = RGB (0x80,0x80,0x80);
	cc.lpCustColors = crCustColors;
	cc.Flags = CC_RGBINIT | CC_FULLOPEN;
	cc.lCustData = 0;
	cc.lpfnHook = NULL;
	cc.lpTemplateName = NULL;

	// This call is modal, so pause agent
	//send_agent_pause();   // this is in newview and we don't want to set up a dependency
	{
		retval = ChooseColor(&cc);
	}
	//send_agent_resume();  // this is in newview and we don't want to set up a dependency

	*b = ((F32)((cc.rgbResult >> 16) & 0xff)) / 255.f;

	*g = ((F32)((cc.rgbResult >> 8) & 0xff)) / 255.f;

	*r = ((F32)(cc.rgbResult & 0xff)) / 255.f;

	return (retval);
}

void* LLWindowWin32::getPlatformWindow()
{
	return (void*)mWindowHandle;
}

void LLWindowWin32::bringToFront()
{
	mWindowThread->post([=]()
		{
			BringWindowToTop(mWindowHandle);
		});
}

// set (OS) window focus back to the client
void LLWindowWin32::focusClient()
{
	mWindowThread->post([=]()
		{
			SetFocus(mWindowHandle);
		});
}

void LLWindowWin32::allowLanguageTextInput(LLPreeditor* preeditor, bool b)
{
	if (b == sLanguageTextInputAllowed || !LLWinImm::isAvailable())
	{
		return;
	}

	if (preeditor != mPreeditor && !b)
	{
		// This condition may occur with a call to
		// setEnabled(bool) from LLTextEditor or LLLineEditor
		// when the control is not focused.
		// We need to silently ignore the case so that
		// the language input status of the focused control
		// is not disturbed.
		return;
	}

	// Take care of old and new preeditors.
	if (preeditor != mPreeditor || !b)
	{
		if (sLanguageTextInputAllowed)
		{
			interruptLanguageTextInput();
		}
		mPreeditor = (b ? preeditor : NULL);
	}

	sLanguageTextInputAllowed = b;

	if (sLanguageTextInputAllowed)
	{
		mWindowThread->post([=]()
			{
				// Allowing: Restore the previous IME status, so that the user has a feeling that the previous
				// text input continues naturally.  Be careful, however, the IME status is meaningful only during the user keeps
				// using same Input Locale (aka Keyboard Layout).
				if (sWinIMEOpened && GetKeyboardLayout(0) == sWinInputLocale)
				{
					HIMC himc = LLWinImm::getContext(mWindowHandle);
					LLWinImm::setOpenStatus(himc, true);
					LLWinImm::setConversionStatus(himc, sWinIMEConversionMode, sWinIMESentenceMode);
					LLWinImm::releaseContext(mWindowHandle, himc);
				}
			});
	}
	else
	{
		mWindowThread->post([=]()
			{
				// Disallowing: Turn off the IME so that succeeding key events bypass IME and come to us directly.
				// However, do it after saving the current IME  status.  We need to restore the status when
				//   allowing language text input again.
				sWinInputLocale = GetKeyboardLayout(0);
				sWinIMEOpened = LLWinImm::isIME(sWinInputLocale);
				if (sWinIMEOpened)
				{
					HIMC himc = LLWinImm::getContext(mWindowHandle);
					sWinIMEOpened = LLWinImm::getOpenStatus(himc);
					if (sWinIMEOpened)
					{
						LLWinImm::getConversionStatus(himc, &sWinIMEConversionMode, &sWinIMESentenceMode);

						// We need both ImmSetConversionStatus and ImmSetOpenStatus here to surely disable IME's
						// keyboard hooking, because Some IME reacts only on the former and some other on the latter...
						LLWinImm::setConversionStatus(himc, IME_CMODE_NOCONVERSION, sWinIMESentenceMode);
						LLWinImm::setOpenStatus(himc, false);
					}
					LLWinImm::releaseContext(mWindowHandle, himc);
				}
			});
	}
}

void LLWindowWin32::fillCandidateForm(const LLCoordYUp& caret, const LLRect& bounds,
	CANDIDATEFORM* form)
{
	LLCoordWindow caret_coord, top_left, bottom_right;
	convertCoords(caret, &caret_coord);
	convertCoords(LLCoordYUp(bounds.mLeft, bounds.mTop), &top_left);
	convertCoords(LLCoordYUp(bounds.mRight, bounds.mBottom), &bottom_right);

	memset(form, 0, sizeof(CANDIDATEFORM));
	form->dwStyle = CFS_EXCLUDE;
	form->ptCurrentPos.x = caret_coord.mX;
	form->ptCurrentPos.y = caret_coord.mY;
	form->rcArea.left = top_left.mX;
	form->rcArea.top = top_left.mY;
	form->rcArea.right = bottom_right.mX;
	form->rcArea.bottom = bottom_right.mY;
}

// Put the IME window at the right place (near current text input).   Point coordinates should be the top of the current text line.
void LLWindowWin32::setLanguageTextInput(const LLCoordYUp& position)
{
	if (sLanguageTextInputAllowed && LLWinImm::isAvailable())
	{
		HIMC himc = LLWinImm::getContext(mWindowHandle);

		LLCoordWindow win_pos;
		convertCoords(position, &win_pos);

		if (win_pos.mX >= 0 && win_pos.mY >= 0 &&
			(win_pos.mX != sWinIMEWindowPosition.mX) || (win_pos.mY != sWinIMEWindowPosition.mY))
		{
			COMPOSITIONFORM ime_form;
			memset(&ime_form, 0, sizeof(ime_form));
			ime_form.dwStyle = CFS_POINT;
			ime_form.ptCurrentPos.x = win_pos.mX;
			ime_form.ptCurrentPos.y = win_pos.mY;

			LLWinImm::setCompositionWindow(himc, &ime_form);

			sWinIMEWindowPosition = win_pos;
		}

		LLWinImm::releaseContext(mWindowHandle, himc);
	}
}

void LLWindowWin32::fillCharPosition(const LLCoordYUp& caret, const LLRect& bounds, const LLRect& control,
	IMECHARPOSITION* char_position)
{
	LLCoordScreen caret_coord, top_left, bottom_right;
	convertCoords(caret, &caret_coord);
	convertCoords(LLCoordYUp(bounds.mLeft, bounds.mTop), &top_left);
	convertCoords(LLCoordYUp(bounds.mRight, bounds.mBottom), &bottom_right);

	char_position->pt.x = caret_coord.mX;
	char_position->pt.y = top_left.mY;  // Windows wants the coordinate of upper left corner of a character...
	char_position->cLineHeight = bottom_right.mY - top_left.mY;
	char_position->rcDocument.left = top_left.mX;
	char_position->rcDocument.top = top_left.mY;
	char_position->rcDocument.right = bottom_right.mX;
	char_position->rcDocument.bottom = bottom_right.mY;
}

void LLWindowWin32::fillCompositionLogfont(LOGFONT* logfont)
{
	// Our font is a list of FreeType recognized font files that may
	// not have a corresponding ones in Windows' fonts.  Hence, we
	// can't simply tell Windows which font we are using.  We will
	// notify a _standard_ font for a current input locale instead.
	// We use a hard-coded knowledge about the Windows' standard
	// configuration to do so...

	memset(logfont, 0, sizeof(LOGFONT));

	const WORD lang_id = LOWORD(GetKeyboardLayout(0));
	switch (PRIMARYLANGID(lang_id))
	{
	case LANG_CHINESE:
		// We need to identify one of two Chinese fonts.
		switch (SUBLANGID(lang_id))
		{
		case SUBLANG_CHINESE_SIMPLIFIED:
		case SUBLANG_CHINESE_SINGAPORE:
			logfont->lfCharSet = GB2312_CHARSET;
			lstrcpy(logfont->lfFaceName, TEXT("SimHei"));
			break;
		case SUBLANG_CHINESE_TRADITIONAL:
		case SUBLANG_CHINESE_HONGKONG:
		case SUBLANG_CHINESE_MACAU:
		default:
			logfont->lfCharSet = CHINESEBIG5_CHARSET;
			lstrcpy(logfont->lfFaceName, TEXT("MingLiU"));
			break;
		}
		break;
	case LANG_JAPANESE:
		logfont->lfCharSet = SHIFTJIS_CHARSET;
		lstrcpy(logfont->lfFaceName, TEXT("MS Gothic"));
		break;
	case LANG_KOREAN:
		logfont->lfCharSet = HANGUL_CHARSET;
		lstrcpy(logfont->lfFaceName, TEXT("Gulim"));
		break;
	default:
		logfont->lfCharSet = ANSI_CHARSET;
		lstrcpy(logfont->lfFaceName, TEXT("Tahoma"));
		break;
	}

	if (mPreeditor)
	{
		logfont->lfHeight = mPreeditor->getPreeditFontSize();
	}
	else
	{
		// todo: extract from some font * LLUI::getScaleFactor() intead
		logfont->lfHeight = 10;
	}
	logfont->lfWeight = FW_NORMAL;
}

U32 LLWindowWin32::fillReconvertString(const LLWString& text,
	S32 focus, S32 focus_length, RECONVERTSTRING* reconvert_string)
{
    const std::wstring text_utf16 = ll_convert<std::wstring>(text);
	const DWORD required_size = sizeof(RECONVERTSTRING) + (static_cast<DWORD>(text_utf16.length()) + 1) * sizeof(WCHAR);
	if (reconvert_string && reconvert_string->dwSize >= required_size)
	{
		const DWORD focus_utf16_at = wstring_utf16_length(text, 0, focus);
		const DWORD focus_utf16_length = wstring_utf16_length(text, focus, focus_length);

		reconvert_string->dwVersion = 0;
		reconvert_string->dwStrLen = static_cast<DWORD>(text_utf16.length());
		reconvert_string->dwStrOffset = sizeof(RECONVERTSTRING);
		reconvert_string->dwCompStrLen = focus_utf16_length;
		reconvert_string->dwCompStrOffset = focus_utf16_at * sizeof(WCHAR);
		reconvert_string->dwTargetStrLen = 0;
		reconvert_string->dwTargetStrOffset = focus_utf16_at * sizeof(WCHAR);

		const LPWSTR text = (LPWSTR)((BYTE*)reconvert_string + sizeof(RECONVERTSTRING));
		memcpy(text, text_utf16.c_str(), (text_utf16.length() + 1) * sizeof(WCHAR));
	}
	return required_size;
}

void LLWindowWin32::updateLanguageTextInputArea()
{
	if (!mPreeditor || !LLWinImm::isAvailable())
	{
		return;
	}

	LLCoordYUp caret_coord;
	LLRect preedit_bounds;
	if (mPreeditor->getPreeditLocation(-1, &caret_coord, &preedit_bounds, NULL))
	{
		mLanguageTextInputPoint = caret_coord;
		mLanguageTextInputArea = preedit_bounds;

		CANDIDATEFORM candidate_form;
		fillCandidateForm(caret_coord, preedit_bounds, &candidate_form);

		HIMC himc = LLWinImm::getContext(mWindowHandle);
		// Win32 document says there may be up to 4 candidate windows.
		// This magic number 4 appears only in the document, and
		// there are no constant/macro for the value...
		for (int i = 3; i >= 0; --i)
		{
			candidate_form.dwIndex = i;
			LLWinImm::setCandidateWindow(himc, &candidate_form);
		}
		LLWinImm::releaseContext(mWindowHandle, himc);
	}
}

void LLWindowWin32::interruptLanguageTextInput()
{
	ASSERT_MAIN_THREAD();
	if (mPreeditor && LLWinImm::isAvailable())
	{
		HIMC himc = LLWinImm::getContext(mWindowHandle);
		LLWinImm::notifyIME(himc, NI_COMPOSITIONSTR, CPS_COMPLETE, 0);
		LLWinImm::releaseContext(mWindowHandle, himc);
	}
}

void LLWindowWin32::handleStartCompositionMessage()
{
	// Let IME know the font to use in feedback UI.
	LOGFONT logfont;
	fillCompositionLogfont(&logfont);
	HIMC himc = LLWinImm::getContext(mWindowHandle);
	LLWinImm::setCompositionFont(himc, &logfont);
	LLWinImm::releaseContext(mWindowHandle, himc);
}

// Handle WM_IME_COMPOSITION message.

void LLWindowWin32::handleCompositionMessage(const LLImeCompositionSnapshot& snapshot)
{
	if (!mPreeditor)
	{
		return;
	}

	const U32 indexes = snapshot.indexes;
	bool needs_update = false;
	LLWString result_string;
	LLWString preedit_string;
	S32 preedit_string_utf16_length = 0;
	LLPreeditor::segment_lengths_t preedit_segment_lengths;
	LLPreeditor::standouts_t preedit_standouts;

	// Step I: Use the immutable IME state captured synchronously when
	// WM_IME_COMPOSITION was delivered on the window thread (S24 BACKPORT #6406).

	if ((indexes & GCS_RESULTSTR) && imeFieldCaptureSucceeded(snapshot.result))
	{
		if (snapshot.result.status == LLImeFieldStatus::Value)
		{
			result_string = ll_convert_wide_to_wstring(imeFieldAsWideString(snapshot.result));
		}
		needs_update = true;
	}

	if ((indexes & GCS_COMPSTR) && imeFieldCaptureSucceeded(snapshot.composition))
	{
		if (snapshot.composition.status == LLImeFieldStatus::Value)
		{
			const std::wstring preedit_utf16 = imeFieldAsWideString(snapshot.composition);
			preedit_string_utf16_length = static_cast<S32>(preedit_utf16.length());
			preedit_string = ll_convert_wide_to_wstring(preedit_utf16);
		}
		needs_update = true;
	}

	if ((indexes & GCS_COMPCLAUSE) && preedit_string.length() > 0 &&
		snapshot.clauses.status == LLImeFieldStatus::Value)
	{
		const std::vector<DWORD> data = imeFieldAsDwords(snapshot.clauses);
		if (data.size() >= 2 &&
			data.front() == 0 &&
			data.back() == static_cast<DWORD>(preedit_string_utf16_length))
		{
			preedit_segment_lengths.resize(data.size() - 1);
			S32 offset = 0;
			for (size_t i = 0; i < preedit_segment_lengths.size(); i++)
			{
				const S32 length = wstring_wstring_length_from_utf16_length(
					preedit_string, offset, data[i + 1] - data[i]);
				preedit_segment_lengths[i] = length;
				offset += length;
			}
		}
	}

	if ((indexes & GCS_COMPATTR) && preedit_segment_lengths.size() > 1 &&
		snapshot.attributes.status == LLImeFieldStatus::Value)
	{
		const std::vector<U8>& data = snapshot.attributes.bytes;
		if (data.size() == static_cast<size_t>(preedit_string_utf16_length))
		{
			preedit_standouts.assign(preedit_segment_lengths.size(), false);
			S32 offset = 0;
			for (size_t i = 0; i < preedit_segment_lengths.size(); i++)
			{
				if (ATTR_TARGET_CONVERTED == data[offset] ||
					ATTR_TARGET_NOTCONVERTED == data[offset])
				{
					preedit_standouts[i] = true;
				}
				offset += wstring_utf16_length(
					preedit_string, offset, preedit_segment_lengths[i]);
			}
		}
	}

	S32 caret_position = static_cast<S32>(preedit_string.length());
	if ((indexes & GCS_CURSORPOS) && snapshot.cursor.status == LLImeFieldStatus::Value)
	{
		const S32 caret_position_utf16 = static_cast<S32>(snapshot.cursor.value);
		if (caret_position_utf16 >= 0 && caret_position <= preedit_string_utf16_length)
		{
			caret_position = wstring_wstring_length_from_utf16_length(
				preedit_string, 0, caret_position_utf16);
		}
	}

	if (indexes == 0)
	{
		// I'm not sure this condition really happens, but
		// Windows SDK document says it is an indication
		// of "reset everything."
		needs_update = true;
	}

	// Step II: Update the active preeditor.

	if (needs_update)
	{
		if (preedit_string.length() != 0 || result_string.length() != 0)
		{
			mPreeditor->resetPreedit();
		}

		if (result_string.length() > 0)
		{
			for (LLWString::const_iterator i = result_string.begin(); i != result_string.end(); i++)
			{
				mPreeditor->handleUnicodeCharHere(*i);
			}
		}

		if (preedit_string.length() == 0)
		{
			preedit_segment_lengths.clear();
			preedit_standouts.clear();
		}
		else
		{
			if (preedit_segment_lengths.size() == 0)
			{
				preedit_segment_lengths.assign(1, static_cast<S32>(preedit_string.length()));
			}
			if (preedit_standouts.size() == 0)
			{
				preedit_standouts.assign(preedit_segment_lengths.size(), false);
			}
		}
		mPreeditor->updatePreedit(preedit_string, preedit_segment_lengths, preedit_standouts, caret_position);

		// Some IME doesn't query char position after WM_IME_COMPOSITION,
		// so we need to update them actively.
		updateLanguageTextInputArea();
	}
}

// Given a text and a focus range, find_context finds and returns a
// surrounding context of the focused subtext.  A variable pointed
// to by offset receives the offset in llwchars of the beginning of
// the returned context string in the given wtext.

static LLWString find_context(const LLWString& wtext, S32 focus, S32 focus_length, S32* offset)
{
	static const S32 CONTEXT_EXCESS = 30;   // This value is by experiences.

	const S32 e = llmin((S32)wtext.length(), focus + focus_length + CONTEXT_EXCESS);
	S32 end = focus + focus_length;
	while (end < e && '\n' != wtext[end])
	{
		end++;
	}

	const S32 s = llmax(0, focus - CONTEXT_EXCESS);
	S32 start = focus;
	while (start > s && '\n' != wtext[start - 1])
	{
		--start;
	}

	*offset = start;
	return wtext.substr(start, end > start ? static_cast<size_t>(end - start) : 0);
}

// final stage of handling drop requests - both from WM_DROPFILES message
// for files and via IDropTarget interface requests.
LLWindowCallbacks::DragNDropResult LLWindowWin32::completeDragNDropRequest(const LLCoordYUp gl_coord, const MASK mask, LLWindowCallbacks::DragNDropAction action, const std::string url)
{
	ASSERT_MAIN_THREAD();
	return mCallbacks->handleDragNDrop(this, gl_coord, mask, action, url);
}

// Handle WM_IME_REQUEST message.
// If it handled the message, returns true.  Otherwise, false.
// When it handled the message, the value to be returned from
// the Window Procedure is set to *result.

bool LLWindowWin32::handleImeRequests(WPARAM request, LPARAM param, LRESULT* result)
{
	if (mPreeditor)
	{
		switch (request)
		{
		case IMR_CANDIDATEWINDOW:       // http://msdn2.microsoft.com/en-us/library/ms776080.aspx
		{
			LLCoordYUp caret_coord;
			LLRect preedit_bounds;
			mPreeditor->getPreeditLocation(-1, &caret_coord, &preedit_bounds, NULL);

			CANDIDATEFORM* const form = (CANDIDATEFORM*)param;
			DWORD const dwIndex = form->dwIndex;
			fillCandidateForm(caret_coord, preedit_bounds, form);
			form->dwIndex = dwIndex;

			*result = 1;
			return true;
		}
		case IMR_QUERYCHARPOSITION:
		{
			IMECHARPOSITION* const char_position = (IMECHARPOSITION*)param;

			// char_position->dwCharPos counts in number of
			// WCHARs, i.e., UTF-16 encoding units, so we can't simply pass the
			// number to getPreeditLocation.

			const LLWString& wtext = mPreeditor->getPreeditString();
			S32 preedit, preedit_length;
			mPreeditor->getPreeditRange(&preedit, &preedit_length);
			LLCoordYUp caret_coord;
			LLRect preedit_bounds, text_control;
			const S32 position = wstring_wstring_length_from_utf16_length(wtext, preedit, char_position->dwCharPos);

			if (!mPreeditor->getPreeditLocation(position, &caret_coord, &preedit_bounds, &text_control))
			{
				LL_WARNS("Window") << "*** IMR_QUERYCHARPOSITON called but getPreeditLocation failed." << LL_ENDL;
				return false;
			}

			fillCharPosition(caret_coord, preedit_bounds, text_control, char_position);

			*result = 1;
			return true;
		}
		case IMR_COMPOSITIONFONT:
		{
			fillCompositionLogfont((LOGFONT*)param);

			*result = 1;
			return true;
		}
		case IMR_RECONVERTSTRING:
		{
			mPreeditor->resetPreedit();
			const LLWString& wtext = mPreeditor->getPreeditString();
			S32 select, select_length;
			mPreeditor->getSelectionRange(&select, &select_length);

			S32 context_offset;
			const LLWString context = find_context(wtext, select, select_length, &context_offset);

			RECONVERTSTRING* const reconvert_string = (RECONVERTSTRING*)param;
			const U32 size = fillReconvertString(context, select - context_offset, select_length, reconvert_string);
			if (reconvert_string)
			{
				if (select_length == 0)
				{
					// Let the IME to decide the reconversion range, and
					// adjust the reconvert_string structure accordingly.
					HIMC himc = LLWinImm::getContext(mWindowHandle);
					const bool adjusted = LLWinImm::setCompositionString(himc,
						SCS_QUERYRECONVERTSTRING, reconvert_string, size, NULL, 0);
					LLWinImm::releaseContext(mWindowHandle, himc);
					if (adjusted)
					{
						const llutf16string& text_utf16 = wstring_to_utf16str(context);
						const S32 new_preedit_start = reconvert_string->dwCompStrOffset / sizeof(WCHAR);
						const S32 new_preedit_end = new_preedit_start + reconvert_string->dwCompStrLen;
						select = utf16str_wstring_length(text_utf16, new_preedit_start);
						select_length = utf16str_wstring_length(text_utf16, new_preedit_end) - select;
						select += context_offset;
					}
				}
				mPreeditor->markAsPreedit(select, select_length);
			}

			*result = size;
			return true;
		}
		case IMR_CONFIRMRECONVERTSTRING:
		{
			*result = 0;
			return true;
		}
		case IMR_DOCUMENTFEED:
		{
			const LLWString& wtext = mPreeditor->getPreeditString();
			S32 preedit, preedit_length;
			mPreeditor->getPreeditRange(&preedit, &preedit_length);

			S32 context_offset;
			LLWString context = find_context(wtext, preedit, preedit_length, &context_offset);
			preedit -= context_offset;
			preedit_length = llmin(preedit_length, (S32)context.length() - preedit);
			if (preedit_length > 0 && preedit >= 0)
			{
				// IMR_DOCUMENTFEED may be called when we have an active preedit.
				// We should pass the context string *excluding* the preedit string.
				// Otherwise, some IME are confused.
				context.erase(preedit, preedit_length);
			}

			RECONVERTSTRING* reconvert_string = (RECONVERTSTRING*)param;
			*result = fillReconvertString(context, preedit, 0, reconvert_string);
			return true;
		}
		default:
			return false;
		}
	}

	return false;
}

//static
void LLWindowWin32::setDPIAwareness()
{
	HMODULE hShcore = LoadLibrary(L"shcore.dll");
	if (hShcore != NULL)
	{
		SetProcessDpiAwarenessType pSPDA;
		pSPDA = (SetProcessDpiAwarenessType)GetProcAddress(hShcore, "SetProcessDpiAwareness");
		if (pSPDA)
		{
			HRESULT hr = pSPDA(PROCESS_PER_MONITOR_DPI_AWARE);
			if (hr != S_OK)
			{
				LL_WARNS() << "SetProcessDpiAwareness() function returned an error. Will use legacy DPI awareness API of Win XP/7" << LL_ENDL;
			}
		}
		FreeLibrary(hShcore);
	}
	else
	{
		LL_WARNS() << "Could not load shcore.dll library (included by <ShellScalingAPI.h> from Win 8.1 SDK. Will use legacy DPI awareness API of Win XP/7" << LL_ENDL;
	}
}

void* LLWindowWin32::getDirectInput8()
{
	return &gDirectInput8;
}

bool LLWindowWin32::getInputDevices(U32 device_type_filter,
	std::function<bool(std::string&, LLSD&, void*)> osx_callback,
	void* di8_devices_callback,
	void* userdata)
{
	if (gDirectInput8 != NULL)
	{
		// Enumerate devices
		HRESULT status = gDirectInput8->EnumDevices(
			(DWORD)device_type_filter,        // DWORD dwDevType,
			(LPDIENUMDEVICESCALLBACK)di8_devices_callback,  // LPDIENUMDEVICESCALLBACK lpCallback, // BOOL DIEnumDevicesCallback( LPCDIDEVICEINSTANCE lpddi, LPVOID pvRef ) // BOOL CALLBACK DinputDevice::DevicesCallback
			(LPVOID*)userdata, // LPVOID pvRef
			DIEDFL_ATTACHEDONLY       // DWORD dwFlags
		);

		return status == DI_OK;
	}
	return false;
}


F32 LLWindowWin32::getSystemUISize()
{
	F32 scale_value = 1.f;
	HWND hWnd = (HWND)getPlatformWindow();
	HDC hdc = GetDC(hWnd);
	HMONITOR hMonitor;
	HANDLE hProcess = GetCurrentProcess();
	PROCESS_DPI_AWARENESS dpi_awareness;

	HMODULE hShcore = LoadLibrary(L"shcore.dll");

	if (hShcore != NULL)
	{
		GetProcessDpiAwarenessType pGPDA;
		pGPDA = (GetProcessDpiAwarenessType)GetProcAddress(hShcore, "GetProcessDpiAwareness");
		GetDpiForMonitorType pGDFM;
		pGDFM = (GetDpiForMonitorType)GetProcAddress(hShcore, "GetDpiForMonitor");
		if (pGPDA != NULL && pGDFM != NULL)
		{
			pGPDA(hProcess, &dpi_awareness);
			if (dpi_awareness == PROCESS_PER_MONITOR_DPI_AWARE)
			{
				POINT    pt;
				UINT     dpix = 0, dpiy = 0;
				HRESULT  hr = E_FAIL;
				RECT     rect;

				GetWindowRect(hWnd, &rect);
				// Get the DPI for the monitor, on which the center of window is displayed and set the scaling factor
				pt.x = (rect.left + rect.right) / 2;
				pt.y = (rect.top + rect.bottom) / 2;
				hMonitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
				hr = pGDFM(hMonitor, MDT_EFFECTIVE_DPI, &dpix, &dpiy);
				if (hr == S_OK)
				{
					scale_value = F32(dpix) / F32(USER_DEFAULT_SCREEN_DPI);
				}
				else
				{
					LL_WARNS() << "Could not determine DPI for monitor. Setting scale to default 100 %" << LL_ENDL;
					scale_value = 1.0f;
				}
			}
			else
			{
				LL_WARNS() << "Process is not per-monitor DPI-aware. Setting scale to default 100 %" << LL_ENDL;
				scale_value = 1.0f;
			}
		}
		FreeLibrary(hShcore);
	}
	else
	{
		LL_WARNS() << "Could not load shcore.dll library (included by <ShellScalingAPI.h> from Win 8.1 SDK). Using legacy DPI awareness API of Win XP/7" << LL_ENDL;
		scale_value = F32(GetDeviceCaps(hdc, LOGPIXELSX)) / F32(USER_DEFAULT_SCREEN_DPI);
	}

	ReleaseDC(hWnd, hdc);
	return scale_value;
}

//static
PROC WINAPI LLWindowWin32::getProcAddress(const char* func)
{
    PROC ret_func = wglGetProcAddress(func);
    if (!ret_func && sGLDLLHandle)
    {
        // Try to fallback to OpenGL32.dll
        ret_func = GetProcAddress(sGLDLLHandle, func);
    }
    return ret_func;
}

//static
std::vector<std::string> LLWindowWin32::getDisplaysResolutionList()
{
	return sMonitorInfo.getResolutionsList();
}

//static
std::vector<std::string> LLWindowWin32::getDynamicFallbackFontList()
{
	// Fonts previously in getFontListSans() have moved to fonts.xml.
	return std::vector<std::string>();
}
#endif // LL_WINDOWS

inline LLWindowWin32::LLWindowWin32Thread::LLWindowWin32Thread()
	: LL::ThreadPool("Window Thread", 1, MAX_QUEUE_SIZE, false)
{
	LL::ThreadPool::start();
}

/**
 * LogChange is to log changes in status while trying to avoid spamming the
 * log with repeated messages, especially in a tight loop. It refuses to log
 * a continuous run of identical messages, but logs every time the message
 * changes. (It will happily spam when messages quickly bounce back and
 * forth.)
 */
class LogChange
{
public:
	LogChange(const std::string& tag) :
		mTag(tag)
    {}

	template <typename... Items>
	void always(Items&&... items)
	{
		// This odd construct ensures that the stringize() call is only
		// executed if DEBUG logging is enabled for the passed tag.
		LL_DEBUGS(mTag.c_str());
		log(LL_CONT, stringize(std::forward<Items>(items)...));
		LL_ENDL;
	}

	template <typename... Items>
	void onChange(Items&&... items)
	{
		LL_DEBUGS(mTag.c_str());
		auto str = stringize(std::forward<Items>(items)...);
		if (str != mPrev)
		{
			log(LL_CONT, str);
		}
		LL_ENDL;
	}

private:
	void log(std::ostream& out, const std::string& message)
	{
		mPrev = message;
		out << message;
	}
	std::string mTag;
	std::string mPrev;
};

// #5611: Select discrete GPU when possible (hybrid graphics systems)
void LLWindowWin32::selectHighPerformanceAdapter()
{
	gD3D11Library = LoadLibrary(L"d3d11.dll");
	if (gD3D11Library)
	{
		typedef HRESULT(WINAPI* PFN_D3D11_CREATE_DEVICE)(
			IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT,
			const D3D_FEATURE_LEVEL*, UINT, UINT, ID3D11Device**,
			D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);

		PFN_D3D11_CREATE_DEVICE pD3D11CreateDevice =
			(PFN_D3D11_CREATE_DEVICE)GetProcAddress(gD3D11Library, "D3D11CreateDevice");

		if (pD3D11CreateDevice)
		{
			// Try to enumerate adapters and select the best one
			IDXGIFactory1* pFactory = nullptr;
			IDXGIAdapter1* pSelectedAdapter = nullptr;
			std::string selected_descr;
			HRESULT hr = CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&pFactory);

			if (SUCCEEDED(hr) && pFactory)
			{
				IDXGIAdapter1* pAdapter = nullptr;
				SIZE_T maxDedicatedMemory = 0;
				UINT adapterIndex = 0;
				S32 adapter_count = 0;

				// Enumerate all adapters and find the one with the most dedicated video memory
				while (pFactory->EnumAdapters1(adapterIndex, &pAdapter) != DXGI_ERROR_NOT_FOUND)
				{
					DXGI_ADAPTER_DESC1 desc;
					pAdapter->GetDesc1(&desc);

					std::wstring description_w(desc.Description);
					std::string description = ll_convert_wide_to_string(description_w);

					// Skip software adapters
					if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
					{
						LL_DEBUGS("Window") << "Adapter " << adapterIndex << ": " << description
							<< ", Dedicated VRAM: " << (desc.DedicatedVideoMemory / 1024 / 1024) << " MB"
							<< ", Vendor: 0x" << std::hex << desc.VendorId << std::dec
							<< ", Flags: " << desc.Flags << LL_ENDL;
					}
					else
					{
						LL_INFOS("Window") << "Adapter " << adapterIndex << ": " << description
							<< ", Dedicated VRAM: " << (desc.DedicatedVideoMemory / 1024 / 1024) << " MB"
							<< ", Vendor: 0x" << std::hex << desc.VendorId << std::dec
							<< ", Flags: " << desc.Flags << LL_ENDL;

						adapter_count++;
						// Select adapter with most dedicated video memory (typically the discrete GPU)
						if (desc.DedicatedVideoMemory > maxDedicatedMemory)
						{
							if (pSelectedAdapter)
							{
								pSelectedAdapter->Release();
							}
							pSelectedAdapter = pAdapter;
							pSelectedAdapter->AddRef();
							maxDedicatedMemory = desc.DedicatedVideoMemory;
							gExpectedAdapterLUID = desc.AdapterLuid;
							selected_descr = description;
						}
					}

					pAdapter->Release();
					adapterIndex++;
				}
				pFactory->Release();

				if (adapter_count < 2)
				{
					// Only one adapter, no need to request high-performance GPU
					if (pSelectedAdapter)
					{
						pSelectedAdapter->Release();
					}
					gExpectedAdapterLUID = { 0, 0 };
					FreeLibrary(gD3D11Library);
					gD3D11Library = nullptr;
					return;
				}

				LL_INFOS("Window") << "Selected as preferred adapter (highest VRAM): " << selected_descr << LL_ENDL;
			}

			// Create a temporary device to ensure high-performance GPU is selected
			// This initialization can help "wake up" the discrete GPU
			D3D_FEATURE_LEVEL featureLevel;
			D3D_FEATURE_LEVEL requestedLevels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_11_1 };

			// S24: gated by DXDevice::sDebugLayerEnabled (see its header comment) so
			// the debug layer's state is consistent regardless of adapter path.
			// D3D11_CREATE_DEVICE_SINGLETHREADED removed here too, matching DXDevice.cpp's
			// device-creation flags - see that file's comment for the rationale (Tier 1, DX
			// multithreading investigation; measurement-only step, no behavior change yet).
			UINT deviceFlags = (DXDevice::sDebugLayerEnabled ? D3D11_CREATE_DEVICE_DEBUG : 0);

			bool adapterSelected = (pSelectedAdapter != nullptr);
			if (adapterSelected)
			{
				// Prefer the AGS-wrapped creation path when AGS is available
				// (AMD GPU) for access to AMD's DX11 driver extensions - see
				// DXDevice.cpp's own-device-creation branch for the same
				// pattern and its reasoning.
				bool created_via_ags = false;
				if (DXDevice::sAgsContext)
				{
					AGSDX11DeviceCreationParams creationParams = {};
					creationParams.pAdapter = pSelectedAdapter;
					creationParams.DriverType = D3D_DRIVER_TYPE_UNKNOWN;
					creationParams.Flags = deviceFlags;
					creationParams.pFeatureLevels = requestedLevels;
					creationParams.FeatureLevels = _countof(requestedLevels);
					creationParams.SDKVersion = D3D11_SDK_VERSION;

					AGSDX11ExtensionParams extensionParams = DXDevice::buildAgsExtensionParams();
					AGSDX11ReturnedParams returnedParams = {};
					AGSReturnCode ags_hr = agsDriverExtensionsDX11_CreateDevice(DXDevice::sAgsContext, &creationParams, &extensionParams, &returnedParams);
					if (ags_hr == AGS_SUCCESS)
					{
						gD3D11Device = returnedParams.pDevice;
						gD3D11Context = returnedParams.pImmediateContext;
						featureLevel = returnedParams.featureLevel;
						created_via_ags = true;
						hr = S_OK;
						DXDevice::applyAgsPostCreateTuning(DXDevice::sAgsContext);
					}
					else
					{
						LL_WARNS("Window") << "agsDriverExtensionsDX11_CreateDevice failed, code=" << (int)ags_hr
							<< " - falling back to plain D3D11CreateDevice" << LL_ENDL;
					}
				}

				if (!created_via_ags)
				{
					hr = pD3D11CreateDevice(
						pSelectedAdapter,
						D3D_DRIVER_TYPE_UNKNOWN,
						nullptr,
						deviceFlags,
						requestedLevels,
						_countof(requestedLevels),
						D3D11_SDK_VERSION,
						&gD3D11Device,
						&featureLevel,
						&gD3D11Context
					);
				}
				pSelectedAdapter->Release();

				if (!SUCCEEDED(hr))
				{
					LL_WARNS("Window") << "D3D11 failed to use preferred adapter " << selected_descr << LL_ENDL;
					gExpectedAdapterLUID = { 0, 0 };
					adapterSelected = false;
				}
				else
				{
					DXDevice::sAdoptedDeviceViaAgs = created_via_ags;
				}
			}

			if (!adapterSelected)
			{
				// Either failed to select or didn't find an adapter.
				bool created_via_ags = false;
				if (DXDevice::sAgsContext)
				{
					AGSDX11DeviceCreationParams creationParams = {};
					creationParams.pAdapter = nullptr;
					creationParams.DriverType = D3D_DRIVER_TYPE_HARDWARE;
					creationParams.Flags = deviceFlags;
					creationParams.pFeatureLevels = requestedLevels;
					creationParams.FeatureLevels = _countof(requestedLevels);
					creationParams.SDKVersion = D3D11_SDK_VERSION;

					AGSDX11ExtensionParams extensionParams = DXDevice::buildAgsExtensionParams();
					AGSDX11ReturnedParams returnedParams = {};
					AGSReturnCode ags_hr = agsDriverExtensionsDX11_CreateDevice(DXDevice::sAgsContext, &creationParams, &extensionParams, &returnedParams);
					if (ags_hr == AGS_SUCCESS)
					{
						gD3D11Device = returnedParams.pDevice;
						gD3D11Context = returnedParams.pImmediateContext;
						featureLevel = returnedParams.featureLevel;
						created_via_ags = true;
						hr = S_OK;
						DXDevice::applyAgsPostCreateTuning(DXDevice::sAgsContext);
					}
					else
					{
						LL_WARNS("Window") << "agsDriverExtensionsDX11_CreateDevice failed, code=" << (int)ags_hr
							<< " - falling back to plain D3D11CreateDevice" << LL_ENDL;
					}
				}

				if (!created_via_ags)
				{
					hr = pD3D11CreateDevice(
						nullptr,
						D3D_DRIVER_TYPE_HARDWARE,
						nullptr,
						deviceFlags,
						requestedLevels,
						_countof(requestedLevels),
						D3D11_SDK_VERSION,
						&gD3D11Device,
						&featureLevel,
						&gD3D11Context
					);
				}
				if (!SUCCEEDED(hr))
				{
					LL_WARNS("Window") << "D3D11 failed to use hardware adapter" << LL_ENDL;
					FreeLibrary(gD3D11Library);
					gD3D11Library = nullptr;
					// These shouldn't be set, but make sure they are null.
					gD3D11Device = nullptr;
					gD3D11Context = nullptr;
				}
				else
				{
					DXDevice::sAdoptedDeviceViaAgs = created_via_ags;
				}
			}
		}
		else
		{
			LL_WARNS("Window") << "Failed to get D3D11CreateDevice function from d3d11.dll. High-performance GPU request failed." << LL_ENDL;
			FreeLibrary(gD3D11Library);
			gD3D11Library = nullptr;
		}
	}
}

bool LLWindowWin32::detectGPUChange() const
{
	if (!gD3D11Device)
	{
		// Can't detect without D3D11 device
		return false;
	}

	if (gExpectedAdapterLUID.LowPart == 0 && gExpectedAdapterLUID.HighPart == 0)
	{
		// No specific adapter was selected, can't detect changes.
		return false;
	}

	IDXGIDevice* pDXGIDevice = nullptr;
	HRESULT hr = gD3D11Device->QueryInterface(__uuidof(IDXGIDevice), (void**)&pDXGIDevice);

	if (SUCCEEDED(hr) && pDXGIDevice)
	{
		IDXGIAdapter* pCurrentAdapter = nullptr;
		hr = pDXGIDevice->GetAdapter(&pCurrentAdapter);

		if (SUCCEEDED(hr) && pCurrentAdapter)
		{
			DXGI_ADAPTER_DESC desc;
			pCurrentAdapter->GetDesc(&desc);

			std::wstring description_w(desc.Description);

			bool changed = false;

			// Check if LUID has changed
			if (desc.AdapterLuid.LowPart != gExpectedAdapterLUID.LowPart ||
				desc.AdapterLuid.HighPart != gExpectedAdapterLUID.HighPart)
			{
				changed = true;
				std::string description = ll_convert_wide_to_string(description_w);
				LL_WARNS("Window") << "GPU change detected. Expected LUID: "
					<< gExpectedAdapterLUID.HighPart << "_" << gExpectedAdapterLUID.LowPart
					<< ", Current: " << desc.AdapterLuid.HighPart << "_" << desc.AdapterLuid.LowPart
					<< " (" << description << ")" << LL_ENDL;
			}

			pCurrentAdapter->Release();
			pDXGIDevice->Release();
			return changed;
		}

		if (pDXGIDevice)
		{
			pDXGIDevice->Release();
		}
	}

	return false;
}

void LLWindowWin32::LLWindowWin32Thread::updateVRAMInfo(IDXGIAdapter3* adapter)
{
    DXGI_QUERY_VIDEO_MEMORY_INFO info;
    if (FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
    {
        return;
    }

    // Alternatively use GetDesc from below to get adapter's memory
    UINT64 budget_mb = info.Budget / (1024 * 1024);
    UINT64 usage_mb = info.CurrentUsage / (1024 * 1024);
    if (gDXDeviceInfo.mIsIntel)
    {
        // Intel iGPUs share VRAM with system RAM; cap budget to 25% of
        // physical memory to avoid over-reporting shared memory as VRAM.
        U32Megabytes phys_mb = gSysMemory.getPhysicalMemoryKB();
        LL_INFOS("RenderInit") << "Physical memory: " << phys_mb << " MB" << LL_ENDL;
        if (phys_mb > 0)
        {
            budget_mb = llmin(budget_mb, (UINT64)(phys_mb * 0.25));
        }
        else
        {
            // No physical memory data available; fall back to a 2 GB cap.
            budget_mb = llmin(budget_mb, (UINT64)2048);
        }
    }

    gDXDeviceInfo.mVRAMBudget = (U32)budget_mb;
    gDXDeviceInfo.mVRAMCurrentUsage = (U32)usage_mb;

    if (gDXDeviceInfo.mVRAM < (S32)budget_mb)
    {
        gDXDeviceInfo.mVRAM = (S32)budget_mb;
        LL_INFOS("RenderInit") << "New VRAM Budget (DXGI): " << gDXDeviceInfo.mVRAM << " MB" << LL_ENDL;
    }
    else
    {
        LL_INFOS("RenderInit") << "VRAM Budget (DXGI): " << budget_mb
            << " MB, current (OpenGL/WMI): " << gDXDeviceInfo.mVRAM << " MB" << LL_ENDL;
    }
}

void LLWindowWin32::LLWindowWin32Thread::setupVRAMBudgetNotification(IDXGIAdapter3* adapter)
{
    if (mVRAMBudgetChangeEvent) { return; } // already set up

    HANDLE event_handle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event_handle)
    {
        LL_WARNS("Window") << "CreateEventW failed for VRAM budget notification: " << GetLastError() << LL_ENDL;
        return;
    }

    HRESULT res = adapter->RegisterVideoMemoryBudgetChangeNotificationEvent(event_handle, &mVRAMBudgetChangeCookie);
    if (FAILED(res))
    {
        LL_WARNS("Window") << "RegisterVideoMemoryBudgetChangeNotificationEvent failed: 0x" << std::hex << res << LL_ENDL;
        CloseHandle(event_handle);
        return;
    }

    mVRAMBudgetChangeEvent = event_handle;
}

void LLWindowWin32::LLWindowWin32Thread::pollVRAMBudgetChange()
{
    if (!mVRAMBudgetChangeEvent || !mDXGIAdapter) { return; }

    // S24: RegisterVideoMemoryBudgetChangeNotificationEvent only fires on OS-level
    // budget changes (external GPU competition), not on our own usage changing, so
    // relying on it alone leaves mVRAMCurrentUsage stale for long stretches.
    // QueryVideoMemoryInfo is cheap to call frequently (only adapter/factory creation
    // is expensive), so poll it unconditionally on a short interval to keep
    // CurrentUsage fresh, and keep the event as a fast-path on top of that.
    constexpr std::chrono::milliseconds VRAM_POLL_INTERVAL{500};
    static std::chrono::steady_clock::time_point last_poll{};
    const auto now = std::chrono::steady_clock::now();

    const bool event_signaled = WaitForSingleObject(mVRAMBudgetChangeEvent, 0) == WAIT_OBJECT_0;
    const bool poll_due = (now - last_poll) >= VRAM_POLL_INTERVAL;

    if (event_signaled || poll_due)
    {
        updateVRAMInfo(mDXGIAdapter);
        last_poll = now;
    }
}

void LLWindowWin32::LLWindowWin32Thread::teardownVRAMBudgetNotification()
{
    if (mDXGIAdapter && mVRAMBudgetChangeEvent)
    {
        mDXGIAdapter->UnregisterVideoMemoryBudgetChangeNotification(mVRAMBudgetChangeCookie);
    }
    if (mVRAMBudgetChangeEvent)
    {
        CloseHandle(mVRAMBudgetChangeEvent);
        mVRAMBudgetChangeEvent = nullptr;
    }
    if (mDXGIAdapter)
    {
        mDXGIAdapter->Release();
        mDXGIAdapter = nullptr;
    }
}

void LLWindowWin32::LLWindowWin32Thread::checkDXMem()
{
    if (!mGLReady || mGotGLBuffer) { return; }

    // NOTE: previously this early-returned here when AMD/NVX vendor extensions had
    // already reported a nonzero gDXDeviceInfo.mVRAM, skipping DXGI entirely on most
    // NVIDIA/AMD systems. We still don't need DXGI's number to *set* mVRAM in that
    // case (see the < comparison in updateVRAMInfo, unchanged), but we now always
    // proceed to set up the adapter + live budget-change event below, so the live VRAM
    // signal is available on those systems too, not just Intel/DXGI-fallback systems.

    // S24: resolve the live-VRAM-query adapter by walking UP from the actual rendering
    // device (gD3D11Device) via IDXGIDevice::GetAdapter() - same technique as
    // detectGPUChange() above and DXDeviceInfo::initGLDX() (llrender/llgl.cpp) - rather
    // than re-enumerating adapters and guessing index 0. selectHighPerformanceAdapter()
    // picks the rendering adapter by most VRAM, not by enumeration index, so a blind
    // index-0 query can silently report a different physical GPU's budget/usage on a
    // hybrid-graphics or multi-GPU system.
    if (!mDXGIAdapter && gD3D11Device)
    {
        IDXGIDevice* p_dxgi_device = nullptr;
        if (SUCCEEDED(gD3D11Device->QueryInterface(__uuidof(IDXGIDevice), (void**)&p_dxgi_device)) && p_dxgi_device)
        {
            IDXGIAdapter* p_adapter = nullptr;
            if (SUCCEEDED(p_dxgi_device->GetAdapter(&p_adapter)) && p_adapter)
            {
                IDXGIAdapter3* p_adapter3 = nullptr;
                if (SUCCEEDED(p_adapter->QueryInterface(__uuidof(IDXGIAdapter3), (void**)&p_adapter3)) && p_adapter3)
                {
                    DXGI_ADAPTER_DESC resolved_desc;
                    p_adapter3->GetDesc(&resolved_desc);
                    std::string resolved_description = ll_convert_wide_to_string(std::wstring(resolved_desc.Description));
                    LL_WARNS("Window") << "Resolved rendering adapter for live VRAM query: " << resolved_description
                        << ", AdapterLuid: " << resolved_desc.AdapterLuid.HighPart << "_" << resolved_desc.AdapterLuid.LowPart
                        << LL_ENDL;

                    updateVRAMInfo(p_adapter3);
                    mDXGIAdapter = p_adapter3;
                    mDXGIAdapter->AddRef();
                    setupVRAMBudgetNotification(mDXGIAdapter);
                    p_adapter3->Release();
                }
                p_adapter->Release();
            }
            p_dxgi_device->Release();
        }
    }

    // Diagnostic-only enumeration below - lists every adapter present in the log,
    // no longer used to decide which one to query live VRAM info from (see above).
    IDXGIFactory4* p_factory = nullptr;

    HRESULT res = CreateDXGIFactory1(__uuidof(IDXGIFactory4), (void**)&p_factory);

	if (FAILED(res))
	{
        LL_WARNS() << "CreateDXGIFactory1 failed: 0x" << std::hex << res << LL_ENDL;
	}
    else
    {
        IDXGIAdapter3* p_dxgi_adapter = nullptr;
        UINT graphics_adapter_index = 0;
        while (true)
	{
            res = p_factory->EnumAdapters(graphics_adapter_index, reinterpret_cast<IDXGIAdapter**>(&p_dxgi_adapter));
            if (FAILED(res))
            {
                if (graphics_adapter_index == 0)
                {
                    LL_WARNS() << "EnumAdapters failed: 0x" << std::hex << res << LL_ENDL;
                }
            }
            else
            {
                DXGI_ADAPTER_DESC desc;
                p_dxgi_adapter->GetDesc(&desc);
                std::wstring description_w((wchar_t*)desc.Description);
                std::string description = ll_convert_wide_to_string(description_w);
                LL_INFOS("Window") << "Graphics adapter index: " << graphics_adapter_index << ", "
                    << "Description: " << description << ", "
                    << "DeviceId: " << desc.DeviceId << ", "
                    << "SubSysId: " << desc.SubSysId << ", "
                    << "AdapterLuid: " << desc.AdapterLuid.HighPart << "_" << desc.AdapterLuid.LowPart << ", "
                    << "DedicatedVideoMemory: " << desc.DedicatedVideoMemory / 1024 / 1024 << ", "
                    << "DedicatedSystemMemory: " << desc.DedicatedSystemMemory / 1024 / 1024 << ", "
                    << "SharedSystemMemory: " << desc.SharedSystemMemory / 1024 / 1024 << LL_ENDL;
            }

            if (p_dxgi_adapter)
            {
                p_dxgi_adapter->Release();
                p_dxgi_adapter = NULL;
            }
            else
            {
                break;
            }

            graphics_adapter_index++;
        }
    }

    if (p_factory)
    {
        p_factory->Release();
    }

    mGotGLBuffer = true;
}

void LLWindowWin32::LLWindowWin32Thread::run()
{
	sWindowThreadId = std::this_thread::get_id();
	LogChange logger("Window");

	//as good a place as any to up the MM timer resolution (see ms_sleep)
	//attempt to set timer resolution to 1ms
	TIMECAPS tc;
	if (timeGetDevCaps(&tc, sizeof(TIMECAPS)) == TIMERR_NOERROR)
	{
		timeBeginPeriod(llclamp((U32) 1, tc.wPeriodMin, tc.wPeriodMax));
	}

	// Register window thread with MMCSS for consistent scheduling
	DWORD mmcssTaskIndex = 0;
	HANDLE mmcssHandle = AvSetMmThreadCharacteristicsA("Games", &mmcssTaskIndex);
	if (!mmcssHandle)
	{
		LL_WARNS("Window") << "Failed to register window thread with MMCSS: " << GetLastError() << LL_ENDL;
	}

	// Raise window thread priority to HIGHEST for responsive input handling
	if (!SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST))
	{
		LL_WARNS("Window") << "SetThreadPriority(HIGHEST) failed for window thread: 0x" << std::hex << GetLastError() << LL_ENDL;
	}

	// S24: CPU Sets - give the window thread the same reserved-core
	// eligibility as the main/render thread (see constructor), instead of
	// the old single-core ideal-processor hint.
	if (gRenderReserveCoresForMainThread)
	{
		std::vector<DWORD> preferred_cores = resolvePreferredCores();
		if (!preferred_cores.empty())
		{
			reserveCpuSetsForThread(GetCurrentThread(), preferred_cores);
		}
	}

    while (! getQueue().done())
    {

        // Check memory budget using DirectX if OpenGL doesn't have the means to tell us
        checkDXMem();

        // Non-blocking check for a live VRAM budget change (see checkDXMem() setup above)
        pollVRAMBudgetChange();

        if (mWindowHandleThrd != 0)
        {
            MSG msg;
            BOOL status;
            if (mhDCThrd == 0)
            {
                logger.onChange("PeekMessage(", std::hex, mWindowHandleThrd, ")");
                status = PeekMessage(&msg, mWindowHandleThrd, 0, 0, PM_REMOVE);
            }
            else
            {
                logger.always("GetMessage(", std::hex, mWindowHandleThrd, ")");
                status = GetMessage(&msg, NULL, 0, 0);
            }
            if (status > 0)
            {
                logger.always("got MSG (", std::hex, msg.hwnd, ", ", msg.message,
                              ", ", msg.wParam, ")");
                TranslateMessage(&msg);
                DispatchMessage(&msg);

                // S24: gatherInput() (the only consumer) discards every message except
                // LL_WM_HOST_RESOLVED, so pushing everything was pure overhead - and
                // pushFront() blocks this thread once the 1024-capacity queue fills, which
                // can happen during any gatherInput()-silent stretch (the whole startup
                // sequence included), freezing ALL window message dispatch, not just this
                // one. tryPush is non-blocking, so a full queue just drops the rare message
                // instead of stalling the thread that dispatches every window message.
                if (msg.message == LL_WM_HOST_RESOLVED)
                {
                    mMessageQueue.tryPush(msg);
                }
            }
        }

        {
            logger.onChange("runPending()");
            //process any pending functions
            getQueue().runPending();
        }

#if 0
        {
            logger.always("sleep(1)");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
#endif
	}

	// Restore window thread priority before reverting MMCSS
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);

	// Revert MMCSS registration before destroying window
	if (mmcssHandle)
	{
		AvRevertMmThreadCharacteristics(mmcssHandle);
	}

	teardownVRAMBudgetNotification();

	destroyWindow();

    if (mDeleteOnExit)
    {
        delete this;
    }
}

void LLWindowWin32::LLWindowWin32Thread::destroyWindow()
         {
    if (mWindowHandleThrd != NULL && IsWindow(mWindowHandleThrd))
             {
                 if (mhDCThrd)
                 {
                     if (!ReleaseDC(mWindowHandleThrd, mhDCThrd))
                     {
                         LL_WARNS("Window") << "Release of ghDC failed!" << LL_ENDL;
                     }
                     mhDCThrd = NULL;
                 }

                 // This causes WM_DESTROY to be sent *immediately*
                 if (!destroy_window_handler(mWindowHandleThrd))
                 {
                     LL_WARNS("Window") << "Failed to destroy Window! " << std::hex << GetLastError() << LL_ENDL;
                 }
             }
             else
             {
                 // Something killed the window while we were busy destroying gl or handle somehow got broken
                 LL_WARNS("Window") << "Failed to destroy Window, invalid handle!" << LL_ENDL;
             }
             mWindowHandleThrd = NULL;
             mhDCThrd = NULL;
}

bool LLWindowWin32::LLWindowWin32Thread::wakeAndDestroy()
{
    if (mQueue->isClosed())
    {
        LL_WARNS("Window") << "Tried to close Queue. Win32 thread Queue already closed." << LL_ENDL;
        return false;
    }

    // Stop checking budget
    mGLReady = false;

    // Capture current handle before we lose it
    HWND old_handle = mWindowHandleThrd;

    // Clear the user data to prevent callbacks from finding us
    if (old_handle)
    {
        SetWindowLongPtr(old_handle, GWLP_USERDATA, NULL);
    }

    // Signal thread to clean up when done
    mDeleteOnExit = true;

    LL_INFOS("Window") << "Detaching window's thread" << LL_ENDL;
    // Cleanly detach threads instead of joining them to avoid blocking the main thread
    // This is acceptable since the thread will self-delete with mDeleteOnExit
    // Doing it before close() to make sure thread doesn't die before or mid detach.
    for (auto& pair : mThreads)
    {
        try {
            // Only detach if the thread is joinable
            if (pair.second.joinable())
            {
                pair.second.detach();
            }
        }
        catch (const std::system_error& e) {
            LL_WARNS("Window") << "Exception detaching thread: " << e.what() << LL_ENDL;
        }
    }

    // Close the queue.
    LL_INFOS("Window") << "Closing window's pool queue" << LL_ENDL;
    mQueue->close();

    // Wake up the thread if it's stuck in GetMessage()
    if (old_handle)
        {
        WPARAM wparam{ 0xB0B0 };
        LL_DEBUGS("Window") << "PostMessage(" << std::hex << old_handle
            << ", " << WM_DUMMY_
            << ", " << wparam << ")" << std::dec << LL_ENDL;

        // Use PostMessage to signal thread to wake up
        PostMessage(old_handle, WM_DUMMY_, wparam, 0x1337);
    }

    LL_INFOS("Window") << "Thread pool shutdown complete" << LL_ENDL;
    return true;
}

void LLWindowWin32::post(const std::function<void()>& func)
{
    mFunctionQueue.pushFront(func);
}

void LLWindowWin32::postMouseButtonEvent(const std::function<void()>& func)
{
    mMouseQueue.pushFront(func);
}

void LLWindowWin32::kickWindowThread(HWND windowHandle)
{
    if (! windowHandle)
        windowHandle = mWindowHandle;
    if (windowHandle)
    {
        // post a nonsense user message to wake up the Window Thread in
        // case any functions are pending and no windows events came
        // through this frame
        WPARAM wparam{ 0xB0B0 };
        LL_DEBUGS("Window") << "PostMessage(" << std::hex << windowHandle
                            << ", " << WM_DUMMY_
                            << ", " << wparam << ")" << std::dec << LL_ENDL;
        PostMessage(windowHandle, WM_DUMMY_, wparam, 0x1337);
    }
}

void LLWindowWin32::updateWindowRect()
{
    //called from window thread
    RECT rect;
    RECT client_rect;

    if (GetWindowRect(mWindowHandle, &rect) &&
        GetClientRect(mWindowHandle, &client_rect))
    {
        post([=]
            {
                mRect = rect;
                mClientRect = client_rect;
            });
    }
}

bool LLWindowWin32::isSystemAppDarkMode()
{
    HKEY  hKey;
    DWORD dwValue = 1; // Default to light theme
    DWORD dwSize  = sizeof(DWORD);

    // Check registry for system theme preference
    LSTATUS ret_code =
        RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_READ, &hKey);
    if (ERROR_SUCCESS == ret_code)
    {
        if (RegQueryValueExW(hKey, L"AppsUseLightTheme", NULL, NULL, (LPBYTE)&dwValue, &dwSize) != ERROR_SUCCESS)
        {
            // If AppsUseLightTheme is not found, check SystemUsesLightTheme
            dwSize = sizeof(DWORD);
            RegQueryValueExW(hKey, L"SystemUsesLightTheme", NULL, NULL, (LPBYTE)&dwValue, &dwSize);
        }
        RegCloseKey(hKey);
    }

    // Return true if dark mode
    return dwValue == 0;
}

void LLWindowWin32::updateWindowTheme()
{
    bool use_dark_mode = isSystemAppDarkMode();
    if (use_dark_mode == mCurrentDarkMode)
    {
        return;
    }
    mCurrentDarkMode = use_dark_mode;

    HMODULE hUxTheme = LoadLibraryExW(L"uxtheme.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (hUxTheme)
    {
        auto SetPreferredAppMode = (fnSetPreferredAppMode)GetProcAddress(hUxTheme, "SetPreferredAppMode");
        if (SetPreferredAppMode)
        {
            SetPreferredAppMode(use_dark_mode ? ALLOW_DARK : FORCE_LIGHT);
        }
        FreeLibrary(hUxTheme);
    }
    BOOL dark_mode(use_dark_mode);
    DwmSetWindowAttribute(mWindowHandle, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark_mode, sizeof(dark_mode));

    LL_INFOS("Window") << "Viewer window theme is set to " << (use_dark_mode ? "dark" : "light") << " mode" << LL_ENDL;
}

void LLWindowWin32::setCustomIcon()
{
		if (mWindowHandle)
		{
			HICON hDefaultIcon = LoadIcon(mhInstance, mIconResource);
			HICON hSmallIcon   = LoadIcon(mhInstance, mIconSmallResource);
			mWindowThread->post([=]()
				{
					SendMessage(mWindowHandle, WM_SETICON, ICON_BIG, (LPARAM)hDefaultIcon);
					SendMessage(mWindowHandle, WM_SETICON, ICON_SMALL, (LPARAM)hSmallIcon);

					SetClassLongPtr(mWindowHandle, GCLP_HICON, (LONG_PTR)hDefaultIcon);
					SetClassLongPtr(mWindowHandle, GCLP_HICONSM, (LONG_PTR)hSmallIcon);
				});
		}
}

void LLWindowWin32::setThreadPriorityHigh()
{
	if (!SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST))
	{
		LL_WARNS("Window") << "SetThreadPriority(HIGHEST) failed: 0x" << std::hex << GetLastError() << LL_ENDL;
	}
}

void LLWindowWin32::setThreadPriorityNormal()
{
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
}
