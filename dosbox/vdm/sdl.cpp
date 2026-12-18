// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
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
 * @file sdl.cpp
 * @brief The SDL functions DOSBox Staging's core calls outside its GUI, over DOS64 (D087).
 *
 * SDL2's own headers declare them; SDL itself is not built. Memory and sorting are the C library's; threads,
 * condition variables and mutexes, recursive as SDL's are, are the SDK's cooperative threads (D084); files for the
 * audio decoders are C streams. The audio device is a stream on DOS64's default output device (D171): a thread of its
 * own asks DOSBox's mixer for a block whenever the stream has room for one, converts its floating-point samples to
 * 16 bits and writes them without waiting, then sleeps, so the emulation and the mixer's thread run in between.
 * Without a sound card the device does not open, and the mixer runs without sound.
 */

#include <dos64/dos64.h>
#include <SDL.h>

#include <cerrno>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace
{

/// SDL_GetError's message, the last one set.
char error[256] = "";

void set_error(const char *message) { std::snprintf(error, sizeof(error), "%s", message); }

constexpr SDL_AudioDeviceID AudioDevice = 1;  ///< The one device.

/// The audio device: a DOS64 stream, and the thread that feeds it from DOSBox's mixer.
struct
{
    int64_t              stream   = -1;
    SDL_AudioCallback    callback = nullptr;
    void                *userdata = nullptr;
    uint32_t             frames   = 0;  ///< A block, which the mixer's callback fills.
    uint32_t             rate     = 0;
    bool                 paused   = true;
    bool                 quit     = false;
    std::vector<float>   floats;
    std::vector<int16_t> samples;
    std::thread          thread;
} audio;

/**
 * Feeds the stream: while it has room for a block, the mixer's callback fills one, which goes to 16 bits and is
 * written; then the thread sleeps a quarter of a block, letting the others run. Paused, it writes nothing, and the
 * stream plays out what it has.
 */
void audio_thread()
{
    const auto block_bytes = audio.frames * 4;
    const auto nap         = std::chrono::microseconds(audio.frames * 250000ull / (audio.rate ? audio.rate : 48000));

    while(!audio.quit)
    {
        dos64_audio_status status;

        while(!audio.paused && !audio.quit && dos64_audio_get_status(audio.stream, &status) >= 0 &&
              status.room >= block_bytes)
        {
            audio.callback(audio.userdata, reinterpret_cast<Uint8 *>(audio.floats.data()),
                           static_cast<int>(audio.frames * 2 * sizeof(float)));

            for(size_t i = 0; i < audio.floats.size(); i++)
            {
                // DOSBox's mixer gives samples from -1 to 1, as SDL's floating-point format has them.
                float v = audio.floats[i] * 32768.0f;

                audio.samples[i] = static_cast<int16_t>(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : v);
            }

            dos64_audio_write(audio.stream, audio.samples.data(), block_bytes);
        }

        std::this_thread::sleep_for(nap);
    }
}

}  // namespace

