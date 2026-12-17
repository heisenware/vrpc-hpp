// SPDX-License-Identifier: MIT
// Copyright (c) 2018 Dr. Burkhard Heisen

// Who listens to the events of bound code (protocol, section 12)

#ifndef VRPC_EVENTS_HPP
#define VRPC_EVENTS_HPP

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <vrpc/json.hpp>
#include <vrpc/registration.hpp>

namespace vrpc {

// Sends what bound code calls back with: the arguments "a" - or "end", why a
// subscription ended - under the id "i" to the sender "s" of the request, who
// speaks the protocol version "v"
typedef std::function<void(const json&)> CallbackHandler;

namespace detail {

// Singleton helper
template <typename T>
inline T& init() {
  static T t;
  return t;
}

inline void warn(const std::string& message) {
  std::cerr << "[WARNING] " + message + "\n" << std::flush;
}

// Sends the arguments a listener is called with to whoever listens
typedef std::function<void(const json& args)> Emitter;

inline bool starts_with(const std::string& text, const std::string& start) {
  return text.compare(0, start.size(), start) == 0;
}

inline bool is_subscription(const json& argument) {
  return argument.is_string() &&
         starts_with(argument.get_ref<const std::string&>(), "__e__");
}

inline bool is_callback(const json& argument) {
  return argument.is_string() &&
         starts_with(argument.get_ref<const std::string&>(), "__f__");
}

// Whether who sent this speaks at least protocol 4. Older clients take every
// message for an event, and may use one id for several functions (VER-1).
inline bool speaks_4(const json& version) {
  return version.is_number() && version.get<double>() >= 4;
}

// Who is called by all instances of a class gets the name of the one that calls
// first (ALL-3). Without an instance the arguments are as they are.
inline json name_instance(const json& instance, const json& args) {
  if (instance.is_null()) return args;
  json named = json::array({instance});
  for (const auto& arg : args) named.push_back(arg);
  return named;
}

// Makes equal arguments equal texts: objects are sorted already, 1.0 is a 1
inline json normalize(const json& value) {
  if (value.is_number_float()) {
    const double number = value.get<double>();
    const double max = 9007199254740992.0;  // up to here every integer exists
    if (number == std::floor(number) && std::fabs(number) < max) {
      return static_cast<std::int64_t>(number);
    }
  } else if (value.is_structured()) {
    json copy = value;
    for (auto& element : copy) element = normalize(element);
    return copy;
  }
  return value;
}

// Which functions call a listener that another function removes: "onValue" for
// "offValue", "on" and "addListener" for "removeListener". Returns nothing for
// a function that removes none. Clients that know "__unsubscribe__" do not use
// them any more (EV-16, VER-1).
class Remover {
  std::vector<std::string> _twins;
  bool _is_remover = true;
  bool _is_of_all = false;

  static bool has_prefix(const std::string& name, const std::string& prefix) {
    return name.size() > prefix.size() && starts_with(name, prefix) &&
           std::isupper(static_cast<unsigned char>(name[prefix.size()]));
  }

 public:
  Remover(const std::string& function, const json& version) {
    if (function == "off" || function == "removeListener") {
      _twins = {"on", "addListener"};
    } else if (has_prefix(function, "off")) {
      _twins = {"on" + function.substr(3)};
    } else if (!speaks_4(version) && (has_prefix(function, "unmonitor") ||
                                      has_prefix(function, "unsignal"))) {
      _twins = {function.substr(2)};
    } else if (!speaks_4(version) && has_prefix(function, "remove")) {
      _is_of_all = true;
    } else {
      _is_remover = false;
    }
  }

  explicit operator bool() const { return _is_remover; }

  const std::vector<std::string>& twins() const { return _twins; }

