// All words on the screen, in Dutch and English. It follows the robot's own display: a robot set to
// English gives English buttons, and one in another language too.
// To add a language: one more Texts below, and pick it in textsFor().
#pragma once
#include <cstring>

struct Texts {
  const char* code;
  // home: the robot as last seen, read every 15 minutes (printf formats: %d)
  const char *drives, *route, *anyButton, *waitsForYou, *answerIt, *notReadYet, *readEvery, *scheduleOn, *scheduleOff, *drivesNotByItself, *nextRide, *inMinutes, *inHours,
      *reading, *justNow, *minAgo, *hourAgo;
  // what holding a button does there
  const char *holdWord, *planning, *byHand, *settings;
  // what came of a command, on home; "started in" is followed by "0.8 s"
  const char *startedIn, *doneIn, *routeContinues, *routeCancelled, *cancelled, *manualDone, *drivesNoMore, *failed;
  // its steps
  const char *connecting, *checkingPin, *syncing, *readingStatus, *switchingPlanning, *planningOffForNow, *openingRouteMenu, *finishing, *safetyYes,
      *choosingRoute, *pressingStart, *answeringQuestion, *stopping, *cancelling, *cancelWord;
  // after a stop the robot asks "route afmaken?": a person answers it on the buttons
  const char *finishRoute, *finishRouteWhy, *yesWord, *yesComes, *laterWord, *laterComes, *noWord, *noComes;
  // what went wrong, and what to do about it
  const char *noLink, *noLinkWhy, *stopItThere, *robotBusy, *unexpected, *unsure, *checkPlanning, *pinRefused, *pinRefusedWhy;
  // driving by hand, and onto the charger
  const char *manual, *motorFirst, *holdToDrive, *drivesForward, *drivesBackward, *letGo, *done, *drive, *motorL, *motorR, *direction, *forward,
      *backward, *on, *off, *charger, *chargerWord, *chargerIs, *chargerSide, *left, *right, *startWord, *pleaseWait;
  // settings; what went wrong there has a second line, on what to do about it
  const char *settingsTitle, *robotRow, *pinRow, *wifiRow, *linkRow, *versionRow, *notSet, *next, *choose, *back;
  // the PIN
  const char *digit, *pinRejected, *enterPin, *newPin;
  // which robot
  const char *searching, *noneFound, *strongest, *robotSaved;
  // the wifi: a network and its password, or WPS; and the app that finds the buttons there (ApiServer.h)
  const char *scanningWifi, *wpsRow, *passwordFor, *spaceWord, *wifiConnecting, *wifiSaved, *wifiFailed, *wpsPress, *wpsFailed, *stopWord, *linkApp,
      *apiOffline, *apiNoRoom;
  // the buttons' own updates (signed releases)
  const char *noWifi, *checkingUpdate, *upToDate, *newVersion, *versionNow, *install, *downloading, *noUpdateInfo, *updateFailed, *notTrusted, *restarting,
      *autoUpdating, *updatedTo;
};

inline constexpr Texts kNl = {
    "nl",
    "Rijdt", "Route", "een van de drie knoppen", "De robot wacht op antwoord", "Antwoord geven", "Nog niet gelezen", "Leest de robot elk kwartier",
    "Tijdpad aan", "Tijdpad uit", "Rijdt niet vanzelf", "Volgende rit", "over %d min", "over %d uur", "leest de robot", "zojuist", "%d min geleden", "%d uur geleden",
    "Houd vast", "Tijdpad", "Besturen", "Instellen",
    "gestart in", "Klaar in", "Route gaat verder", "Route afgebroken", "Geannuleerd", "Handbediening uit", "Rijdt niet meer", "mislukt",
    "Verbinden", "Pincode controleren", "Synchroniseren met de robot", "Status lezen", "Tijdpad omzetten", "Tijdpad tijdelijk uitzetten",
    "Routemenu openen", "Afronden", "Veiligheidsvraag: Ja", "Route kiezen", "Start indrukken", "Tijdpadvraag beantwoorden", "Stoppen", "Annuleren...",
    "Annuleren",
    "Route afmaken?", "De robot staat stil en wacht.\nBij nee blijft het tijdpad uit.", "Ja", "rijdt verder", "Later", "vraag blijft", "Nee", "route stopt",
    "Geen verbinding met de robot", "Hij is buiten bereik, of een ander apparaat is met hem verbonden.", "Stop hem met de knop op de robot zelf.",
    "De robot is bezig", "Het ging anders dan verwacht", "Gestart, maar niet bevestigd", "Kijk even bij de robot en controleer het tijdpad.",
    "Pincode geweigerd", "Kies een andere bij Instellen, Pincode.",
    "Handbediening", "Zet eerst een motor aan", "Houd de middelste knop vast om te rijden", "Rijdt vooruit", "Rijdt achteruit", "Loslaten om te stoppen",
    "Klaar", "Rijden", "motor links", "motor rechts", "richting", "Vooruit", "Achteruit", "Aan", "Uit", "Naar de lader", "Lader", "lader",
    "Kies de kant waar hij staat", "Links", "Rechts", "Start", "Even geduld...",
    "Instellingen", "Robot", "Pincode", "Wifi", "App koppelen", "Versie", "niet ingesteld", "Volgende", "Kiezen", "Terug",
    "cijfer", "Geweigerd. Probeer opnieuw:", "Pincode van de robot:", "Nieuwe pincode:",
    "Robots zoeken...", "Geen robot gevonden\nIs een andere app nog met hem verbonden?", "De sterkste", "Robot opgeslagen",
    "Wifi-netwerken zoeken...", "WPS-knop van de router", "Wachtwoord voor", "spatie", "Verbinden met wifi...", "Verbonden met",
    "Wifi lukt niet\nKlopt het wachtwoord?", "Druk binnen 2 minuten op de WPS-knop van je router.", "WPS lukt niet\nKies je netwerk en typ het wachtwoord.",
    "Stoppen", "Scan dit met je telefoon", "Nog geen wifi\nDe app koppelen kan zodra de wifi verbonden is.", "Te weinig geheugen\nNaast deze oudere robot past de verbinding met de app niet.",
    "Nog geen wifi\nStel die eerst in.", "Kijken of er een update is...", "Je hebt de nieuwste versie.", "Nieuwe versie", "Nu:", "Installeren",
    "Downloaden...", "Geen antwoord\nDe updates zijn nu niet te bereiken. Probeer het later nog eens.", "Update mislukt\nDe huidige versie blijft staan.",
    "Update niet vertrouwd\nDe handtekening klopt niet. Er is niets veranderd.", "Klaar. De knop start opnieuw.",
    "wordt geïnstalleerd", "Bijgewerkt naar versie",
};

