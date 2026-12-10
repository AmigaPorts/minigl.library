/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include <nvidia/programmable.h>

struct NvidiaProgramHandle* createFixedShader(struct Library* card, const struct RenderInfo* surface,
    unsigned textures);
void freeFixedShaders(void);
