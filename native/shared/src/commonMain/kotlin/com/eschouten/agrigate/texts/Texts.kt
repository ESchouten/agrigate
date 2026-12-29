// Every word the apps show, in Dutch and English: ONE source for Compose (Android, desktop)
// and SwiftUI (iOS), so both apps always say the same.
// Each text is t(nl, en): a missing translation does not compile.
// The apps follow the phone's language (Dutch phone: Dutch, anything else: English) unless
// a language is chosen in Settings. Use: tr.cancel, tr.routeStarted(title).
// Swift: TextsKt.tr.cancel (or the `tr` helper in the iOS app).
package com.eschouten.agrigate.texts

import com.eschouten.agrigate.api.EventKind
import com.eschouten.agrigate.api.MachineKind
import com.eschouten.agrigate.api.MachineState

val appLanguages = listOf("nl", "en")

/** The current texts; change with [useLanguage]. */
var tr: Tr = Tr(phoneLanguage())
  private set

/** "" = follow the phone, or "nl" / "en". */
fun useLanguage(choice: String) {
  tr = Tr(if (choice in appLanguages) choice else phoneLanguage())
}

/** "nl" on a Dutch phone, otherwise "en". */
fun phoneLanguage(): String = if (systemLanguage() == "nl") "nl" else "en"

/** The system's language code ("nl", "en", "de", ...), per platform. */
internal expect fun systemLanguage(): String

class Tr(val code: String) {
  private val isEn get() = code == "en"
  private fun t(nl: String, en: String) = if (isEn) en else nl

