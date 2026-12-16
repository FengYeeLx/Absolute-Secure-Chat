#pragma once
#include "core/photo.hpp"
#include <thread>
#include <mutex>
#include <atomic>

namespace asc::win {
bool offline();
Secret frame_bgr(View pixels, unsigned w, unsigned h, int stride);

class Capture {
    std::mutex mutex_;
    Secret latest_;
    std::atomic_bool failed_ = false;
    std::jthread worker_;
    void run(std::stop_token token);

  public:
    Capture();
    Secret next();
};
} // namespace asc::win
