#pragma once
#include <future>
#include <mutex>
#include <unordered_map>

#include "agent.grpc.pb.h"

namespace greenseer {

class PendingContext {
 public:
  virtual ~PendingContext() = default;

  void Touch() { last_seen_ = std::chrono::steady_clock::now(); }
  bool IsTimeout() {
    return std::chrono::steady_clock::now() - last_seen_ > timeout_;
  }
  void SetTimeout(std::chrono::steady_clock::duration timeout) {
    timeout_ = timeout;
  }

 private:
  std::chrono::steady_clock::time_point last_seen_{
      std::chrono::steady_clock::now()};
  std::chrono::steady_clock::duration timeout_{std::chrono::seconds(10)};
};

template <typename TWaitFor>
class PendingManager {
 private:
  using TPromiseSharedPtr = std::shared_ptr<std::promise<TWaitFor>>;

  constexpr static std::chrono::steady_clock::duration kContextCheckInterval =
      std::chrono::seconds(10);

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

  std::optional<TWaitFor> WaitForReply(uint64_t msg_id,
                                       std::chrono::milliseconds timeout) {
    auto future = AsyncWaitForReply(msg_id, timeout);
    if (future.wait_for(timeout) != std::future_status::ready) {
      const std::lock_guard lock(lock_);
      pending_.erase(msg_id);
      return std::nullopt;
    }
    return future.get();
  }

  std::future<TWaitFor> AsyncWaitForReply(uint64_t msg_id,
                                          std::chrono::milliseconds timeout) {
    auto promise = std::make_shared<std::promise<TWaitFor>>();
    auto future = promise->get_future();
    {
      const std::lock_guard lock(lock_);
      pending_[msg_id] = promise;
    }
    return future;
  }

  void Touch() {
    const std::lock_guard lock(lock_);
    const auto now = std::chrono::steady_clock::now();
    if (!pending_ctx_.empty() && now - last_seen_ >= kContextCheckInterval) {
      for (auto iter = pending_ctx_.begin(); iter != pending_ctx_.end();) {
        if (iter->second->IsTimeout()) {
          iter = pending_ctx_.erase(iter);
        } else {
          ++iter;
        }
      }
    }
    last_seen_ = now;
  }

  std::chrono::steady_clock::time_point LastSeen() {
    const std::lock_guard lock(lock_);
    return last_seen_;
  }

  void SetReply(TWaitFor &msg) {
    TPromiseSharedPtr promise;
    {
      const std::lock_guard lock(lock_);
      last_seen_ = std::chrono::steady_clock::now();
      auto iter = pending_.find(msg.id());
      if (iter != pending_.end()) {
        promise = std::move(iter->second);
        pending_.erase(iter);
      }
    }
    if (promise) {
      promise->set_value(std::move(msg));
    }
  }

  bool Cancel(uint64_t msg_id) {
    TPromiseSharedPtr promise;
    {
      const std::lock_guard lock(lock_);
      const auto iter = pending_.find(msg_id);
      if (iter != pending_.end()) {
        promise = std::move(iter->second);
        pending_.erase(iter);
      }
    }
    if (promise) {
      promise->set_value(MakeInvalidMessage(msg_id));
      return true;
    }
    return false;
  }
  void Cancel() {
    lock_.lock();
    const auto pending = std::move(pending_);
    pending_.clear();
    lock_.unlock();

    for (const auto &[msg_id, promise] : pending) {
      if (promise) {
        promise->set_value(MakeInvalidMessage(msg_id));
      }
    }
  }

  class CancelGuard {
   private:
    uint64_t msg_id_;
    PendingManager *that_;
    bool enable_{true};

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
  };
  CancelGuard MakeCancelGuard(uint64_t msg_id) { return {msg_id, this}; }

  bool IsAlive(std::chrono::seconds offline_threshold) {
    const std::lock_guard lock(lock_);
    return std::chrono::steady_clock::now() - last_seen_ <= offline_threshold;
  }

  uint64_t NextId() { return next_id_.fetch_add(1); }

  std::recursive_mutex &Mutex() { return lock_; }

  template <typename TContext>
  std::shared_ptr<TContext> CreateContext(uint64_t msg_id) {
    const std::lock_guard lock(lock_);
    auto ptr = GetContextAndTouch<TContext>(msg_id);
    if (ptr) {
      return ptr;
    }
    ptr = std::make_shared<TContext>();
    pending_ctx_[msg_id] = ptr;
    return ptr;
  }

  template <typename TContext>
  std::shared_ptr<TContext> GetContextAndTouch(uint64_t msg_id) {
    const std::lock_guard lock(lock_);
    const auto iter = pending_ctx_.find(msg_id);
    if (iter != pending_ctx_.end()) {
      iter->second->Touch();
      return std::static_pointer_cast<TContext>(iter->second);
    }
    return {};
  }

  void RemoveContext(uint64_t msg_id) {
    const std::lock_guard lock(lock_);
    const auto iter = pending_ctx_.find(msg_id);
    if (iter != pending_ctx_.end()) {
      pending_ctx_.erase(iter);
    }
  }

 private:
  std::recursive_mutex lock_{};
  std::atomic<uint64_t> next_id_{1};
  std::unordered_map<uint64_t, TPromiseSharedPtr> pending_{};
  std::unordered_map<uint64_t, std::shared_ptr<PendingContext>> pending_ctx_{};
  std::chrono::steady_clock::time_point last_seen_{
      std::chrono::steady_clock::now()};
};
}  // namespace greenseer