  // ---- common -------------------------------------------------------------------
  val cancel: String get() = t("Annuleren", "Cancel")
  val save: String get() = t("Opslaan", "Save")
  val close: String get() = t("Sluiten", "Close")
  val done: String get() = t("Klaar", "Done")
  val back: String get() = t("Terug", "Back")
  val next: String get() = t("Verder", "Next")
  val skip: String get() = t("Overslaan", "Skip")
  val hide: String get() = t("Verbergen", "Hide")
  val show: String get() = t("Tonen", "Show")
  val pin: String get() = t("Pincode", "PIN")
  val settings: String get() = t("Instellingen", "Settings")
  val name: String get() = t("Naam", "Name")
  val details: String get() = t("Details", "Details")
  val bluetooth: String get() = "Bluetooth"
  val on: String get() = t("Aan", "On")
  val off: String get() = t("Uit", "Off")
  val busyDots: String get() = t("Bezig...", "Busy...")
  val connecting: String get() = t("Verbinden", "Connecting")
  val notConnected: String get() = t("Niet verbonden", "Not connected")
  val notConnectedYet: String get() = t("Nog niet verbonden", "Not connected yet")
  val searchRobot: String get() = t("Robot zoeken", "Find robot")
  val testConnection: String get() = t("Verbinding testen", "Test connection")
  val started: String get() = t("Gestart", "Started")
  val failed: String get() = t("Mislukt", "Failed")
  val dryRun: String get() = t("Proefrun", "Dry run")
  val schedule: String get() = t("Tijdpad", "Schedule")
  val nextRun: String get() = t("Volgende rit", "Next run")
  val battery: String get() = t("Accu", "Battery")
  val exampleBarn: String get() = t("Bijv. Stal 2", "E.g. Barn 2")
  fun routeLetter(r: String): String = "Route $r"
  // ---- dates ----------------------------------------------------------------------
  val months: List<String> get() = if (isEn)
      listOf("Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec")
    else
      listOf("jan", "feb", "mrt", "apr", "mei", "jun", "jul", "aug", "sep", "okt", "nov", "dec")
  val today: String get() = t("vandaag", "today")
  val yesterday: String get() = t("gisteren", "yesterday")
  val justNow: String get() = t("zojuist", "just now")
  fun minutesAgo(n: Int): String = t("$n min geleden", "$n min ago")
  fun minutes(n: Int): String = "$n min"
  fun hours(n: Int): String = t("$n uur", if (n == 1) "1 hour" else "$n hours")
  fun hoursAgo(n: Int): String = t("$n uur geleden", if (n == 1) "1 hour ago" else "$n hours ago")
  val decimal: String get() = t(",", ".")
  // ---- controller / outcomes ------------------------------------------------------
  fun dryRunDone(title: String): String = t(
    "Proefrun $title klaar. Niets gestart, alles staat weer zoals het was.",
    "Dry run $title done. Nothing started, everything is back as it was.",
  )
  fun routeStartedResumes(title: String): String = t(
    "$title gestart. Het tijdpad gaat na de route weer aan.",
    "$title started. The schedule comes back on after the route.",
  )
  fun routeStartedDot(title: String): String = t("$title gestart.", "$title started.")
  fun routeStarted(title: String): String = t("$title gestart", "$title started")
  val routeStoppedTitle: String get() = t("Route gestopt", "Route stopped")
  val routeStoppedMsg: String get() = t(
    "De robot reed een route en is gestopt (Start/Stop, zoals op het paneel). Kijk even bij de robot.",
    "The robot was driving a route and has stopped (Start/Stop, as on the panel). Please check the robot.",
  )
  val stoppedShort: String get() = t("Gestopt", "Stopped")
  // After a stop the robot asks whether to finish the route.
  val finishRouteQ: String get() = t("Route afmaken?", "Finish the route?")
  val finishRouteBody: String get() = t(
    "De robot is gestopt. Afmaken: hij rijdt de route verder. Niet afmaken: de route stopt en het tijdpad blijft uit.",
    "The robot has stopped. Finish: it drives the rest of the route. Don't finish: the route ends and the schedule stays off.",
  )
  val finishRoute: String get() = t("Afmaken", "Finish")
  val dontFinishRoute: String get() = t("Niet afmaken", "Don't finish")
  val later: String get() = t("Later", "Later")
  // ---- the app on a computer -----------------------------------------------------------
  val thisComputer: String get() = t("Deze computer", "This computer")
  val alwaysOn: String get() = t("Altijd aan", "Always on")
  val alwaysOnHelp: String get() = t(
    "Blijft verbonden als je het venster sluit, start zodra je je aanmeldt op de computer en werkt zichzelf bij.",
    "Stays connected when you close the window, starts when you sign in to the computer and updates itself.",
  )
  fun open(app: String): String = t("$app openen", "Open $app")
  val quit: String get() = t("Afsluiten", "Quit")
  fun connected(well: Int, all: Int): String = t("$well van $all verbonden", "$well of $all connected")
  fun fileNotFound(name: String, address: String): String =
    if (address.isNotEmpty()) t("$name staat niet in $address", "There is no $name in $address")
    else t("$name is niet gevonden op deze computer. Vul zelf de map ervan in.", "No $name was found on this computer. Enter its folder yourself.")
  fun noSnapshot(file: String, why: String): String = t("Kan $file niet kopiëren: daar is een beheerder voor nodig ($why)", "Cannot copy $file: that takes an administrator ($why)")
  fun usbNotInstalled(program: String): String = t("USBPcap is niet geïnstalleerd ($program)", "USBPcap is not installed ($program)")
  val usbNoHubs: String get() = t("USBPcap vindt geen USB-poorten", "USBPcap finds no USB root hub")
  fun usbStopped(hub: String, why: String): String = t("USBPcap is gestopt op $hub: $why", "USBPcap stopped at $hub: $why")
  // its updates
  fun updateAvailable(version: String): String = t("Versie $version is er", "Version $version is out")
  val updateBody: String get() = t("Nu installeren? De app sluit en start daarna vanzelf opnieuw.", "Install it now? The app closes and then restarts by itself.")
  val updateInstall: String get() = t("Installeren", "Install")
  fun updateInstalling(version: String): String = t("Versie $version installeren…", "Installing version $version…")
  fun updateFailed(why: String): String = t("Bijwerken lukte niet: $why", "The update did not go through: $why")
  val routeContinuesMsg: String get() = t("De robot rijdt de route verder.", "The robot drives on with the route.")
  val cancelledTitle: String get() = t("Geannuleerd", "Cancelled")
  val cancelledBody: String get() = t("De robot staat weer zoals hij was.", "The robot is back as it was.")
  val cancelling: String get() = t("Annuleren…", "Cancelling…")
  val routeCancelledMsg: String get() = t(
    "Route afgebroken. Het tijdpad blijft uit.",
    "Route cancelled. The schedule stays off.",
  )
  val finishLeftOpenMsg: String get() = t(
    "De robot is gestopt. De vraag of hij de route moet afmaken staat nog op de robot: beantwoord hem daar, of tik weer op een route.",
    "The robot has stopped. The question whether to finish the route is still on the robot: answer it there, or tap a route again.",
  )
  fun scheduleIs(on: Boolean): String =
      if (on) t("Tijdpad staat AAN", "Schedule is ON") else t("Tijdpad staat UIT", "Schedule is OFF")
  val scheduleChangeFailed: String get() = t("Tijdpad wijzigen mislukt", "Changing the schedule failed")
  val statusUpdated: String get() = t("Status bijgewerkt", "Status updated")
  val nothingInReach: String get() = t("Geen robot in de buurt gevonden", "No robot found nearby")
  val connectionDropped: String get() = t("De verbinding viel weg", "The connection dropped")
  val notOnThisDevice: String get() = t("Dit apparaat ondersteunt deze verbinding niet", "This device does not support this connection")
  val noConnection: String get() = t("Geen verbinding met de robot.", "No connection with the robot.")
  /** [detail]: what the system said of it, or what went wrong in each try. */
  fun noConnection(detail: String?): String =
    if (detail.isNullOrBlank()) noConnection else t("Geen verbinding met de robot ($detail).", "No connection with the robot ($detail).")
  // ---- home-screen widget -------------------------------------------------------------
  fun widgetConnecting(title: String): String = t("$title: verbinden...", "$title: connecting...")
  val bluetoothOffShort: String get() = t("Bluetooth uit", "Bluetooth off")
  val tapRouteToStart: String get() = t("Tik op een route om te starten", "Tap a route to start it")
  val tapToStart: String get() = t("Tik om te starten", "Tap to start")
  fun scheduleShort(on: Boolean): String = if (on) t("Tijdpad aan", "Schedule on") else t("Tijdpad uit", "Schedule off")
  fun widgetSchedule(on: Boolean, next: String): String =
      scheduleShort(on) + if (on && next.isNotEmpty()) t(" · volgende $next", " · next $next") else ""
  fun widgetSwitchSchedule(on: Boolean): String =
      if (on) t("Tijdpad aanzetten", "Switch the schedule on") else t("Tijdpad uitzetten", "Switch the schedule off")
  val setupFirst: String get() = t("Stel eerst de app in", "Set up the app first")
  val setupFirstBody: String get() = t(
    "Open Agrigate en kies je robot. Daarna kun je de widget plaatsen.",
    "Open Agrigate and choose your robot. Then you can place the widget.",
  )
  val whichRoute: String get() = t("Welke route?", "Which route?")
  val whichRobot: String get() = t("Welke robot?", "Which robot?")
  val widgetBarName: String get() = "Routes A-D"
  val widgetBarDescription: String get() = t("Alle routes van een robot, één tik per route.", "All routes of a robot, one tap per route.")
  val widgetTileName: String get() = t("Eén route", "One route")
  val widgetTileDescription: String get() = t("Eén route als tegel: tik om te starten.", "One route as a tile: tap to start.")
  fun widgetFailedTitle(title: String): String = t("$title niet gestart", "$title not started")
  val widgetTimedOut: String get() = t(
    "De robot reageerde niet op tijd. Kijk in de app of de route loopt.",
    "The robot did not respond in time. Check in the app whether the route runs.",
  )
  val widgetFailuresChannel: String get() = t("Mislukte widget-starts", "Failed widget starts")
  // ---- connecting over Bluetooth ----------------------------------------------------
  val btPinHelp: String get() = t(
    "De pincode van de robot, dezelfde als in de app van de fabrikant. Leeg laten als je robot er geen heeft.",
    "The robot's PIN, the same as in the manufacturer's app. Leave empty if your robot has none.",
  )
  val btReachHelp: String get() = t(
    "Sta in de buurt van de robot, zet Bluetooth aan en sluit andere apps die met de robot verbinden. De robot accepteert één verbinding tegelijk.",
    "Stand near the robot, switch Bluetooth on and close other apps that connect to the robot. The robot accepts one connection at a time.",
  )
  val btScanHelp: String get() = t(
    "Ben je in de buurt van de robot? De robot accepteert één verbinding tegelijk: sluit andere apps die met de robot verbinden.",
    "Are you near the robot? The robot accepts one connection at a time: close other apps that connect to the robot.",
  )
  /** A step of what a robot was told (api/openapi.yaml, `steps`), as it is taken; null: the last of it. */
  fun doing(step: String?): String = when (step) {
    "connect" -> connecting
    "logIn" -> t("Pincode controleren", "Checking PIN")
    "read" -> t("Status lezen", "Reading status")
    "scheduleOff" -> t("Tijdpad uitzetten", "Switching schedule off")
    "scheduleOn" -> t("Tijdpad aanzetten", "Switching schedule on")
    "menu" -> t("Routemenu openen", "Opening route menu")
    "select" -> t("Route kiezen", "Choosing route")
    "start" -> t("Start indrukken", "Pressing Start")
    "answer" -> t("Vraag beantwoorden", "Answering question")
    "change" -> t("Afstand aanpassen", "Changing the distance")
    "steps" -> t("Routes lezen", "Reading routes")
    "home" -> t("Terugzetten", "Putting back")
    else -> t("Afronden", "Finishing")
  }
  /** And once it is taken. [title]: of the route. */
  fun did(step: String, title: String): String = when (step) {
    "connect" -> t("Verbonden met de robot", "Connected to the robot")
    "logIn" -> t("Pincode geaccepteerd", "PIN accepted")
    "read" -> t("Status gelezen", "Status read")
    "scheduleOff" -> t("Tijdpad tijdelijk uit", "Schedule paused")
    "scheduleOn" -> t("Tijdpad weer aan", "Schedule back on")
    "menu" -> t("Routemenu geopend", "Route menu opened")
    "select" -> t("$title gekozen", "$title chosen")
    "start" -> t("Start ingedrukt", "Start pressed")
    "answer" -> t("Vraag over het tijdpad beantwoord", "Schedule question answered")
    "change" -> t("Afstand aangepast", "Distance changed")
    "steps" -> t("Routes gelezen", "Routes read")
    "home" -> t("Alles teruggezet", "Everything put back")
    else -> step
  }
  fun syncing(percent: Int): String = t("Synchroniseren met de robot ($percent%)", "Syncing with the robot ($percent%)")
  val panelTitle: String get() = t("Bedieningspaneel", "Control panel")
  val panelSubtitle: String get() = t("Het display en de knoppen van de robot", "The robot's display and buttons")
  val btOff: String get() = t("Bluetooth staat uit.", "Bluetooth is off.")
  val btDenied: String get() = t("De app mag Bluetooth niet gebruiken.", "The app may not use Bluetooth.")
  val btUnsupported: String get() = t("Dit apparaat heeft geen Bluetooth.", "This device has no Bluetooth.")
  val pinRefused: String get() = t("De robot weigert de pincode.", "The robot rejects the PIN.")
  val robotBusyNothingPressed: String get() = t(
    "De robot is bezig of staat niet op het beginscherm. Er is niets ingedrukt.",
    "The robot is busy or not on its home screen. Nothing was pressed.",
  )
  // ---- the log of a robot's runs ------------------------------------------------------
  val runs: String get() = t("Rittenlogboek", "Log of runs")
  val runsSubtitle: String get() = t("Hoe vaak en hoe lang hij reed, per dag en per maand", "How often it drove and how long, by day and month")
  val month: String get() = t("Maand", "Month")
  val runsDriven: String get() = t("Ritten", "Runs")
  val runsADay: String get() = t("Per dag", "A day")
  val timeDriven: String get() = t("Gereden", "Driven")
  fun nRuns(n: Int): String = t(if (n == 1) "1 rit" else "$n ritten", if (n == 1) "1 run" else "$n runs")
  fun runsNotSeen(n: Int): String = t("$n niet gezien", "$n not seen")
  fun fromTo(least: Int, most: Int): String = if (least == most) "$least" else t("$least tot $most", "$least to $most")
  val noRuns: String get() = t("Geen ritten in deze maand", "No runs in this month")
  fun runsKept(app: String): String = t(
    "$app schrijft elke rit op die het ziet. Daarvoor moet iets bij de robot in de buurt aan blijven: de knoppen in de stal of een computer die altijd aan staat. Een telefoon ziet alleen de ritten terwijl de app open is. Ritten die niet gezien zijn, blijken uit het ritnummer van de robot.",
    "$app writes down every run it sees. For that something near the robot has to stay on: the buttons in the barn, or a computer that is always on. A phone only sees the runs while the app is open. Runs that were not seen show in the robot's own numbers for them.",
  )
  fun hoursMinutes(h: Int, min: Int): String = if (h == 0) "$min min" else t("$h u $min min", "$h h $min min")
  fun about(what: String): String = t("ca. $what", "about $what")
  fun runNumber(n: Int): String = t("rit $n", "run $n")
  val runOutOfReach: String get() = t("buiten bereik gereden", "driven out of reach")
  val runEndNotSeen: String get() = t("einde niet gezien", "its end was not seen")
  val runBeginNotSeen: String get() = t("begin niet gezien", "its begin was not seen")
  val shareRuns: String get() = t("Maandoverzicht delen", "Share the month")
  val saveRuns: String get() = t("Maandoverzicht opslaan", "Save the month")
  /** The columns of the file: a [route] of the robot, or all of them. */
  val csvDate: String get() = t("Datum", "Date")
  val csvNotSeen: String get() = t("Niet gezien", "Not seen")
  val csvMinutes: String get() = t("Duur [min]", "Time [min]")
  // ---- the map ----------------------------------------------------------------------
  val map: String get() = t("Plattegrond", "Barn map")
  val mapSubtitle: String get() = t("De routes van de robot, en waar hij nu rijdt", "The robot's routes, and where it is now")
  val noMap: String get() = t("Nog geen plattegrond", "No map yet")
  val noMapHelp: String get() = t(
    "Lees de routes van de robot een keer uit. De app tekent daar de plattegrond van je stal van, en laat zien waar de robot rijdt.",
    "Read the robot's routes once. The app draws the map of your barn from them, and shows where the robot is.",
  )
  val readSteps: String get() = t("Routes uitlezen", "Read routes")
  val readStepsQ: String get() = t("Alle routes uitlezen?", "Read all routes?")
  val readStepsBody: String get() = t(
    "De app bladert op het display door alle stappen, ongeveer 2 seconden per stap, en verandert niets aan de routes. Het tijdpad gaat zolang uit en daarna weer terug. De robot moet stilstaan op zijn beginscherm. Houd de app open en blijf in de buurt.",
    "The app goes through all steps on the robot's display, about 2 seconds for each, and changes nothing of the routes. The schedule is off meanwhile, and put back. The robot has to stand still on its home screen. Keep the app open and stay near.",
  )
  val followLive: String get() = t("Live volgen", "Follow live")
  val stopFollowing: String get() = t("Stoppen met volgen", "Stop following")
  val mapIdle: String get() = t("De robot rijdt nu niet.", "The robot is not driving now.")
  fun mapUnknown(route: Int): String = t("Route $route rijdt. Die staat nog niet op de kaart.", "Route $route is running. It is not on the map yet.")
  fun mapStep(route: Int, step: Int, of: Int, what: String): String = t("Route $route, stap $step van $of: $what", "Route $route, step $step of $of: $what")
  val mapInfo: String get() = t(
    "Getekend uit de routes van de robot. De stap is echt; waar hij binnen een stap is, volgt uit de tijd die hij er eerder over deed.",
    "Drawn from the robot's routes. The step is real; where it is within a step goes by the time it took before.",
  )
  val mapFromEnd: String get() = t("Deze route begint niet bij de lader: hij is teruggerekend vanaf het eind.", "This route does not begin at the charger: it was laid back from its end.")
  val mapNowhere: String get() = t("Waar deze route begint en eindigt is niet bekend: hij ligt daarom niet op zijn plaats.", "Where this route begins and ends is not known, so it is not in its place.")
  fun mapOf(route: Int): String = t("Plattegrond van de stal met route $route", "Map of the barn with route $route")
  val ownRoutes: String get() = t("Routes", "Routes")
  fun ownRoute(route: Int): String = t("Route $route", "Route $route")
  fun ownRouteLine(steps: Int, meters: Int): String = t("$steps stappen, $meters m", "$steps steps, $meters m")
  fun stepsOf(route: Int): String = t("Stappen van route $route", "Steps of route $route")
  val stepsHelp: String get() = t(
    "Tik op een stap om te veranderen hoe ver de robot daar rijdt. De route hoeft daarvoor niet opnieuw ingeleerd te worden.",
    "Tap a step to change how far the robot drives there. The route does not have to be taught again for that.",
  )
  fun stepNr(step: Int, what: String): String = t("Stap $step: $what", "Step $step: $what")
  fun stepNow(far: String, untilBump: Boolean): String = t(
    "Nu $far. Per keer hooguit 1 meter korter of langer." + if (untilBump) " De robot rijdt in deze stap tot hij ergens tegenaan komt." else "",
    "Now $far. At most 1 meter shorter or longer at a time." + if (untilBump) " In this step the robot drives until it bumps into something." else "",
  )
  val stepLimits: String get() = t("Vul meters in, hooguit 1 meter korter of langer dan nu.", "Fill in meters, at most 1 meter less or more than now.")
  fun changeStepQ(route: Int, step: Int, far: String): String = t("Stap $step van route $route naar $far?", "Step $step of route $route to $far?")
  fun changeStepBody(now: String): String = t(
    "Nu is het $now. De app past de route op de robot zelf aan en leest hem daarna terug. Het tijdpad gaat zolang uit en daarna weer terug. De robot moet stilstaan op zijn beginscherm.\n\nWat na deze stap komt, schuift mee. Kijk de eerste keer mee als de robot deze route rijdt.",
    "Now it is $now. The app changes the route on the robot itself, and reads it back after that. The schedule is off meanwhile, and put back. The robot has to stand still on its home screen.\n\nWhat comes after this step moves along with it. Watch the robot the first time it drives this route.",
  )
  val changeStep: String get() = t("Aanpassen", "Change")
  val stepChanged: String get() = t("De stap is aangepast. Kijk de eerste keer mee als de robot deze route rijdt.", "The step was changed. Watch the robot the first time it drives this route.")
  /** What the robot does in a step. [meters], [degrees]: "" when it does not tell. */
  fun step(kind: String, left: Boolean, meters: String, degrees: String, wall: String): String {
    val side = if (left) t("links", "left") else t("rechts", "right")
    val far = if (meters.isEmpty()) "" else ", $meters m"
    return when (kind) {
      "corner" -> t("draait $degrees° naar $side", "turns $degrees° to the $side")
      "followWall" -> t("volgt de muur $side$far", "follows the wall on the $side$far")
      "alongWall" -> t("rijdt op $wall m van de muur $side$far", "drives $wall m from the wall on the $side$far")
      "straight" -> t("rijdt rechtuit$far", "drives straight on$far")
      "water" -> t("vult water", "fills its tank")
      "charger" -> t("gaat naar de lader", "goes to the charger")
      else -> t("is bezig", "is busy")
    }
  }

