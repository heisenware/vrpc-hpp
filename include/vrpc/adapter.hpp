/*
__/\\\________/\\\____/\\\\\\\\\______/\\\\\\\\\\\\\_________/\\\\\\\\\_
__\/\\\_______\/\\\__/\\\///////\\\___\/\\\/////////\\\____/\\\////////__
 __\//\\\______/\\\__\/\\\_____\/\\\___\/\\\_______\/\\\__/\\\/___________
  ___\//\\\____/\\\___\/\\\\\\\\\\\/____\/\\\\\\\\\\\\\/__/\\\_____________
   ____\//\\\__/\\\____\/\\\//////\\\____\/\\\/////////___\/\\\_____________
    _____\//\\\/\\\_____\/\\\____\//\\\___\/\\\____________\//\\\____________
     ______\//\\\\\______\/\\\_____\//\\\__\/\\\_____________\///\\\__________
      _______\//\\\_______\/\\\______\//\\\_\/\\\_______________\////\\\\\\\\\_
       ________\///________\///________\///__\///___________________\/////////__


Non-intrusively binds any C++ code and provides access in form of asynchronous
remote procedural callbacks (RPC).
Author: Dr. Burkhard C. Heisen (https://github.com/heisenware/vrpc-hpp)


Licensed under the MIT License <http://opensource.org/licenses/MIT>.
Copyright (c) 2018 - 2021 Dr. Burkhard C. Heisen
<burkhard.heisen@heisenware.com>.

Permission is hereby  granted, free of charge, to any  person obtaining a copy
of this software and associated  documentation files (the "Software"), to deal
in the Software  without restriction, including without  limitation the rights
to  use, copy,  modify, merge,  publish, distribute,  sublicense, and/or  sell
copies  of  the Software,  and  to  permit persons  to  whom  the Software  is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE  IS PROVIDED "AS  IS", WITHOUT WARRANTY  OF ANY KIND,  EXPRESS OR
IMPLIED,  INCLUDING BUT  NOT  LIMITED TO  THE  WARRANTIES OF  MERCHANTABILITY,
FITNESS FOR  A PARTICULAR PURPOSE AND  NONINFRINGEMENT. IN NO EVENT  SHALL THE
AUTHORS  OR COPYRIGHT  HOLDERS  BE  LIABLE FOR  ANY  CLAIM,  DAMAGES OR  OTHER
LIABILITY, WHETHER IN AN ACTION OF  CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE  OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#ifndef VRPC_ADAPTER_HPP
#define VRPC_ADAPTER_HPP

#define VRPC_VERSION_MAJOR 3
#define VRPC_VERSION_MINOR 2
#define VRPC_VERSION_PATCH 0

#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <typeindex>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <vector>
#if defined(VRPC_WITH_DL) && !defined(_WIN32)
#include <dlfcn.h>
#endif

#include <vrpc/events.hpp>
#include <vrpc/json.hpp>
#include <vrpc/registration.hpp>

// How VRPC_DEFINE_TYPE reads a member: like an argument, see NumberCheck
#undef VRPC_JSON_FROM
#define VRPC_JSON_FROM(Member) \
  ::vrpc::detail::get_checked_to(vrpc_json_j.at(#Member), vrpc_json_t.Member);

#ifdef VRPC_DEBUG
#define _VRPC_DEBUG \
  if (1) std::cout << "vrpc::" << __func__ << "\t"
#else
#define _VRPC_DEBUG \
  if (0) std::cout << "vrpc::" << __func__ << "\t"
#endif

// Add std::function to json's serializable types
namespace vrpc {

template <typename R, typename... Args>
struct adl_serializer<std::function<R(Args...)>> {
  static void to_json(json& j, const std::function<R(Args...)>& func) {
    j = std::string();  // Callbacks expect a string id as argument signature
  }

  static void from_json(const json& j, std::function<R(Args...)>& func) {}
};
}  // namespace vrpc

namespace vrpc {
namespace detail {

// Reference and CV qualifier remover
template <typename T>
using no_ref_no_const =
    typename std::remove_const<typename std::remove_reference<T>::type>::type;

// Throws for a number that does not fit the C++ type it is for. The JSON
// library would change it without a word: for an int 3000000000 to -1294967296
// and 1.9 to 1.
template <typename T, typename = void>
struct NumberCheck {
  static void run(const json&) {}
};

template <typename T>
inline void check_numbers(const json& j) {
  NumberCheck<typename std::remove_cv<T>::type>::run(j);
}

template <typename T>
bool is_in_range(const json& j, const std::true_type& /* is integral */) {
  typedef std::numeric_limits<T> limits;
  const std::uint64_t max = static_cast<std::uint64_t>((limits::max)());
  if (j.is_number_float()) {
    const double v = j.get<double>();
    // Unlike the maximum itself, the power of two above it is a double
    return v == std::floor(v) && v >= static_cast<double>((limits::min)()) &&
           v < std::ldexp(1.0, limits::digits);
  }
  if (j.is_number_unsigned()) return j.get<std::uint64_t>() <= max;
  const std::int64_t v = j.get<std::int64_t>();
  return v < 0 ? std::is_signed<T>::value &&
                     v >= static_cast<std::int64_t>((limits::min)())
               : static_cast<std::uint64_t>(v) <= max;
}

template <typename T>
bool is_in_range(const json& j, const std::false_type& /* is integral */) {
  return std::fabs(j.get<double>()) <= (std::numeric_limits<T>::max)();
}

// Every type that is too small for some of JSON's numbers
template <typename T>
struct NumberCheck<
    T,
    typename std::enable_if<(std::is_integral<T>::value &&
                             !std::is_same<T, bool>::value &&
                             sizeof(T) <= sizeof(std::uint64_t)) ||
                            std::is_same<T, float>::value>::type> {
  static void run(const json& j) {
    typedef std::is_integral<T> is_integral;
    if (!j.is_number() || is_in_range<T>(j, typename is_integral::type())) {
      return;
    }
    std::ostringstream ss;
    // The plus prints a char as number
    ss << j << " does not fit, allowed are "
       << (is_integral::value ? "whole numbers" : "numbers") << " from "
       << +std::numeric_limits<T>::lowest() << " to "
       << +(std::numeric_limits<T>::max)();
    throw std::out_of_range(ss.str());
  }
};

template <typename T>
struct NumberCheck<T, typename std::enable_if<std::is_enum<T>::value>::type>
    : NumberCheck<typename std::underlying_type<T>::type> {};

template <typename T, std::size_t N>
struct NumberCheck<T[N], void> {
  static void run(const json& j) {
    if (!j.is_array()) return;
    for (const auto& element : j) check_numbers<T>(element);
  }
};

template <typename... Ts>
struct NumberCheck<std::tuple<Ts...>, void> {
  static void run(const json& j) {
    if (!j.is_array() || j.size() != sizeof...(Ts)) return;
    std::size_t i = 0;
    const int dummy[] = {0, (check_numbers<Ts>(j[i++]), 0)...};
    static_cast<void>(dummy);
    static_cast<void>(i);
  }
};

template <typename T1, typename T2>
struct NumberCheck<std::pair<T1, T2>, void> : NumberCheck<std::tuple<T1, T2>> {
};

// What a container's JSON consists of: a map's object of its values only
template <typename T, typename = void>
struct element_of_object {
  typedef typename T::value_type type;
};

template <typename T>
struct element_of_object<T, void_t<typename T::mapped_type>> {
  typedef typename T::mapped_type type;
};

template <typename T>
struct NumberCheck<T, void_t<typename T::value_type>> {
  static void run(const json& j) {
    if (j.is_array()) {
      for (const auto& e : j) check_numbers<typename T::value_type>(e);
    } else if (j.is_object()) {
      for (const auto& e : j) {
        check_numbers<typename element_of_object<T>::type>(e);
      }
    }
  }
};

// Is JSON itself
template <>
struct NumberCheck<json, void> {
  static void run(const json&) {}
};

template <typename T>
inline T get_checked(const json& j) {
  check_numbers<T>(j);
  return j.get<T>();
}

template <typename T>
inline void get_checked_to(const json& j, T& value) {
  check_numbers<T>(j);
  j.get_to(value);
}

inline void pack_r(json&) {}

template <class Tfirst, class... Trest>
inline void pack_r(json& arr, const Tfirst& first, const Trest&... rest) {
  arr.push_back(first);
  detail::pack_r(arr, rest...);
}
}  // namespace detail

/**
 * Packs the arguments into a json object.
 *
 * @param args The arguments
 * @return json array filled with arguments
 *
 * And by the way: that's the "V" in VRPC (variadic template based arguments)
 * This feature that was introduced in C++11 sparked the idea for this library
 */
template <class... Ts>
inline json pack(const Ts&... args) {
  json arr = json::array();
  detail::pack_r(arr, args...);
  return arr;
}

namespace detail {

// The code below was formulated as an answer to StackOverflow and can be read
// here:
// http://stackoverflow.com/questions/10766112/c11-i-can-go-from-multiple-args-to-tuple-but-can-i-go-from-tuple-to-multiple

template <typename F, typename Tuple, bool Done, int Total, int... N>
struct call_impl {
  static auto call(F f, Tuple&& t) {
    return call_impl<F, Tuple, Total == 1 + sizeof...(N), Total, N...,
                     sizeof...(N)>::call(f, std::forward<Tuple>(t));
  }
};

template <typename F, typename Tuple, int Total, int... N>
struct call_impl<F, Tuple, true, Total, N...> {
  static auto call(F f, Tuple&& t) {
    return f(std::get<N>(std::forward<Tuple>(t))...);
  }
};
}  // namespace detail

/**
 * Call a function f with arguments unpacked from a std::tuple
 * @param f The function to be called
 * @param t A tuple containing representing the parameters
 */
template <typename F, typename Tuple>
auto call(F f, Tuple&& t) {
  typedef typename std::decay<Tuple>::type ttype;
  return detail::call_impl<
      F, Tuple, 0 == std::tuple_size<ttype>::value,
      std::tuple_size<ttype>::value>::call(f, std::forward<Tuple>(t));
}

namespace detail {

template <std::size_t... Is>
struct indices {};

template <std::size_t N, std::size_t... Is>
struct build_indices : build_indices<N - 1, N - 1, Is...> {};

template <std::size_t... Is>
struct build_indices<0, Is...> : indices<Is...> {};

template <int I>
struct placeholder {};

template <std::size_t... Is, typename Klass, typename Func>
auto variadic_bind_member(detail::indices<Is...>,
                          const Func& f,
                          const std::shared_ptr<Klass>& ptr)
    -> decltype(std::bind(f, ptr, placeholder<Is + 1>{}...)) {
  return std::bind(f, ptr, placeholder<Is + 1>{}...);
}
}  // namespace detail
}  // namespace vrpc

namespace std {
template <int I>
struct is_placeholder<vrpc::detail::placeholder<I>>
    : std::integral_constant<int, I> {};
}  // namespace std

namespace vrpc {

template <typename Klass, typename Func, typename... Args>
auto variadic_bind_member(const Func& f, const std::shared_ptr<Klass>& ptr)
    -> decltype(detail::variadic_bind_member(
        detail::build_indices<sizeof...(Args)>{},
        f,
        ptr)) {
  return detail::variadic_bind_member(detail::build_indices<sizeof...(Args)>{},
                                      f, ptr);
}

namespace detail {

template <std::size_t... Is, typename Func>
auto variadic_bind(detail::indices<Is...>, const Func& f)
    -> decltype(std::bind(f, placeholder<Is + 1>{}...)) {
  return std::bind(f, placeholder<Is + 1>{}...);
}
}  // namespace detail

template <typename Func, typename... Args>
auto variadic_bind(const Func& f)
    -> decltype(detail::variadic_bind(detail::build_indices<sizeof...(Args)>{},
                                      f)) {
  return detail::variadic_bind(detail::build_indices<sizeof...(Args)>{}, f);
}

struct Callback {
  static void register_callback_handler(const CallbackHandler& handler) {
    detail::init<CallbackHandler>() = handler;
  }
};

namespace detail {

// What a call needs besides its request, and what it leaves behind
struct CallContext {
  // Makes what a listener or callback sends with, by the index of its argument
  std::function<Emitter(int index)> get_emitter;
  // What an event function returned
  Registration registration;

  template <typename T>
  void set_result(json& request, T&& result) {
    request["r"] = std::forward<T>(result);
  }

  // Can not travel, its caller reads that all went well
  void set_result(json& request, Registration&& result) {
    request["r"] = true;
    registration = std::move(result);
  }
};

template <typename T>
struct CallbackT;

template <typename R, typename... Args>
struct CallbackT<std::function<R(Args...)>> {
  // May be called by several threads at once
  static std::function<R(Args...)> make(const Emitter& emit) {
    return [emit](Args... args) { emit(pack(args...)); };
  }
};

template <typename... Args>
struct is_std_function : std::false_type {};

template <typename... Args>
struct is_std_function<std::function<void(Args...)>> : std::true_type {};

template <typename... Args>
struct is_std_function<const std::function<void(Args...)>&> : std::true_type {};

template <int I, typename... Args>
struct unpack_impl;

/* This specialization will remove reference and CV qualifier and bring
 * back the recursion to the standard path using json::get().
 * Really, it should use json::get_ref() in combination with
 * std::tie(), however currently json does not support custom types in refs.
 */
template <int I, typename A, typename... Args>
struct unpack_impl<I, A, Args...> {
  template <typename T = A,
            typename std::enable_if<std::is_reference<T>::value &&
                                        !is_std_function<T>::value,
                                    int>::type = 0>
  static auto unpack(json& j, const CallContext& context)
      -> decltype(std::tuple_cat(
          std::make_tuple(std::declval<no_ref_no_const<T>>()),
          unpack_impl<I + 1, Args...>::unpack(j, context))) {
    typedef typename std::remove_const<
        typename std::remove_reference<T>::type>::type T_no_ref_no_const;
    return std::tuple_cat(
        std::make_tuple(get_checked<T_no_ref_no_const>(j["a"][I])),
        unpack_impl<I + 1, Args...>::unpack(j, context));
  }

