cmake_minimum_required(VERSION 3.14.0)
project(minigl.library LANGUAGES C ASM VERSION 29.1)

set(CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CPM-init)
CPMGetPackage(MiniGLSDK)
CPMGetPackage(MiniGLFrontend)
CPMGetPackage(NvidiaCardSDK)

if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "${CMAKE_SOURCE_DIR}/install" CACHE PATH "Install path" FORCE)
endif()

set(minigl_sdk "${MiniGLSDK_SOURCE_DIR}/libraryroot")

add_library(minigl_dispatch STATIC
    "${minigl_sdk}/client/minigl_base.c"
    "${minigl_sdk}/client/minigl_open.c"
    "${minigl_sdk}/client/minigl_dispatch_stub_gcc.s"
)
target_include_directories(minigl_dispatch PUBLIC "${minigl_sdk}/include")
target_compile_options(minigl_dispatch PRIVATE -m68040 -fomit-frame-pointer)

add_library(minigl_geometry STATIC
    src/geometry.c
    "${MiniGLFrontend_SOURCE_DIR}/gl/src/matrix.c"
)
target_include_directories(minigl_geometry PUBLIC include/internal "${MiniGLFrontend_SOURCE_DIR}/gl/include" "${NvidiaCardSDK_SOURCE_DIR}/include")
target_compile_options(minigl_geometry PRIVATE -m68040 -O2 -fno-strict-aliasing -fomit-frame-pointer -Wall -Wextra)

add_executable(minigl_geometry_check tests/geometry.c)
target_compile_options(minigl_geometry_check PRIVATE -m68040)
target_link_options(minigl_geometry_check PRIVATE -m68040)
target_link_libraries(minigl_geometry_check PRIVATE minigl_geometry m)

add_executable(minigl_render_check tests/render.c)
target_compile_options(minigl_render_check PRIVATE -m68040 -Wall -Wextra)
target_link_options(minigl_render_check PRIVATE -m68040)
target_link_libraries(minigl_render_check PRIVATE minigl_geometry m)

add_executable(minigl_abi_check tests/dispatch.c)
target_link_libraries(minigl_abi_check PRIVATE minigl_dispatch)
target_compile_options(minigl_abi_check PRIVATE -m68040)
target_link_options(minigl_abi_check PRIVATE -m68040)

# The public context and vertex headers use relative includes into backend/.
install(TARGETS minigl_dispatch ARCHIVE DESTINATION SDK/libraryroot/lib)
install(DIRECTORY "${minigl_sdk}/include/" DESTINATION SDK/libraryroot/include)
install(FILES
    "${MiniGLSDK_SOURCE_DIR}/backend/include/v3d_context.h"
    "${MiniGLSDK_SOURCE_DIR}/backend/include/v3d_device.h"
    "${MiniGLSDK_SOURCE_DIR}/backend/include/v3d_frame.h"
    "${MiniGLSDK_SOURCE_DIR}/backend/include/v3d_texture.h"
    "${MiniGLSDK_SOURCE_DIR}/backend/include/v3d_types.h"
    "${MiniGLSDK_SOURCE_DIR}/backend/include/v3d_vertex.h"
    DESTINATION SDK/backend/include
)
install(FILES README.md LICENSE LICENSE.MPL DESTINATION MiniGL)
