cmake_minimum_required(VERSION 3.20)
project(StpObbNative LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

set(OCCT_BUILD_DIR "C:/Temp/occt793/build" CACHE PATH "OCCT V7_9_3 build directory")
set(OCCT_INCLUDE_DIR "${OCCT_BUILD_DIR}/inc" CACHE PATH "OCCT include directory")

# Discover OCCT static lib directory (win64/vc14/lib or win64/vc14/libd)
file(GLOB OCCT_LIB_DIRS "${OCCT_BUILD_DIR}/win64/vc*/lib")
list(GET OCCT_LIB_DIRS 0 OCCT_LIB_DIR)
message(STATUS "Using OCCT include: ${OCCT_INCLUDE_DIR}")
message(STATUS "Using OCCT lib dir: ${OCCT_LIB_DIR}")

# Minimal static OCCT link list (order matters for static linkers, though MSVC linker resolves archives iteratively)
set(OCCT_LIBS
    TKDESTEP
    TKDE
    TKXCAF
    TKXSBase
    TKVCAF
    TKCAF
    TKLCAF
    TKCDF
    TKV3d
    TKService
    TKHLR
    TKShHealing
    TKMesh
    TKPrim
    TKBO
    TKTopAlgo
    TKGeomAlgo
    TKBRep
    TKGeomBase
    TKG3d
    TKG2d
    TKMath
    TKernel
)

set(OCCT_SYSTEM_LIBS
    user32
    gdi32
    advapi32
    winmm
    ws2_32
    ole32
    shell32
    dbghelp
)

# Common MSVC flags for compact zero-CRT static binaries
if(MSVC)
    add_compile_options(/utf-8 /EHsc /fp:precise /W3 /wd4267 /wd4244 /wd4996
        $<$<CONFIG:Release>:/O2>
        $<$<CONFIG:Release>:/Ob2>
        $<$<CONFIG:Release>:/Gy>
        $<$<CONFIG:Release>:/Gw>
        $<$<CONFIG:Release>:/GF>)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX UNICODE _UNICODE OCCT_STATIC_BUILD)
endif()

add_library(ObbCore SHARED
    core/obb_math.cpp
    core/obb_engine.cpp
    core/obb_core_api.cpp
)
target_include_directories(ObbCore PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core
    ${OCCT_INCLUDE_DIR}
)
target_compile_definitions(ObbCore PRIVATE OBB_CORE_EXPORTS)
target_link_directories(ObbCore PRIVATE ${OCCT_LIB_DIR})
target_link_libraries(ObbCore PRIVATE ${OCCT_LIBS} ${OCCT_SYSTEM_LIBS})
if(MSVC)
    target_link_options(ObbCore PRIVATE /OPT:REF /OPT:ICF /INCREMENTAL:NO)
endif()

# Unit test executable linking core + OCCT statically (also tests exported ObbCore.dll C API)
add_executable(test_obb_core
    tests/test_obb_core.cpp
    core/obb_math.cpp
    core/obb_engine.cpp
)
target_include_directories(test_obb_core PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core
    ${OCCT_INCLUDE_DIR}
)
target_link_directories(test_obb_core PRIVATE ${OCCT_LIB_DIR})
target_link_libraries(test_obb_core PRIVATE ObbCore ${OCCT_LIBS} ${OCCT_SYSTEM_LIBS})
if(MSVC)
    target_link_options(test_obb_core PRIVATE /OPT:REF /OPT:ICF /INCREMENTAL:NO)
endif()