  bool removes(const std::string& function) const {
    for (const auto& twin : _twins) {
      if (twin == function) return true;
    }
    return _is_of_all;
  }
};

/**
 * The book of registrations and subscriptions.
 *
 * An event function calls a listener again and again. The first request for it
 * calls the function, with a listener that passes every event on to all
 * subscriptions. Further requests for the same function and arguments only add
 * subscriptions. When the last one leaves, the registration is released. If the
 * function returned none it stays as it is, silent until somebody asks again.
 */
class Events {
  typedef std::chrono::steady_clock Clock;

  struct Subscription {
    std::string sender;
    json version;
    json label;
    // Whether it is one of all instances, whose events tell which one it was
    bool is_of_all;
  };
  // By id, which names the topic the events go to
  typedef std::map<std::string, Subscription> Subscriptions;

  // Events per second, over the last seconds
  class Rate {
    Clock::time_point _start = Clock::now();
    std::uint64_t _count = 0;
    double _last = -1;

    double measure() const {
      const std::chrono::duration<double> elapsed = Clock::now() - _start;
      return _count / (std::max)(elapsed.count(), 1.0);
    }

    bool is_over() const {
      return Clock::now() - _start >= std::chrono::seconds(5);
    }

   public:
    void count() {
      if (is_over()) {
        _last = measure();
        _start = Clock::now();
        _count = 0;
      }
      ++_count;
    }

    double get() const { return is_over() || _last < 0 ? measure() : _last; }
  };

 public:
  // One call of an event function, shared by all who want its events
  class Source {
    friend class Events;

    // The book's, also for what belongs to this source alone. Held neither
    // while bound code runs nor while messages are sent.
    std::shared_ptr<std::mutex> _mutex;
    std::string _context;
    std::string _function;
    json _args;  // without listeners and callbacks
    std::string _key;
    // One per listener the function takes
    std::vector<Subscriptions> _listeners;
    // While a subscription is greeted, what this thread emits is for it alone
    std::string _greeted;
    std::thread::id _greeter;
    std::uint64_t _count = 0;
    Rate _rate;
    // What the function answered, {} if nothing
    json _answer = json::object();
    Registration _registration;

    bool is_silent() const {
      for (const auto& listener : _listeners) {
        if (!listener.empty()) return false;
      }
      return true;
    }
  };
  typedef std::shared_ptr<Source> SourcePtr;

  // What a request for events came to
  struct Declaration {
    SourcePtr source;
    bool is_first;                       // the function is to be called
    std::vector<std::string> newcomers;  // ids the source did not know
  };

 private:
  typedef std::map<std::string, SourcePtr> Sources;

  std::shared_ptr<std::mutex> _mutex = std::make_shared<std::mutex>();
  // By context, a class or an instance, and by function and arguments
  std::map<std::string, Sources> _sources;

 public:
  static bool is_declaration(const json& args) {
    for (const auto& arg : args) {
      if (is_subscription(arg)) return true;
    }
    return false;
  }

  /**
   * Adds the subscriptions of a request. Throws for one that its client uses
   * for something else already (EV-6).
   */
  Declaration declare(const json& request, const bool is_of_all) {
    const std::string context = request.at("c").get<std::string>();
    const std::string function = request.at("f").get<std::string>();
    const json& args = request.at("a");
    const json version = request.value("v", json());
    const std::string key = make_key(function, args);
    std::vector<std::string> ids;
    for (const auto& arg : args) {
      if (is_subscription(arg)) ids.push_back(arg.get<std::string>());
    }

    std::lock_guard<std::mutex> lock(*_mutex);
    if (speaks_4(version)) check_ids(context, key, ids);
    Declaration declaration;
    SourcePtr& source = _sources[context][key];
    declaration.is_first = !source;
    if (!source) {
      source = std::make_shared<Source>();
      source->_mutex = _mutex;
      source->_context = context;
      source->_function = function;
      source->_args = strip(args);
      source->_key = key;
      source->_listeners.resize(ids.size());
    }
    for (std::size_t i = 0; i < ids.size(); ++i) {
      // One id for two listeners of a function is one subscription
      if (std::find(ids.begin(), ids.begin() + i, ids[i]) != ids.begin() + i) {
        continue;
      }
      const auto added = source->_listeners[i].emplace(ids[i], Subscription());
      Subscription& subscription = added.first->second;
      if (added.second) {
        declaration.newcomers.push_back(ids[i]);
        subscription.is_of_all = is_of_all;
      }
      // The latest declaration counts
      subscription.sender = request.value("s", "");
      subscription.version = version;
      const auto labels = request.find("l");
      if (labels != request.end() && labels->is_object() &&
          labels->contains(ids[i])) {
        subscription.label = (*labels)[ids[i]];
      }
    }
    declaration.source = source;
    return declaration;
  }