  template <typename T = A,
            typename std::enable_if<!std::is_reference<T>::value &&
                                        !is_std_function<T>::value,
                                    int>::type = 0>
  static auto unpack(json& j, const CallContext& context)
      -> decltype(std::tuple_cat(
          std::make_tuple(std::declval<T>()),
          unpack_impl<I + 1, Args...>::unpack(j, context))) {
    return std::tuple_cat(std::make_tuple(get_checked<T>(j["a"][I])),
                          unpack_impl<I + 1, Args...>::unpack(j, context));
  }

  template <typename T = A,
            typename std::enable_if<is_std_function<T>::value, int>::type = 0>
  static auto unpack(json& j, const CallContext& context) {
    return std::tuple_cat(std::make_tuple(CallbackT<no_ref_no_const<T>>::make(
                              context.get_emitter(I))),
                          unpack_impl<I + 1, Args...>::unpack(j, context));
  }
};

template <int I, typename A>
struct unpack_impl<I, A> {
  template <typename T = A,
            typename std::enable_if<std::is_reference<T>::value &&
                                        !is_std_function<T>::value,
                                    int>::type = 0>
  static std::tuple<no_ref_no_const<T>> unpack(json& j,
                                               const CallContext& context) {
    return std::make_tuple(get_checked<no_ref_no_const<T>>(j["a"][I]));
  }

  template <typename T = A,
            typename std::enable_if<!std::is_reference<T>::value &&
                                        !is_std_function<T>::value,
                                    int>::type = 0>
  static std::tuple<T> unpack(json& j, const CallContext& context) {
    return std::make_tuple(get_checked<T>(j["a"][I]));
  }

  template <typename T = A,
            typename std::enable_if<is_std_function<T>::value, int>::type = 0>
  static auto unpack(json& j, const CallContext& context) {
    return std::make_tuple(
        CallbackT<no_ref_no_const<T>>::make(context.get_emitter(I)));
  }
};

template <int I>
struct unpack_impl<I> {
  static std::tuple<> unpack(json&, const CallContext&) { return {}; }
};

// How well an argument fits a parameter's type: not at all (0), once it is
// converted (1), or as it is (2). The id of a callback is a text as well, but
// rather a callback (3).
template <typename T,
          typename std::enable_if<is_std_function<T>::value, int>::type = 0>
int get_fit(const json& args, std::size_t index) {
  const json& arg = args.at(index);
  return is_callback(arg) || is_subscription(arg) ? 3 : 0;
}

template <typename T,
          typename std::enable_if<!is_std_function<T>::value, int>::type = 0>
int get_fit(const json& args, std::size_t index) {
  const json& arg = args.at(index);
  const json converted(get_checked<no_ref_no_const<T>>(arg));
  // Compared as text, because 1 equals 1.0 otherwise
  return converted.dump() == arg.dump() ? 2 : 1;
}

// Whether a text may be in a topic one publishes to. A broker closes the
// connection of whoever sends it another one, and takes an agent offline.
inline bool is_topic(const std::string& text) {
  std::uint32_t code = 0;
  int missing = 0;  // bytes of this character
  for (const unsigned char c : text) {
    if (missing > 0) {
      if ((c & 0xc0) != 0x80) return false;
      code = code << 6 | (c & 0x3f);
      --missing;
    } else if (c < 0x80) {
      code = c;
    } else if ((c & 0xe0) == 0xc0) {
      code = c & 0x1f;
      missing = 1;
    } else if ((c & 0xf0) == 0xe0) {
      code = c & 0x0f;
      missing = 2;
    } else if ((c & 0xf8) == 0xf0) {
      code = c & 0x07;
      missing = 3;
    } else {
      return false;
    }
    if (missing > 0) continue;
    const bool is_wildcard = code == '+' || code == '#';
    const bool is_control = code < 0x20 || (code >= 0x7f && code < 0xa0);
    // what Unicode reserves for a program's own use
    const bool is_internal =
        (code >= 0xfdd0 && code <= 0xfdef) || (code & 0xfffe) == 0xfffe;
    if (is_wildcard || is_control || is_internal) return false;
  }
  // Half of what MQTT allows leaves room for the levels around it
  return missing == 0 && !text.empty() && text.size() <= 0x7fff;
}

// Whether a text may be one level of such a topic
inline bool is_topic_level(const std::string& text) {
  return is_topic(text) && text.find('/') == std::string::npos;
}

// Whether a pattern matches a name: each '*' stands for any characters, also
// for none, and everything else for itself (protocol, ALL-5). Takes no longer
// than the product of both lengths, whatever they hold.
inline bool is_matching(const std::string& pattern, const std::string& name) {
  std::size_t p = 0;
  std::size_t n = 0;
  // The last '*', and where in the name what follows it was tried
  std::size_t star = std::string::npos;
  std::size_t tried = 0;
  while (n < name.size()) {
    if (p < pattern.size() && pattern[p] == '*') {
      star = p++;
      tried = n;
    } else if (p < pattern.size() && pattern[p] == name[n]) {
      ++p;
      ++n;
    } else if (star != std::string::npos) {
      p = star + 1;
      n = ++tried;
    } else {
      return false;
    }
  }
  return pattern.find_first_not_of('*', p) == std::string::npos;
}

// A pattern, or a list of them of which one has to match (ALL-4)
class Selection {
  std::vector<std::string> _patterns;

 public:
  explicit Selection(const json& selection) {
    const json list =
        selection.is_array() ? selection : json::array({selection});
    for (const auto& pattern : list) {
      if (!pattern.is_string() || pattern.get<std::string>().empty()) {
        _patterns.clear();
        break;
      }
      _patterns.push_back(pattern.get<std::string>());
    }
    if (_patterns.empty()) {
      throw std::invalid_argument("Invalid selection: " + selection.dump() +
                                  " (a pattern or a list of them)");
    }
  }

  bool has(const std::string& name) const {
    for (const auto& pattern : _patterns) {
      if (is_matching(pattern, name)) return true;
    }
    return false;
  }
};

// The connection that sent a request, empty when the program itself calls
inline std::string get_sender(const json& request) {
  const auto s = request.find("s");
  const bool is_there = s != request.end() && s->is_string();
  return is_there ? s->get<std::string>() : std::string();
}

// For messages, with what is not printable escaped
inline std::string quote(const std::string& text) {
  return json(text).dump(-1, ' ', false, json::error_handler_t::replace);
}
}  // namespace detail

/**
 * Unpack parameters into a tuple using perfect forwarding
 * @param j json of the request, with the arguments in its "a"
 * @param context makes the listeners and callbacks among them
 * @return std::tuple<Args...>
 */
template <typename... Args>
auto unpack(json& j, const detail::CallContext& context)
    -> decltype(detail::unpack_impl<0, Args...>::unpack(j, context)) {
  return detail::unpack_impl<0, Args...>::unpack(j, context);
}

namespace detail {

template <std::size_t I = 0, typename... Args>
inline typename std::enable_if<I == sizeof...(Args), void>::type get_signature(
    const std::string& signature,
    const std::tuple<Args...>&) {
  // end recursion
}

template <std::size_t I = 0, typename... Args>
    inline typename std::enable_if <
    I<sizeof...(Args), void>::type get_signature(std::string& signature,
                                                 const std::tuple<Args...>& t) {
  json j = {{"t", std::get<I>(t)}};
  if (!signature.empty()) signature += ":";
  signature += j["t"].type_name();
  return get_signature<I + 1, Args...>(signature, t);
}
}  // namespace detail

template <typename... Args>
inline std::string get_signature() {
  std::string signature;
  detail::get_signature(
      signature, std::tuple<typename std::remove_reference<Args>::type...>());
  return signature.empty() ? signature : "-" + signature;
}

inline std::string get_signature(const json& json) {
  std::string signature;
  for (const auto& it : json) {
    if (!signature.empty()) signature += ":";
    signature += it.type_name();
  }
  return signature.empty() ? signature : "-" + signature;
}

namespace detail {

template <typename T>
struct is_shared_ptr : std::false_type {};

template <typename T>
struct is_shared_ptr<std::shared_ptr<T>> : std::true_type {};
}  // namespace detail

// Value class
class Value {
 public:
  Value() noexcept : content(0) {}

  template <typename T>
  Value(const T& value)
      : content(new holder<
                typename std::remove_cv<typename std::decay<T>::type>::type>(
            value)) {}

  Value(const char* const& value) : Value(std::string(value)) {}

  /// Copy constructor
  Value(const Value& other)
      : content(other.content ? other.content->clone() : 0) {}

  /// Move constructor
  Value(Value&& other) : content(other.content) { other.content = 0; }

  template <typename T>
  Value(T&& value,
        typename std::enable_if<!std::is_same<Value&, T>::value>::type* = 0,
        typename std::enable_if<!std::is_const<T>::value>::type* = 0,
        typename std::enable_if<!detail::is_shared_ptr<T>::value>::type* = 0)
      : content(new holder<
                typename std::remove_cv<typename std::decay<T>::type>::type>(
            std::forward<T>(value))) {}

  ~Value() noexcept { delete content; }

 public:  // functions
  Value& swap(Value& rhs) noexcept {
    std::swap(content, rhs.content);
    return *this;
  }

  Value& operator=(const Value& rhs) {
    Value(rhs).swap(*this);
    return *this;
  }

  Value& operator=(Value&& rhs) noexcept {
    rhs.swap(*this);
    Value().swap(rhs);
    return *this;
  }

  template <typename T>
  Value& operator=(T&& rhs) {
    Value(static_cast<T&&>(rhs)).swap(*this);
    return *this;
  }

  Value& operator=(const char* const& rhs) {
    Value(std::string(rhs)).swap(*this);
    return *this;
  }

  // NOTE: Windows compiler is broken here
  // template <typename T>
  // operator const T&() const {
  //   return const_cast<Value*> (this)->template get<T>();
  // }

  // template <typename T>
  // operator T() const {
  //   return const_cast<Value*> (this)->template get<T>();
  // }

  template <typename T>
  T& operator=(T& rhs) {
    Value(rhs).swap(*this);
    return *this;
  }

  bool empty() const noexcept { return !content; }

  void clear() noexcept { Value().swap(*this); }

  std::type_index type() const noexcept {
    static std::type_index void_type(typeid(void));
    return content ? content->type() : void_type;
  }

  template <typename T>
  inline const T& get() const {
    // TODO Check type correctness here
    // TODO implement by specialization and not by overload
    return _get<T>(typename detail::is_shared_ptr<T>::type());
  }

 private:  // functions
  template <typename T>
  inline const T& _get(const std::true_type&) const {
    return static_cast<holder<typename std::remove_cv<T>::type>*>(content)
        ->held;
  }

  template <typename T>
  inline const T& _get(const std::false_type&) const {
    return *(
        static_cast<holder<typename std::remove_cv<T>::type>*>(content)->held);
  }

 private:  // types
  class placeholder {
   public:  // structors
    virtual ~placeholder() {}

   public:  // queries
    virtual std::type_index type() const noexcept = 0;

    virtual placeholder* clone() const = 0;
  };

  template <typename T>
  class holder : public placeholder {
   public:  // structors
    holder(const T& value) : held(new T(value)) {}

    holder(T&& value) : held(new T(static_cast<T&&>(value))) {}

   public:  // queries
    virtual std::type_index type() const noexcept {
      return std::type_index(typeid(T));
    }

    virtual placeholder* clone() const {
      // This copies a std::shared_ptr!
      return new holder(*held);
    }

    holder& operator=(const holder&) = delete;

   public:  // representation
    std::shared_ptr<T> held;
  };

  template <typename T>
  class holder<std::shared_ptr<T>> : public placeholder {
   public:
    holder(const std::shared_ptr<T>& value) : held(value) {}

   public:  // queries
    virtual std::type_index type() const noexcept {
      return std::type_index(typeid(T));
    }

    virtual placeholder* clone() const {
      // This copies a std::shared_ptr!
      return new holder(held);
    }

    holder& operator=(const holder&) = delete;

   public:  // representation
    std::shared_ptr<T> held;
  };

  placeholder* content;
};

inline bool operator==(const Value& lhs, const char& rhs) {
  return lhs.get<char>() == rhs;
}

class Function {
 public:
  Function() {}

  virtual ~Function() {}

  template <typename T>
  void bind_instance(const std::shared_ptr<T>& instance) {
    this->do_bind_instance(Value(instance));
  }

  void call_function(json& json, detail::CallContext& context) {
    this->do_call_function(json, context);
  }

  // How well these arguments fit, 0 when the function can not take them
  int get_fit(const json& args) const { return this->do_get_fit(args); }

  std::shared_ptr<Function> clone() { return this->do_clone(); }

 protected:
  virtual void do_bind_instance(const Value& instance) = 0;
  virtual void do_call_function(json& json, detail::CallContext& context) = 0;
  virtual int do_get_fit(const json& args) const = 0;
  virtual std::shared_ptr<Function> do_clone() = 0;
};

// A function with these parameters
template <typename... Args>
class FunctionOf : public Function {
 protected:
  virtual int do_get_fit(const json& args) const {
    try {
      return sum_fits(args, detail::build_indices<sizeof...(Args)>{});
    } catch (...) {
      return 0;  // what can not be converted does not fit
    }
  }

 private:
  // One more than the parameters' fits, as a function may have none
  template <std::size_t... Is>
  static int sum_fits(const json& args, const detail::indices<Is...>&) {
    const int fits[] = {1, detail::get_fit<Args>(args, Is)...};
    int sum = 0;
    for (const int fit : fits) {
      if (fit == 0) return 0;
      sum += fit;
    }
    return sum;
  }
};

template <typename Klass, typename Lambda, typename Ret, typename... Args>
class MemberFunction : public FunctionOf<Args...> {
  Lambda _lambda;
  std::shared_ptr<Klass> _ptr;

 public:
  MemberFunction(const Lambda& lambda) : _lambda(lambda) {}

  virtual ~MemberFunction() = default;

