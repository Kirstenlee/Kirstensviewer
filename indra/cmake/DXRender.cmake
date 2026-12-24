# -*- cmake -*-
if (DXRENDER_CMAKE_INCLUDED)
  return()
endif (DXRENDER_CMAKE_INCLUDED)
set (DXRENDER_CMAKE_INCLUDED TRUE)

include(Variables)

# DX11 does not need GLH or FreeType here
# Add any DX-specific includes later if needed

set(DXRENDER_INCLUDE_DIRS
    ${LIBS_OPEN_DIR}/dxrender
    ${LIBS_OPEN_DIR}/dxrender/device
    ${LIBS_OPEN_DIR}/dxrender/state
    ${LIBS_OPEN_DIR}/dxrender/immediate
    ${LIBS_OPEN_DIR}/dxrender/geometry
    ${LIBS_OPEN_DIR}/dxrender/textures
    ${LIBS_OPEN_DIR}/dxrender/shaders
    ${LIBS_OPEN_DIR}/dxrender/queries
    ${LIBS_OPEN_DIR}/dxrender/ui
    ${LIBS_OPEN_DIR}/dxrender/text
    )

set(DXRENDER_LIBRARIES
    dxrender
    )
