import AppKit
import SwiftUI

// What a Mac needs once before the launcher can build the game, in order,
// each with the Terminal command that installs it.
struct SetupStep: Identifiable {
    let id: String
    let title: String
    let detail: String
    let command: String

    static let all = [
        SetupStep(id: "xcode", title: "Apple's Command Line Tools",
                  detail: "The C/C++ compiler and the macOS SDK. A window from Apple walks you through it.",
                  command: "xcode-select --install"),
        SetupStep(id: "brew", title: "Homebrew",
                  detail: "The package manager the other tools come from (brew.sh).",
                  command: "/bin/bash -c \"$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)\""),
        SetupStep(id: "tools", title: "Build tools",
                  detail: "Python, CMake, Ninja, Rust's installer and Bison.",
                  command: "brew install python cmake ninja rustup bison"),
        SetupStep(id: "rust", title: "Rust",
                  detail: "Installs the Rust compiler itself.",
                  command: "rustup default stable"),
    ]

    // true = installed, false = missing, nil = not checked yet (the checks
    // need the Command Line Tools first).
    @MainActor func done(_ launcher: Launcher) -> Bool? {
        let t = launcher.tools, h = launcher.helpers
        switch id {
        case "xcode": return t["xcode"]
        case "brew": return h["brew"]
        case "tools":
            let keys = ["python", "cmake", "ninja", "bison"]
            guard t["xcode"] == true, keys.allSatisfy({ t[$0] != nil }) else { return nil }
            return keys.allSatisfy { t[$0] == true } && h["rustup"] == true
        case "rust": return t["rust"]
        default: return nil
        }
    }
}

struct SetupSheet: View {
    @ObservedObject var launcher: Launcher
    let close: () -> Void
    @StateObject private var state = CopyState()

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack {
                Text("SET UP YOUR MAC").font(.system(size: 13, weight: .heavy)).tracking(1.5).foregroundStyle(.white)
                Spacer()
                Button("Check again") { launcher.refresh() }.buttonStyle(Pill(kind: .quiet))
                Button("Close", action: close).buttonStyle(Pill(kind: .main)).keyboardShortcut(.defaultAction)
            }
            Text("The launcher builds the game on your Mac, so it needs a few developer tools, once. Open Terminal, paste each command that isn't ticked yet, then choose Check again.")
                .font(.system(size: 12)).foregroundStyle(.white.opacity(0.75))
                .fixedSize(horizontal: false, vertical: true)
            ForEach(SetupStep.all) { step in row(step) }
        }
        .padding(20)
        .frame(width: 640)
        .background(LinearGradient(colors: [Palette.night, Palette.deep], startPoint: .top, endPoint: .bottom))
    }

    private func row(_ step: SetupStep) -> some View {
        let done = step.done(launcher)
        return HStack(alignment: .top, spacing: 12) {
            Group {
                switch done {
                case true?: Image(systemName: "checkmark.circle.fill").foregroundStyle(Palette.good)
                case false?: Image(systemName: "circle").foregroundStyle(Palette.warn)
                case nil: Image(systemName: "circle.dashed").foregroundStyle(.white.opacity(0.4))
                }
            }
            .font(.system(size: 18)).padding(.top, 1)
            VStack(alignment: .leading, spacing: 6) {
                Text(step.title).font(.system(size: 13, weight: .bold)).foregroundStyle(.white)
                Text(step.detail).font(.system(size: 11)).foregroundStyle(.white.opacity(0.65))
                HStack(spacing: 8) {
                    Text(step.command)
                        .font(.system(size: 11, design: .monospaced)).foregroundStyle(Palette.sand)
                        .lineLimit(1).truncationMode(.middle).textSelection(.enabled)
                        .padding(.horizontal, 10).padding(.vertical, 7)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .background(RoundedRectangle(cornerRadius: 8).fill(.black.opacity(0.35)))
                    Button {
                        state.copy(step)
                    } label: {
                        Label(state.copied == step.id ? "Copied" : "Copy",
                              systemImage: state.copied == step.id ? "checkmark" : "doc.on.doc")
                            .frame(width: 70)
                    }
                    .buttonStyle(Pill(kind: done == true ? .quiet : .main))
                }
            }
        }
        .padding(12)
        .background(RoundedRectangle(cornerRadius: 12).fill(.white.opacity(0.06)))
    }
}

// Which command was copied last, for a moment of "Copied" feedback.
@MainActor
final class CopyState: ObservableObject {
    @Published var copied: String?

    func copy(_ step: SetupStep) {
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(step.command, forType: .string)
        copied = step.id
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.5) { [weak self] in
            if self?.copied == step.id { self?.copied = nil }
        }
    }
}
