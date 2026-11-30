#pragma once

#include <atomic>
#include <memory>
#include <mutex>

namespace dxvk {

  /**
   * \brief Lazy-initialized object
   * 
   * Creates an object on demand with
   * the given constructor arguments.
   */
  template<typename T>
  class Lazy {

  public:

    template<typename... Args>
    T& get(Args&&... args) {
      // The fast path reads the pointer without holding the mutex, so it
      // must be atomic: acquire pairs with the release below so that a
      // reader that sees the pointer also sees the constructed object.
      T* object = m_ptr.load(std::memory_order_acquire);

      if (object)
        return *object;

      std::lock_guard lock(m_mutex);

      object = m_ptr.load(std::memory_order_relaxed);

      if (!object) {
        m_object = std::make_unique<T>(
          std::forward<Args>(args)...);
        object = m_object.get();
        m_ptr.store(object, std::memory_order_release);
      }

      return *object;
    }

  private:

    dxvk::mutex        m_mutex;
    std::unique_ptr<T> m_object;
    std::atomic<T*>    m_ptr = { nullptr };

  };

}