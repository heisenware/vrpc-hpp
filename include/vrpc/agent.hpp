// SPDX-License-Identifier: MIT
// Copyright (c) 2018 Dr. Burkhard Heisen

// The agent: offers what <vrpc/adapter.hpp> has bound at an MQTT broker

#ifndef VRPC_AGENT_HPP
#define VRPC_AGENT_HPP

#ifdef VRPC_USE_TLS
#define MQTT_USE_TLS
#endif

#include <algorithm>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <exception>
#include <functional>
#include <future>
#include <iomanip>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include <thread>

#ifdef __linux__
#include <limits.h>
#include <pwd.h>
#include <unistd.h>
#endif

#include <vrpc/adapter.hpp>
#include <vrpc/json.hpp>
#include <vrpc/mqtt.hpp>

#define VRPC_PROTOCOL_VERSION 4

// What the process exits with when a call is stuck (Options::stuck_after)
#define VRPC_EXIT_CODE_STUCK 70

namespace vrpc {

using namespace std::chrono_literals;

/**
 * Two threads share the work, so that a bound function may block for as long
 * as it likes without taking the agent offline:
 *
 * - the worker is the thread that calls serve(). Every bound constructor,
 *   function and destructor runs here, one at a time.
 * - the MQTT thread connects, pings, receives, publishes and reconnects. It
 *   never runs a bound function. It alone decides about calls - whether one is
 *   accepted, overdue or stuck - so nothing of that needs a lock.
 */
class VrpcAgent {
  struct BrokerInfo {
    std::string host;
    std::string port;
    bool is_ssl;
  };

  std::string _domain;
  std::string _agent;
  std::string _username;
  std::string _password;
  std::string _version;
  std::string _url;
  std::string _plugin;
  BrokerInfo _broker;
  mqtt::qos _qos;

  // The MQTT thread's and the worker's event loop. They are declared ahead of
  // the client, which has to be gone before they are.
  boost::asio::io_context _ioc;
  boost::asio::io_context _calls;

  struct Call;

  // A connection whose presence is watched, because it leaves something behind
  // when it goes: subscriptions or isolated instances
  struct Watched {
    std::set<const Call*> calls;  // those that are about to add some
    bool answers_probes = false;
    // Whether the broker lets the agent hear of it, on this connection
    bool is_audible = false;
    // Whether it has yet to show itself on this connection
    bool is_silent = false;
  };
  std::unordered_map<std::string, Watched> _watched;

  // Promises of two agents must not be mistaken for each other by a client that
  // waits for both
  const std::string _process_id = generate_process_id();
  std::uint64_t _promises = 0;

  // Calls the worker did not start yet, and the one it runs
  std::deque<std::shared_ptr<Call>> _waiting;
  std::shared_ptr<Call> _current;

#ifdef VRPC_USE_TLS
  typedef boost::asio::ssl::stream<boost::asio::ip::tcp::socket> Stream;
#else
  typedef boost::asio::ip::tcp::socket Stream;
#endif
  typedef mqtt::tcp_endpoint<Stream, boost::asio::io_context::strand> Socket;

  // Sends synchronously, but connects asynchronously: nobody knows how long
  // that takes
  std::shared_ptr<mqtt::callable_overlay<mqtt::client<Socket>>> _client;

  using packet_id_t =
      typename std::remove_reference_t<decltype(*_client)>::packet_id_t;

  // Topics the broker did not answer the subscription of yet, empty when it is
  // not needed any more, and whether the agent told that it is online
  std::map<packet_id_t, std::string> _unanswered;
  bool _is_announced = false;

  // Topics whose subscription the broker refused, and when to try them again
  std::set<std::string> _refused;
  bool _is_retrying = false;
  std::chrono::seconds _retry_delay{1};
  boost::asio::steady_timer _retry_timer{_ioc};

  boost::asio::steady_timer _reconnect_timer{_ioc};
  // How often the broker was asked for a sign of life in vain
  int _silence = 0;
  boost::asio::steady_timer _silence_timer{_ioc};

  std::chrono::milliseconds _presence_window;
  boost::asio::steady_timer _presence_timer{_ioc};
  bool _is_broker_verified;

  std::function<void()> _on_worker_start;
  std::function<void()> _on_worker_stop;
  std::chrono::milliseconds _call_timeout;
  std::size_t _max_queued_calls;
  std::chrono::milliseconds _stuck_after;

 public:
  // Describes a call to Options::on_stuck. When a connection left and what it
  // had here is released, the instance is the id of the connection and there is
  // no class.
  struct CallInfo {
    std::string class_name;
    std::string instance;  // "__static__" for a static function
    std::string function;
    std::chrono::milliseconds running;
  };

  // agent configuration
  struct Options {
    std::string agent;
    std::string username;
    std::string password;
    std::string version;
    std::string plugin;
    std::string domain = "vrpc";
    bool best_effort = true;
    // By default a public one, to try things: anybody can call what is there
#ifdef VRPC_USE_TLS
    std::string broker = "mqtts://broker.hivemq.com:8883";
#else
    std::string broker = "mqtt://broker.hivemq.com:1883";
#endif

    // Connect to a broker only that has a certificate for its host name, from
    // an authority the system trusts. Without, anybody on the way may take the
    // broker's place.
    bool verify_broker = false;
    // Trust the certificates in this file (PEM) instead, e.g. that of a company
    // or of the broker itself. Implies verify_broker.
    std::string ca_file;

    // How long a client that left something here - subscriptions or isolated
    // instances - has to show that it is still there, after the agent lost its
    // connection and is back. Only clients that can do that are asked. Zero:
    // nobody is.
    std::chrono::milliseconds presence_window = std::chrono::seconds(90);

    // Runs on the worker before the agent connects, e.g. to initialize a
    // library that is bound to a thread
    std::function<void()> on_worker_start;
    // Runs on the worker after the agent ended. All instances are deleted
    // before, on the worker as well.
    std::function<void()> on_worker_stop;

    // A call that runs longer is answered with an error. It can not be
    // canceled: until it returns, every other call is answered as busy.
    // Zero: no limit.
    std::chrono::milliseconds call_timeout{0};
    // How many calls may wait for the running one, further ones are answered
    // as busy. Zero: no limit.
    std::size_t max_queued_calls = 0;

