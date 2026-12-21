/* Agrigate: the machines and animals of a farm behind one API, whatever make a machine is and
 * however it is reached.
 *
 * Two sides:
 *   the consumer   calls the API (api/openapi.yaml): agrigate_call(farm, "GET", "/api/machines", ...).
 *                  An HTTP server only passes its requests on, so the API is the same over the
 *                  network and inside a program.
 *   the host       carries the bytes: for every source a loop that asks what there is to do
 *                  (agrigate_next) and does it. When to read, to retry, to log in again and what
 *                  the answers mean is all decided in here.
 *
 *   char* error;
 *   agrigate_farm* farm = agrigate_open("{\"sources\":[{\"driver\":\"t4c\",\"address\":\"10.4.1.1\",\"password\":\"...\"}]}", &error);
 *   for each source, on a thread of its own:
 *     for (;;) {
 *       char* task = agrigate_next(farm, source, now_ms, 250);      NULL: nothing to do now
 *       ...do it (below); it ends at {"do":"end"}...
 *       agrigate_free(task);
 *     }
 *   char* machines = agrigate_call(farm, "GET", "/api/machines", "", &status);
 *   agrigate_stop(farm); ...the loops end...; agrigate_close(farm);
 *
 * Every call may come from any thread. Text is UTF-8; what a call returns is the caller's, to give
 * back with agrigate_free. now_ms: milliseconds since 1970-01-01 UTC.
 *
 * What there is to do, as JSON:
 *   {"do":"request","method","url","headers":{..},"body","timeoutMs"}
 *       an HTTP request, the headers exactly as written. Then agrigate_answer: the status and the
 *       body, or status 0 and why there is no answer. The loop goes on meanwhile: do a request on
 *       another thread when the source also has a line.
 *   {"do":"file","address","file"}
 *       read a file on this computer: the address is the file or its folder; without one it is
 *       "file" ("Folder\\Name.dat") on one of the drives. A program may have it open, so read a
 *       snapshot copy where that takes one (Windows: "esentutl /y /vss <file> /d <copy>", as an
 *       administrator). Then agrigate_answer: status 200 and the content, or 0 and why not.
 *   {"do":"open","line":{"kind",..}}
 *       open a line to the source, which stays open: then agrigate_opened, agrigate_received for
 *       everything that arrives, and agrigate_closed when it did not open or is gone. "open" comes
 *       again by itself after a while. The kinds:
 *         {"kind":"websocket","url","headers"}   a message each way is one text message
 *         {"kind":"udp","host","port"}           a message is a datagram, only from that host
 *         {"kind":"usbpcap","hub"}               this computer's USB traffic (Windows, USBPcap):
 *             per root hub (the one given, or every one there is) "USBPcapCMD -d <hub> -A -s 256
 *             -b 4096 -o -"; a message is a packet of that pcap stream without pcap's 16 bytes
 *             before it. A hub's capture may stop while others go on: say so with agrigate_closed;
 *             the "open" that follows is for those that do not run.
 *   {"do":"send","text"} or {"do":"send","hex"}   send this on the line
 *   {"do":"close"}                                close the line (no agrigate_closed needed)
 *   {"do":"end"}                                  agrigate_stop was called: the loop is over
 */
#ifndef AGRIGATE_H
#define AGRIGATE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define AGRIGATE_API __declspec(dllexport)
#else
#define AGRIGATE_API __attribute__((visibility("default"))) __attribute__((used))
#endif

typedef struct agrigate_farm agrigate_farm;

/* settings, JSON:
 *   {"name": the farm's, "version": the program's (both for GET /api, may be left out),
 *    "refreshSeconds": how often a source is asked again for what it does not tell by itself
 *        (default 300, at least 30; which animal is where: every 10 s),
 *    "sources": [{"driver", "address", "user", "password",      see GET /api/drivers
 *        "name": of the machine at this address, or of this source,
 *        "read": only these of what the driver reads: "machines", "animals", "presence" (which
 *            animal is where)}]}
 * NULL when they are not right; *error (may be NULL) then says why. */
AGRIGATE_API agrigate_farm* agrigate_open(const char* settings, char** error);
/* Everything ends: open calls return, and every source's loop gets its goodbye to send, then "end". */
AGRIGATE_API void agrigate_stop(agrigate_farm* farm);
/* After the loops ended. */
AGRIGATE_API void agrigate_close(agrigate_farm* farm);
AGRIGATE_API void agrigate_free(char* text);

/* The API: path with its query ("/api/events?after=12&wait=30"), body "" or JSON. Returns the
 * answer's JSON and its HTTP status. With wait= it takes as long as that. */
AGRIGATE_API char* agrigate_call(agrigate_farm* farm, const char* method, const char* path, const char* body, int32_t* status);

/* The host's side, for source 0, 1, .. in the order of the settings. agrigate_next returns when
 * there is something to do, or NULL after wait_ms. */
AGRIGATE_API char* agrigate_next(agrigate_farm* farm, int32_t source, int64_t now_ms, int32_t wait_ms);
AGRIGATE_API void agrigate_answer(agrigate_farm* farm, int32_t source, int64_t now_ms, int32_t status, const uint8_t* body, int32_t size);
AGRIGATE_API void agrigate_opened(agrigate_farm* farm, int32_t source, int64_t now_ms);
AGRIGATE_API void agrigate_received(agrigate_farm* farm, int32_t source, int64_t now_ms, const uint8_t* data, int32_t size);
AGRIGATE_API void agrigate_closed(agrigate_farm* farm, int32_t source, int64_t now_ms, const char* why);

#ifdef __cplusplus
}
#endif
#endif