  // ---- panel screen -----------------------------------------------------------------
  val panel: String get() = t("Paneel", "Panel")
  val liveDisconnect: String get() = t("Live · verbreken", "Live · disconnect")
  val connectingDots: String get() = t("Verbinden...", "Connecting...")
  val connectPanel: String get() = t("Verbinden met het paneel", "Connect to the panel")
  val panelInfo: String get() = t(
    "De knoppen staan zoals op het paneel van de robot en werken direct. Zolang je hier verbonden bent, kan geen andere app verbinden.",
    "The buttons are laid out as on the robot's panel and act at once. While you are connected here, no other app can connect.",
  )
  val byHand: String get() = t("Handbediening", "Drive by hand")
  val byHandSubtitle: String get() = t("Zelf rijden, ook naar de lader", "Also onto the charger")
  val startByHand: String get() = t("Handbediening starten", "Start driving by hand")
  val byHandInfo: String get() = t(
    "Alleen als je de robot ziet. Hij rijdt zolang je de grote knop vasthoudt en stopt als je loslaat of de verbinding wegvalt. Het tijdpad gaat zolang uit en daarna terug zoals het stond.",
    "Only while you can see the robot. It drives for as long as you hold the large button, and stops when you let go or the connection is lost. Its schedule is off meanwhile and then goes back to how it was.",
  )
  val holdToDrive: String get() = t("Houd vast om te rijden", "Hold to drive")
  val left: String get() = t("Links", "Left")
  val right: String get() = t("Rechts", "Right")
  val toCharger: String get() = t("Naar de lader", "To the charger")
  val softLeft: String get() = t("Softkey links", "Soft key left")
  val softMiddle: String get() = t("Softkey midden", "Soft key middle")
  val softRight: String get() = t("Softkey rechts", "Soft key right")
  val motorLeft: String get() = t("Linkermotor", "Left motor")
  val motorRight: String get() = t("Rechtermotor", "Right motor")
  val direction: String get() = t("Richting", "Direction")
  val chargerLeft: String get() = t("Lader links", "Charger left")
  val chargerRight: String get() = t("Lader rechts", "Charger right")
  val chargerHere: String get() = t("Hier", "Here")
  val forward: String get() = t("Vooruit", "Forward")
  val backward: String get() = t("Achteruit", "Backward")
  val keyUp: String get() = t("Omhoog", "Up")
  val keyDown: String get() = t("Omlaag", "Down")
  // ---- scan view ------------------------------------------------------------------
  fun scanFailed(e: String): String =
      t("Zoeken lukt niet. Staat Bluetooth aan? ($e)", "Search failed. Is Bluetooth on? ($e)")
  val scanning: String get() = t("Zoeken naar je robot...", "Looking for your robot...")
  val noRobotFound: String get() = t("Geen robot gevonden", "No robot found")
  fun robotsFound(n: Int): String = if (n == 1) t("Robot gevonden", "Robot found") else t("$n robots gevonden", "$n robots found")
  fun signal(bars: String): String = t("Signaal $bars", "Signal $bars")
  val iphoneNameHelp: String get() =
      t("Op iPhone helpt het om de naam van de robot in te vullen.", "On iPhone, filling in the robot's name helps.")
  val robotNameOptional: String get() = t("Naam van de robot (optioneel)", "Robot's name (optional)")
  val searchAgain: String get() = t("Opnieuw zoeken", "Search again")
  val signalStrong: String get() = t("sterk", "strong")
  val signalGood: String get() = t("goed", "good")
  val signalWeak: String get() = t("zwak", "weak")
  val signalVeryWeak: String get() = t("heel zwak", "very weak")
  // ---- dialogs ------------------------------------------------------------------------
  fun routeNameTitle(r: String): String = t("Naam voor route $r", "Name for route $r")
  val routeNameHint: String get() = t("Bijv. Voergang of Boxen links", "E.g. Feed alley or Left stalls")
  // ---- robot switcher ---------------------------------------------------------------
  fun nextRunLower(t: String): String = t("volgende rit $t", "next run $t")
  // ---- run progress -----------------------------------------------------------------
  fun stoppedAt(step: String): String = t("Gestopt bij: $step", "Stopped at: $step")
  // ---- logbook ------------------------------------------------------------------------
  val logbook: String get() = t("Logboek", "Log")
  val clearLogbook: String get() = t("Logboek wissen", "Clear log")
  val clearLogbookQ: String get() = t("Logboek wissen?", "Clear the log?")
  val clearLogbookBody: String get() = t(
    "Alle regels worden verwijderd. De robot merkt hier niets van.",
    "All entries are removed. The robot is not affected.",
  )
  val clear: String get() = t("Wissen", "Clear")
  val logbookEmpty: String get() = t("Nog niets in het logboek", "Nothing in the log yet")
  val logbookEmptyHelp: String get() = t(
    "Gestarte routes, proefruns en fouten komen hier, ook die via de widget.",
    "Started routes, dry runs and errors show up here, also those from the widget.",
  )
  // of one connection
  fun logbookOf(connection: String): String = t("Logboek $connection", "Log of $connection")
  fun sourceLogHelp(animals: Boolean): String =
    if (animals) t("Herkende dieren, gelezen gegevens en storingen", "Animals identified, data read and faults") else t("Statussen en storingen", "States and faults")
  val sourceLogEmpty: String get() = t("Wat deze verbinding vertelt en wat er misgaat komt hier.", "What this connection tells and what goes wrong show up here.")
  fun sourceLogKept(app: String): String = t("Hooguit de laatste 500 regels. Het logboek begint opnieuw als $app opnieuw start.", "At most the last 500 entries. The log starts anew when $app restarts.")
  val searchLog: String get() = t("Zoek een dier of een storing", "Search for an animal or a fault")
  val nothingFound: String get() = t("Niets gevonden", "Nothing found")
  val noLogThere: String get() = t(
    "Daar wordt geen logboek van bijgehouden. Misschien moet Agrigate daar worden bijgewerkt.",
    "No log of it is kept there. Agrigate may have to be updated there.",
  )
  // of the buttons themselves
  val deviceLog: String get() = t("Log van de knoppen", "Log of the buttons")
  val deviceLogHelp: String get() = t("Wat het apparaat zelf doet, en waar het vastliep", "What the device itself does, and where it crashed")
  fun deviceLogOf(connection: String): String = t("Knoppen $connection", "Buttons $connection")
  val deviceLogEmpty: String get() = t("Nog niets in het log", "Nothing in the log yet")
  val deviceLogKept: String get() = t(
    "De knoppen bewaren zelf de laatste 4 KB, ook na een crash maar niet na een stroomuitval. Nieuwe regels komen hier vanzelf bij.",
    "The buttons keep the last 4 KB themselves, also over a crash but not over a power cut. New lines are added here by themselves.",
  )
  fun crashedAt(time: String): String = t("Vastgelopen en opnieuw gestart: $time", "Crashed and started again: $time")
  val crashedBefore: String get() = t("Eerder een keer vastgelopen", "Crashed once before")
  val searchLines: String get() = t("Zoek in het log", "Search the log")
  val share: String get() = t("Log delen", "Share the log")
  val copy: String get() = t("Log kopiëren", "Copy the log")
  val copied: String get() = t("Gekopieerd", "Copied")
  val connectionsThere: String get() = t("Verbindingen daar", "Connections there")
  val online: String get() = t("Verbonden", "Connected")
  fun wasAway(long: String): String = t("Was $long weg", "Was away for $long")
  val loginRejected: String get() = t("Inloggen geweigerd", "Login rejected")
  val wasRead: String get() = t("Gelezen", "Read")
  fun wasRead(n: Int, animals: Boolean): String = if (animals) t("${herdOf(n)} gelezen", "Read ${herdOf(n)}") else t(if (n == 1) "1 machine gelezen" else "$n machines gelezen", if (n == 1) "Read 1 machine" else "Read $n machines")
  val notRead: String get() = t("Niet gelezen", "Not read")
  val remark: String get() = t("Opmerking", "Note")
  val notInHerd: String get() = t("niet in de veestapel", "not in the herd")
  val viaWidget: String get() = t("via widget", "via widget")
  // ---- control screen ---------------------------------------------------------------
  val manualRoutes: String get() = t("Handmatige routes", "Manual routes")
  val edit: String get() = t("Aanpassen", "Edit")
  val allRoutesHidden: String get() = t(
    "Alle routes zijn verborgen. Tik op Aanpassen om ze weer te tonen.",
    "All routes are hidden. Tap Edit to show them again.",
  )
  fun wasBusy(ago: String): String = t("Was bezig · $ago", "Was busy · $ago")
  fun updated(ago: String): String = t("Bijgewerkt $ago", "Updated $ago")
  val scheduleOffQ: String get() = t("Tijdpad uitzetten?", "Switch the schedule off?")
  val scheduleOnQ: String get() = t("Tijdpad aanzetten?", "Switch the schedule on?")
  val scheduleOffBody: String get() = t(
    "De robot rijdt dan geen routes meer vanzelf, tot je het tijdpad weer aanzet.",
    "The robot then drives no scheduled routes until you switch the schedule on again.",
  )
  val scheduleOnBody: String get() =
      t("De robot gaat weer volgens zijn tijdpad rijden.", "The robot drives according to its schedule again.")
  val switchOff: String get() = t("Uitzetten", "Switch off")
  val switchOn: String get() = t("Aanzetten", "Switch on")
  val notStartedYet: String get() = t("Nog niet gestart met de app", "Not started with the app yet")
  fun lastStarted(time: String): String = t("Laatst gestart $time", "Last started $time")
  fun startRoute(title: String): String = t("Start $title", "Start $title")
  fun widgetTipIos(app: String): String = t(
    "Zet de routes op je beginscherm: houd het scherm ingedrukt, tik op + en zoek $app.",
    "Put the routes on your home screen: press and hold the screen, tap + and search for $app.",
  )
  fun widgetTipAndroid(app: String): String = t(
    "Zet de routes op je beginscherm: houd het scherm ingedrukt, kies Widgets en zoek $app.",
    "Put the routes on your home screen: press and hold the screen, choose Widgets and search for $app.",
  )
  // ---- add robot ----------------------------------------------------------------------
  val nameInApp: String get() = t("Naam in de app", "Name in the app")
  val add: String get() = t("Toevoegen", "Add")
  // ---- run sheet ----------------------------------------------------------------------
  fun dryRunDoneShort(title: String): String = t("Proefrun $title klaar", "Dry run $title done")
  val dryRunNoDrive: String get() = t("Proefrun · de robot rijdt niet", "Dry run · the robot does not drive")
  val manualRoute: String get() = t("Handmatige route", "Manual route")
  fun manualRouteLetter(r: String): String = t("Handmatige route $r", "Manual route $r")
  val sheetScheduleOn: String get() = t(
    "Het tijdpad staat aan. Het gaat tijdelijk uit en na de route vanzelf weer aan.",
    "The schedule is on. It is paused and comes back on by itself after the route.",
  )
  val sheetScheduleOff: String get() = t("Het tijdpad staat uit en blijft uit.", "The schedule is off and stays off.")
  val sheetScheduleUnknown: String get() = t(
    "Het tijdpad wordt eerst gecontroleerd. Na de route staat het weer zoals het stond.",
    "The schedule is checked first. After the route it is back as it was.",
  )
  val sheetSafe: String get() = t(
    "Rijdt de robot al een route, dan stopt hij die. Staat hij in een ander menu, dan wordt er niets ingedrukt.",
    "If the robot is already driving a route, it stops it. If it is in another menu, nothing is pressed.",
  )
  val slideToStart: String get() = t("Schuif om te starten", "Slide to start")
  val dryRunFirst: String get() = t("Eerst een proefrun, zonder te rijden", "First a dry run, without driving")
  val keepAppOpen: String get() = t("Houd de app open tot dit klaar is.", "Keep the app open until this is done.")
  val dryRunOk: String get() = t("Proefrun geslaagd", "Dry run succeeded")
  val routeStartedTitle: String get() = t("Route gestart", "Route started")
  val dryRunOkBody: String get() = t(
    "Alles werkte tot aan Start. Er is niets gestart en alles staat weer zoals het was.",
    "Everything worked up to Start. Nothing was started and everything is back as it was.",
  )
  val drivingResumes: String get() = t(
    "De robot rijdt nu. Het tijdpad gaat na de route vanzelf weer aan.",
    "The robot is driving now. The schedule comes back on by itself after the route.",
  )
  val drivingStaysOff: String get() =
      t("De robot rijdt nu. Het tijdpad blijft uit.", "The robot is driving now. The schedule stays off.")
  val startForReal: String get() = t("Nu echt starten", "Start for real")
  val btOnHelp: String get() =
      t("Zet Bluetooth aan op je telefoon en probeer het opnieuw.", "Switch Bluetooth on on your phone and try again.")
  fun btPermissionHelp(app: String): String = t(
    "Geef $app toestemming voor Bluetooth (Apparaten in de buurt) in de instellingen van je telefoon.",
    "Give $app permission for Bluetooth (Nearby devices) in your phone's settings.",
  )
  val btDeviceHelp: String get() =
      t("Gebruik een telefoon, tablet of computer met Bluetooth.", "Use a phone, tablet or computer with Bluetooth.")
  val robotUnreachable: String get() = t("Robot niet bereikbaar", "Robot not reachable")
  val pinWrong: String get() = t("Pincode klopt niet", "Wrong PIN")
  val robotBusy: String get() = t("Robot is bezig", "Robot is busy")
  val robotBusyHelp: String get() = t(
    "Er is niets ingedrukt. Probeer het opnieuw als de robot klaar is en op het beginscherm staat.",
    "Nothing was pressed. Try again when the robot is done and on its home screen.",
  )
  val checkRobot: String get() = t("Kijk even bij de robot", "Please check the robot")
  val startFailed: String get() = t("Starten lukte niet", "Starting did not work")
  val changePin: String get() = t("Pincode wijzigen", "Change PIN")
  val tryAgain: String get() = t("Opnieuw proberen", "Try again")
  // ---- onboarding ---------------------------------------------------------------------
  val welcomeTitle: String get() = t("Je stal in\nje broekzak.", "Your barn in\nyour pocket.")
  fun welcomeLead(app: String): String = t(
    "$app verbindt je met de machines in je stal: start de mestrobot, zie wat de melkrobots doen en zoek elke koe op.",
    "$app connects you to the machines in your barn: start the manure robot, see what the milking robots do and look up every cow.",
  )
  val featureTapTitle: String get() = t("Eén tik per route", "One tap per route")
  val featureTapBody: String get() =
      t("De mestrobot rijdt, vanuit de app of met een widget.", "The manure robot drives, from the app or with a widget.")
  val featureHerdTitle: String get() = t("Elke koe bij de hand", "Every cow at hand")
  val featureHerdBody: String get() = t("Waar ze is, hoe lang ze melkt en of ze drachtig is.", "Where she is, how long she is in milk and whether she is pregnant.")
  val featureSafeTitle: String get() = t("Veilig", "Safe")
  val featureSafeBody: String get() = t(
    "Een tik tijdens een rit stopt de robot, en na een route staat het tijdpad weer zoals het stond.",
    "A tap during a run stops the robot, and after a route the schedule is back as it was.",
  )
  val getStarted: String get() = t("Aan de slag", "Get started")
  val findLead: String get() =
      t("Ga in de buurt van de robot staan en zet Bluetooth aan.", "Stand near the robot and switch Bluetooth on.")
  val doneToApp: String get() = t("Klaar, naar de app", "Done, go to the app")
  val testLater: String get() = t("Later testen", "Test later")
  fun connectedWith(name: String): String = if (name.isEmpty())
      t("Verbonden met de robot", "Connected to the robot")
    else
      t("Verbonden met $name", "Connected to $name")
  val thatFailed: String get() = t("Dat lukte niet", "That did not work")
  val readyScheduleOn: String get() =
      t("Het tijdpad staat aan. Alles is klaar voor gebruik.", "The schedule is on. Everything is ready to use.")
  val readyScheduleOff: String get() =
      t("Het tijdpad staat uit. Alles is klaar voor gebruik.", "The schedule is off. Everything is ready to use.")
  val ready: String get() = t("Alles is klaar voor gebruik.", "Everything is ready to use.")
  fun pinRejectedHelp(help: String): String = t("De robot weigert deze pincode. $help", "The robot rejects this PIN. $help")
  // ---- settings screen --------------------------------------------------------------
  val activity: String get() = t("Activiteit", "Activity")
  val nothingStarted: String get() = t("Nog niets gestart", "Nothing started yet")
  fun lastEvent(title: String, time: String): String = t("Laatst: $title, $time", "Last: $title, $time")
  val widgets: String get() = "Widgets"
  val routesOnHome: String get() = t("Routes op je beginscherm", "Routes on your home screen")
  fun widgetHelpAndroid(app: String): String = t(
    "Houd je beginscherm ingedrukt, kies Widgets en zoek $app. \"Eén route\" is een tegel per route, \"Routes A-D\" heeft alle knoppen van een robot. Bij het plaatsen kies je robot en route.",
    "Press and hold your home screen, choose Widgets and search for $app. \"One route\" is a tile per route, \"Routes A-D\" has all buttons of a robot. When placing it you choose robot and route.",
  )
  fun widgetHelpIos(app: String): String = t(
    "Houd je beginscherm ingedrukt, tik op + en zoek $app (iOS 17 of nieuwer). Kies daarna via \"Wijzig widget\" de robot en de route.",
    "Press and hold your home screen, tap + and search for $app (iOS 17 or later). Then choose the robot and route with \"Edit widget\".",
  )
  val about: String get() = t("Over", "About")
  val disclaimer: String get() = t(
    "Onofficiële app: niet gemaakt door, verbonden aan of ondersteund door de makers van de robots die hij bedient. Gebruik op eigen risico en houd zicht op de robot.",
    "Unofficial app: not made, endorsed or supported by the makers of the robots it controls. Use at your own risk and keep the robot in sight.",
  )
  val resetSetup: String get() = t("Opnieuw instellen", "Set up again")
  val resetSetupSub: String get() = t("Doorloop de eerste stappen opnieuw", "Go through the first steps again")
  val resetSetupQ: String get() = t("Opnieuw instellen?", "Set up again?")
  val resetSetupBody: String get() = t(
    "Je gaat terug naar het welkomstscherm. Je machines, routenamen en het logboek blijven bewaard.",
    "You go back to the welcome screen. Your machines, route names and the log are kept.",
  )
  val language: String get() = t("Taal", "Language")
  val languagePhone: String get() = t("Zoals de telefoon", "As the phone")
  val searchedAutomatically: String get() = t("Wordt automatisch gezocht", "Found automatically")
  val noPin: String get() = t("Geen pincode", "No PIN")
  val testConnectionSub: String get() = t("Verbinden, status lezen en weer verbreken", "Connect, read status and disconnect")
  fun version(name: String): String = t("Versie $name", "Version $name")   // 2.0.280: the last number is the build
  val readRoutes: String get() = t("Routes uitlezen", "Read routes")
  val readRoutesSub: String get() = t("Lees welke deelroutes onder A t/m D zitten", "Read which sub-routes make up A to D")
  val routesRead: String get() = t("Routes gelezen", "Routes read")
  fun routeParts(p: String): String = t("deelroutes $p", "sub-routes $p")
  val routeEmpty: String get() = t("leeg op de robot", "empty on the robot")
  val tapToName: String get() = t("Tik om een naam te geven", "Tap to give it a name")
  fun routeTapToChange(r: String): String = t("Route $r · tik om te wijzigen", "Route $r · tap to change")
  fun routeNameThere(address: String): String = t("Iedereen die via $address verbindt, ziet deze naam ook.", "Everyone who connects via $address sees this name too.")
  val namesLater: String get() = t("Een naam geven kan zodra Agrigate daar is bijgewerkt.", "You can give them a name once the Agrigate there is updated.")
  val routesHelp: String get() = t(
    "De routes komen uit het menu HANDM. ROUTE van deze robot. Wat een route rijdt, stel je in op de robot zelf.",
    "The routes come from this robot's MANUAL ROUTE menu. What a route drives is set on the robot itself.",
  )
  val remove: String get() = t("Verwijderen", "Remove")