    // A call that runs longer ends the process with VRPC_EXIT_CODE_STUCK: the
    // only safe reset of a library that does not return. Meant for agents that
    // a service manager restarts. Zero: never.
    std::chrono::milliseconds stuck_after{0};
    // Runs on the MQTT thread before the process ends. Returning true keeps
    // the process, and asks again after another stuck_after.
    std::function<bool(const CallInfo&)> on_stuck;
  };

  static std::shared_ptr<VrpcAgent> from_commandline(int argc, char** argv) {
    return VrpcAgent::from_commandline(argc, argv, Options());
  }

  // Takes what the command line does not say from the given options
  static std::shared_ptr<VrpcAgent> from_commandline(int argc,
                                                     char** argv,
                                                     const Options& defaults) {
    Options opts(defaults);
    std::vector<std::string> args(argv + 1, argv + argc);
    if (VrpcAgent::parse_commandline(args, opts)) {
      if (opts.agent == "") {
        opts.agent = VrpcAgent::generate_agent_name();
      }
      return std::shared_ptr<VrpcAgent>(new VrpcAgent(opts));
    }
    return std::shared_ptr<VrpcAgent>();
  }

  static std::shared_ptr<VrpcAgent> create(const Options& options) {
    return std::shared_ptr<VrpcAgent>(new VrpcAgent(options));
  }

  // Connects and executes calls on this very thread until the agent ends
  void serve() {
    std::cout << "Domain : " << _domain << std::endl;
    std::cout << "Agent  : " << _agent << std::endl;
    std::cout << "Broker : " << _url << std::endl;
    std::cout << "Username : " << _username << std::endl;
    std::cout << "Password : " << (_password.empty() ? "" : "***") << std::endl;
    warn_of_connection();
    std::cout << "Connecting to message broker... " << std::flush;

    // setup client
    if (!_username.empty()) {
      _client->set_user_name(_username);
    }
    if (!_password.empty()) {
      _client->set_password(_password);
    }
    _client->set_client_id(generate_client_id());
    _client->set_clean_session(true);
    // With pings of its own, see check_broker()
    _client->set_keep_alive_sec(20, 0s);
    _client->set_will(mqtt::will(
        mqtt::allocate_buffer(_domain + "/" + _agent + "/__agentInfo__"),
        mqtt::allocate_buffer(make_agent_info("offline")),
        _qos | mqtt::retain::yes));

#if OPENSSL_VERSION_NUMBER >= 0x10101000L

    SSL_CTX_set_keylog_callback(_client->get_ssl_context().native_handle(),
                                [](SSL const*, char const*) {});

#endif  // OPENSSL_VERSION_NUMBER >= 0x10101000L

    // on connection established
    _client->set_connack_handler(
        [&](bool, mqtt::connect_return_code connack_return_code) {
          if (connack_return_code == mqtt::connect_return_code::accepted) {
            std::cout << "[OK]" << std::endl;
            _silence = 0;
            on_connected();
          }
          return true;
        });

    // on subscription answered
    _client->set_suback_handler(
        [&](packet_id_t packet_id,
            std::vector<mqtt::suback_return_code> codes) {
          on_subscribed(packet_id, codes);
          return true;
        });

    _client->set_pingresp_handler([&] {
      _silence = 0;
      return true;
    });

    // on message arrived
    _client->set_publish_handler(
        [&](mqtt::optional<packet_id_t>, mqtt::publish_options pubopts,
            mqtt::buffer topic_b, mqtt::buffer contents) {
          _VRPC_DEBUG << "message received." << std::endl;
          _VRPC_DEBUG << "topic: " << topic_b << std::endl;
          _VRPC_DEBUG << "contents: " << contents << std::endl;
          const std::string topic(topic_b);
          _silence = 0;
          try {
            on_message(topic, std::string(contents),
                       pubopts.get_retain() == mqtt::retain::yes);
          } catch (const std::exception& e) {
            // Anybody may send anything, that must not end the agent
            detail::warn("ignored a malformed message on " + topic + ": " +
                         e.what());
          }
          return true;
        });

    // on connection closed
    _client->set_close_handler([&] {
      std::cout << "connection closed" << std::endl;
      reconnect();
    });

    // on error
    _client->set_error_handler([&](boost::system::error_code const& ec) {
      std::cout << "connection error " << ec.message() << std::endl;
      reconnect();
    });

    if (_on_worker_start) _on_worker_start();

    const auto keep_ioc = boost::asio::make_work_guard(_ioc);
    const auto keep_calls = boost::asio::make_work_guard(_calls);
    std::exception_ptr failure;
    _is_serving = true;
    std::thread mqtt_thread([&] {
      try {
        connect();
        _ioc.run();
      } catch (...) {
        failure = std::current_exception();
      }
      _calls.stop();
    });
    _calls.run();
    mqtt_thread.join();
    _is_serving = false;

    if (_on_worker_stop) {
      LocalFactory::delete_instances();
      _on_worker_stop();
    }
    if (failure) std::rethrow_exception(failure);
  }

  // Takes the agent offline and lets serve() return, once the call that runs
  // has returned. May be called from any thread, bound functions included.
  void end() {
    if (!_is_serving) {
      _ioc.stop();
      _calls.stop();
      return;
    }
    const auto done = std::make_shared<std::promise<void>>();
    auto is_done = done->get_future();
    // Runs at once when this is the MQTT thread already
    boost::asio::dispatch(_ioc, [this, done]() {
      publish_agent_info("offline");
      _client->disconnect(3s);
      _ioc.stop();
      done->set_value();
    });
    // A broker that takes nothing any more may keep the MQTT thread busy
    is_done.wait_for(5s);
  }

 private:
  typedef std::chrono::steady_clock Clock;

  std::function<bool(const CallInfo&)> _on_stuck;
  boost::asio::steady_timer _overdue_timer;
  boost::asio::steady_timer _stuck_timer;
  std::atomic<bool> _is_serving{false};
  // Tells what is registered with the adapter when the agent is gone
  const std::shared_ptr<void> _life = std::make_shared<int>();

  // A request on its way through the worker
  struct Call {
    enum State { waiting, running, refused };

