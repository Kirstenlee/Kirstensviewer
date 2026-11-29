/**
 * @file kvreport.h
 * @brief S24 restyle grounds for Report Abuse and Choose Resident, drawn behind the classic controls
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

#ifndef LL_KVREPORT_H
#define LL_KVREPORT_H

#include "llview.h"

// A restyle only. This view is the first child of the Report Abuse floater, so it draws behind every classic control:
// the window ground and the shapes of the buttons, fields and combo box, taken from where those controls are.
// It adds nothing to the window and takes no input; the floater (LLFloaterReporter) is unchanged.
class KVReportGround : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;

protected:
    friend class LLUICtrlFactory;
    KVReportGround(const Params& p);
};

// The same for Choose Resident (LLFloaterAvatarPicker): the tabs, buttons, name box and list outlines.
class KVPickerGround : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;

protected:
    friend class LLUICtrlFactory;
    KVPickerGround(const Params& p);
};

#endif  // LL_KVREPORT_H
