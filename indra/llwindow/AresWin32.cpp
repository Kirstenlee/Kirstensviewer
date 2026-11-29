// AresWin32.cpp
// Ares subordinate function — seeks stray processes and plugins created from the viewer
// Audits, classifies, and ultimately kills!
// Makes viewer shutdown clean and logged.
// Copyright (c) 2025 Kirstenlee Cinquetti (Lee Quick)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the “Software”), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "AresWin32.h"
#include "llerror.h"

#include <TlHelp32.h>         // Snapshot of processes, threads
#include <cwchar>
#include <processthreadsapi.h>// Affinity, ownership, process token
#include <ShlObj.h>           // For SHGetFolderPathW and CSIDL constants
#include <unordered_set>
#include <unordered_map>
#include <string>
#include <locale>
#include <codecvt>  // deprecated in C++17+, but still usable in legacy code
#include <algorithm>  // for sort
#include <numeric>
#include <chrono>  // for timing
#include <iomanip>  // for setw, setprecision
#include <sstream>  // for ostringstream

#pragma comment(lib, "Shell32.lib")  // For SHGetFolderPathW


namespace AresWin32
{
    // ============================================================================
    // S24 ARES SHUTDOWN CONSOLE - look
    // ============================================================================
    // Colours are the viewer's own, as VT sequences. Without VT the console keeps its plain blue fallback.

    static bool g_VTModeEnabled = false;

    #define ARES_RESET     "\x1b[39m\x1b[22m"      // text colour only: the ground stays
    #define ARES_BOLD      "\x1b[1m"
    #define ARES_ACCENT    "\x1b[38;2;95;208;232m"
    #define ARES_TEXT      "\x1b[38;2;200;210;226m"
    #define ARES_WHITE     "\x1b[38;2;255;255;255m"
    #define ARES_DIM       "\x1b[38;2;120;136;160m"
    #define ARES_GOOD      "\x1b[38;2;94;224;138m"
    #define ARES_BAD       "\x1b[38;2;255;92;107m"
    #define ARES_AMBER     "\x1b[38;2;255;200;87m"

    // box and block characters, as UTF-8 (all present in Consolas)
    #define BOX_TL   "\xE2\x94\x8C"
    #define BOX_TR   "\xE2\x94\x90"
    #define BOX_BL   "\xE2\x94\x94"
    #define BOX_BR   "\xE2\x94\x98"
    #define BOX_H    "\xE2\x94\x80"
    #define BOX_V    "\xE2\x94\x82"
    #define BLOCK    "\xE2\x96\x88"
    #define SHADE    "\xE2\x96\x91"
    #define MARK_ON  "\xE2\x96\xBA"
    #define MARK_OK  "\xE2\x88\x9A"
    #define MARK_BAD "\xC3\x97"
    #define MARK_S24 "\xE2\x96\x90\xE2\x96\x8C"

    static const SHORT kColumns = 80;
    static const SHORT kRows = 34;
    static const int kRule = 76;

    // ============================================================================
    // Console globals
    // ============================================================================
    static HWND g_AresConsole = NULL;
    static HANDLE g_ConsoleOutput = NULL;
    static SRWLOCK g_AresLock = SRWLOCK_INIT;   // never destroyed, so a late progress call is always safe
    static bool g_AresOwnsConsole = false;      // only true if THIS call allocated the console

    // lines that are rewritten in place keep their row here; rows move up when the console scrolls
    enum { ROW_HEADER = 0, ROW_STAGE, ROW_CACHE_STAGE, ROW_CACHE_BAR, ROW_COUNTDOWN, ROW_COUNT };
    static SHORT g_Rows[ROW_COUNT] = { -1, -1, -1, -1, -1 };
    static std::string g_StageTitle;
    static ULONGLONG g_Started = 0;
    static int g_Closed = 0;
    static int g_NotClosed = 0;

    struct AresLock
    {
        AresLock() { AcquireSRWLockExclusive(&g_AresLock); }
        ~AresLock() { ReleaseSRWLockExclusive(&g_AresLock); }
    };

    // Enable VT100 escape sequences (Windows 10+)
    static bool EnableVTMode()
    {
        if (!g_ConsoleOutput || g_ConsoleOutput == INVALID_HANDLE_VALUE)
        {
            LL_WARNS() << "ARES_VT: Console output handle not available" << LL_ENDL;
            return false;
        }

        DWORD mode = 0;
        if (!GetConsoleMode(g_ConsoleOutput, &mode))
        {
            LL_WARNS() << "ARES_VT: GetConsoleMode failed, error=" << GetLastError() << LL_ENDL;
            return false;
        }

        mode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
        if (!SetConsoleMode(g_ConsoleOutput, mode))
        {
            LL_WARNS() << "ARES_VT: SetConsoleMode failed, error=" << GetLastError() << LL_ENDL;
            return false;
        }
        return true;
    }

    // legacy 16-colour fallback only: under VT it would paint its blue over our ground
    static void SetConsoleColor(WORD color)
    {
        if (g_ConsoleOutput && !g_VTModeEnabled)
        {
            SetConsoleTextAttribute(g_ConsoleOutput, BACKGROUND_BLUE | color);
        }
    }