    json request;  // gets the result, the worker's while it runs
    json answer;   // all but the result, which may come ahead of it
    // Empty when the agent itself releases what a connection left behind,
    // whose id is in place of the instance then
    std::string sender;
    std::string klass;
    std::string instance;
    std::string function;
    // Decides between the worker that takes it and the MQTT thread that
    // refuses it
    std::atomic<int> state{waiting};
    // MQTT thread only
    bool is_overdue = false;
    Clock::time_point started;

    std::string name() const {
      return (instance == "__static__" ? klass : instance) + "::" + function;
    }
  };
  typedef std::shared_ptr<Call> CallPtr;

  VrpcAgent(const Options& options)
      : _domain(options.domain),
        _agent(options.agent),
        _username(options.username),
        _password(options.password),
        _version(options.version),
        _url(options.broker),
        _plugin(options.plugin),
        _broker(VrpcAgent::extract_broker_info(options.broker)),
        _qos(options.best_effort ? mqtt::qos::at_most_once
                                 : mqtt::qos::at_least_once),
        _presence_window(options.presence_window),
        _is_broker_verified(options.verify_broker || !options.ca_file.empty()),
        _on_worker_start(options.on_worker_start),
        _on_worker_stop(options.on_worker_stop),
        _call_timeout(options.call_timeout),
        _max_queued_calls(options.max_queued_calls),
        _stuck_after(options.stuck_after),
        _on_stuck(options.on_stuck),
        _overdue_timer(_ioc),
        _stuck_timer(_ioc) {
    if (_agent.empty()) {
      _agent = VrpcAgent::generate_agent_name();
    }
    check_name("domain", _domain);
    check_name("agent", _agent);
    if (!_plugin.empty()) load_plugin();
#ifdef VRPC_USE_TLS
    _client = mqtt::make_tls_client(_ioc, _broker.host, _broker.port);
    if (_is_broker_verified) {
      verify_broker(options.ca_file);
    } else {
      _client->get_ssl_context().set_verify_mode(boost::asio::ssl::verify_none);
    }
#else
    if (_is_broker_verified) {
      throw std::invalid_argument(
          "Without TLS (VRPC_USE_TLS) the broker has no certificate to verify");
    }
    _client = mqtt::make_client(_ioc, _broker.host, _broker.port);
#endif
    const std::weak_ptr<void> life = _life;
    vrpc::Callback::register_callback_handler([this, life](const json& j) {
      if (!life.expired()) on_callback(j);
    });
    LocalFactory::register_instance_handler(
        [this, life](const LocalFactory::InstanceInfo& info, bool is_there) {
          if (life.expired()) return;
          boost::asio::post(
              _ioc, [this, info, is_there]() { on_instance(info, is_there); });
        });
  }

  // Both are levels of every topic (protocol, TOP-1)
  static void check_name(const std::string& what, const std::string& name) {
    if (!detail::is_topic_level(name) || name.find('*') != std::string::npos) {
      throw std::invalid_argument("Invalid " + what + ": " +
                                  detail::quote(name));
    }
  }

  // Binds what a shared library has bound
  void load_plugin() const {
#if defined(VRPC_WITH_DL) && !defined(_WIN32)
    LocalFactory::load_bindings(_plugin);
#else
    throw std::invalid_argument("Cannot load " + detail::quote(_plugin) +
                                ": compiled without VRPC_WITH_DL");
#endif
  }

#ifdef VRPC_USE_TLS
  // Lets the client refuse everybody but the broker
  void verify_broker(const std::string& ca_file) {
    auto& context = _client->get_ssl_context();
    boost::system::error_code ec;
    if (ca_file.empty()) {
      context.set_default_verify_paths(ec);
#if defined(_WIN32) && OPENSSL_VERSION_NUMBER >= 0x30200000L
      // The default is a folder that hardly any Windows has
      SSL_CTX_load_verify_store(context.native_handle(),
                                "org.openssl.winstore://");
#endif
    } else {
      context.load_verify_file(ca_file, ec);
      if (ec) {
        throw std::invalid_argument("No certificates in " +
                                    detail::quote(ca_file) + ": " +
                                    ec.message());
      }
    }
    // A good certificate of somebody else is none
    const std::string& host = _broker.host;
    X509_VERIFY_PARAM* const param =
        SSL_CTX_get0_param(context.native_handle());
    const bool is_set =
        !host.empty() &&
        (is_address(host)
             ? X509_VERIFY_PARAM_set1_ip_asc(param, host.c_str())
             : X509_VERIFY_PARAM_set1_host(param, host.c_str(), host.size()));
    if (!is_set) {
      throw std::invalid_argument("No certificate can be verified for " +
                                  detail::quote(host));
    }
    context.set_verify_mode(boost::asio::ssl::verify_peer);
    context.set_verify_callback([](bool is_good,
                                   boost::asio::ssl::verify_context& verified) {
      if (!is_good) {
        const int error = X509_STORE_CTX_get_error(verified.native_handle());
        detail::warn(std::string("refused the broker's certificate: ") +
                     X509_verify_cert_error_string(error));
      }
      return is_good;
    });
  }

  static bool is_address(const std::string& host) {
    boost::system::error_code ec;
    boost::asio::ip::make_address(host, ec);
    return !ec;
  }
#endif

  // Tells what the connection does not protect from
  void warn_of_connection() const {
#ifdef VRPC_USE_TLS
    if (!_is_broker_verified) {
      detail::warn(
          "the broker's certificate is not checked: whoever takes its place "
          "can read and change everything (see --verify-broker)");
    }
#else
    if (_broker.is_ssl) {
      detail::warn("this agent is compiled without TLS: the connection to " +
                   _url + " is not encrypted");
    }
#endif
  }

  void connect() {
#ifdef VRPC_USE_TLS
    auto socket = std::make_shared<Socket>(_ioc, _client->get_ssl_context());
    // Brokers may share an address, and differ in their certificates
    if (!is_address(_broker.host)) {
      SSL_set_tlsext_host_name(socket->socket().native_handle(),
                               _broker.host.c_str());
    }
#else
    auto socket = std::make_shared<Socket>(_ioc);
#endif
    _silence = 0;
    check_broker();
    _client->async_connect(std::move(socket),
                           [this](const boost::system::error_code& ec) {
                             if (!ec) return;
                             std::cout << "error " << ec.message() << std::endl;
                             reconnect();
                           });
  }

