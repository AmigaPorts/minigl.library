#include <intuition/intuitionbase.h>
/* SPDX-License-Identifier: MPL-2.0 */
#include <graphics/displayinfo.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/Picasso96.h>
#include <proto/rtg3d.h>
#include <proto/minigl.h>
#include <stdio.h>
#include <string.h>

struct Library *P96Base, *RTG3DBase;
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
static unsigned errors, checks, opened, closed, uploaded, clears, draws, programs, deleted, presents, freed;
static ULONG fence, waited;
static BOOL busyPresent;
static ULONG retryFence;
static struct BitMap* front;
static APTR owner;
static BOOL fullscreenTest, automatic;
static ULONG explicitMode;
static struct BitMap *fullscreenFront;
static struct Screen *fullscreenScreen;
static ULONG width, height;

#define CHECK(x) do { ++checks; if (!(x)) { ++errors; printf("failure line %u: %s\n", __LINE__, #x); } } while (0)
static LONG begin(APTR b, const struct RTG3DOpenInfo* i, APTR* c)
{
    if (fullscreenTest) {
        if (automatic) {
            CHECK(p96GetModeIDAttr(i->modeID, P96IDA_WIDTH) == 640);
            CHECK(p96GetModeIDAttr(i->modeID, P96IDA_HEIGHT) == 480);
            CHECK(p96GetModeIDAttr(i->modeID, P96IDA_RGBFORMAT) == p96GetModeIDAttr(explicitMode, P96IDA_RGBFORMAT));
        } else {
            CHECK(i->modeID == explicitMode);
        }
        CHECK(b == owner);
        CHECK(i->bitmap != front);
        CHECK(p96GetBitMapAttr(i->bitmap,P96BMA_BOARDMEMBASE) == (ULONG)owner);
        fullscreenFront = i->bitmap;
    } else {
        CHECK(i->bitmap == front && b == owner);
    }
    width=i->drawableWidth;
    height=i->drawableHeight;
    *c=b;
    ++opened;
    return RTG3D_OK;
}
static void end(APTR c) { CHECK(c==owner); ++closed; }
static BOOL depthCap = TRUE;
static BOOL biasCap = TRUE;

static BOOL sphereTest;
static unsigned sphereDraws;
enum { SPHERE_TRIANGLES = 512 };
static BOOL fogTest;
static unsigned fogDraws;
static BOOL environmentTest;
static unsigned environmentDraws;

static unsigned batchVertices(void)
{
    /* Repeat the first triangle in the window. Bitmap draws are synchronous. */
    if (sphereTest) {
        return sphereDraws ? 3 * SPHERE_TRIANGLES : 7;
    }
    return draws == 3 ? 6 : 3;
}

