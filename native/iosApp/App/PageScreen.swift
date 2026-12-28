// A page: its top, its blocks one under the other, and the buttons that stay in view.
import Shared
import SwiftUI

extension View {
  func testId(_ id: String) -> some View { accessibilityIdentifier(id) }

  /// Of what holds other test ids: it stays a container, so that its children keep theirs (an identifier on
  /// a plain stack is handed down to every child and hides theirs).
  func screenId(_ id: String) -> some View { accessibilityElement(children: .contain).accessibilityIdentifier(id) }

  /// In a wide window a page stays as wide as reads well, in the middle.
  func column() -> some View { frame(maxWidth: 640).frame(maxWidth: .infinity) }
}

struct PageScreen: View {
  @EnvironmentObject var model: Model
  let p: Shared.Page

  var body: some View {
    pulled {
      ScrollViewReader { list in
        ScrollView {
          LazyVStack(spacing: 0) {
            if let h = p.header { HeaderView(h: h) }
            if p.progress != nil {
              Text(p.title).font(.system(size: scaled(28), weight: .heavy)).kerning(-0.5).accessibilityAddTraits(.isHeader)
                .frame(maxWidth: .infinity, alignment: .leading).padding(.horizontal, Space.xl).padding(.top, Space.l).column()
            }
            if !p.lead.isEmpty {
              Text(p.lead).font(.system(size: scaled(16))).foregroundStyle(C.onSurfaceVariant)
                .frame(maxWidth: .infinity, alignment: .leading).padding(.horizontal, Space.xl).padding(.vertical, Space.s).column()
            }
            ForEach(numbered) { BlockView(b: $0.block) }
          }
          .padding(.bottom, Space.xxl)
        }
        .scrollDismissesKeyboard(.interactively)
        .onChange(of: p.scroll?.id) { _ in
          if let to = p.scroll?.to { withAnimation { list.scrollTo("\(to)", anchor: .top) } }
        }
      }
    }
    .background(C.surface)
    .safeAreaInset(edge: .bottom, spacing: 0) { if !p.buttons.isEmpty { Buttons(all: p.buttons) } }
    .modifier(Top(p: p))
    .screenId(p.id)
  }

  /// A field is the same one wherever it moves to: what is typed in it stays.
  private struct Numbered: Identifiable {
    let id: String
    let block: any Block
  }
  private var numbered: [Numbered] { p.blocks.enumerated().map { i, b in Numbered(id: (b as? Shared.Field)?.testId ?? "\(i)", block: b) } }

  @ViewBuilder private func pulled<Content: View>(@ViewBuilder _ content: () -> Content) -> some View {
    if let r = p.refresh {
      content().refreshable {
        r.start()
        await model.refreshed()
      }
    } else {
      content()
    }
  }
}

// MARK: the top

/// The navigation bar; red over a farm or a machine.
private struct Top: ViewModifier {
  let p: Shared.Page
  func body(content: Content) -> some View {
    let red = p.header != nil
    content
      .navigationTitle(p.title)
      .navigationBarTitleDisplayMode(.inline)
      .toolbarBackground(red ? Brand.red : C.surface, for: .navigationBar)
      .toolbarBackground(red ? .visible : .automatic, for: .navigationBar)
      .toolbarColorScheme(red ? .dark : nil, for: .navigationBar)
      .toolbar {
        ToolbarItem(placement: .principal) {
          HStack(spacing: 8) {
            if let progress = p.progress {
              ProgressBar(value: progress.doubleValue, height: 5).frame(width: 180).animation(.easeOut(duration: 0.4), value: progress.doubleValue)
            } else {
              if !p.back { AppLogo(size: 24, inverse: true) }
              Text(p.title).font(.system(size: 17, weight: .bold)).foregroundStyle(red ? Color.white : C.onSurface).lineLimit(1)
            }
          }
        }
        ToolbarItemGroup(placement: .navigationBarTrailing) {
          ForEach(p.tools, id: \.testId) { a in
            Button(action: a.tap) { (a.glyph ?? .app).image.foregroundStyle(red ? Color.white : C.primary) }
              .disabled(!a.enabled).accessibilityLabel(a.label).testId(a.testId)
          }
        }
      }
  }
}

