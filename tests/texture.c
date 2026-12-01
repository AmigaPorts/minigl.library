/* SPDX-License-Identifier: MPL-2.0 */
#include <proto/minigl.h>
#include <stdio.h>

enum { WIDTH = 64, HEIGHT = 48 };

static void drawStrip(GLfloat left, GLfloat right)
{
    glBegin(GL_TRIANGLES);
    glVertex2f(left, -1.0f);
    glVertex2f(right, -1.0f);
    glVertex2f(right, 1.0f);
    glVertex2f(left, -1.0f);
    glVertex2f(right, 1.0f);
    glVertex2f(left, 1.0f);
    glEnd();
}

static int checkTextureOrder(void)
{
    static const GLubyte red[] = { 255, 0, 0, 255 };
    static const GLubyte green[] = { 0, 255, 0, 255 };
    GLubyte row[WIDTH][4] = { 0 };
    GLuint texture;

    glViewport(0, 0, WIDTH, HEIGHT);
    glDisable(GL_CULL_FACE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glEnable(GL_TEXTURE_2D);
    glColor4ub(255, 255, 255, 255);

    drawStrip(-1.0f, -0.5f);
    drawStrip(-0.5f, 0.0f);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, green);
    drawStrip(0.0f, 0.5f);
    drawStrip(0.5f, 1.0f);
    glDeleteTextures(1, &texture);
    glFinish();

    glReadPixels(0, HEIGHT / 2, WIDTH, 1, GL_RGBA, GL_UNSIGNED_BYTE, row);
    GLenum error = glGetError();
    unsigned differences = 0;
    for (unsigned x = 0; x < WIDTH; ++x) {
        const GLubyte* expected = x < WIDTH / 2 ? red : green;
        if (row[x][0] != expected[0] || row[x][1] != expected[1] || row[x][2] != expected[2]) {
            ++differences;
        }
    }

    printf("Texture update and deletion across queued draws: %u of %u pixels differ, GL error %u\n",
        differences, WIDTH, (unsigned)error);
    return differences == 0 && error == GL_NO_ERROR;
}

int main(void)
{
    if (!MiniGLOpen()) {
        return 20;
    }

    mglChooseWindowMode(GL_TRUE);
    mglChoosePixelDepth(16);
    mglChooseNumberOfBuffers(2);
    int passed = 0;
    if (mglCreateContext(80, 80, WIDTH, HEIGHT)) {
        passed = checkTextureOrder();
        mglDeleteContext();
    }

    MiniGLClose();
    return passed ? 0 : 20;
}
