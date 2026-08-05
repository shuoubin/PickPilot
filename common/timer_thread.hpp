#pragma once
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace greenseer {

class TimerThread {
 public:
  template <typename F>
  explicit TimerThread(F &&func, std::chrono::milliseconds interval)
      : worker_{std::forward<F>(func)}, interval_{interval} {
    thread_ = std::thread([this] { Thread(); });
  }

  ~TimerThread() {
    {
      std::lock_guard lock(mutex_);
      exit_ = true;
    }
    cv_.notify_one();
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  void Wake() {
    {
      std::lock_guard lock(mutex_);
      wake_ = true;
    }
    cv_.notify_one();
  }

 private:
  void Thread() {
    auto next_time = std::chrono::steady_clock::now() + interval_;
    std::unique_lock lock(mutex_);
    while (true) {
      cv_.wait_until(lock, next_time, [this] { return exit_ || wake_; });
      if (exit_) {
        break;
      }
      wake_ = false;
      next_time = std::chrono::steady_clock::now() + interval_;
      lock.unlock();
      worker_();
      lock.lock();
    }
  }

  std::thread thread_{};
  std::function<void()> worker_{};
  std::mutex mutex_{};
  std::condition_variable cv_{};
  std::chrono::milliseconds interval_{};
  bool exit_{false};
  bool wake_{false};
};

}  // namespace greenseer