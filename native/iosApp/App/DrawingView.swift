// Draws a Drawing (shared ui/Drawing.kt): lines, areas and letters, each ink in its colour.
import Shared
import SwiftUI

struct DrawingView: View {
  let d: Shared.Drawing
  /// For who cannot see it.
  let says: String

  var body: some View {
    Canvas { ctx, size in
      let s = size.width / CGFloat(d.width)
      func path(_ dots: [Shared.Dot], close: Bool) -> Path {
        var p = Path()
        p.addLines(dots.map { CGPoint(x: CGFloat($0.x) * s, y: CGFloat($0.y) * s) })
        if close { p.closeSubpath() }
        return p
      }
      if let ground = d.background { ctx.fill(Path(CGRect(origin: .zero, size: size)), with: .color(color(ground))) }
      for shape in d.shapes {
        if let f = shape as? Shared.Filled {
          ctx.fill(path(f.dots, close: true), with: .color(color(f.ink)))
        } else if let l = shape as? Shared.Stripe {
          let dash = CGFloat(l.dotted) * s
          let style = StrokeStyle(lineWidth: CGFloat(l.width) * s, lineCap: l.round ? .round : .butt, lineJoin: l.round ? .round : .miter, dash: dash > 0 ? [dash, dash] : [])
          ctx.stroke(path(l.dots, close: false), with: .color(color(l.ink)), style: style)
        } else if let t = shape as? Shared.Letters {
          let font = Font.system(size: CGFloat(t.height) * s / 1.06, weight: t.bold ? .bold : .medium, design: t.cell > 0 ? .monospaced : .default)
          let y = (CGFloat(t.y) + CGFloat(t.height) / 2) * s
          if t.cell > 0 {
            for (i, c) in t.text.enumerated() where c != " " {
              ctx.draw(Text(String(c)).font(font).foregroundColor(color(t.ink)), at: CGPoint(x: (CGFloat(t.x) + (CGFloat(i) + 0.5) * CGFloat(t.cell)) * s, y: y))
            }
          } else {
            ctx.draw(Text(t.text).font(font).foregroundColor(color(t.ink)), at: CGPoint(x: CGFloat(t.x) * s, y: y), anchor: .leading)
          }
        }
      }
    }
    .aspectRatio(CGFloat(d.width / d.height), contentMode: .fit)
    .accessibilityElement()
    .accessibilityLabel(says)
  }

  private func color(_ ink: Shared.Ink) -> Color {
    switch ink {
    case .ground: return Color(hex: 0x4A4A4A)
    case .text: return .white
    case .faint: return Color(hex: 0x8A8A8A)
    case .selected, .robot: return Brand.red
    case .floor: return C.container
    case .route: return C.primary.opacity(0.3)
    case .done, .charger: return C.ok
    case .wall: return C.onSurfaceVariant
    case .water: return Color(hex: 0x2E7CB8)
    default: return C.onSurface
    }
  }
}
