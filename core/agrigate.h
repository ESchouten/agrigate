/* Agrigate: the machines and animals of a farm behind one API, whatever make a machine is and
 * however it is reached.
 *
 * Two sides:
 *   the consumer   calls the API (api/openapi.yaml): agrigate_call(farm, "GET", "/api/machines", ...),
 *                  agrigate_call(farm, "POST", "/api/machines/Barn/routes/A/start", ...).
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
 *   {"do":"request","id","method","url","headers":{..},"body","timeoutMs"}
 *       an HTTP request, the headers exactly as written. Then agrigate_answer: its id (0 when it has
 *       none), the status and the body, or status 0 and why there is no answer. The loop goes on
 *       meanwhile: do it on another thread, as more of them may be under way. A redirect is not followed
 *       when it has "whole": true, and the body is then JSON: {"location": that header or "", "cookies":
 *       ["a=1; Path=/", ..] (each Set-Cookie), "body": the text}. "secret": true: not for a recording.
 *   {"do":"file","address","file"}
 *       read a file on this computer: the address is the file or its folder; without one it is
 *       "file" ("Folder\\Name.dat") on one of the drives. A program may have it open, so read a
 *       snapshot copy where that takes one (Windows: "esentutl /y /vss <file> /d <copy>", as an
 *       administrator). Then agrigate_answer: id 0, status 200 and the content, or 0 and why not.
 *   {"do":"open","line":{"kind",..}}
 *       open a line to the source, which stays open: then agrigate_opened, agrigate_received for
 *       everything that arrives, and agrigate_closed when it did not open or is gone. "open" comes
 *       again by itself after a while. After a "close", and an "open" that followed it, nothing of the
 *       line before may come in any more. The kinds:
 *         {"kind":"bluetooth","address","prefix","ble":{"service","rx","tx"},"classic":{"service"}}
 *             a serial line: over Bluetooth LE bytes are written to "rx" (without a response) and come as
 *             notifications of "tx"; or a classic serial port, for what has no LE. Without an address (null)
 *             any machine in reach whose address starts with "prefix", or that has the service: the
 *             strongest; better the one that was there the time before.
 *         {"kind":"websocket","url","headers"}   a message each way is one text message
 *         {"kind":"udp","host","port"}           a message is a datagram, only from that host
 *         {"kind":"usbpcap","hub"}               this computer's USB traffic (Windows, USBPcap):
 *             per root hub (the one given, or every one there is) "USBPcapCMD -d <hub> -A -s 256
 *             -b 4096 -o -"; a message is a packet of that pcap stream without pcap's 16 bytes
 *             before it. A hub's capture may stop while others go on: say so with agrigate_closed;
 *             the "open" that follows is for those that do not run.
 *   {"do":"send","text"} or {"do":"send","hex"}   send this on the line
 *   {"do":"close"}                                close the line (no agrigate_closed needed)
 *   {"do":"keep","memory":{..}}
 *       keep this for the source until the program runs again, then give it as its "memory" in the
 *       settings. Without it all works, but a machine may take longer the next time. It comes with
 *       every change of what a machine shows: where that would wear a flash memory out, keep there only
 *       its "lasting", that seldom changes, and give {"lasting": {..}} back after a power cut.
 *   {"do":"login","login"}
 *       the source let Agrigate in with the password and gave this in its place: keep it, as the secret that a
 *       password is, and forget the password. From then on give it as its "login" in the settings, with a
 *       "password" only when there is a new one. "": forget both, they are of no use any more. (Where the
 *       password is in a file of the user's own, give it along: the login goes first.)
 *   {"do":"store","stored":{..}}
 *       store what was read, in the place of the last one, in a file of its own: it is as large as the herd.
 *       Give it back as its "stored" in the settings: the animals are then there at once, before the
 *       source is asked. Without it they come when it answers.
 *   {"do":"run","run":{..}}
 *       only for a "device": add this run to the log of its machine's runs, from which the program itself answers
 *       GET /api/machines/{machine}/runs. (Else they are among what is stored.)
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
 *    "device": true when the program is a small device, that answers GET /api/device (its log) and
 *        .../runs itself, and has no room to keep a machine's own routes (GET .../routes/steps gives them once),
 *    "language": of what is said to people, "en" (the default) or "nl",
 *    "refreshSeconds": how often a source is asked again for what it does not tell by itself
 *        (default 300, at least 30; which animal is where: every 5 s; a robot over Bluetooth: at most
 *        every 15 minutes, and every 2 while it drives); 0: only when it is asked for ("refresh" in the API),
 *    "keepEvents": how many of the last events are kept (default 1000),
 *    "keepLog": how many entries of each source's log (default 500); 0: no logs,
 *    "sources": [{"driver", "address", "user", "password",      see GET /api/drivers
 *        "id": of the source in the API (default: its driver's, with a number when there are more).
 *            Its machines have their id of it, so keep it as it is; without a '.' in it,
 *        "name": of the machine at this address (another Agrigate with one machine: of that), or of
 *            this source,
 *        "read": only these of what the driver reads: "machines", "animals", "presence" (which
 *            animal is where),
 *        "refreshSeconds": of this source,
 *        "routes": {"A": "Feed alley"}      what the farm calls a machine's routes, for those that were
 *            given no name there ("routes/A/name" in the API),
 *        "farm": {"ubn": ".."}   what its driver has to be told of the farm, if anything (GET /api/drivers),
 *        "memory", "login", "stored": what the source gave to keep the last time}],
 *    "same": {"robot-1": "t4c.101"}      machines that two sources know, by the ids they would have:
 *        the first is the second, one machine with that id}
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
AGRIGATE_API void agrigate_answer(agrigate_farm* farm, int32_t source, int64_t now_ms, int32_t id, int32_t status, const uint8_t* body, int32_t size);
AGRIGATE_API void agrigate_opened(agrigate_farm* farm, int32_t source, int64_t now_ms);
AGRIGATE_API void agrigate_received(agrigate_farm* farm, int32_t source, int64_t now_ms, const uint8_t* data, int32_t size);
AGRIGATE_API void agrigate_closed(agrigate_farm* farm, int32_t source, int64_t now_ms, const char* why);

#ifdef __cplusplus
}
#endif
#endif
