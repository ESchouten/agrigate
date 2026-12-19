/* A session with one source on the farm: the farm's management server, a robot, a feeding
 * station. What a source knows and does goes through the contracts on top of this header
 * (milk_c.h, cow_c.h, identity_c.h, clean_c.h): the same calls and the same JSON whatever the
 * source is and however it is reached.
 *
 * This header is the other side: how a host keeps a session going. The driver (drivers/<name>/)
 * decides what to say and understands the answers; moving the bytes is the host's job. So the
 * same driver runs in the apps, in Python and on a microcontroller. No callbacks, and one call
 * at a time per session (but for a serial link, below).
 *
 *   s = session_open("<driver>", "192.168.1.10", user, password)
 *   session_tick(s, now_ms)             the time, before every read
 *   milk_read(s)                        (or another contract's read)
 *   ...the link's exchange, below...
 *   session_result(s) == SESSION_OK  ->  milk_json(s, buf, size)
 *   session_close(s)
 *
 * The exchange, by the driver's link (session_drivers_json):
 *   "http"  after a read, until there is no request left:
 *             while (session_request_json(s, buf, size) > 0) {   {"method","url","headers":{..},"body"}
 *               ...send that request...
 *               session_response(s, status, body, len)            status 0: no answer
 *             }
 *           The session logs in by itself, keeps its login for the next read and logs in again
 *           when the server no longer takes it.
 *           A server may also tell by itself, over a WebSocket next to these requests (the link
 *           has "stream": true). A host that wants that, all the time once a read has logged in:
 *             session_stream_json(s, buf, size) > 0             {"url","headers"}: open that WebSocket
 *             every ~100 ms:  session_tick(s, now_ms)
 *                             while ((n = session_outgoing(s, buf, size)) > 0) send buf[0..n) as one text message
 *             on a text message:  session_incoming(s, data, len, now_ms)
 *             it did not open, dropped, or was silent for 40 s:  session_link_down(s), and later again
 *           While it tells, a read of what it tells asks nothing; without it the read asks as ever.
 *           So a host may leave it out.
 *   "udp"   the source tells by itself. One UDP socket per session, and all the time:
 *             every ~100 ms:  session_tick(s, now_ms)
 *                             while ((n = session_outgoing(s, buf, size)) > 0) send buf[0..n) to address:port
 *             on a datagram from the address:  session_incoming(s, data, len, now_ms)
 *           A read then asks nothing: it is done at once. Before closing: session_stop(s) and
 *           send what session_outgoing gives. What a driver sends is no more than the source
 *           needs to keep telling (a registration), never a command.
 *   "usbpcap"   the source is read along on the computer it runs on (Windows), from that
 *           computer's USB traffic as USBPcap captures it. Per USB root hub
 *           "USBPcapCMD -d <hub> -A -b 4096 -o -" writes a pcap stream (its smallest buffer, or a
 *           cow waits in it until it is full): of the hub the address starts with
 *           ("\\.\USBPcap1"; a ':' and a number after it are the driver's), or of every hub
 *           ("USBPcapCMD --extcap-interfaces" lists them) when it names none. The host hands in
 *           each packet as USBPcap made it, without pcap's 16 bytes before it:
 *             session_incoming(s, packet, len, now_ms)
 *           Nothing goes the other way. A read then asks nothing: it is done at once. A capture
 *           that stops (no administrator, the hub gone) is started again by the host.
 *   "file"  the source is a file that a program on this computer keeps (the link's "file" says
 *           where on a drive): the address, a folder that holds it, or without an address the
 *           drive it is found on. After a read the host hands in all of it:
 *             session_incoming(s, content, len, now_ms)
 *           The program may have it open, so a host does not open the file itself but a snapshot
 *           copy of it (Windows: "esentutl /y /vss <file> /d <copy>", as an administrator).
 *           Nothing is ever written.
 *   "ble-serial", "bt-serial"   a stream of bytes both ways over Bluetooth, to a robot that is
 *           spoken with key by key. The host opens the link (the link's details, below) and then
 *           writes what session_outgoing gives, each as one write, and hands in what arrives:
 *             all the time:           session_wait(s, 250)
 *                                     while ((n = session_outgoing(s, buf, size)) > 0) write buf[0..n)
 *             on bytes from the robot:  session_incoming(s, data, len, now_ms)
 *             the link dropped:       session_link_down(s)
 *           Such a session keeps its own time on a thread of its own, so these calls and a
 *           contract's may come from different threads, and session_wait is how a host waits
 *           for it without asking again and again.
 * now_ms: milliseconds since 1970-01-01 UTC; the times in the JSON are the same. */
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
  SESSION_UNREACHABLE = 1,    /* a request got no answer; a source that tells by itself was silent for 10 s */
  SESSION_LOGIN_REJECTED = 2, /* wrong user name or password */
  SESSION_UNEXPECTED = 3,     /* an answer the driver does not understand (session_last_error) */
  SESSION_UNSUPPORTED = 4,    /* this driver does not serve that contract */
  SESSION_IN_PROGRESS = 100,  /* requests are still open */
};