inline constexpr Texts kEn = {
    "en",
    "Driving", "Route", "any of the three buttons", "The robot waits for an answer", "Give an answer", "Not read yet", "Reads the robot every 15 min",
    "Schedule on", "Schedule off", "Does not drive by itself", "Next run", "in %d min", "in %d hours", "reading the robot", "just now", "%d min ago", "%d h ago",
    "Hold", "Schedule", "Manual", "Settings",
    "started in", "Done in", "Route continues", "Route cancelled", "Cancelled", "Manual control off", "Drives no more", "failed",
    "Connecting", "Checking the PIN", "Syncing with the robot", "Reading its status", "Switching the schedule", "Pausing the schedule",
    "Opening the route menu", "Finishing", "Safety question: Yes", "Choosing the route", "Pressing Start", "Answering the schedule question", "Stopping",
    "Cancelling...", "Cancel",
    "Finish the route?", "The robot stands still and waits.\nIf no, the schedule stays off.", "Yes", "drives on", "Later", "still asks", "No", "route ends",
    "No connection to the robot", "It is out of reach, or another device is connected to it.", "Stop it with the button on the robot itself.",
    "The robot is busy", "Something went differently", "Started, but not confirmed", "Please check the robot and its schedule.",
    "PIN rejected", "Choose another one in Settings, PIN.",
    "Manual control", "Switch a motor on first", "Hold the middle button to drive", "Drives forward", "Drives back", "Let go to stop",
    "Done", "Drive", "left motor", "right motor", "direction", "Forward", "Backward", "On", "Off", "To the charger", "Charger", "charger",
    "Choose the side it is on", "Left", "Right", "Start", "Please wait...",
    "Settings", "Robot", "PIN", "Wi-Fi", "Link the app", "Version", "not set", "Next", "Choose", "Back",
    "digit", "Rejected. Try again:", "The robot's PIN:", "New PIN:",
    "Searching for robots...", "No robot found\nIs another app still connected to it?", "The strongest", "Robot saved",
    "Searching for Wi-Fi networks...", "The router's WPS button", "Password for", "space", "Connecting to Wi-Fi...", "Connected to",
    "Wi-Fi failed\nIs the password right?", "Press the WPS button on your router within 2 minutes.", "WPS failed\nChoose your network and type the password.",
    "Stop", "Scan this with your phone", "No Wi-Fi yet\nThe app can be linked once the Wi-Fi is connected.", "Too little memory\nThe link with the app does not fit next to this older robot.",
    "No Wi-Fi yet\nSet that up first.", "Checking for an update...", "You have the latest version.", "New version", "Now:", "Install",
    "Downloading...", "No answer\nThe updates cannot be reached right now. Please try again later.", "Update failed\nThe current version stays.",
    "Update not trusted\nThe signature does not match. Nothing changed.", "Done. The button restarts.",
    "is being installed", "Updated to version",
};

static_assert(kNl.updatedTo && kEn.updatedTo, "a text is missing");

// "nl" -> Dutch, anything else -> English.
inline const Texts& textsFor(const char* code) {
  return code && std::strcmp(code, "nl") == 0 ? kNl : kEn;
}