  virtual std::shared_ptr<Function> do_clone() {
    auto ptr = std::make_shared<MemberFunction>(_lambda);
    return std::static_pointer_cast<Function>(ptr);
  }

  virtual void do_call_function(json& json, detail::CallContext& context) {
    try {
      context.set_result(json, vrpc::call(_lambda(_ptr), vrpc::unpack<Args...>(
                                                             json, context)));
    } catch (const std::exception& e) {
      json["e"] = std::string(e.what());
    }
  }

  virtual void do_bind_instance(const Value& instance) {
    _ptr = instance.get<std::shared_ptr<Klass>>();
  }
};

template <typename Klass, typename Lambda, typename... Args>
class MemberFunction<Klass, Lambda, void, Args...>
    : public FunctionOf<Args...> {
  Lambda _lambda;
  std::shared_ptr<Klass> _ptr;

 public:
  MemberFunction(const Lambda& lambda) : _lambda(lambda) {}

  virtual ~MemberFunction() = default;

  virtual std::shared_ptr<Function> do_clone() {
    auto ptr = std::make_shared<MemberFunction>(_lambda);
    return std::static_pointer_cast<Function>(ptr);
  }

  virtual void do_call_function(json& json, detail::CallContext& context) {
    try {
      vrpc::call(_lambda(_ptr), vrpc::unpack<Args...>(json, context));
    } catch (const std::exception& e) {
      json["e"] = std::string(e.what());
    }
  }

  virtual void do_bind_instance(const Value& instance) {
    _ptr = instance.get<std::shared_ptr<Klass>>();
  }
};

template <typename Lambda, typename Ret, typename... Args>
class StaticFunction : public FunctionOf<Args...> {
  Lambda _lambda;

 public:
  StaticFunction(const Lambda& lambda) : _lambda(lambda) {}

  virtual ~StaticFunction() = default;

  virtual std::shared_ptr<Function> do_clone() {
    auto ptr = std::make_shared<StaticFunction>(_lambda);
    return std::static_pointer_cast<Function>(ptr);
  }

  virtual void do_call_function(json& json, detail::CallContext& context) {
    try {
      context.set_result(
          json, vrpc::call(_lambda(), vrpc::unpack<Args...>(json, context)));
    } catch (const std::exception& e) {
      json["e"] = std::string(e.what());
    }
  }

  virtual void do_bind_instance(const Value&) {
    // Nothing to bind, static function
  }
};

template <typename Lambda, typename... Args>
class StaticFunction<Lambda, void, Args...> : public FunctionOf<Args...> {
  Lambda _lambda;

 public:
  StaticFunction(const Lambda& lambda) : _lambda(lambda) {}

  virtual ~StaticFunction() = default;

  virtual std::shared_ptr<Function> do_clone() {
    auto ptr = std::make_shared<StaticFunction>(_lambda);
    return std::static_pointer_cast<Function>(ptr);
  }

  virtual void do_call_function(json& json, detail::CallContext& context) {
    try {
      vrpc::call(_lambda(), vrpc::unpack<Args...>(json, context));
    } catch (const std::exception& e) {
      json["e"] = std::string(e.what());
    }
  }

  virtual void do_bind_instance(const Value&) {
    // Nothing to bind, static function
  }
};

template <typename Lambda, typename... Args>
class ConstructorFunction : public FunctionOf<Args...> {
  Lambda _lambda;

 public:
  ConstructorFunction(const Lambda& lambda) : _lambda(lambda) {}

  virtual ~ConstructorFunction() = default;

  virtual std::shared_ptr<Function> do_clone() {
    auto ptr = std::make_shared<ConstructorFunction>(_lambda);
    return std::static_pointer_cast<Function>(ptr);
  }

  virtual void do_call_function(json& json, detail::CallContext& context) {
    try {
      context.set_result(json, vrpc::call(_lambda(json), vrpc::unpack<Args...>(
                                                             json, context)));
    } catch (const std::exception& e) {
      json["e"] = std::string(e.what());
    }
  }

  virtual void do_bind_instance(const Value&) {
    // Nothing to bind
  }
};

struct required {};

namespace detail {
struct param {
  json j;
  template <typename DefaultType>
  param(const std::string& name,
        const DefaultType& default_value,
        const std::string& description) {
    // json tmp{{"t", type()}};
    // j["type"] = tmp["t"].type_name();
    j["name"] = name;
    j["optional"] = true;
    j["default"] = default_value;
    j["description"] = description;
  }
  param(const std::string& name,
        const required& default_value,
        const std::string& description) {
    // json tmp{{"t", type()}};
    // j["type"] = tmp["t"].type_name();
    j["name"] = name;
    j["optional"] = false;
    j["default"] = nullptr;
    j["description"] = description;
  }
};

template <typename ValueType>
struct ret {
  json j;
  ret(const std::string& description) {
    j["type"] = json(ValueType()).type_name();
    j["description"] = description;
  }
};
// A client takes the function for one that calls back again and again, which
// its name alone may not tell (protocol, CL-8)
template <>
struct ret<Registration> {
  json j;
  ret(const std::string& description) {
    j["type"] = "Registration";
    j["description"] = description;
  }
};
template <>
struct ret<void> {
  json j;
  ret(const std::string& description) {
    j["type"] = "void";
    j["description"] = description;
  }
};
}  // namespace detail

class LocalFactory {
  friend LocalFactory& detail::init<LocalFactory>();
  friend class Proxy;
  friend class MqttClient;

 public:
  struct InstanceInfo {
    std::string name;
    std::string class_name;
    // Shared ones are there for everybody, and class infos list them
    bool is_isolated;
    // The connection that created an isolated one and that it is there for.
    // Empty if it was the program itself, then everybody may use it.
    std::string owner;
  };
  typedef std::function<void(const InstanceInfo&, bool is_there)>
      InstanceHandler;

 private:
  struct Instance {
    Value object;
    InstanceInfo info;
    // False once it is deleted. Its callbacks are silent then, whoever still
    // calls them.
    std::shared_ptr<std::atomic<bool>> is_alive;
  };
  typedef std::unordered_map<std::string, Instance> Instances;
  // Several when JSON can not tell their parameters apart, e.g. int and double.
  // The most recent one is the last.
  typedef std::vector<std::shared_ptr<Function>> Overloads;
  typedef std::unordered_map<std::string, Overloads> StringFunctionMap;
  typedef std::unordered_map<std::string, StringFunctionMap> FunctionRegistry;
  typedef std::unordered_map<std::string, json> MetaData;
  typedef std::unordered_map<std::string, std::set<std::string>> FunctionNames;

  std::set<std::string> _classes;
  // Maps: class_name => function_name => functionCallback
  FunctionRegistry _class_function_registry;
  // Maps: instanceId or, for static functions, class_name => function_name =>
  // functionCallback
  FunctionRegistry _function_registry;
  Instances _instances;
  InstanceHandler _instance_handler;
  // Has a lock of its own
  detail::Events _events;
  // Optional schema information
  MetaData _meta_data;
  // Maps: class_name => names of functions that have side effects although
  // const (VRPC_SIDE_EFFECTS)
  FunctionNames _side_effects;
  // Maps: class_name => names, with signature, of functions that are not const
  // in at least one overload
  FunctionNames _not_const;
  // An agent creates, calls and deletes instances on one thread and announces
  // them on another. Guards everything that changes after the bindings are
  // registered. Never held while a bound constructor, function or destructor
  // runs: each of them may block for as long as it likes.
  std::mutex _mutex;

 public:
  template <typename Klass, typename... Args>
  static void register_constructor(const std::string& class_name) {
    LocalFactory::inject_create_function<Klass, Args...>(class_name, true);
    LocalFactory::inject_create_function<Klass, Args...>(class_name, false);
    LocalFactory::inject_delete_function<Klass>(class_name);
    LocalFactory& rf = detail::init<LocalFactory>();
    // Is there from the start, as an agent reads the registry on another thread
    rf._class_function_registry[class_name];
    // Listed only, the factory serves them itself
    rf._function_registry[class_name]["__callAll__"];
    rf._function_registry[class_name]["__callMatching__"];
  }

  template <typename Klass,
            typename Func,
            Func f,
            typename Ret,
            typename... Args>
  static void register_member_function(const std::string& class_name,
                                       const std::string& function_name) {
    auto func = [](const std::shared_ptr<Klass>& ptr) {
      return vrpc::variadic_bind_member<Klass, Func, Args...>(f, ptr);
    };
    auto funcT =
        std::make_shared<MemberFunction<Klass, decltype(func), Ret, Args...>>(
            func);
    LocalFactory& rf = detail::init<LocalFactory>();
    rf._classes.insert(class_name);
    rf._class_function_registry[class_name][function_name].push_back(funcT);
    _VRPC_DEBUG << "Registered: " << class_name << "::" << function_name
                << std::endl;
  }

  template <typename Func, Func f, typename Ret, typename... Args>
  static void register_static_function(const std::string& class_name,
                                       const std::string& function_name) {
    auto func = []() { return vrpc::variadic_bind<Func, Args...>(f); };
    auto funcT =
        std::make_shared<StaticFunction<decltype(func), Ret, Args...>>(func);
    LocalFactory::register_class_function(class_name, function_name, funcT);
  }

  static void register_meta_data(const std::string& class_name,
                                 const std::string& function_name,
                                 const std::string& description,
                                 const json& params,
                                 const json& ret) {
    LocalFactory& rf = detail::init<LocalFactory>();
    json& j = rf._meta_data[class_name];
    j[function_name]["description"] = description;
    j[function_name]["params"] = params;
    j[function_name]["ret"] = ret;
  }

  static std::vector<std::string> get_instances(const std::string& class_name) {
    std::vector<std::string> instances;
    LocalFactory& rf = detail::init<LocalFactory>();
    std::lock_guard<std::mutex> lock(rf._mutex);
    for (const auto& kv : rf._instances) {
      const InstanceInfo& info = kv.second.info;
      if (!info.is_isolated && info.class_name == class_name) {
        instances.push_back(info.name);
      }
    }
    return instances;
  }

  // Of every class, isolated ones included
  static std::vector<InstanceInfo> get_all_instances() {
    std::vector<InstanceInfo> instances;
    LocalFactory& rf = detail::init<LocalFactory>();
    std::lock_guard<std::mutex> lock(rf._mutex);
    for (const auto& kv : rf._instances) instances.push_back(kv.second.info);
    return instances;
  }

  // Is called for every instance that comes or goes, whoever made it, on the
  // thread that does. One that goes may still be in its destructor.
  static void register_instance_handler(const InstanceHandler& handler) {
    LocalFactory& rf = detail::init<LocalFactory>();
    std::lock_guard<std::mutex> lock(rf._mutex);
    rf._instance_handler = handler;
  }

  static std::vector<std::string> get_member_functions(
      const std::string& class_name) {
    std::vector<std::string> functions;
    const auto& it =
        detail::init<LocalFactory>()._class_function_registry.find(class_name);
    if (it != detail::init<LocalFactory>()._class_function_registry.end()) {
      for (const auto& kv : it->second) {
        functions.push_back(kv.first);
      }
    }
    return functions;
  }

  static std::vector<std::string> get_static_functions(
      const std::string& class_name) {
    std::vector<std::string> functions;
    LocalFactory& rf = detail::init<LocalFactory>();
    std::lock_guard<std::mutex> lock(rf._mutex);
    const auto it = rf._function_registry.find(class_name);
    if (it != rf._function_registry.end()) {
      for (const auto& kv : it->second) {
        functions.push_back(kv.first);
      }
    }
    return functions;
  }

  static std::vector<std::string> get_classes() {
    const LocalFactory& rf = detail::init<LocalFactory>();
    return {rf._classes.begin(), rf._classes.end()};
  }

  static json get_meta_data(const std::string& class_name) {
    LocalFactory& rf = detail::init<LocalFactory>();
    std::lock_guard<std::mutex> lock(rf._mutex);
    const auto it = rf._meta_data.find(class_name);
    if (it == rf._meta_data.end()) return json::object();
    json meta = it->second;
    for (auto& entry : meta.items()) {
      // a listed name before its first '-' is the function
      const std::string name = entry.key().substr(0, entry.key().find('-'));
      if (contains(rf._side_effects, class_name, name) ||
          contains(rf._not_const, class_name, entry.key())) {
        entry.value().erase("nosideeffects");
      }
    }
    return meta;
  }

  // Declares a function free of side effects (protocol, section 16.3):
  // calling it changes nothing another caller, a device or storage could
  // observe. A const member function is declared so by the language's own
  // promise. The declaration holds unless an overload of the same signature is
  // not const, as a caller does not know which one answers.
  static void declare_nosideeffects(const std::string& class_name,
                                    const std::string& function_name) {
    LocalFactory& rf = detail::init<LocalFactory>();
    rf._meta_data[class_name][function_name]["nosideeffects"] = true;
  }

  // Declares that a function returns a Registration, for one that has no
  // documentation to say so
  static void declare_registration(const std::string& class_name,
                                   const std::string& function_name) {
    LocalFactory& rf = detail::init<LocalFactory>();
    rf._meta_data[class_name][function_name]["ret"] =
        detail::ret<Registration>("").j;
  }

  static void declare_not_const(const std::string& class_name,
                                const std::string& function_name) {
    detail::init<LocalFactory>()._not_const[class_name].insert(function_name);
  }

  // Takes the declaration back from every overload of a const member
  // function that acts nonetheless - on a device behind a pointer member,
  // say (VRPC_SIDE_EFFECTS)
  static void declare_side_effects(const std::string& class_name,
                                   const std::string& function_name) {
    detail::init<LocalFactory>()._side_effects[class_name].insert(
        function_name);
  }

  static std::string call(const std::string& jsonString) {
    json json;
    json = json::parse(jsonString);
    LocalFactory::call(json);
    return json.dump();
  }

