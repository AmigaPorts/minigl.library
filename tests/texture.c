/* SPDX-License-Identifier: MPL-2.0 */
#include <proto/minigl.h>
#include <stdio.h>

enum { WIDTH = 64, HEIGHT = 48 };

static void drawTriangles(GLfloat left, GLfloat right)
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

static void drawStrip(GLfloat left, GLfloat right)
{
    glBegin(GL_TRIANGLE_STRIP);
    glVertex2f(left, -1.0f);
    glVertex2f(right, -1.0f);
    glVertex2f(left, 1.0f);
    glVertex2f(right, 1.0f);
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

    /* Exercise both orders of indexed and independent triangles within a
     * single textured draw, then retire the texture before submission. */
    drawTriangles(-1.0f, -0.5f);
    drawStrip(-0.5f, 0.0f);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, green);
    drawStrip(0.0f, 0.5f);
    drawTriangles(0.5f, 1.0f);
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

static int checkPerspective(unsigned units, unsigned left_w, unsigned right_w)
{
    static const BYTE corners[][2] = { {-1,-1}, {1,-1}, {1,1}, {-1,-1}, {1,1}, {-1,1} };
    GLubyte row[WIDTH][4];
    unsigned wrong = 0;
    unsigned samples = 0;

    glClear(GL_COLOR_BUFFER_BIT);
    glBegin(GL_TRIANGLES);
    for (unsigned i = 0; i < 6; ++i) {
        int x = corners[i][0];
        GLfloat w = x < 0 ? left_w : right_w;
        GLfloat s = x < 0 ? 0.0f : 1.0f;
        glMultiTexCoord2fARB(GL_TEXTURE0_ARB, s, 0.5f);
        glMultiTexCoord2fARB(GL_TEXTURE1_ARB, s, 0.5f);
        glVertex4f(x * w, corners[i][1] * w, 0, w);
    }
    glEnd();
    glFinish();

    for (unsigned y = 2; y < HEIGHT - 2; y += 3) {
        glReadPixels(0, y, WIDTH, 1, GL_RGBA, GL_UNSIGNED_BYTE, row);
        for (unsigned x = 2; x < WIDTH - 2; ++x) {
            /* s reaches 0.5 at window fraction right_w / (left_w + right_w). */
            int left = (2 * x + 1) * (left_w + right_w) < 2 * WIDTH * right_w;
            unsigned red = units == 0 || left ? 255 : 0;
            unsigned green = units < 2 || left ? 255 : 0;
            unsigned blue = units == 0 || !left ? 255 : 0;

            if (row[x][0] != red || row[x][1] != green || row[x][2] != blue) {
                ++wrong;
            }
            ++samples;
        }
    }

    GLenum error = glGetError();
    printf("%u texture units, clip W %u to %u: %u of %u pixels differ, GL error %u\n",
        units, left_w, right_w, wrong, samples, (unsigned)error);
    return wrong == 0 && error == GL_NO_ERROR;
}

static int checkTextureInterpolation(void)
{
    static const GLubyte texels[][8] = {
        { 255, 255, 0, 255, 0, 255, 255, 255 },
        { 255, 255, 255, 255, 255, 0, 255, 255 }
    };
    GLuint textures[2];
    int passed = 1;

    glGenTextures(2, textures);
    for (unsigned i = 0; i < 2; ++i) {
        glActiveTextureARB(GL_TEXTURE0_ARB + i);
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels[i]);
        glDisable(GL_TEXTURE_2D);
    }

    glColor4ub(255, 255, 255, 255);
    for (unsigned units = 0; units <= 2; ++units) {
        if (units) {
            glActiveTextureARB(GL_TEXTURE0_ARB + units - 1);
            glEnable(GL_TEXTURE_2D);
        }
        passed &= checkPerspective(units, 1, 1);
        passed &= checkPerspective(units, 32, 32);
        passed &= checkPerspective(units, 4, 16);
    }
    glDeleteTextures(2, textures);
    return passed;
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
        passed &= checkTextureInterpolation();
        mglDeleteContext();
    }

    MiniGLClose();
    return passed ? 0 : 20;
}