  // The listener to call the function with, the index-th it takes. It may be
  // kept for as long as one likes, and be called by any thread.
  static Emitter make_listener(const SourcePtr& source, std::size_t index) {
    const std::weak_ptr<Source> known = source;
    return [known, index](const json& args) {
      const SourcePtr source = known.lock();
      if (!source) return;
      std::vector<json> messages;
      {
        std::lock_guard<std::mutex> lock(*source->_mutex);
        const bool is_greeting = source->_greeter == std::this_thread::get_id();
        if (!is_greeting) {
          ++source->_count;
          source->_rate.count();
        }
        for (const auto& kv : source->_listeners[index]) {
          if (is_greeting && kv.first != source->_greeted) continue;
          const json instance =
              kv.second.is_of_all ? json(source->_context) : json();
          messages.push_back(make_message(kv.first, kv.second, "a",
                                          name_instance(instance, args)));
        }
      }
      for (const auto& message : messages) init<CallbackHandler>()(message);
    };
  }

  // The function returned: what every declaration is answered with
  void settle(const SourcePtr& source,
              const json& answer,
              Registration&& registration) {
    bool is_there;
    {
      std::lock_guard<std::mutex> lock(*_mutex);
      source->_answer = answer;
      source->_registration = std::move(registration);
      is_there = is_known(*source);
    }
    // Its instance may have been deleted by the function itself
    if (!is_there) release(*source);
  }

  // The function threw
  void drop(const SourcePtr& source) {
    std::lock_guard<std::mutex> lock(*_mutex);
    if (is_known(*source)) remove(*source);
  }

  json get_answer(const SourcePtr& source) const {
    std::lock_guard<std::mutex> lock(*_mutex);
    return source->_answer;
  }

  void greet(const Declaration& declaration) {
    Source& source = *declaration.source;
    if (!source._registration.can_greet()) return;
    for (const auto& id : declaration.newcomers) {
      set_greeted(source, id, std::this_thread::get_id());
      run(source, "greet", [&] { source._registration.greet(); });
      set_greeted(source, "", std::thread::id());
    }
  }

  /**
   * Withdraws what a request "__unsubscribe__" names: ids, or ids on a single
   * context. Only ever those of its sender.
   */
  void unsubscribe(const json& entries, const std::string& sender) {
    for (const auto& entry : entries) {
      const bool is_object = entry.is_object();
      const json id = is_object ? entry.value("id", json()) : entry;
      const json context = is_object ? entry.value("context", json()) : json();
      if (!id.is_string() || (is_object && !context.is_string())) continue;
      withdraw([&](const Source& source, const std::string& held,
                   const Subscription& subscription) {
        return held == id && subscription.sender == sender &&
               (!is_object || source._context == context);
      });
    }
  }

  // Withdraws everything a connection has
  void unsubscribe(const std::string& sender) {
    withdraw([&](const Source&, const std::string&,
                 const Subscription& subscription) {
      return subscription.sender == sender;
    });
  }