  // Adds the result "r" or the error "e" to a request, neither for a function
  // that returns nothing. The error is a text, as those who embed this library
  // (VrpcNative of vrpc-js) expect it; on the wire it is an object.
  static void call(json& request) {
    // What the request brought is no result of this call
    request.erase("r");
    request.erase("e");
    if (!request.contains("a")) request["a"] = json::array();
    const json& args = request["a"];
    if (!args.is_array()) {
      request["e"] = "The arguments of a request must be an array";
      return;
    }
    const std::string name = request["f"].get<std::string>();
    LocalFactory& rf = detail::init<LocalFactory>();
    if (name == "__callAll__" || name == "__callMatching__") {
      try {
        request["r"] = rf.call_all(request);
      } catch (const std::exception& e) {
        request["e"] = std::string(e.what());
      }
    } else {
      rf.call_one(request, false);
    }
  }

  // Deletes every instance, shared and isolated ones, and releases what static
  // functions registered. Their destructors run on the calling thread.
  static void delete_instances() {
    for (const auto& info : LocalFactory::get_all_instances()) {
      LocalFactory::delete_instance(info.name);
    }
    detail::init<LocalFactory>()._events.forget_all();
  }

  // Whether a connection left something behind if it went now: subscriptions
  // or isolated instances
  static bool holds_anything(const std::string& connection) {
    LocalFactory& rf = detail::init<LocalFactory>();
    {
      std::lock_guard<std::mutex> lock(rf._mutex);
      for (const auto& kv : rf._instances) {
        if (kv.second.info.owner == connection) return true;
      }
    }
    return rf._events.has_subscriptions(connection);
  }

  // The connection is gone: withdraws its subscriptions and deletes its
  // isolated instances (protocol, AG-11)
  static void release_connection(const std::string& connection) {
    if (connection.empty()) return;  // the program itself
    detail::init<LocalFactory>()._events.unsubscribe(connection);
    for (const auto& info : LocalFactory::get_all_instances()) {
      if (info.owner == connection) LocalFactory::delete_instance(info.name);
    }
  }

  static void load_bindings(const std::string& path) {
#if defined(VRPC_WITH_DL) && !defined(_WIN32)
    void* libHandle = dlopen(path.c_str(), RTLD_LAZY);
    if (libHandle == 0) {
      throw std::runtime_error("Problem loading bindings: " +
                               std::string(dlerror()));
    }
#else
    _VRPC_DEBUG << "Ignored call, dynamic loading is disabled" << std::endl;
#endif
  }

 private:
  LocalFactory() {}

  LocalFactory(const LocalFactory&) = delete;

  virtual ~LocalFactory() = default;

  // What a request is for
  struct Target {
    Overloads overloads;
    std::shared_ptr<std::atomic<bool>> is_alive;  // of an instance only
    // Whether all instances are called, whose callbacks tell which one it was
    bool is_of_all = false;
  };

  // Returns false for a request that needs no bound code, and has its answer.
  // Throws what refuses it.
  bool find_target(json& request,
                   const std::string& context,
                   const std::string& name,
                   Target& target) {
    const json& args = request["a"];
    // Reaches all contexts, and an agent on any class
    if (name == "__unsubscribe__") {
      _events.unsubscribe(args, detail::get_sender(request));
      request["r"] = true;
      return false;
    }
    const bool is_for_events = is_about_events(request, name);
    const bool is_off = name == "off" || name == "removeListener";
    {
      std::lock_guard<std::mutex> lock(_mutex);
      const auto functions = _function_registry.find(context);
      if (functions == _function_registry.end()) {
        throw std::runtime_error("Could not find context: " + context);
      }
      if (is_answered(request, context, name)) return false;
      const auto instance = _instances.find(context);
      if (instance != _instances.end()) {
        target.is_alive = instance->second.is_alive;
      }
      const std::string function = name + vrpc::get_signature(args);
      const auto it = functions->second.find(function);
      // A name that has a signature already is listed, but can not be called
      if (it != functions->second.end() &&
          name.find('-') == std::string::npos) {
        target.overloads = it->second;
      } else if (!is_for_events &&
                 !(is_off && is_listed(functions->second, name))) {
        throw std::runtime_error(
            explain_missing(functions->second, name, function));
      }
    }
    if (is_for_events) {
      answer_about_events(request, context, name);
      return false;
    }
    if (is_off && !is_fitting(target.overloads, args)) {
      // A client removes a listener it does not have any more, e.g. one from
      // before a restart (CALL-9). What fits the function is for the function.
      if (args.size() < 2 || detail::is_callback(args[1])) {
        throw std::runtime_error("Could not find function: " + name);
      }
      request["r"] = true;
      return false;
    }
    return true;
  }

  void call_one(json& request, const bool is_of_all) {
    const json& args = request["a"];
    const std::string context = request["c"].get<std::string>();
    const std::string name = request["f"].get<std::string>();
    _VRPC_DEBUG << "Calling function: " << context << "::" << name
                << " with payload: " << args << std::endl;
    Target target;
    target.is_of_all = is_of_all;
    try {
      if (!find_target(request, context, name, target)) return;
      if (detail::Events::is_declaration(args) && name != "once" &&
          name != "prependOnceListener") {
        subscribe(request, target);
        return;
      }
    } catch (const std::exception& e) {
      request["e"] = std::string(e.what());
      return;
    }
    detail::CallContext call_context;
    call_context.get_emitter = [&](int index) {
      return make_callback(request, index, target);
    };
    LocalFactory::choose(target.overloads, args)
        ->call_function(request, call_context);
  }

  // Calls a function of all shared instances, or of those a selection has, one
  // after the other (protocol, section 11). Returns what each of them answers.
  json call_all(const json& request) {
    const std::string class_name = request["c"].get<std::string>();
    const std::string special = request["f"].get<std::string>();
    json args = request["a"];
    const auto take = [&] {
      json first;
      if (!args.empty()) {
        first = args[0];
        args.erase(0);
      }
      return first;
    };
    {
      std::lock_guard<std::mutex> lock(_mutex);
      const auto functions = _function_registry.find(class_name);
      if (functions == _function_registry.end()) {
        throw std::runtime_error("Could not find context: " + class_name);
      }
      if (!is_listed(functions->second, special)) {
        throw std::runtime_error("Could not find function: " + special);
      }
    }
    const bool is_selecting = special == "__callMatching__";
    const detail::Selection selection(is_selecting ? take() : json("*"));
    const json function = take();
    if (!function.is_string()) {
      throw std::invalid_argument("The function to call must be a string");
    }
    json call = request;
    call["f"] = function;
    call["a"] = args;
    check_for_all(class_name, call);

    std::set<std::string> names;
    for (const auto& name : LocalFactory::get_instances(class_name)) {
      if (selection.has(name)) names.insert(name);
    }
    json answers = json::array();
    for (const auto& name : names) {
      json one = call;
      one["c"] = name;
      json answer{{"id", name}};
      try {
        call_one(one, true);
        if (one.contains("e")) answer["err"] = {{"message", one["e"]}};
        if (one.contains("r")) answer["val"] = one["r"];
      } catch (...) {
        answer["err"] = {{"message", "Unknown exception"}};
      }
      answers.push_back(answer);
    }
    return answers;
  }

  // Throws for a function that no instance of the class could serve (ALL-1)
  void check_for_all(const std::string& class_name, const json& call) {
    const std::string name = call["f"].get<std::string>();
    const json& args = call["a"];
    // The class needs not have it, see answer_about_events()
    if (detail::Events::is_declaration(args) &&
        detail::Remover(name, call.value("v", json()))) {
      return;
    }
    const std::string function = name + vrpc::get_signature(args);
    std::lock_guard<std::mutex> lock(_mutex);
    const auto& functions = _class_function_registry.at(class_name);
    const bool is_callable =
        functions.count(function) > 0 && name.find('-') == std::string::npos;
    const bool is_removing = is_listed(functions, name) &&
                             (name == "off" || name == "removeListener" ||
                              name == "removeAllListeners");
    if (!is_callable && !is_removing) {
      throw std::runtime_error(explain_missing(functions, name, function));
    }
  }

  static bool is_listed(const StringFunctionMap& functions,
                        const std::string& name) {
    for (const auto& kv : functions) {
      if (kv.first.substr(0, kv.first.find('-')) == name) return true;
    }
    return false;
  }

  static bool is_fitting(const Overloads& overloads, const json& args) {
    for (const auto& overload : overloads) {
      if (overload->get_fit(args) > 0) return true;
    }
    return false;
  }

  static void register_class_function(
      const std::string& class_name,
      const std::string& function_name,
      const std::shared_ptr<Function>& function) {
    LocalFactory& rf = detail::init<LocalFactory>();
    rf._classes.insert(class_name);
    rf._function_registry[class_name][function_name].push_back(function);
    _VRPC_DEBUG << "Registered: " << class_name << "::" << function_name
                << std::endl;
  }

  static bool contains(const FunctionNames& names,
                       const std::string& class_name,
                       const std::string& function_name) {
    const auto it = names.find(class_name);
    return it != names.end() && it->second.count(function_name) > 0;
  }

  // Tells who calls a function with the wrong arguments which ones it takes
  static std::string explain_missing(const StringFunctionMap& functions,
                                     const std::string& name,
                                     const std::string& function) {
    std::set<std::string> others;
    for (const auto& kv : functions) {
      if (kv.first.substr(0, kv.first.find('-')) == name) {
        others.insert(kv.first);
      }
    }
    if (others.empty()) return "Could not find function: " + name;
    std::string text = "Could not find function: " + function + ", there is ";
    for (const auto& other : others) {
      text += (other == *others.begin() ? "" : ", ") + other;
    }
    return text;
  }

  // The overload that fits best, the most recent one among equals. It is also
  // the one to call when none fits: its error tells why.
  static std::shared_ptr<Function> choose(const Overloads& overloads,
                                          const json& args) {
    auto chosen = overloads.back();
    if (overloads.size() == 1) return chosen;
    int best = 0;
    for (const auto& overload : overloads) {
      const int fit = overload->get_fit(args);
      if (fit > 0 && fit >= best) {
        best = fit;
        chosen = overload;
      }
    }
    return chosen;
  }

  // An instance's name is a level of the topics it is called on, and shares
  // the registry with the names of classes. A '*' would select several
  // (protocol, TOP-4).
  void check_instance_name(const std::string& name) const {
    const bool is_class = _classes.count(name) > 0;
    if (is_class || name == "__static__" || !detail::is_topic_level(name) ||
        name.find('*') != std::string::npos) {
      throw std::invalid_argument(
          "Invalid instance name: " + detail::quote(name) +
          (is_class ? " is the name of a class" : ""));
    }
  }

  static void check_owner(const InstanceInfo& info, const std::string& sender) {
    if (sender.empty() || info.owner.empty() || sender == info.owner) return;
    throw std::runtime_error("Instance '" + info.name +
                             "' is isolated to another connection");
  }

  // What holds for a request before anything runs (protocol, INST-2 to INST-4
  // and INST-6). Throws what refuses it, and returns true if it has its answer
  // already. The caller holds the lock.
  bool is_answered(json& request,
                   const std::string& context,
                   const std::string& function) const {
    const std::string sender = detail::get_sender(request);
    const auto called = _instances.find(context);
    if (called != _instances.end()) {
      check_owner(called->second.info, sender);
      return false;
    }
    const bool is_delete = function == "__delete__";
    const bool is_isolated = function == "__createIsolated__";
    if (!is_delete && !is_isolated && function != "__createShared__") {
      return false;
    }
    const json& args = request["a"];
    if (args.empty() || !args[0].is_string()) return false;
    const std::string name = args[0].get<std::string>();
    if (!is_delete) check_instance_name(name);
    const auto existing = _instances.find(name);
    if (existing == _instances.end()) return false;
    const InstanceInfo& info = existing->second.info;
    if (is_delete) {
      if (info.class_name != context) {
        throw std::runtime_error("Instance '" + name + "' is not of class '" +
                                 context + "'");
      }
      check_owner(info, sender);
      return false;
    }
    if (info.is_isolated != is_isolated) {
      throw std::runtime_error("Instance '" + name + "' exists as " +
                               (is_isolated ? "a shared" : "an isolated") +
                               " instance");
    }
    check_owner(info, sender);
    request["r"] = name;
    return true;
  }

  // Sends what a one-shot callback is called with to the sender of its request
  static detail::Emitter make_callback(const json& request,
                                       int index,
                                       const Target& target) {
    // The callback's id, who receives it, and the protocol version they speak.
    // Nothing else of the request, as a callback may be kept for long.
    json receiver{{"i", request["a"][index].get<std::string>()}};
    for (const auto& key : {"s", "v"}) {
      if (request.contains(key)) receiver[key] = request[key];
    }
    const auto is_alive = target.is_alive;
    const json instance = target.is_of_all ? request["c"] : json();
    return [receiver, is_alive, instance](const json& args) {
      if (is_alive && !*is_alive) return;
      json message = receiver;
      message["a"] = detail::name_instance(instance, args);
      detail::init<CallbackHandler>()(message);
    };
  }

  // Requests that withdraw, list or end subscriptions. The bound code has no
  // such functions, and is not called if it has.
  static bool is_about_events(const json& request, const std::string& name) {
    return name == "__registrations__" || name == "__end__" ||
           name == "removeAllListeners" ||
           (detail::Events::is_declaration(request["a"]) &&
            detail::Remover(name, request.value("v", json())));
  }

  void answer_about_events(json& request,
                           const std::string& context,
                           const std::string& name) {
    const json& args = request["a"];
    const auto get = [&](std::size_t i, const json& otherwise) {
      return i < args.size() ? args[i] : otherwise;
    };
    if (name == "__registrations__") {
      request["r"] = _events.list(context);
    } else if (name == "__end__") {
      request["r"] = _events.end(context, get(0, json()), get(1, json::array()),
                                 get(2, json()));
    } else if (name == "removeAllListeners") {
      // Those of the sender, not all there are (CALL-8, EV-15)
      _events.unsubscribe_event(context, get(0, json()),
                                detail::get_sender(request));
      request["r"] = true;
    } else {
      _events.unsubscribe(request,
                          detail::Remover(name, request.value("v", json())));
      request["r"] = true;
    }
  }

