// The iOS app: SwiftUI on the shared Kotlin module (Shared.framework). It draws what the shared
// ui/Shell.kt says there is to see, as the Compose app does, and decides nothing.
//
// The demo (UI tests, screenshots): environment AGRIGATE_DEMO="setup=done farm=on", or the launch
// argument -demo "<words>" (the words: shared app/AppStart.kt).
import Shared
import SwiftUI
import UserNotifications
import WidgetKit

/// The shared texts: `tr.cancel`, `tr.routeStarted(title: "A")`.
var tr: Tr { TextsKt.tr }

@main
struct AgrigateApp: App {
  @StateObject private var model = Model()
  var body: some Scene {
    WindowGroup { RootView().environmentObject(model).tint(C.primary) }
  }
}

/// A screen over the first.
struct Place: Hashable {
  let key: String
  let depth: Int
}

@MainActor final class Model: ObservableObject {
  let shell: Shell
  private let isDemo: Bool
  @Published private(set) var now: Display
  /// The screens over the first, the way NavigationStack wants them.
  @Published private(set) var trail: [Place] = []
  @Published private(set) var toast: String?
  // as they were drawn last: what slides away, or lies under another screen, is still to be seen
  private var last: [Place: Display] = [:]
  private(set) var root: Display
  private(set) var sheet: Shared.RunSheet?
  private(set) var dialog: (any Shared.Dialog)?
  private var toasted: Int32 = 0
  private var fading: Task<Void, Never>?
  private var watching: (any Shared.Cancellable)?

  init() {
    let args = ProcessInfo.processInfo.arguments
    var demo = ProcessInfo.processInfo.environment["AGRIGATE_DEMO"]
    if let i = args.firstIndex(of: "-demo") { demo = i + 1 < args.count ? args[i + 1] : "" }
    isDemo = demo != nil
    shell = IosKt.startApp(demo: demo) { WidgetCenter.shared.reloadAllTimelines() }
    let d = shell.display.value as! Display
    now = d
    root = d
    watching = shell.watch { [weak self] d in self?.show(d) }   // on the main thread
  }

  private func show(_ d: Display) {
    now = d
    if let s = d.sheet { sheet = s }
    if let q = d.dialog { dialog = q }
    let place = Place(key: d.key, depth: Int(d.depth))
    if place.depth == 0 { root = d } else { last[place] = d }
    let to = trail.filter { $0.depth < place.depth } + (place.depth == 0 ? [] : [place])
    if to != trail { trail = to }
    if let t = d.toast, t.id != toasted {
      toasted = t.id
      toast = t.text
      fading?.cancel()
      fading = Task {
        try? await Task.sleep(nanoseconds: 3_000_000_000)
        if !Task.isCancelled { toast = nil }
      }
    }
  }

  /// nil: the first.
  func display(at place: Place?) -> Display? { place == nil ? root : last[place!] }

  /// The first screen's page, also while others are over it.
  var first: Shared.Page? { now.first ?? root.page }

  /// The trail for NavigationStack: a swipe from the edge or the back button makes it shorter.
  var path: Binding<[Place]> {
    Binding(get: { self.trail }, set: { left in
      let gone = self.trail.count - left.count
      guard gone > 0 else { return }
      self.trail = left
      for _ in 0..<gone { _ = self.shell.back() }
    })
  }

  func phase(_ p: ScenePhase) {
    if p == .active { _ = shell.front(on: true) }
    guard p == .background else { return }
    // the time to give a robot back what it is owed
    var task = UIBackgroundTaskIdentifier.invalid
    task = UIApplication.shared.beginBackgroundTask { UIApplication.shared.endBackgroundTask(task) }
    shell.leave { UIApplication.shared.endBackgroundTask(task) }
  }

  /// Until what was pulled down is read.
  func refreshed() async {
    repeat { try? await Task.sleep(nanoseconds: 150_000_000) } while !Task.isCancelled && (now.page?.refresh?.busy ?? false)
  }

  /// So that a widget can tell what went wrong; iOS asks only once.
  func allowNotices() async {
    if !isDemo { _ = try? await UNUserNotificationCenter.current().requestAuthorization(options: [.alert, .sound]) }
  }
}

struct RootView: View {
  @EnvironmentObject var model: Model
  @Environment(\.scenePhase) private var phase
  @Environment(\.horizontalSizeClass) private var width

  var body: some View {
    ZStack(alignment: .bottom) {
      if width == .regular, let first = model.first {
        // room for two: the first screen keeps its place, what is opened comes next to it
        HStack(spacing: 0) {
          NavigationStack { PageScreen(p: first) }.frame(width: 380)
          Divider().ignoresSafeArea()
          stack { AppLogo(size: 120).opacity(0.12).frame(maxWidth: .infinity, maxHeight: .infinity).background(C.surface) }
        }
      } else {
        stack { ScreenAt(place: nil) }
      }
      if let t = model.toast { ToastView(text: t).transition(.move(edge: .bottom).combined(with: .opacity)) }
    }
    .animation(.easeOut(duration: 0.2), value: model.toast)
    .background(C.surface.ignoresSafeArea())
    .sheet(isPresented: Binding(get: { model.now.sheet != nil }, set: { if !$0 { model.now.sheet?.close?() } })) {
      if let s = model.sheet { RouteSheet(s: s) }
    }
    .dialogs(model, active: model.now.sheet == nil)
    .onAppear { model.phase(phase) }
    .onChange(of: phase) { model.phase($0) }
    // the QR code of the buttons, or of a computer that shares its farm, seen by the camera
    .onOpenURL { url in Task { _ = try? await model.shell.openLink(link: url.absoluteString) } }
    .task(id: model.root.welcome == nil) { if model.root.welcome == nil { await model.allowNotices() } }
  }

  private func stack<Root: View>(@ViewBuilder _ root: () -> Root) -> some View {
    NavigationStack(path: model.path) {
      root().navigationDestination(for: Place.self) { ScreenAt(place: $0) }
    }
  }
}

private struct ScreenAt: View {
  @EnvironmentObject var model: Model
  let place: Place?
  var body: some View {
    let d = model.display(at: place)
    if let p = place == nil ? model.first : d?.page {
      PageScreen(p: p)
    } else if let w = d?.welcome {
      WelcomeScreen(w: w)
    } else if let v = d?.panel {
      PanelScreen(v: v)
    }
  }
}

/// A short message at the bottom.
private struct ToastView: View {
  let text: String
  var body: some View {
    Text(text).font(.system(size: scaled(15), weight: .semibold)).foregroundStyle(C.inverseOnSurface)
      .padding(.horizontal, Space.l).padding(.vertical, 14)
      .frame(maxWidth: 640, alignment: .leading)
      .background(C.inverseSurface, in: RoundedRectangle(cornerRadius: Radii.m, style: .continuous))
      .padding(.horizontal, Space.l).padding(.bottom, Space.s)
      .testId("toast")
  }
}