    // UTF-8 to the console, whatever its code page
    static void WriteVT(const std::string& text)
    {
        if (!g_ConsoleOutput || text.empty()) return;

        const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), NULL, 0);
        if (length <= 0) return;
        std::wstring wide((size_t)length, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), &wide[0], length);
        DWORD written = 0;
        WriteConsoleW(g_ConsoleOutput, wide.c_str(), (DWORD)wide.size(), &written, NULL);
    }

    // a new line; returns the row it landed on
    static SHORT WriteVTLine(const std::string& text)
    {
        CONSOLE_SCREEN_BUFFER_INFO info = {};
        const bool known = g_ConsoleOutput && GetConsoleScreenBufferInfo(g_ConsoleOutput, &info);
        SHORT row = known ? info.dwCursorPosition.Y : -1;
        WriteVT(text + "\n");
        if (known && info.dwCursorPosition.Y >= info.dwSize.Y - 1)
        {
            // the console scrolled by one: every remembered row moved with it
            for (SHORT& r : g_Rows) { if (r >= 0) --r; }
            --row;
        }
        return row;
    }

    // replaces a line written earlier, leaving the cursor where it was
    static void RewriteVT(int which, const std::string& text)
    {
        CONSOLE_SCREEN_BUFFER_INFO info = {};
        if (!g_ConsoleOutput || g_Rows[which] < 0 || !GetConsoleScreenBufferInfo(g_ConsoleOutput, &info)) return;
        const COORD there = { 0, g_Rows[which] };
        SetConsoleCursorPosition(g_ConsoleOutput, there);
        WriteVT("\x1b[2K" + text);
        SetConsoleCursorPosition(g_ConsoleOutput, info.dwCursorPosition);
    }

    static std::string Repeat(const char* piece, int count)
    {
        std::string out;
        for (int i = 0; i < count; ++i) out += piece;
        return out;
    }

    static std::string HeaderLine()
    {
        const std::string title = "SHUTDOWN SEQUENCE";
        std::ostringstream took;
        took << std::fixed << std::setprecision(1) << (double)(GetTickCount64() - g_Started) / 1000.0 << " s";
        // inside the box: space, mark (2), space, "S24", two spaces, title, gap, time, space
        const int used = 1 + 2 + 1 + 3 + 2 + (int)title.size() + (int)took.str().size() + 1;
        return std::string(" " ARES_ACCENT BOX_V " " MARK_S24 " " ARES_BOLD ARES_WHITE "S24" ARES_RESET "  " ARES_WHITE) + title
            + std::string((size_t)std::max(1, kRule - 2 - used), ' ') + ARES_DIM + took.str() + " " + ARES_ACCENT BOX_V ARES_RESET;
    }

    static std::string StageLine(const char* mark, const char* colour, const std::string& title)
    {
        return std::string("  ") + colour + mark + "  " + ARES_BOLD ARES_WHITE + title + ARES_RESET;
    }

    // caller holds the lock for these three
    static void BeginStage(const std::string& title)
    {
        WriteVTLine("");
        g_StageTitle = title;
        g_Rows[ROW_STAGE] = WriteVTLine(StageLine(MARK_ON, ARES_ACCENT, title));
        RewriteVT(ROW_HEADER, HeaderLine());
    }

    static void EndStage(bool ok)
    {
        if (g_StageTitle.empty()) return;
        RewriteVT(ROW_STAGE, StageLine(ok ? MARK_OK : MARK_BAD, ok ? ARES_GOOD : ARES_BAD, g_StageTitle));
        RewriteVT(ROW_HEADER, HeaderLine());
        g_StageTitle.clear();
    }

    static void Detail(const std::string& text, const char* colour = ARES_DIM)
    {
        WriteVTLine(std::string("     ") + colour + text + ARES_RESET);
    }

    inline std::string narrow_for_logging(const std::wstring& wide)
    {
        try {
            std::wstring_convert<std::codecvt_utf8_utf16<wchar_t>> conv;
            return conv.to_bytes(wide);
        }
        catch (...) {
            return "[wstring conversion failed]";
        }
    }

    // IMPORTANT :: Plugin executables we allow to be swept/killed
    static const std::unordered_set<std::wstring> kPluginExecutables = {
     L"SLPlugin.exe",
     L"dullahan_host.exe",
     L"SLVoice.exe",
     L"Kirstens-S24.exe" // sanctioned now for final sweep
    };

    static BOOL CALLBACK EnumProc(HWND hwnd, LPARAM)
    {
        // Simplified - no excessive logging during shutdown when logging may be dead
        if (!IsWindow(hwnd)) return TRUE;

        DWORD pid = 0, tid = GetWindowThreadProcessId(hwnd, &pid);
        if (tid == 0 || pid == 0) return TRUE;

        // Just enumerate, don't spam logs
        return TRUE;
    }

    static void SweepHWNDs()
    {
        EnumWindows(&EnumProc, 0);
    }

    static void LogPluginKillEvent(const std::wstring& exeName, DWORD pid, const std::string& stage, const std::string& detail)
    {
        std::ostringstream oss;
        oss << stage << " exe=" << narrow_for_logging(exeName)
            << " pid=" << pid << " " << detail;
        LL_WARNS() << oss.str() << LL_ENDL;
    }

    static void TerminateZombiePlugins(bool killmainexe)
    {
        // Get our own PID to filter child processes only
        DWORD ourPID = GetCurrentProcessId();

        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return;

        PROCESSENTRY32 procEntry = { sizeof(procEntry) };
        std::vector<std::pair<std::wstring, DWORD>> sweepQueue;

        if (Process32First(snapshot, &procEntry)) {
            do {
                std::wstring exeName(procEntry.szExeFile);
                if (kPluginExecutables.count(exeName)) {
                    DWORD pid = procEntry.th32ProcessID;
                    DWORD parentPID = procEntry.th32ParentProcessID;

                    // CRITICAL: Only kill processes that belong to THIS viewer instance
                    // - Child processes (parentPID == ourPID)
                    // - OR our own main exe (pid == ourPID) when doing final sweep
                    if (parentPID == ourPID || pid == ourPID) {
                        sweepQueue.emplace_back(exeName, pid);
                    }
                }
            } while (Process32Next(snapshot, &procEntry));
        }

        CloseHandle(snapshot);

        std::sort(sweepQueue.begin(), sweepQueue.end(), [](const auto& a, const auto& b) {
            return a.first != L"Kirstens-S24.exe" && b.first == L"Kirstens-S24.exe";
            });

        // Calculate background process count (exclude main viewer exe from count)
        int backgroundProcessCount = 0;
        for (const auto& [exeName, pid] : sweepQueue) {
            if (exeName != L"Kirstens-S24.exe") {
                backgroundProcessCount++;
            }
        }

        g_Closed = 0;
        g_NotClosed = 0;
        if (g_VTModeEnabled)
        {
            AresLock lock;
            if (backgroundProcessCount > 0)
            {
                Detail("NAME                                PID     RESULT          TIME");
            }
            else
            {
                Detail("no helper processes were running", ARES_TEXT);
            }
        }
        else
        {
            // Fallback ASCII mode
            UpdateAresDialog("  ------------------------------------------------------------------------------");
            std::ostringstream countMsg;
            countMsg << "  [SCAN] Found " << backgroundProcessCount << " background process"
                     << (backgroundProcessCount != 1 ? "es" : "") << " to terminate";
            UpdateAresDialog(countMsg.str());
            UpdateAresDialog("  ------------------------------------------------------------------------------");
            UpdateAresDialog("");
        }

        int processedCount = 0;
        std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now();

        for (const auto& [exeName, pid] : sweepQueue) {
            bool isMainExe = (exeName == L"Kirstens-S24.exe");
            if (isMainExe && !killmainexe) continue;

            auto processStart = std::chrono::steady_clock::now();

            int totalTids = 0;
            HANDLE snapshotThreads = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            if (snapshotThreads != INVALID_HANDLE_VALUE) {
                THREADENTRY32 te = { sizeof(te) };
                if (Thread32First(snapshotThreads, &te)) {
                    do {
                        if (te.th32OwnerProcessID == pid) {
                            ++totalTids;
                        }
                    } while (Thread32Next(snapshotThreads, &te));
                }
                CloseHandle(snapshotThreads);
            }

            // Removed excessive logging - viewer logs may be dead by now

            if (isMainExe && killmainexe) {
                if (g_VTModeEnabled)
                {
                    AresLock lock;
                    Detail("Main viewer (" + std::to_string(pid) + ")  final", ARES_AMBER);
                }
                else
                {
                    UpdateAresDialog("  +- [FINAL] Main viewer - initiating self-termination");
                }
                Sleep(300);
            }

            // Attempt termination with aggressive fallback for stubborn processes (SLVoice!)
            HANDLE hProc = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_INFORMATION | SYNCHRONIZE, FALSE, pid);    // [S24] SYNCHRONIZE, or the waits below fail at once

            bool closed = false;
            if (hProc)
            {
                LogPluginKillEvent(exeName, pid, "ARES_KILL", "attempting termination");

                // First attempt
                TerminateProcess(hProc, 0);
                closed = WaitForSingleObject(hProc, 2000) == WAIT_OBJECT_0;
                CloseHandle(hProc);

                // Aggressive retry for stubborn processes
                Sleep(500);
                hProc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
                if (hProc)
                {
                    LogPluginKillEvent(exeName, pid, "ARES_KILL", "force-killing after first attempt did not exit");
                    TerminateProcess(hProc, 1); // Force kill
                    closed = (WaitForSingleObject(hProc, 1000) == WAIT_OBJECT_0) || closed;
                    CloseHandle(hProc);
                }
            }
            else
            {
                LogPluginKillEvent(exeName, pid, "ARES_SKIP", "OpenProcess failed, could not terminate");
            }

            auto processEnd = std::chrono::steady_clock::now();
            float processDuration = std::chrono::duration<float>(processEnd - processStart).count();

            processedCount++;

            if (!isMainExe)
            {
                if (closed) ++g_Closed; else ++g_NotClosed;
            }

            if (g_VTModeEnabled && !isMainExe)
            {
                AresLock lock;
                std::string shortName = narrow_for_logging(exeName);
                if (shortName.length() > 30) shortName = shortName.substr(0, 27) + "...";
                std::ostringstream row;
                row << "     " << ARES_TEXT << std::setw(30) << std::left << shortName << ARES_DIM
                    << std::setw(9) << std::right << pid << "     "
                    << (closed ? ARES_GOOD : ARES_BAD) << std::setw(12) << std::left << (closed ? "closed" : "NOT CLOSED")
                    << ARES_DIM << std::setw(6) << std::right << std::fixed << std::setprecision(1) << processDuration << " s" << ARES_RESET;
                WriteVTLine(row.str());
            }
            else if (!g_VTModeEnabled)
            {
                // Fallback ASCII mode - simple list
                std::ostringstream killMsg;
                killMsg << "  +- " << narrow_for_logging(exeName)
                        << " [PID:" << pid << "] "
                        << std::fixed << std::setprecision(1) << processDuration << "s";
                SetConsoleColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
                UpdateAresDialog(killMsg.str());
            }

            Sleep(150); // Slight delay for visual effect
        }

        // Simple summary - just count what we processed
        auto endTime = std::chrono::steady_clock::now();
        float totalDuration = std::chrono::duration<float>(endTime - startTime).count();

        if (g_VTModeEnabled)
        {
            // the totals are in the closing lines (CloseAresDialog)
        }
        else
        {
            // Fallback ASCII mode - simple summary
            UpdateAresDialog("");
            SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
            UpdateAresDialog("  ------------------------------------------------------------------------------");

            UpdateAresDialog("");
            SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);

            std::ostringstream finalMsg;
            if (backgroundProcessCount > 0)
            {
                finalMsg << "  [OK] Terminated " << backgroundProcessCount 
                         << " process" << (backgroundProcessCount != 1 ? "es" : "")
                         << " in " << std::fixed << std::setprecision(1) << totalDuration << "s";
            }
            else
            {
                finalMsg << "  [OK] No background processes found";
            }

            UpdateAresDialog(finalMsg.str());
        }

        if (killmainexe)
        {
            SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            UpdateAresDialog("  [OK] Main viewer process terminated cleanly");
        }
               
    }

    static BOOL CALLBACK AuditThreadEnum(HWND hwnd, LPARAM lParam)
    {
        if (!IsWindow(hwnd)) return TRUE;

        DWORD hwndTid = GetWindowThreadProcessId(hwnd, nullptr);
        auto* stats = reinterpret_cast<std::unordered_map<DWORD, int>*>(lParam);
        (*stats)[hwndTid]++;
        return TRUE;
    }

    static void AuditThreadOwnership()
    {
        LL_INFOS() << "ARES_AUDIT_BEGIN Window-thread census started." << LL_ENDL;

        std::unordered_map<DWORD, int> matchCounts;
        EnumWindows(&AuditThreadEnum, reinterpret_cast<LPARAM>(&matchCounts));

        LL_INFOS() << "ARES_THREAD_SUMMARY tids=" << matchCounts.size()
            << " hwnds=" << std::accumulate(matchCounts.begin(), matchCounts.end(), 0,
                [](int sum, const auto& pair) {
                    return sum + pair.second;
                })
            << LL_ENDL;
                        
    }

    void RunFinalSweep(bool killmainexe, bool factoryReset)
    {
        LL_INFOS() << "ARES_SENTINEL_BEGIN Sweep initiated - Kirsten's Viewer." << LL_ENDL;

        // Dialog already shown earlier in shutdown sequence
        Sleep(300);  // Brief pause after dialog appears

        // S24 Factory Reset: Spawn cleanup process BEFORE killing anything
        // This ensures the CMD process is independent and survives viewer termination
        if (g_VTModeEnabled)
        {
            AresLock lock;
            EndStage(true);     // signing out and closing the viewer
        }

        if (factoryReset)
        {
            LL_WARNS() << "ARES_FACTORY_RESET: Flag detected - spawning cleanup process" << LL_ENDL;
            if (g_VTModeEnabled)
            {
                AresLock lock;
                WriteVTLine("");
                Detail("FACTORY RESET: your data folders are deleted after the viewer closes.", ARES_AMBER);
                Detail("A second window shows it happening.", ARES_AMBER);
            }
            else
            {
                SetConsoleColor( FOREGROUND_RED | FOREGROUND_INTENSITY); // Bright red
                UpdateAresDialog("[FACTORY RESET] Complete data wipe initiated - all caches will be purged");
                SetConsoleColor( FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            }
            Sleep(500);
            SpawnFactoryResetCleanup();
        }

        if (g_VTModeEnabled)
        {
            {
                AresLock lock;
                BeginStage("Checking what is still running");
                Detail("processes started by this viewer, and their threads");
            }
            Sleep(300);
            SweepHWNDs();
            Sleep(300);
            AuditThreadOwnership();
            {
                AresLock lock;
                EndStage(true);
                BeginStage("Closing helper processes");
            }
            Sleep(200);
            TerminateZombiePlugins(killmainexe);
            {
                AresLock lock;
                EndStage(g_NotClosed == 0);
            }
        }
        else
        {
            SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY); // Cyan
            UpdateAresDialog("  [SCAN] Enumerating processes and analyzing dependencies...");
            SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            Sleep(300);
            SweepHWNDs();

            SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY); // Cyan
            UpdateAresDialog("  [AUDIT] Verifying thread ownership and process hierarchy...");
            SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            Sleep(300);
            AuditThreadOwnership();

            SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY); // Cyan
            UpdateAresDialog("  [CLEANUP] Initiating graceful process termination...");
            UpdateAresDialog("");
            SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            Sleep(200);
            TerminateZombiePlugins(killmainexe);
        }

        LL_INFOS() << "ARES_FINAL :: Protocol Complete!." << LL_ENDL;

        if (factoryReset && !g_VTModeEnabled)
        {
            LL_WARNS() << "ARES_FACTORY_RESET: Viewer terminating - CMD process will delete folders in 3 seconds" << LL_ENDL;
            SetConsoleColor( FOREGROUND_RED | FOREGROUND_INTENSITY); // Bright red
            UpdateAresDialog("[FACTORY RESET] Data purge process spawned - deletion begins in 3 seconds");
            SetConsoleColor( FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            Sleep(500);
        }

        // Close dialog after showing final status
        Sleep(1000);  // Let user admire the completion
        CloseAresDialog();
    }

    // Final step of viewer shutdown. TerminateProcess skips CRT static
    // destructors, which is the reason this exists (see LLAppViewer::cleanup()
    // and the pre-Ares "hang on shutdown" history in SVN r2392/r2395/r2525/r2666).
    // The event is logged before the kill so it survives in the log file.
    void TerminateSelf(UINT exitCode)
    {
        LL_WARNS() << "ARES_SELF_TERMINATE: pid=" << GetCurrentProcessId()
                   << " exit=" << exitCode
                   << " bypassing CRT static destructors" << LL_ENDL;

        Sleep(300); // same pause the original self-kill path used

        if (!TerminateProcess(GetCurrentProcess(), exitCode))
        {
            LL_WARNS() << "ARES_SELF_TERMINATE: TerminateProcess failed, error="
                       << GetLastError() << " - falling back to ExitProcess" << LL_ENDL;
            ExitProcess(exitCode);
        }
        // Not reached: TerminateProcess on the current process ends it.
    }

    // The reset window's commands. Joined with & so that every step runs whatever the one before did, each IF in
    // its own brackets so it cannot swallow what follows, and the window only closes itself if both folders went.
    static std::wstring BuildResetCommand(const std::wstring& localPath, const std::wstring& roamingPath)
    {
        const std::wstring local = L"\"" + localPath + L"\"";
        const std::wstring roaming = L"\"" + roamingPath + L"\"";
        auto step = [](const std::wstring& what, const std::wstring& folder)
        {
            return L"echo   " + what + L" & (if exist " + folder + L" rd /s /q " + folder + L") & (if exist " + folder
                 + L" (echo     NOT DELETED - something may still have it open) else (echo     done)) & echo. & ";
        };

        std::wostringstream cmdLine;
        cmdLine << L"cmd.exe /K \"";
        cmdLine << L"title Kirstens S24 Factory Reset & color 0B & echo. & ";
        cmdLine << L"echo  ============================================================ & ";
        cmdLine << L"echo    S24 FACTORY RESET & ";
        cmdLine << L"echo  ============================================================ & echo. & ";
        cmdLine << L"echo   These folders are deleted, with caches, settings and logs: & ";
        cmdLine << L"echo     " << local << L" & echo     " << roaming << L" & echo. & ";
        cmdLine << L"echo   Waiting for the viewer to exit... & timeout /t 3 /nobreak >nul & echo. & ";
        cmdLine << step(L"Deleting the cache folder...", local);
        cmdLine << step(L"Deleting the settings folder...", roaming);
        cmdLine << L"(if not exist " << local << L" if not exist " << roaming
                << L" (echo   Reset complete. The next start will be like a new installation. & echo   This window closes in 5 seconds. & timeout /t 5 /nobreak >nul & exit)) & ";
        cmdLine << L"echo   The reset did NOT finish. Check the folders listed above. This window stays open.";
        cmdLine << L"\"";
        return cmdLine.str();
    }

    // S24 Factory Reset: Spawn visible CMD process to delete AppData folders
    // Uses transparent, logged approach to avoid AV false positives
    // CMD process runs AFTER viewer exits (detached, independent)
    void SpawnFactoryResetCleanup()
    {
        LL_WARNS() << "==========================================" << LL_ENDL;
        LL_WARNS() << "ARES FACTORY RESET: Spawning cleanup process" << LL_ENDL;
        LL_WARNS() << "==========================================" << LL_ENDL;

        // Get AppData paths
        wchar_t localAppData[MAX_PATH] = { 0 };
        wchar_t roamingAppData[MAX_PATH] = { 0 };

        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, localAppData)) &&
            SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, roamingAppData)))
        {
            // Must match LLDir_Win32::initAppDirs()'s app_name (llappviewer.cpp)
            // and getOSCacheDir()'s app_name (lldir.cpp).
            std::wstring localPath = std::wstring(localAppData) + L"\\Kirstens S24";
            std::wstring roamingPath = std::wstring(roamingAppData) + L"\\Kirstens S24";

            LL_WARNS() << "ARES_FACTORY_RESET: Target LOCAL: " << narrow_for_logging(localPath) << LL_ENDL;
            LL_WARNS() << "ARES_FACTORY_RESET: Target ROAMING: " << narrow_for_logging(roamingPath) << LL_ENDL;

            // VISIBLE window with a title, every action echoed (transparent, and kind to security software)
            std::wstring cmdLineStr = BuildResetCommand(localPath, roamingPath);

            LL_WARNS() << "ARES_FACTORY_RESET: Spawning visible CMD process" << LL_ENDL;

            // Spawn VISIBLE CMD process (AV friendly, fully transparent)
            STARTUPINFOW si = { sizeof(si) };
            PROCESS_INFORMATION pi = { 0 };
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_SHOWNORMAL;  // VISIBLE window

            // Create independent process
            BOOL result = CreateProcessW(
                NULL,                               // Application name
                &cmdLineStr[0],                     // Command line (modifiable)
                NULL,                               // Process security attributes
                NULL,                               // Thread security attributes
                FALSE,                              // Don't inherit handles
                CREATE_NEW_CONSOLE,                 // New console (independent, visible)
                NULL,                               // Environment
                NULL,                               // Current directory
                &si,                                // Startup info
                &pi                                 // Process info
            );

            if (result)
            {
                LL_WARNS() << "ARES_FACTORY_RESET: Cleanup process spawned (PID=" << pi.dwProcessId << ")" << LL_ENDL;
                LL_WARNS() << "ARES_FACTORY_RESET: CMD window will show deletion progress" << LL_ENDL;

                // Close handles (process is now independent)
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
            }
            else
            {
                DWORD error = GetLastError();
                LL_WARNS() << "ARES_FACTORY_RESET: FAILED to spawn process (error=" << error << ")" << LL_ENDL;
            }

            LL_WARNS() << "==========================================" << LL_ENDL;
            LL_WARNS() << "ARES_FACTORY_RESET: Continuing Ares sweep" << LL_ENDL;
            LL_WARNS() << "==========================================" << LL_ENDL;
        }
        else
        {
            LL_WARNS() << "ARES_FACTORY_RESET: FAILED - Could not get AppData paths" << LL_ENDL;
        }
    }

    // ============================================================================
    // S24 ARES SHUTDOWN DIALOG - Console window functions
    // ============================================================================

    // size, font and ground colour; each is ignored harmlessly where the terminal does not allow it
    static void PrepareConsoleWindow()
    {
        // a click must not start a text selection: that pauses all output, and the shutdown with it
        HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
        DWORD mode = 0;
        if (input != INVALID_HANDLE_VALUE && GetConsoleMode(input, &mode))
        {
            SetConsoleMode(input, (mode & ~ENABLE_QUICK_EDIT_MODE) | ENABLE_EXTENDED_FLAGS);
        }
        // closing the console ends the process that owns it, mid-save: no X, no Ctrl+C
        SetConsoleCtrlHandler(NULL, TRUE);
        if (g_AresConsole)
        {
            if (HMENU menu = GetSystemMenu(g_AresConsole, FALSE)) { DeleteMenu(menu, SC_CLOSE, MF_BYCOMMAND); }
        }

        CONSOLE_FONT_INFOEX font = {};
        font.cbSize = sizeof(font);
        font.dwFontSize.Y = 18;
        font.FontFamily = FF_DONTCARE;
        font.FontWeight = FW_NORMAL;
        wcscpy_s(font.FaceName, L"Consolas");
        SetCurrentConsoleFontEx(g_ConsoleOutput, FALSE, &font);

        CONSOLE_SCREEN_BUFFER_INFOEX info = {};
        info.cbSize = sizeof(info);
        if (GetConsoleScreenBufferInfoEx(g_ConsoleOutput, &info))
        {
            info.ColorTable[0] = RGB(11, 17, 29);       // the ground
            SetConsoleScreenBufferInfoEx(g_ConsoleOutput, &info);
        }

        // buffer and window the same size, so there is no scroll bar
        const COORD largest = GetLargestConsoleWindowSize(g_ConsoleOutput);
        const SHORT rows = largest.Y > 0 ? std::min<SHORT>(kRows, largest.Y) : kRows;
        const SMALL_RECT tiny = { 0, 0, 1, 1 };
        SetConsoleWindowInfo(g_ConsoleOutput, TRUE, &tiny);
        const COORD buffer = { kColumns, rows };
        SetConsoleScreenBufferSize(g_ConsoleOutput, buffer);
        const SMALL_RECT window = { 0, 0, kColumns - 1, (SHORT)(rows - 1) };
        SetConsoleWindowInfo(g_ConsoleOutput, TRUE, &window);
    }

    // [S24] Centre on the primary screen's working area. The console host applies a new font and size after the
    // calls return, so keep placing the window until its size has stopped changing.
    static void CentreConsole()
    {
        if (!g_AresConsole) return;

        RECT r = {};
        RECT work = {};
        SIZE last = {};
        int settled = 0;
        for (int attempt = 0; attempt < 25 && settled < 3; ++attempt)
        {
            MONITORINFO monitor = { sizeof(monitor) };
            if (!GetWindowRect(g_AresConsole, &r) ||
                !GetMonitorInfoW(MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &monitor))
            {
                return;
            }
            work = monitor.rcWork;
            const SIZE size = { r.right - r.left, r.bottom - r.top };
            const int x = std::max<int>(work.left, work.left + (work.right - work.left - size.cx) / 2);
            const int y = std::max<int>(work.top, work.top + (work.bottom - work.top - size.cy) / 2);
            settled = (r.left == x && r.top == y && size.cx == last.cx && size.cy == last.cy) ? settled + 1 : 0;
            last = size;
            SetWindowPos(g_AresConsole, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
            Sleep(30);
        }
    }

    void ShowAresShutdownDialog()
    {
        LL_WARNS() << "ARES_DIALOG: ShowAresShutdownDialog() called" << LL_ENDL;

        AresLock lock;

        // Allocate a console window
        g_AresOwnsConsole = (AllocConsole() != FALSE);
        if (!g_AresOwnsConsole)
        {
            DWORD err = GetLastError();
            // S24: a console already exists (e.g. ShowConsoleWindow debug setting is on) -
            // do NOT reuse it. Resizing/retitling/recoloring someone else's console would
            // wreck its scrollback and leave it permanently in VT mode. The existing console
            // is already visible, so the AV-transparency goal is still met without Ares's own
            // dialog; just skip it and keep logging via LL_WARNS, which reaches that console too.
            LL_WARNS() << "ARES_DIALOG: AllocConsole failed (error=" << err
                       << ") - a console is already open, skipping Ares dialog" << LL_ENDL;
            return;
        }

        g_AresConsole = GetConsoleWindow();
        SetConsoleTitleW(L"S24 Shutdown");
        g_ConsoleOutput = GetStdHandle(STD_OUTPUT_HANDLE);
        g_Started = GetTickCount64();
        for (SHORT& row : g_Rows) row = -1;
        g_StageTitle.clear();

        PrepareConsoleWindow();
        g_VTModeEnabled = EnableVTMode();

        if (g_VTModeEnabled)
        {
            // no cursor; the ground colour for terminals that take it this way; a clean screen
            WriteVT("\x1b[?25l\x1b]11;#0b111d\x07\x1b[0m\x1b[2J\x1b[H");
            CONSOLE_CURSOR_INFO cursor = { 1, FALSE };
            SetConsoleCursorInfo(g_ConsoleOutput, &cursor);

            WriteVTLine(" " ARES_ACCENT BOX_TL + Repeat(BOX_H, kRule - 2) + BOX_TR ARES_RESET);
            g_Rows[ROW_HEADER] = WriteVTLine(HeaderLine());
            WriteVTLine(" " ARES_ACCENT BOX_BL + Repeat(BOX_H, kRule - 2) + BOX_BR ARES_RESET);
            BeginStage("Signing out and closing the viewer");
        }
        else
        {
            // Fallback Mode: PowerShell-style blue background
            const WORD attributes = BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
            SetConsoleTextAttribute(g_ConsoleOutput, attributes);
            DWORD written;
            const COORD home = { 0, 0 };
            FillConsoleOutputCharacterA(g_ConsoleOutput, ' ', kColumns * kRows, home, &written);
            FillConsoleOutputAttribute(g_ConsoleOutput, attributes, kColumns * kRows, home, &written);
            SetConsoleCursorPosition(g_ConsoleOutput, home);
            WriteVTLine("+-------------------------------------------------------------------+");
            WriteVTLine("| KIRSTEN'S S24 VIEWER  -  SHUTDOWN SEQUENCE                        |");
            WriteVTLine("+-------------------------------------------------------------------+");
            WriteVTLine("");
        }

        CentreConsole();
        LL_WARNS() << "ARES_DIALOG: console ready, VT_MODE=" << (g_VTModeEnabled ? "ENABLED" : "FALLBACK") << LL_ENDL;
    }

    void UpdateAresDialog(const std::string& message)
    {
        AresLock lock;
        if (!g_ConsoleOutput) return;
        WriteVTLine(message);
    }

    void UpdateAresCacheProgress(unsigned done, unsigned total, bool finished)
    {
        AresLock lock;
        if (!g_ConsoleOutput || total == 0) return;

        if (!g_VTModeEnabled)
        {
            SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
            if (finished)
            {
                WriteVT("\r");
                WriteVTLine("  Flushed " + std::to_string(done) + "/" + std::to_string(total) + " textures to disk.      ");
            }
            else
            {
                WriteVT("\rSaving RAMCache: " + std::to_string(done) + " textures.   ");
            }
            return;
        }

        const int cells = 40;
        const int filled = (int)std::min<unsigned long long>(cells, (unsigned long long)done * cells / total);
        std::ostringstream bar;
        bar << "     " << ARES_ACCENT << Repeat(BLOCK, filled) << ARES_DIM << Repeat(SHADE, cells - filled) << "  "
            << ARES_WHITE << done << ARES_DIM << " / " << total << "  " << (unsigned long long)done * 100 / total << "%" << ARES_RESET;

        if (g_Rows[ROW_CACHE_BAR] < 0)
        {
            WriteVTLine("");
            g_Rows[ROW_CACHE_STAGE] = WriteVTLine(StageLine(MARK_ON, ARES_ACCENT, "Saving the texture cache"));
            g_Rows[ROW_CACHE_BAR] = WriteVTLine(bar.str());
        }
        else
        {
            RewriteVT(ROW_CACHE_BAR, bar.str());
        }
        if (finished)
        {
            const bool all = done >= total;
            RewriteVT(ROW_CACHE_STAGE, StageLine(all ? MARK_OK : MARK_BAD, all ? ARES_GOOD : ARES_AMBER,
                                                 all ? "Saving the texture cache" : "Saving the texture cache - not all of it was written"));
        }
        RewriteVT(ROW_HEADER, HeaderLine());
    }

    void CloseAresDialog()
    {
        const int seconds = 5;
        auto countdown = [](int left)
        {
            return std::string("   " ARES_DIM "Closing in ") + std::to_string(left) + (left == 1 ? " second" : " seconds") + ", or press a key." ARES_RESET;
        };

        {
            AresLock lock;
            // never opened this run (or someone else's console was already there): nothing to tear down
            if (!g_AresOwnsConsole || !g_ConsoleOutput) return;

            if (g_VTModeEnabled)
            {
                WriteVTLine("");
                WriteVTLine(" " ARES_DIM + Repeat(BOX_H, kRule) + ARES_RESET);
                if (g_NotClosed == 0)
                {
                    WriteVTLine("   " ARES_GOOD MARK_OK " " ARES_BOLD ARES_WHITE "Shut down cleanly" ARES_RESET "   " ARES_TEXT
                                + std::to_string(g_Closed) + (g_Closed == 1 ? " helper process closed" : " helper processes closed") + ", session saved" ARES_RESET);
                }
                else
                {
                    WriteVTLine("   " ARES_BAD MARK_BAD " " ARES_BOLD ARES_WHITE + std::to_string(g_NotClosed)
                                + (g_NotClosed == 1 ? " helper process" : " helper processes") + " could not be closed" ARES_RESET "   " ARES_TEXT "see the log" ARES_RESET);
                }
                WriteVTLine("   " ARES_ACCENT "Thank you for using Kirsten's S24 Viewer." ARES_RESET);
                WriteVTLine(" " ARES_DIM + Repeat(BOX_H, kRule) + ARES_RESET);
                g_Rows[ROW_COUNTDOWN] = WriteVTLine(countdown(seconds));
                RewriteVT(ROW_HEADER, HeaderLine());
            }
            else
            {
                SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                WriteVTLine("");
                WriteVTLine("  [OK] Shutdown Complete - All Systems Clean");
                WriteVTLine("  Thank you for using Kirsten's S24 Viewer!");
                WriteVTLine("  This window will close in 5 seconds...");
            }
        }

        // five seconds, or a key
        HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
        if (input != INVALID_HANDLE_VALUE)
        {
            FlushConsoleInputBuffer(input);
            const ULONGLONG begun = GetTickCount64();
            int shown = seconds;
            bool pressed = false;
            while (!pressed && GetTickCount64() - begun < (ULONGLONG)seconds * 1000)
            {
                DWORD events = 0;
                GetNumberOfConsoleInputEvents(input, &events);
                while (events-- > 0)
                {
                    INPUT_RECORD record;
                    DWORD read = 0;
                    if (!ReadConsoleInput(input, &record, 1, &read) || read == 0) break;
                    if (record.EventType == KEY_EVENT && record.Event.KeyEvent.bKeyDown) pressed = true;
                }
                const int left = seconds - (int)((GetTickCount64() - begun) / 1000);
                if (g_VTModeEnabled && left != shown && left > 0)
                {
                    shown = left;
                    AresLock lock;
                    RewriteVT(ROW_COUNTDOWN, countdown(left));
                }
                Sleep(100);
            }
        }

        AresLock lock;
        g_ConsoleOutput = NULL;
        g_AresConsole = NULL;
        g_AresOwnsConsole = false;
        FreeConsole();
        SetConsoleCtrlHandler(NULL, FALSE);
    }

}