  // ---- the web page and the API of a computer ----
  val connection: String get() = t("Verbinding", "Connection")
  fun viaDevice(address: String): String = "Via $address"
  fun deviceUnreachable(address: String): String = t(
    "Kan niet verbinden met $address. Staat het apparaat aan en zit je op hetzelfde netwerk?",
    "Cannot connect to $address. Is the device on, and are you on the same network?",
  )
  val tooManyTries: String get() = t(
    "Te vaak een verkeerde toegangscode. Probeer het over een minuut opnieuw.",
    "Too many wrong access codes. Try again in a minute.",
  )
  val webApi: String get() = t("Webpagina en API", "Web page and API")
  val apiPort: String get() = t("Poort", "Port")
  val apiHelp: String get() = t(
    "Laat je telefoon, een browser en andere programma's met deze computer verbinden.",
    "Let your phone, a browser and other programs connect to this computer.",
  )
  fun apiFooter(address: String): String = t(
    "Open $address in een browser, of scan de code met de app. Alleen voor je eigen netwerk, zet de poort nooit open naar internet.",
    "Open $address in a browser, or scan the code with the app. Your own network only, never open the port to the internet.",
  )
  fun apiFailed(detail: String): String = t("Dit kon niet starten: $detail", "This could not start: $detail")
  fun apiHere(address: String): String = t(
    "Alleen programma's op deze computer kunnen verbinden, met $address. Stel een toegangscode in om ook je telefoon en andere computers te laten verbinden.",
    "Only programs on this computer can connect, to $address. Set an access code to let your phone and other computers connect too.",
  )
  val setupHere: String get() = t("Dat kan alleen op de computer zelf: agrigate setup.", "That is done on the computer itself: agrigate setup.")
  val onlyHere: String get() = t("Zonder toegangscode kan alleen deze computer zelf verbinden.", "Without an access code only this computer itself can connect.")
  val apiPortHelp: String get() = t("Een getal van 1024 tot 65535", "A number from 1024 to 65535")

