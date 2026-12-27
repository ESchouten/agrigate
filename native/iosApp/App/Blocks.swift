// The parts a page is made of: rows, notes, fields and what else a shared Block can be.
import Shared
import SwiftUI

struct BlockView: View {
  let b: any Shared.Block
  var body: some View {
    if let l = b as? Shared.Rows {
      ListView(l: l)
    } else if let f = b as? Shared.Field {
      FieldView(f: f).padding(.top, Space.m).padding(.horizontal, Space.gutter).column()
    } else if let n = b as? Shared.Note {
      NoteView(n: n).padding(.top, Space.l).padding(.horizontal, Space.gutter).column()
    } else if let e = b as? Shared.Empty {
      NothingView(e: e).padding(.horizontal, Space.gutter).column()
    } else if let u = b as? Shared.Underway {
      UnderwayView(u: u).padding(.top, Space.xl).padding(.horizontal, Space.gutter).column()
    } else if let r = b as? Shared.Radar {
      RadarView(r: r).padding(.horizontal, Space.gutter).column()
    } else if let p = b as? Shared.Press {
      ActionButton(a: p.action).padding(.top, Space.xl).padding(.horizontal, Space.gutter).column()
    } else if let d = b as? Shared.Drawn {
      DrawingView(d: d.drawing, says: d.says).testId(d.testId).padding(.top, Space.l).padding(.horizontal, Space.gutter).column()
    } else if let q = b as? Shared.Qr {
      QrView(q: q).padding(.top, Space.l)
    }
  }
}

// MARK: lists

/// A list under its title. Drawn row by row, as the herd can be hundreds.
private struct ListView: View {
  let l: Shared.Rows
  var body: some View {
    Group {
      if l.title.isEmpty { Color.clear.frame(height: Space.l) } else { title }
      ForEach(Array(l.rows.enumerated()), id: \.offset) { i, r in
        if l.cards { CardView(r: r).padding(.top, i == 0 ? 0 : Space.m) } else { RowView(r: r, first: i == 0, last: i == l.rows.count - 1) }
      }
      if !l.footer.isEmpty {
        if l.rows.isEmpty {
          HStack(alignment: .top, spacing: Space.m) {
            Glyph.visibility.image.foregroundStyle(C.onSurfaceVariant)
            Text(l.footer).font(.system(size: scaled(14.5))).foregroundStyle(C.onSurface).frame(maxWidth: .infinity, alignment: .leading)
          }
          .padding(Space.l).background(C.container, in: RoundedRectangle(cornerRadius: Radii.m, style: .continuous))
        } else {
          Text(l.footer).font(.system(size: scaled(13))).foregroundStyle(C.onSurfaceVariant)
            .frame(maxWidth: .infinity, alignment: .leading).padding(.horizontal, Space.xs).padding(.top, Space.s)
        }
      }
    }
    .padding(.horizontal, Space.gutter).column()
  }

  private var title: some View {
    HStack {
      Text(l.title.uppercased()).font(.system(size: scaled(12.5), weight: .heavy)).kerning(0.8).foregroundStyle(C.onSurfaceVariant)
        .accessibilityAddTraits(.isHeader)
      Spacer()
      if let a = l.action { Button(a.label, action: a.tap).fontWeight(.bold).testId(a.testId) }
    }
    .frame(minHeight: 24).padding(.leading, Space.xs).padding(.top, Space.xl).padding(.bottom, Space.s)
  }
}

/// The look of a card: no shadow, a hairline around it. Of a card in pieces this is the one that is first, last,
/// both or between.
private struct Piece: ViewModifier {
  var first = true
  var last = true
  var chosen = false
  func body(content: Content) -> some View {
    let r = Radii.l, top = first ? r : 0, bottom = last ? r : 0
    content
      .background(chosen ? C.primaryContainer : C.containerLow)
      .overlay {
        RoundedRectangle(cornerRadius: r, style: .continuous).strokeBorder(chosen ? C.primary : C.outlineVariant.opacity(0.7), lineWidth: 1)
          .padding(.top, first ? 0 : -2 * r).padding(.bottom, last ? 0 : -2 * r).allowsHitTesting(false)
      }
      .clipShape(UnevenRoundedRectangle(topLeadingRadius: top, bottomLeadingRadius: bottom, bottomTrailingRadius: bottom, topTrailingRadius: top, style: .continuous))
  }
}