  /**
   * Withdraws what a request for a remover names: the subscription with the
   * remover's own arguments, or all that its id has on the functions it is for.
   */
  void unsubscribe(const json& request, const Remover& remover) {
    const std::string context = request.at("c").get<std::string>();
    const std::string sender = request.value("s", "");
    const json& args = request.at("a");
    std::vector<std::string> keys;
    for (const auto& twin : remover.twins()) {
      keys.push_back(make_key(twin, args));
    }
    for (const auto& arg : args) {
      if (!is_subscription(arg)) continue;
      const auto is_meant = [&](const Source& source, const std::string& id,
                                const Subscription& subscription) {
        return id == arg && subscription.sender == sender &&
               source._context == context && remover.removes(source._function);
      };
      const auto is_named = [&](const Source& source, const std::string& id,
                                const Subscription& subscription) {
        return is_meant(source, id, subscription) &&
               std::find(keys.begin(), keys.end(), source._key) != keys.end();
      };
      if (!withdraw(is_named)) withdraw(is_meant);
    }
  }

  // Withdraws what a connection has on an event of "on", on all without one
  void unsubscribe_event(const std::string& context,
                         const json& event,
                         const std::string& sender) {
    withdraw([&](const Source& source, const std::string&,
                 const Subscription& subscription) {
      return subscription.sender == sender && source._context == context &&
             (source._function == "on" || source._function == "addListener") &&
             (event.is_null() ||
              (!source._args.empty() && source._args[0] == event));
    });
  }

  // Whether a connection has any subscription
  bool has_subscriptions(const std::string& sender) const {
    std::lock_guard<std::mutex> lock(*_mutex);
    for (const auto& context : _sources) {
      for (const auto& kv : context.second) {
        for (const auto& listener : kv.second->_listeners) {
          for (const auto& subscription : listener) {
            if (subscription.second.sender == sender) return true;
          }
        }
      }
    }
    return false;
  }

  /**
   * Ends a registration for everybody and tells them so (EV-17, EV-20).
   * Returns whether there was one.
   */
  bool end(const std::string& context,
           const json& function,
           const json& args,
           const json& by) {
    SourcePtr source;
    std::vector<json> notices;
    {
      std::lock_guard<std::mutex> lock(*_mutex);
      const auto sources = _sources.find(context);
      if (sources == _sources.end()) return false;
      for (const auto& kv : sources->second) {
        if (kv.second->_function == function &&
            normalize(kv.second->_args) == normalize(args)) {
          source = kv.second;
        }
      }
      if (!source) return false;
      const json end{{"reason", "ended"}, {"by", by}, {"context", context}};
      for (const auto& listener : source->_listeners) {
        for (const auto& kv : listener) {
          if (!speaks_4(kv.second.version)) continue;
          notices.push_back(make_message(kv.first, kv.second, "end", end));
        }
      }
      remove(*source);
    }
    release(*source);
    for (const auto& notice : notices) init<CallbackHandler>()(notice);
    return true;
  }

  // What there is on a context (EV-19). Ids are secrets and not among it.
  json list(const std::string& context) const {
    json list = json::array();
    std::lock_guard<std::mutex> lock(*_mutex);
    const auto sources = _sources.find(context);
    if (sources == _sources.end()) return list;
    for (const auto& kv : sources->second) {
      const Source& source = *kv.second;
      json subscriptions = json::array();
      for (const auto& listener : source._listeners) {
        for (const auto& subscription : listener) {
          subscriptions.push_back({{"label", subscription.second.label},
                                   {"callAll", subscription.second.is_of_all}});
        }
      }
      list.push_back({{"function", source._function},
                      {"args", source._args},
                      {"state", source.is_silent() ? "silent" : "live"},
                      {"subscriptions", subscriptions},
                      {"events", source._count},
                      {"rate", source._rate.get()}});
    }
    return list;
  }

  // Releases everything on a context that ends, and tells nobody (INST-6)
  void forget(const std::string& context) {
    Sources sources;
    {
      std::lock_guard<std::mutex> lock(*_mutex);
      const auto it = _sources.find(context);
      if (it == _sources.end()) return;
      sources.swap(it->second);
      _sources.erase(it);
      for (const auto& kv : sources)
        kv.second->_listeners.assign(kv.second->_listeners.size(),
                                     Subscriptions());
    }
    for (const auto& kv : sources) release(*kv.second);
  }

