/**
 * @file DXShaderProfile.cpp
 * @brief DXShaderProgram GPU timing and usage statistics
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
 *
 * Portions of this file derive from llglslshader.cpp of the Second Life Viewer and remain
 * under the license below; everything else in this file is under the MIT
 * license above.
 *
 * $LicenseInfo:firstyear=2005&license=viewerlgpl$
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

#include "linden_common.h"

#include "DXShaderProgram.h"

// +--------------------------------------------------------------------------+
// | DXShaderProfile - GPU timing and usage statistics of a DXShaderProgram   |
// |                                                                          |
// | Origin tags:  [LL]  Linden logic or structure retained                   |
// |               [S24] S24-written, incl. DX versions of Linden functions   |
// | Sections:     STATE | RUN | QUERIES | STATISTICS                         |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | STATE - run flag and totals                                              |
// +--------------------------------------------------------------------------+

// [LL] true between initProfile() and finishProfile()
bool DXShaderProgram::sProfileEnabled = false;

// [LL] totals over the current profile run
U64 DXShaderProgram::sTotalTimeElapsed = 0;
U32 DXShaderProgram::sTotalTrianglesDrawn = 0;
U64 DXShaderProgram::sTotalSamplesDrawn = 0;
U32 DXShaderProgram::sTotalBinds = 0;

// [LL] default argument of finishProfile(). Static because a temporary cannot be unwound inside __try.
boost::json::value DXShaderProgram::sDefaultStats;

// +--------------------------------------------------------------------------+
// | RUN - start and report                                                   |
// +--------------------------------------------------------------------------+

// [LL] orders programs by time spent
struct DXShaderProgramCompareTimeElapsed
{
	bool operator()(const DXShaderProgram* const& lhs, const DXShaderProgram* const& rhs)
	{
		return lhs->mTimeElapsed < rhs->mTimeElapsed;
	}
};

// [LL] starts a run and zeroes every program
void DXShaderProgram::initProfile()
{
	sProfileEnabled = true;
	sTotalTimeElapsed = 0;
	sTotalTrianglesDrawn = 0;
	sTotalSamplesDrawn = 0;
	sTotalBinds = 0;

	for (auto ptr : sInstances)
	{
		ptr->clearStats();
	}
}

// [LL] ends the run, logs it and fills `statsv`
void DXShaderProgram::finishProfile(boost::json::value& statsv)
{
	sProfileEnabled = false;

	if (!statsv.is_null())
	{
		std::vector<DXShaderProgram*> sorted(sInstances.begin(), sInstances.end());
		std::sort(sorted.begin(), sorted.end(), DXShaderProgramCompareTimeElapsed());

		auto& stats = statsv.as_object();
		auto shadersit = stats.emplace("shaders", boost::json::array_kind).first;
		auto& shaders = shadersit->value().as_array();
		bool unbound = false;
		for (auto ptr : sorted)
		{
			if (ptr->mBinds == 0)
			{
				unbound = true;
			}
			else
			{
				auto& shaderit = shaders.emplace_back(boost::json::object_kind);
				ptr->dumpStats(shaderit.as_object());
			}
		}

		constexpr float mega = 1'000'000.f;
		float totalTimeMs = sTotalTimeElapsed / mega;
		LL_INFOS() << "-----------------------------------" << LL_ENDL;
		LL_INFOS() << "Total rendering time: " << llformat("%.4f ms", totalTimeMs) << LL_ENDL;
		LL_INFOS() << "Total samples drawn: " << llformat("%.4f million", sTotalSamplesDrawn / mega) << LL_ENDL;
		LL_INFOS() << "Total triangles drawn: " << llformat("%.3f million", sTotalTrianglesDrawn / mega) << LL_ENDL;
		LL_INFOS() << "-----------------------------------" << LL_ENDL;
		auto totalsit = stats.emplace("totals", boost::json::object_kind).first;
		auto& totals = totalsit->value().as_object();
		totals.emplace("time", totalTimeMs / 1000.0);
		totals.emplace("binds", sTotalBinds);
		totals.emplace("samples", sTotalSamplesDrawn);
		totals.emplace("triangles", sTotalTrianglesDrawn);

		auto unusedit = stats.emplace("unused", boost::json::array_kind).first;
		auto& unused = unusedit->value().as_array();
		if (unbound)
		{
			LL_INFOS() << "The following shaders were unused: " << LL_ENDL;
			for (auto ptr : sorted)
			{
				if (ptr->mBinds == 0)
				{
					LL_INFOS() << ptr->mName << LL_ENDL;
					unused.emplace_back(ptr->mName);
				}
			}
		}
	}
}

// +--------------------------------------------------------------------------+
// | QUERIES - D3D11 query objects                                            |
// +--------------------------------------------------------------------------+

// [S24] releases the queries
void DXShaderProgram::DXProfileQueries::reset()
{
	if (disjoint)       { disjoint->Release();       disjoint = nullptr; }
	if (timestampBegin) { timestampBegin->Release(); timestampBegin = nullptr; }
	if (timestampEnd)   { timestampEnd->Release();   timestampEnd = nullptr; }
	if (occlusion)       { occlusion->Release();       occlusion = nullptr; }
	if (pipelineStats)   { pipelineStats->Release();   pipelineStats = nullptr; }
}

// [S24] begins timing; `for_runtime` records time only
void DXShaderProgram::placeProfileQuery(bool for_runtime)
{
	if (sProfileEnabled || for_runtime)
	{
		ID3D11Device* device = gDXDevice.getDevice();
		ID3D11DeviceContext* context = gDXDevice.getContext();
		if (!device || !context)
		{
			return;
		}

		// A disjoint query brackets two timestamps. IAPrimitives counts the triangles.
		if (!mDXProfileQueries.disjoint)
		{
			D3D11_QUERY_DESC qd = {};
			qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
			device->CreateQuery(&qd, &mDXProfileQueries.disjoint);
			qd.Query = D3D11_QUERY_TIMESTAMP;
			device->CreateQuery(&qd, &mDXProfileQueries.timestampBegin);
			device->CreateQuery(&qd, &mDXProfileQueries.timestampEnd);
			if (!for_runtime)
			{
				qd.Query = D3D11_QUERY_OCCLUSION;
				device->CreateQuery(&qd, &mDXProfileQueries.occlusion);
				qd.Query = D3D11_QUERY_PIPELINE_STATISTICS;
				device->CreateQuery(&qd, &mDXProfileQueries.pipelineStats);
			}
		}

		if (!mDXProfileQueries.disjoint || !mDXProfileQueries.timestampBegin)
		{
			return;
		}

		context->Begin(mDXProfileQueries.disjoint);
		context->End(mDXProfileQueries.timestampBegin);

		if (!for_runtime && mDXProfileQueries.occlusion && mDXProfileQueries.pipelineStats)
		{
			context->Begin(mDXProfileQueries.occlusion);
			context->Begin(mDXProfileQueries.pipelineStats);
		}
	}
}

// [S24] ends timing and collects; false while the result is pending
bool DXShaderProgram::readProfileQuery(bool for_runtime, bool force_read)
{
	if ((sProfileEnabled || for_runtime) && mDXProfileQueries.disjoint)
	{
		ID3D11DeviceContext* context = gDXDevice.getContext();
		if (!context)
		{
			return false;
		}

		if (!mProfilePending)
		{
			context->End(mDXProfileQueries.timestampEnd);
			if (!for_runtime && mDXProfileQueries.occlusion && mDXProfileQueries.pipelineStats)
			{
				context->End(mDXProfileQueries.occlusion);
				context->End(mDXProfileQueries.pipelineStats);
			}
			context->End(mDXProfileQueries.disjoint);
			mProfilePending = for_runtime;
		}

		// Poll without flushing unless the caller insists on a result now.
		UINT flags = force_read ? 0 : D3D11_ASYNC_GETDATA_DONOTFLUSH;
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint_data = {};
		HRESULT hr = context->GetData(mDXProfileQueries.disjoint, &disjoint_data, sizeof(disjoint_data), flags);
		if (hr != S_OK)
		{
			if (!force_read)
			{
				return false;
			}
			// Bounded, so a lost device or a query that never ended cannot hang the thread.
			HRESULT force_hr = S_FALSE;
			for (int attempt = 0; attempt < 100000 && force_hr != S_OK; ++attempt)
			{
				force_hr = context->GetData(mDXProfileQueries.disjoint, &disjoint_data, sizeof(disjoint_data), 0);
			}
			if (force_hr != S_OK)
			{
				LL_WARNS("Shader") << "DXShaderProgram profile query: GetData never returned S_OK after 100000 attempts - abandoning this read instead of hanging" << LL_ENDL;
				return false;
			}
		}

		UINT64 t0 = 0, t1 = 0;
		context->GetData(mDXProfileQueries.timestampBegin, &t0, sizeof(t0), 0);
		context->GetData(mDXProfileQueries.timestampEnd, &t1, sizeof(t1), 0);

		mProfilePending = false;

		if (!disjoint_data.Disjoint && disjoint_data.Frequency > 0 && t1 > t0)
		{
			U64 time_elapsed = (U64)(((double)(t1 - t0) / (double)disjoint_data.Frequency) * 1.0e9);
			mTimeElapsed += time_elapsed;

			if (!for_runtime && mDXProfileQueries.occlusion && mDXProfileQueries.pipelineStats)
			{
				UINT64 samples_passed = 0;
				context->GetData(mDXProfileQueries.occlusion, &samples_passed, sizeof(samples_passed), 0);

				D3D11_QUERY_DATA_PIPELINE_STATISTICS stats = {};
				context->GetData(mDXProfileQueries.pipelineStats, &stats, sizeof(stats), 0);

				sTotalTimeElapsed += time_elapsed;

				sTotalSamplesDrawn += samples_passed;
				mSamplesDrawn += samples_passed;

				U32 tri_count = (U32)stats.IAPrimitives;

				mTrianglesDrawn += tri_count;
				sTotalTrianglesDrawn += tri_count;

				sTotalBinds++;
				mBinds++;
			}
		}
	}

	return true;
}

// +--------------------------------------------------------------------------+
// | STATISTICS - per program                                                 |
// +--------------------------------------------------------------------------+

// [LL] zeroes the counters
void DXShaderProgram::clearStats()
{
	mTrianglesDrawn = 0;
	mTimeElapsed = 0;
	mSamplesDrawn = 0;
	mBinds = 0;
}

// [LL] logs this program and adds it to `stats`
void DXShaderProgram::dumpStats(boost::json::object& stats)
{
	stats.emplace("name", mName);
	auto filesit = stats.emplace("files", boost::json::array_kind).first;
	auto& files = filesit->value().as_array();
    LL_INFOS() << "=============================================" << LL_ENDL;
    LL_INFOS() << mName << LL_ENDL;
	for (U32 i = 0; i < mShaderFiles.size(); ++i)
	{
		LL_INFOS() << mShaderFiles[i].first << LL_ENDL;
		files.emplace_back(mShaderFiles[i].first);
	}
    LL_INFOS() << "=============================================" << LL_ENDL;

	constexpr float  mega = 1'000'000.f;
	constexpr double giga = 1'000'000'000.0;
	F32 ms = mTimeElapsed / mega;
	F32 seconds = ms / 1000.f;

	F32 pct_tris = (F32)mTrianglesDrawn / (F32)sTotalTrianglesDrawn * 100.f;
	F32 tris_sec = (F32)(mTrianglesDrawn / mega);
	tris_sec /= seconds;

	F32 pct_samples = (F32)((F64)mSamplesDrawn / (F64)sTotalSamplesDrawn) * 100.f;
	F32 samples_sec = (F32)(mSamplesDrawn / giga);
	samples_sec /= seconds;

	F32 pct_binds = (F32)mBinds / (F32)sTotalBinds * 100.f;

	LL_INFOS() << "Triangles Drawn: " << mTrianglesDrawn << " " << llformat("(%.2f pct of total, %.3f million/sec)", pct_tris, tris_sec) << LL_ENDL;
	LL_INFOS() << "Binds: " << mBinds << " " << llformat("(%.2f pct of total)", pct_binds) << LL_ENDL;
	LL_INFOS() << "SamplesDrawn: " << mSamplesDrawn << " " << llformat("(%.2f pct of total, %.3f billion/sec)", pct_samples, samples_sec) << LL_ENDL;
	LL_INFOS() << "Time Elapsed: " << mTimeElapsed << " " << llformat("(%.2f pct of total, %.5f ms)\n", (F32)((F64)mTimeElapsed / (F64)sTotalTimeElapsed) * 100.f, ms) << LL_ENDL;
	stats.emplace("time", seconds);
	stats.emplace("binds", mBinds);
	stats.emplace("samples", mSamplesDrawn);
	stats.emplace("triangles", mTrianglesDrawn);
}
