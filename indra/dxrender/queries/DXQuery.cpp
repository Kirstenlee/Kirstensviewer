/**
 * @file DXQuery.cpp
 * @brief D3D11 event query used as a GPU fence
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

#include "DXQuery.h"
#include "DXDevice.h"
#include <vector>

namespace
{
    // S24 : retired event queries are kept for reuse instead of being destroyed and created again every frame
    // (an event query can be End()ed again once it is retired). Main thread only, like every caller.
    std::vector<ID3D11Query*> sFreeQueries;
    constexpr size_t MAX_POOLED_QUERIES = 16;
}

ID3D11Query* DXQuery::issue()
{
    ID3D11Query* query = nullptr;
    if (!sFreeQueries.empty())
    {
        query = sFreeQueries.back();
        sFreeQueries.pop_back();
    }
    else
    {
        D3D11_QUERY_DESC desc = {};
        desc.Query = D3D11_QUERY_EVENT;

        HRESULT hr = gDXDevice.getDevice()->CreateQuery(&desc, &query);
        if (FAILED(hr) || !query)
        {
            return nullptr;
        }
    }

    gDXDevice.getContext()->End(query);
    return query;
}

bool DXQuery::isComplete(ID3D11Query* query)
{
    if (!query)
    {
        return false;
    }

    BOOL data = FALSE;
    // 0 flags = non-blocking: returns S_FALSE (not S_OK) while the GPU
    // hasn't reached this query yet, rather than stalling the CPU.
    HRESULT hr = gDXDevice.getContext()->GetData(query, &data, sizeof(data), 0);
    return (hr == S_OK) && (data != FALSE);
}

void DXQuery::release(ID3D11Query* query)
{
    if (!query)
    {
        return;
    }
    if (sFreeQueries.size() < MAX_POOLED_QUERIES && gDXDevice.getDevice())
    {
        sFreeQueries.push_back(query);
    }
    else
    {
        query->Release();
    }
}

void DXQuery::clearPool()
{
    for (ID3D11Query* query : sFreeQueries)
    {
        query->Release();
    }
    sFreeQueries.clear();
}
