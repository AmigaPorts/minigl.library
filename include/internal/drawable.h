/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include <nvidia/draw.h>

struct ExecBase;
struct Window;
struct BitMap;
struct WindowDrawable;
struct RTGDrawable* drawableProvider(struct WindowDrawable* drawable);

/* The application retains its window and keeps it alive for the drawable. */
struct WindowDrawable* openWindowDrawable(struct ExecBase* sys, struct Window* window, BOOL fullscreen);
struct WindowDrawable* openBitMapDrawable(struct ExecBase* sys, struct BitMap* bitmap);
struct RenderInfo* lockDrawSurface(struct WindowDrawable* drawable);
void unlockDrawSurface(struct WindowDrawable* drawable);
APTR allocDrawableMemory(struct WindowDrawable* drawable, ULONG size);
const char* drawableName(const struct WindowDrawable* drawable);
BOOL hasDrawablePipeline(struct WindowDrawable* drawable);
void prepareDrawableQueue(struct WindowDrawable* drawable);
BOOL runDrawableCommand(struct WindowDrawable* drawable, const struct G84RenderCommand* cmd);
BOOL queueDrawableCommand(struct WindowDrawable* drawable, const struct G84RenderCommand* cmd);
BOOL waitDrawableGpu(struct WindowDrawable* drawable);
void freeDrawableMemory(struct WindowDrawable* drawable, APTR memory);
BOOL resizeWindowDrawable(struct WindowDrawable* drawable, UWORD width, UWORD height);
void closeWindowDrawable(struct WindowDrawable* drawable);

struct G84DrawTarget* windowDrawTarget(struct WindowDrawable* drawable);
BOOL drawWindowTriangles(APTR drawable, const struct G84ClipVertex* vertices, UWORD count);
void clearWindowDrawable(struct WindowDrawable* drawable, UBYTE red, UBYTE green, UBYTE blue, UBYTE alpha);
BOOL presentWindowDrawable(struct WindowDrawable* drawable, BOOL deferWait);
