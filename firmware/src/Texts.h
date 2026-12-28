// All words on the screen, in Dutch and English: as was chosen in the settings, else as the robot's own display. A
// robot set to Dutch gives Dutch buttons, one in any other language English ones.
#pragma once
#include <string>

namespace tx {

/** The language of the screen (Config): Dutch, else English. */
inline bool dutch = true;

/** A text in both, that is the one of now wherever it is used. */
struct Text {
  const char *nl, *en;
  constexpr Text(const char* nl, const char* en) : nl(nl), en(en) {}
  const char* c_str() const { return dutch ? nl : en; }
  operator std::string() const { return c_str(); }
};
inline std::string operator+(const std::string& s, const Text& t) { return s + t.c_str(); }
inline std::string operator+(const Text& t, const std::string& s) { return t.c_str() + s; }

// home: the robot as last seen (printf formats: %d)
inline constexpr Text drives{"Rijdt", "Driving"};
inline constexpr Text route{"Route", "Route"};
inline constexpr Text anyButton{"een van de drie knoppen", "any of the three buttons"};
inline constexpr Text waitsForYou{"De robot wacht op antwoord", "The robot waits for an answer"};
inline constexpr Text answerIt{"Antwoord geven", "Give an answer"};
inline constexpr Text notReadYet{"Nog niet gelezen", "Not read yet"};
inline constexpr Text readEvery{"Leest de robot elk kwartier", "Reads the robot every 15 min"};
inline constexpr Text scheduleOn{"Tijdpad aan", "Schedule on"};
inline constexpr Text scheduleOff{"Tijdpad uit", "Schedule off"};
inline constexpr Text drivesNotByItself{"Rijdt niet vanzelf", "Does not drive by itself"};
inline constexpr Text nextRun{"Volgende rit", "Next run"};
inline constexpr Text inMinutes{"over %d min", "in %d min"};
inline constexpr Text inHours{"over %d uur", "in %d hours"};
inline constexpr Text reading{"leest de robot", "reading the robot"};
inline constexpr Text justNow{"zojuist", "just now"};
inline constexpr Text minAgo{"%d min geleden", "%d min ago"};
inline constexpr Text hourAgo{"%d uur geleden", "%d h ago"};

// what holding a button does there
inline constexpr Text holdWord{"Houd vast", "Hold"};
inline constexpr Text schedule{"Tijdpad", "Schedule"};
inline constexpr Text byHand{"Besturen", "Manual"};
inline constexpr Text settings{"Instellen", "Settings"};

// what came of a command, on home
inline constexpr Text started{"gestart", "started"};
inline constexpr Text routeContinues{"Route gaat verder", "Route continues"};
inline constexpr Text routeCancelled{"Route afgebroken", "Route cancelled"};
inline constexpr Text cancelled{"Geannuleerd", "Cancelled"};
inline constexpr Text manualDone{"Handbediening uit", "Manual control off"};
inline constexpr Text drivesNoMore{"Rijdt niet meer", "Drives no more"};
inline constexpr Text failed{"mislukt", "failed"};

// its steps
inline constexpr Text connecting{"Verbinden", "Connecting"};
inline constexpr Text checkingPin{"Pincode controleren", "Checking the PIN"};
inline constexpr Text syncing{"Synchroniseren met de robot", "Syncing with the robot"};
inline constexpr Text readingStatus{"Status lezen", "Reading its status"};
inline constexpr Text switchingSchedule{"Tijdpad omzetten", "Switching the schedule"};
inline constexpr Text pausingSchedule{"Tijdpad tijdelijk uitzetten", "Pausing the schedule"};
inline constexpr Text resumingSchedule{"Tijdpad weer aanzetten", "Switching the schedule on"};
inline constexpr Text readingRoutes{"Routes lezen", "Reading routes"};
inline constexpr Text openingRouteMenu{"Routemenu openen", "Opening the route menu"};
inline constexpr Text finishing{"Afronden", "Finishing"};
inline constexpr Text safetyYes{"Veiligheidsvraag: Ja", "Safety question: Yes"};
inline constexpr Text choosingRoute{"Route kiezen", "Choosing the route"};
inline constexpr Text pressingStart{"Start indrukken", "Pressing Start"};
inline constexpr Text answeringQuestion{"Tijdpadvraag beantwoorden", "Answering the schedule question"};
inline constexpr Text stopping{"Stoppen", "Stopping"};
inline constexpr Text cancelling{"Annuleren...", "Cancelling..."};
inline constexpr Text cancelWord{"Annuleren", "Cancel"};

// after a stop the robot asks "route afmaken?": a person answers it on the buttons
inline constexpr Text finishRoute{"Route afmaken?", "Finish the route?"};
inline constexpr Text finishRouteWhy{"De robot staat stil en wacht.\nBij nee blijft het tijdpad uit.", "The robot stands still and waits.\nIf no, the schedule stays off."};
inline constexpr Text yesWord{"Ja", "Yes"};
inline constexpr Text yesComes{"rijdt verder", "drives on"};
inline constexpr Text laterWord{"Later", "Later"};
inline constexpr Text laterComes{"vraag blijft", "still asks"};
inline constexpr Text noWord{"Nee", "No"};
inline constexpr Text noComes{"route stopt", "route ends"};

// what went wrong, and what to do about it
inline constexpr Text noLink{"Geen verbinding met de robot", "No connection to the robot"};
inline constexpr Text noLinkWhy{"Hij is buiten bereik, of een ander apparaat is met hem verbonden.", "It is out of reach, or another device is connected to it."};
inline constexpr Text stopItThere{"Stop hem met de knop op de robot zelf.", "Stop it with the button on the robot itself."};
inline constexpr Text robotBusy{"De robot is bezig", "The robot is busy"};
inline constexpr Text unexpected{"Het ging anders dan verwacht", "Something went differently"};
inline constexpr Text unsure{"Gestart, maar niet bevestigd", "Started, but not confirmed"};
inline constexpr Text checkTheRobot{"Kijk even bij de robot en controleer het tijdpad.", "Please check the robot and its schedule."};
inline constexpr Text pinRefused{"Pincode geweigerd", "PIN rejected"};
inline constexpr Text pinRefusedWhy{"Kies een andere bij Instellen, Pincode.", "Choose another one in Settings, PIN."};

// driving by hand, and onto the charger
inline constexpr Text manual{"Handbediening", "Manual control"};
inline constexpr Text motorFirst{"Zet eerst een motor aan", "Switch a motor on first"};
inline constexpr Text holdToDrive{"Houd midden vast om te rijden", "Hold the middle one to drive"};
inline constexpr Text drivesForward{"Rijdt vooruit", "Drives forward"};
inline constexpr Text drivesBackward{"Rijdt achteruit", "Drives back"};
inline constexpr Text letGo{"Loslaten om te stoppen", "Let go to stop"};
inline constexpr Text done{"Klaar", "Done"};
inline constexpr Text drive{"Rijden", "Drive"};
inline constexpr Text motorL{"motor links", "left motor"};
inline constexpr Text motorR{"motor rechts", "right motor"};
inline constexpr Text direction{"richting", "direction"};
inline constexpr Text forward{"Vooruit", "Forward"};
inline constexpr Text backward{"Achteruit", "Backward"};
inline constexpr Text on{"Aan", "On"};
inline constexpr Text off{"Uit", "Off"};
inline constexpr Text charger{"Naar de lader", "To the charger"};
inline constexpr Text chargerWord{"Lader", "Charger"};
inline constexpr Text chargerIs{"lader", "charger"};
inline constexpr Text chargerSide{"Kies de kant waar hij staat", "Choose the side it is on"};
inline constexpr Text left{"Links", "Left"};
inline constexpr Text right{"Rechts", "Right"};
inline constexpr Text startWord{"Start", "Start"};
inline constexpr Text pleaseWait{"Even geduld...", "Please wait..."};

// settings; what went wrong there has a second line, on what to do about it
inline constexpr Text settingsTitle{"Instellingen", "Settings"};
inline constexpr Text robotRow{"Mestrobot", "Manure robot"};
inline constexpr Text pinRow{"Pincode", "PIN"};
inline constexpr Text wifiRow{"Wifi", "Wi-Fi"};
inline constexpr Text linkRow{"App koppelen", "Link the app"};
inline constexpr Text languageRow{"Taal", "Language"};
inline constexpr Text asTheRobot{"Als de robot", "As the robot"};
inline constexpr Text versionRow{"Versie", "Version"};
inline constexpr Text notSet{"niet ingesteld", "not set"};
inline constexpr Text next{"Volgende", "Next"};
inline constexpr Text choose{"Kiezen", "Choose"};
inline constexpr Text back{"Terug", "Back"};

// the PIN
inline constexpr Text digit{"cijfer", "digit"};
inline constexpr Text pinRejected{"Geweigerd. Probeer opnieuw:", "Rejected. Try again:"};
inline constexpr Text pinOf{"Pincode van de", "PIN of the"};   // and what kind of robot it is
inline constexpr Text newPin{"Nieuwe pincode:", "New PIN:"};

// which robot
inline constexpr Text unnamed{"Robot", "Robot"};   // and the end of its address
inline constexpr Text searching{"Mestrobots zoeken...", "Searching for manure robots..."};
inline constexpr Text noneFound{"Geen mestrobot gevonden\nIs een andere app nog met hem verbonden?", "No manure robot found\nIs another app still connected to it?"};
inline constexpr Text strongest{"De sterkste", "The strongest"};
inline constexpr Text robotSaved{"Robot opgeslagen", "Robot saved"};

// the wifi: a network and its password, or WPS; and the app that finds the buttons there (ApiServer.h)
inline constexpr Text scanningWifi{"Wifi-netwerken zoeken...", "Searching for Wi-Fi networks..."};
inline constexpr Text wpsRow{"WPS-knop van de router", "The router's WPS button"};
inline constexpr Text passwordFor{"Wachtwoord voor", "Password for"};
inline constexpr Text spaceWord{"spatie", "space"};
inline constexpr Text wifiConnecting{"Verbinden met wifi...", "Connecting to Wi-Fi..."};
inline constexpr Text wifiSaved{"Verbonden met", "Connected to"};
inline constexpr Text wifiFailed{"Wifi lukt niet\nKlopt het wachtwoord?", "Wi-Fi failed\nIs the password right?"};
inline constexpr Text wpsPress{"Druk binnen 2 minuten op de WPS-knop van je router.", "Press the WPS button on your router within 2 minutes."};
inline constexpr Text wpsFailed{"WPS lukt niet\nKies je netwerk en typ het wachtwoord.", "WPS failed\nChoose your network and type the password."};
inline constexpr Text stopWord{"Stoppen", "Stop"};
inline constexpr Text linkApp{"Scan dit met je telefoon", "Scan this with your phone"};
inline constexpr Text apiOffline{"Nog geen wifi\nDe app koppelen kan zodra de wifi verbonden is.", "No Wi-Fi yet\nThe app can be linked once the Wi-Fi is connected."};
inline constexpr Text apiNoRoom{"Te weinig geheugen\nNaast deze oudere robot past de verbinding met de app niet.", "Too little memory\nThe link with the app does not fit next to this older robot."};

// the buttons' own updates (signed releases)
inline constexpr Text noWifi{"Nog geen wifi\nStel die eerst in.", "No Wi-Fi yet\nSet that up first."};
inline constexpr Text checkingUpdate{"Kijken of er een update is...", "Checking for an update..."};
inline constexpr Text upToDate{"Je hebt de nieuwste versie.", "You have the latest version."};
inline constexpr Text newVersion{"Nieuwe versie", "New version"};
inline constexpr Text versionNow{"Nu:", "Now:"};
inline constexpr Text install{"Updaten", "Update"};
inline constexpr Text downloading{"Downloaden...", "Downloading..."};
inline constexpr Text noUpdateInfo{"Geen antwoord\nDe updates zijn nu niet te bereiken. Probeer het later nog eens.", "No answer\nThe updates cannot be reached right now. Please try again later."};
inline constexpr Text updateFailed{"Update mislukt\nDe huidige versie blijft staan.", "Update failed\nThe current version stays."};
inline constexpr Text notTrusted{"Update niet vertrouwd\nDe handtekening klopt niet. Er is niets veranderd.", "Update not trusted\nThe signature does not match. Nothing changed."};
inline constexpr Text restarting{"Klaar. De knop start opnieuw.", "Done. The button restarts."};
inline constexpr Text autoUpdating{"wordt geïnstalleerd", "is being installed"};
inline constexpr Text updatedTo{"Bijgewerkt naar versie", "Updated to version"};

}  // namespace tx
