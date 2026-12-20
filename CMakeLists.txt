cmake_minimum_required(VERSION 3.14.0)
project(minigl.library LANGUAGES C ASM VERSION 29.5)

set(CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CPM-init)
CPMGetPackage(MiniGLSDK)
CPMGetPackage(MiniGLFrontend)
CPMGetPackage(NvidiaCardSDK)

if(NOT TARGET rtg3d)
    CPMGetPackage(rtg3d.library)
endif()

if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "${CMAKE_SOURCE_DIR}/install" CACHE PATH "Install path" FORCE)
endif()

sfdc(sfd/minigl_lib.sfd)

set(minigl_sdk "${MiniGLSDK_SOURCE_DIR}/libraryroot")
target_include_directories(minigl INTERFACE "${minigl_sdk}/include")

add_library(minigl_dispatch STATIC
    "${minigl_sdk}/client/minigl_base.c"
    "${minigl_sdk}/client/minigl_open.c"
    "${minigl_sdk}/client/minigl_dispatch_stub_gcc.s"
)
target_include_directories(minigl_dispatch PUBLIC "${minigl_sdk}/include")
target_compile_options(minigl_dispatch PRIVATE -m68040 -fomit-frame-pointer)

add_library(minigl_geometry STATIC
    src/drawable.c
    src/rtg_drawable.c
    src/fixed_shader.c
    src/geometry.c
    "${MiniGLFrontend_SOURCE_DIR}/gl/src/matrix.c"
    "${MiniGLFrontend_SOURCE_DIR}/gl/src/viewport.c"
)
target_include_directories(minigl_geometry PUBLIC include/internal "${MiniGLFrontend_SOURCE_DIR}/gl/include" "${NvidiaCardSDK_SOURCE_DIR}/include")
target_compile_options(minigl_geometry PRIVATE -m68040 -O2 -fno-strict-aliasing -fomit-frame-pointer -Wall -Wextra)

target_link_libraries(minigl_geometry PRIVATE rtg3d)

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

add_executable(minigl_texture_check tests/texture.c)
target_link_libraries(minigl_texture_check PRIVATE minigl_dispatch)
target_compile_options(minigl_texture_check PRIVATE -m68040 -Wall -Wextra)
target_link_options(minigl_texture_check PRIVATE -m68040)

# The public context and vertex headers use relative includes into backend/.
install(TARGETS minigl_dispatch ARCHIVE DESTINATION SDK/libraryroot/lib)
install(FILES sfd/minigl_lib.sfd DESTINATION Developer/sfd)
install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/include/" DESTINATION Developer/include)
install(FILES sfd/minigl_lib.sfd DESTINATION SDK/libraryroot/sfd)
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

set(minigl_frontend "${MiniGLFrontend_SOURCE_DIR}/gl")
set(frontend_sources aclip dlist fog glu glut glutshapes hclip light matrix others vertexarray vertexbuffer_min vertexelements viewport)
list(TRANSFORM frontend_sources PREPEND "${minigl_frontend}/src/")
list(TRANSFORM frontend_sources APPEND ".c")

add_executable(minigl.library
    src/library.c
    src/context.c
    src/dispatch.c
    src/display.c
    src/draw.c
    src/drawable.c
    src/rtg_drawable.c
    src/fixed_shader.c
    src/geometry.c
    src/runtime.c
    src/state.c
    src/texture.c
    "${minigl_sdk}/library/math_shim.c"
    ${frontend_sources}
)
set_source_files_properties(src/library.c src/dispatch.c PROPERTIES INCLUDE_DIRECTORIES "${minigl_sdk}/include")
target_include_directories(minigl.library PRIVATE include/internal "${minigl_frontend}/include" "${NvidiaCardSDK_SOURCE_DIR}/include")
target_compile_definitions(minigl.library PRIVATE
    MGLV3D_NO_LOGGING
    MGLV3D_NO_FRAME_CENSUS
    MINIGL_REVISION=${PROJECT_VERSION_MINOR}
    "VERSION_STRING=\"$VER: minigl.library ${PROJECT_VERSION}\""
)
target_compile_options(minigl.library PRIVATE -m68040 -m68881 -O2 -fno-builtin -fno-strict-aliasing -fomit-frame-pointer)
target_link_options(minigl.library PRIVATE -m68040 -m68881 -nostartfiles)
add_dependencies(minigl.library minigl)
target_link_libraries(minigl.library PRIVATE rtg3d minigl m)
install(PROGRAMS "$<TARGET_FILE:minigl.library>" DESTINATION Libs)

add_executable(MiniGLRTGCheck tests/rtg_owner.c)
target_compile_options(MiniGLRTGCheck PRIVATE -m68040 -m68881)
target_link_options(MiniGLRTGCheck PRIVATE -m68040 -m68881)
target_link_libraries(MiniGLRTGCheck PRIVATE minigl_dispatch rtg3d)

add_executable(MiniGLRTGPixels tests/rtg_pixels.c)
target_compile_options(MiniGLRTGPixels PRIVATE -m68040 -m68881 -Wall -Wextra)
target_link_options(MiniGLRTGPixels PRIVATE -m68040 -m68881)
target_link_libraries(MiniGLRTGPixels PRIVATE minigl_dispatch rtg3d)

add_executable(MiniGLModePixels EXCLUDE_FROM_ALL tests/rtg_mode_pixels.c)
target_compile_options(MiniGLModePixels PRIVATE -m68040 -m68881 -Wall -Wextra -Werror)
target_link_options(MiniGLModePixels PRIVATE -m68040 -m68881)
target_link_libraries(MiniGLModePixels PRIVATE minigl_dispatch)

add_executable(MiniGLModes EXCLUDE_FROM_ALL tests/rtg_modes.c)
target_compile_options(MiniGLModes PRIVATE -m68040 -m68881 -Wall -Wextra -Werror)
target_link_options(MiniGLModes PRIVATE -m68040 -m68881)
target_link_libraries(MiniGLModes PRIVATE minigl_dispatch)

add_executable(MiniGLPrivatePixels EXCLUDE_FROM_ALL tests/rtg_private_pixels.c)
target_compile_options(MiniGLPrivatePixels PRIVATE -m68040 -m68881 -Wall -Wextra -Werror)
target_link_options(MiniGLPrivatePixels PRIVATE -m68040 -m68881)
target_link_libraries(MiniGLPrivatePixels PRIVATE minigl_dispatch)
