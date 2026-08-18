#pragma once

#include <cstdint>
#include <future>
#include <mutex>
#include <random>
#include <unordered_map>
#include <utility>

namespace greenseer {

// 请求/响应关联：按 id 登记 promise，回复到达时 set_value 唤醒等待方。
template <typename TWaitFor>
class PendingManager {
 public:
  PendingManager() = default;
  PendingManager(const PendingManager &) = delete;
  PendingManager &operator=(const PendingManager &) = delete;
  PendingManager(PendingManager &&) = delete;
  PendingManager &operator=(PendingManager &&) = delete;
  ~PendingManager() { Cancel(); }

  static TWaitFor MakeInvalidMessage(uint64_t msg_id) {
    TWaitFor msg;
    msg.set_id(msg_id);
    return msg;
  }

  std::future<TWaitFor> AsyncWaitForReply(uint64_t msg_id) {
    std::promise<TWaitFor> promise{};
    auto future = promise.get_future();
    {
      const std::lock_guard lock(lock_);
      pending_[msg_id] = std::move(promise);
    }
    return future;
  }

  // 指定的ID不存在时返回false
  bool SetReply(TWaitFor &msg) {
    std::unique_lock lock(lock_);
    const auto iter = pending_.find(msg.id());
    if (iter != pending_.end()) {
      auto promise = std::move(iter->second);
      pending_.erase(iter);
      lock.unlock();
      promise.set_value(std::move(msg));
      return true;
    }
    return false;
  }

  // 指定的ID不存在时返回false
  bool Cancel(uint64_t msg_id) {
    auto msg = MakeInvalidMessage(msg_id);
    return SetReply(msg);
  }

  void Cancel() {
    lock_.lock();
    auto pending = std::move(pending_);
    pending_.clear();
    lock_.unlock();

    for (auto &[msg_id, promise] : pending) {
      promise.set_value(MakeInvalidMessage(msg_id));
    }
  }

  // 作用域结束时自动取消对应请求（除非已显式 Disable）
  class CancelGuard {
   public:
    CancelGuard(uint64_t msg_id, PendingManager *that)
        : msg_id_(msg_id), that_(that) {}
    CancelGuard(const CancelGuard &) = delete;
    CancelGuard &operator=(const CancelGuard &) = delete;
    CancelGuard(CancelGuard &&) = delete;
    CancelGuard &operator=(CancelGuard &&) = delete;
    ~CancelGuard() {
      if (enable_) {
        that_->Cancel(msg_id_);
      }
    }
    void Disable() { enable_ = false; }

   private:
    uint64_t msg_id_;
    PendingManager *that_;
    bool enable_{true};
  };
  CancelGuard MakeCancelGuard(uint64_t msg_id) { return {msg_id, this}; }

  // 随机 64 位ID：不可预测，且重启/多实例后不会与历史ID重复；
  // 跳过 0（protobuf 默认值，表示未设置）及仍在等待中的ID
  uint64_t NextId() {
    const std::lock_guard lock(lock_);
    uint64_t id = 0;
    do {
      id = random_engine_();
    } while (id == 0 || pending_.count(id) != 0);
    return id;
  }

 private:
  std::mutex lock_{};
  std::mt19937_64 random_engine_{std::random_device{}()};
  std::unordered_map<uint64_t, std::promise<TWaitFor>> pending_{};
};
}  // namespace greenseer