  // A trial may fail for more than one reason, that makes one more trial
  void reconnect() {
    _silence_timer.cancel();
    _reconnect_timer.expires_after(3s);
    _reconnect_timer.async_wait([this](const boost::system::error_code& ec) {
      if (ec) return;
      std::cout << "try connect again" << std::endl;
      connect();
    });
  }

  // Gives up a broker that does not say anything any more: a connection whose
  // other end is gone without a word stays open, and one that never was
  // answered does so, too
  void check_broker() {
    _silence_timer.expires_after(10s);
    _silence_timer.async_wait([this](const boost::system::error_code& ec) {
      if (ec) return;
      const int patience = _client->connected() ? 2 : 0;
      if (++_silence > patience) {
        detail::warn("the broker does not answer");
        // Ends whatever waits for it with an error, which leads to reconnect()
        _client->force_disconnect();
      } else {
        _client->pingreq();
      }
      check_broker();
    });
  }

  // Runs on whatever thread bound code calls back from, and must not throw
  // there for what it was called with
  void on_callback(const json& j) {
    const std::string id = j.at("i").get<std::string>();
    const bool is_event = detail::is_subscription(id);
    const std::string topic = is_event ? id.substr(5) : j.value("s", "");
    // A program that calls the adapter itself may have left out the sender
    if (!detail::is_topic(topic)) return;
    // Either what it is called with, or why there is nothing more to come
    const char* const content = j.contains("end") ? "end" : "a";
    json message{
        {content, j.at(content)}, {"i", id}, {"v", VRPC_PROTOCOL_VERSION}};
    std::string payload;
    try {
      payload = message.dump();
    } catch (const std::exception& e) {
      const std::string error = std::string("The arguments of this ") +
                                (is_event ? "event" : "callback") +
                                " cannot be encoded as JSON: " + e.what();
      detail::warn(error);
      // An older client would take the notice for a callback without arguments
      // (protocol, CALL-10 and EV-22)
      if (!detail::speaks_4(j.value("v", json()))) return;
      message.erase(content);
      message["e"] = {{"message", error}};
      payload = message.dump();
    }
    publish(topic, payload);
  }

  // May be called from any thread
  void publish(const std::string& topic, const std::string& payload) {
    boost::asio::dispatch(
        _ioc, [this, topic, payload]() { send(topic, payload, _qos); });
  }

  void send_retained(const std::string& topic, const std::string& payload) {
    send(topic, payload, _qos | mqtt::retain::yes);
  }

  // Everything that is published goes through here. What comes while there is
  // no connection is lost (protocol, TR-3), and must not get in the way of one
  // that is being established.
  void send(const std::string& topic,
            const std::string& payload,
            const mqtt::publish_options options) {
    if (_client->connected()) _client->publish(topic, payload, options);
  }

  static std::string in_seconds(const std::chrono::milliseconds& duration) {
    std::ostringstream ss;
    ss << duration.count() / 1000.0 << " s";
    return ss.str();
  }

  static std::chrono::milliseconds since(const Clock::time_point& start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() -
                                                                 start);
  }

  void subscribe(const std::string& topic) {
    _unanswered[_client->subscribe(topic, _qos)] = topic;
  }

  void unsubscribe(const std::string& topic) {
    // Nor shall it be tried again
    _refused.erase(topic);
    for (auto& kv : _unanswered) {
      if (kv.second == topic) kv.second.clear();
    }
    _client->unsubscribe(topic);
  }

  void on_subscribed(const packet_id_t packet_id,
                     const std::vector<mqtt::suback_return_code>& codes) {
    const auto it = _unanswered.find(packet_id);
    if (it == _unanswered.end()) return;
    const std::string topic = it->second;
    _unanswered.erase(it);
    if (topic.empty()) {
      // Not needed any more
    } else if (std::count(codes.begin(), codes.end(),
                          mqtt::suback_return_code::failure) > 0) {
      if (_refused.insert(topic).second) {
        detail::warn("the broker refused to let the agent subscribe " + topic +
                     ", it will be asked again");
      }
      retry_refused();
    } else {
      if (_refused.erase(topic) > 0) {
        std::cout << "the agent may subscribe " << topic << " now" << std::endl;
      }
      if (_refused.empty()) _retry_delay = 1s;
      const auto watched = _watched.find(get_parent(topic));
      if (watched != _watched.end()) watched->second.is_audible = true;
    }
    announce();
  }

  // A refusal is not always final: a broker that asks somebody else for
  // permission may refuse everything while that one is away (protocol, TR-7)
  void retry_refused() {
    if (_is_retrying) return;
    _is_retrying = true;
    _retry_timer.expires_after(_retry_delay);
    _retry_timer.async_wait([this](const boost::system::error_code& ec) {
      if (ec || !_client->connected()) return;
      _is_retrying = false;
      _retry_delay = (std::min)(2 * _retry_delay, std::chrono::seconds(30));
      for (const auto& topic : _refused) subscribe(topic);
    });
  }

  void on_connected() {
    // The broker knows nothing of an earlier connection
    _unanswered.clear();
    _is_announced = false;
    _refused.clear();
    _retry_timer.cancel();
    _is_retrying = false;
    _retry_delay = 1s;
    _presence_timer.cancel();
    for (const auto& topic : generate_topics()) subscribe(topic);
    for (const auto& instance : LocalFactory::get_all_instances()) {
      subscribe(get_topic(instance));
    }
    for (auto& connection : _watched) {
      connection.second.is_audible = false;
      connection.second.is_silent = true;
      subscribe(get_presence_topic(connection.first));
    }
    // What it retained of this agent, see clear_class_infos()
    subscribe(_domain + "/" + _agent + "/+/__classInfoConcise__");
    announce();
  }

  // Tells that the agent is online as soon as it can be called (protocol,
  // AG-1): clients act on that at once, and a call nobody subscribed is lost
  void announce() {
    if (_is_announced || !_unanswered.empty()) return;
    _is_announced = true;
    publish_agent_info("online");
    for (const auto& klass : LocalFactory::get_classes()) {
      publish_class_infos(klass);
    }
    check_presence();
  }