  // ---- the farm in Home Assistant ----
  val homeAssistantHelp: String get() = t(
    "Je machines verschijnen vanzelf in Home Assistant, om te bekijken en meldingen mee te maken. Ze zijn daar alleen af te lezen, niet te bedienen.",
    "Your machines show up in Home Assistant by themselves, to look at and to make alerts with. They can only be read there, not controlled.",
  )
  val homeAssistantAddressHelp: String get() = t(
    "Het adres van de MQTT-broker, meestal dat van Home Assistant zelf.",
    "The address of the MQTT broker, usually that of Home Assistant itself.",
  )
  fun homeAssistantHas(machines: Int): String = if (machines == 1) t("Verbonden, met 1 machine.", "Connected, with 1 machine.") else t("Verbonden, met $machines machines.", "Connected, with $machines machines.")
  val brokerRefuses: String get() = t("De MQTT-broker weigert de gebruiker of het wachtwoord.", "The MQTT broker rejects the user or the password.")
  fun brokerUnreachable(address: String): String = t("Kan de MQTT-broker op $address niet bereiken.", "Cannot reach the MQTT broker at $address.")
  val stateTitle: String get() = t("Stand", "State")
  val visitSince: String get() = t("Bezoek sinds", "Visit since")
  val milkingsFailed: String get() = t("Mislukte melkingen", "Failed milkings")
  val animalEvent: String get() = t("Dier", "Animal")

