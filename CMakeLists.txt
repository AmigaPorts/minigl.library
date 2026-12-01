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

set(minigl_sfd "${CMAKE_CURRENT_SOURCE_DIR}/sfd/minigl_lib.sfd")
set(sfd_dir "${CMAKE_CURRENT_BINARY_DIR}/sfd")
file(MAKE_DIRECTORY "${sfd_dir}")
add_custom_command(
    OUTPUT
        "${sfd_dir}/minigl_vectors.h"
        "${sfd_dir}/minigl_lib.fd"
        "${sfd_dir}/minigl_lib.i"
    COMMAND sfdc --mode=functable --output "${sfd_dir}/minigl_vectors.h" "${minigl_sfd}"
    COMMAND sfdc --mode=fd --output "${sfd_dir}/minigl_lib.fd" "${minigl_sfd}"
    COMMAND sfdc --mode=lvo --output "${sfd_dir}/minigl_lib.i" "${minigl_sfd}"
    DEPENDS "${minigl_sfd}"
    VERBATIM
)
install(FILES "${minigl_sfd}" DESTINATION SDK/libraryroot/sfd)
install(FILES "${sfd_dir}/minigl_lib.fd" DESTINATION SDK/libraryroot/fd)
install(FILES "${sfd_dir}/minigl_lib.i" DESTINATION SDK/libraryroot/include/lvo)

set(minigl_sdk "${MiniGLSDK_SOURCE_DIR}/libraryroot")

add_library(minigl_dispatch STATIC
    "${minigl_sdk}/client/minigl_base.c"
    "${minigl_sdk}/client/minigl_open.c"
    "${minigl_sdk}/client/minigl_dispatch_stub_gcc.s"
)
target_include_directories(minigl_dispatch PUBLIC "${minigl_sdk}/include")
target_compile_options(minigl_dispatch PRIVATE -m68040 -fomit-frame-pointer)

add_library(minigl_geometry STATIC
    src/drawable.c
    src/geometry.c
    "${MiniGLFrontend_SOURCE_DIR}/gl/src/matrix.c"
    "${MiniGLFrontend_SOURCE_DIR}/gl/src/viewport.c"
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

add_executable(minigl_texture_check tests/texture.c)
target_link_libraries(minigl_texture_check PRIVATE minigl_dispatch)
target_compile_options(minigl_texture_check PRIVATE -m68040 -Wall -Wextra)
target_link_options(minigl_texture_check PRIVATE -m68040)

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

set(minigl_frontend "${MiniGLFrontend_SOURCE_DIR}/gl")
set(frontend_sources aclip dlist fog glu glut glutshapes hclip light matrix others vertexarray vertexbuffer_min vertexelements viewport)
list(TRANSFORM frontend_sources PREPEND "${minigl_frontend}/src/")
list(TRANSFORM frontend_sources APPEND ".c")

add_executable(minigl.library
    "${sfd_dir}/minigl_vectors.h"
    src/library.c
    src/context.c
    src/dispatch.c
    src/display.c
    src/draw.c
    src/drawable.c
    src/geometry.c
    src/runtime.c
    src/state.c
    src/texture.c
    "${minigl_sdk}/library/math_shim.c"
    ${frontend_sources}
)
set_source_files_properties(src/library.c src/dispatch.c PROPERTIES INCLUDE_DIRECTORIES "${minigl_sdk}/include")
target_include_directories(minigl.library PRIVATE "${sfd_dir}" include/internal "${minigl_frontend}/include" "${NvidiaCardSDK_SOURCE_DIR}/include")
target_compile_definitions(minigl.library PRIVATE
    MGLV3D_NO_LOGGING
    MGLV3D_NO_FRAME_CENSUS
    "VERSION_STRING=\"$VER: minigl.library ${PROJECT_VERSION}\""
)
target_compile_options(minigl.library PRIVATE -m68040 -m68881 -O2 -fno-builtin -fno-strict-aliasing -fomit-frame-pointer)
target_link_options(minigl.library PRIVATE -m68040 -m68881 -nostartfiles)
target_link_libraries(minigl.library PRIVATE m)
install(PROGRAMS "$<TARGET_FILE:minigl.library>" DESTINATION Libs)
