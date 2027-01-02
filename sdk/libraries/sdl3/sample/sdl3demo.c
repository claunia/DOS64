// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sdl3demo.c
 * @brief SDL 3's sample: a square that the keyboard, the mouse and a gamepad move, drawn with a renderer, and a beep.
 *
 * The arrows and a gamepad's left stick move the square, and a click puts it where the pointer is. A click, Space and
 * a gamepad's south button beep. Esc, Alt+F4 and a gamepad's Start end.
 *
 * Built on DOS64 with CMake and the CMakeLists.txt beside it, or with: CLANG -o SDL3DEMO.EXE SDL3DEMO.C -lSDL3 -lm
 */
#include <stdio.h>

#include <SDL3/SDL.h>

#define WIDTH  640
#define HEIGHT 400
#define SIDE   40.0f

#define RATE 48000
#define TONE 400  // Hz.

static SDL_AudioStream *speaker;

/** A tenth of a second of a square wave, queued on the sound card, when there is one. */
static void beep(void)
{
    static Sint16 samples[RATE / 10];

    for(int i = 0; i < RATE / 10; i++) samples[i] = i % (RATE / TONE) < RATE / TONE / 2 ? 3000 : -3000;

    if(speaker) SDL_PutAudioStreamData(speaker, samples, sizeof(samples));
}

int main(void)
{
    SDL_Window   *window   = NULL;
    SDL_Renderer *renderer = NULL;

    if(!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD) ||
       !SDL_CreateWindowAndRenderer("SDL3DEMO", WIDTH, HEIGHT, 0, &window, &renderer))
    {
        printf("SDL3DEMO: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_SetRenderVSync(renderer, 1);

    // Without a sound card, the demo is silent.
    if(SDL_InitSubSystem(SDL_INIT_AUDIO))
    {
        const SDL_AudioSpec wanted = {SDL_AUDIO_S16, 1, RATE};

        speaker = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &wanted, NULL, NULL);

        if(speaker) SDL_ResumeAudioStreamDevice(speaker);
    }

    SDL_Gamepad *pad    = NULL;
    SDL_FRect    square = {(WIDTH - SIDE) / 2, (HEIGHT - SIDE) / 2, SIDE, SIDE};
    bool         done   = false;

    while(!done)
    {
        SDL_Event event;

        while(SDL_PollEvent(&event))
        {
            switch(event.type)
            {
                case SDL_EVENT_QUIT:
                    done = true;
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if(event.key.key == SDLK_ESCAPE) done = true;
                    if(event.key.key == SDLK_SPACE && !event.key.repeat) beep();
                    break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    square.x = event.button.x - SIDE / 2;
                    square.y = event.button.y - SIDE / 2;
                    beep();
                    break;
                case SDL_EVENT_GAMEPAD_ADDED:
                    if(!pad) pad = SDL_OpenGamepad(event.gdevice.which);
                    break;
                case SDL_EVENT_GAMEPAD_REMOVED:
                    if(pad && !SDL_GamepadConnected(pad))
                    {
                        SDL_CloseGamepad(pad);
                        pad = NULL;
                    }
                    break;
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                    if(event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH) beep();
                    if(event.gbutton.button == SDL_GAMEPAD_BUTTON_START) done = true;
                    break;
                default:
                    break;
            }
        }

        const bool *keys = SDL_GetKeyboardState(NULL);

        square.x += 5.0f * (float)(keys[SDL_SCANCODE_RIGHT] - keys[SDL_SCANCODE_LEFT]);
        square.y += 5.0f * (float)(keys[SDL_SCANCODE_DOWN] - keys[SDL_SCANCODE_UP]);

        if(pad)
        {
            square.x += (float)SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 6000.0f;
            square.y += (float)SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 6000.0f;
        }

        square.x = SDL_clamp(square.x, 0.0f, WIDTH - SIDE);
        square.y = SDL_clamp(square.y, 0.0f, HEIGHT - SIDE);

        SDL_SetRenderDrawColor(renderer, 16, 24, 64, 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer, 255, 176, 0, 255);
        SDL_RenderFillRect(renderer, &square);
        SDL_RenderPresent(renderer);
    }

    SDL_Quit();
    return 0;
}