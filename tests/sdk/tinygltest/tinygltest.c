// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file tinygltest.c
 * @brief Checks TinyGL on DOS64.
 *
 * Draws off the screen, in a buffer of 16 bits a pixel, and checks its pixels: clearing, a triangle, depth, a display
 * list, a texture, lighting and selection. Then it draws on the screen through DOS64's driver and reads the screen
 * back.
 */

#include <dos64.h>
#include <GL/dos64gl.h>
#include <GL/oscontext.h>
#include <stdio.h>
#include <stdlib.h>

#define SIZE 64

static unsigned short pixels[SIZE * SIZE];
static int            failures;

static void check(int passed, const char *what)
{
    if(passed) return;

    printf("tinygltest: %s failed\n", what);
    failures++;
}

static unsigned short at(int x, int y) { return pixels[y * SIZE + x]; }

/* A square over the middle half of the picture, at depth z. */
static void square(float z)
{
    glBegin(GL_QUADS);
    glVertex3f(-0.5f, -0.5f, z);
    glVertex3f(0.5f, -0.5f, z);
    glVertex3f(0.5f, 0.5f, z);
    glVertex3f(-0.5f, 0.5f, z);
    glEnd();
}

static void clear(void) { glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); }

static void check_drawing(void)
{
    static unsigned char texels[256 * 256 * 3];
    static unsigned int  selected[16];
    GLuint               list, texture;
    int                  i;

    glViewport(0, 0, SIZE, SIZE);
    glShadeModel(GL_FLAT);
    glClearColor(0, 0, 1, 1);
    clear();
    check(at(0, 0) == 0x001F && at(32, 32) == 0x001F, "clearing");

    glColor3f(1, 0, 0);
    square(0);
    check((at(32, 32) & 0xF800) >= 0xF000 && !(at(32, 32) & 0x07FF) && at(4, 4) == 0x001F, "a quad");

    /* Nearer covers farther, whichever is drawn first. */
    glColor3f(0, 1, 0);
    square(0.5f);
    check((at(32, 32) & 0xF800) >= 0xF000, "the depth buffer");
    square(-0.5f);
    check((at(32, 32) & 0x07E0) >= 0x0780 && !(at(32, 32) & 0xF81F), "a nearer quad");

    list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    glColor3f(1, 1, 1);
    square(0);
    glEndList();
    clear();
    check(at(32, 32) == 0x001F, "compiling a list without drawing");
    glCallList(list);
    check(at(32, 32) >= 0xF79E, "a display list");

    for(i = 0; i < 256 * 256; i++) texels[i * 3 + 1] = 255;

    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, 3, 256, 256, 0, GL_RGB, GL_UNSIGNED_BYTE, texels);
    glEnable(GL_TEXTURE_2D);
    clear();
    glBegin(GL_TRIANGLES);
    glTexCoord2f(0, 0);
    glVertex3f(-0.5f, -0.5f, 0);
    glTexCoord2f(1, 0);
    glVertex3f(0.5f, -0.5f, 0);
    glTexCoord2f(0.5f, 1);
    glVertex3f(0, 0.5f, 0);
    glEnd();
    check((at(32, 32) & 0x07E0) >= 0x0780 && !(at(32, 32) & 0xF81F), "a texture");
    glDisable(GL_TEXTURE_2D);

    /* The default light shines along the normal: a grey material stays grey. */
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    clear();
    glNormal3f(0, 0, 1);
    square(0);
    check(at(32, 32) != 0x001F && (at(32, 32) >> 11) > 16 && (at(32, 32) >> 11) < 31, "lighting");
    glDisable(GL_LIGHTING);

    glSelectBuffer(16, selected);
    glRenderMode(GL_SELECT);
    glInitNames();
    glPushName(7);
    square(0);
    check(glRenderMode(GL_RENDER) == 1 && selected[0] == 1 && selected[3] == 7, "selection");
}

static void check_screen(void)
{
    dos64_video_mode before, during, after;
    GLint            viewport[4];
    int              x, y;

    check(dos64_video_get_mode(&before) >= 0, "asking the mode");

    if(!dos64glOpen(320, 240))
    {
        check(0, "opening the screen");
        return;
    }

    check(!dos64glOpen(320, 240), "refusing a second context");
    check(dos64_video_get_mode(&during) >= 0 && during.graphics && during.bits_per_pixel == 32, "the screen's mode");
    glGetIntegerv(GL_VIEWPORT, viewport);
    check(viewport[2] == 320 && viewport[3] == 240, "the viewport");

    glClearColor(1, 0, 0, 1);
    clear();
    dos64glSwapBuffers();
    x = during.width / 2;
    y = during.height / 2;
    check((dos64_video_get_pixel((unsigned)x, (unsigned)y) & 0xFFFFFF) == 0xF80000, "red on the screen");
    check((dos64_video_get_pixel((unsigned)(x - 161), (unsigned)y) & 0xFFFFFF) == 0, "the border");

    /* A viewport larger than the buffer is cut to it, and a smaller one keeps what is around it. */
    glViewport(0, 0, 10000, 10000);
    glGetIntegerv(GL_VIEWPORT, viewport);
    check(viewport[2] == 320 && viewport[3] == 240, "cutting a viewport");
    glViewport(0, 0, 160, 120);
    glColor3f(0, 0, 1);
    square(0);
    dos64glSwapBuffers();
    check((dos64_video_get_pixel((unsigned)(x - 80), (unsigned)(y - 60)) & 0xFFFFFF) == 0x0000F8, "a part viewport");
    check((dos64_video_get_pixel((unsigned)(x + 80), (unsigned)(y + 60)) & 0xFFFFFF) == 0xF80000, "the rest of it");

    dos64glClose();
    check(dos64_video_get_mode(&after) >= 0 && after.number == before.number, "giving the screen back");

    check(dos64glOpen(0, 0), "opening the whole screen");
    glGetIntegerv(GL_VIEWPORT, viewport);
    check(viewport[2] == (during.width & ~3) && viewport[3] == (during.height & ~3), "the whole screen's size");
    /* Left open: the program's end gives the screen back. */
}

int main(void)
{
    void          *buffers[1] = {pixels};
    ostgl_context *context    = ostgl_create_context(SIZE, SIZE, 16, buffers, 1);

    ostgl_make_current(context, 0);
    check_drawing();
    ostgl_delete_context(context);
    check_screen();

    if(failures) return 1;

    printf("tinygltest: ok\n");
    return 0;
}