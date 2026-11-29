/**
 * @file kvprefskeysdata.cpp
 * @brief The key binding actions S24 Preferences lists, and the groups they fall into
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

#include "llviewerprecompiledheaders.h"
#include "kvlang.h"

#include "kvprefskeysdata.h"

// +--------------------------------------------------------------------------+
// | DATA - the actions that can be bound to keys                             |
// |                                                                          |
// | Each action has a name (as in key_bindings.xml), the words shown for it, |
// | the group by function it is listed under, and which of the old table     |
// | files listed it (they decide which modes show it).                       |
// +--------------------------------------------------------------------------+

namespace kvkeys
{

const Group kGroups[] =
{
    { KVTR_NOOP("Walking and turning"), 0x36D1FF },
    { KVTR_NOOP("Up and down"), 0x4AA3FF },
    { KVTR_NOOP("Running"), 0x33D6C0 },
    { KVTR_NOOP("Fly, sit and stop"), 0x8B7BFF },
    { KVTR_NOOP("Look and zoom"), 0xFFB454 },
    { KVTR_NOOP("Spin and pan"), 0xFF8A4C },
    { KVTR_NOOP("Chat and voice"), 0x4FE3A4 },
    { KVTR_NOOP("Media and interaction"), 0xFF6FB5 },
    { KVTR_NOOP("Editing the avatar"), 0xFF5FB0 },
    { KVTR_NOOP("Flycam"), 0xA77BFF },
    { KVTR_NOOP("Other"), 0x97A3B6 },
};

const Cmd kCmds[] =
{
    { "walk_to", KVTR_NOOP("Walk to"), KVTR_NOOP("Walk to location mouse cursor points to"), 0, 1 },
    { "teleport_to", KVTR_NOOP("Teleport to"), KVTR_NOOP("Teleport to location mouse cursor points to, but not all locations allow direct teleportation so you might be teleported closer to destination instead"), 0, 1 },
    { "push_forward", KVTR_NOOP("Move Forward"), "", 0, 1 },
    { "push_backward", KVTR_NOOP("Move Backward"), "", 0, 1 },
    { "turn_left", KVTR_NOOP("Left"), "", 0, 1 },
    { "turn_right", KVTR_NOOP("Right"), "", 0, 1 },
    { "slide_left", KVTR_NOOP("Strafe Left"), "", 0, 1 },
    { "slide_right", KVTR_NOOP("Strafe Right"), "", 0, 1 },
    { "jump", KVTR_NOOP("Jump/Up"), "", 1, 1 },
    { "push_down", KVTR_NOOP("Down"), "", 1, 1 },
    { "toggle_down", KVTR_NOOP("Toggle Down"), "", 1, 1 },
    { "run_forward", KVTR_NOOP("Run Forward"), "", 2, 1 },
    { "run_backward", KVTR_NOOP("Run Backward"), "", 2, 1 },
    { "run_left", KVTR_NOOP("Run Left"), "", 2, 1 },
    { "run_right", KVTR_NOOP("Run Right"), "", 2, 1 },
    { "toggle_run", KVTR_NOOP("Toggle Run"), "", 2, 1 },
    { "toggle_fly", KVTR_NOOP("Fly/Stop flying"), "", 3, 1 },
    { "toggle_flycam", KVTR_NOOP("Toggle flycam"), KVTR_NOOP("Turn flycam on or off"), 3, 17 },
    { "toggle_sit", KVTR_NOOP("Sit/Stand"), "", 3, 1 },
    { "stop_moving", KVTR_NOOP("Stop Moving"), "", 3, 1 },
    { "freeze_position", KVTR_NOOP("Freeze Position"), KVTR_NOOP("Lock avatar position (server-side, prevents movement)"), 3, 1 },
    { "freeze_animation", KVTR_NOOP("Freeze Animation"), KVTR_NOOP("Freeze all animations (client-side visual only, for screenshots/machinima)"), 3, 1 },
    { "look_up", KVTR_NOOP("Look Up"), "", 4, 2 },
    { "look_down", KVTR_NOOP("Look Down"), "", 4, 2 },
    { "move_forward", KVTR_NOOP("Camera Forward"), "", 4, 2 },
    { "move_backward", KVTR_NOOP("Camera Backward"), "", 4, 2 },
    { "move_forward_fast", KVTR_NOOP("Camera Forward Fast"), "", 4, 2 },
    { "move_backward_fast", KVTR_NOOP("Camera Backward Fast"), "", 4, 2 },
    { "spin_over", KVTR_NOOP("Camera Spin Over"), "", 5, 2 },
    { "spin_under", KVTR_NOOP("Camera Spin Under"), "", 5, 2 },
    { "pan_up", KVTR_NOOP("Camera Pan Up"), "", 5, 2 },
    { "pan_down", KVTR_NOOP("Camera Pan Down"), "", 5, 2 },
    { "pan_left", KVTR_NOOP("Camera Pan Left"), "", 5, 2 },
    { "pan_right", KVTR_NOOP("Camera Pan Right"), "", 5, 2 },
    { "pan_in", KVTR_NOOP("Camera Pan In"), "", 5, 2 },
    { "pan_out", KVTR_NOOP("Camera Pan Out"), "", 5, 2 },
    { "spin_around_ccw", KVTR_NOOP("Counterclockwise"), KVTR_NOOP("Camera spin around counterclockwise"), 5, 2 },
    { "spin_around_cw", KVTR_NOOP("Clockwise"), KVTR_NOOP("Camera spin around clockwise"), 5, 2 },
    { "move_forward_sitting", KVTR_NOOP("Camera Forward Sitting"), "", 4, 2 },
    { "move_backward_sitting", KVTR_NOOP("Camera Backward Sitting"), "", 4, 2 },
    { "spin_over_sitting", KVTR_NOOP("Camera Spin Over Sitting"), "", 5, 2 },
    { "spin_under_sitting", KVTR_NOOP("Camera Spin Under Sitting"), "", 5, 2 },
    { "spin_around_ccw_sitting", KVTR_NOOP("Counterclockwise Sitting"), KVTR_NOOP("Camera spin around counterclockwise sitting"), 5, 2 },
    { "spin_around_cw_sitting", KVTR_NOOP("Clockwise Sitting"), KVTR_NOOP("Camera spin around clockwise sitting"), 5, 2 },
    { "edit_avatar_spin_ccw", KVTR_NOOP("Counterclockwise"), KVTR_NOOP("Camera spin around avatar counterclockwise"), 8, 4 },
    { "edit_avatar_spin_cw", KVTR_NOOP("Clockwise"), KVTR_NOOP("Camera spin around avatar clockwise"), 8, 4 },
    { "edit_avatar_spin_over", KVTR_NOOP("Camera Spin Over"), KVTR_NOOP("Camera spin over avatar"), 8, 4 },
    { "edit_avatar_spin_under", KVTR_NOOP("Camera Spin Under"), KVTR_NOOP("Camera spin under avatar"), 8, 4 },
    { "edit_avatar_move_forward", KVTR_NOOP("Camera Forward"), "", 8, 4 },
    { "edit_avatar_move_backward", KVTR_NOOP("Camera Backward"), "", 8, 4 },
    { "toggle_pause_media", KVTR_NOOP("Play/Pause Media"), "", 7, 8 },
    { "toggle_enable_media", KVTR_NOOP("Play/Stop All Media"), "", 7, 8 },
    { "voice_follow_key", KVTR_NOOP("Voice"), "", 6, 8 },
    { "toggle_voice", KVTR_NOOP("Toggle Voice"), "", 6, 8 },
    { "start_chat", KVTR_NOOP("Start Chat"), "", 6, 8 },
    { "start_gesture", KVTR_NOOP("Start Gesture"), "", 6, 8 },
    { "script_trigger_lbutton", KVTR_NOOP("Interact (Script LMB)"), "", 7, 8 },
    { "flycam_move_forward", KVTR_NOOP("Flycam Forward"), "", 9, 16 },
    { "flycam_move_backward", KVTR_NOOP("Flycam Backward"), "", 9, 16 },
    { "flycam_truck_left", KVTR_NOOP("Flycam Truck Left"), "", 9, 16 },
    { "flycam_truck_right", KVTR_NOOP("Flycam Truck Right"), "", 9, 16 },
    { "flycam_move_up", KVTR_NOOP("Flycam Up"), "", 9, 16 },
    { "flycam_move_down", KVTR_NOOP("Flycam Down"), "", 9, 16 },
    { "flycam_yaw_left", KVTR_NOOP("Flycam Yaw Left"), "", 9, 16 },
    { "flycam_yaw_right", KVTR_NOOP("Flycam Yaw Right"), "", 9, 16 },
    { "flycam_pitch_up", KVTR_NOOP("Flycam Pitch Up"), "", 9, 16 },
    { "flycam_pitch_down", KVTR_NOOP("Flycam Pitch Down"), "", 9, 16 },
    { "flycam_unroll", KVTR_NOOP("Flycam Unroll"), KVTR_NOOP("Reset flycam roll to level"), 9, 16 },
};

const int kGroupCount = (int)(sizeof(kGroups) / sizeof(kGroups[0]));
const int kCmdCount = (int)(sizeof(kCmds) / sizeof(kCmds[0]));

}   // namespace kvkeys
