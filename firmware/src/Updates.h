// The device's own updates: signed releases on GitHub (Manifest.h). Only a file whose signature is right, for
// this board and newer than what runs, goes into the other app slot; its SHA-256 is checked on the way.
// Anything wrong, and the version that runs stays.
#pragma once
#include "Manifest.h"

namespace updates {

enum class Is { Unknown, Ours, Newer, Forged };
struct Latest {
  Is is = Is::Unknown;   // it could not be read
  Manifest release;
};
/** What the newest release is, compared to what runs here. Both need the wifi, and take everything else down
 *  for it (network::Alone). */
Latest latest();

enum class Failed { Broken, Forged, Stopped };
/** Restarts with it, so it only comes back when that failed. [quietly]: any button stops it. */
Failed install(const Manifest& release, bool quietly);

/** Installs a newer version by itself: looked for once a day, and after a start. Never while somebody is at the
 *  buttons or the robot is owed something; a press stops it. True: that was on the screen. */
bool tick();

}  // namespace updates
