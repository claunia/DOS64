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
 * @file threads.cpp
 * @brief Checks the SDK's cooperative threads (D084) through the C++ library and the pthread functions.
 *
 * Built with the SDK, as a user would build it. It reports on AUX: "THREADS.EXE: all passed" or the mask of failed
 * checks, which is also its exit code.
 */

#include <pthread.h>
#include <unistd.h>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{

constexpr int AUX = 3;

using clock_type = std::chrono::steady_clock;
using std::chrono::milliseconds;

void report(int failed)
{
    char line[64];
    int  n = failed ? std::snprintf(line, sizeof(line), "THREADS.EXE: failed 0x%08x\r\n", failed)
                    : std::snprintf(line, sizeof(line), "THREADS.EXE: all passed\r\n");

    write(AUX, line, static_cast<size_t>(n));
}

/** A thread runs, and joining it waits for it to end. */
bool join_waits()
{
    int         value = 0;
    std::thread t([&] { value = 42; });

    t.join();
    return value == 42 && !t.joinable();
}

/** A producer and a consumer pass 1000 numbers through a small queue guarded by a mutex and condition variables. */
bool producer_consumer()
{
    std::mutex              mutex;
    std::condition_variable not_empty, not_full;
    std::deque<int>         queue;
    long                    sum = 0;

    std::thread consumer(
        [&]
        {
            for(int i = 0; i < 1000; i++)
            {
                std::unique_lock lock(mutex);
                not_empty.wait(lock, [&] { return !queue.empty(); });
                sum += queue.front();
                queue.pop_front();
                not_full.notify_one();
            }
        });

    for(int i = 1; i <= 1000; i++)
    {
        std::unique_lock lock(mutex);
        not_full.wait(lock, [&] { return queue.size() < 8; });
        queue.push_back(i);
        not_empty.notify_one();
    }

    consumer.join();
    return sum == 500500;
}

/** While one thread sleeps, the others run; it wakes no earlier than asked. */
bool sleeping_lets_others_run()
{
    std::atomic<int> counter{0};
    bool             stop = false;

    std::thread worker(
        [&]
        {
            while(!stop)
            {
                counter++;
                std::this_thread::yield();
            }
        });

    auto start = clock_type::now();
    std::this_thread::sleep_for(milliseconds(50));
    auto slept = clock_type::now() - start;
    int  seen  = counter;

    stop = true;
    worker.join();
    return seen > 0 && slept >= milliseconds(50);
}

/** A wait with a timeout that nobody satisfies times out, after the timeout. */
bool wait_times_out()
{
    std::mutex              mutex;
    std::condition_variable never;
    std::unique_lock        lock(mutex);
    auto                    start  = clock_type::now();
    bool                    result = never.wait_for(lock, milliseconds(30)) == std::cv_status::timeout;

    return result && clock_type::now() - start >= milliseconds(30);
}

/** call_once runs its function once, however many threads come to it. */
bool once()
{
    std::once_flag           flag;
    int                      calls = 0;
    std::vector<std::thread> threads;

    for(int i = 0; i < 4; i++)
        threads.emplace_back(
            [&]
            {
                std::call_once(flag,
                               [&]
                               {
                                   calls++;
                                   std::this_thread::yield();
                               });
            });

    for(auto &t : threads) t.join();

    return calls == 1;
}

/** A recursive mutex may be taken again by the thread that holds it, but not by another. */
bool recursive()
{
    std::recursive_mutex mutex;
    bool                 other_got_it = true;

    mutex.lock();
    mutex.lock();

    std::thread other([&] { other_got_it = mutex.try_lock(); });

    other.join();
    mutex.unlock();
    mutex.unlock();
    return !other_got_it;
}

/** Each thread has its own errno. */
bool own_errno()
{
    int other = 0;

    errno = EINVAL;

    std::thread t(
        [&]
        {
            errno = ERANGE;
            std::this_thread::yield();
            other = errno;
        });

    std::this_thread::yield();
    int mine = errno;

    t.join();
    return mine == EINVAL && other == ERANGE && errno == EINVAL;
}

/** An exception thrown and caught in a thread stays in it. */
bool exception_in_thread()
{
    bool caught = false;

    std::thread t(
        [&]
        {
            try
            {
                throw std::runtime_error("inside");
            }
            catch(const std::runtime_error &)
            {
                caught = true;
            }
        });

    t.join();
    return caught;
}

pthread_key_t key;
int           destructed;

/** A thread-specific value is the thread's own, and its destructor runs when the thread ends. */
bool specific()
{
    static int value_of_thread;
    void      *seen_in_thread = nullptr;

    if(pthread_key_create(&key, [](void *) { destructed++; }) != 0) return false;

    pthread_setspecific(key, &destructed);

    std::thread t(
        [&]
        {
            seen_in_thread = pthread_getspecific(key);
            pthread_setspecific(key, &value_of_thread);
        });

    t.join();

    bool ok = !seen_in_thread && pthread_getspecific(key) == &destructed && destructed == 1;

    pthread_setspecific(key, nullptr);
    pthread_key_delete(key);
    return ok;
}

/** A detached thread still runs, and threads have distinct ids. */
bool detached_and_ids()
{
    bool        ran = false;
    std::thread t([&] { ran = true; });
    auto        id = t.get_id();

    t.detach();

    for(int i = 0; i < 10 && !ran; i++) std::this_thread::sleep_for(milliseconds(1));

    return ran && id != std::this_thread::get_id() && id != std::thread::id();
}

}  // namespace

int main()
{
    bool (*const checks[])() = {
        join_waits, producer_consumer, sleeping_lets_others_run, wait_times_out, once,
        recursive,  own_errno,         exception_in_thread,      specific,       detached_and_ids};
    int failed = 0;

    for(size_t i = 0; i < sizeof(checks) / sizeof(checks[0]); i++)
        if(!checks[i]()) failed |= 1 << i;

    report(failed);
    return failed;
}