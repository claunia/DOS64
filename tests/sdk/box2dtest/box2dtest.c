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
 * @file box2dtest.c
 * @brief Checks Box2D on DOS64.
 *
 * A stack of boxes falls on the ground and comes to rest, with one worker and with four, which must give the same
 * result.
 */

#include <box2d/box2d.h>
#include <stdio.h>

#define BOXES 40

static float simulate(int workers)
{
    b2WorldDef world_def = b2DefaultWorldDef();
    b2BodyDef  body_def  = b2DefaultBodyDef();
    b2ShapeDef shape_def = b2DefaultShapeDef();
    b2Polygon  box       = b2MakeBox(0.5f, 0.5f);
    b2Polygon  ground    = b2MakeBox(100.0f, 1.0f);
    b2BodyId   top       = b2_nullBodyId;
    b2WorldId  world;
    float      height;

    world_def.workerCount = workers;
    world                 = b2CreateWorld(&world_def);
    body_def.position     = (b2Pos){0.0f, -1.0f};
    b2CreatePolygonShape(b2CreateBody(world, &body_def), &shape_def, &ground);
    body_def.type = b2_dynamicBody;

    /* Several stacks side by side, so that there is work to share. */
    for(int i = 0; i < BOXES; i++)
    {
        body_def.position = (b2Pos){(float)(i % 8) * 3.0f, 0.5f + (float)(i / 8) * 1.05f};
        top               = b2CreateBody(world, &body_def);
        b2CreatePolygonShape(top, &shape_def, &box);
    }

    for(int step = 0; step < 240; step++) b2World_Step(world, 1.0f / 60.0f, 4);

    height = (float)b2Body_GetPosition(top).y;
    b2DestroyWorld(world);
    return height;
}

int main(void)
{
    const b2Version version = b2GetVersion();
    const float     one     = simulate(1);
    const float     four    = simulate(4);

    printf("box2dtest: Box2D %d.%d.%d, the top box rests at %.3f\n", version.major, version.minor, version.revision,
           (double)one);

    /* The fifth box of a stack of boxes 1 high. */
    if(one < 4.4f || one > 4.6f || four != one)
    {
        printf("box2dtest: failed: %.6f with one worker, %.6f with four\n", (double)one, (double)four);
        return 1;
    }

    printf("box2dtest: ok\n");
    return 0;
}