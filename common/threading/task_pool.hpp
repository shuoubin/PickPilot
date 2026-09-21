#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <utility>
#include <vector>

namespace greenseer {

// 固定大小任务池：承载长耗时操作（MQTT 命令等待、镜像仓库查询等），
// 让这类操作不占住 HTTP 工作线程。队列有界：满时 Submit 返回 false，
// 调用方快速失败（如 HTTP 503）而不是无限堆积。
class TaskPool {
 public:
  TaskPool(size_t thread_count, size_t max_queued) : max_queued_(max_queued) {
    for (size_t i = 0; i < thread_count; ++i) {
      workers_.emplace_back([this] { WorkerLoop(); });
    }
  }

  ~TaskPool() { Stop(); }

  TaskPool(const TaskPool &) = delete;
  TaskPool &operator=(const TaskPool &) = delete;

  // 提交任务；停止或队列满时返回 false。任务内不应抛异常：
  // 异常会终止 worker 线程（与 HTTP handler 的约定一致）
  bool Submit(std::function<void()> task) {
    {
      std::lock_guard lock(mutex_);
      if (stopped_ || tasks_.size() >= max_queued_) {
        return false;
      }
      tasks_.push(std::move(task));
    }
    cv_.notify_one();
    return true;
  }

  // 停止接收新任务并等待在途任务完成（幂等）。调用方需保证停止前
  // 在途任务能被唤醒（如先停 MQTT 取消 pending 等待），否则 join
  // 会阻塞到任务自然超时
  void Stop() {
    {
      std::lock_guard lock(mutex_);
      if (stopped_) {
        return;
      }
      stopped_ = true;
    }
    cv_.notify_all();
    for (auto &worker : workers_) {
      if (worker.joinable()) {
        worker.join();
      }
    }
  }

 private:
  void WorkerLoop() {
    while (true) {
      std::function<void()> task;
      {
        std::unique_lock lock(mutex_);
        cv_.wait(lock, [this] { return stopped_ || !tasks_.empty(); });
        if (stopped_ && tasks_.empty()) {
          return;
        }
        task = std::move(tasks_.front());
        tasks_.pop();
      }
      task();
    }
  }

  std::vector<std::thread> workers_;
  std::queue<std::function<void()>> tasks_;
  std::mutex mutex_;
  std::condition_variable cv_;
  size_t max_queued_;
  bool stopped_{false};
};

}  // namespace greenseer
