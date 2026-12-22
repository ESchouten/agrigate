// The first screen of a new app.
import Shared
import SwiftUI

struct WelcomeScreen: View {
  let w: Shared.Welcome
  var body: some View {
    VStack(spacing: 0) {
      ScrollView {
        VStack(alignment: .leading, spacing: 0) {
          AppLogo(size: 72, inverse: true)
          Text(w.title).font(.system(size: scaled(34), weight: .heavy)).kerning(-0.8).padding(.top, Space.xl)
          Text(w.lead).font(.system(size: scaled(16))).opacity(0.85).padding(.top, Space.m).padding(.bottom, 40)
          ForEach(w.features, id: \.id) { f in
            HStack(alignment: .top, spacing: Space.l) {
              (f.glyph ?? .app).image.font(.system(size: 20))
                .frame(width: 44, height: 44).background(.white.opacity(0.14), in: RoundedRectangle(cornerRadius: Radii.m, style: .continuous))
              VStack(alignment: .leading, spacing: 3) {
                Text(f.title).font(.system(size: scaled(16), weight: .heavy))
                Text(f.subtitle).font(.system(size: scaled(14.5))).opacity(0.82).fixedSize(horizontal: false, vertical: true)
              }
            }
            .padding(.bottom, Space.xl)
          }
          Text(w.disclaimer).font(.system(size: scaled(12.5))).opacity(0.65).fixedSize(horizontal: false, vertical: true)
        }
        .foregroundStyle(.white)
        .padding(.horizontal, 28).padding(.top, 40).padding(.bottom, Space.l)
        .frame(maxWidth: .infinity, alignment: .leading)
      }
      Button(action: w.start.tap) {
        Text(w.start.label).font(.system(size: scaled(16), weight: .bold)).foregroundStyle(Brand.red)
          .frame(maxWidth: .infinity, minHeight: 54).background(.white, in: RoundedRectangle(cornerRadius: Radii.m, style: .continuous))
      }
      .buttonStyle(PressStyle()).testId(w.start.testId)
      .padding(.horizontal, 28).padding(.top, Space.s).padding(.bottom, Space.xl)
    }
    .frame(maxWidth: 520)
    .frame(maxWidth: .infinity, maxHeight: .infinity)
    .background(LinearGradient(colors: [Brand.red, Brand.redDeep], startPoint: .top, endPoint: .bottom).ignoresSafeArea())
    .toolbar(.hidden, for: .navigationBar)
    .screenId("welcome")
  }
}
