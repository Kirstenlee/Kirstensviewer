include_guard()

include(Boost)
include(EXPAT)
include(GLM)
include(xxHash)
include(ZLIB)

set(LLCOMMON_INCLUDE_DIRS
    ${LIBS_OPEN_DIR}/llcommon
    ${Boost_INCLUDE_DIRS}
    )

set(LLCOMMON_LIBRARIES llcommon
    ${BOOST_FIBER_LIBRARY} 
    ${BOOST_CONTEXT_LIBRARY} 
    ${BOOST_THREAD_LIBRARY} 
    ${BOOST_SYSTEM_LIBRARY} )


if(LLCOMMON_LINK_SHARED)
    add_definitions(-DLL_COMMON_LINK_SHARED=1)
endif()
