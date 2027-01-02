// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sdl2demo.c
 * @brief SDL 2's sample: a square that the keyboard, the mouse and a gamepad move, drawn with a renderer, and a beep.
 *
 * The arrows and a gamepad's left stick move the square, and a click puts it where the pointer is. A click, Space and
 * a gamepad's A beep. Esc, Alt+F4 and a gamepad's Start end.
 *
 * Built on DOS64 with CMake and the CMakeLists.txt beside it, or with: CLANG -o SDL2DEMO.EXE SDL2DEMO.C -lSDL2 -lm
 */
#include <stdio.h>

#include <SDL2/SDL.h>

#define WIDTH  640
#define HEIGHT 400
#define SIDE   40

#define RATE 48000
#define TONE 400  // Hz.

static SDL_AudioDeviceID speaker;

/** A tenth of a second of a square wave, queued on the sound card, when there is one. */
static void beep(void)
{
    static Sint16 samples[RATE / 10];

    for(int i = 0; i < RATE / 10; i++) samples[i] = i % (RATE / TONE) < RATE / TONE / 2 ? 3000 : -3000;

    if(speaker) SDL_QueueAudio(speaker, samples, sizeof(samples));
}

int main(void)
{
    if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0)
    {
        printf("SDL2DEMO: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window   *window   = SDL_CreateWindow("SDL2DEMO", 0, 0, WIDTH, HEIGHT, 0);
    SDL_Renderer *renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_PRESENTVSYNC) : NULL;

    if(!renderer)
    {
        printf("SDL2DEMO: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    // Without a sound card, the demo is silent.
    if(SDL_InitSubSystem(SDL_INIT_AUDIO) == 0)
    {
        SDL_AudioSpec wanted;

        SDL_zero(wanted);
        wanted.freq     = RATE;
        wanted.format   = AUDIO_S16SYS;
        wanted.channels = 1;
        wanted.samples  = 1024;
        speaker         = SDL_OpenAudioDevice(NULL, 0, &wanted, NULL, 0);

        if(speaker) SDL_PauseAudioDevice(speaker, 0);
    }

    SDL_GameController *pad    = NULL;
    SDL_Rect            square = {(WIDTH - SIDE) / 2, (HEIGHT - SIDE) / 2, SIDE, SIDE};
    SDL_bool            done   = SDL_FALSE;

    while(!done)
    {
        SDL_Event event;

        while(SDL_PollEvent(&event))
        {
            switch(event.type)
            {
                case SDL_QUIT:
                    done = SDL_TRUE;
                    break;
                case SDL_KEYDOWN:
                    if(event.key.keysym.sym == SDLK_ESCAPE) done = SDL_TRUE;
                    if(event.key.keysym.sym == SDLK_SPACE && !event.key.repeat) beep();
                    break;
                case SDL_MOUSEBUTTONDOWN:
                    square.x = event.button.x - SIDE / 2;
                    square.y = event.button.y - SIDE / 2;
                    beep();
                    break;
                case SDL_CONTROLLERDEVICEADDED:
                    if(!pad) pad = SDL_GameControllerOpen(event.cdevice.which);
                    break;
                case SDL_CONTROLLERDEVICEREMOVED:
                    if(pad && !SDL_GameControllerGetAttached(pad))
                    {
                        SDL_GameControllerClose(pad);
                        pad = NULL;
                    }
                    break;
                case SDL_CONTROLLERBUTTONDOWN:
                    if(event.cbutton.button == SDL_CONTROLLER_BUTTON_A) beep();
                    if(event.cbutton.button == SDL_CONTROLLER_BUTTON_START) done = SDL_TRUE;
                    break;
                default:
                    break;
            }
        }

        const Uint8 *keys = SDL_GetKeyboardState(NULL);

        square.x += 5 * (keys[SDL_SCANCODE_RIGHT] - keys[SDL_SCANCODE_LEFT]);
        square.y += 5 * (keys[SDL_SCANCODE_DOWN] - keys[SDL_SCANCODE_UP]);

        if(pad)
        {
            square.x += SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX) / 6000;
            square.y += SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) / 6000;
        }

        square.x = SDL_clamp(square.x, 0, WIDTH - SIDE);
        square.y = SDL_clamp(square.y, 0, HEIGHT - SIDE);

        SDL_SetRenderDrawColor(renderer, 16, 24, 64, 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer, 255, 176, 0, 255);
        SDL_RenderFillRect(renderer, &square);
        SDL_RenderPresent(renderer);
    }

    SDL_Quit();
    return 0;
}