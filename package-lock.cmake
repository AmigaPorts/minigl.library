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

# NVIDIA triangle and tiled-surface interfaces used by the MiniGL frontend
CPMDeclarePackage(NvidiaCardSDK
    NAME NvidiaCardSDK
    GITHUB_REPOSITORY AmigaPorts/nvidia.card
    GIT_TAG 1422f1da84de4ad8d94ff270a8a7e2b785c19cc1
    DOWNLOAD_ONLY YES
)

# Shared Picasso96 provider ABI
CPMDeclarePackage(rtg3d.library
  GIT_TAG d8006816d7fa4473330575786729dd342226fd6a
  GITHUB_REPOSITORY AmigaPorts/rtg3d.library
  EXCLUDE_FROM_ALL YES
)