  // ---- the farm -----------------------------------------------------------------------
  val myFarm: String get() = t("Mijn bedrijf", "My farm")
  val machines: String get() = t("Machines", "Machines")
  val animals: String get() = t("Dieren", "Animals")
  val attention: String get() = t("Aandacht", "Attention")
  val herd: String get() = t("Veestapel", "Herd")
  val nothingYet: String get() = t("Nog geen machines", "No machines yet")
  val nothingYetHelp: String get() = t("Voeg een robot of de server van je bedrijf toe.", "Add a robot or your farm's server.")
  val waiting: String get() = t("Even geduld", "One moment")
  val waitingHelp: String get() = t("Je machines verschijnen hier zodra ze verbonden zijn.", "Your machines show up here once they are connected.")
  val recently: String get() = t("Kort geleden", "Recently")
  val nowInside: String get() = t("Nu binnen", "Inside now")
  val lastRead: String get() = t("Laatst gezien dier", "Last animal seen")
  val ofRobot: String get() = t("De robot zelf", "The robot itself")
  val kindTitle: String get() = t("Soort", "Type")
  val group: String get() = t("Groep", "Group")
  val lastVisit: String get() = t("Laatste bezoek", "Last visit")
  val milkings: String get() = t("Melkingen", "Milkings")
  val milk: String get() = t("Melk", "Milk")
  val failedMilkings: String get() = t("Mislukt", "Failed")