/// A row that can be tapped is a button. A switch in it stays outside the button: inside it, accessibility makes
/// one of the two and a tap on the row also flips the switch.
private struct Tappable<Face: View>: View {
  let r: Shared.Row
  @ViewBuilder let face: () -> Face
  var body: some View {
    if let tap = r.tap {
      Button(action: tap) { face().contentShape(Rectangle()) }.buttonStyle(PressStyle()).disabled(!r.enabled).testId(r.testId)
    } else {
      face().accessibilityElement(children: .combine).testId(r.testId)
    }
  }
}

struct RowView: View {
  let r: Shared.Row
  let first: Bool
  let last: Bool
  /// A fact: what it is and its value, without a picture.
  private var plain: Bool { r.glyph == nil && r.badge == nil && r.subtitle.isEmpty && !r.value.isEmpty }

  var body: some View {
    HStack(spacing: 0) {
      Tappable(r: r) {
        HStack(spacing: Space.l) {
          if let letter = r.badge { RouteBadge(letter: letter, size: 36, muted: r.muted) } else if let g = r.glyph { Tile(glyph: g, tone: r.checked ? .brand : r.tone) }
          VStack(alignment: .leading, spacing: 2) {
            Text(r.title).font(.system(size: scaled(16), weight: plain ? .regular : .semibold)).foregroundStyle(plain ? C.onSurfaceVariant : C.onSurface)
            if !r.subtitle.isEmpty {
              HStack(spacing: Space.xs) {
                if r.badge != nil, let g = r.glyph { g.image.font(.system(size: scaled(11), weight: .bold)).foregroundStyle(toneColors(r.tone ?? .neutral).0) }
                Text(r.subtitle).font(.system(size: scaled(13.5))).foregroundStyle(C.onSurfaceVariant)
              }
            }
          }
          .multilineTextAlignment(.leading).frame(maxWidth: .infinity, alignment: .leading)
          if !r.value.isEmpty {
            Text(r.value).font(.system(size: scaled(plain ? 16 : 14), weight: .semibold)).monospacedDigit().foregroundStyle(plain ? C.onSurface : C.onSurfaceVariant)
              .multilineTextAlignment(.trailing)
          }
          EndView(r: r)
        }
        .padding(.horizontal, Space.l).padding(.vertical, plain ? 14 : Space.m)
      }
      if let flip = r.flip {
        Toggle(r.title, isOn: Binding(get: { r.on?.boolValue ?? false }, set: { flip(KotlinBoolean(bool: $0)) }))
          .labelsHidden().tint(C.primary).disabled(!r.enabled).testId(r.testId + "-switch").padding(.trailing, Space.l)
      }
    }
    .overlay(alignment: .bottom) { if !last { Rectangle().fill(C.outlineVariant).frame(height: 1).padding(.leading, plain ? Space.l : 68) } }
    .modifier(Piece(first: first, last: last))
  }
}

/// A row that is a card of its own.
private struct CardView: View {
  let r: Shared.Row
  var body: some View {
    Tappable(r: r) {
      HStack(spacing: Space.l) {
        if let letter = r.badge { RouteBadge(letter: letter, muted: r.muted) } else if let g = r.glyph { Tile(glyph: g, tone: r.tone, size: 52) }
        VStack(alignment: .leading, spacing: 2) {
          Text(r.title).font(.system(size: scaled(17), weight: .bold)).foregroundStyle(C.onSurface).lineLimit(2)
          if !r.subtitle.isEmpty { Text(r.subtitle).font(.system(size: scaled(13.5))).foregroundStyle(r.checked ? C.onPrimaryContainer : C.onSurfaceVariant) }
        }
        .multilineTextAlignment(.leading).frame(maxWidth: .infinity, alignment: .leading)
        if !r.value.isEmpty { Text(r.value).font(.system(size: scaled(14), weight: .semibold)).monospacedDigit().foregroundStyle(C.onSurfaceVariant) }
        EndView(r: r)
      }
      .padding(.leading, Space.l).padding(.trailing, Space.m).padding(.vertical, Space.l)
    }
    .modifier(Piece(chosen: r.checked))
  }
}

