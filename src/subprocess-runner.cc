// Runner SubOS native parallel subprocess backend for Ninja (rbc64-runner)
// Uses Runner SubOS `Process.execCaptureMem` (runner.host.ldl) + C++20 std::thread.

#include "subprocess.h"
#include "util.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

extern "C" {
__attribute__((import_module("Process"), import_name("execCaptureMem")))
int64_t rbc_proc_exec_capture_mem(int64_t cmdPtr, int64_t cmdLen,
                                  int64_t cwdPtr, int64_t cwdLen,
                                  int64_t outPtr, int64_t outCap);
}

Subprocess::Subprocess(bool use_console) : use_console_(use_console) {}

Subprocess::~Subprocess() {
  if (worker_.joinable()) {
    worker_.join();
  }
}

bool Subprocess::Start(SubprocessSet* set, const std::string& command) {
  std::string cwd = GetWorkingDirectory();
  std::string cmd_copy = command;
  bool console = use_console_;

  worker_ = std::thread([this, set, cmd = std::move(cmd_copy), wd = std::move(cwd), console]() {
    int64_t rc = -1;
    if (console) {
      rc = rbc_proc_exec_capture_mem(
          static_cast<int64_t>(reinterpret_cast<uintptr_t>(cmd.data())),
          static_cast<int64_t>(cmd.size()),
          static_cast<int64_t>(reinterpret_cast<uintptr_t>(wd.data())),
          static_cast<int64_t>(wd.size()),
          0, 0);
    } else {
      // Capture up to 256 KB of combined stdout+stderr per command
      static constexpr size_t kCapBytes = 256u * 1024u + 8u;
      std::vector<uint8_t> cap(kCapBytes, 0);
      rc = rbc_proc_exec_capture_mem(
          static_cast<int64_t>(reinterpret_cast<uintptr_t>(cmd.data())),
          static_cast<int64_t>(cmd.size()),
          static_cast<int64_t>(reinterpret_cast<uintptr_t>(wd.data())),
          static_cast<int64_t>(wd.size()),
          static_cast<int64_t>(reinterpret_cast<uintptr_t>(cap.data())),
          static_cast<int64_t>(cap.size()));
      uint64_t got = 0;
      std::memcpy(&got, cap.data(), 8);
      if (got > kCapBytes - 8u) got = kCapBytes - 8u;
      if (got > 0) {
        buf_.assign(reinterpret_cast<const char*>(cap.data() + 8), static_cast<size_t>(got));
      }
    }

    exit_status_ = (rc == 0) ? ExitSuccess : ExitFailure;
    {
      std::lock_guard<std::mutex> lk(set->mu_);
      done_ = true;
      set->completed_pending_.push_back(this);
    }
    set->cv_.notify_one();
  });
  return true;
}

ExitStatus Subprocess::Finish() {
  if (worker_.joinable()) {
    worker_.join();
  }
  return exit_status_;
}

bool Subprocess::Done() const {
  return done_;
}

const std::string& Subprocess::GetOutput() const {
  return buf_;
}

SubprocessSet::SubprocessSet() = default;

SubprocessSet::~SubprocessSet() {
  Clear();
}

Subprocess* SubprocessSet::Add(const std::string& command, bool use_console) {
  Subprocess* subproc = new Subprocess(use_console);
  if (!subproc->Start(this, command)) {
    delete subproc;
    return nullptr;
  }
  running_.push_back(subproc);
  return subproc;
}

SubprocessSet::WorkResult SubprocessSet::DoWork() {
  if (running_.empty()) {
    return WorkResult::NoWork;
  }

  std::vector<Subprocess*> ready;
  {
    std::unique_lock<std::mutex> lk(mu_);
    cv_.wait(lk, [this]() { return !completed_pending_.empty(); });
    ready.swap(completed_pending_);
  }

  for (Subprocess* sp : ready) {
    if (sp->worker_.joinable()) {
      sp->worker_.join();
    }
    auto it = std::find(running_.begin(), running_.end(), sp);
    if (it != running_.end()) {
      running_.erase(it);
    }
    finished_.push(sp);
  }
  return WorkResult::SubprocFinished;
}

Subprocess* SubprocessSet::NextFinished() {
  if (finished_.empty()) {
    return nullptr;
  }
  Subprocess* sp = finished_.front();
  finished_.pop();
  return sp;
}

void SubprocessSet::Clear() {
  for (Subprocess* sp : running_) {
    if (sp->worker_.joinable()) {
      sp->worker_.join();
    }
    delete sp;
  }
  running_.clear();
  while (!finished_.empty()) {
    delete finished_.front();
    finished_.pop();
  }
  completed_pending_.clear();
}