  // The will of a client that went while the agent was away is lost, and a
  // broker that restarts sends none. Those who can are asked to show
  // themselves, the others are kept (protocol, section 8.3).
  void check_presence() {
    if (_presence_window.count() <= 0) return;
    for (auto& kv : _watched) {
      if (!kv.second.answers_probes || !kv.second.is_audible) {
        kv.second.is_silent = false;
      }
    }
    probe(3);
  }

  void probe(const int remaining) {
    std::vector<std::string> silent;
    for (const auto& kv : _watched) {
      if (kv.second.is_silent) silent.push_back(kv.first);
    }
    if (silent.empty()) return;
    if (remaining == 0) {
      for (const auto& connection : silent) on_client_offline(connection);
      return;
    }
    const std::string message =
        json{{"agent", _agent}, {"v", VRPC_PROTOCOL_VERSION}}.dump();
    for (const auto& connection : silent) {
      publish(connection + "/__probe__", message);
    }
    _presence_timer.expires_after(_presence_window / 3);
    _presence_timer.async_wait(
        [this, remaining](const boost::system::error_code& ec) {
          if (!ec && _client->connected()) probe(remaining - 1);
        });
  }

  // Whoever sends something is there. Those who answer probes say so, by naming
  // whom they belong to.
  void on_sign_of_life(const std::string& connection,
                       const json& message,
                       const char* const client_id) {
    const auto it = _watched.find(connection);
    if (it == _watched.end()) return;
    it->second.is_silent = false;
    const auto id = message.find(client_id);
    if (id != message.end() && id->is_string() && *id != "") {
      it->second.answers_probes = true;
    }
  }

  void on_message(const std::string& topic,
                  const std::string& contents,
                  const bool is_retained) {
    const auto tokens = VrpcAgent::tokenize(topic, "/");

    // Special case: clientInfo message
    if (tokens.size() == 4 && tokens[3] == "__clientInfo__") {
      const auto j = json::parse(contents);
      const std::string status = j.at("status").get<std::string>();
      const std::string connection = get_parent(topic);
      if (status == "offline") {
        on_client_offline(connection);
      } else if (status == "online") {
        on_sign_of_life(connection, j, "clientId");
      }
      return;
    }

    if (tokens.size() == 4 && tokens[3] == "__classInfoConcise__") {
      // Otherwise it comes from an agent that runs, usually this one
      if (is_retained && !contents.empty()) clear_class_infos(tokens[2]);
      return;
    }

    if (tokens.size() != 5) {
      std::cerr << "Received message with invalid topic URI" << std::endl;
      return;
    }

    const auto call = std::make_shared<Call>();
    call->request = json::parse(contents);
    json& j = call->request;
    call->sender = j.at("s").get<std::string>();
    if (!is_connection(call->sender)) {
      throw std::invalid_argument("the sender is no connection of this domain");
    }
    on_sign_of_life(call->sender, j, "p");
    // Nothing of the request but its id (protocol, MSG-6)
    call->answer["v"] = VRPC_PROTOCOL_VERSION;
    if (j.contains("i")) call->answer["i"] = j["i"];
    call->klass = tokens[2];
    call->instance = tokens[3];
    call->function = tokens[4];
    // set context for correct call
    j["c"] = call->instance == "__static__" ? call->klass : call->instance;
    // set function
    j["f"] = call->function;

    if (call->function == "__present__" && call->instance == "__static__") {
      // How clients of vrpc-js 3.19.0 show that they are there (AG-14)
      json answer = call->answer;
      answer["r"] = true;
      publish(call->sender, answer.dump());
      return;
    }
    if (has_foreign_subscription(j, call->sender)) {
      refuse(call,
             "A subscription id must name a topic under its sender's "
             "connection id");
    } else if (!is_refusable(*call)) {
      enqueue(call);
    } else if (_current && _current->is_overdue) {
      refuse(call, "agent is busy: call to '" + _current->name() +
                       "' is running for " +
                       in_seconds(since(_current->started)));
    } else if (_max_queued_calls &&
               _waiting.size() + (_current ? 1 : 0) > _max_queued_calls) {
      refuse(call, "agent is busy: " + std::to_string(_max_queued_calls) +
                       " calls are waiting already");
    } else {
      // Its sender may leave while it waits
      if (call->function == "__createIsolated__" || has_subscription(j)) {
        watch(call);
      }
      if (is_for_all(*call)) promise(*call);
      enqueue(call);
    }
  }

  // Whether a request's sender is a connection of this domain, which has three
  // levels. The agent publishes nowhere else but to its senders: they may not
  // be allowed to publish everywhere it is (protocol, MSG-2 and SEC-2).
  bool is_connection(const std::string& sender) const {
    const size_t first = sender.find('/');
    const size_t last = sender.rfind('/');
    if (first == last || !detail::is_topic(sender)) return false;
    const std::string id = sender.substr(last + 1);
    return sender.substr(0, first) == _domain &&
           detail::is_topic_level(sender.substr(first + 1, last - first - 1)) &&
           detail::is_topic_level(id) && id != "__agentInfo__";
  }

  static bool is_for_all(const Call& call) {
    return call.function == "__callAll__" ||
           call.function == "__callMatching__";
  }

  static bool has_subscription(const json& request) {
    const auto args = request.find("a");
    return args != request.end() && args->is_array() &&
           detail::Events::is_declaration(*args);
  }

  // A client that withdraws its subscriptions has forgotten them already, and
  // those are no more work but less
  static bool is_refusable(const Call& call) {
    return call.function != "__unsubscribe__";
  }

  // A subscription's id names its topic, one level below its sender (EV-1)
  static bool has_foreign_subscription(const json& request,
                                       const std::string& sender) {
    if (!has_subscription(request)) return false;
    const std::string prefix = "__e__" + sender + "/";
    for (const auto& arg : request["a"]) {
      if (!detail::is_subscription(arg)) continue;
      const std::string& id = arg.get_ref<const std::string&>();
      if (!detail::starts_with(id, prefix) ||
          !detail::is_topic_level(id.substr(prefix.size()))) {
        return true;
      }
    }
    return false;
  }

  void watch(const CallPtr& call) {
    const bool is_new = _watched.count(call->sender) == 0;
    _watched[call->sender].calls.insert(call.get());
    on_sign_of_life(call->sender, call->request, "p");
    if (is_new && _client->connected()) {
      subscribe(get_presence_topic(call->sender));
    }
  }