  fun kind(of: MachineKind): String = when (of) {
    MachineKind.MilkingRobot -> t("Melkrobot", "Milking robot")
    MachineKind.ManureRobot -> t("Mestrobot", "Manure robot")
    MachineKind.FeedingRobot -> t("Voerrobot", "Feeding robot")
    MachineKind.FeedingStation -> t("Voerstation", "Feeding station")
    MachineKind.Gate -> t("Selectiepoort", "Selection gate")
    MachineKind.Unknown -> t("Machine", "Machine")
  }

  fun kinds(of: MachineKind): String = when (of) {
    MachineKind.MilkingRobot -> t("Melkrobots", "Milking robots")
    MachineKind.ManureRobot -> t("Mestrobots", "Manure robots")
    MachineKind.FeedingRobot -> t("Voerrobots", "Feeding robots")
    MachineKind.FeedingStation -> t("Voerstations", "Feeding stations")
    MachineKind.Gate -> t("Selectiepoorten", "Selection gates")
    MachineKind.Unknown -> machines
  }

  fun state(of: MachineState, kind: MachineKind): String = when (of) {
    MachineState.Idle -> t("Vrij", "Idle")
    MachineState.Working -> when (kind) {
      MachineKind.MilkingRobot -> t("Melkt", "Milking")
      MachineKind.ManureRobot, MachineKind.FeedingRobot -> t("Rijdt", "Driving")
      else -> t("Bezig", "Busy")
    }
    MachineState.Cleaning -> t("Reinigt", "Cleaning")
    MachineState.Paused -> t("Pauze", "Paused")
    MachineState.Assistance -> t("Vraagt aandacht", "Needs attention")
    MachineState.Alarm -> "Alarm"
    MachineState.Emergency -> t("Noodstop", "Emergency stop")
    MachineState.Offline -> "Offline"
    MachineState.Unknown -> t("Onbekend", "Unknown")
  }

  fun event(kind: EventKind): String = when (kind) {
    EventKind.Identified -> t("Herkend", "Identified")
    EventKind.VisitStarted -> t("Naar binnen", "Went in")
    EventKind.VisitEnded -> t("Naar buiten", "Went out")
    EventKind.Refused -> t("Geweigerd", "Refused")
    EventKind.State -> t("Status gewijzigd", "Status changed")
    EventKind.Alarm -> "Alarm"
    else -> ""
  }

  // ---- the herd, in the API's words ----------------------------------------------------
  val searchAnimal: String get() = t("Zoek op nummer of naam", "Search by number or name")
  val noAnimalFound: String get() = t("Geen dier gevonden", "No animal found")
  fun herdOf(n: Int): String = if (n == 1) t("1 dier", "1 animal") else t("$n dieren", "$n animals")
  fun foundOf(n: Int): String = t("$n gevonden", "$n found")
  fun days(n: Int): String = if (n == 1) t("1 dag", "1 day") else t("$n dagen", "$n days")
  fun production(word: String): String = when (word) {
    "milking" -> t("Melkgevend", "In milk")
    "dry" -> t("Droog", "Dry")
    "young" -> t("Jongvee", "Young stock")
    else -> t("Onbekend", "Unknown")
  }
  fun reproduction(word: String): String = when (word) {
    "open" -> t("Open", "Open")
    "inseminated" -> t("Geïnsemineerd", "Inseminated")
    "pregnant" -> t("Drachtig", "Pregnant")
    "doNotBreed" -> t("Niet insemineren", "Do not breed")
    else -> t("Onbekend", "Unknown")
  }
  val seen: String get() = t("Nu bij", "Now at")
  val status: String get() = t("Status", "Status")
  val milkAndCalving: String get() = t("Lactatie", "Lactation")
  val lactation: String get() = t("Lactatienummer", "Lactation number")
  val inMilk: String get() = t("In melk", "In milk")
  val lastCalving: String get() = t("Laatst gekalfd", "Last calving")
  val fertility: String get() = t("Vruchtbaarheid", "Fertility")
  val pregnantSince: String get() = t("Drachtig sinds", "Pregnant for")
  val expectedCalving: String get() = t("Verwacht te kalven", "Expected to calve")
  val dryOff: String get() = t("Droogzetten", "Dry off")
  val sinceInsemination: String get() = t("Sinds inseminatie", "Since insemination")
  val sinceHeat: String get() = t("Sinds tochtigheid", "Since heat")
  val inseminations: String get() = t("Inseminaties", "Inseminations")
  val doNotBreed: String get() = t("Niet insemineren", "Do not breed")
  fun insemination(type: String): String = when (type) {
    "ai" -> t("KI", "AI")
    "diy" -> t("Zelf geïnsemineerd", "Own insemination")
    "bull" -> t("Stier", "Bull")
    "embryo" -> t("Embryo", "Embryo")
    else -> t("Inseminatie", "Insemination")
  }
  val checks: String get() = t("Drachtcontroles", "Pregnancy checks")
  fun check(result: String): String = when (result) {
    "pregnant" -> t("Drachtig", "Pregnant")
    "notPregnant" -> t("Niet drachtig", "Not pregnant")
    else -> t("Onduidelijk", "Unclear")
  }
  val identity: String get() = t("Gegevens", "Identity")
  val number: String get() = t("Nummer", "Number")
  val lifeNumber: String get() = t("Levensnummer", "Life number")
  val workNumber: String get() = t("Werknummer", "Work number")
  val responder: String get() = t("Responder", "Responder")
  val born: String get() = t("Geboren", "Born")

