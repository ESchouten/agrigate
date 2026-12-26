// The API over wifi (api/openapi.yaml), answered by the core as in every other Agrigate; this only
// passes requests on. Of the device itself: its log and where it crashed the last time, for an app
// (/api/device) and as plain text and a file (/api/log, /api/log/live, /api/crash). Whoever asks gives the robot's PIN: "Authorization: Bearer <PIN>".
#pragma once

namespace server {
bool start();
void stop();
bool running();
/** Gives the listener of /api/log/live what is new; a few times a second. */
void live();
}  // namespace server