  // The call is done. Stops watching a connection that has nothing here.
  void settle(const Call& call) {
    const auto it = _watched.find(call.sender);
    if (it == _watched.end()) return;
    it->second.calls.erase(&call);
    if (!it->second.calls.empty() ||
        LocalFactory::holds_anything(call.sender)) {
      return;
    }
    _watched.erase(it);
    if (_client->connected()) unsubscribe(get_presence_topic(call.sender));
  }

  // An instance came or went. What happens while there is no connection is
  // made up for once there is one.
  void on_instance(const LocalFactory::InstanceInfo& instance, bool is_there) {
    if (!_client->connected()) return;
    if (is_there) {
      subscribe(get_topic(instance));
    } else {
      unsubscribe(get_topic(instance));
    }
    if (!instance.is_isolated && _is_announced) {
      publish_class_infos(instance.class_name);
    }
  }

  void on_client_offline(const std::string& client) {
    if (_watched.erase(client) == 0) return;
    unsubscribe(get_presence_topic(client));
    // Destructors belong on the worker, too. There this comes after the calls
    // that the client sent before.
    const auto call = std::make_shared<Call>();
    call->instance = client;
    call->function = "__delete__";
    enqueue(call);
  }

  // Answers at once that the answer will follow, under the id given here: a
  // client waits for the first one only so long (protocol, ALL-2 and CALL-6)
  void promise(Call& call) {
    json answer = call.answer;
    answer["r"] = "__p__" + call.function + "-" + _process_id + "-" +
                  std::to_string(++_promises);
    publish(call.sender, answer.dump());
    call.answer["i"] = answer["r"];
  }

  void enqueue(const CallPtr& call) {
    _waiting.push_back(call);
    boost::asio::post(_calls, [this, call]() { execute(call); });
  }

  // The only function that runs on the worker
  void execute(const CallPtr& call) {
    int expected = Call::waiting;
    if (!call->state.compare_exchange_strong(expected, Call::running)) return;
    const auto started = Clock::now();
    boost::asio::post(_ioc,
                      [this, call, started]() { on_started(call, started); });
    // NOTE: the json object is mutated during the call
    json& j = call->request;
    try {
      if (call->sender.empty()) {
        LocalFactory::release_connection(call->instance);
      } else {
        LocalFactory::call(j);
      }
    } catch (const std::exception& e) {
      j["e"] = std::string(e.what());
    } catch (...) {
      j["e"] = "Unknown exception";
    }
    const std::string answer = encode(*call);
    _VRPC_DEBUG << call->name() + " took " + in_seconds(since(started)) + ": " +
                       answer
                << std::endl;
    boost::asio::post(_ioc,
                      [this, call, answer]() { on_finished(call, answer); });
  }

  // A result that JSON can not represent (text that is not UTF-8) must reach
  // the caller as error
  static std::string encode(const Call& call) {
    const auto error = call.request.find("e");
    if (error != call.request.end()) return encode_error(call, *error);
    json answer = call.answer;
    const auto result = call.request.find("r");
    if (result != call.request.end()) answer["r"] = *result;
    if (is_for_all(call)) {
      // One instance must not spoil what the others answer
      for (auto& entry : answer["r"]) {
        if (!entry.contains("val")) continue;
        try {
          entry["val"].dump();
        } catch (const std::exception& e) {
          entry = {{"id", entry["id"]},
                   {"err", {{"message", explain_encoding(e)}}}};
        }
      }
      return answer.dump(-1, ' ', false, json::error_handler_t::replace);
    }
    try {
      return answer.dump();
    } catch (const std::exception& e) {
      return encode_error(call, explain_encoding(e));
    }
  }

  static std::string explain_encoding(const std::exception& e) {
    return std::string("The result cannot be encoded as JSON: ") + e.what();
  }

  // An exception's text may come from the system, in an encoding of its own
  static std::string encode_error(const Call& call,
                                  const std::string& message) {
    json answer = call.answer;
    answer["e"] = {{"message", message}};
    return answer.dump(-1, ' ', false, json::error_handler_t::replace);
  }

  void on_started(const CallPtr& call, const Clock::time_point& started) {
    // Usually the first one
    for (auto it = _waiting.begin(); it != _waiting.end(); ++it) {
      if (*it == call) {
        _waiting.erase(it);
        break;
      }
    }
    _current = call;
    call->started = started;
    if (_call_timeout.count() > 0) {
      _overdue_timer.expires_at(started + _call_timeout);
      _overdue_timer.async_wait(
          [this, call](const boost::system::error_code& ec) {
            if (!ec && _current == call) on_overdue(call);
          });
    }
    if (_stuck_after.count() > 0) {
      _stuck_timer.expires_at(started + _stuck_after);
      wait_for_stuck(call);
    }
  }

  void on_finished(const CallPtr& call, const std::string& answer) {
    _current.reset();
    _overdue_timer.cancel();
    _stuck_timer.cancel();
    settle(*call);
    if (call->is_overdue) {
      detail::warn("call to '" + call->name() + "' returned after " +
                   in_seconds(since(call->started)) +
                   ", nobody waits for it any more");
    } else if (!call->sender.empty()) {
      publish(call->sender, answer);
    }
  }

  void on_overdue(const CallPtr& call) {
    call->is_overdue = true;
    const std::string message = "call to '" + call->name() +
                                "' timed out after " +
                                in_seconds(_call_timeout);
    detail::warn(message);
    if (!call->sender.empty()) answer_error(*call, message);
    // Nobody knows when the calls behind it get their turn
    std::deque<CallPtr> waiting;
    waiting.swap(_waiting);
    for (const auto& other : waiting) {
      int expected = Call::waiting;
      if (other->sender.empty() || !is_refusable(*other)) {
        _waiting.push_back(other);
      } else if (other->state.compare_exchange_strong(expected,
                                                      Call::refused)) {
        refuse(other, "agent is busy: " + message);
      } else {
        // The worker was faster
        _waiting.push_back(other);
      }
    }
  }

  void refuse(const CallPtr& call, const std::string& reason) {
    settle(*call);
    detail::warn("refused call to '" + call->name() + "', " + reason);
    answer_error(*call, reason);
  }

  void answer_error(const Call& call, const std::string& message) {
    publish(call.sender, encode_error(call, message));
  }