struct Resource {
    ULONG kind, width, levels, last, color[2], positionUploads, coordUploads;
    BOOL live;
};
static struct Resource resources[48];
static ULONG serial, firstImage, secondImage, changedImage, images, imageUploads, uniformsSeen;
static ULONG depthDraws, blendDraws;
static LONG caps(APTR c,struct RTG3DCaps* x)
{
    x->maxVertexAttributes=16; x->maxColorAttachments=1; x->maxTextureUnits=2;
    x->features = RTG3D_CAP_DRAWABLE_READBACK | (depthCap ? RTG3D_CAP_DEPTH_STENCIL : 0);
    if (biasCap) {
        x->features |= RTG3D_CAP_DEPTH_BIAS;
    }
    return 0;
}
static LONG alloc(APTR c,const struct RTG3DResourceInfo* x,RTG3DHandle* h)
{
    *h=++serial;
    CHECK(serial<48);
    resources[*h]=(struct Resource){.kind=x->kind,.width=x->width,.levels=x->levels,.live=TRUE};
    if(x->kind==RTG3D_IMAGE) {
        ++images;
        CHECK(x->format==0x8058 && (x->levels==1 || x->levels==2));
    } else {
        ULONG indexBytes = sphereTest && !sphereDraws ? 9 * sizeof(UWORD) : 0;
        CHECK(x->kind == RTG3D_BUFFER && x->byteSize == batchVertices() * 36 + indexBytes);
    }
    return 0;
}
static void drop(APTR c,RTG3DHandle h)
{
    struct Resource* r=&resources[h];
    CHECK(r->live && (!r->last || waited>=r->last));
    r->live=FALSE;
    ++freed;
}
static LONG upload(APTR c,const struct RTG3DTransfer* x)
{
    struct Resource* r=&resources[x->resource];
    CHECK(r->live);
    if(r->kind==RTG3D_IMAGE) {
        CHECK(x->level<r->levels && x->byteCount==(x->height-1)*x->rowBytes + x->width*4);
        memcpy(&r->color[x->level],x->data,4);
        ++imageUploads;
    } else if (sphereTest) {
        unsigned count = batchVertices();
        const float* v = x->data;
        if (!x->offset) {
            CHECK(x->byteCount == count * 20);
            CHECK(v[0] == -1.0f && v[1] == -1.0f && v[2] == 0.0f && v[3] == 1.0f);
            ++r->positionUploads;
        } else if (x->offset == count * 20) {
            CHECK(x->byteCount == count * 16);
            CHECK(v[0] == 1.0f && v[1] == 0.0f && v[2] == 0.0f);
            if (!sphereDraws) {
                CHECK(v[12] == 0.0f && v[13] == 1.0f && v[14] == 0.0f);
            }
            ++r->coordUploads;
        } else {
            const UWORD expected[] = {0, 1, 2, 3, 4, 5, 3, 5, 6};
            CHECK(!sphereDraws && x->offset == count * 36);
            CHECK(x->byteCount == sizeof(expected) && !memcmp(x->data, expected, sizeof(expected)));
        }
    } else if(!x->offset) {
        CHECK(x->byteCount == batchVertices() * 20);
        ++r->positionUploads;
        const ULONG colors[]={0xff0000ff,0xff00ff00,0xffff0000};
        for (unsigned i = 0; i < x->byteCount / 20; ++i) {
            const ULONG* words=x->data;
            CHECK(words[i * 5 + 4] == colors[i % 3] && words[i * 5 + 3] == 0x3f800000);
        }
        ++uploaded;
    } else {
        CHECK(x->offset == batchVertices() * 20 && x->byteCount == batchVertices() * 16);
        ++r->coordUploads;
        const float* uv=x->data;
        CHECK(uv[0]==0.25f && uv[1]==0.5f);
        if (draws%3!=2) { CHECK(uv[2]==0.75f && uv[3]==1.0f); }
    }
    return 0;
}
static unsigned readbacks;
static LONG readDrawable(APTR c, const struct RTG3DTransfer* transfer)
{
    CHECK(c == owner && transfer->resource == RTG3D_DEFAULT_DRAWABLE);
    CHECK(transfer->size == sizeof(*transfer) && !transfer->offset && !transfer->level);
    CHECK(!transfer->x && !transfer->y && transfer->width == width && transfer->height == height);
    CHECK(transfer->rowBytes == width * 4 && transfer->byteCount == width * 4 * height);
    ++readbacks;

    memset(transfer->data, 0, transfer->byteCount);
    ULONG* texels = transfer->data;
    texels[1] = 0x2497bc48UL;
    texels[(height - 1) * width + 1] = 0xf173359aUL;
    return RTG3D_OK;
}
static LONG program(APTR c,const struct RTG3DProgramInfo* p,RTG3DHandle* h)
{
    CHECK(p->sourceCount==2 && p->glslVersion==300);
    if (environmentTest) {
        const char* fragment = p->sources[1].source;
        CHECK(strstr(fragment, "texture(firstImage") && strstr(fragment, "texture(secondImage"));
        if (strstr(fragment, "min(result.rgb")) {
            *h = 47;
        } else if (strstr(fragment, "secondEnv")) {
            *h = 48;
        } else if (strstr(fragment, "result.a = texel.a;")) {
            *h = 50;
        } else {
            CHECK(strstr(fragment, "mix(result.rgb, texel.rgb, texel.a)") != NULL);
            *h = 49;
        }
        ++programs;
        return RTG3D_OK;
    }
    if (fogTest) {
        const char* fragment = p->sources[1].source;
        CHECK(strstr(fragment, "gl_FragCoord.w") && strstr(fragment, "result.rgb"));
        *h = strstr(fragment, "alphaTest") ? 46 : 45;
        ++programs;
        return RTG3D_OK;
    }
    if (sphereTest) {
        CHECK(strstr(p->sources[0].source, "normalMatrix * coordinates.xyz") != NULL);
        CHECK(strstr(p->sources[0].source, "gl_Position = combined * position") != NULL);
        CHECK(strstr(p->sources[1].source, "texture(firstImage") != NULL);
        *h = 44;
        ++programs;
        return RTG3D_OK;
    }
    CHECK(strstr(p->sources[0].source,"gl_Position = position")!=NULL);
    BOOL two=strstr(p->sources[1].source,"secondImage")!=NULL;
    CHECK(strstr(p->sources[1].source,"texture(firstImage")!=NULL);
    CHECK((strstr(p->sources[1].source, "discard") != NULL) == !two);
    CHECK((strstr(p->sources[1].source, "uniform vec4 alphaTest") != NULL) == !two);
    const char* names[] = {"SYS:fixed.vert", two?"SYS:two.frag":"SYS:alpha.frag"};
    for (unsigned i=0;i<2;++i) {
        FILE* file=fopen(names[i], "wb");
        CHECK(file && fwrite(p->sources[i].source,1,p->sources[i].length,file)==p->sources[i].length);
        if (file) fclose(file);
    }
    ++programs; *h=two ? 42:43; return 0;
}
static void deleteProgram(APTR c,RTG3DHandle h) { CHECK(h>=42 && h<=50);++deleted; }
static LONG reflect(APTR c,RTG3DHandle h,ULONG f,ULONG i,char* n,ULONG l,struct RTG3DReflection* r)
{
    if (environmentTest && f == RTG3D_UNIFORM && i < 3) {
        const char* names[] = {"secondImage", "firstImage", "secondEnv"};
        strcpy(n, names[i]);
        r->type = i == 2 ? 0x8b52 : 0x8b5e;
        r->location = 40 + i;
        r->elements = 1;
        return RTG3D_OK;
    }
    if (fogTest && f == RTG3D_UNIFORM && i < 4) {
        const char* names[] = {"fogParams", "firstImage", "fogColor", "alphaTest"};
        strcpy(n, names[i]);
        r->type = i == 1 ? 0x8b5e : 0x8b52;
        r->location = 30 + i;
        r->elements = 1;
        return RTG3D_OK;
    }
    if (h == 44 && f == RTG3D_UNIFORM && i < 4) {
        const char* names[] = {"normalMatrix", "firstImage", "modelView", "combined"};
        const ULONG types[] = {0x8b5b, 0x8b5e, 0x8b5c, 0x8b5c};
        strcpy(n, names[i]);
        r->type = types[i];
        r->location = 20 + i;
        r->elements = 1;
        return RTG3D_OK;
    }
    if (f != RTG3D_UNIFORM || i >= 2) {
        return RTG3D_INVALID;
    }
    if (h == 43 && !i) {
        strcpy(n, "alphaTest");
        r->type = 0x8b52;
        r->elements = 1;
        r->location = 13;
        return RTG3D_OK;
    }

    BOOL second=h==42 && !i;
    strcpy(n,second?"secondImage":"firstImage");
    r->type=0x8b5e; r->elements=1; r->location=second?11:7;
    return RTG3D_OK;
}
static LONG submit(APTR c,const struct RTG3DCommand* p,ULONG n,RTG3DFence* f)
{
    CHECK(n==1 && c==owner);
    if(p->kind==RTG3D_CLEAR) {
        const struct RTG3DClear* k=&p->data.clear;
        CHECK(k->mask==(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT) && k->colorWriteMask==15 && !k->target);
        CHECK(k->rect.width==width && k->rect.height==height && k->color[2]==1.f && k->depth==0.5f);
        ++clears;
    } else if (environmentTest) {
        const struct RTG3DDraw* d = &p->data.draw;
        const struct RTG3DBindings* bind = d->bindings;
        unsigned blend = environmentDraws == 1 || environmentDraws == 2;
        const ULONG expected[] = {47, 48, 48, 49, 50, 49, 49};
        CHECK(environmentDraws < sizeof(expected) / sizeof(*expected) &&
            d->program == expected[environmentDraws] && d->count == 3);
        CHECK(bind->textureCount == 2 && bind->uniformCount == 2 + blend);
        if (bind->uniformCount == 2 + blend) {
            const struct RTG3DUniform* u = bind->uniforms;
            CHECK(u[0].location == 41 && u[1].location == 40);
            if (blend) {
                const float* color = u[2].values;
                CHECK(u[2].location == 42 && u[2].byteCount == 16);
                CHECK(color[0] == (environmentDraws == 1) && color[1] == (environmentDraws == 2));
                CHECK(color[2] == 0.0f);
            }
        }
        if (environmentDraws >= 4 && bind->textureCount == 2) {
            const ULONG rgba[] = {0xffffff77, 0x112233ff, 0x111111ff};
            CHECK(environmentDraws < 7 &&
                resources[bind->textures[1].image].color[0] == rgba[environmentDraws - 4]);
        }
        resources[bind->attribs[0].buffer].last = fence + 1;
        for (unsigned i = 0; i < bind->textureCount; ++i) {
            resources[bind->textures[i].image].last = fence + 1;
        }
        ++environmentDraws;
    } else if (fogTest) {
        const struct RTG3DDraw* d = &p->data.draw;
        const struct RTG3DBindings* bind = d->bindings;
        unsigned alpha = fogDraws == 3;
        CHECK(d->program == 45 + alpha && d->count == 3);
        CHECK(bind->textureCount == 1 && bind->uniformCount == 3 + alpha);
        if (bind->uniformCount == 3 + alpha) {
            const struct RTG3DUniform* u = bind->uniforms;
            CHECK(u[0].location == 31 && (!alpha || u[1].location == 33));
            CHECK(u[1 + alpha].location == 32 && u[2 + alpha].location == 30);
            CHECK(u[1 + alpha].byteCount == 16 && u[2 + alpha].byteCount == 16);
            const float* color = u[1 + alpha].values;
            const float* params = u[2 + alpha].values;
            CHECK(color[0] == 1.0f && color[1] == 0.0f && color[2] == 127.0f / 255.0f);
            CHECK(color[3] == (fogDraws == 0 || fogDraws == 3));
            CHECK(params[0] == (fogDraws == 0 ? 1.25f : 0.0f));
            CHECK(params[1] == (fogDraws == 0 ? -0.25f : 0.0f));
            CHECK(params[2] == (fogDraws == 1 ? -0.5f * 1.442695041f : 0.0f));
            CHECK(params[3] == (fogDraws == 2 ? -0.25f * 1.442695041f : 0.0f));
        }
        resources[bind->attribs[0].buffer].last = fence + 1;
        resources[bind->textures[0].image].last = fence + 1;
        ++fogDraws;
    } else if (sphereTest) {
        const struct RTG3DDraw* d = &p->data.draw;
        const struct RTG3DBindings* bind = d->bindings;
        CHECK(d->program == 44 && d->count == (sphereDraws ? 3 * SPHERE_TRIANGLES : 9));
        CHECK(!!d->indexBuffer == !sphereDraws);
        CHECK(bind->textureCount == 1 && bind->uniformCount == 4);
        if (bind->uniformCount == 4) {
            const struct RTG3DUniform* u = bind->uniforms;
            CHECK(u[0].location == 21 && u[1].location == 23 && u[2].location == 22 && u[3].location == 20);
            CHECK(u[1].byteCount == 64 && u[2].byteCount == 64 && u[3].byteCount == 36);
            const float* combined = u[1].values;
            const float* modelView = u[2].values;
            const float* normal = u[3].values;
            CHECK(combined[0] == (sphereDraws ? 6.0f : 3.0f));
            CHECK(modelView[0] == (sphereDraws ? 2.0f : 1.0f));
            CHECK(normal[0] == (sphereDraws ? 0.5f : 1.0f));
        }

        struct Resource* verts = &resources[bind->attribs[0].buffer];
        CHECK(verts->positionUploads == 1 && verts->coordUploads == 1);
        verts->last = fence + 1;
        ++sphereDraws;
    } else {
        const struct RTG3DDraw* d=&p->data.draw;
        unsigned pass=draws%3,units=pass==2?1:2;
        CHECK(p->kind==RTG3D_DRAW && d->program==(units==2?42:43) && !d->target);
        CHECK(d->count == batchVertices() && d->instanceCount == 1 && d->primitive == GL_TRIANGLES);
        CHECK(d->raster->viewport.width==width && d->raster->viewport.height==height);
        CHECK((d->raster->flags&RTG3D_RASTER_DEPTH_TEST) && d->raster->depthCompare==GL_LEQUAL);
        CHECK(!!(d->raster->flags&RTG3D_RASTER_DEPTH_WRITE)==(pass!=2));
        CHECK(d->raster->depthNear==0.25f && d->raster->depthFar==0.75f);
        CHECK(d->raster->colorWriteMask==(pass==2?5:15));
        if (pass < 2) {
            CHECK(d->raster->flags & RTG3D_RASTER_DEPTH_BIAS);
            CHECK(d->raster->size == sizeof(struct RTG3DDepthBiasRaster));
            if (d->raster->size == sizeof(struct RTG3DDepthBiasRaster)) {
                const struct RTG3DDepthBiasRaster* state = (const void*)d->raster;
                CHECK(state->factor == (pass ? -0.5f : 1.25f));
                CHECK(state->units == (pass ? 3.0f : -2.0f));
            }
        } else {
            CHECK(!(d->raster->flags & RTG3D_RASTER_DEPTH_BIAS));
            CHECK(d->raster->size == sizeof(*d->raster));
        }
        ++depthDraws;
        CHECK((d->raster->flags&RTG3D_RASTER_BLEND) && d->raster->blendSrcRGB==GL_SRC_ALPHA &&
            d->raster->blendDestRGB==GL_ONE_MINUS_SRC_ALPHA && d->raster->blendSrcAlpha==GL_ONE &&
            d->raster->blendDestAlpha==GL_ZERO && d->raster->blendEquationRGB==0x8006);
        ++blendDraws;
        const struct RTG3DBindings* bind=d->bindings;
        CHECK(bind->textureCount == units && bind->uniformCount == 2);
        if (pass == 2 && bind->uniformCount == 2) {
            const struct RTG3DUniform* alpha = &bind->uniforms[1];
            CHECK(alpha->location == 13 && alpha->elements == 1 && alpha->byteCount == 4 * sizeof(float));
            if (alpha->byteCount == 4 * sizeof(float)) {
                const float* values = alpha->values;
                CHECK(values[0] == 0.375f && values[1] == 0.0f && values[2] == 1.0f && values[3] == 1.0f);
            }
        }
        for (unsigned i = 0; i < bind->textureCount && i < bind->uniformCount; ++i) {
            const struct RTG3DTextureBinding* t=&bind->textures[i];
            const struct RTG3DUniform* u=&bind->uniforms[i];
            struct Resource* r=&resources[t->image];
            CHECK(t->unit==i && r->live && r->kind==RTG3D_IMAGE);
            CHECK(u->location==(i?11:7) && u->byteCount==4 && *(ULONG*)u->values==i);
            ++uniformsSeen;
            if(!i) {
                CHECK(t->minFilter == (pass == 1 ? GL_NEAREST : GL_LINEAR_MIPMAP_LINEAR));
                CHECK(r->levels == 2 && r->color[1] == 0xffffffff);
                CHECK(r->color[0]==(pass==2?0x00ff00ff:0xff0000ff));
                if(pass==0) firstImage=t->image;
                if(pass==1) CHECK(t->image==firstImage);
                if(pass==2) { changedImage=t->image; CHECK(changedImage!=firstImage && resources[firstImage].live && resources[secondImage].live); }
            } else {
                CHECK(t->minFilter==GL_NEAREST && r->color[0]==0x0000ffff);
                if(!pass) secondImage=t->image;
                else CHECK(secondImage==t->image);
            }
            r->last=fence+1;
        }
        struct Resource* verts=&resources[bind->attribs[0].buffer];
        CHECK(verts->positionUploads == 1 && verts->coordUploads == 1 &&
            bind->attribs[2].offset == batchVertices() * 20 && bind->attribs[2].stride == 16);
        verts->last=fence+1;
        ++draws;
    }
    *f=++fence;return 0;
}
static LONG wait(APTR c,RTG3DFence f) { CHECK(f && f<=fence); if(f>waited) waited=f;return 0; }
static LONG present(APTR c,const struct RTG3DPresentInfo* p, RTG3DFence* f)
{
    if (busyPresent) {
        CHECK(p->after == fence && waited < fence);
        busyPresent = FALSE;
        retryFence = fence;
        return RTG3D_BUSY;
    }
    if (retryFence) {
        CHECK(fence == retryFence && waited == retryFence);
        retryFence = 0;
    } else {
        CHECK(waited < fence);
    }
    CHECK(p->after==fence && p->sourceRect.width==width && p->sourceRect.height==height);
    CHECK(p96GetBitMapAttr(p->bitmap,P96BMA_BOARDMEMBASE)==(ULONG)owner);
    if (fullscreenTest) {
        CHECK(p->bitmap == fullscreenFront);
    } else {
        CHECK(p->bitmap == front);
    }
    ++presents;*f=++fence;return 0;
}
static const struct RTG3DOperations ops={sizeof(ops),1,begin,end,caps,alloc,drop,upload,readDrawable,
    program,deleteProgram,reflect,submit,wait,wait,present};