  // ---- adding a machine or a server ----------------------------------------------------
  val connections: String get() = t("Verbindingen", "Connections")
  val addHelp: String get() = t("Een robot, een server of een andere Agrigate", "A robot, a server or another Agrigate")
  val whatConnect: String get() = t("Wat wil je verbinden?", "What do you want to connect?")
  val whatConnectHelp: String get() = t("Je kunt er later meer toevoegen, bij Instellingen.", "You can add more later, in Settings.")
  val groupManure: String get() = t("Mest", "Manure")
  val groupMilking: String get() = t("Melken en veestapel", "Milking and herd")
  val groupElsewhere: String get() = t("Al ingesteld op een ander apparaat", "Already set up on another device")
  fun overBluetooth(kind: MachineKind): String = kind(kind) + t(", via Bluetooth", ", over Bluetooth")
  val kindServer: String get() = t("De server van je bedrijf: melkrobots en veestapel", "Your farm's server: milking robots and herd")
  val kindService: String get() = t("Via internet: inseminaties, dracht, tocht en afkalven", "Over the internet: inseminations, pregnancy, heat and calving")
  val kindLive: String get() = t("Melkrobot: welke koe er nu in staat", "Milking robot: which cow is in it now")
  val kindHere: String get() = t("Op de computer van de melkstal zelf", "On the milking parlour's own computer")
  val kindAnother: String get() = t("Knoppen of een computer die al met je machines verbonden is", "Buttons or a computer already connected to your machines")
  val anotherAgrigate: String get() = t("Een andere Agrigate", "Another Agrigate")
  val address: String get() = t("Adres", "Address")
  val serverAddressHelp: String get() = t("Het adres van de server op je bedrijfsnetwerk.", "The server's address on your farm's network.")
  val robotAddressHelp: String get() = t("Het adres van de robot op je bedrijfsnetwerk.", "The robot's address on your farm's network.")
  val fileAddressHelp: String get() = t("De map waar het bestand in staat, of het bestand zelf.", "The folder the file is in, or the file itself.")
  val usbAddressHelp: String get() = t("De USB-hub waar de adapter aan zit, zoals \\\\.\\USBPcap1.", "The USB hub the adapter is on, such as \\\\.\\USBPcap1.")
  val findItself: String get() = t("Automatisch zoeken", "Find automatically")
  val findItselfHelp: String get() = t("Zet uit om de locatie zelf in te vullen.", "Switch off to enter the location yourself.")
  // the programs of this computer itself, connected together
  fun hereLead(app: String): String = t("$app verbindt hiermee op de computer waar je nu op werkt.", "$app connects to these on the computer you are using now.")
  fun hereTitle(animals: Boolean): String = if (animals) herd else kind(MachineKind.Gate)
  fun hereReads(program: String, animals: Boolean): String =
    if (animals) t("$program: nummer en naam van elke koe", "$program: every cow's number and name")
    else t("$program: welke koe erdoorheen gaat", "$program: which cow goes through")
  val hereTogether: String get() = t(
    "De poort herkent alleen het respondernummer, de veestapel weet welke koe dat is. Laat ze dus allebei aan.",
    "The gate only recognises the responder number, the herd knows which cow that is. So keep both on.",
  )
  fun hereConnected(animals: Int): String = t("Verbonden, ${herdOf(animals)} gevonden", "Connected, found ${herdOf(animals)}")
  fun hereConnected(gate: Boolean): String =
    if (gate) t("Verbonden", "Connected") else t("Verbonden, de poort verschijnt zodra er een koe langskomt", "Connected, the gate shows up once a cow passes")
  // what a computer does when the window is closed
  fun backgroundTitle(app: String): String = t("$app altijd aan laten?", "Keep $app on?")
  fun backgroundLead(app: String): String = t(
    "Je machines zijn alleen verbonden zolang $app draait. Je past dit later aan bij Instellingen.",
    "Your machines are only connected while $app runs. You can change this later in Settings.",
  )
  val shareHelp: String get() = t(
    "Je telefoon en andere programma's, zoals een camera, kunnen verbinden. Adres en code staan bij Instellingen.",
    "Your phone and other programs, such as a camera, can connect. The address and code are in Settings.",
  )
  fun administratorHelp(app: String): String = t(
    "Windows staat deze verbindingen alleen een beheerder toe. $app start daarom opnieuw, en Windows vraagt dan om je toestemming.",
    "Windows only allows these connections for an administrator. $app therefore restarts, and Windows asks for your permission.",
  )
  val saveAndRestart: String get() = t("Opslaan en opnieuw starten", "Save and restart")
  val sameMachine: String get() = t("Zelfde machine als", "Same machine as")
  val noOther: String get() = t("Geen andere", "No other")
  val dataTitle: String get() = t("Gegevens van deze verbinding", "Data from this connection")
  val dataHelp: String get() = t(
    "Geeft een andere verbinding dezelfde gegevens, zet ze dan bij één van de twee uit.",
    "If another connection gives the same data, switch it off for one of the two.",
  )
  fun reads(what: String): String = when (what) {
    "machines" -> machines
    "animals" -> herd
    "presence" -> t("Welk dier waar is", "Which animal is where")
    else -> what
  }
  val anotherHelp: String get() = t(
    "Het adres van de knoppen of de computer. Bij de meeste kun je ook de QR-code scannen.",
    "The address of the buttons or the computer. Most of them also show a QR code to scan.",
  )
  val user: String get() = t("Gebruikersnaam", "User name")
  val userOrKeyHelp: String get() = t("Leeg laten als je een licentiesleutel of token gebruikt.", "Leave empty when you use a licence key or token.")
  // a service on the internet
  fun serviceUserHelp(service: String): String = t("Waarmee je inlogt bij $service.", "What you log in to $service with.")
  fun passwordOnce(app: String): String = t(
    "Je hoeft maar één keer in te loggen. Daarna bewaart $app je wachtwoord niet meer.",
    "You only log in once. After that $app does not keep your password.",
  )
  val loggedIn: String get() = t("Ingelogd", "Logged in")
  fun farmField(what: String): String = when (what) {
    "customerNumber" -> t("Klantnummer", "Customer number")
    "ubn" -> "UBN"
    else -> what
  }
  fun farmFieldHelp(what: String, service: String): String = when (what) {
    "customerNumber" -> t("Je klantnummer bij $service, zoals NL_123456. Alleen nodig als $service dat niet zelf zegt.", "Your customer number at $service, such as NL_123456. Only needed when $service does not say so itself.")
    "ubn" -> t("Van de plek waar de koeien staan. Alleen nodig als $service er meer van je kent.", "Of the place where the cows are. Only needed when $service knows more of yours.")
    else -> farmField(what)
  }
  val password: String get() = t("Wachtwoord", "Password")
  val passwordOrKey: String get() = t("Wachtwoord, licentiesleutel of token", "Password, licence key or token")
  val accessCode: String get() = t("Toegangscode", "Access code")
  val tokenHelp: String get() = t(
    "De toegangscode van die Agrigate; bij de knoppen is dat de pincode van de robot.",
    "That Agrigate's access code; for the buttons it is the robot's PIN.",
  )
  val codeHelp: String get() = t(
    "De toegangscode staat bij Instellingen in de app op de computer, onder Webpagina en API.",
    "The access code is in the Settings of the app on the computer, under Web page and API.",
  )
  val codeWrong: String get() = t("Toegangscode klopt niet", "Wrong access code")
  val ownCodeHelp: String get() = t("Leeg laten: alleen programma's op deze computer kunnen verbinden.", "Leave empty: only programs on this computer can connect.")
  val changeCode: String get() = t("Toegangscode wijzigen", "Change access code")
  val noCode: String get() = t("Niet ingesteld", "Not set")
  fun added(name: String): String = t("$name is toegevoegd", "$name was added")
  fun foundThere(machines: Int, animals: Int): String = t(
    (if (machines == 1) "1 machine" else "$machines machines") + " en ${herdOf(animals)} gevonden.",
    "Found " + (if (machines == 1) "1 machine" else "$machines machines") + " and ${herdOf(animals)}.",
  )
  val refreshAll: String get() = t("Alles verversen", "Refresh everything")
  fun removeQ(name: String): String = t("$name verwijderen?", "Remove $name?")
  val removeBody: String get() = t(
    "De verbinding verdwijnt uit de app en uit je widgets. Op de machine zelf verandert niets.",
    "The connection disappears from the app and your widgets. Nothing changes on the machine itself.",
  )
}
