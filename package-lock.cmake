# CPM Package Lock
# This file should be committed to version control

# CPMLicenses.cmake
CPMDeclarePackage(CPMLicenses.cmake
  VERSION 0.0.4
  GITHUB_REPOSITORY TheLartians/CPMLicenses.cmake
)
# Common CMake additions for Amiga
CPMDeclarePackage(CMakeAmigaCommon
  GIT_TAG 1.0.9
  GITHUB_REPOSITORY AmigaPorts/cmake-amiga-common-library
)
# Public 68k MiniGL ABI and client import functions
CPMDeclarePackage(MiniGLSDK
    NAME MiniGLSDK
    GITHUB_REPOSITORY SteffenHaeuser/MiniGL_Library_68k
    GIT_TAG d950a3a1ed640785a735f7d594298eaf3233b794
    DOWNLOAD_ONLY YES
)

# MiniGL vertex and matrix definitions used by the rendering frontend
CPMDeclarePackage(MiniGLFrontend
    NAME MiniGLFrontend
    GITHUB_REPOSITORY SteffenHaeuser/MiniGL_Library_68k
    GIT_TAG 6a6054258b135c8f9cc9b9162924f5f005b41b7c
    DOWNLOAD_ONLY YES
)

# G84 triangle submission interface used by the MiniGL frontend
CPMDeclarePackage(NvidiaCardSDK
    NAME NvidiaCardSDK
    GITHUB_REPOSITORY AmigaPorts/nvidia.card
    GIT_TAG 03b95b0407424f05a08f47cf3f4a6a4f9bf884d5
    DOWNLOAD_ONLY YES
)