/// What is at the right of a row.
private struct EndView: View {
  let r: Shared.Row
  var body: some View {
    if let play = r.play {
      Glyph.play.image.font(.system(size: scaled(20))).foregroundStyle(r.enabled ? C.primary : C.onSurfaceVariant)
        .frame(width: 48, height: 48).background(r.enabled ? C.primaryContainer : C.containerHigh, in: Circle()).accessibilityLabel(play)
    } else if r.busy {
      ProgressView()
    } else if r.checked {
      Image(systemName: "checkmark.circle.fill").foregroundStyle(C.primary)
    } else if r.tap != nil && r.flip == nil {
      Image(systemName: "chevron.right").font(.system(size: scaled(14), weight: .semibold)).foregroundStyle(C.onSurfaceVariant).opacity(r.enabled ? 1 : 0.4)
    }
  }
}

/// An icon in a soft square.
struct Tile: View {
  let glyph: Glyph
  var tone: Tone? = nil
  var size: CGFloat = 36
  var body: some View {
    let (fg, bg) = toneColors(tone ?? .neutral)
    if glyph == .app {
      AppLogo(size: size)
    } else {
      glyph.image.font(.system(size: size * 0.46, weight: .medium)).foregroundStyle(fg)
        .frame(width: size, height: size).background(bg, in: RoundedRectangle(cornerRadius: size * 0.3, style: .continuous))
    }
  }
}

struct Dot: View {
  let color: Color
  var body: some View { Circle().fill(color).frame(width: 8, height: 8) }
}

/// The app's mark: a play button in a ring. [inverse]: red on a white tile.
struct AppLogo: View {
  var size: CGFloat = 96
  var inverse = false
  var body: some View {
    Canvas { ctx, sz in
      let w = sz.width
      let tile = Path(roundedRect: CGRect(origin: .zero, size: sz), cornerRadius: w * 0.27, style: .continuous)
      let fg: Color = inverse ? Brand.red : .white
      if inverse {
        ctx.fill(tile, with: .color(.white))
      } else {
        ctx.fill(tile, with: .linearGradient(Gradient(colors: [Brand.redLight, Brand.red, Brand.redDeep]), startPoint: .zero, endPoint: CGPoint(x: w, y: w)))
      }
      let r = w * 0.29
      ctx.stroke(Path(ellipseIn: CGRect(x: w / 2 - r, y: w / 2 - r, width: 2 * r, height: 2 * r)), with: .color(fg), lineWidth: w * 0.065)
      var t = Path()
      t.move(to: CGPoint(x: w * 0.435, y: w * 0.375))
      t.addLine(to: CGPoint(x: w * 0.435, y: w * 0.625))
      t.addLine(to: CGPoint(x: w * 0.64, y: w * 0.50))
      t.closeSubpath()
      ctx.fill(t, with: .color(fg))
      ctx.stroke(t, with: .color(fg), style: StrokeStyle(lineWidth: w * 0.05, lineJoin: .round))
    }
    .frame(width: size, height: size)
    .accessibilityHidden(true)
  }
}

// MARK: buttons

/// A button over the full width, or a small one: filled when it is the one to press, else outlined.
struct ActionButton: View {
  let a: Shared.Action
  var small = false
  var body: some View {
    let shape = RoundedRectangle(cornerRadius: small ? 10 : Radii.m, style: .continuous)
    let color: Color = a.primary ? .white : a.danger ? C.error : C.onSurface
    Button(action: a.tap) {
      HStack(spacing: Space.s) {
        if a.busy { ProgressView().tint(color) } else if let g = a.glyph { g.image }
        Text(a.label).font(.system(size: scaled(small ? 14 : 16), weight: .bold))
      }
      .padding(.horizontal, small ? 14 : Space.m)
      .frame(maxWidth: small ? nil : .infinity, minHeight: small ? 40 : 54)
      .foregroundStyle(color)
      .background(a.primary ? C.primary : Color.clear, in: shape)
      .overlay { if !a.primary { shape.stroke(C.outlineVariant, lineWidth: 1.5) } }
      .contentShape(Rectangle())
    }
    .buttonStyle(PressStyle())
    .disabled(!a.enabled)
    .opacity(a.enabled ? 1 : 0.45)
    .testId(a.testId)
  }
}

// MARK: something to know

