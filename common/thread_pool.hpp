#pragma once
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace greenseer {

class ThreadPool {
 public:
  ThreadPool(size_t max_threads) {
    max_threads = std::max(max_threads, static_cast<size_t>(1));
    for (size_t i = 0; i < max_threads; ++i) {
      workers_.emplace_back([this]() {
        std::unique_lock lock(mutex_);
        while (true) {
          cv_.wait(lock, [this]() { return stop_ || !tasks_.empty(); });
          if (stop_ && tasks_.empty()) {
            return;
          }
          auto task = std::move(tasks_.front());
          ++active_task_;
          tasks_.pop_front();

          lock.unlock();
          task();
          lock.lock();

          --active_task_;
          if (tasks_.empty() && active_task_ == 0) {
            cv_done_.notify_all();
          }
        }
      });
    }
  }

  ~ThreadPool() {
    {
      const std::lock_guard lock(mutex_);
      stop_ = true;
    }
    cv_.notify_all();
    for (std::thread &worker : workers_) {
      if (worker.joinable()) {
        worker.join();
      }
    }
  }

  template <typename F>
  void EnqueueTask(F &&func) {
    {
      const std::lock_guard lock(mutex_);
      if (stop_) {
        return;
      }
      tasks_.emplace_back(std::forward<F>(func));
    }
    cv_.notify_one();
  }

  void WaitAll() {
    std::unique_lock lock(mutex_);
    cv_done_.wait(lock,
                  [this]() { return tasks_.empty() && active_task_ == 0; });
  }

  void ResetQueue() {
    const std::lock_guard lock(mutex_);
    tasks_.clear();
    if (active_task_ == 0) {
      cv_done_.notify_all();
    }
  }

 private:
  std::vector<std::thread> workers_{};
  std::deque<std::function<void()>> tasks_{};
  std::mutex mutex_{};
  std::condition_variable cv_{};
  std::condition_variable cv_done_{};
  size_t active_task_{};
  bool stop_{};
};

}  // namespace greenseer