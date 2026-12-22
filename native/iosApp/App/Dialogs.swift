// The questions over a page.
import Shared
import SwiftUI

extension View {
  /// Only one view may ask at a time: an alert under a sheet does not appear, so there it is the sheet that is [active].
  func dialogs(_ model: Model, active: Bool = true) -> some View { modifier(Dialogs(model: model, active: active)) }
}

private struct Dialogs: ViewModifier {
  @ObservedObject var model: Model
  let active: Bool

  private func shown(_ mine: @escaping (any Shared.Dialog) -> Bool) -> Binding<Bool> {
    Binding(get: { active && model.now.dialog.map(mine) == true }, set: { if !$0 && active { model.shell.dismiss() } })
  }

  func body(content: Content) -> some View {
    let q = model.dialog as? Shared.Confirm
    content
      .alert(q?.title ?? "", isPresented: shown { $0 is Shared.Confirm }) {
        Button(q?.cancel ?? "", role: .cancel) {}.testId("confirm-cancel")
        Button(q?.ok ?? "", role: q?.glyph == .delete_ ? .destructive : nil) { q?.confirmed() }.testId("confirm-ok")
      } message: {
        Text(q?.body ?? "")
      }
      .sheet(isPresented: shown { !($0 is Shared.Confirm) }) {
        NavigationStack {
          if let t = model.dialog as? Shared.TextDialog { Question(d: t) } else if let c = model.dialog as? Shared.Choices { ChoiceList(d: c) }
        }
        .environmentObject(model)
        .presentationDetents([.medium, .large])
      }
  }
}

/// A text to type; the keyboard is there at once.
private struct Question: View {
  @EnvironmentObject var model: Model
  let d: Shared.TextDialog
  @State private var text: String

  init(d: Shared.TextDialog) {
    self.d = d
    _text = State(initialValue: d.field.value)
  }

  var body: some View {
    let f = d.field
    ScrollView {
      FieldView(f: Shared.Field(id: f.id, label: f.label, value: f.value, kind: f.kind, hint: f.hint, help: f.help) { text = $0 }, alone: true) { d.saved(text) }
        .padding(Space.gutter)
    }
    .background(C.surface)
    .navigationTitle(d.title)
    .navigationBarTitleDisplayMode(.inline)
    .toolbar {
      ToolbarItem(placement: .cancellationAction) { Button(d.cancel) { model.shell.dismiss() } }
      ToolbarItem(placement: .confirmationAction) { Button(d.ok) { d.saved(text) }.fontWeight(.bold).testId("dialog-save") }
    }
  }
}

private struct ChoiceList: View {
  @EnvironmentObject var model: Model
  let d: Shared.Choices
  var body: some View {
    List(d.choices, id: \.testId) { c in
      Button(action: c.tap) {
        HStack {
          Text(c.label).foregroundStyle(C.onSurface)
          Spacer()
          if c.selected { Image(systemName: "checkmark").foregroundStyle(C.primary) }
        }
        .contentShape(Rectangle())
      }
      .testId(c.testId)
    }
    .navigationTitle(d.title)
    .navigationBarTitleDisplayMode(.inline)
    .toolbar { ToolbarItem(placement: .cancellationAction) { Button(tr.cancel) { model.shell.dismiss() } } }
  }
}
