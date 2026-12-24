# -*- cmake -*-

project(dxrender)

# -------------------------------------------------------------------------
# Includes (mirroring LLRender style)
# -------------------------------------------------------------------------

include(00-Common)
include(OpenGL)
include(FreeType)
include(LLCommon)
include(LLImage)
include(LLMath)
include(LLWindow)
include(LLXML)
include(LLFileSystem)

include_directories(
    ${FREETYPE_INCLUDE_DIRS}
    ${LLCOMMON_INCLUDE_DIRS}
    ${LLIMAGE_INCLUDE_DIRS}
    ${LLMATH_INCLUDE_DIRS}
    ${LLFILESYSTEM_INCLUDE_DIRS}
    ${LLWINDOW_INCLUDE_DIRS}
    ${LLXML_INCLUDE_DIRS}
    # every dxrender folder is an include root: sources include each other by bare filename.
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/device
    ${CMAKE_CURRENT_SOURCE_DIR}/state
    ${CMAKE_CURRENT_SOURCE_DIR}/immediate
    ${CMAKE_CURRENT_SOURCE_DIR}/geometry
    ${CMAKE_CURRENT_SOURCE_DIR}/textures
    ${CMAKE_CURRENT_SOURCE_DIR}/shaders
    ${CMAKE_CURRENT_SOURCE_DIR}/queries
    ${CMAKE_CURRENT_SOURCE_DIR}/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/text
)

include_directories(SYSTEM
    ${LLCOMMON_SYSTEM_INCLUDE_DIRS}
    ${LLXML_SYSTEM_INCLUDE_DIRS}
)

# -------------------------------------------------------------------------
# Source files
# -------------------------------------------------------------------------

set(dxrender_DEVICE
    device/DXCompositionSurface.cpp
    device/DXContext.cpp
    device/DXDevice.cpp
    device/DXDeviceInfo.cpp
    device/DXSwapChain.cpp
)

set(dxrender_DEVICE_HEADERS
    device/DXCompositionSurface.h
    device/DXContext.h
    device/DXDevice.h
    device/DXDeviceInfo.h
    device/DXSwapChain.h
)

set(dxrender_STATE
    state/DXSampler.cpp
    state/DXState.cpp
    state/DXStateCache.cpp
    state/DXStateScopes.cpp
)

set(dxrender_STATE_HEADERS
    state/DXSampler.h
    state/DXState.h
    state/DXStateCache.h
    state/DXStateScopes.h
    state/DXTypes.h
)

set(dxrender_IMMEDIATE
    immediate/DXLightState.cpp
    immediate/DXRender.cpp
    immediate/DXRenderImmediate.cpp
    immediate/DXRenderMatrix.cpp
    immediate/DXTexUnit.cpp
)

set(dxrender_IMMEDIATE_HEADERS
    immediate/DXLightState.h
    immediate/DXRender.h
    immediate/DXTexUnit.h
)

set(dxrender_GEOMETRY
    geometry/DXBuffer.cpp
    geometry/DXRenderSphere.cpp
    geometry/DXVertexBuffer.cpp
    geometry/DXVertexBufferData.cpp
    geometry/DXVertexLayout.cpp
)

set(dxrender_GEOMETRY_HEADERS
    geometry/DXBuffer.h
    geometry/DXRenderSphere.h
    geometry/DXVertexBuffer.h
    geometry/DXVertexBufferData.h
    geometry/DXVertexLayout.h
)

set(dxrender_TEXTURES
    textures/DXCubeArrayTexture.cpp
    textures/DXCubeMap.cpp
    textures/DXCubeMapFaces.cpp
    textures/DXCubeTexture.cpp
    textures/DXImage.cpp
    textures/DXReadback.cpp
    textures/DXRenderTarget.cpp
    textures/DXTexture.cpp
    textures/DXTextureBase.cpp
)

set(dxrender_TEXTURES_HEADERS
    textures/DXCubeArrayTexture.h
    textures/DXCubeMap.h
    textures/DXCubeMapFaces.h
    textures/DXCubeTexture.h
    textures/DXImage.h
    textures/DXReadback.h
    textures/DXRenderTarget.h
    textures/DXTexture.h
    textures/DXTextureBase.h
)