static void triangle(void)
{
    glBegin(GL_TRIANGLES);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB,0.25f,0.5f);
    glMultiTexCoord2fARB(GL_TEXTURE1_ARB,0.75f,1.0f);
    glColor4ub(255,0,0,255);glVertex2f(-1,-1);
    glColor4ub(0,255,0,255);glVertex2f(1,-1);
    glColor4ub(0,0,255,255);glVertex2f(0,1);
    glEnd();
}
static void frame(BOOL windowed)
{
    CHECK(!strcmp((const char*)glGetString(GL_RENDERER),"Picasso96 RTG3D"));
    glViewport(0,0,width,height);
    glDisable(GL_CULL_FACE);
    glClearColor(0,0,1,1);
    glClearDepth(0.5);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    GLuint names[2];
    glGenTextures(2,names);
    GLubyte red[16]={255,0,0,255};
    ULONG white=0xffffffff,blue=0x0000ffff,green=0x00ff00ff;
    for(unsigned i=0;i<2;i++) {
        glActiveTextureARB(GL_TEXTURE0_ARB+i);
        glBindTexture(GL_TEXTURE_2D,names[i]);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,i?GL_NEAREST:GL_LINEAR_MIPMAP_LINEAR);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,i?1:2,i?1:2,0,GL_RGBA,GL_UNSIGNED_BYTE,i?(void*)&blue:red);
        if(!i) glTexImage2D(GL_TEXTURE_2D,1,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,&white);
        glEnable(GL_TEXTURE_2D);
    }
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthRange(0.25,0.75);
    glEnable(GL_BLEND); glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ONE,GL_ZERO);

    GLint func = 0;
    glGetIntegerv(GL_ALPHA_TEST_FUNC, &func);
    CHECK(func == GL_ALWAYS);
    glEnable(GL_ALPHA_TEST);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.25f, -2.0f);
    triangle();
    if (windowed) {
        triangle();
    }

    glPolygonOffset(-0.5f, 3.0f);
    glActiveTextureARB(GL_TEXTURE0_ARB);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    triangle();

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glActiveTextureARB(GL_TEXTURE1_ARB);
    glDisable(GL_POLYGON_OFFSET_FILL);
    CHECK(glGetError() == GL_NO_ERROR);

    glDeleteTextures(1,&names[1]); glDisable(GL_TEXTURE_2D);
    glActiveTextureARB(GL_TEXTURE0_ARB);
    glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,&green);
    glAlphaFunc(GL_GEQUAL, 0.375f);
    glDepthMask(GL_FALSE); glColorMask(GL_TRUE,GL_FALSE,GL_TRUE,GL_FALSE);
    triangle();
    glDisable(GL_ALPHA_TEST);
    glDeleteTextures(1,names);

    ULONG bottom = 0, top = 0;
    unsigned priorReadbacks = readbacks, priorPresents = presents;
    glReadPixels(1, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &bottom);
    glReadPixels(1, height - 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &top);
    CHECK(resources[firstImage].live && resources[secondImage].live && resources[changedImage].live);
    CHECK(readbacks == priorReadbacks + 2 && presents == priorPresents);
    CHECK(bottom == 0x2497bc48UL && top == 0xf173359aUL);
    CHECK(glGetError() == GL_NO_ERROR);

    mglSwitchDisplay();
    CHECK(glGetError()==GL_NO_ERROR);
    CHECK(waited == fence);
    mglDeleteContext();
}