  void forget_all() {
    std::vector<std::string> contexts;
    {
      std::lock_guard<std::mutex> lock(*_mutex);
      for (const auto& kv : _sources) contexts.push_back(kv.first);
    }
    for (const auto& context : contexts) forget(context);
  }

 private:
  static json make_message(const std::string& id,
                           const Subscription& subscription,
                           const char* key,
                           const json& value) {
    return {{key, value},
            {"i", id},
            {"s", subscription.sender},
            {"v", subscription.version}};
  }

  // What tells one call of a function from another. Who listens does not.
  static std::string make_key(const std::string& function, const json& args) {
    json key = json::array({function});
    for (const auto& arg : args) {
      key.push_back(is_subscription(arg) ? json(std::string("\0e", 2))
                    : is_callback(arg)   ? json(std::string("\0f", 2))
                                         : normalize(arg));
    }
    return key.dump();
  }

  static json strip(const json& args) {
    json rest = json::array();
    for (const auto& arg : args) {
      if (!is_subscription(arg) && !is_callback(arg)) rest.push_back(arg);
    }
    return rest;
  }

  // The functions below do not lock

  void check_ids(const std::string& context,
                 const std::string& key,
                 const std::vector<std::string>& ids) const {
    const auto sources = _sources.find(context);
    if (sources == _sources.end()) return;
    for (const auto& kv : sources->second) {
      if (kv.first == key) continue;
      for (const auto& listener : kv.second->_listeners) {
        for (const auto& id : ids) {
          if (!listener.count(id)) continue;
          throw std::runtime_error(
              "Subscription id already held here by " + kv.second->_function +
              " with other arguments: every target, function and arguments "
              "needs its own id");
        }
      }
    }
  }

  bool is_known(const Source& source) const {
    const auto sources = _sources.find(source._context);
    if (sources == _sources.end()) return false;
    const auto it = sources->second.find(source._key);
    return it != sources->second.end() && it->second.get() == &source;
  }

  // From here on its listeners are silent
  void remove(Source& source) {
    source._listeners.assign(source._listeners.size(), Subscriptions());
    const auto sources = _sources.find(source._context);
    const std::string key = source._key;  // may go with the last reference
    sources->second.erase(key);
    if (sources->second.empty()) _sources.erase(sources);
  }

  // The functions below run bound code, or lock

  void set_greeted(Source& source,
                   const std::string& id,
                   const std::thread::id& greeter) {
    std::lock_guard<std::mutex> lock(*_mutex);
    source._greeted = id;
    source._greeter = greeter;
  }

  template <typename Action>
  static void run(const Source& source,
                  const char* what,
                  const Action& action) {
    const std::string start = std::string("could not ") + what + " '" +
                              source._context + "::" + source._function + "': ";
    try {
      action();
    } catch (const std::exception& e) {
      warn(start + e.what());
    } catch (...) {
      warn(start + "unknown exception");
    }
  }

  static void release(Source& source) {
    run(source, "release", [&] { source._registration.release(); });
  }

  // Takes subscriptions out, and releases what nobody listens to any more.
  // Returns whether there were any.
  template <typename Predicate>
  bool withdraw(const Predicate& is_meant) {
    std::vector<SourcePtr> left;
    bool is_any = false;
    {
      std::lock_guard<std::mutex> lock(*_mutex);
      for (const auto& context : _sources) {
        for (const auto& kv : context.second) {
          bool is_changed = false;
          for (auto& listener : kv.second->_listeners) {
            for (auto it = listener.begin(); it != listener.end();) {
              const bool is_out = is_meant(*kv.second, it->first, it->second);
              is_changed = is_changed || is_out;
              it = is_out ? listener.erase(it) : std::next(it);
            }
          }
          is_any = is_any || is_changed;
          if (is_changed && kv.second->is_silent() &&
              kv.second->_registration.can_release()) {
            left.push_back(kv.second);
          }
        }
      }
      for (const auto& source : left) remove(*source);
    }
    for (const auto& source : left) release(*source);
    return is_any;
  }
};
}  // namespace detail
}  // namespace vrpc

#endif
