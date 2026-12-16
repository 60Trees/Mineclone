## TODO

3. Break and place blocks
4. Server can save and load the world

## Misc TODO

1. Add nodiscard to triolib functions (just fell for a simple mistake, would have been fixed by this)
2. Fix seams in block models (caused by floating point issues)
2. Make the server properly update the `BigInt`s so that the local coordinates don't get
too high (currently, chunks stop generating at the 32 bit int limit)


# Thread pools ( fun.... yay... )

My current situation is that I need to somehow balance
- Client side meshing
- Server side polling
- Server side generation

If I have multiple different thread pools, they will end up fighting over resources. Bad. ):
Plain old floating point priority system kinda sucks but it's the best I can think of
Main thread will schedule around the worker threads using the `std::condition_variable::wait_until`.
It will wait until the main thread tells it to wake up because there is new work / main thread is shutting down
Or should there be a dedicated scheduler thread?

```cpp
// Schedules the lambda in a list for the thread to run
ThreadPool::run_short_task(std::function<void()>, double priority);
```

Thread pool's main loop is like
```cpp
{
    while (true) {
        std::function<void()> task = nullptr;
        {
            unique_lock __(tasks_mutex);
            if (tasks.empty()) return;
            task = tasks.pop_front();
        }

        {
            shared_lock __(thread_pool_mutex);
            for (ThreadDesc& thread : thread_pool) {
                // these bools are atomic
                if (thread.deprecated) continue;
                if (thread.active) continue;

                unique_lock __(thread.work_mutex);
                thread.work = task;
                break;
            }
        }
    }
}
```

