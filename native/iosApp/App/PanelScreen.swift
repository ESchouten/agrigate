// The robot's own panel (shared ui/Panel.kt): its display, and the same keys in the same place.
import Shared
import SwiftUI

struct PanelScreen: View {
  let v: Shared.PanelView

  var body: some View {
    ScrollView {
      VStack(alignment: .leading, spacing: Space.l) {
        Lcd(v: v)
        if !v.cells.isEmpty { HStack(spacing: 10) { ForEach(v.cells, id: \.testId) { CellView(cell: $0) } } }
        VStack(spacing: 10) {
          ForEach(Array(v.keys.enumerated()), id: \.offset) { _, row in
            HStack(spacing: 10) { ForEach(row, id: \.testId) { KeyView(k: $0, across: row.count) } }
          }
        }
        if let a = v.more { ActionButton(a: a) }
        if let e = v.error {
          HStack(alignment: .top, spacing: Space.m) {
            Glyph.bluetoothoff.image.foregroundStyle(C.error)
            Text(e).font(.system(size: scaled(14.5))).foregroundStyle(C.onSurface).frame(maxWidth: .infinity, alignment: .leading)
          }
          .padding(Space.l).background(C.errorContainer, in: RoundedRectangle(cornerRadius: Radii.m, style: .continuous))
        }
        if let a = v.connect { ActionButton(a: a) }
        HStack(alignment: .top, spacing: Space.s) {
          Image(systemName: "info.circle").font(.system(size: scaled(14)))
          Text(v.info).font(.system(size: scaled(13)))
        }
        .foregroundStyle(C.onSurfaceVariant)
      }
      .padding(.horizontal, Space.gutter).padding(.top, Space.xs).padding(.bottom, Space.xl)
      .frame(maxWidth: 460).frame(maxWidth: .infinity)
    }
    .background(C.surface)
    .navigationTitle(v.title)
    .navigationBarTitleDisplayMode(.inline)
    .toolbar {
      ToolbarItem(placement: .principal) {
        VStack(spacing: 0) {
          Text(v.title).font(.system(size: 17, weight: .bold)).foregroundStyle(C.onSurface)
          Text(v.name).font(.system(size: 12, weight: .semibold)).foregroundStyle(C.onSurfaceVariant)
        }
        .lineLimit(1)
      }
      ToolbarItem(placement: .navigationBarTrailing) {
        if let a = v.disconnect {
          Button(action: a.tap) {
            HStack(spacing: 6) {
              Dot(color: C.ok)
              Text(a.label).font(.system(size: 13, weight: .semibold))
            }
          }
          .testId(a.testId)
        }
      }
    }
    .screenId("panel")
  }
}

/// The robot's display.
private struct Lcd: View {
  let v: Shared.PanelView
  var body: some View {
    if let d = v.drawing {
      DrawingView(d: d, says: v.lines.map { !v.highlighted.isEmpty && $0.trimmingCharacters(in: .whitespaces) == v.highlighted ? "▸ \($0)" : $0 }.joined(separator: "\n"))
        .padding(8)
        .background(Color(hex: 0x4A4A4A), in: RoundedRectangle(cornerRadius: Radii.l - 3, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: Radii.l - 3, style: .continuous).stroke(Color(hex: 0x6A6A6A), lineWidth: 1.5))
        .padding(3)
        .background(Color(hex: 0x141211), in: RoundedRectangle(cornerRadius: Radii.l, style: .continuous))
        .testId("lcd")
    } else {
      lines
    }
  }

  private var lines: some View {
    VStack(alignment: .leading, spacing: 0) {
      ForEach(Array(v.lines.enumerated()), id: \.offset) { _, line in
        let selected = !v.highlighted.isEmpty && line.trimmingCharacters(in: .whitespaces) == v.highlighted
        Text(line.isEmpty ? " " : line)
          .font(.system(size: 14, weight: .medium, design: .monospaced))
          .foregroundStyle(Color.white.opacity(v.dimmed ? 0.35 : 1))
          .lineLimit(1).padding(.horizontal, 2).background(selected ? Brand.red : Color.clear)
      }
      Spacer(minLength: 0)
    }
    .padding(.horizontal, 12).padding(.vertical, 10)
    .frame(maxWidth: .infinity, alignment: .topLeading)
    .aspectRatio(1.9, contentMode: .fit)
    .background(Color(hex: 0x4A4A4A), in: RoundedRectangle(cornerRadius: Radii.l - 3, style: .continuous))
    .overlay(RoundedRectangle(cornerRadius: Radii.l - 3, style: .continuous).stroke(Color(hex: 0x6A6A6A), lineWidth: 1.5))
    .padding(3)
    .background(Color(hex: 0x141211), in: RoundedRectangle(cornerRadius: Radii.l, style: .continuous))
    .accessibilityElement(children: .combine)
    .testId("lcd")
  }
}