  void wait_for_stuck(const CallPtr& call) {
    _stuck_timer.async_wait([this, call](const boost::system::error_code& ec) {
      if (ec || _current != call) return;
      const CallInfo info{call->klass, call->instance, call->function,
                          since(call->started)};
      detail::warn("call to '" + call->name() +
                   "' is stuck, it is running for " + in_seconds(info.running));
      bool is_kept = false;
      try {
        is_kept = _on_stuck && _on_stuck(info);
      } catch (const std::exception& e) {
        detail::warn(std::string("on_stuck failed: ") + e.what());
      } catch (...) {
        detail::warn("on_stuck failed");
      }
      if (is_kept) {
        _stuck_timer.expires_after(_stuck_after);
        wait_for_stuck(call);
        return;
      }
      detail::warn("ending the process");
      publish_agent_info("offline");
      VrpcAgent::exit_now(VRPC_EXIT_CODE_STUCK);
    });
  }

  // Neither runs destructors nor waits for the worker, that would hang
  static void exit_now(int code) {
    std::cout << std::flush;
#ifdef _WIN32
    // Even ExitProcess may hang: it calls into every loaded DLL
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
#endif
    std::_Exit(code);
  }

  std::string make_agent_info(const std::string& status) const {
    return json{{"status", status},
                {"hostname", VrpcAgent::get_hostname()},
                {"version", _version},
                {"v", VRPC_PROTOCOL_VERSION}}
        .dump();
  }

  void publish_agent_info(const std::string& status) {
    send_retained(_domain + "/" + _agent + "/__agentInfo__",
                  make_agent_info(status));
  }

  static bool parse_commandline(const std::vector<std::string>& args,
                                Options& opts) {
    const size_t size = args.size();
    for (size_t i = 0; i < size; ++i) {
      const std::string arg(args[i]);
      if (arg == "--help") {
        std::cout
            << "options: -d <domain> -a <agent> -u <user> -p <password> "
               "-b <broker> -v <version> -l <plugin> "
               "--bestEffort --no-bestEffort\n"
               "  --verify-broker           connect only to a broker with a "
               "certificate the system\n"
               "                            trusts\n"
               "  --ca-file <file>          trust the certificates in this "
               "file "
               "(PEM) instead\n"
               "  --call-timeout <seconds>  answer a call that runs longer "
               "with an error\n"
               "  --max-queued-calls <n>    refuse calls when n are waiting\n"
               "  --stuck-after <seconds>   end the process when a call runs "
               "longer"
            << std::endl;
        return false;
      }
      if (arg == "--version") {
        std::cout << VRPC_VERSION_MAJOR << "." << VRPC_VERSION_MINOR << "."
                  << VRPC_VERSION_PATCH << std::endl;
        return false;
      }
      if (arg == "-d" && ++i < size) {
        opts.domain = args[i];
      } else if (arg == "-a" && ++i < size) {
        opts.agent = args[i];
      } else if (arg == "-l" && ++i < size) {
        opts.plugin = args[i];
      } else if (arg == "-v" && ++i < size) {
        opts.version = args[i];
      } else if (arg == "-b" && ++i < size) {
        opts.broker = args[i];
      } else if (arg == "-u" && ++i < size) {
        opts.username = args[i];
      } else if (arg == "-p" && ++i < size) {
        opts.password = args[i];
      } else if (arg == "--bestEffort") {
        opts.best_effort = true;
      } else if (arg == "--no-bestEffort") {
        opts.best_effort = false;
      } else if (arg == "--verify-broker") {
        opts.verify_broker = true;
      } else if (arg == "--ca-file") {
        opts.ca_file = ++i < size ? args[i] : "";
        if (opts.ca_file.empty()) {
          std::cerr << arg << " needs a file with certificates" << std::endl;
          return false;
        }
      } else if (arg == "--call-timeout" || arg == "--stuck-after" ||
                 arg == "--max-queued-calls") {
        const double number = parse_number(++i < size ? args[i] : "");
        if (number < 0) {
          std::cerr << arg << " needs a number that is not negative"
                    << std::endl;
          return false;
        }
        const std::chrono::milliseconds ms(
            static_cast<std::int64_t>(number * 1000));
        if (arg == "--call-timeout") {
          opts.call_timeout = ms;
        } else if (arg == "--stuck-after") {
          opts.stuck_after = ms;
        } else {
          opts.max_queued_calls = static_cast<std::size_t>(number);
        }
      }
    }
    return true;
  }

  // Returns -1 for anything but a number from zero to a billion
  static double parse_number(const std::string& text) {
    std::istringstream is(text);
    double number;
    const bool is_number = (is >> number) && is.eof();
    return is_number && number >= 0 && number <= 1e9 ? number : -1;
  }

  static BrokerInfo extract_broker_info(const std::string& broker) {
    const size_t pos1 = broker.find("://");
    if (pos1 == std::string::npos) {
      throw std::runtime_error(
          "Missing scheme in broker url (use e.g. mqtts://<hostname>)");
    }
    BrokerInfo info;
    info.is_ssl =
        broker.substr(0, pos1) == "ssl" || broker.substr(0, pos1) == "mqtts";
    info.host = broker.substr(pos1 + 3);
    const size_t pos2 = info.host.find_first_of(":");
    if (pos2 == std::string::npos) {
      info.port = info.is_ssl ? "8883" : "1883";
    } else {
      info.port = info.host.substr(pos2 + 1);
      info.host = info.host.substr(0, pos2);
    }
    return info;
  }

  static std::string generate_agent_name() {
    const std::string username(get_username());
    // TODO once c++17 is standard we will use filesystem::current_path() here
    const std::string pathId(get_current_path_id());
    const std::string hostname(get_hostname());
    const std::string platform(get_platform());
    return username + "-" + pathId + "@" + hostname + "-" + platform + "-cpp";
  }

  static std::string get_username() {
#ifdef __linux__
    char username[LOGIN_NAME_MAX];
    if (getlogin_r(username, LOGIN_NAME_MAX) == 0) return username;
    // Nobody logs in to a container or to run a service
    const passwd* const user = getpwuid(geteuid());
    return user ? user->pw_name : "unknown";
#else
    return "unknown";
#endif
  }

  static std::string get_current_path_id() {
    const std::string path(get_current_path());
    return std::to_string(std::hash<std::string>{}(path)).substr(0, 4);
  }

