/**
 * @file kvdebugconsole.h
 * @brief S24 Console - Command-line interface to the viewer operating system
 *
 * Copyright (c) 2025 Kirstenlee Cinquetti (Lee Quick)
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

#ifndef KV_KVDEBUGCONSOLE_H
#define KV_KVDEBUGCONSOLE_H

#include "llfloater.h"
#include "llerrorcontrol.h"
#include "lluuid.h"
#include "v3dmath.h"

class KVConsoleText;
class LLColor4;
class LLLineEditor;

class KVDebugConsole : public LLFloater
{
public:
    KVDebugConsole(LLSD const & key);
    virtual ~KVDebugConsole();

    bool postBuild() override;
    void onClose(bool app_quitting) override;
    void onOpen(const LLSD& key) override;
    void draw() override;  // S24: Override to update persistent beacon each frame

    void onInput(LLUICtrl* ctrl, const LLSD& param);
    void onClickPause();
    void processHelpCommand(const std::string& topic);
    void processListCommand();
    void processUuidCommand(const std::string& uuid_str);
    void processScanCommand(const std::string& args);
    void processBlackboxCommand(const std::string& args);
    void performScanDisplay(F64 max_range);  // S24: Helper for delayed scan after name cache primed
    void processLookatCommand(const std::string& args);
    void processFindCommand(const std::string& args);
    void processTpCommand(const std::string& args);
    void processFlyCommand(const std::string& args);
    void processKrlvCommand(const std::string& args); // KRLV_TOUCHPOINT: see krlv/README.md
    void processGetCommand(const std::string& args);
    void processSetCommand(const std::string& args);
    void processOpenCommand(const std::string& args);
    void processShutdownCommand(const std::string& args);
    void processWhoisCommand(const std::string& args);
    void requestAvatarProfile(const LLUUID& avatar_id);
    void processTopCommand(const std::string& args);

    // S24: Console utility commands (pure console functions, no LL-specific)
    void processCalcCommand(const std::string& expression);
    void processTimeCommand();
    void processUptimeCommand();
    void processVersionCommand();
    void processMotdCommand();
    void processWebCommand(const std::string& url);

    // S24: Calculator expression parser helpers
    F64 parseExpression(const std::string& expr, size_t& pos);
    F64 parseTerm(const std::string& expr, size_t& pos);
    F64 parseFactor(const std::string& expr, size_t& pos);

    // the header buttons (KVConsoleFrame)
    bool isPaused() const { return mPaused; }
    void clearOutput();
    void copyOutput();
    void setAccent(const LLColor4& accent);

    // S24: output of a known kind; other text is coloured by how each line begins (KVConsoleText)
    void printSuccess(const std::string& message);
    void printError(const std::string& message);
    void printWarning(const std::string& message);
    void printInfo(const std::string& message);
    void printNormal(const std::string& message);

private:
    void printQueuedLog();

    KVConsoleText* mOutput;
    bool mPaused;

    static KVDebugConsole* sInstance;
    static LLError::RecorderPtr sRecorder;

    // S24: Delayed scan state (server name cache priming)
    struct PendingScan
    {
        bool active;
        F64 max_range;
        F32 delay_remaining;
    };
    PendingScan mPendingScan;

    // S24: Persistent beacon tracker (coordinate-based, works at unlimited range)
    struct BeaconTarget
    {
        LLUUID uuid;              // Target UUID (for avatar tracking)
        LLVector3d pos_global;    // Global coordinates (like TP uses)
        std::string name;         // Display name
        bool active;              // Is beacon active?
    };
    static BeaconTarget sBeaconTarget;
    static void updateBeacon();   // Called each frame to update beacon position
    static void clearBeacon();    // Remove active beacon

    // S24: Shutdown timer state
    struct ShutdownTimer
    {
        bool active;              // Is shutdown timer running?
        F32 time_remaining;       // Seconds until shutdown
        LLTimer timer;            // Timer for elapsed tracking
    };
    static ShutdownTimer sShutdownTimer;
    static void checkShutdownTimer();  // Called each frame to check timer
};

#endif // KV_KVDEBUGCONSOLE_H
