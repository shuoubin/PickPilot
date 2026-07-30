#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace greenseer {

template <typename T>
class WorkerQueue {
 public:
  explicit WorkerQueue(std::size_t worker_count = 1)
      : worker_count_(worker_count == 0 ? 1 : worker_count) {}

  ~WorkerQueue() { Stop(); }

  WorkerQueue(const WorkerQueue &) = delete;
  WorkerQueue &operator=(const WorkerQueue &) = delete;

  template <typename Handler>
  void Start(Handler handler) {
    if (running_) {
      return;
    }
    running_ = true;
    workers_.reserve(worker_count_);
    for (std::size_t i = 0; i < worker_count_; ++i) {
      workers_.emplace_back([this, handler]() mutable {
        while (true) {
          T task;
          {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return stopping_ || !tasks_.empty(); });
            if (stopping_ && tasks_.empty()) {
              return;
            }
            task = std::move(tasks_.front());
            tasks_.pop_front();
          }
          handler(std::move(task));
        }
      });
    }
  }

  bool Enqueue(T task) {
    {
      const std::lock_guard lock(mutex_);
      if (stopping_) {
        return false;
      }
      tasks_.push_back(std::move(task));
    }
    cv_.notify_one();
    return true;
  }

  void Stop() {
    {
      const std::lock_guard lock(mutex_);
      if (stopping_) {
        return;
      }
      stopping_ = true;
    }
    cv_.notify_all();
    for (auto &worker : workers_) {
      if (worker.joinable()) {
        worker.join();
      }
    }
    workers_.clear();
    const std::lock_guard lock(mutex_);
    tasks_.clear();
    running_ = false;
    stopping_ = false;
  }

 private:
  std::size_t worker_count_;
  std::vector<std::thread> workers_;
  std::deque<T> tasks_;
  std::mutex mutex_;
  std::condition_variable cv_;
  bool running_{false};
  bool stopping_{false};
};

using BackgroundExecutor = WorkerQueue<std::function<void()>>;

}  // namespace greenseer