  // Calls an event function for the first subscription, and adds further ones
  void subscribe(json& request, const Target& target) {
    const json& args = request["a"];
    const auto declaration = _events.declare(request, target.is_of_all);
    const auto& source = declaration.source;
    if (declaration.is_first) {
      detail::CallContext call_context;
      call_context.get_emitter = [&](int index) {
        if (!detail::is_subscription(args[index])) {
          return make_callback(request, index, target);
        }
        std::size_t listener = 0;
        for (int i = 0; i < index; ++i) {
          if (detail::is_subscription(args[i])) ++listener;
        }
        return detail::Events::make_listener(source, listener);
      };
      try {
        LocalFactory::choose(target.overloads, args)
            ->call_function(request, call_context);
      } catch (...) {
        _events.drop(source);
        throw;
      }
      if (request.contains("e")) {
        _events.drop(source);
        return;
      }
      json answer = json::object();
      if (request.contains("r")) answer["r"] = request["r"];
      _events.settle(source, answer, std::move(call_context.registration));
    }
    _events.greet(declaration);
    const json answer = _events.get_answer(source);
    if (answer.contains("r")) request["r"] = answer["r"];
  }

  static void tell(const InstanceInfo& info, bool is_there) {
    LocalFactory& rf = detail::init<LocalFactory>();
    InstanceHandler handler;
    {
      std::lock_guard<std::mutex> lock(rf._mutex);
      handler = rf._instance_handler;
    }
    if (handler) handler(info, is_there);
  }

  template <typename Klass>
  static std::string create_instance_id(
      const std::shared_ptr<Klass>& ptr) noexcept {
    std::ostringstream ss;
    ss << reinterpret_cast<std::uintptr_t>(ptr.get());
    return ss.str();
  }

  template <typename Klass, typename... Args>
  static std::string create_instance(const InstanceInfo& info, Args... args) {
    auto ptr = std::shared_ptr<Klass>(new Klass(args...));
    const auto is_alive = std::make_shared<std::atomic<bool>>(true);
    LocalFactory& rf = detail::init<LocalFactory>();
    {
      std::lock_guard<std::mutex> lock(rf._mutex);
      // Keep instance alive by saving the shared_ptr. Another one may have
      // come under its name while it was constructed, that stays.
      if (!rf._instances.insert({info.name, {Value(ptr), info, is_alive}})
               .second) {
        return info.name;
      }
      // Bind member functions
      auto& functions = rf._function_registry[info.name];
      for (const auto& i : rf._class_function_registry.at(info.class_name)) {
        for (const auto& overload : i.second) {
          const auto function = overload->clone();
          function->bind_instance(ptr);
          functions[i.first].push_back(function);
        }
      }
    }
    LocalFactory::tell(info, true);
    return info.name;
  }

  static bool delete_instance(const std::string& name) {
    LocalFactory& rf = detail::init<LocalFactory>();
    // Outlive the lock: the instance's destructor runs when they go
    Instance instance;
    StringFunctionMap functions;
    {
      std::lock_guard<std::mutex> lock(rf._mutex);
      const auto it = rf._instances.find(name);
      if (it == rf._instances.end()) return false;
      instance.object.swap(it->second.object);
      instance.info = it->second.info;
      *it->second.is_alive = false;
      functions.swap(rf._function_registry[name]);
      rf._function_registry.erase(name);
      rf._instances.erase(it);
    }
    LocalFactory::tell(instance.info, false);
    // While the instance is still there for it
    rf._events.forget(name);
    return true;
  }

  // Creates the instance a request asks for
  template <typename Klass, typename... Args>
  struct Creator {
    InstanceInfo info;

    std::string operator()(const std::string& name, Args... args) {
      info.name = name;
      return LocalFactory::create_instance<Klass, Args...>(info, args...);
    }
  };

  template <typename Klass, typename... Args>
  static void inject_create_function(const std::string& class_name,
                                     const bool is_isolated) {
    auto func = [=](const json& request) {
      return Creator<Klass, Args...>{
          {"", class_name, is_isolated,
           is_isolated ? detail::get_sender(request) : ""}};
    };
    auto funcT = std::make_shared<
        ConstructorFunction<decltype(func), const std::string&, Args...>>(func);
    const std::string func_name(
        (is_isolated ? "__createIsolated__" : "__createShared__") +
        vrpc::get_signature<std::string, Args...>());
    LocalFactory::register_class_function(class_name, func_name, funcT);
  }

  template <typename Klass>
  static void inject_delete_function(const std::string& class_name) {
    const std::string func_name("__delete__" +
                                vrpc::get_signature<std::string>());
    // It is the same for every constructor
    LocalFactory& rf = detail::init<LocalFactory>();
    if (rf._function_registry[class_name].count(func_name)) return;
    auto func = [](const json&) { return &LocalFactory::delete_instance; };
    auto funcT = std::make_shared<
        ConstructorFunction<decltype(func), const std::string&>>(func);
    LocalFactory::register_class_function(class_name, func_name, funcT);
  }
};

namespace detail {

template <class Klass, typename... Args>
struct CtorRegistrar {
  CtorRegistrar(const std::string& class_name) {
    LocalFactory::register_constructor<Klass, Args...>(class_name);
  }
};

template <class Klass, typename... Args>
struct RegisterCtor {
  static const CtorRegistrar<Klass, Args...> registerAs;
};

template <class Klass, typename... Args>
struct CtorXRegistrar {
  CtorXRegistrar(const std::string& class_name,
                 const std::string& ctor_description,
                 const ret<std::string>& ret,
                 const std::vector<param> params = {}) {
    LocalFactory::register_constructor<Klass, Args...>(class_name);
    const std::string ctor_name("__createShared__" +
                                vrpc::get_signature<std::string, Args...>());
    json jp = json::array();
    for (const auto& param : params) {
      jp.push_back(param.j);
    }
    LocalFactory::register_meta_data(class_name, ctor_name, ctor_description,
                                     jp, ret.j);
  }
};

template <class Klass, typename... Args>
struct RegisterCtorX {
  static const CtorXRegistrar<Klass, Args...> registerAs;
};

// Whether a member function pointer is one to a const member function
template <typename F>
struct is_const_member_function : std::false_type {};

template <typename R, typename C, typename... A>
struct is_const_member_function<R (C::*)(A...) const> : std::true_type {};

template <class Klass, typename Func, Func f, typename Ret, typename... Args>
struct MemberFunctionRegistrar {
  MemberFunctionRegistrar(const std::string& class_name,
                          const std::string& function_name) {
    const std::string full_function_name(function_name +
                                         vrpc::get_signature<Args...>());
    LocalFactory::register_member_function<Klass, Func, f, Ret, Args...>(
        class_name, full_function_name);
    if (is_const_member_function<Func>::value) {
      LocalFactory::declare_nosideeffects(class_name, full_function_name);
    } else {
      LocalFactory::declare_not_const(class_name, full_function_name);
    }
    if (std::is_same<Ret, Registration>::value) {
      LocalFactory::declare_registration(class_name, full_function_name);
    }
  }
};

template <class Klass, typename Func, Func f, typename Ret, typename... Args>
struct MemberFunctionXRegistrar {
  MemberFunctionXRegistrar(const std::string& class_name,
                           const std::string& function_name,
                           const std::string& function_description,
                           const ret<Ret>& ret,
                           const std::vector<param> params = {}) {
    const std::string full_function_name(function_name +
                                         vrpc::get_signature<Args...>());
    LocalFactory::register_member_function<Klass, Func, f, Ret, Args...>(
        class_name, full_function_name);
    json jp = json::array();
    for (const auto& param : params) {
      jp.push_back(param.j);
    }
    LocalFactory::register_meta_data(class_name, full_function_name,
                                     function_description, jp, ret.j);
    if (is_const_member_function<Func>::value) {
      LocalFactory::declare_nosideeffects(class_name, full_function_name);
    } else {
      LocalFactory::declare_not_const(class_name, full_function_name);
    }
  }
};

struct SideEffectsRegistrar {
  SideEffectsRegistrar(const std::string& class_name,
                       const std::string& function_name) {
    LocalFactory::declare_side_effects(class_name, function_name);
  }
};

template <class Klass, typename Func, Func f, typename Ret, typename... Args>
struct RegisterMemberFunction {
  static const MemberFunctionRegistrar<Klass, Func, f, Ret, Args...> registerAs;
};

template <class Klass, typename Func, Func f, typename Ret, typename... Args>
struct RegisterMemberFunctionX {
  static const MemberFunctionXRegistrar<Klass, Func, f, Ret, Args...>
      registerAs;
};

template <typename Func, Func f, typename Ret, typename... Args>
struct StaticFunctionRegistrar {
  StaticFunctionRegistrar(const std::string& class_name,
                          const std::string& function_name) {
    const std::string full_function_name(function_name +
                                         vrpc::get_signature<Args...>());
    LocalFactory::register_static_function<Func, f, Ret, Args...>(
        class_name, full_function_name);
    if (std::is_same<Ret, Registration>::value) {
      LocalFactory::declare_registration(class_name, full_function_name);
    }
  }
};

template <typename Func, Func f, typename Ret, typename... Args>
struct RegisterStaticFunction {
  static const StaticFunctionRegistrar<Func, f, Ret, Args...> registerAs;
};

template <typename Func, Func f, typename Ret, typename... Args>
struct StaticFunctionXRegistrar {
  StaticFunctionXRegistrar(const std::string& class_name,
                           const std::string& function_name,
                           const std::string& function_description,
                           const ret<Ret>& ret,
                           const std::vector<param> params = {}) {
    const std::string full_function_name(function_name +
                                         vrpc::get_signature<Args...>());
    LocalFactory::register_static_function<Func, f, Ret, Args...>(
        class_name, full_function_name);
    json jp = json::array();
    for (const auto& param : params) {
      jp.push_back(param.j);
    }
    LocalFactory::register_meta_data(class_name, full_function_name,
                                     function_description, jp, ret.j);
  }
};

template <typename Func, Func f, typename Ret, typename... Args>
struct RegisterStaticFunctionX {
  static const StaticFunctionXRegistrar<Func, f, Ret, Args...> registerAs;
};
}  // namespace detail

// ####################### Macro utility #######################

#define CAT(A, B) A##B
#define SELECT(NAME, NUM) CAT(_##NAME##_, NUM)
#define GET_COUNT(_1, _2, _3, _4, _5, _6, _7, _8, _9, _10, _11, _12, _13, _14, \
                  _15, _16, _17, _18, _19, _20, _21, _22, _23, _24, _25, _26,  \
                  _27, _28, _29, _30 /* ad nauseam */, COUNT, ...)             \
  COUNT
// Visual Studio's traditional preprocessor hands __VA_ARGS__ on as a single
// argument; scanning the result once more takes it apart
#define _VRPC_EXPAND(x) x
#define VA_SIZE(...)                                                          \
  _VRPC_EXPAND(GET_COUNT(__VA_ARGS__, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, \
                         20, 19, 18, 17, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, \
                         6, 5, 4, 3, 2, 1))
#define VA_SELECT(NAME, ...) \
  _VRPC_EXPAND(SELECT(NAME, VA_SIZE(__VA_ARGS__))(__VA_ARGS__))

#define VRPC_CTOR(...) VA_SELECT(VRPC_CTOR, __VA_ARGS__)
#define VRPC_MEMBER_FUNCTION(...) VA_SELECT(VRPC_MEMBER_FUNCTION, __VA_ARGS__)
#define VRPC_CONST_MEMBER_FUNCTION(...) \
  VA_SELECT(VRPC_CONST_MEMBER_FUNCTION, __VA_ARGS__)
#define VRPC_STATIC_FUNCTION(...) VA_SELECT(VRPC_STATIC_FUNCTION, __VA_ARGS__)

#define VRPC_CTOR_X(...) VA_SELECT(VRPC_CTOR_X, __VA_ARGS__)
#define VRPC_MEMBER_FUNCTION_X(...) \
  VA_SELECT(VRPC_MEMBER_FUNCTION_X, __VA_ARGS__)
#define VRPC_CONST_MEMBER_FUNCTION_X(...) \
  VA_SELECT(VRPC_CONST_MEMBER_FUNCTION_X, __VA_ARGS__)

// A const member function that has side effects nonetheless - it acts on a
// device behind a pointer member, say: no overload of it is declared free
// of side effects (protocol, section 16.3)
#define VRPC_SIDE_EFFECTS(Klass, Function)        \
  static const vrpc::detail::SideEffectsRegistrar \
      _vrpc_side_effects_##Klass##_##Function(#Klass, #Function);
#define VRPC_STATIC_FUNCTION_X(...) \
  VA_SELECT(VRPC_STATIC_FUNCTION_X, __VA_ARGS__)

// deprecate
#define VRPC_MEMBER_FUNCTION_CONST(...) \
  VA_SELECT(VRPC_CONST_MEMBER_FUNCTION, __VA_ARGS__)
#define VRPC_VOID_MEMBER_FUNCTION(...) \
  VA_SELECT(VRPC_VOID_MEMBER_FUNCTION, __VA_ARGS__)
#define VRPC_VOID_MEMBER_FUNCTION_CONST(...) \
  VA_SELECT(VRPC_VOID_MEMBER_FUNCTION_CONST, __VA_ARGS__)
#define VRPC_VOID_STATIC_FUNCTION(...) \
  VA_SELECT(VRPC_VOID_STATIC_FUNCTION, __VA_ARGS__)

//  ####################### Callbacks #######################

#define VRPC_CALLBACK(...) const std::function<void(__VA_ARGS__)>&

//  ####################### Constructors #######################

#define _VRPC_CTOR_RET_DESC "returns the id of the created instance"

