/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

enum { TEST_WIDTH = 96, TEST_HEIGHT = 48 };

struct Sample {
    const char* name;
    unsigned x, y;
    unsigned char red, green, blue;
};

/* All coordinates are lower-left OpenGL coordinates, measured at pixel centers. */
static const struct Sample firstSamples[] = {
    {"clear guard", 4, 4, 0, 0, 255},
    {"red before update", 18, 30, 255, 0, 0},
    {"green after update", 64, 32, 0, 255, 0},
    {"lower orientation guard", 64, 14, 255, 0, 0},
    {"upper clear guard", 92, 45, 0, 0, 255}
};
static const struct Sample blendedSamples[] = {
    {"half-alpha green over red", 32, 20, 127, 128, 0},
    {"unchanged red", 18, 30, 255, 0, 0},
    {"unchanged green", 64, 32, 0, 255, 0},
    {"outside geometry", 4, 4, 0, 0, 255}
};

static void rectangle(int left, int bottom, int right, int top, float z)
{
    const GLfloat x0 = 2.0f * left / TEST_WIDTH - 1.0f;
    const GLfloat x1 = 2.0f * right / TEST_WIDTH - 1.0f;
    const GLfloat y0 = 2.0f * bottom / TEST_HEIGHT - 1.0f;
    const GLfloat y1 = 2.0f * top / TEST_HEIGHT - 1.0f;

    glBegin(GL_TRIANGLES);
    glTexCoord2f(0.5f, 0.5f);
    glVertex3f(x0, y0, z);
    glVertex3f(x1, y0, z);
    glVertex3f(x1, y1, z);
    glVertex3f(x0, y0, z);
    glVertex3f(x1, y1, z);
    glVertex3f(x0, y1, z);
    glEnd();
}

static GLuint texturedFrame(int depth, unsigned width, unsigned height)
{
    const GLubyte red[] = {255, 0, 0, 255};
    const GLubyte green[] = {0, 255, 0, 255};
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DITHER);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glClearColor(0, 0, 1, 1);
    glClearDepth(1.0);
    if (depth) {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
    }
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | (depth ? GL_DEPTH_BUFFER_BIT : 0));
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glEnable(GL_TEXTURE_2D);
    glColor4ub(255, 255, 255, 255);
    rectangle(8, 8, 88, 40, 0.0f);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, green);
    rectangle(56, 26, 80, 38, -0.5f);
    if (depth) {
        rectangle(12, 12, 44, 36, 0.5f);
    }
    return texture;
}

static void blendedFrame(GLuint texture)
{
    const GLubyte greenHalf[] = {0, 255, 0, 128};
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, greenHalf);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    rectangle(24, 16, 40, 26, -0.75f);
    glDeleteTextures(1, &texture);
}