static void environmentFrame(void)
{
    GLuint textures[2];
    ULONG white = 0xffffffff;
    glGenTextures(2, textures);
    for (unsigned i = 0; i < 2; ++i) {
        glActiveTextureARB(GL_TEXTURE0_ARB + i);
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &white);
        glEnable(GL_TEXTURE_2D);
    }
    glDisable(GL_CULL_FACE);

    GLfloat red[] = {1, 0, 0, 1}, green[] = {0, 1, 0, 1};
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
    triangle();
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_BLEND);
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, red);
    triangle();
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, green);
    triangle();
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_DECAL);
    triangle();

    /* Partial replacements must keep the first stage active. */
    ULONG texel = 0x11223377;
    GLint formats[] = {GL_ALPHA, GL_RGB, GL_LUMINANCE};
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    for (unsigned i = 0; i < 3; ++i) {
        glTexImage2D(GL_TEXTURE_2D, 0, formats[i], 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &texel);
        triangle();
    }
    mglSwitchDisplay();

    CHECK(environmentDraws == 7 && glGetError() == GL_NO_ERROR);
    glDeleteTextures(2, textures);
    mglDeleteContext();
}

static void fogFrame(void)
{
    GLuint texture;
    ULONG white = 0xffffffff;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &white);
    glEnable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);

    GLfloat color[] = {1, 0, 0.5f, 0};
    glFogfv(GL_FOG_COLOR, color);
    glFogf(GL_FOG_START, 1);
    glFogf(GL_FOG_END, 5);
    glFogf(GL_FOG_MODE, GL_LINEAR);
    glEnable(GL_FOG);
    triangle();
    glFogf(GL_FOG_MODE, GL_EXP);
    glFogf(GL_FOG_DENSITY, 0.5f);
    triangle();
    glFogf(GL_FOG_MODE, GL_EXP2);
    triangle();
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    glFogf(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_END, 1);
    triangle();
    glDisable(GL_FOG);
    mglSwitchDisplay();
    CHECK(fogDraws == 4 && glGetError() == GL_NO_ERROR);
    glDeleteTextures(1, &texture);
    mglDeleteContext();
}

