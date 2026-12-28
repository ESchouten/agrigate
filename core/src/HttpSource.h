// A server that is asked over HTTP: the farm's management server. The driver asks with get() and
// post(); each answer goes to the question's own function, which may ask for more. The read is done
// when there is nothing left to ask. The login is kept for the next read, and done again when the
// server no longer takes it. A server may also tell some of it by itself on a WebSocket next to its
// requests: Source::line().
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <string>

#include "Source.h"

namespace agrigate {

/** The server at [address] ("192.168.1.10", "http://farm:81/t4c/"): scheme://host:port, and what stands before every
 *  path. [port]: for an address without one. */
std::string serverAt(const std::string& address, int port);

class HttpSource : public Source {
 public:
  HttpSource(const Driver& driver, const Settings& settings);

 protected:
  using Answer = std::function<void(const Json&)>;

  /** Asks for a login and sets [headers] from the answer, or fails with LoginRejected. Without anything
   *  to ask (a key the user gave) it sets them itself. */
  virtual void login() = 0;
  virtual void readMachines() {}
  virtual void readAnimals() {}
  virtual void readPresence() {}
  /** Makes the server's user for Agrigate, logged in as one who may: the one thing that ever writes to
   *  a source, once, when it is asked for. */
  virtual void setup(const std::string& /*user*/, const std::string& /*password*/) {}

  /** [optional]: an answer that is not there (an error status, no JSON) is left out and noted instead
   *  of failing the read. [hint]: what the user may do about one that is not there. */
  void get(const std::string& path, Answer then, bool optional = false, const char* hint = "") { ask({"GET", path, "", std::move(then), optional, hint}); }
  /** For what only some of a server's users may read: the [hint] for when this one may not (HTTP 403).
   *  [path] is then left out and noted as an [optional] one is; any other error still fails the read.
   *  nullptr: so does this one. */
  virtual const char* forbidden(const std::string& /*path*/) const { return nullptr; }
  /** A write's answer may be empty: null. */
  void post(const std::string& path, const Json& body, Answer then) { ask({"POST", path, body.dump(), std::move(then), false, ""}); }

  /** [text] as a part of an address, but for what is in [keep]. */
  static std::string escape(const std::string& text, const char* keep = "");

  /** Sent with every request: the login, set by the driver. */
  std::map<std::string, std::string> headers;
  /** One request to this server, as the host does it: for aside(). */
  Json request(const std::string& method, const std::string& path, const std::string& body, int timeoutMs) const;
  /** The WebSocket at [path] of this server, for line(). */
  Json webSocket(const char* path) const;

 private:
  struct Request { std::string method, path, body; Answer then; bool optional; const char* hint; };
  void ask(Request r) { queue_.push_back(std::move(r)); }
  void start(What w) override;
  void startSetup(const std::string& user, const std::string& password) override;
  Json question() override;
  void answered(int status, const std::string& body) override;
  void begin();
  void proceed();
  Json headersJson() const;

  const std::string base_;   // serverAt()
  std::deque<Request> queue_;
  std::function<void()> read_;   // the read that runs, again after a new login
  std::string leftOut_;
  bool loggingIn_ = false, in_ = false, retried_ = false;
};

}  // namespace agrigate