#define _VRPC_CTOR_VA_ARGS(Klass, ...)                  \
  template <>                                           \
  const vrpc::detail::CtorRegistrar<Klass, __VA_ARGS__> \
      vrpc::detail::RegisterCtor<Klass, __VA_ARGS__>::registerAs(#Klass);

#define _VRPC_CTOR_1(Klass)                \
  template <>                              \
  const vrpc::detail::CtorRegistrar<Klass> \
      vrpc::detail::RegisterCtor<Klass>::registerAs(#Klass);

#define _VRPC_CTOR_2(Klass, A1) _VRPC_CTOR_VA_ARGS(Klass, A1)
#define _VRPC_CTOR_3(Klass, A1, A2) _VRPC_CTOR_VA_ARGS(Klass, A1, A2)
#define _VRPC_CTOR_4(Klass, A1, A2, A3) _VRPC_CTOR_VA_ARGS(Klass, A1, A2, A3)
#define _VRPC_CTOR_5(Klass, A1, A2, A3, A4) \
  _VRPC_CTOR_VA_ARGS(Klass, A1, A2, A3, A4)
#define _VRPC_CTOR_6(Klass, A1, A2, A3, A4, A5) \
  _VRPC_CTOR_VA_ARGS(Klass, A1, A2, A3, A4, A5)
#define _VRPC_CTOR_7(Klass, A1, A2, A3, A4, A5, A6) \
  _VRPC_CTOR_VA_ARGS(Klass, A1, A2, A3, A4, A5, A6)

#define _VRPC_CTOR_X_2(Klass, CtorDesc)                                \
  template <>                                                          \
  const vrpc::detail::CtorXRegistrar<Klass>                            \
      vrpc::detail::RegisterCtorX<Klass>::registerAs(#Klass, CtorDesc, \
                                                     {_VRPC_CTOR_RET_DESC});

#define _VRPC_CTOR_X_6(Klass, CtorDesc, A1, A1Name, A1Default, A1Desc) \
  template <>                                                          \
  const vrpc::detail::CtorXRegistrar<Klass, A1>                        \
      vrpc::detail::RegisterCtorX<Klass, A1>::registerAs(              \
          #Klass, CtorDesc, {_VRPC_CTOR_RET_DESC},                     \
          {{A1Name, A1Default, A1Desc}});

#define _VRPC_CTOR_X_10(Klass, CtorDesc, A1, A1Name, A1Default, A1Desc, A2, \
                        A2Name, A2Default, A2Desc)                          \
  template <>                                                               \
  const vrpc::detail::CtorXRegistrar<Klass, A1, A2>                         \
      vrpc::detail::RegisterCtorX<Klass, A1, A2>::registerAs(               \
          #Klass, CtorDesc, {_VRPC_CTOR_RET_DESC},                          \
          {{A1Name, A1Default, A1Desc}, {A2Name, A2Default, A2Desc}});

#define _VRPC_CTOR_X_14(Klass, CtorDesc, A1, A1Name, A1Default, A1Desc, A2, \
                        A2Name, A2Default, A2Desc, A3, A3Name, A3Default,   \
                        A3Desc)                                             \
  template <>                                                               \
  const vrpc::detail::CtorXRegistrar<Klass, A1, A2, A3>                     \
      vrpc::detail::RegisterCtorX<Klass, A1, A2, A3>::registerAs(           \
          #Klass, CtorDesc, {_VRPC_CTOR_RET_DESC},                          \
          {{A1Name, A1Default, A1Desc},                                     \
           {A2Name, A2Default, A2Desc},                                     \
           {A3Name, A3Default, A3Desc}});

#define _VRPC_CTOR_X_18(Klass, CtorDesc, A1, A1Name, A1Default, A1Desc, A2, \
                        A2Name, A2Default, A2Desc, A3, A3Name, A3Default,   \
                        A3Desc, A4, A4Name, A4Default, A4Desc)              \
  template <>                                                               \
  const vrpc::detail::CtorXRegistrar<Klass, A1, A2, A3, A4>                 \
      vrpc::detail::RegisterCtorX<Klass, A1, A2, A3, A4>::registerAs(       \
          #Klass, CtorDesc, {_VRPC_CTOR_RET_DESC},                          \
          {{A1Name, A1Default, A1Desc},                                     \
           {A2Name, A2Default, A2Desc},                                     \
           {A3Name, A3Default, A3Desc},                                     \
           {A4Name, A4Default, A4Desc}});

#define _VRPC_CTOR_X_22(Klass, CtorDesc, A1, A1Name, A1Default, A1Desc, A2, \
                        A2Name, A2Default, A2Desc, A3, A3Name, A3Default,   \
                        A3Desc, A4, A4Name, A4Default, A4Desc, A5, A5Name,  \
                        A5Default, A5Desc)                                  \
  template <>                                                               \
  const vrpc::detail::CtorXRegistrar<Klass, A1, A2, A3, A4, A5>             \
      vrpc::detail::RegisterCtorX<Klass, A1, A2, A3, A4, A5>::registerAs(   \
          #Klass, CtorDesc, {_VRPC_CTOR_RET_DESC},                          \
          {{A1Name, A1Default, A1Desc},                                     \
           {A2Name, A2Default, A2Desc},                                     \
           {A3Name, A3Default, A3Desc},                                     \
           {A4Name, A4Default, A4Desc},                                     \
           {A5Name, A5Default, A5Desc}});

#define _VRPC_CTOR_X_26(Klass, CtorDesc, A1, A1Name, A1Default, A1Desc, A2,   \
                        A2Name, A2Default, A2Desc, A3, A3Name, A3Default,     \
                        A3Desc, A4, A4Name, A4Default, A4Desc, A5, A5Name,    \
                        A5Default, A5Desc, A6, A6Name, A6Default, A6Desc)     \
  template <>                                                                 \
  const vrpc::detail::CtorXRegistrar<Klass, A1, A2, A3, A4, A5, A6>           \
      vrpc::detail::RegisterCtorX<Klass, A1, A2, A3, A4, A5, A6>::registerAs( \
          #Klass, CtorDesc, {_VRPC_CTOR_RET_DESC},                            \
          {{A1Name, A1Default, A1Desc},                                       \
           {A2Name, A2Default, A2Desc},                                       \
           {A3Name, A3Default, A3Desc},                                       \
           {A4Name, A4Default, A4Desc},                                       \
           {A5Name, A5Default, A5Desc},                                       \
           {A6Name, A6Default, A6Desc}});

// deprecate
#define VRPC_VOID_CTOR(Klass)              \
  template <>                              \
  const vrpc::detail::CtorRegistrar<Klass> \
      vrpc::detail::RegisterCtor<Klass>::registerAs(#Klass);

// ####################### Zero arguments #######################

#define _VRPC_MEMBER_FUNCTION_3(Klass, Ret, Function)                       \
  template <>                                                               \
  const vrpc::detail::MemberFunctionRegistrar<                              \
      Klass, decltype(static_cast<Ret (Klass::*)()>(&Klass::Function)),     \
      &Klass::Function, Ret>                                                \
      vrpc::detail::RegisterMemberFunction<                                 \
          Klass, decltype(static_cast<Ret (Klass::*)()>(&Klass::Function)), \
          &Klass::Function, Ret>::registerAs(#Klass, #Function);

#define _VRPC_CONST_MEMBER_FUNCTION_3(Klass, Ret, Function)                   \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionRegistrar<                                \
      Klass, decltype(static_cast<Ret (Klass::*)() const>(&Klass::Function)), \
      &Klass::Function, Ret>                                                  \
      vrpc::detail::RegisterMemberFunction<                                   \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)() const>(&Klass::Function)),    \
          &Klass::Function, Ret>::registerAs(#Klass, #Function);

#define _VRPC_STATIC_FUNCTION_3(Klass, Ret, Function)                          \
  template <>                                                                  \
  const vrpc::detail::StaticFunctionRegistrar<decltype(static_cast<Ret (*)()>( \
                                                  Klass::Function)),           \
                                              &Klass::Function, Ret>           \
      vrpc::detail::RegisterStaticFunction<                                    \
          decltype(static_cast<Ret (*)()>(Klass::Function)), &Klass::Function, \
          Ret>::registerAs(#Klass, #Function);

#define _VRPC_MEMBER_FUNCTION_X_5(Klass, Ret, RetDesc, Function, FunctionDesc) \
  template <>                                                                  \
  const vrpc::detail::MemberFunctionXRegistrar<                                \
      Klass, decltype(static_cast<Ret (Klass::*)()>(&Klass::Function)),        \
      &Klass::Function, Ret>                                                   \
      vrpc::detail::RegisterMemberFunctionX<                                   \
          Klass, decltype(static_cast<Ret (Klass::*)()>(&Klass::Function)),    \
          &Klass::Function, Ret>::registerAs(#Klass, #Function, FunctionDesc,  \
                                             {RetDesc});

#define _VRPC_CONST_MEMBER_FUNCTION_X_5(Klass, Ret, RetDesc, Function,        \
                                        FunctionDesc)                         \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionXRegistrar<                               \
      Klass, decltype(static_cast<Ret (Klass::*)() const>(&Klass::Function)), \
      &Klass::Function, Ret>                                                  \
      vrpc::detail::RegisterMemberFunctionX<                                  \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)() const>(&Klass::Function)),    \
          &Klass::Function, Ret>::registerAs(#Klass, #Function, FunctionDesc, \
                                             {RetDesc});

#define _VRPC_STATIC_FUNCTION_X_5(Klass, Ret, RetDesc, Function, FunctionDesc) \
  template <>                                                                  \
  const vrpc::detail::StaticFunctionXRegistrar<                                \
      decltype(static_cast<Ret (*)()>(Klass::Function)), &Klass::Function,     \
      Ret>                                                                     \
      vrpc::detail::RegisterStaticFunctionX<                                   \
          decltype(static_cast<Ret (*)()>(Klass::Function)), &Klass::Function, \
          Ret>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc});

#define _VRPC_VOID_MEMBER_FUNCTION_2(Klass, Function) \
  _VRPC_MEMBER_FUNCTION_3(Klass, void, Function)

#define _VRPC_VOID_MEMBER_FUNCTION_CONST_2(Klass, Function) \
  _VRPC_CONST_MEMBER_FUNCTION_3(Klass, void, Function)

#define _VRPC_VOID_STATIC_FUNCTION_2(Klass, Function) \
  _VRPC_STATIC_FUNCTION_3(Klass, void, Function)

// ####################### One argument #######################

#define _VRPC_MEMBER_FUNCTION_4(Klass, Ret, Function, A1)                     \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionRegistrar<                                \
      Klass, decltype(static_cast<Ret (Klass::*)(A1)>(&Klass::Function)),     \
      &Klass::Function, Ret, A1>                                              \
      vrpc::detail::RegisterMemberFunction<                                   \
          Klass, decltype(static_cast<Ret (Klass::*)(A1)>(&Klass::Function)), \
          &Klass::Function, Ret, A1>::registerAs(#Klass, #Function);

#define _VRPC_CONST_MEMBER_FUNCTION_4(Klass, Ret, Function, A1)              \
  template <>                                                                \
  const vrpc::detail::MemberFunctionRegistrar<                               \
      Klass,                                                                 \
      decltype(static_cast<Ret (Klass::*)(A1) const>(&Klass::Function)),     \
      &Klass::Function, Ret, A1>                                             \
      vrpc::detail::RegisterMemberFunction<                                  \
          Klass,                                                             \
          decltype(static_cast<Ret (Klass::*)(A1) const>(&Klass::Function)), \
          &Klass::Function, Ret, A1>::registerAs(#Klass, #Function);

#define _VRPC_STATIC_FUNCTION_4(Klass, Ret, Function, A1)                    \
  template <>                                                                \
  const vrpc::detail::StaticFunctionRegistrar<                               \
      decltype(static_cast<Ret (*)(A1)>(Klass::Function)), &Klass::Function, \
      Ret, A1>                                                               \
      vrpc::detail::RegisterStaticFunction<                                  \
          decltype(static_cast<Ret (*)(A1)>(Klass::Function)),               \
          &Klass::Function, Ret, A1>::registerAs(#Klass, #Function);

#define _VRPC_MEMBER_FUNCTION_X_9(Klass, Ret, RetDesc, Function, FunctionDesc, \
                                  A1, A1Name, A1Default, A1Desc)               \
  template <>                                                                  \
  const vrpc::detail::MemberFunctionXRegistrar<                                \
      Klass, decltype(static_cast<Ret (Klass::*)(A1)>(&Klass::Function)),      \
      &Klass::Function, Ret, A1>                                               \
      vrpc::detail::RegisterMemberFunctionX<                                   \
          Klass, decltype(static_cast<Ret (Klass::*)(A1)>(&Klass::Function)),  \
          &Klass::Function, Ret, A1>::registerAs(#Klass, #Function,            \
                                                 FunctionDesc, {RetDesc},      \
                                                 {{A1Name, A1Default,          \
                                                   A1Desc}});

#define _VRPC_CONST_MEMBER_FUNCTION_X_9(Klass, Ret, RetDesc, Function,       \
                                        FunctionDesc, A1, A1Name, A1Default, \
                                        A1Desc)                              \
  template <>                                                                \
  const vrpc::detail::MemberFunctionXRegistrar<                              \
      Klass,                                                                 \
      decltype(static_cast<Ret (Klass::*)(A1) const>(&Klass::Function)),     \
      &Klass::Function, Ret, A1>                                             \
      vrpc::detail::RegisterMemberFunctionX<                                 \
          Klass,                                                             \
          decltype(static_cast<Ret (Klass::*)(A1) const>(&Klass::Function)), \
          &Klass::Function, Ret, A1>::registerAs(#Klass, #Function,          \
                                                 FunctionDesc, {RetDesc},    \
                                                 {{A1Name, A1Default,        \
                                                   A1Desc}});

#define _VRPC_STATIC_FUNCTION_X_9(Klass, Ret, RetDesc, Function, FunctionDesc, \
                                  A1, A1Name, A1Default, A1Desc)               \
  template <>                                                                  \
  const vrpc::detail::StaticFunctionXRegistrar<                                \
      decltype(static_cast<Ret (*)(A1)>(Klass::Function)), &Klass::Function,   \
      Ret, A1>                                                                 \
      vrpc::detail::RegisterStaticFunctionX<                                   \
          decltype(static_cast<Ret (*)(A1)>(Klass::Function)),                 \
          &Klass::Function, Ret, A1>::registerAs(#Klass, #Function,            \
                                                 FunctionDesc, {RetDesc},      \
                                                 {{A1Name, A1Default,          \
                                                   A1Desc}});