extern "C"
{
    // Memory, strings and sorting.

    void *SDL_malloc(size_t size) { return std::malloc(size); }

    void *SDL_realloc(void *block, size_t size) { return std::realloc(block, size); }

    void SDL_free(void *block) { std::free(block); }

    void *SDL_memcpy(void *destination, const void *source, size_t length)
    { return std::memcpy(destination, source, length); }

    void *SDL_memset(void *destination, int c, size_t length) { return std::memset(destination, c, length); }

    int SDL_memcmp(const void *a, const void *b, size_t length) { return std::memcmp(a, b, length); }

    void SDL_qsort(void *base, size_t count, size_t size, SDL_CompareCallback compare)
    { std::qsort(base, count, size, compare); }

    // The system.

    const char *SDL_GetError(void) { return error; }

    int SDL_InitSubSystem(Uint32 flags)
    {
        (void)flags;
        return 0;
    }

    int SDL_GetCPUCount(void) { return 1; }

    int SDL_OpenURL(const char *url)
    {
        (void)url;
        set_error("DOS64 has no web browser to open it in");
        return -1;
    }

    // Threads and mutexes.

    SDL_threadID SDL_ThreadID(void)
    { return static_cast<SDL_threadID>(std::hash<std::thread::id>{}(std::this_thread::get_id())); }

    struct SDL_mutex
    { std::recursive_mutex mutex; };

    SDL_mutex *SDL_CreateMutex(void) { return new SDL_mutex; }

    void SDL_DestroyMutex(SDL_mutex *mutex) { delete mutex; }

    int SDL_LockMutex(SDL_mutex *mutex)
    {
        mutex->mutex.lock();
        return 0;
    }

    int SDL_UnlockMutex(SDL_mutex *mutex)
    {
        mutex->mutex.unlock();
        return 0;
    }

    struct SDL_cond
    { std::condition_variable_any condition; };

    SDL_cond *SDL_CreateCond(void) { return new SDL_cond; }

    void SDL_DestroyCond(SDL_cond *cond) { delete cond; }

    int SDL_CondSignal(SDL_cond *cond)
    {
        cond->condition.notify_one();
        return 0;
    }

    int SDL_CondBroadcast(SDL_cond *cond)
    {
        cond->condition.notify_all();
        return 0;
    }

    int SDL_CondWait(SDL_cond *cond, SDL_mutex *mutex)
    {
        cond->condition.wait(mutex->mutex);
        return 0;
    }

    struct SDL_Thread
    {
        std::thread  thread;
        int          status = 0;
        SDL_threadID id     = 0;
    };

    SDL_Thread *SDL_CreateThread(SDL_ThreadFunction function, const char *name, void *data)
    {
        (void)name;

        auto *t   = new SDL_Thread;
        t->thread = std::thread([t, function, data] { t->status = function(data); });
        t->id     = static_cast<SDL_threadID>(std::hash<std::thread::id>{}(t->thread.get_id()));
        return t;
    }

    SDL_threadID SDL_GetThreadID(SDL_Thread *thread) { return thread ? thread->id : SDL_ThreadID(); }

    void SDL_WaitThread(SDL_Thread *thread, int *status)
    {
        if(!thread) return;

        thread->thread.join();

        if(status) *status = thread->status;

        delete thread;
    }

    // Files, as C streams.

    static FILE *stream(SDL_RWops *ops) { return static_cast<FILE *>(ops->hidden.unknown.data1); }

    static Sint64 SDLCALL stream_size(SDL_RWops *ops)
    {
        long here = std::ftell(stream(ops));

        if(here < 0 || std::fseek(stream(ops), 0, SEEK_END) != 0) return -1;

        long size = std::ftell(stream(ops));

        std::fseek(stream(ops), here, SEEK_SET);
        return size;
    }

    static Sint64 SDLCALL stream_seek(SDL_RWops *ops, Sint64 offset, int whence)
    {
        if(std::fseek(stream(ops), static_cast<long>(offset), whence) != 0) return -1;

        return std::ftell(stream(ops));
    }

    static size_t SDLCALL stream_read(SDL_RWops *ops, void *buffer, size_t size, size_t count)
    { return std::fread(buffer, size, count, stream(ops)); }

    static size_t SDLCALL stream_write(SDL_RWops *ops, const void *buffer, size_t size, size_t count)
    { return std::fwrite(buffer, size, count, stream(ops)); }

    static int SDLCALL stream_close(SDL_RWops *ops)
    {
        int result = std::fclose(stream(ops));

        SDL_FreeRW(ops);
        return result ? -1 : 0;
    }

    SDL_RWops *SDL_AllocRW(void) { return static_cast<SDL_RWops *>(std::calloc(1, sizeof(SDL_RWops))); }

    void SDL_FreeRW(SDL_RWops *ops) { std::free(ops); }

    SDL_RWops *SDL_RWFromFile(const char *file, const char *mode)
    {
        FILE *f = std::fopen(file, mode);

        if(!f)
        {
            set_error(std::strerror(errno));
            return nullptr;
        }

        SDL_RWops *ops = SDL_AllocRW();

        if(!ops)
        {
            std::fclose(f);
            set_error("out of memory");
            return nullptr;
        }

        ops->size                 = stream_size;
        ops->seek                 = stream_seek;
        ops->read                 = stream_read;
        ops->write                = stream_write;
        ops->close                = stream_close;
        ops->type                 = SDL_RWOPS_STDFILE;
        ops->hidden.unknown.data1 = f;
        return ops;
    }

    Sint64 SDL_RWsize(SDL_RWops *ops) { return ops->size(ops); }

    Sint64 SDL_RWseek(SDL_RWops *ops, Sint64 offset, int whence) { return ops->seek(ops, offset, whence); }

    Sint64 SDL_RWtell(SDL_RWops *ops) { return ops->seek(ops, 0, RW_SEEK_CUR); }

    size_t SDL_RWread(SDL_RWops *ops, void *buffer, size_t size, size_t count)
    { return ops->read(ops, buffer, size, count); }

    int SDL_RWclose(SDL_RWops *ops) { return ops->close(ops); }

    // Audio: one device, on DOS64's default output (D171).

    SDL_AudioDeviceID SDL_OpenAudioDevice(const char *device, int capture, const SDL_AudioSpec *desired,
                                          SDL_AudioSpec *obtained, int changes)
    {
        (void)device;
        (void)changes;

        if(capture || !desired || !desired->callback || desired->format != AUDIO_F32SYS || desired->channels != 2)
        {
            set_error("DOS64's VDM plays stereo floating-point samples through a callback only");
            return 0;
        }

        if(audio.stream >= 0)
        {
            set_error("the audio device is open already");
            return 0;
        }

        // Four blocks queued at most: one plays while the next ones wait.
        uint32_t           frames = desired->samples ? desired->samples : 1024;
        dos64_audio_format format = {static_cast<uint32_t>(desired->freq), 2, 16, 0, frames * 4 * 4};
        int64_t            stream = dos64_audio_open(-1, &format);

        if(stream < 0)
        {
            set_error(stream == -DOS64_E_NO_AUDIO ? "DOS64 has no sound card" : "the sound card cannot play now");
            return 0;
        }

        dos64_audio_set_option(stream, DOS64_AUDIO_OPTION_NONBLOCKING, 1);
        audio.stream   = stream;
        audio.callback = desired->callback;
        audio.userdata = desired->userdata;
        audio.frames   = frames;
        audio.rate     = static_cast<uint32_t>(desired->freq);
        audio.paused   = true;
        audio.quit     = false;
        audio.floats.assign(frames * 2, 0.0f);
        audio.samples.assign(frames * 2, 0);
        audio.thread = std::thread(audio_thread);

        if(obtained)
        {
            *obtained         = *desired;
            obtained->samples = static_cast<Uint16>(frames);
            obtained->size    = frames * 2 * sizeof(float);
        }

        return AudioDevice;
    }

    void SDL_PauseAudioDevice(SDL_AudioDeviceID device, int pause)
    {
        if(device == AudioDevice) audio.paused = pause != 0;
    }

    void SDL_CloseAudioDevice(SDL_AudioDeviceID device)
    {
        if(device != AudioDevice || audio.stream < 0) return;

        audio.quit = true;

        if(audio.thread.joinable()) audio.thread.join();

        dos64_audio_close(audio.stream, 0);
        audio.stream = -1;
    }

    const char *SDL_GetCurrentAudioDriver(void) { return audio.stream >= 0 ? "DOS64" : nullptr; }
}