/// The red top of a farm or a machine, with a card of facts over its edge.
private struct HeaderView: View {
  let h: Shared.Header
  var body: some View {
    ZStack(alignment: .bottom) {
      VStack(spacing: 0) {
        VStack(alignment: .leading, spacing: 0) {
          Text(h.name).font(.system(size: scaled(30), weight: .heavy)).kerning(-0.6).lineLimit(2).accessibilityAddTraits(.isHeader)
          if !h.note.isEmpty { Text(h.note).font(.system(size: scaled(13.5))).opacity(0.75).padding(.top, 2) }
          PillView(p: h.pill).padding(.top, Space.m)
        }
        .foregroundStyle(.white)
        .padding(.horizontal, Space.gutter).padding(.top, Space.m).padding(.bottom, h.facts.isEmpty ? Space.xl : 72)
        .frame(maxWidth: .infinity, alignment: .leading).column()
        .background(LinearGradient(colors: [Brand.red, Brand.redDeep], startPoint: .top, endPoint: .bottom))
        // pulled down there is no gap under the bar
        .background(alignment: .top) { Brand.red.frame(height: 500).offset(y: -500) }
        if !h.facts.isEmpty { Color.clear.frame(height: 52) }
      }
      if !h.facts.isEmpty { FactsView(facts: h.facts).padding(.horizontal, Space.gutter).column() }
    }
  }
}

/// How it is. What is wrong stands out: white instead of a shade of the red.
private struct PillView: View {
  let p: Shared.Pill
  var body: some View {
    let wrong = p.tone == .error
    Button { p.tap?() } label: {
      HStack(spacing: 8) {
        if p.busy {
          ProgressView().tint(.white).scaleEffect(0.7).frame(width: 12, height: 12)
        } else if wrong {
          Glyph.error.image.font(.system(size: scaled(13), weight: .bold))
        } else {
          Dot(color: p.tone == .ok ? Color(hex: 0x7EF0A6) : p.tone == .warn ? Color(hex: 0xFFD27A) : .white.opacity(0.6))
        }
        Text(p.text).font(.system(size: scaled(13.5), weight: .semibold)).multilineTextAlignment(.leading)
        if p.tap != nil { Glyph.refresh.image.font(.system(size: scaled(12), weight: .semibold)).opacity(0.8) }
      }
      .foregroundStyle(wrong ? Brand.red : Color.white)
      .padding(.leading, 11).padding(.trailing, 12).padding(.vertical, 7)
      .background(wrong ? Color.white : Color.white.opacity(0.16), in: Capsule())
    }
    .buttonStyle(PressStyle())
    .disabled(p.tap == nil)
    .testId("home-pill")
  }
}

private struct FactsView: View {
  let facts: [Shared.Fact]
  var body: some View {
    HStack(spacing: 0) {
      ForEach(Array(facts.enumerated()), id: \.element.testId) { i, f in
        if i > 0 { Rectangle().fill(C.outlineVariant).frame(width: 1).padding(.vertical, 20) }
        Button { f.tap?() } label: {
          VStack(spacing: 6) {
            Text(f.label).font(.system(size: scaled(12.5))).foregroundStyle(C.onSurfaceVariant).lineLimit(1).minimumScaleFactor(0.6)
            HStack(spacing: 6) {
              if let t = f.tone { Dot(color: toneColors(t).0) }
              Text(f.value).font(.system(size: scaled(20), weight: .heavy)).monospacedDigit().kerning(-0.3).foregroundStyle(C.onSurface)
                .lineLimit(1).minimumScaleFactor(0.55)
              if f.tap != nil { Image(systemName: "chevron.right").font(.system(size: scaled(12), weight: .bold)).foregroundStyle(C.onSurfaceVariant) }
            }
          }
          .padding(.horizontal, Space.s)
          .frame(maxWidth: .infinity, maxHeight: .infinity)
          .contentShape(Rectangle())
        }
        .buttonStyle(PressStyle())
        .disabled(f.tap == nil)
        .testId(f.testId)
      }
    }
    .frame(height: max(92, scaled(92)))
    .background(C.containerLow, in: RoundedRectangle(cornerRadius: Radii.l, style: .continuous))
    .shadow(color: .black.opacity(0.08), radius: 12, y: 8)
  }
}

/// A button that is off keeps its colours: what is in it says so where that matters (.plain greys it out).
struct PressStyle: ButtonStyle {
  func makeBody(configuration: Configuration) -> some View { configuration.label.opacity(configuration.isPressed ? 0.6 : 1) }
}

// MARK: the bottom

/// The one to press at the right, over what is left.
private struct Buttons: View {
  let all: [Shared.Action]
  var body: some View {
    HStack(spacing: Space.m) {
      ForEach(all.filter { !$0.primary }, id: \.testId) { a in
        Button(a.label, action: a.tap).font(.system(size: scaled(16), weight: .bold)).frame(minHeight: 44).disabled(!a.enabled).testId(a.testId)
      }
      ForEach(all.filter { $0.primary }, id: \.testId) { ActionButton(a: $0) }
    }
    .padding(.horizontal, Space.xl).padding(.vertical, Space.m).column()
    .background(C.surface)
  }
}