/* The drivers in this build: a JSON array of
 *   {"id", "name" (what the source is), "contracts": ["milk", "cow", "identity", "clean"],
 *    "setup": whether its server wants a user of Agrigate's own, made with session_setup,
 *    "links": [...]}   how it is reached, the preferred first (the messages are the same over each):
 *      {"kind": "http", "scheme": "http", "port": 80} (and "stream": true, above) or {"kind": "udp", "port": 6000}:
 *        scheme and port are the defaults for an address without them
 *      {"kind": "usbpcap"}, {"kind": "file", "file": "Folder\\Name.dat"}: on the computer the source runs on
 *      {"kind": "ble-serial", "service", "rx", "tx" (UUIDs), "addressPrefix"}: write to rx
 *        without response, notifications from tx; the robots' addresses start with
 *        addressPrefix (lower case, "" = any)
 *      {"kind": "bt-serial", "service" (the RFCOMM service's UUID), "addressPrefix"}: classic
 *        Bluetooth
 * A host implements each kind once and uses the kinds it can. Copies into buf (NUL-terminated,
 * cut to size) and returns the full length, as every *_json call does. */
SESSION_API int32_t session_drivers_json(char* buf, int32_t size);

/* address: "host", "host:port" or (http) a whole "http://host:port". user and password: for a
 * source that wants a login, else "". NULL for a driver not in this build. */
SESSION_API session* session_open(const char* driver, const char* address, const char* user, const char* password);
SESSION_API void session_close(session* s);

/* The time, and for a link that listens: let the driver keep going what it needs (a
 * registration it renews). */
SESSION_API void session_tick(session* s, int64_t now_ms);

/* "http": the next request to send, 0 when there is none (the read is done: see session_result). */
SESSION_API int32_t session_request_json(session* s, char* buf, int32_t size);
/* The answer to that request. */
SESSION_API void session_response(session* s, int32_t status, const char* body, int32_t len);

/* "http" with "stream": the WebSocket to open now, {"url","headers"}; 0 when there is none, or no
 * login yet. What session_outgoing gives from here on is for that new connection. */
SESSION_API int32_t session_stream_json(session* s, char* buf, int32_t size);

/* "udp", serial, a stream: the next datagram (or bytes, or text message) to send to the source: its
 * length, 0 when there is none. It is taken off the queue once it fits in buf. */
SESSION_API int32_t session_outgoing(session* s, uint8_t* buf, int32_t size);
/* A datagram that came from the source's address; bytes that came over a serial link; a stream's
 * text message; a captured USB packet; a file's content. */
SESSION_API void session_incoming(session* s, const uint8_t* data, int32_t len, int64_t now_ms);
/* Serial: the link dropped. What runs ends soon; open a new session on a new link. A stream: it is
 * not there (any more); the session stays. */
SESSION_API void session_link_down(session* s);
/* Serial: returns when the session has something new for the host since the last wait (bytes
 * to write, a command done, a step, another status), or after ms. At once on other links. */
SESSION_API void session_wait(session* s, int32_t ms);
/* Leave: session_outgoing then gives the goodbye (if the driver has one). */
SESSION_API void session_stop(session* s);

/* "http", a driver with "setup" (session_drivers_json): make the server's own user for Agrigate,
 * [user] with [password], logged in as the session's user, who has to be allowed to make users
 * (the farm's administrator). Then open sessions with that user. The one call that writes to a
 * source, once, when it is set up; running it again sets the password again. Returns SESSION_OK
 * (started: now the link's exchange) or SESSION_UNSUPPORTED. */
SESSION_API int32_t session_setup(session* s, const char* user, const char* password);

/* How the last read or command went. */
SESSION_API int32_t session_result(session* s);
/* What went wrong, in English (a robot: clean_set_language); also what a read that ended
 * SESSION_OK had to leave out. */
SESSION_API int32_t session_last_error(session* s, char* buf, int32_t size);

#ifdef __cplusplus
}
#endif
#endif