/// What the soft key under it has set.
private struct CellView: View {
  let cell: Shared.PanelCell
  var body: some View {
    VStack(spacing: 2) {
      Text(cell.label).font(.system(size: scaled(12))).foregroundStyle(C.onSurfaceVariant)
      HStack(spacing: 2) {
        if let g = cell.glyph { g.image.font(.system(size: scaled(14), weight: .bold)).foregroundStyle(C.primary) }
        Text(cell.value).font(.system(size: scaled(15), weight: .bold)).foregroundStyle(cell.on ? C.ok : C.onSurface)
      }
    }
    .lineLimit(1).minimumScaleFactor(0.6)
    .frame(maxWidth: .infinity).padding(.vertical, Space.s)
    .background(cell.on ? C.okSoft : C.containerLow, in: RoundedRectangle(cornerRadius: Radii.m, style: .continuous))
    .overlay(RoundedRectangle(cornerRadius: Radii.m, style: .continuous).stroke(cell.on ? C.ok : C.outlineVariant, lineWidth: cell.on ? 2 : 1))
    .accessibilityElement(children: .combine)
    .testId(cell.testId)
  }
}

/// Down for as long as a finger is on it. A press too quick to be drawn, or VoiceOver's, only calls the button's
/// action: that one is sent here. One of [across] in its row: all rows are as high.
private struct KeyView: View {
  let k: Shared.PanelKey
  let across: Int
  @State private var down = false
  @State private var up = Date.distantPast

  var body: some View {
    Button {
      if !down && Date().timeIntervalSince(up) > 0.3 {
        hold(true)
        hold(false)
      }
    } label: {
      // A flexible shape has the key's size (three in a row: 1.25 : 1) and the face sits on it: aspectRatio on the
      // face itself makes every key as small as its icon in a ScrollView.
      Color.clear.aspectRatio(1.25 * 3 / CGFloat(across), contentMode: .fit).frame(maxWidth: .infinity).overlay(face).contentShape(Rectangle())
        .background(LinearGradient(colors: [Color(hex: 0xD8283F), Brand.red, Brand.redDeep], startPoint: .top, endPoint: .bottom), in: RoundedRectangle(cornerRadius: Radii.m, style: .continuous))
        .shadow(color: .black.opacity(0.18), radius: 4, y: 3)
    }
    .buttonStyle(Held { pressed in
      if pressed { UISelectionFeedbackGenerator().selectionChanged() }
      hold(pressed)
    })
    .disabled(!k.enabled)
    .opacity(k.enabled ? 1 : 0.45)
    .accessibilityLabel(k.label)
    .testId(k.testId)
    .onDisappear { if down { hold(false) } }
  }

  private func hold(_ on: Bool) {
    guard on != down else { return }
    down = on
    if !on { up = Date() }
    k.hold(KotlinBoolean(bool: on))
  }

  private struct Held: ButtonStyle {
    let changed: (Bool) -> Void
    func makeBody(configuration: Configuration) -> some View {
      configuration.label.brightness(configuration.isPressed ? -0.08 : 0).onChange(of: configuration.isPressed) { changed($0) }
    }
  }

  @ViewBuilder private var face: some View {
    Group {
      switch k.testId.dropFirst("key-".count) {
      case "soft1", "soft2", "soft3": Circle().fill(.white).frame(width: 20, height: 20)
      case "up": Image(systemName: "triangle.fill").font(.system(size: 28))
      case "down": Image(systemName: "triangle.fill").font(.system(size: 28)).rotationEffect(.degrees(180))
      case "startstop":
        VStack(spacing: 3) {
          Text("START").font(.system(size: 13, weight: .heavy)).kerning(0.5)
          Rectangle().frame(width: 44, height: 1.5)
          Text("STOP").font(.system(size: 13, weight: .heavy)).kerning(0.5)
        }
      case "prog": Image(systemName: "list.bullet").font(.system(size: 28, weight: .semibold))
      case "enter": Image(systemName: "return").font(.system(size: 28, weight: .semibold))
      default: Text(k.label).font(.system(size: 18, weight: .heavy)).lineLimit(1).minimumScaleFactor(0.6).padding(.horizontal, 6)
      }
    }
    .foregroundStyle(.white)
  }
}