#define _VRPC_VOID_MEMBER_FUNCTION_CONST_3(Klass, Function, A1) \
  _VRPC_CONST_MEMBER_FUNCTION_4(Klass, void, Function, A1)

#define _VRPC_VOID_MEMBER_FUNCTION_3(Klass, Function, A1) \
  _VRPC_MEMBER_FUNCTION_4(Klass, void, Function, A1)

#define _VRPC_VOID_STATIC_FUNCTION_3(Klass, Function, A1) \
  _VRPC_STATIC_FUNCTION_4(Klass, void, Function, A1)

// ####################### Two arguments #######################

#define _VRPC_MEMBER_FUNCTION_5(Klass, Ret, Function, A1, A2)                 \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionRegistrar<                                \
      Klass, decltype(static_cast<Ret (Klass::*)(A1, A2)>(&Klass::Function)), \
      &Klass::Function, Ret, A1, A2>                                          \
      vrpc::detail::RegisterMemberFunction<                                   \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)(A1, A2)>(&Klass::Function)),    \
          &Klass::Function, Ret, A1, A2>::registerAs(#Klass, #Function);

#define _VRPC_CONST_MEMBER_FUNCTION_5(Klass, Ret, Function, A1, A2)          \
  template <>                                                                \
  const vrpc::detail::MemberFunctionRegistrar<                               \
      Klass,                                                                 \
      decltype(static_cast<Ret (Klass::*)(A1, A2) const>(&Klass::Function)), \
      &Klass::Function, Ret, A1, A2>                                         \
      vrpc::detail::RegisterMemberFunction<                                  \
          Klass,                                                             \
          decltype(static_cast<Ret (Klass::*)(A1, A2) const>(                \
              &Klass::Function)),                                            \
          &Klass::Function, Ret, A1, A2>::registerAs(#Klass, #Function);

#define _VRPC_STATIC_FUNCTION_5(Klass, Ret, Function, A1, A2)      \
  template <>                                                      \
  const vrpc::detail::StaticFunctionRegistrar<                     \
      decltype(static_cast<Ret (*)(A1, A2)>(Klass::Function)),     \
      &Klass::Function, Ret, A1, A2>                               \
      vrpc::detail::RegisterStaticFunction<                        \
          decltype(static_cast<Ret (*)(A1, A2)>(Klass::Function)), \
          &Klass::Function, Ret, A1, A2>::registerAs(#Klass, #Function);

#define _VRPC_MEMBER_FUNCTION_X_13(Klass, Ret, RetDesc, Function,             \
                                   FunctionDesc, A1, A1Name, A1Default,       \
                                   A1Desc, A2, A2Name, A2Default, A2Desc)     \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionXRegistrar<                               \
      Klass, decltype(static_cast<Ret (Klass::*)(A1, A2)>(&Klass::Function)), \
      &Klass::Function, Ret, A1, A2>                                          \
      vrpc::detail::RegisterMemberFunctionX<                                  \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)(A1, A2)>(&Klass::Function)),    \
          &Klass::Function, Ret, A1, A2>::registerAs(#Klass, #Function,       \
                                                     FunctionDesc, {RetDesc}, \
                                                     {{A1Name, A1Default,     \
                                                       A1Desc},               \
                                                      {A2Name, A2Default,     \
                                                       A2Desc}});

#define _VRPC_CONST_MEMBER_FUNCTION_X_13(                                     \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,       \
    A1Desc, A2, A2Name, A2Default, A2Desc)                                    \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionXRegistrar<                               \
      Klass,                                                                  \
      decltype(static_cast<Ret (Klass::*)(A1, A2) const>(&Klass::Function)),  \
      &Klass::Function, Ret, A1, A2>                                          \
      vrpc::detail::RegisterMemberFunctionX<                                  \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)(A1, A2) const>(                 \
              &Klass::Function)),                                             \
          &Klass::Function, Ret, A1, A2>::registerAs(#Klass, #Function,       \
                                                     FunctionDesc, {RetDesc}, \
                                                     {{A1Name, A1Default,     \
                                                       A1Desc},               \
                                                      {A2Name, A2Default,     \
                                                       A2Desc}});

#define _VRPC_STATIC_FUNCTION_X_13(Klass, Ret, RetDesc, Function,             \
                                   FunctionDesc, A1, A1Name, A1Default,       \
                                   A1Desc, A2, A2Name, A2Default, A2Desc)     \
  template <>                                                                 \
  const vrpc::detail::StaticFunctionXRegistrar<                               \
      decltype(static_cast<Ret (*)(A1, A2)>(Klass::Function)),                \
      &Klass::Function, Ret, A1, A2>                                          \
      vrpc::detail::RegisterStaticFunctionX<                                  \
          decltype(static_cast<Ret (*)(A1, A2)>(Klass::Function)),            \
          &Klass::Function, Ret, A1, A2>::registerAs(#Klass, #Function,       \
                                                     FunctionDesc, {RetDesc}, \
                                                     {{A1Name, A1Default,     \
                                                       A1Desc},               \
                                                      {A2Name, A2Default,     \
                                                       A2Desc}});

#define _VRPC_VOID_MEMBER_FUNCTION_CONST_4(Klass, Function, A1, A2) \
  _VRPC_CONST_MEMBER_FUNCTION_5(Klass, void, Function, A1, A2)

#define _VRPC_VOID_MEMBER_FUNCTION_4(Klass, Function, A1, A2) \
  _VRPC_MEMBER_FUNCTION_5(Klass, void, Function, A1, A2)

#define _VRPC_VOID_STATIC_FUNCTION_4(Klass, Function, A1, A2) \
  _VRPC_STATIC_FUNCTION_5(Klass, void, Function, A1, A2)

// ####################### Three arguments #######################

#define _VRPC_MEMBER_FUNCTION_6(Klass, Ret, Function, A1, A2, A3)              \
  template <>                                                                  \
  const vrpc::detail::MemberFunctionRegistrar<                                 \
      Klass,                                                                   \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3)>(&Klass::Function)),     \
      &Klass::Function, Ret, A1, A2, A3>                                       \
      vrpc::detail::RegisterMemberFunction<                                    \
          Klass,                                                               \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3)>(&Klass::Function)), \
          &Klass::Function, Ret, A1, A2, A3>::registerAs(#Klass, #Function);

#define _VRPC_CONST_MEMBER_FUNCTION_6(Klass, Ret, Function, A1, A2, A3) \
  template <>                                                           \
  const vrpc::detail::MemberFunctionRegistrar<                          \
      Klass,                                                            \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3) const>(           \
          &Klass::Function)),                                           \
      &Klass::Function, Ret, A1, A2, A3>                                \
      vrpc::detail::RegisterMemberFunction<                             \
          Klass,                                                        \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3) const>(       \
              &Klass::Function)),                                       \
          &Klass::Function, Ret, A1, A2, A3>::registerAs(#Klass, #Function);

#define _VRPC_STATIC_FUNCTION_6(Klass, Ret, Function, A1, A2, A3)      \
  template <>                                                          \
  const vrpc::detail::StaticFunctionRegistrar<                         \
      decltype(static_cast<Ret (*)(A1, A2, A3)>(Klass::Function)),     \
      &Klass::Function, Ret, A1, A2, A3>                               \
      vrpc::detail::RegisterStaticFunction<                            \
          decltype(static_cast<Ret (*)(A1, A2, A3)>(Klass::Function)), \
          &Klass::Function, Ret, A1, A2, A3>::registerAs(#Klass, #Function);

#define _VRPC_MEMBER_FUNCTION_X_17(                                            \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,        \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc)      \
  template <>                                                                  \
  const vrpc::detail::MemberFunctionXRegistrar<                                \
      Klass,                                                                   \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3)>(&Klass::Function)),     \
      &Klass::Function, Ret, A1, A2, A3>                                       \
      vrpc::detail::RegisterMemberFunctionX<                                   \
          Klass,                                                               \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3)>(&Klass::Function)), \
          &Klass::Function, Ret, A1, A2,                                       \
          A3>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},          \
                          {{A1Name, A1Default, A1Desc},                        \
                           {A2Name, A2Default, A2Desc},                        \
                           {A3Name, A3Default, A3Desc}});

#define _VRPC_CONST_MEMBER_FUNCTION_X_17(                                 \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,   \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc) \
  template <>                                                             \
  const vrpc::detail::MemberFunctionXRegistrar<                           \
      Klass,                                                              \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3) const>(             \
          &Klass::Function)),                                             \
      &Klass::Function, Ret, A1, A2, A3>                                  \
      vrpc::detail::RegisterMemberFunctionX<                              \
          Klass,                                                          \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3) const>(         \
              &Klass::Function)),                                         \
          &Klass::Function, Ret, A1, A2,                                  \
          A3>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},     \
                          {{A1Name, A1Default, A1Desc},                   \
                           {A2Name, A2Default, A2Desc},                   \
                           {A3Name, A3Default, A3Desc}});

#define _VRPC_STATIC_FUNCTION_X_17(                                       \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,   \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc) \
  template <>                                                             \
  const vrpc::detail::StaticFunctionXRegistrar<                           \
      decltype(static_cast<Ret (*)(A1, A2, A3)>(Klass::Function)),        \
      &Klass::Function, Ret, A1, A2, A3>                                  \
      vrpc::detail::RegisterStaticFunctionX<                              \
          decltype(static_cast<Ret (*)(A1, A2, A3)>(Klass::Function)),    \
          &Klass::Function, Ret, A1, A2,                                  \
          A3>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},     \
                          {{A1Name, A1Default, A1Desc},                   \
                           {A2Name, A2Default, A2Desc},                   \
                           {A3Name, A3Default, A3Desc}});

#define _VRPC_VOID_MEMBER_FUNCTION_CONST_5(Klass, Function, A1, A2, A3) \
  _VRPC_CONST_MEMBER_FUNCTION_6(Klass, void, Function, A1, A2, A3)

#define _VRPC_VOID_MEMBER_FUNCTION_5(Klass, Function, A1, A2, A3) \
  _VRPC_MEMBER_FUNCTION_6(Klass, void, Function, A1, A2, A3)

#define _VRPC_VOID_STATIC_FUNCTION_5(Klass, Function, A1, A2, A3) \
  _VRPC_STATIC_FUNCTION_6(Klass, void, Function, A1, A2, A3)

// ####################### Four arguments #######################

#define _VRPC_MEMBER_FUNCTION_7(Klass, Ret, Function, A1, A2, A3, A4)          \
  template <>                                                                  \
  const vrpc::detail::MemberFunctionRegistrar<                                 \
      Klass,                                                                   \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4)>(&Klass::Function)), \
      &Klass::Function, Ret, A1, A2, A3, A4>                                   \
      vrpc::detail::RegisterMemberFunction<                                    \
          Klass,                                                               \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4)>(                \
              &Klass::Function)),                                              \
          &Klass::Function, Ret, A1, A2, A3, A4>::registerAs(#Klass,           \
                                                             #Function);

#define _VRPC_CONST_MEMBER_FUNCTION_7(Klass, Ret, Function, A1, A2, A3, A4) \
  template <>                                                               \
  const vrpc::detail::MemberFunctionRegistrar<                              \
      Klass,                                                                \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4) const>(           \
          &Klass::Function)),                                               \
      &Klass::Function, Ret, A1, A2, A3, A4>                                \
      vrpc::detail::RegisterMemberFunction<                                 \
          Klass,                                                            \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4) const>(       \
              &Klass::Function)),                                           \
          &Klass::Function, Ret, A1, A2, A3, A4>::registerAs(#Klass,        \
                                                             #Function);

#define _VRPC_STATIC_FUNCTION_7(Klass, Ret, Function, A1, A2, A3, A4)      \
  template <>                                                              \
  const vrpc::detail::StaticFunctionRegistrar<                             \
      decltype(static_cast<Ret (*)(A1, A2, A3, A4)>(Klass::Function)),     \
      &Klass::Function, Ret, A1, A2, A3, A4>                               \
      vrpc::detail::RegisterStaticFunction<                                \
          decltype(static_cast<Ret (*)(A1, A2, A3, A4)>(Klass::Function)), \
          &Klass::Function, Ret, A1, A2, A3, A4>::registerAs(#Klass,       \
                                                             #Function);

#define _VRPC_MEMBER_FUNCTION_X_21(                                            \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,        \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc, A4,  \
    A4Name, A4Default, A4Desc)                                                 \
  template <>                                                                  \
  const vrpc::detail::MemberFunctionXRegistrar<                                \
      Klass,                                                                   \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4)>(&Klass::Function)), \
      &Klass::Function, Ret, A1, A2, A3, A4>                                   \
      vrpc::detail::RegisterMemberFunctionX<                                   \
          Klass,                                                               \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4)>(                \
              &Klass::Function)),                                              \
          &Klass::Function, Ret, A1, A2, A3,                                   \
          A4>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},          \
                          {{A1Name, A1Default, A1Desc},                        \
                           {A2Name, A2Default, A2Desc},                        \
                           {A3Name, A3Default, A3Desc},                        \
                           {A4Name, A4Default, A4Desc}});

#define _VRPC_CONST_MEMBER_FUNCTION_X_21(                                     \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,       \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc, A4, \
    A4Name, A4Default, A4Desc)                                                \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionXRegistrar<                               \
      Klass,                                                                  \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4) const>(             \
          &Klass::Function)),                                                 \
      &Klass::Function, Ret, A1, A2, A3, A4>                                  \
      vrpc::detail::RegisterMemberFunctionX<                                  \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4) const>(         \
              &Klass::Function)),                                             \
          &Klass::Function, Ret, A1, A2, A3,                                  \
          A4>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},         \
                          {{A1Name, A1Default, A1Desc},                       \
                           {A2Name, A2Default, A2Desc},                       \
                           {A3Name, A3Default, A3Desc},                       \
                           {A4Name, A4Default, A4Desc}});