static void sphereFrame(void)
{
    GLuint texture;
    ULONG white = 0xffffffff;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &white);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
    glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
    glDisable(GL_CULL_FACE);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glScalef(3, 1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    /* Merge different primitives, then split on a modelview change. */
    glNormal3f(1, 0, 0);
    triangle();
    glBegin(GL_QUADS);
    glNormal3f(0, 1, 0);
    glVertex2f(-1, -1);
    glVertex2f(1, -1);
    glVertex2f(1, 1);
    glVertex2f(-1, 1);
    glEnd();

    glScalef(2, 1, 1);
    glNormal3f(1, 0, 0);
    /* Compatible draws can exceed a single legacy vertex batch. */
    for (unsigned i = 0; i < SPHERE_TRIANGLES; ++i) {
        triangle();
    }
    glLoadIdentity();
    mglSwitchDisplay();
    CHECK(sphereDraws == 2 && glGetError() == GL_NO_ERROR);
    glDeleteTextures(1, &texture);
    mglDeleteContext();
}

static ULONG wantedMode;
static unsigned listed;
static BOOL foundMode, stopAtMode;

static GLboolean inspectMode(MGLScreenMode *mode)
{
    ++listed;
    CHECK(p96GetModeIDAttr(mode->id, P96IDA_ISP96));
    CHECK(p96GetModeIDAttr(mode->id, P96IDA_BOARDNUMBER) == p96GetModeIDAttr(wantedMode, P96IDA_BOARDNUMBER));
    RGBFTYPE format = p96GetModeIDAttr(mode->id, P96IDA_RGBFORMAT);
    CHECK(format == RGBFB_R5G6B5PC || format == RGBFB_B8G8R8A8);
    if ((ULONG)mode->id == wantedMode) {
        foundMode = TRUE;
        return stopAtMode;
    }
    return GL_FALSE;
}