  static std::string get_current_path() {
#ifdef __linux__
    char result[PATH_MAX];
    ssize_t count = readlink("/proc/self/exe", result, PATH_MAX);
    return std::string(result, (count > 0) ? count : 0);
#elif defined(_WIN32)
    char result[MAX_PATH];
    return std::string(result, GetModuleFileNameA(nullptr, result, MAX_PATH));
#else
    return get_hostname();
#endif
  }

  static std::string get_hostname() {
    // Stays terminated whatever happens to it
    char hostname[256] = {};
    gethostname(hostname, sizeof(hostname) - 1);
    return hostname;
  }

  static std::string get_platform() {
#ifdef _WIN32
    return "win32";
#elif _WIN64
    return "win64";
#elif __APPLE__ || __MACH__
    return "darwin";
#elif __linux__
    return "linux";
#elif __FreeBSD__
    return "freebsd";
#elif __unix || __unix__
    return "unix";
#else
    return "other";
#endif
  }

  static std::string generate_process_id() {
    // Some compilers have a random_device that always says the same
    std::random_device device;
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const auto ticks = static_cast<std::uint64_t>(now.count());
    const auto place = reinterpret_cast<std::uintptr_t>(&device);
    std::seed_seq seed{
        static_cast<std::uint32_t>(device()), static_cast<std::uint32_t>(ticks),
        static_cast<std::uint32_t>(ticks >> 32),
        static_cast<std::uint32_t>(place),
        static_cast<std::uint32_t>(std::hash<std::string>{}(get_hostname()))};
    std::mt19937 engine(seed);
    const std::string letters =
        "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    std::uniform_int_distribution<std::size_t> pick(0, letters.size() - 1);
    std::string id;
    while (id.size() < 8) id += letters[pick(engine)];
    return id;
  }

  std::string generate_client_id() {
    const std::string h = _domain + _agent;
    return "va3" + std::to_string(std::hash<std::string>{}(h)).substr(0, 20);
  }

  std::vector<std::string> generate_topics() const {
    std::vector<std::string> topics;
    // What clients ask about subscriptions on any class, whether it exists or
    // not (protocol, AG-2)
    for (const auto& function :
         {"__unsubscribe__", "__registrations__", "__end__", "__present__"}) {
      topics.push_back(_domain + "/" + _agent + "/+/__static__/" + function);
    }
    // Register all static functions
    const auto& classes = LocalFactory::get_classes();
    for (const auto& klass : classes) {
      const auto& functions = LocalFactory::get_static_functions(klass);
      std::set<std::string> no_dups;
      for (const auto& func : functions) {
        const std::string func_base = VrpcAgent::remove_signature(func);
        if (no_dups.find(func_base) != no_dups.end()) {
          continue;
        }
        no_dups.insert(func_base);
        const std::string topic(_domain + "/" + _agent + "/" + klass +
                                "/__static__/" + func_base);
        topics.push_back(topic);
        _VRPC_DEBUG << "Preparing to have topic: " << topic << std::endl;
      }
    }
    return topics;
  }

  static std::string remove_signature(const std::string& function) {
    const size_t pos = function.find_first_of("-");
    return pos == std::string::npos ? function : function.substr(0, pos);
  }

  // Clients would list forever what an earlier version of this program offered
  // and this one does not (protocol, AG-12)
  void clear_class_infos(const std::string& klass) {
    const auto classes = LocalFactory::get_classes();
    if (std::count(classes.begin(), classes.end(), klass) > 0) return;
    const std::string topic = _domain + "/" + _agent + "/" + klass;
    send_retained(topic + "/__classInfo__", "");
    send_retained(topic + "/__classInfoConcise__", "");
  }

  void publish_class_infos(const std::string& klass) {
    publish_class_info(klass);
    publish_class_info_concise(klass);
  }

  void publish_class_info(const std::string& klass) {
    json j;
    j["className"] = klass;
    j["instances"] = LocalFactory::get_instances(klass);
    j["memberFunctions"] = LocalFactory::get_member_functions(klass);
    j["staticFunctions"] = LocalFactory::get_static_functions(klass);
    j["meta"] = LocalFactory::get_meta_data(klass);
    j["v"] = VRPC_PROTOCOL_VERSION;
    std::string t(_domain + "/" + _agent + "/" + klass + "/__classInfo__");
    send_retained(t, j.dump());
  }

  void publish_class_info_concise(const std::string& klass) {
    json j;
    j["className"] = klass;
    j["instances"] = LocalFactory::get_instances(klass);
    j["memberFunctions"] = LocalFactory::get_member_functions(klass);
    j["staticFunctions"] = LocalFactory::get_static_functions(klass);
    j["v"] = VRPC_PROTOCOL_VERSION;
    std::string t(_domain + "/" + _agent + "/" + klass +
                  "/__classInfoConcise__");
    send_retained(t, j.dump());
  }

  static std::vector<std::string> tokenize(const std::string& input,
                                           char const* delimiters) {
    std::vector<std::string> output;
    std::bitset<255> delims;
    while (*delimiters) {
      unsigned char code = *delimiters++;
      delims[code] = true;
    }
    std::string::const_iterator beg;
    bool in_token = false;
    for (std::string::const_iterator it = input.begin(), end = input.end();
         it != end; ++it) {
      if (delims[*it & 0xff]) {
        if (in_token) {
          output.push_back(std::string(beg, it));
          in_token = false;
        }
      } else if (!in_token) {
        beg = it;
        in_token = true;
      }
    }
    if (in_token) {
      output.push_back(std::string(beg, input.end()));
    }
    return output;
  }

  // All of an instance's functions, also those it does not have: their callers
  // get an error instead of waiting in vain (protocol, AG-2 and CALL-2)
  std::string get_topic(const LocalFactory::InstanceInfo& instance) const {
    return _domain + "/" + _agent + "/" + instance.class_name + "/" +
           instance.name + "/+";
  }

  static std::string get_parent(const std::string& topic) {
    return topic.substr(0, topic.rfind('/'));
  }

  static std::string get_presence_topic(const std::string& connection) {
    return connection + "/__clientInfo__";
  }
};
}  // namespace vrpc

#endif  // VRPC_AGENT_HPP