#define _VRPC_STATIC_FUNCTION_X_21(                                           \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,       \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc, A4, \
    A4Name, A4Default, A4Desc)                                                \
  template <>                                                                 \
  const vrpc::detail::StaticFunctionXRegistrar<                               \
      decltype(static_cast<Ret (*)(A1, A2, A3, A4)>(Klass::Function)),        \
      &Klass::Function, Ret, A1, A2, A3, A4>                                  \
      vrpc::detail::RegisterStaticFunctionX<                                  \
          decltype(static_cast<Ret (*)(A1, A2, A3, A4)>(Klass::Function)),    \
          &Klass::Function, Ret, A1, A2, A3,                                  \
          A4>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},         \
                          {{A1Name, A1Default, A1Desc},                       \
                           {A2Name, A2Default, A2Desc},                       \
                           {A3Name, A3Default, A3Desc},                       \
                           {A4Name, A4Default, A4Desc}});

#define _VRPC_VOID_MEMBER_FUNCTION_CONST_6(Klass, Function, A1, A2, A3, A4) \
  _VRPC_CONST_MEMBER_FUNCTION_7(Klass, void, Function, A1, A2, A3, A4)

#define _VRPC_VOID_MEMBER_FUNCTION_6(Klass, Function, A1, A2, A3, A4) \
  _VRPC_MEMBER_FUNCTION_7(Klass, void, Function, A1, A2, A3, A4)

#define _VRPC_VOID_STATIC_FUNCTION_6(Klass, Function, A1, A2, A3, A4) \
  _VRPC_STATIC_FUNCTION_7(Klass, void, Function, A1, A2, A3, A4)

// ####################### Five arguments #######################

#define _VRPC_MEMBER_FUNCTION_8(Klass, Ret, Function, A1, A2, A3, A4, A5) \
  template <>                                                             \
  const vrpc::detail::MemberFunctionRegistrar<                            \
      Klass,                                                              \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5)>(           \
          &Klass::Function)),                                             \
      &Klass::Function, Ret, A1, A2, A3, A4, A5>                          \
      vrpc::detail::RegisterMemberFunction<                               \
          Klass,                                                          \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5)>(       \
              &Klass::Function)),                                         \
          &Klass::Function, Ret, A1, A2, A3, A4, A5>::registerAs(#Klass,  \
                                                                 #Function);

#define _VRPC_CONST_MEMBER_FUNCTION_8(Klass, Ret, Function, A1, A2, A3, A4, \
                                      A5)                                   \
  template <>                                                               \
  const vrpc::detail::MemberFunctionRegistrar<                              \
      Klass,                                                                \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5) const>(       \
          &Klass::Function)),                                               \
      &Klass::Function, Ret, A1, A2, A3, A4, A5>                            \
      vrpc::detail::RegisterMemberFunction<                                 \
          Klass,                                                            \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5) const>(   \
              &Klass::Function)),                                           \
          &Klass::Function, Ret, A1, A2, A3, A4, A5>::registerAs(#Klass,    \
                                                                 #Function);

#define _VRPC_STATIC_FUNCTION_8(Klass, Ret, Function, A1, A2, A3, A4, A5)      \
  template <>                                                                  \
  const vrpc::detail::StaticFunctionRegistrar<                                 \
      decltype(static_cast<Ret (*)(A1, A2, A3, A4, A5)>(Klass::Function)),     \
      &Klass::Function, Ret, A1, A2, A3, A4, A5>                               \
      vrpc::detail::RegisterStaticFunction<                                    \
          decltype(static_cast<Ret (*)(A1, A2, A3, A4, A5)>(Klass::Function)), \
          &Klass::Function, Ret, A1, A2, A3, A4, A5>::registerAs(#Klass,       \
                                                                 #Function);

#define _VRPC_MEMBER_FUNCTION_X_25(                                           \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,       \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc, A4, \
    A4Name, A4Default, A4Desc, A5, A5Name, A5Default, A5Desc)                 \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionXRegistrar<                               \
      Klass,                                                                  \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5)>(               \
          &Klass::Function)),                                                 \
      &Klass::Function, Ret, A1, A2, A3, A4, A5>                              \
      vrpc::detail::RegisterMemberFunctionX<                                  \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5)>(           \
              &Klass::Function)),                                             \
          &Klass::Function, Ret, A1, A2, A3, A4,                              \
          A5>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},         \
                          {{A1Name, A1Default, A1Desc},                       \
                           {A2Name, A2Default, A2Desc},                       \
                           {A3Name, A3Default, A3Desc},                       \
                           {A4Name, A4Default, A4Desc},                       \
                           {A5Name, A5Default, A5Desc}});

#define _VRPC_CONST_MEMBER_FUNCTION_X_25(                                     \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,       \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc, A4, \
    A4Name, A4Default, A4Desc, A5, A5Name, A5Default, A5Desc)                 \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionXRegistrar<                               \
      Klass,                                                                  \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5) const>(         \
          &Klass::Function)),                                                 \
      &Klass::Function, Ret, A1, A2, A3, A4, A5>                              \
      vrpc::detail::RegisterMemberFunctionX<                                  \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5) const>(     \
              &Klass::Function)),                                             \
          &Klass::Function, Ret, A1, A2, A3, A4,                              \
          A5>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},         \
                          {{A1Name, A1Default, A1Desc},                       \
                           {A2Name, A2Default, A2Desc},                       \
                           {A3Name, A3Default, A3Desc},                       \
                           {A4Name, A4Default, A4Desc},                       \
                           {A5Name, A5Default, A5Desc}});

#define _VRPC_STATIC_FUNCTION_X_25(                                            \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,        \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc, A4,  \
    A4Name, A4Default, A4Desc, A5, A5Name, A5Default, A5Desc)                  \
  template <>                                                                  \
  const vrpc::detail::StaticFunctionXRegistrar<                                \
      decltype(static_cast<Ret (*)(A1, A2, A3, A4, A5)>(Klass::Function)),     \
      &Klass::Function, Ret, A1, A2, A3, A4, A5>                               \
      vrpc::detail::RegisterStaticFunctionX<                                   \
          decltype(static_cast<Ret (*)(A1, A2, A3, A4, A5)>(Klass::Function)), \
          &Klass::Function, Ret, A1, A2, A3, A4,                               \
          A5>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},          \
                          {{A1Name, A1Default, A1Desc},                        \
                           {A2Name, A2Default, A2Desc},                        \
                           {A3Name, A3Default, A3Desc},                        \
                           {A4Name, A4Default, A4Desc},                        \
                           {A5Name, A5Default, A5Desc}});

#define _VRPC_VOID_MEMBER_FUNCTION_CONST_7(Klass, Function, A1, A2, A3, A4, \
                                           A5)                              \
  _VRPC_CONST_MEMBER_FUNCTION_8(Klass, void, Function, A1, A2, A3, A4, A5)

#define _VRPC_VOID_MEMBER_FUNCTION_7(Klass, Function, A1, A2, A3, A4, A5) \
  _VRPC_MEMBER_FUNCTION_8(Klass, void, Function, A1, A2, A3, A4, A5)

#define _VRPC_VOID_STATIC_FUNCTION_7(Klass, Function, A1, A2, A3, A4, A5) \
  _VRPC_STATIC_FUNCTION_8(Klass, void, Function, A1, A2, A3, A4, A5)

// ####################### Six arguments #######################

#define _VRPC_MEMBER_FUNCTION_9(Klass, Ret, Function, A1, A2, A3, A4, A5, A6) \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionRegistrar<                                \
      Klass,                                                                  \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5, A6)>(           \
          &Klass::Function)),                                                 \
      &Klass::Function, Ret, A1, A2, A3, A4, A5, A6>                          \
      vrpc::detail::RegisterMemberFunction<                                   \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5, A6)>(       \
              &Klass::Function)),                                             \
          &Klass::Function, Ret, A1, A2, A3, A4, A5,                          \
          A6>::registerAs(#Klass, #Function);

#define _VRPC_CONST_MEMBER_FUNCTION_9(Klass, Ret, Function, A1, A2, A3, A4,   \
                                      A5, A6)                                 \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionRegistrar<                                \
      Klass,                                                                  \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5, A6) const>(     \
          &Klass::Function)),                                                 \
      &Klass::Function, Ret, A1, A2, A3, A4, A5, A6>                          \
      vrpc::detail::RegisterMemberFunction<                                   \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5, A6) const>( \
              &Klass::Function)),                                             \
          &Klass::Function, Ret, A1, A2, A3, A4, A5,                          \
          A6>::registerAs(#Klass, #Function);

#define _VRPC_STATIC_FUNCTION_9(Klass, Ret, Function, A1, A2, A3, A4, A5, A6)  \
  template <>                                                                  \
  const vrpc::detail::StaticFunctionRegistrar<                                 \
      decltype(static_cast<Ret (*)(A1, A2, A3, A4, A5, A6)>(Klass::Function)), \
      &Klass::Function, Ret, A1, A2, A3, A4, A5, A6>                           \
      vrpc::detail::RegisterStaticFunction<                                    \
          decltype(static_cast<Ret (*)(A1, A2, A3, A4, A5, A6)>(               \
              Klass::Function)),                                               \
          &Klass::Function, Ret, A1, A2, A3, A4, A5,                           \
          A6>::registerAs(#Klass, #Function);

#define _VRPC_MEMBER_FUNCTION_X_29(                                           \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,       \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc, A4, \
    A4Name, A4Default, A4Desc, A5, A5Name, A5Default, A5Desc, A6, A6Name,     \
    A6Default, A6Desc)                                                        \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionXRegistrar<                               \
      Klass,                                                                  \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5, A6)>(           \
          &Klass::Function)),                                                 \
      &Klass::Function, Ret, A1, A2, A3, A4, A5, A6>                          \
      vrpc::detail::RegisterMemberFunctionX<                                  \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5, A6)>(       \
              &Klass::Function)),                                             \
          &Klass::Function, Ret, A1, A2, A3, A4, A5,                          \
          A6>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},         \
                          {{A1Name, A1Default, A1Desc},                       \
                           {A2Name, A2Default, A2Desc},                       \
                           {A3Name, A3Default, A3Desc},                       \
                           {A4Name, A4Default, A4Desc},                       \
                           {A5Name, A5Default, A5Desc},                       \
                           {A6Name, A6Default, A6Desc}});

#define _VRPC_CONST_MEMBER_FUNCTION_X_29(                                     \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,       \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc, A4, \
    A4Name, A4Default, A4Desc, A5, A5Name, A5Default, A5Desc, A6, A6Name,     \
    A6Default, A6Desc)                                                        \
  template <>                                                                 \
  const vrpc::detail::MemberFunctionXRegistrar<                               \
      Klass,                                                                  \
      decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5, A6) const>(     \
          &Klass::Function)),                                                 \
      &Klass::Function, Ret, A1, A2, A3, A4, A5, A6>                          \
      vrpc::detail::RegisterMemberFunctionX<                                  \
          Klass,                                                              \
          decltype(static_cast<Ret (Klass::*)(A1, A2, A3, A4, A5, A6) const>( \
              &Klass::Function)),                                             \
          &Klass::Function, Ret, A1, A2, A3, A4, A5,                          \
          A6>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},         \
                          {{A1Name, A1Default, A1Desc},                       \
                           {A2Name, A2Default, A2Desc},                       \
                           {A3Name, A3Default, A3Desc},                       \
                           {A4Name, A4Default, A4Desc},                       \
                           {A5Name, A5Default, A5Desc},                       \
                           {A6Name, A6Default, A6Desc}});

#define _VRPC_STATIC_FUNCTION_X_29(                                            \
    Klass, Ret, RetDesc, Function, FunctionDesc, A1, A1Name, A1Default,        \
    A1Desc, A2, A2Name, A2Default, A2Desc, A3, A3Name, A3Default, A3Desc, A4,  \
    A4Name, A4Default, A4Desc, A5, A5Name, A5Default, A5Desc, A6, A6Name,      \
    A6Default, A6Desc)                                                         \
  template <>                                                                  \
  const vrpc::detail::StaticFunctionXRegistrar<                                \
      decltype(static_cast<Ret (*)(A1, A2, A3, A4, A5, A6)>(Klass::Function)), \
      &Klass::Function, Ret, A1, A2, A3, A4, A5, A6>                           \
      vrpc::detail::RegisterStaticFunctionX<                                   \
          decltype(static_cast<Ret (*)(A1, A2, A3, A4, A5, A6)>(               \
              Klass::Function)),                                               \
          &Klass::Function, Ret, A1, A2, A3, A4, A5,                           \
          A6>::registerAs(#Klass, #Function, FunctionDesc, {RetDesc},          \
                          {{A1Name, A1Default, A1Desc},                        \
                           {A2Name, A2Default, A2Desc},                        \
                           {A3Name, A3Default, A3Desc},                        \
                           {A4Name, A4Default, A4Desc},                        \
                           {A5Name, A5Default, A5Desc},                        \
                           {A6Name, A6Default, A6Desc}});

#define _VRPC_VOID_MEMBER_FUNCTION_CONST_8(Klass, Function, A1, A2, A3, A4, \
                                           A5, A6)                          \
  _VRPC_CONST_MEMBER_FUNCTION_9(Klass, void, Function, A1, A2, A3, A4, A5, A6)

#define _VRPC_VOID_MEMBER_FUNCTION_8(Klass, Function, A1, A2, A3, A4, A5, A6) \
  _VRPC_MEMBER_FUNCTION_9(Klass, void, Function, A1, A2, A3, A4, A5, A6)

#define _VRPC_VOID_STATIC_FUNCTION_8(Klass, Function, A1, A2, A3, A4, A5, A6) \
  _VRPC_STATIC_FUNCTION_9(Klass, void, Function, A1, A2, A3, A4, A5, A6)

}  // namespace vrpc

#endif