set(dxrender_SHADERS
    shaders/DXShader.cpp
    shaders/DXShaderLibrary.cpp
    shaders/DXShaderProfile.cpp
    shaders/DXShaderProgram.cpp
    shaders/DXShaderSource.cpp
)

set(dxrender_SHADERS_HEADERS
    shaders/DXReservedUniforms.inl
    shaders/DXShader.h
    shaders/DXShaderLibrary.h
    shaders/DXShaderProgram.h
)

set(dxrender_QUERIES
    queries/DXGpuTimer.cpp
    queries/DXOcclusionQuery.cpp
    queries/DXQuery.cpp
)

set(dxrender_QUERIES_HEADERS
    queries/DXGpuTimer.h
    queries/DXOcclusionQuery.h
    queries/DXQuery.h
)

set(dxrender_UI
    ui/DXDraw2D.cpp
    ui/DXRender2D.cpp
    ui/DXUIBatch.cpp
    ui/DXUIImage.cpp
)

set(dxrender_UI_HEADERS
    ui/DXDraw2D.h
    ui/DXRender2D.h
    ui/DXUIBatch.h
    ui/DXUIImage.h
)

set(dxrender_TEXT
    text/DXFont.cpp
    text/DXFontBitmapCache.cpp
    text/DXFontFreetype.cpp
    text/DXFontFreetypeSvg.cpp
    text/DXFontRegistry.cpp
    text/DXFontVertexBuffer.cpp
)

set(dxrender_TEXT_HEADERS
    text/DXFont.h
    text/DXFontBitmapCache.h
    text/DXFontFreetype.h
    text/DXFontFreetypeSvg.h
    text/DXFontRegistry.h
    text/DXFontVertexBuffer.h
)

set(dxrender_HEADER_FILES
    ${dxrender_DEVICE_HEADERS}
    ${dxrender_STATE_HEADERS}
    ${dxrender_IMMEDIATE_HEADERS}
    ${dxrender_GEOMETRY_HEADERS}
    ${dxrender_TEXTURES_HEADERS}
    ${dxrender_SHADERS_HEADERS}
    ${dxrender_QUERIES_HEADERS}
    ${dxrender_UI_HEADERS}
    ${dxrender_TEXT_HEADERS}
)

set_source_files_properties(${dxrender_HEADER_FILES}
    PROPERTIES HEADER_FILE_ONLY TRUE
)

set(dxrender_SOURCE_FILES
    ${dxrender_DEVICE}
    ${dxrender_STATE}
    ${dxrender_IMMEDIATE}
    ${dxrender_GEOMETRY}
    ${dxrender_TEXTURES}
    ${dxrender_SHADERS}
    ${dxrender_QUERIES}
    ${dxrender_UI}
    ${dxrender_TEXT}
    ${dxrender_HEADER_FILES}
)

# -------------------------------------------------------------------------
# Main DXRender library
# -------------------------------------------------------------------------

add_library(dxrender ${dxrender_SOURCE_FILES})

# -------------------------------------------------------------------------
# Dependencies (mirrors LLRender ordering)
# -------------------------------------------------------------------------

target_link_libraries(dxrender
    ${LLCOMMON_LIBRARIES}
    ${LLIMAGE_LIBRARIES}
    ${LLMATH_LIBRARIES}
    ${LLFILESYSTEM_LIBRARIES}
    ${LLXML_LIBRARIES}
    ${LLWINDOW_LIBRARIES}
    ${FREETYPE_LIBRARIES}

    # DX11 system libs
    d3d11
    dxgi
    d3dcompiler
    dcomp
)
if(NOT DX_RENDER)
  # S24 (carried over from llrender/CMakeLists.txt): only linked for the GL
  # build. A DX_RENDER=ON build deliberately does NOT link OpenGL at all -
  # any raw gl*() call left unconverted anywhere in the tree becomes an
  # unresolved external symbol at final link time instead of a silent
  # no-op/crash at runtime. This is the "flip GL off via CMake/linker to
  # reveal stragglers" technique.
  target_link_libraries(dxrender ${OPENGL_LIBRARIES})
endif()

target_compile_options(dxrender PRIVATE "/Zc:wchar_t-")