struct NoteView: View {
  let n: Shared.Note
  var body: some View {
    let (fg, bg) = toneColors(n.tone)
    HStack(alignment: n.close == nil ? .top : .center, spacing: Space.m) {
      n.glyph.image.foregroundStyle(fg)
      VStack(alignment: .leading, spacing: 2) {
        if !n.title.isEmpty { Text(n.title).fontWeight(.heavy) }
        if !n.text.isEmpty { Text(n.text).font(.system(size: scaled(14.5))).fixedSize(horizontal: false, vertical: true) }
        if !n.actions.isEmpty {
          HStack(spacing: Space.s) { ForEach(n.actions, id: \.testId) { ActionButton(a: $0, small: true) } }.padding(.top, 10)
        }
      }
      .foregroundStyle(C.onSurface).frame(maxWidth: .infinity, alignment: .leading)
      if let x = n.close {
        Button(action: x.tap) { (x.glyph ?? .close).image.font(.system(size: scaled(14), weight: .semibold)).foregroundStyle(C.onSurfaceVariant).frame(width: 40, height: 40) }
          .accessibilityLabel(x.label).testId(x.testId)
      }
      if n.tap != nil { Image(systemName: "chevron.right").font(.system(size: scaled(14), weight: .semibold)).foregroundStyle(C.onSurfaceVariant) }
    }
    .padding(.leading, Space.l).padding(.trailing, n.close == nil ? Space.l : Space.xs).padding(.vertical, Space.l)
    .background(bg, in: RoundedRectangle(cornerRadius: Radii.m, style: .continuous))
    .contentShape(Rectangle())
    .onTapGesture { n.tap?() }
    .screenId(n.testId)
    .accessibilityAddTraits(n.tap == nil ? [] : .isButton)
  }
}

private struct NothingView: View {
  let e: Shared.Empty
  var body: some View {
    VStack(spacing: Space.s) {
      e.glyph.image.font(.system(size: scaled(48))).foregroundStyle(C.onSurfaceVariant).padding(.bottom, Space.s)
      Text(e.title).font(.system(size: scaled(22), weight: .bold)).testId(e.testId)
      if !e.text.isEmpty { Text(e.text).foregroundStyle(C.onSurfaceVariant).frame(maxWidth: 420) }
      if let a = e.action { ActionButton(a: a).frame(maxWidth: 280).padding(.top, Space.l) }
    }
    .multilineTextAlignment(.center).padding(.top, 72)
  }
}

// MARK: a field

/// What is typed stays here; the page hears of it. [alone]: the only one there is, so without a label and with the
/// keyboard there at once. [done]: the keyboard's own button.
struct FieldView: View {
  let f: Shared.Field
  let alone: Bool
  let done: () -> Void
  @State private var text: String
  @State private var show = false
  @FocusState private var typing: Bool

  init(f: Shared.Field, alone: Bool = false, done: @escaping () -> Void = {}) {
    self.f = f
    self.alone = alone
    self.done = done
    _text = State(initialValue: f.value)
  }

  private var pin: Bool { f.kind == .pin }
  private var search: Bool { f.kind == .search }
  private var secret: Bool { pin || f.kind == .password }

  var body: some View {
    let hint = f.hint.isEmpty ? f.label : f.hint
    VStack(alignment: .leading, spacing: 6) {
      if !alone && !search && !f.label.isEmpty { Text(f.label).font(.system(size: scaled(13), weight: .semibold)).foregroundStyle(C.onSurfaceVariant).padding(.leading, Space.xs) }
      HStack(spacing: Space.s) {
        if search { Glyph.search.image.foregroundStyle(C.onSurfaceVariant) }
        Group {
          if secret && !show { SecureField(hint, text: $text) } else { TextField(hint, text: $text) }
        }
        .font(pin ? .system(size: scaled(24), weight: .bold) : .system(size: scaled(17)))
        .keyboardType(pin ? .numberPad : f.kind == .address ? .URL : f.kind == .password ? .asciiCapable : .default)
        .textInputAutocapitalization(f.kind == .text ? .sentences : .never)
        .autocorrectionDisabled(f.kind != .text)
        .submitLabel(search ? .search : .done)
        .onSubmit(done)
        .focused($typing)
        .accessibilityLabel(f.label)
        .testId(f.testId)
        if secret {
          Button { show.toggle() } label: { Image(systemName: show ? "eye.slash" : "eye") }.accessibilityLabel(show ? tr.hide : tr.show)
        } else if search && !text.isEmpty {
          Button { text = "" } label: { Image(systemName: "xmark.circle.fill").foregroundStyle(C.onSurfaceVariant) }.accessibilityLabel(tr.clear)
        }
      }
      .padding(.horizontal, Space.l).frame(minHeight: 54)
      .background(C.containerLow, in: RoundedRectangle(cornerRadius: Radii.m, style: .continuous))
      .overlay(RoundedRectangle(cornerRadius: Radii.m, style: .continuous).stroke(C.outlineVariant, lineWidth: 1))
      if !f.help.isEmpty { Text(f.help).font(.system(size: scaled(13))).foregroundStyle(C.onSurfaceVariant).padding(.horizontal, Space.xs).fixedSize(horizontal: false, vertical: true) }
    }
    .onAppear { if alone { typing = true } }
    .onChange(of: text) { typed in
      let digits = typed.filter(\.isNumber)
      if pin && digits != typed { text = digits } else { f.changed(typed) }
    }
  }
}

