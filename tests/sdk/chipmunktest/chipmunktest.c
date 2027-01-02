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
 * @file chipmunktest.c
 * @brief CHIPMUNK.EXE: Chipmunk2D's bodies, collisions, joints, queries and solver on DOS64.
 *
 * It prints "chipmunktest: ok" when everything passes.
 */

#include <math.h>
#include <stdio.h>

#include <chipmunk/chipmunk.h>
#include <chipmunk/cpHastySpace.h>

#define BOXES  8
#define STEPS  600
#define STEP   (1.0 / 60.0)
#define HEIGHT 10.0

static int failures;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if(!(condition))                                                                                               \
        {                                                                                                              \
            printf("chipmunktest: line %d failed: %s\n", __LINE__, #condition);                                        \
            ++failures;                                                                                                \
        }                                                                                                              \
    }                                                                                                                  \
    while(0)

static cpShape *add_floor(cpSpace *space)
{
    cpShape *floor = cpSegmentShapeNew(cpSpaceGetStaticBody(space), cpv(-500, 0), cpv(500, 0), 0);

    cpShapeSetFriction(floor, 1);
    cpShapeSetCollisionType(floor, 1);

    return cpSpaceAddShape(space, floor);
}

static cpBody *add_box(cpSpace *space, cpFloat x, cpFloat y)
{
    cpBody  *body  = cpSpaceAddBody(space, cpBodyNew(1, cpMomentForBox(1, HEIGHT, HEIGHT)));
    cpShape *shape = cpSpaceAddShape(space, cpBoxShapeNew(body, HEIGHT, HEIGHT, 0));

    cpBodySetPosition(body, cpv(x, y));
    cpShapeSetFriction(shape, 0.8);
    cpShapeSetCollisionType(shape, 2);

    return body;
}

static void free_shape(cpBody *body, cpShape *shape, void *context)
{
    cpSpace *space = context;

    (void)body;
    cpSpaceRemoveShape(space, shape);
    cpShapeFree(shape);
}

static void free_box(cpSpace *space, cpBody *body)
{
    cpBodyEachShape(body, free_shape, space);
    cpSpaceRemoveBody(space, body);
    cpBodyFree(body);
}

static cpBool count_landing(cpArbiter *arbiter, cpSpace *space, cpDataPointer data)
{
    (void)arbiter;
    (void)space;
    ++*(int *)data;

    return cpTrue;
}

/* A stack of boxes falls onto the floor and comes to rest on it, in a space of one kind or the other. */
static void stack(unsigned long threads)
{
    cpSpace *space = threads ? cpHastySpaceNew() : cpSpaceNew();
    cpBody  *boxes[BOXES * 10];
    cpShape *floor;
    int      landed = 0;

    if(threads)
    {
        cpHastySpaceSetThreads(space, threads);
        CHECK(cpHastySpaceGetThreads(space) == threads);
    }

    cpSpaceSetGravity(space, cpv(0, -100));
    cpSpaceSetIterations(space, 20);
    floor = add_floor(space);

    cpCollisionHandler *handler = cpSpaceAddCollisionHandler(space, 2, 1);

    handler->beginFunc = count_landing;
    handler->userData  = &landed;

    /* Ten stacks, enough contacts for the threaded solver to use its workers. */
    for(int i = 0; i < BOXES * 10; i++)
        boxes[i] = add_box(space, (i / BOXES) * 2 * HEIGHT, HEIGHT / 2 + (i % BOXES) * (HEIGHT + 1));

    for(int i = 0; i < STEPS; i++)
    {
        if(threads)
            cpHastySpaceStep(space, STEP);
        else
            cpSpaceStep(space, STEP);
    }

    CHECK(landed == 10);

    for(int i = 0; i < BOXES * 10; i++)
    {
        cpVect p = cpBodyGetPosition(boxes[i]);

        CHECK(fabs(p.y - (HEIGHT / 2 + (i % BOXES) * HEIGHT)) < 1.5);
        CHECK(cpvlength(cpBodyGetVelocity(boxes[i])) < 1);
    }

    /* Queries find the first box of the first stack, and the floor under a point beside the stacks. */
    cpPointQueryInfo   point;
    cpSegmentQueryInfo segment;

    CHECK(cpSpacePointQueryNearest(space, cpv(0, HEIGHT / 2), 0, CP_SHAPE_FILTER_ALL, &point) != NULL);
    CHECK(point.shape != floor);
    CHECK(cpSpaceSegmentQueryFirst(space, cpv(-100, 100), cpv(-100, -100), 0, CP_SHAPE_FILTER_ALL, &segment) == floor);
    CHECK(fabs(segment.point.y) < 0.001);

    for(int i = 0; i < BOXES * 10; i++) free_box(space, boxes[i]);

    cpSpaceRemoveShape(space, floor);
    cpShapeFree(floor);

    if(threads)
        cpHastySpaceFree(space);
    else
        cpSpaceFree(space);
}

/* A weight on a pin joint swings at the length it was pinned with, and a body left alone falls asleep. */
static void joints_and_sleeping(void)
{
    cpSpace *space = cpSpaceNew();

    cpSpaceSetGravity(space, cpv(0, -100));
    cpSpaceSetSleepTimeThreshold(space, 0.5);

    cpShape      *floor   = add_floor(space);
    cpBody       *weight  = add_box(space, 50, 100);
    cpBody       *resting = add_box(space, -50, HEIGHT / 2);
    cpConstraint *pin     = cpSpaceAddConstraint(
        space, cpPinJointNew(cpSpaceGetStaticBody(space), weight, cpv(0, 100), cpvzero));
    cpFloat lowest = 100;

    for(int i = 0; i < STEPS; i++)
    {
        cpSpaceStep(space, STEP);

        cpVect p = cpBodyGetPosition(weight);

        CHECK(fabs(cpvdist(p, cpv(0, 100)) - 50) < 1);

        if(p.y < lowest) lowest = p.y;
    }

    CHECK(lowest < 55);
    CHECK(cpBodyIsSleeping(resting));

    cpSpaceRemoveConstraint(space, pin);
    cpConstraintFree(pin);
    free_box(space, weight);
    free_box(space, resting);
    cpSpaceRemoveShape(space, floor);
    cpShapeFree(floor);
    cpSpaceFree(space);
}

int main(void)
{
    printf("Chipmunk2D %s\n", cpVersionString);
    stack(0);
    stack(1);
    stack(2);
    joints_and_sleeping();

    if(!failures) puts("chipmunktest: ok");

    return failures ? 1 : 0;
}