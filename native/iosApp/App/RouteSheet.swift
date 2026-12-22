// The sheet of one route (shared ui/Run.kt): slide to start, how far it is, how it ended.
import Shared
import SwiftUI

struct RouteSheet: View {
  @EnvironmentObject var model: Model
  let s: Shared.RunSheet

  var body: some View {
    ScrollView {
      VStack(alignment: .leading, spacing: 0) {
        HStack(spacing: Space.l) {
          RouteBadge(letter: s.route, size: 56)
          VStack(alignment: .leading, spacing: 2) {
            Text(s.title).font(.system(size: scaled(24), weight: .heavy)).kerning(-0.3).lineLimit(2)
            Text(s.subtitle).font(.system(size: scaled(15))).foregroundStyle(C.onSurfaceVariant).testId("run-subtitle")
          }
        }
        .padding(.bottom, Space.xl)
        ForEach(s.facts, id: \.id) { f in
          HStack(spacing: Space.m) {
            if let g = f.glyph { Tile(glyph: g) }
            Text(f.title).font(.system(size: scaled(14.5))).foregroundStyle(C.onSurface).fixedSize(horizontal: false, vertical: true)
          }
          .padding(.bottom, Space.m)
        }
        if let a = s.slide { SlideToConfirm(label: a.label, onConfirmed: a.tap).padding(.top, Space.m).testId(a.testId) }
        if let a = s.dry {
          Button(action: a.tap) {
            Label(a.label, systemImage: (a.glyph ?? .science).symbol).font(.system(size: scaled(16), weight: .bold)).frame(maxWidth: .infinity, minHeight: 48)
          }
          .padding(.top, Space.s).testId(a.testId)
        }
        if let u = s.progress {
          UnderwayView(u: u).screenId("run-progress")
          HStack(spacing: Space.s) {
            Glyph.phone.image.font(.system(size: scaled(14)))
            Text(s.keepOpen).font(.system(size: scaled(13)))
          }
          .foregroundStyle(C.onSurfaceVariant).padding(.top, Space.m)
        }
        if let r = s.result { ResultView(r: r).id(r.title) }
        VStack(spacing: Space.s) { ForEach(s.buttons, id: \.testId) { ActionButton(a: $0) } }.padding(.top, Space.xl)
      }
      .padding(Space.xl).column()
      .animation(.easeOut(duration: 0.22), value: s.result?.title)
    }
    .background(C.containerLow)
    .presentationDetents([.medium, .large])
    .presentationDragIndicator(.visible)
    .interactiveDismissDisabled(s.close == nil)
    .screenId("run-sheet")
    .dialogs(model)
    .onChange(of: s.result?.title) { title in
      if title != nil { UINotificationFeedbackGenerator().notificationOccurred(s.result?.ok == true ? .success : .error) }
    }
  }
}

private struct ResultView: View {
  let r: Shared.RunSheet.Result
  @State private var details = false
  var body: some View {
    let (fg, bg) = toneColors(r.tone)
    VStack(spacing: 0) {
      r.glyph.image.font(.system(size: scaled(40), weight: .semibold)).foregroundStyle(fg)
        .frame(width: 84, height: 84).background(bg, in: Circle())
      Text(r.title).font(.system(size: scaled(24), weight: .heavy)).padding(.top, Space.l).testId("run-result-title")
      Text(r.body).font(.system(size: scaled(15))).foregroundStyle(C.onSurfaceVariant).padding(.top, Space.s)
      if !r.details.isEmpty {
        DisclosureGroup(isExpanded: $details) {
          VStack(alignment: .leading, spacing: 0) {
            ForEach(r.done, id: \.self) { StepLine(icon: "checkmark", color: C.ok, text: $0) }
            if !r.stopped.isEmpty { StepLine(icon: "xmark", color: C.error, text: r.stopped) }
            if !r.message.isEmpty { Text(r.message).font(.system(size: scaled(13))).foregroundStyle(C.onSurfaceVariant).padding(.top, 6) }
          }
          .multilineTextAlignment(.leading).frame(maxWidth: .infinity, alignment: .leading).padding(.top, Space.s)
        } label: {
          Text(r.details).font(.system(size: scaled(14), weight: .bold)).foregroundStyle(C.onSurfaceVariant)
        }
        .padding(.top, Space.m).screenId("run-details")
      }
    }
    .multilineTextAlignment(.center).frame(maxWidth: .infinity)
    .screenId("run-result")
  }
}

/// Dragged to the end it starts: that does not happen by accident, and this makes a robot drive. VoiceOver gets a
/// plain tap.
private struct SlideToConfirm: View {
  let label: String
  let onConfirmed: () -> Void
  @State private var x: CGFloat = 0
  @State private var done = false
  private let h: CGFloat = 64

  var body: some View {
    GeometryReader { g in
      let maxX = max(g.size.width - h, 1)
      let p = min(max(x / maxX, 0), 1)
      ZStack(alignment: .leading) {
        Capsule().fill(C.primaryContainer)
        HStack(spacing: 6) {
          Text(label).font(.system(size: scaled(16), weight: .heavy)).foregroundStyle(C.onPrimaryContainer).lineLimit(1).minimumScaleFactor(0.6)
          Image(systemName: "chevron.right.2").foregroundStyle(C.onPrimaryContainer.opacity(0.6))
        }
        .frame(maxWidth: .infinity).padding(.leading, h).padding(.trailing, Space.l).opacity(1 - p)
        Capsule().fill(C.primary.opacity(0.25 * p)).frame(width: x + h)
        Circle().fill(C.primary).padding(5)
          .overlay(Image(systemName: "play.fill").font(.system(size: 24)).foregroundStyle(.white))
          .frame(width: h, height: h)
          .shadow(color: .black.opacity(0.2), radius: 3, y: 2)
          .offset(x: x)
          .gesture(
            DragGesture()
              .onChanged { d in if !done { x = min(max(d.translation.width, 0), maxX) } }
              .onEnded { _ in
                guard !done else { return }
                if x >= maxX * 0.9 {
                  x = maxX
                  done = true
                  UIImpactFeedbackGenerator(style: .medium).impactOccurred()
                  onConfirmed()
                } else {
                  withAnimation(.easeOut(duration: 0.25)) { x = 0 }
                }
              }
          )
          .accessibilityIdentifier("slide-thumb")
      }
    }
    .frame(height: h)
    .accessibilityElement(children: .ignore)
    .accessibilityLabel(label)
    .accessibilityAddTraits(.isButton)
    .accessibilityAction { onConfirmed() }
  }
}
