/**
 * @file DXRender.h
 * @brief gDX, the immediate mode facade over dxrender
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

#pragma once

#include "v2math.h"
#include "v3math.h"
#include "v4coloru.h"
#include "v4math.h"
#include "llstrider.h"
#include "llpointer.h"
#include "llwin32headers.h" // must precede <windows.h> (d3d11.h); see DXRenderTarget.h
#include "DXTypes.h"
#include "llmatrix4a.h"
#include "glm/mat4x4.hpp"
#include <boost/align/aligned_allocator.hpp>

#include <array>
#include <list>

#include "DXTexture.h"
#include "DXTexUnit.h"
#include "DXLightState.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// DXRender and gDX: matrix stacks, blend and raster state, and begin()/vertex()/end() geometry.
// Texture units are in DXTexUnit.h and lights in DXLightState.h, both included here.

class DXVertexBuffer;
class DXVertexBufferData;

#define LL_MATRIX_STACK_DEPTH 32

// +-------------------------------------------------------------------------+
// | RENDERER                                                                |
// +-------------------------------------------------------------------------+
class DXRender
{
    friend class DXTexUnit;
public:

    enum eTexIndex : U8
    {
        DIFFUSE_MAP            = 0,
        ALTERNATE_DIFFUSE_MAP  = 1,
        NORMAL_MAP             = 1,
        SPECULAR_MAP           = 2,
        BASECOLOR_MAP          = 3,
        METALLIC_ROUGHNESS_MAP = 4,
        GLTF_NORMAL_MAP        = 5,
        EMISSIVE_MAP           = 6,
        NUM_TEXTURE_CHANNELS   = 7,
    };

    enum eVolumeTexIndex : U8
    {
        LIGHT_TEX = 0,
        SCULPT_TEX,
        NUM_VOLUME_TEXTURE_CHANNELS,
    };

    enum eGeomModes : U8
    {
        TRIANGLES = 0,
        TRIANGLE_STRIP,
        TRIANGLE_FAN,
        POINTS,
        LINES,
        LINE_STRIP,
        LINE_LOOP,
        NUM_MODES
    };

    enum eCompareFunc : U8
    {
        CF_NEVER = 0,
        CF_ALWAYS,
        CF_LESS,
        CF_LESS_EQUAL,
        CF_EQUAL,
        CF_NOT_EQUAL,
        CF_GREATER_EQUAL,
        CF_GREATER,
        CF_DEFAULT
    };

    enum eBlendType : U8
    {
        BT_ALPHA = 0,
        BT_ADD,
        BT_ADD_WITH_ALPHA,  // Additive blend modulated by the fragment's alpha.
        BT_MULT,
        BT_MULT_ALPHA,
        BT_MULT_X2,
        BT_REPLACE
    };

    enum eBlendFactor : U8
    {
        BF_ONE = 0,
        BF_ZERO = 1,
        BF_DEST_COLOR = 2,
        BF_SOURCE_COLOR = 3,
        BF_ONE_MINUS_DEST_COLOR = 4,
        BF_ONE_MINUS_SOURCE_COLOR = 5,
        BF_DEST_ALPHA = 6,
        BF_SOURCE_ALPHA = 7,
        BF_ONE_MINUS_DEST_ALPHA = 8,
        BF_ONE_MINUS_SOURCE_ALPHA = 9,
        BF_UNDEF
    };

    enum eMatrixMode : U8
    {
        MM_MODELVIEW = 0,
        MM_PROJECTION,
        MM_TEXTURE0,
        MM_TEXTURE1,
        MM_TEXTURE2,
        MM_TEXTURE3,
        NUM_MATRIX_MODES,
        MM_TEXTURE
    };

    DXRender();
    ~DXRender();
    bool init(bool needs_vertex_buffer);
    void initVertexBuffer();
    void resetVertexBuffer();
    void shutdown();

    void translatef(const F32& x, const F32& y, const F32& z);
    void scalef(const F32& x, const F32& y, const F32& z);
    void rotatef(const F32& a, const F32& x, const F32& y, const F32& z);
    void ortho(F32 left, F32 right, F32 bottom, F32 top, F32 zNear, F32 zFar);

    void pushMatrix();
    void popMatrix();
    void loadMatrix(const F32* m);
    void loadIdentity();
    void multMatrix(const F32* m);
    void matrixMode(eMatrixMode mode);
    eMatrixMode getMatrixMode();

    const glm::mat4& getModelviewMatrix();
    const glm::mat4& getProjectionMatrix();

    void syncMatrices();
    void syncLightState();

    void translateUI(F32 x, F32 y, F32 z);
    void scaleUI(F32 x, F32 y, F32 z);
    void pushUIMatrix();
    void popUIMatrix();
    void loadUIIdentity();
    LLVector3 getUITranslation();
    LLVector3 getUIScale();

    void flush();

    void beginList(std::list<DXVertexBufferData> *list);
    void endList();
    // [S24] True between beginList() and endList().
    bool isRecording() const;

    void begin(const U32& mode);
    void end();

    U8 getMode() const { return mMode; }

    void vertex2i(const S32& x, const S32& y);
    void vertex2f(const F32& x, const F32& y);
    void vertex3f(const F32& x, const F32& y, const F32& z);
    void vertex2fv(const F32* v);
    void vertex3fv(const F32* v);

    void texCoord2i(const S32& x, const S32& y);
    void texCoord2f(const F32& x, const F32& y);
    void texCoord2fv(const F32* tc);

    void color4ub(const U8& r, const U8& g, const U8& b, const U8& a);
    void color4f(const F32& r, const F32& g, const F32& b, const F32& a);
    void color4fv(const F32* c);
    void color3f(const F32& r, const F32& g, const F32& b);
    void color3fv(const F32* c);
    void color4ubv(const U8* c);

    void diffuseColor3f(F32 r, F32 g, F32 b);
void diffuseColor4f(F32 r, F32 g, F32 b, F32 a);
    void diffuseColor4fv(const F32* c);
    void diffuseColor4ubv(const U8* c);
    void diffuseColor4ub(U8 r, U8 g, U8 b, U8 a);

void transform(LLVector4a& vert);

void vertexBatchPreTransformed(const LLVector4a* verts, S32 vert_count);
    void vertexBatchPreTransformed(const LLVector4a* verts, const LLVector2* uvs, S32 vert_count);
    void vertexBatchPreTransformed(const LLVector4a* verts, const LLVector2* uvs, const LLColor4U*, S32 vert_count);

    void setColorWriteMask(bool writeColor, bool writeAlpha);
    void setColorWriteMask(bool writeColorR, bool writeColorG, bool writeColorB, bool writeAlpha);
    void setSceneBlendType(eBlendType type);

    void blendFunc(eBlendFactor sfactor, eBlendFactor dfactor);
    void blendFunc(eBlendFactor color_sfactor, eBlendFactor color_dfactor,
               eBlendFactor alpha_sfactor, eBlendFactor alpha_dfactor);

    // [S24] Public for DXState: blend and raster settings are each one D3D11 state object.
    void applyDXBlendState();

    void applyDXRasterizerState();

    void setPolygonOffset(F32 factor, F32 units);

    void cullFace(DXenum face);

    DXLightState* getLight(U32 index);
    void setAmbientLightColor(const LLColor4& color);

    DXTexUnit* getTexUnit(U32 index);

    U32 getCurrentTexUnitIndex(void) const { return mCurrTextureUnitIndex; }

    // [S24] The live colour; not const because LLStrider indexing is not.
    LLColor4U getCurrentColor(void) { return mColorsp[mCount]; }

public:
    static U32 sUICalls;
    static U32 sUIVerts;
    static bool sNsightDebugSupport;
    static LLVector2 sUIGLScaleFactor;
    static bool sClassicMode; // classic sky mode active

private:
    friend class DXLightState;

    DXVertexBuffer* bufferfromCache(U32 attribute_mask, U32 count);
    DXVertexBuffer* genBuffer(U32 attribute_mask, S32 count);
    void drawBuffer(DXVertexBuffer* vb, U32 mode, S32 count);
    void restoreLiveState(const LLColor4U& color, const LLVector2& uv);

    eMatrixMode mMatrixMode;
    U32 mMatIdx[NUM_MATRIX_MODES];
    U32 mMatHash[NUM_MATRIX_MODES];
    U32 mMatOverflow[NUM_MATRIX_MODES];   // [S24] pushes refused at full depth
    glm::mat4 mMatrix[NUM_MATRIX_MODES][LL_MATRIX_STACK_DEPTH];

    // [S24] Projection remap and inverse cache; ~0 makes the first sync miss.
    U32 mSyncedProjHash = ~0u;
    glm::mat4 mSyncedProjDX;
    glm::mat4 mSyncedInvProj;
    U32 mLightHash;
    LLColor4 mAmbientLightColor;

U32             mCount;
    U32             mMode;
    U32             mCurrTextureUnitIndex;
    bool                mCurrColorMask[4];

    LLPointer<DXVertexBuffer>   mBuffer;
    LLStrider<LLVector4a>       mVerticesp;
    LLStrider<LLVector2>        mTexcoordsp;
    LLStrider<LLColor4U>        mColorsp;
    std::array<DXTexUnit, LL_NUM_TEXTURE_LAYERS> mTexUnits;
    DXTexUnit           mDummyTexUnit;
    std::array<DXLightState, LL_NUM_LIGHT_UNITS> mLightState;

    eBlendFactor mCurrBlendColorSFactor;
    eBlendFactor mCurrBlendColorDFactor;
    eBlendFactor mCurrBlendAlphaSFactor;
    eBlendFactor mCurrBlendAlphaDFactor;

    F32 mCurrPolygonOffsetFactor = 0.f;
    F32 mCurrPolygonOffsetUnits = 0.f;

    std::vector<LLVector4a, boost::alignment::aligned_allocator<LLVector4a, 16> > mUIOffset;
    std::vector<LLVector4a, boost::alignment::aligned_allocator<LLVector4a, 16> > mUIScale;
};

// +-------------------------------------------------------------------------+
// | GLOBALS AND MATRIX HELPERS                                              |
// +-------------------------------------------------------------------------+
extern F32 gDXModelView[16];
extern F32 gDXLastModelView[16];
extern F32 gDXLastProjection[16];
extern F32 gDXProjection[16];
extern S32 gDXViewport[4];
extern glm::mat4 gDXDeltaModelView;
extern glm::mat4 gDXInverseDeltaModelView;

extern thread_local DXRender gDX;

// [LL] Rotates the -Z forward, Y up frame to X forward, Z up.
const F32 OGL_TO_CFR_ROTATION[16] = {  0.f,  0.f, -1.f,  0.f,   // -Z becomes X
                                      -1.f,  0.f,  0.f,  0.f,   // -X becomes Y
                                       0.f,  1.f,  0.f,  0.f,   //  Y becomes Z
                                       0.f,  0.f,  0.f,  1.f };

glm::mat4 get_current_modelview();
glm::mat4 get_current_projection();
glm::mat4 get_last_modelview();
glm::mat4 get_last_projection();

void copy_matrix(const glm::mat4& src, F32* dst);
void set_current_modelview(const glm::mat4& mat);
void set_current_projection(const glm::mat4& mat);
void set_last_modelview(const glm::mat4& mat);
void set_last_projection(const glm::mat4& mat);

glm::vec3 mul_mat4_vec3(const glm::mat4& mat, const glm::vec3& vec);

#define LL_SHADER_LOADING_WARNS(...) LL_WARNS()
