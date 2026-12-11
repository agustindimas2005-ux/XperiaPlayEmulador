// SPDX-License-Identifier: GPL-3.0-or-later
#include "duckstation_android_platform.h"

#include <android/log.h>
#include <android/native_window_jni.h>

#include <utility>

namespace DuckStationAndroid
{
AndroidSurface::~AndroidSurface()
{
  Clear();
}

bool AndroidSurface::Set(JNIEnv* env, jobject surface)
{
  ANativeWindow* next = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
  if (surface && !next)
  {
    __android_log_print(ANDROID_LOG_ERROR, "DuckStationAndroid",
                        "ANativeWindow_fromSurface() failed");
    return false;
  }

  ANativeWindow* previous = nullptr;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    previous = m_window;
    m_window = next;
    ++m_generation;
  }

  if (previous)
    ANativeWindow_release(previous);
  return true;
}

ANativeWindow* AndroidSurface::Acquire() const
{
  std::lock_guard<std::mutex> lock(m_mutex);
  if (m_window)
    ANativeWindow_acquire(m_window);
  return m_window;
}

void AndroidSurface::Clear()
{
  ANativeWindow* previous = nullptr;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    previous = m_window;
    m_window = nullptr;
    ++m_generation;
  }

  if (previous)
    ANativeWindow_release(previous);
}

bool AndroidSurface::IsValid() const
{
  std::lock_guard<std::mutex> lock(m_mutex);
  return m_window != nullptr;
}

void CPUThreadDispatcher::SetCPUThread(std::thread::id id)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_cpu_thread = id;
}

bool CPUThreadDispatcher::IsCPUThread() const
{
  std::lock_guard<std::mutex> lock(m_mutex);
  return m_cpu_thread == std::this_thread::get_id();
}

void CPUThreadDispatcher::Run(std::function<void()> task, bool block)
{
  if (!task)
    return;

  if (IsCPUThread())
  {
    task();
    return;
  }

  std::future<void> completion;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::packaged_task<void()> packaged(std::move(task));
    if (block)
      completion = packaged.get_future();
    m_tasks.emplace(std::move(packaged));
  }

  if (block)
    completion.get();
}

std::size_t CPUThreadDispatcher::Pump()
{
  if (!IsCPUThread())
  {
    __android_log_print(ANDROID_LOG_ERROR, "DuckStationAndroid",
                        "CPU task queue pumped from a non-CPU thread");
    return 0;
  }

  std::size_t count = 0;
  for (;;)
  {
    std::packaged_task<void()> task;
    {
      std::lock_guard<std::mutex> lock(m_mutex);
      if (m_tasks.empty())
        break;
      task = std::move(m_tasks.front());
      m_tasks.pop();
    }
    task();
    ++count;
  }
  return count;
}
} // namespace DuckStationAndroid
