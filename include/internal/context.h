/* The Hyperion MiniGL Open Source License applies to this frontend. */
#pragma once

#include "drawable.h"
#include "geometry.h"
#include "rtg_drawable.h"

struct NvidiaContext {
    struct GLcontext_t gl;
    struct WindowDrawable* drawable;
    struct Window* owned_window;
    struct Screen* owned_screen;
    UWORD* blank_pointer;
    ULONG texture_bytes, texture_peak;
    BOOL dirty;
    struct G84TextureCoordinates coordinates[NVIDIA_TRIANGLE_BATCH_MAX];
    struct G84RenderState render;
    UBYTE source_unit[2], texture_units;
    ULONG replace_color;
    APTR tile_alloc;
    BOOL tile_valid, tile_dirty, linear_locked;
    struct G84ClipVertex batch[NVIDIA_TRIANGLE_BATCH_MAX];
    struct G84RenderState pending_state;
    struct G84ClipVertex pending_vertices[NVIDIA_TRIANGLE_BATCH_MAX];
    struct G84TextureCoordinates pending_coordinates[NVIDIA_TRIANGLE_BATCH_MAX];
    struct RTGFixedState pending_state_rtg;
    struct RTGSphereTransform pending_sphere;
    struct RTGBoundImage pending_images[2];
    UBYTE pending_units;
    UWORD pending_count;
    UWORD pending_index_count;
    /* A fan or strip adds at most one triangle per input vertex. */
    UWORD pending_indices[3 * NVIDIA_TRIANGLE_BATCH_MAX];
};

struct ContextOptions {
    int vertex_count;
    int texture_count;
    int multitex_count;
    int buffers;
    int pixel_depth;
    int depth_bits;
    GLboolean window;
    GLboolean guard_band;
    GLboolean close_desktop;
    GLboolean no_mipmaps;
    GLboolean no_alpha_fallback;
};

extern struct ContextOptions contextOptions;
void resetContextOptions(void);
void initContextState(GLcontext context);
BOOL bindProviderTextures(struct NvidiaContext* nv, struct RTGBoundImage* bindings);
BOOL bindContextTextures(struct NvidiaContext* nv, BOOL provider);
BOOL resolveContext(struct NvidiaContext* nv);
BOOL submitPendingTriangles(struct NvidiaContext* nv);
void releaseRenderStorage(struct NvidiaContext* nv);
void freeContextTextures(GLcontext context);
