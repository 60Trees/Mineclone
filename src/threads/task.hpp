#pragma once

#include <mutex>
#include <stop_token>
#include <triolib.hpp>
#include <condition_variable>
#include <thread>

struct ThreadPool : triolib::SubApp {
    struct ThreadDesc {
        static void worker(std::stop_token, ThreadDesc&);
        std::jthread thread;
        /// true = wants to delete, will not accept work
        bool deprecated = false;
        /// true = currently working
        bool working = false;

        std::condition_variable cv;
        std::mutex mutex;
    };

    std::vector<ThreadDesc> active_threads;
};