// MARK: something that takes a while

/// What it does now, how far it is, and what it did.
struct UnderwayView: View {
  let u: Shared.Underway
  var body: some View {
    VStack(alignment: .leading, spacing: 0) {
      Text(u.headline).font(.system(size: scaled(22), weight: .bold)).testId("progress-headline")
      ProgressBar(value: Double(u.value)).padding(.vertical, Space.m).animation(.easeOut(duration: 0.35), value: u.value)
      ForEach(u.done, id: \.self) { StepLine(icon: "checkmark", color: C.ok, text: $0) }
    }
    .frame(maxWidth: .infinity, alignment: .leading)
  }
}

struct ProgressBar: View {
  let value: Double
  var height: CGFloat = 8
  var body: some View {
    GeometryReader { g in
      ZStack(alignment: .leading) {
        Capsule().fill(C.containerHigh)
        Capsule().fill(C.primary).frame(width: g.size.width * CGFloat(value))
      }
    }
    .frame(height: height)
  }
}

struct StepLine: View {
  let icon: String
  let color: Color
  let text: String
  var body: some View {
    HStack(spacing: Space.m) {
      Image(systemName: icon).font(.system(size: scaled(14), weight: .bold)).foregroundStyle(color).frame(width: 18)
      Text(text).font(.system(size: scaled(14.5))).foregroundStyle(C.onSurfaceVariant)
    }
    .padding(.vertical, 5)
  }
}

/// The search for a machine: circles that go out from the middle.
private struct RadarView: View {
  let r: Shared.Radar
  var body: some View {
    VStack(spacing: Space.s) {
      ZStack {
        TimelineView(.animation(paused: !r.scanning)) { t in
          Canvas { ctx, size in
            let middle = CGPoint(x: size.width / 2, y: size.height / 2), outer = min(size.width, size.height) / 2
            func circle(_ radius: CGFloat, _ opacity: Double) {
              ctx.fill(Path(ellipseIn: CGRect(x: middle.x - radius, y: middle.y - radius, width: 2 * radius, height: 2 * radius)), with: .color(C.primary.opacity(opacity)))
            }
            guard r.scanning else { return circle(outer * 0.75, 0.08) }
            let phase = t.date.timeIntervalSinceReferenceDate / 1.6
            for i in 0..<3 {
              let p = (phase + Double(i) / 3).truncatingRemainder(dividingBy: 1)
              circle(30 + (outer - 30) * p, 0.22 * (1 - p))
            }
          }
        }
        Glyph.bluetoothsearching.image.font(.system(size: 26, weight: .semibold)).foregroundStyle(.white)
          .frame(width: 60, height: 60).background(C.primary, in: Circle())
      }
      .frame(height: 150).accessibilityHidden(true)
      Text(r.headline).font(.system(size: scaled(17), weight: .bold)).multilineTextAlignment(.center).testId("scan-headline")
    }
    .frame(maxWidth: .infinity)
  }
}

/// For a phone's camera, always dark on white.
private struct QrView: View {
  let q: Shared.Qr
  var body: some View {
    Canvas { ctx, size in
      let cell = size.width / CGFloat(q.rows.count)
      for (y, row) in q.rows.enumerated() {
        for x in 0..<Int(row.size) where row.get(index: Int32(x)) {
          ctx.fill(Path(CGRect(x: CGFloat(x) * cell, y: CGFloat(y) * cell, width: cell + 0.5, height: cell + 0.5)), with: .color(.black))
        }
      }
    }
    .frame(width: 228, height: 228).padding(Space.l).background(.white, in: RoundedRectangle(cornerRadius: Radii.m, style: .continuous)).testId("qr")
  }
}