static void checkEnumeration(ULONG selected, BOOL expected)
{
    unsigned priorOpens = opened, priorCloses = closed;
    wantedMode = selected;
    listed = 0;
    foundMode = FALSE;
    stopAtMode = FALSE;
    CHECK((ULONG)mglGetSupportedScreenModes(inspectMode) == MGL_SM_BESTMODE);
    CHECK(expected ? (listed > 1 && foundMode) : (!listed && !foundMode));
    printf("Enumerated %u P96 modes, requested %08lx %s, %u provider opens\n",
        listed, selected, foundMode ? "present" : "absent", opened - priorOpens);
    stopAtMode = TRUE;
    CHECK((ULONG)mglGetSupportedScreenModes(inspectMode) == (expected ? selected : MGL_SM_BESTMODE));
    CHECK(priorOpens == opened && priorCloses == closed);
}

int main(int argc, char **argv)
{
    GfxBase=(APTR)OpenLibrary("graphics.library",39);
    IntuitionBase=(APTR)OpenLibrary("intuition.library",39);
    P96Base=OpenLibrary("Picasso96API.library",2);
    RTG3DBase=OpenLibrary("rtg3d.library",1);
    if (!GfxBase || !IntuitionBase || !P96Base || !RTG3DBase || !MiniGLOpen()) { puts("missing library");return 20; }
    RGBFTYPE format = argc == 2 && !strcmp(argv[1], "BGRA32") ? RGBFB_B8G8R8A8 : RGBFB_R5G6B5PC;
    struct Screen *s=NULL;
    ULONG mode=INVALID_ID;
    while ((mode=NextDisplayInfo(mode))!=INVALID_ID) {
        if(p96GetModeIDAttr(mode,P96IDA_ISP96) && p96GetModeIDAttr(mode,P96IDA_WIDTH)==640 &&
            p96GetModeIDAttr(mode,P96IDA_RGBFORMAT)==format) {
            s=OpenScreenTags(NULL,SA_DisplayID,mode,SA_Depth,p96GetModeIDAttr(mode,P96IDA_DEPTH),SA_Quiet,TRUE,TAG_DONE);
            if(s) break;
        }
    }
    if(!s) {puts("missing 640x480 P96 screen");return 20;}
    front=s->RastPort.BitMap;
    owner=(APTR)p96GetBitMapAttr(front,P96BMA_BOARDMEMBASE);
    struct RTG3DProvider p={sizeof(p),1,(CONST_STRPTR)"graphics.library",owner,owner,&ops,
        p96GetModeIDAttr(mode,P96IDA_BOARDNUMBER)};
    BOOL hasQuery = RTG3DBase->lib_NegSize >= 54 &&
        (RTG3DBase->lib_Version > 1 || RTG3DBase->lib_Revision >= 1);
    checkEnumeration(mode, FALSE);
    CHECK(!mglCreateContextFromBitMap(front) && !opened);
    CHECK(RTG3DRegisterProvider(&p)==0);
    checkEnumeration(mode, hasQuery);
    mglChooseNumberOfBuffers(2);
    if(mglCreateContextFromBitMap(front)) frame(FALSE); else CHECK(0);
    struct Window* w=OpenWindowTags(NULL,WA_CustomScreen,(ULONG)s,WA_InnerWidth,64,WA_InnerHeight,48,
        WA_Borderless,TRUE,TAG_DONE);
    CHECK(RTG3DUnregisterProvider(&p)==0);
    ++p.boardNumber;
    CHECK(RTG3DRegisterProvider(&p)==0);
    checkEnumeration(mode, FALSE);
    CHECK(w && !mglCreateContextFromWindow(w) && opened==1);
    CHECK(RTG3DUnregisterProvider(&p)==0);
    --p.boardNumber;
    CHECK(RTG3DRegisterProvider(&p)==0);
    if(w && mglCreateContextFromWindow(w)) frame(TRUE); else CHECK(0);
    CHECK(opened==2 && closed==2 && uploaded==6 && clears==2 && draws==6 &&
        programs==4 && deleted==4 && presents==2 && freed==12 && images==6 && imageUploads==10 && uniformsSeen==10 && depthDraws==6 && blendDraws==6);
    depthCap=FALSE;
    if(mglCreateContextFromBitMap(front)) {
        glEnable(GL_DEPTH_TEST);
        triangle();
        CHECK(glGetError()==GL_INVALID_OPERATION && draws==6);
        mglDeleteContext();
    } else CHECK(0);
    depthCap = TRUE;
    biasCap = FALSE;
    if (mglCreateContextFromBitMap(front)) {
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.0f, 1.0f);
        triangle();
        CHECK(glGetError() == GL_INVALID_OPERATION && draws == 6);
        mglDeleteContext();
    } else {
        CHECK(0);
    }
    biasCap = TRUE;
    sphereTest = TRUE;
    if (w && mglCreateContextFromWindow(w)) {
        sphereFrame();
    } else {
        CHECK(0);
    }
    sphereTest = FALSE;
    fogTest = TRUE;
    unsigned formerPrograms = programs, formerDeleted = deleted;
    if (w && mglCreateContextFromWindow(w)) {
        fogFrame();
        CHECK(programs == formerPrograms + 2 && deleted == formerDeleted + 2);
    } else {
        CHECK(0);
    }
    fogTest = FALSE;
    environmentTest = TRUE;
    formerPrograms = programs;
    formerDeleted = deleted;
    if (w && mglCreateContextFromWindow(w)) {
        environmentFrame();
        CHECK(programs == formerPrograms + 4 && deleted == formerDeleted + 4);
    } else {
        CHECK(0);
    }
    environmentTest = FALSE;
    if (w) {
        CloseWindow(w);
    }

    fullscreenTest = TRUE;
    explicitMode = mode;
    GLint actualWidth = -1, actualHeight = -1;
    unsigned formerPresents = presents, formerOpens = opened, formerCloses = closed;
    APTR explicitContext = mglCreateContextFromID(mode, &actualWidth, &actualHeight);
    CHECK(explicitContext && opened == formerOpens + 1);
    if (explicitContext) {
        checkEnumeration(mode, hasQuery);
        struct Window *win = mglGetInputWindowHandle();
        CHECK(win && win == mglGetWindowHandle());
        if (win) {
            fullscreenScreen = win->WScreen;
            CHECK(fullscreenScreen && GetVPModeID(&fullscreenScreen->ViewPort) == mode);
            CHECK(fullscreenScreen && fullscreenScreen->RastPort.BitMap == fullscreenFront);
            CHECK((win->Flags & (WFLG_BORDERLESS | WFLG_BACKDROP)) == (WFLG_BORDERLESS | WFLG_BACKDROP));
            CHECK(ModifyIDCMP(win, IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS) && win->UserPort);
            CHECK(win->Width == actualWidth && win->Height == actualHeight);
        }
        CHECK(actualWidth == width && actualHeight == height);
        CHECK(!strcmp((const char *)glGetString(GL_RENDERER), "Picasso96 RTG3D"));
        glClearColor(0,0,1,1);
        glClearDepth(0.5);

        mglEnableSync(GL_FALSE);
        ULONG before = waited;
        for (unsigned i = 0; i < 12; ++i) {
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            mglSwitchDisplay();
            CHECK(glGetError() == GL_NO_ERROR && presents == formerPresents + i + 1);
            CHECK(waited == before);
        }
        glFinish();
        CHECK(waited == fence);

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        busyPresent = TRUE;
        mglSwitchDisplay();
        CHECK(glGetError() == GL_NO_ERROR && !busyPresent && presents == formerPresents + 13);
        CHECK(waited == fence - 1);

        mglEnableSync(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        mglSwitchDisplay();
        CHECK(glGetError() == GL_NO_ERROR && waited == fence);

        mglEnableSync(GL_FALSE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        mglSwitchDisplay();
        CHECK(glGetError() == GL_NO_ERROR && waited < fence);
        mglDeleteContext();
        CHECK(closed == formerCloses + 1 && waited == fence);
        ULONG key = LockIBase(0);
        BOOL stillOpen = FALSE;
        for (struct Screen *scan = IntuitionBase->FirstScreen; scan; scan = scan->NextScreen) {
            if (scan == fullscreenScreen) stillOpen = TRUE;
        }
        UnlockIBase(key);
        CHECK(!stillOpen);
    }
    mglChooseWindowMode(GL_FALSE);
    mglChoosePixelDepth(p96GetModeIDAttr(mode, P96IDA_DEPTH));
    automatic = TRUE;
    mglChooseNumberOfBuffers(1);
    actualWidth = 640;
    actualHeight = 480;
    APTR best = mglCreateContextFromID(MGL_SM_BESTMODE, &actualWidth, &actualHeight);
    CHECK((best != NULL) == hasQuery);
    if (best) {
        struct Window *win = mglGetInputWindowHandle();
        CHECK(win && GetVPModeID(&win->WScreen->ViewPort) != INVALID_ID);
        CHECK(win && win->Width == 640 && win->Height == 480);
        CHECK(!strcmp((const char *)glGetString(GL_RENDERER), "Picasso96 RTG3D"));
        glClearColor(0, 0, 1, 1);
        glClearDepth(0.5);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        mglSwitchDisplay();
        CHECK(glGetError() == GL_NO_ERROR && waited == fence);
        mglDeleteContext();
    }
    CHECK(opened == formerOpens + 1 + hasQuery && closed == formerCloses + 1 + hasQuery);
    printf("Automatic fullscreen selection %s on rtg3d.library %u.%u\n",
        best ? "opened" : "unavailable", RTG3DBase->lib_Version, RTG3DBase->lib_Revision);
    automatic = FALSE;
    CHECK(RTG3DUnregisterProvider(&p)==0);
    checkEnumeration(mode, FALSE);
    actualWidth = actualHeight = -1;
    CHECK(!mglCreateContextFromID(mode, &actualWidth, &actualHeight));
    CHECK(!actualWidth && !actualHeight && opened == formerOpens + 1 + hasQuery);
    actualWidth = actualHeight = -1;
    CHECK(!mglCreateContextFromID(0x00008000, &actualWidth, &actualHeight));
    CHECK(!actualWidth && !actualHeight && opened == formerOpens + 1 + hasQuery);
    CloseScreen(s);
    printf("MiniGL V29 RTG3D: %u checks, %u errors, opens %u closes %u, clears %u draws %u presents %u uploads %u\n",
       checks,errors,opened,closed,clears,draws,presents,uploaded);
    printf("Image resources %u image-level transfers %u reflected sampler checks %u depth %u blend %u frees %u\n",images,imageUploads,uniformsSeen,depthDraws,blendDraws,freed);
    MiniGLClose();
    CloseLibrary(RTG3DBase);CloseLibrary(P96Base);CloseLibrary((APTR)IntuitionBase);CloseLibrary((APTR)GfxBase);
    return errors?20:0;
}
