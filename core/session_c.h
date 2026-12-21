/* A session with one manure robot: moving its bytes. The commands are in clean_c.h. This stands next
 * to agrigate.h until a manure robot is a source of the farm like every other.
 *
 *   s = session_open("<driver>", pin)
 *   ...the host opens the link (session_drivers_json) and then, all the time:
 *        session_wait(s, 250)
 *        while ((n = session_outgoing(s, buf, size)) > 0) write buf[0..n), each as one write
 *      on bytes from the robot:   session_incoming(s, data, len)
 *      the link dropped:          session_link_down(s)
 *   ...commands and what they give: clean_c.h; how the last one went: session_result...
 *   session_close(s); close the link
 *
 * A session keeps its own time on a thread of its own: every call may come from any thread. */
#ifndef SESSION_C_H
#define SESSION_C_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define SESSION_API __declspec(dllexport)
#else
#define SESSION_API __attribute__((visibility("default"))) __attribute__((used))
#endif

typedef struct session session;

/* results */
enum {
  SESSION_OK = 0,
  SESSION_UNREACHABLE = 1,
  SESSION_LOGIN_REJECTED = 2, /* wrong PIN */
  SESSION_UNEXPECTED = 3,     /* the robot did not do what the driver expects (session_last_error) */
  SESSION_IN_PROGRESS = 100,
};

/* The drivers for manure robots: a JSON array of
 *   {"id", "name" (the make), "links": how it is reached, the preferred first (the messages are the
 *    same over each):
 *      {"kind": "ble-serial", "service", "rx", "tx" (UUIDs), "addressPrefix"}: write to rx
 *        without response, notifications from tx; the robots' addresses start with
 *        addressPrefix (lower case)
 *      {"kind": "bt-serial", "service" (the RFCOMM service's UUID), "addressPrefix"}: classic
 *        Bluetooth}
 * Copies into buf (NUL-terminated, cut to size) and returns the full length, as every *_json does. */
SESSION_API int32_t session_drivers_json(char* buf, int32_t size);

/* NULL for a driver not in this build. */
SESSION_API session* session_open(const char* driver, const char* pin);
SESSION_API void session_close(session* s);

/* The next bytes to write: their length, 0 when there are none. They are taken off the queue once they fit in buf. */
SESSION_API int32_t session_outgoing(session* s, uint8_t* buf, int32_t size);
SESSION_API void session_incoming(session* s, const uint8_t* data, int32_t len);
/* The link dropped. What runs ends soon; open a new session on a new link. */
SESSION_API void session_link_down(session* s);
/* Returns when the session has something new for the host since the last wait (bytes to write, a command
 * done, a step, another status), or after ms. */
SESSION_API void session_wait(session* s, int32_t ms);

/* How the last command went. */
SESSION_API int32_t session_result(session* s);
/* What went wrong (clean_set_language); "" when it went well. */
SESSION_API int32_t session_last_error(session* s, char* buf, int32_t size);

#ifdef __cplusplus
}
#endif
#endif
