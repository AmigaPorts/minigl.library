/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include <rtg3d/driver.h>

struct Window;
struct RTGDrawable;

struct RTGSphereTransform {
    float combined[16];
    float modelView[16];
    float normal[9];
};

struct RTGFixedState {
    const struct RTGSphereTransform* sphere;
    struct RTG3DDepthBiasRaster depth;
    BOOL alphaTest;
    float alpha[4];
    BOOL fog;
    float fogColor[4], fogParams[4];
};

enum RTGTextureMode {
    RTG_MODULATE,
    RTG_ADD,
    RTG_BLEND,
    RTG_DECAL,
    RTG_REPLACE_ALPHA,
    RTG_TEXTURE_MODES
};

struct RTGImage;
struct RTGBoundImage {
    struct RTGImage* image;
    struct RTG3DTextureBinding sampler;
    enum RTGTextureMode mode;
    float environment[4];
};
char* createEnvironmentShader(const struct RTGBoundImage* textures, unsigned units, BOOL alpha, BOOL fog);

struct RTGImageLevel {
    APTR data;
    ULONG width, height, pitch;
};
struct RTGImage* createRTGImage(struct RTGDrawable* owner, const struct RTGImageLevel* levels, unsigned count);
void retainRTGImage(struct RTGImage* image);
void releaseRTGImage(struct RTGDrawable* owner, struct RTGImage* image);
BOOL hasRTGDepth(const struct RTGDrawable* owner);
BOOL hasRTGDepthBias(const struct RTGDrawable* owner);
LONG openRTGDrawable(struct BitMap* bitmap, ULONG mode, struct Window* window, UWORD width,
    UWORD height, struct RTGDrawable** result);
void closeRTGDrawable(struct RTGDrawable* owner);
BOOL waitRTGDrawable(struct RTGDrawable* owner);
LONG readRTGDrawable(struct RTGDrawable* owner, UBYTE** pixels, ULONG* pitch);
BOOL clearRTGDrawable(struct RTGDrawable* owner, const struct RTG3DClear* clear);
BOOL drawRTGTriangles(struct RTGDrawable* owner, const void* vertices, UWORD count,
    const UWORD* indices, UWORD indexCount, ULONG stride, ULONG colorOffset,
    const struct RTGFixedState* state,
    const void* coordinates, const struct RTGBoundImage* textures, unsigned units);
BOOL presentRTGDrawable(struct RTGDrawable* owner, BOOL deferWait);
