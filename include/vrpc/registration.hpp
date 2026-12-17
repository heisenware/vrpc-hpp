// SPDX-License-Identifier: MIT
// Copyright (c) 2018 Dr. Burkhard Heisen

// What a function returns that keeps a listener and can let go of it again.
// Needs nothing else of this library, so that any class can use it.

#ifndef VRPC_REGISTRATION_HPP
#define VRPC_REGISTRATION_HPP

#include <functional>
#include <utility>

namespace vrpc {

/**
 * Undoes one call of an event function, for example:
 *
 *   vrpc::Registration onValue(const std::function<void(int)>& listener) {
 *     const int id = _next++;
 *     _listeners[id] = listener;
 *     return vrpc::Registration([this, id] { _listeners.erase(id); },
 *                               [this, listener] { listener(_value); });
 *   }
 *
 * Nothing happens when the object itself goes: code that does not want to
 * let go of its listener may ignore it.
 */
class Registration {
 public:
  typedef std::function<void()> Action;

  Registration() = default;

  /**
   * @param release Removes the listener. Runs once at most.
   * @param greet Calls the listener with what there is to know now, e.g. the
   * current value, before it returns. Runs for everybody who begins to listen,
   * the first one included, and reaches only them.
   */
  explicit Registration(Action release, Action greet = nullptr)
      : _release(std::move(release)), _greet(std::move(greet)) {}

  Registration(const Registration&) = delete;
  Registration& operator=(const Registration&) = delete;

  Registration(Registration&& other) { *this = std::move(other); }

  Registration& operator=(Registration&& other) {
    _release.swap(other._release);
    _greet.swap(other._greet);
    other._release = nullptr;
    other._greet = nullptr;
    return *this;
  }

  bool can_release() const { return bool(_release); }

  bool can_greet() const { return bool(_greet); }

  void release() {
    Action release;
    release.swap(_release);
    _greet = nullptr;
    if (release) release();
  }

  void greet() const {
    if (_greet) _greet();
  }

 private:
  Action _release;
  Action _greet;
};
}  // namespace vrpc

#endif
