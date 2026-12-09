// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <android/native_window.h>
#include <jni.h>

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <future>
#include <mutex>
#include <queue>
#include <thread>

namespace DuckStationAndroid
{
// Owns one strong ANativeWindow reference. The Java Surface may be destroyed
// independently, so native code must keep this reference for the EGL lifetime.
class AndroidSurface final
{
public:
  AndroidSurface() = default;
  ~AndroidSurface();

  AndroidSurface(const AndroidSurface&) = delete;
  AndroidSurface& operator=(const AndroidSurface&) = delete;

  bool Set(JNIEnv* env, jobject surface);
  ANativeWindow* Acquire() const;
  void Clear();
  bool IsValid() const;

private:
  mutable std::mutex m_mutex;
  ANativeWindow* m_window = nullptr;
  std::uint64_t m_generation = 0;
};

// DuckStation's Host::RunOnCPUThread contract is serialized through the VM
// thread. The future host loop calls Pump() from that thread; blocking callers
// are released only after their task has actually run.
class CPUThreadDispatcher final
{
public:
  void SetCPUThread(std::thread::id id);
  bool IsCPUThread() const;
  void Run(std::function<void()> task, bool block);
  std::size_t Pump();

private:
  mutable std::mutex m_mutex;
  std::queue<std::packaged_task<void()>> m_tasks;
  std::thread::id m_cpu_thread{};
};

} // namespace DuckStationAndroid
