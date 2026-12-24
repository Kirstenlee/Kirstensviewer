/**
* @file DXRenderMatrix.cpp
* @brief gDX matrix stacks and shader constant sync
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

#include "linden_common.h"

#include "DXRender.h"
#include "DXShaderProgram.h"
#include "DXShaderLibrary.h"
#include "DXDevice.h"
#include "glm/gtc/type_ptr.hpp"

// [S24] DirectXMath for the two hot matrix multiplies in syncMatrices(): faster than GLM here.
#include <DirectXMath.h>
using namespace DirectX;

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// Matrix and UI transform stacks, saved frame matrices, and the upload of matrices and lights to shaders.

// +-------------------------------------------------------------------------+
// | GLOBALS                                                                 |
// +-------------------------------------------------------------------------+

// [LL] Last good matrices, the frame delta between them, and the viewport.
F32 gDXModelView[16];
F32 gDXLastModelView[16];
F32 gDXLastProjection[16];
F32 gDXProjection[16];

glm::mat4 gDXDeltaModelView;
glm::mat4 gDXInverseDeltaModelView;

S32 gDXViewport[4];

// +-------------------------------------------------------------------------+
// | SHADER CONSTANT SYNC                                                    |
// +-------------------------------------------------------------------------+

// [LL] Uploads the eight lights when the shader is behind.
void DXRender::syncLightState()
{
	DXShaderProgram* shader = DXShaderProgram::sCurBoundShaderPtr;

	if (!shader)
	{
		return;
	}

	if (shader->mLightHash != mLightHash)
	{
		shader->mLightHash = mLightHash;

		LLVector4 position[LL_NUM_LIGHT_UNITS];
		LLVector3 direction[LL_NUM_LIGHT_UNITS];
		LLVector4 attenuation[LL_NUM_LIGHT_UNITS];
		LLVector3 diffuse[LL_NUM_LIGHT_UNITS];
		LLVector3 diffuse_b[LL_NUM_LIGHT_UNITS];
		bool      sun_primary[LL_NUM_LIGHT_UNITS];
		LLVector2 size[LL_NUM_LIGHT_UNITS];

		for (U32 i = 0; i < LL_NUM_LIGHT_UNITS; i++)
		{
			DXLightState* light = &mLightState[i];

			position[i] = light->mPosition;
			direction[i] = light->mSpotDirection;
			attenuation[i].set(light->mLinearAtten, light->mQuadraticAtten, light->mSpecular.mV[2], light->mSpecular.mV[3]);
			diffuse[i].set(light->mDiffuse.mV);
			diffuse_b[i].set(light->mDiffuseB.mV);
			sun_primary[i] = light->mSunIsPrimary;
			size[i].set(light->mSize, light->mFalloff);
		}

		shader->uniform4fv(DXShaderLibrary::LIGHT_POSITION, LL_NUM_LIGHT_UNITS, position[0].mV);
		shader->uniform3fv(DXShaderLibrary::LIGHT_DIRECTION, LL_NUM_LIGHT_UNITS, direction[0].mV);
		shader->uniform4fv(DXShaderLibrary::LIGHT_ATTENUATION, LL_NUM_LIGHT_UNITS, attenuation[0].mV);
		shader->uniform2fv(DXShaderLibrary::LIGHT_DEFERRED_ATTENUATION, LL_NUM_LIGHT_UNITS, size[0].mV);
		shader->uniform3fv(DXShaderLibrary::LIGHT_DIFFUSE, LL_NUM_LIGHT_UNITS, diffuse[0].mV);
		shader->uniform3fv(DXShaderLibrary::LIGHT_AMBIENT, 1, mAmbientLightColor.mV);
		shader->uniform1i(DXShaderLibrary::SUN_UP_FACTOR, sun_primary[0] ? 1 : 0);

		if (sClassicMode)
		{
			shader->uniform3fv(DXShaderLibrary::AMBIENT, 1, mAmbientLightColor.mV);
			shader->uniform3fv(DXShaderLibrary::SUNLIGHT_COLOR, 1, diffuse[0].mV);
			shader->uniform3fv(DXShaderLibrary::MOONLIGHT_COLOR, 1, diffuse_b[0].mV);
		}
	}
}

namespace
{
	// [LL] Upper left 3x3 of a column major matrix, for the normal matrix.
	void extractMat3(const glm::mat4& mat, float* out3x3)
	{
		const float* m = glm::value_ptr(mat);
		out3x3[0] = m[0]; out3x3[1] = m[1]; out3x3[2] = m[2];
		out3x3[3] = m[4]; out3x3[4] = m[5]; out3x3[5] = m[6];
		out3x3[6] = m[8]; out3x3[7] = m[9]; out3x3[8] = m[10];
	}
}

// [S24] Uploads matrices and lights to the bound shader, then binds its constants.
void DXRender::syncMatrices()
{
	DXShaderProgram* dx_shader = DXShaderProgram::sCurBoundShaderPtr;
	if (dx_shader)
	{
		DXShader& vs = dx_shader->mDXVertexShader;
		DXShader& ps = dx_shader->mDXPixelShader;

		// [S24] Skip the maths when this shader already has these matrices.
		bool matrices_changed =
			(mMatHash[MM_MODELVIEW] != dx_shader->mMatHash[MM_MODELVIEW]) ||
			(mMatHash[MM_PROJECTION] != dx_shader->mMatHash[MM_PROJECTION]) ||
			(mMatHash[MM_TEXTURE0] != dx_shader->mMatHash[MM_TEXTURE0]);

		if (matrices_changed)
		{
		const glm::mat4& mdv = mMatrix[MM_MODELVIEW][mMatIdx[MM_MODELVIEW]];

		// [S24] Projections are built for clip z in [-w,w]. Remap to D3D [0,w], reversed: near 1, far 0.
		static const glm::mat4 kGLtoDXDepthRemap = []()
		{
			glm::mat4 m(1.0f);
			m[2][2] = -0.5f;
			m[3][2] = 0.5f;
			return m;
		}();
		const glm::mat4& raw_proj = mMatrix[MM_PROJECTION][mMatIdx[MM_PROJECTION]];

		// [S24] Remap and inverse depend on the projection only, so cache them.
		if (mSyncedProjHash != mMatHash[MM_PROJECTION])
		{
		// [S24] DirectXMath on column major data: P * Q is XMMatrixMultiply(Q, P).
		XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(glm::value_ptr(mSyncedProjDX)),
			XMMatrixMultiply(
				XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(glm::value_ptr(raw_proj))),
				XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(glm::value_ptr(kGLtoDXDepthRemap)))));

		// [S24] Inverse of the unremapped matrix: shaders turn depth back into [-1,1] first.
		mSyncedInvProj = glm::inverse(raw_proj);

		mSyncedProjHash = mMatHash[MM_PROJECTION];
		}
		const glm::mat4& proj = mSyncedProjDX;
		const glm::mat4& inv_proj = mSyncedInvProj;

		glm::mat4 mvp;
		XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(glm::value_ptr(mvp)),
			XMMatrixMultiply(
				XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(glm::value_ptr(mdv))),
				XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(glm::value_ptr(proj)))));
		// [S24] Cofactor form of the normal matrix, only if the shader declares it.
		float normal3x3[9];
		const bool wants_normal_matrix = vs.hasWellKnown(DXShader::WK_NORMAL);
		if (wants_normal_matrix)
		{
			const float* m = glm::value_ptr(mdv);
			const glm::vec3 a(m[0], m[1], m[2]), b(m[4], m[5], m[6]), c(m[8], m[9], m[10]);
			const glm::vec3 bc = glm::cross(b, c);
			const float det = glm::dot(a, bc);
			if (std::fabs(det) > 1e-12f)
			{
				const float inv_det = 1.f / det;
				const glm::vec3 ca = glm::cross(c, a) * inv_det;
				const glm::vec3 ab = glm::cross(a, b) * inv_det;
				const glm::vec3 bci = bc * inv_det;
				normal3x3[0] = bci.x; normal3x3[1] = bci.y; normal3x3[2] = bci.z;
				normal3x3[3] = ca.x;  normal3x3[4] = ca.y;  normal3x3[5] = ca.z;
				normal3x3[6] = ab.x;  normal3x3[7] = ab.y;  normal3x3[8] = ab.z;
			}
			else
			{
				extractMat3(glm::transpose(glm::inverse(mdv)), normal3x3);
			}
		}

		vs.setWellKnownMatrix4(DXShader::WK_MODELVIEW, glm::value_ptr(mdv));
		vs.setWellKnownMatrix4(DXShader::WK_MODELVIEW_PROJECTION, glm::value_ptr(mvp));
		vs.setWellKnownMatrix4(DXShader::WK_PROJECTION, glm::value_ptr(proj));
		if (wants_normal_matrix)
		{
			vs.setWellKnownMatrix3(DXShader::WK_NORMAL, normal3x3);
		}
		const glm::mat4& tex_mat0 = mMatrix[MM_TEXTURE0][mMatIdx[MM_TEXTURE0]];
		vs.setWellKnownMatrix4(DXShader::WK_TEXTURE0, glm::value_ptr(tex_mat0));

		vs.setWellKnownMatrix4(DXShader::WK_INV_PROJ, glm::value_ptr(inv_proj));
		ps.setWellKnownMatrix4(DXShader::WK_INV_PROJ, glm::value_ptr(inv_proj));

		dx_shader->mMatHash[MM_MODELVIEW] = mMatHash[MM_MODELVIEW];
		dx_shader->mMatHash[MM_PROJECTION] = mMatHash[MM_PROJECTION];
		dx_shader->mMatHash[MM_TEXTURE0] = mMatHash[MM_TEXTURE0];
		}

		// [S24] Only shaders that declare lighting; check sunrise and sunset if this changes.
		if (dx_shader->mFeatures.hasLighting || dx_shader->mFeatures.calculatesLighting || dx_shader->mFeatures.calculatesAtmospherics)
		{
			syncLightState();
		}

		vs.uploadConstants();

		ID3D11Buffer* cb = vs.getConstantBuffer();
		if (cb)
		{
			gDXDevice.getContext()->VSSetConstantBuffers(vs.getConstantBufferBindPoint(), 1, &cb);
		}

		ps.uploadConstants();
		if (ID3D11Buffer* pcb = ps.getConstantBuffer())
		{
			gDXDevice.getContext()->PSSetConstantBuffers(ps.getConstantBufferBindPoint(), 1, &pcb);
		}
	}
}

// +-------------------------------------------------------------------------+
// | MATRIX STACK                                                            |
// +-------------------------------------------------------------------------+

// [LL] Each matrix change flushes and bumps the mode hash.
void DXRender::translatef(const F32& x, const F32& y, const F32& z)
{
	flush();

	{
		mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] = glm::translate(mMatrix[mMatrixMode][mMatIdx[mMatrixMode]], glm::vec3(x, y, z));
		mMatHash[mMatrixMode]++;
	}
}

// [LL] Scale.
void DXRender::scalef(const F32& x, const F32& y, const F32& z)
{
	flush();

	{
		mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] = glm::scale(mMatrix[mMatrixMode][mMatIdx[mMatrixMode]], glm::vec3(x, y, z));
		mMatHash[mMatrixMode]++;
	}
}

// [LL] Orthographic projection.
void DXRender::ortho(F32 left, F32 right, F32 bottom, F32 top, F32 zNear, F32 zFar)
{
	flush();

	{
		mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] *= glm::ortho(left, right, bottom, top, zNear, zFar);
		mMatHash[mMatrixMode]++;
	}
}

// [LL] Rotate, angle in degrees.
void DXRender::rotatef(const F32& a, const F32& x, const F32& y, const F32& z)
{
	flush();

	{
		mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] = glm::rotate(mMatrix[mMatrixMode][mMatIdx[mMatrixMode]], glm::radians(a), glm::vec3(x, y, z));
		mMatHash[mMatrixMode]++;
	}
}

// [S24] A push at full depth is counted so its pop stays balanced.
void DXRender::pushMatrix()
{
	flush();

	{
		if (mMatIdx[mMatrixMode] < LL_MATRIX_STACK_DEPTH - 1)
		{
			mMatrix[mMatrixMode][mMatIdx[mMatrixMode] + 1] = mMatrix[mMatrixMode][mMatIdx[mMatrixMode]];
			++mMatIdx[mMatrixMode];
		}
		else
		{
			LL_WARNS() << "Matrix stack overflow." << LL_ENDL;
			++mMatOverflow[mMatrixMode];
		}
	}
}

// [LL] Pop.
void DXRender::popMatrix()
{
	flush();

	// [S24] A push that overflowed saved nothing, so its pop restores nothing.
	if (mMatOverflow[mMatrixMode] > 0)
	{
		--mMatOverflow[mMatrixMode];
		return;
	}

	{
		if (mMatIdx[mMatrixMode] > 0)
		{
			--mMatIdx[mMatrixMode];
			mMatHash[mMatrixMode]++;
		}
		else
		{
			LL_WARNS() << "Matrix stack underflow." << LL_ENDL;
		}
	}
}

// [LL] Replace the top matrix.
void DXRender::loadMatrix(const F32* m)
{
	flush();
	{
		mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] = glm::make_mat4((F32*)m);
		mMatHash[mMatrixMode]++;
	}
}

// [LL] Multiply the top matrix.
void DXRender::multMatrix(const F32* m)
{
	flush();
	{
		mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] *= glm::make_mat4(m);
		mMatHash[mMatrixMode]++;
	}
}

// [LL] MM_TEXTURE follows the current texture unit.
void DXRender::matrixMode(eMatrixMode mode)
{
	if (mode == MM_TEXTURE)
	{
		U32 tex_index = gDX.getCurrentTexUnitIndex();
		llassert(tex_index <= 3);
		mode = eMatrixMode(MM_TEXTURE0 + tex_index);
		if (mode > MM_TEXTURE3)
		{
			LL_WARNS_ONCE() << "Attempted to assign matrix mode out of bounds: " << mode << LL_ENDL;
			mode = MM_TEXTURE0;
		}
	}

	mMatrixMode = mode;
}

// [LL] Reports any texture matrix as MM_TEXTURE.
DXRender::eMatrixMode DXRender::getMatrixMode()
{
	if (mMatrixMode >= MM_TEXTURE0 && mMatrixMode <= MM_TEXTURE3)
	{ //always return MM_TEXTURE if current matrix mode points at any texture matrix
		return MM_TEXTURE;
	}

	return mMatrixMode;
}

// [LL] Reset the top matrix.
void DXRender::loadIdentity()
{
	flush();

	{
		llassert_always(mMatrixMode < NUM_MATRIX_MODES);

		mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] = glm::identity<glm::mat4>();
		mMatHash[mMatrixMode]++;
	}
}

// [LL] Top of the modelview stack.
const glm::mat4& DXRender::getModelviewMatrix()
{
	return mMatrix[MM_MODELVIEW][mMatIdx[MM_MODELVIEW]];
}

// [LL] Top of the projection stack.
const glm::mat4& DXRender::getProjectionMatrix()
{
	return mMatrix[MM_PROJECTION][mMatIdx[MM_PROJECTION]];
}

// +-------------------------------------------------------------------------+
// | UI TRANSFORM STACK                                                      |
// +-------------------------------------------------------------------------+

// [LL] UI offset and scale are applied to vertices as they arrive.
void DXRender::translateUI(F32 x, F32 y, F32 z)
{
	if (mUIOffset.empty())
	{
		LL_ERRS() << "Need to push a UI translation frame before offsetting" << LL_ENDL;
	}

	mUIOffset.back().add(LLVector4a(x, y, z));
}

// [LL] Scale the current UI frame.
void DXRender::scaleUI(F32 x, F32 y, F32 z)
{
	if (mUIScale.empty())
	{
		LL_ERRS() << "Need to push a UI transformation frame before scaling." << LL_ENDL;
	}

	mUIScale.back().mul(LLVector4a(x, y, z));
}

// [LL] Copy the current frame.
void DXRender::pushUIMatrix()
{
	if (mUIOffset.empty())
	{
		mUIOffset.emplace_back(0.f);
	}
	else
	{
		mUIOffset.push_back(mUIOffset.back());
	}

	if (mUIScale.empty())
	{
		mUIScale.emplace_back(1.f);
	}
	else
	{
		mUIScale.push_back(mUIScale.back());
	}
}

// [LL] Drop a frame.
void DXRender::popUIMatrix()
{
	if (mUIOffset.empty())
	{
		LL_ERRS() << "UI offset stack blown." << LL_ENDL;
	}
	mUIOffset.pop_back();
	mUIScale.pop_back();
}

// [LL] Current offset.
LLVector3 DXRender::getUITranslation()
{
	if (mUIOffset.empty())
	{
		return LLVector3::zero;
	}

	return LLVector3(mUIOffset.back().getF32ptr());
}

// [LL] Current scale.
LLVector3 DXRender::getUIScale()
{
	if (mUIScale.empty())
	{
		return LLVector3::all_one;
	}

	return LLVector3(mUIScale.back().getF32ptr());
}

// [LL] Reset the current frame.
void DXRender::loadUIIdentity()
{
	if (mUIOffset.empty())
	{
		LL_ERRS() << "Need to push UI translation frame before clearing offset." << LL_ENDL;
	}

	mUIOffset.back().clear();
	mUIScale.back().splat(1);
}

// +-------------------------------------------------------------------------+
// | SAVED MATRICES                                                          |
// +-------------------------------------------------------------------------+

// [LL] Read and write the saved frame matrices.
glm::mat4 get_current_modelview()
{
	return glm::make_mat4(gDXModelView);
}

glm::mat4 get_current_projection()
{
	return glm::make_mat4(gDXProjection);
}

glm::mat4 get_last_modelview()
{
	return glm::make_mat4(gDXLastModelView);
}

glm::mat4 get_last_projection()
{
	return glm::make_mat4(gDXLastProjection);
}

void copy_matrix(const glm::mat4& src, F32* dst)
{
	auto matp = glm::value_ptr(src);
	for (U32 i = 0; i < 16; i++)
	{
		dst[i] = matp[i];
	}
}

void set_current_modelview(const glm::mat4& mat)
{
	copy_matrix(mat, gDXModelView);
}

void set_current_projection(const glm::mat4& mat)
{
	copy_matrix(mat, gDXProjection);
}

void set_last_modelview(const glm::mat4& mat)
{
	copy_matrix(mat, gDXLastModelView);
}

void set_last_projection(const glm::mat4& mat)
{
	copy_matrix(mat, gDXLastProjection);
}

// [S24] Transform and divide by w. Projected lights depend on it: change with care.
glm::vec3 mul_mat4_vec3(const glm::mat4& mat, const glm::vec3& vec)
{
	glm::vec4 vec4(vec, 1.0f); // Convert vec3 to vec4 with w = 1.0
	glm::vec4 result = mat * vec4; // Multiply matrix with vec4

	LLVector4a res;
	res.load3(glm::value_ptr(glm::vec3(result / result.w))); // Normalize by w and convert to vec3

	return glm::make_vec3(res.getF32ptr());
}
