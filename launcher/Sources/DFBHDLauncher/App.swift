import AppKit
import SwiftUI
import UniformTypeIdentifiers

@main
enum Main {
    static func main() {
        // `DFBHDLauncher --icon out.png` renders the logo for the app icon.
        let args = CommandLine.arguments
        if let i = args.firstIndex(of: "--icon"), i + 1 < args.count {
            MainActor.assumeIsolated { renderIcon(to: args[i + 1]) }
            return
        }
        // `DFBHDLauncher --snapshot out.png fresh|ready|playing|move|busy|error|tools|setup|log|emptylog` renders the window
        // in a made-up state, to check the look without running anything.
        if let i = args.firstIndex(of: "--snapshot"), i + 2 < args.count {
            MainActor.assumeIsolated { renderSnapshot(to: args[i + 1], state: args[i + 2]) }
            return
        }
        LauncherApp.main()
    }

    @MainActor
    static func renderSnapshot(to path: String, state: String) {
        let l = Launcher()
        l.tools = ["xcode": true, "python": true, "rust": true, "bison": true, "toolkit": true]
        switch state {
        case "tools":
            l.files = .ok
            l.tools = ["xcode": true, "python": true, "cmake": false, "ninja": false, "rust": false, "bison": true]
            l.helpers = ["brew": true, "rustup": false]
        case "setup":
            l.tools = ["xcode": true, "python": true, "cmake": false, "ninja": false, "rust": false, "bison": true]
            l.helpers = ["brew": true, "rustup": false]
            write(SetupSheet(launcher: l) {}, to: path, scale: 2)
            return
        case "ready":
            l.files = .ok; l.appBuilt = true; l.bundled = true
        case "playing":
            l.files = .ok; l.appBuilt = true; l.bundled = true; l.playing = true
        case "move":
            l.files = .missing; l.bundled = true; l.snapshotNotInApplications = true
        case "replacing":
            l.busy = true; l.files = .ok; l.appBuilt = true; l.job = .install; l.tools = ["xcode": true]
            l.steps = [.init(id: "cabinets", title: "Extracting the game files", state: .running)]
        case "busy":
            l.busy = true
            l.files = .ok; l.job = .build; l.tools = ["xcode": true]
            l.steps = [.init(id: "check", title: "Checking the tools and game files", state: .done),
                       .init(id: "build", title: "Recompiling the game (this takes several minutes)",
                             state: .running, detail: "Compiling Rust libraries (wgpu-core)")]
        case "error":
            l.files = .missing; l.job = .install
            l.error = "These files are not the supported US v1.5.0.5 game files."
            l.steps = [.init(id: "unpack", title: "Unpacking the archive", state: .done),
                       .init(id: "disc", title: "Reading the disc image", state: .done),
                       .init(id: "cabinets", title: "Extracting the game files", state: .done),
                       .init(id: "verify", title: "Checking the game files", state: .failed)]
        case "log":
            let lines = (1...40).map { "[\($0)/163] Building CXX object recomp/gen/chunk_\($0).c.o" }
            write(LogSheet(lines: lines) {}, to: path, scale: 2)
            return
        case "emptylog":
            write(LogSheet(lines: []) {}, to: path, scale: 2)
            return
        default:
            l.files = .missing
        }
        write(ContentView().environmentObject(l).frame(width: 760), to: path, scale: 2)
    }

    @MainActor
    static func write<V: View>(_ view: V, to path: String, scale: CGFloat) {
        let renderer = ImageRenderer(content: view)
        renderer.scale = scale
        guard let image = renderer.nsImage, let tiff = image.tiffRepresentation,
              let png = NSBitmapImageRep(data: tiff)?.representation(using: .png, properties: [:]) else {
            fputs("could not render\n", stderr)
            exit(1)
        }
        try? png.write(to: URL(fileURLWithPath: path))
    }

    @MainActor
    static func renderIcon(to path: String) {
        let icon = ZStack {
            RoundedRectangle(cornerRadius: 230, style: .continuous)
                .fill(LinearGradient(colors: [Palette.deep, Palette.night], startPoint: .top, endPoint: .bottom))
                .frame(width: 824, height: 824)
            Logo(size: 700)
        }
        .frame(width: 1024, height: 1024)
        write(icon, to: path, scale: 1)
    }
}

struct LauncherApp: App {
    @StateObject private var launcher = Launcher()

    var body: some Scene {
        Window("BHD Mac Port", id: "main") {
            ContentView()
                .environmentObject(launcher)
                .frame(width: 760)
                .onAppear { launcher.refresh() }
        }
        .windowResizability(.contentSize)
        .windowStyle(.hiddenTitleBar)
    }
}

struct ContentView: View {
    @EnvironmentObject var launcher: Launcher
    // Plain ObservableObject state: SwiftUI's @State is a macro whose plugin
    // only ships with full Xcode, and this builds with the Command Line Tools.
    @StateObject private var ui = WindowState()
    private var askReplace: URL? { ui.askReplace }

    var body: some View {
        ZStack {
            background
            // Fixed layout: progress and errors show inside the card they belong
            // to, and the full log opens in a sheet, so the window never grows.
            VStack(spacing: 20) {
                header
                HStack(alignment: .top, spacing: 14) {
                    filesCard
                    buildCard
                    playCard
                }
                if launcher.notInApplications {
                    banner("Move BHD Mac Port to your Applications folder and open it from there: the game is built into it.", dismissable: false)
                } else if let error = launcher.error, launcher.job == nil || launcher.job == .remove {
                    banner(error)
                }
                footer
            }
            .padding(.horizontal, 28)
            .padding(.top, 34)
            .padding(.bottom, 20)
        }
        .sheet(isPresented: $ui.showLog) {
            LogSheet(lines: launcher.log) { ui.showLog = false }
        }
        .sheet(isPresented: $ui.showSetup) {
            SetupSheet(launcher: launcher) { ui.showSetup = false; launcher.refresh() }
        }
        // First time this launch the check finds tools missing, open the setup
        // sheet by itself: that's the step a new player has to do first.
        .onReceive(launcher.$tools) { tools in
            if !ui.setupShown, tools.values.contains(false) {
                ui.setupShown = true
                ui.showSetup = true
            }
        }
        .onDrop(of: [.fileURL], isTargeted: $ui.dropping) { providers in
            guard let provider = providers.first else { return false }
            _ = provider.loadObject(ofClass: URL.self) { url, _ in
                if let url { Task { @MainActor in choose(url) } }
            }
            return true
        }
        .overlay {
            if ui.dropping {
                RoundedRectangle(cornerRadius: 18).strokeBorder(Palette.sun, style: StrokeStyle(lineWidth: 4, dash: [10, 8]))
                    .padding(8)
            }
        }
        .alert("Replace the installed game files?", isPresented: Binding(
            get: { askReplace != nil }, set: { if !$0 { ui.askReplace = nil } })) {
            Button("Replace") {
                if let url = askReplace { launcher.install(url, replace: true) }
                ui.askReplace = nil
            }
            Button("Cancel", role: .cancel) { ui.askReplace = nil }
        } message: {
            Text("The game files are installed again from this archive and the game is rebuilt. Your saves and settings are kept.")
        }
        .alert("Remove the game?", isPresented: $ui.askRemove) {
            Button("Remove", role: .destructive) { launcher.remove() }
            Button("Cancel", role: .cancel) {}
        } message: {
            Text("This deletes the built game and the files from your disc. Your saves and settings stay in the game folder. To play again you need the disc image and a new build.")
        }
    }

    // MARK: pieces

    private var background: some View {
        ZStack {
            LinearGradient(colors: [Palette.night, Palette.deep, Palette.dusk.opacity(0.9), Palette.ember.opacity(0.85)],
                           startPoint: .top, endPoint: .bottom)
            RadialGradient(colors: [Palette.sun.opacity(0.35), .clear], center: .bottom, startRadius: 10, endRadius: 420)
        }
        .ignoresSafeArea()
    }

    private var header: some View {
        HStack(spacing: 20) {
            Logo(size: 108, spinning: launcher.busy)
                .shadow(color: Palette.ember.opacity(0.6), radius: 18)
            VStack(alignment: .leading, spacing: 4) {
                Text("UNOFFICIAL")
                    .font(.system(size: 15, weight: .heavy)).tracking(6)
                    .foregroundStyle(Palette.sun)
                Text("BHD MAC PORT")
                    .font(.system(size: 38, weight: .black)).fontWidth(.condensed)
                    .foregroundStyle(LinearGradient(colors: [.white, Palette.sand], startPoint: .top, endPoint: .bottom))
                Text("For Delta Force: Black Hawk Down · built from your own v1.5.0.5 disc")
                    .font(.system(size: 13, weight: .medium))
                    .foregroundStyle(.white.opacity(0.7))
            }
            Spacer()
        }
    }

    private func banner(_ text: String, dismissable: Bool = true) -> some View {
        HStack(spacing: 10) {
            Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(Palette.warn)
            Text(text).foregroundStyle(.white).lineLimit(2)
            Spacer()
            if dismissable {
                Button { launcher.error = nil } label: { Image(systemName: "xmark") }
                    .buttonStyle(.plain).foregroundStyle(.white.opacity(0.7))
            }
        }
        .padding(12)
        .background(RoundedRectangle(cornerRadius: 12).fill(Palette.dusk.opacity(0.75)))
    }

    private var filesCard: some View {
        Card(number: 1, title: "Game files", icon: "opticaldisc.fill") {
            failure(.install)
            if active(.install) {
                activity(.install)
            } else if active(.remove) {
                activity(.remove)
            } else {
                switch launcher.files {
                case .ok:
                    status("Verified v1.5.0.5", good: true)
                    Button("Replace…") { pick() }.buttonStyle(Pill(kind: .quiet)).disabled(locked)
                case .mismatch:
                    status("Files don't match v1.5.0.5", good: false)
                    Button("Replace…") { pick() }.buttonStyle(Pill(kind: .main)).disabled(locked)
                case .missing, .unknown:
                    Text("Choose your disc image: .7z, .zip, .bin/.cue or .iso. You can also drop it here.")
                        .font(.system(size: 12)).foregroundStyle(.white.opacity(0.75))
                        .fixedSize(horizontal: false, vertical: true)
                    Button("Choose…") { pick() }.buttonStyle(Pill(kind: .main)).disabled(locked)
                }
            }
        }
    }

    private var buildCard: some View {
        Card(number: 2, title: "Build", icon: "hammer.fill") {
            failure(.build)
            if active(.build) {
                activity(.build)
            } else if launcher.busy && launcher.job == .install {
                // New game files mean a new build: never "ready" meanwhile.
                waiting("Starts by itself once the game files are in place.")
            } else if !launcher.missingTools.isEmpty {
                status("Missing tools", good: false)
                Text(launcher.missingTools.joined(separator: ", "))
                    .font(.system(size: 12)).foregroundStyle(.white.opacity(0.75))
                    .fixedSize(horizontal: false, vertical: true)
                Button("Set up tools…") { ui.showSetup = true }.buttonStyle(Pill(kind: .main))
                Button("Check again") { launcher.refresh() }
                    .buttonStyle(.plain).font(.system(size: 11, weight: .semibold))
                    .foregroundStyle(.white.opacity(0.8))
            } else if launcher.appBuilt {
                status("Ready to play", good: true)
                Button("Rebuild") { launcher.build() }.buttonStyle(Pill(kind: .quiet))
                    .disabled(locked || launcher.files != .ok)
            } else {
                Text("Recompiles the game for this Mac. Takes a few minutes.")
                    .font(.system(size: 12)).foregroundStyle(.white.opacity(0.75))
                    .fixedSize(horizontal: false, vertical: true)
                Button("Build") { launcher.build() }.buttonStyle(Pill(kind: .main))
                    .disabled(locked || launcher.files != .ok)
            }
        }
    }

    private var playCard: some View {
        Card(number: 3, title: "Play", icon: "play.fill") {
            Text(launcher.playing ? "The game is running. Quit it to play again." :
                 launcher.busy ? "Available when the launcher is done." :
                 launcher.appBuilt ? "Have fun out there." : "Available once the game is built.")
                .font(.system(size: 12)).foregroundStyle(.white.opacity(0.75))
            Button {
                launcher.play()
            } label: {
                Label(launcher.playing ? "PLAYING…" : "PLAY",
                      systemImage: launcher.playing ? "gamecontroller.fill" : "play.fill")
                    .font(.system(size: 17, weight: .black))
                    .frame(maxWidth: .infinity)
            }
            .buttonStyle(Pill(kind: .play))
            .disabled(launcher.busy || launcher.playing || !launcher.appBuilt)
        }
    }

    // Working, or unable to keep the game where the app is.
    private var locked: Bool { launcher.busy || launcher.playing || launcher.notInApplications }

    // What the card's job is doing now, or why it failed. Full output is under Details.
    private func active(_ job: Launcher.Job) -> Bool {
        launcher.job == job && launcher.busy
    }

    // Why the card's last job failed, above its usual buttons; the full
    // output is under Details. Cleared when the next job starts.
    @ViewBuilder
    private func failure(_ job: Launcher.Job) -> some View {
        if !launcher.busy, launcher.job == job, let error = launcher.error {
            Label(error, systemImage: "exclamationmark.triangle.fill")
                .font(.system(size: 12, weight: .medium))
                .foregroundStyle(Palette.warn).lineLimit(3)
                .fixedSize(horizontal: false, vertical: true)
        }
    }

    @ViewBuilder
    private func activity(_ job: Launcher.Job) -> some View {
        if launcher.job == job {
            if launcher.busy {
                // Never blank while working: between steps say so.
                let step = launcher.steps.last(where: { $0.state == .running })
                HStack(alignment: .top, spacing: 8) {
                    Spinner(size: 13).padding(.top, 2)
                    VStack(alignment: .leading, spacing: 3) {
                        Text(step?.title ?? "Getting ready…").foregroundStyle(.white)
                            .fixedSize(horizontal: false, vertical: true)
                        if let detail = step?.detail {
                            Text(detail).font(.system(size: 11)).foregroundStyle(.white.opacity(0.65))
                                .lineLimit(2).truncationMode(.tail)
                        }
                    }
                }
                .font(.system(size: 12, weight: .medium))
            }
        }
    }

    private var footer: some View {
        HStack {
            Button { ui.showLog = true } label: {
                Label("Details", systemImage: "doc.text.magnifyingglass")
            }
            .buttonStyle(.plain).foregroundStyle(.white.opacity(0.8))
            Button { ui.showSetup = true } label: {
                Label("Requirements", systemImage: "wrench.and.screwdriver")
            }
            .buttonStyle(.plain).foregroundStyle(.white.opacity(0.8))
            .padding(.leading, 14)
            Spacer()
            if launcher.bundled, launcher.appBuilt || launcher.files != .missing {
                Button("Remove game…") { ui.askRemove = true }
                    .buttonStyle(.plain).foregroundStyle(.white.opacity(0.6))
                    .disabled(locked)
                    .padding(.trailing, 14)
            }
            Button("Show game folder") { launcher.revealData() }
                .buttonStyle(.plain).foregroundStyle(.white.opacity(0.6))
        }
        .font(.system(size: 12, weight: .semibold))
    }

    private func waiting(_ text: String) -> some View {
        Label(text, systemImage: "hourglass")
            .font(.system(size: 12, weight: .medium)).foregroundStyle(.white.opacity(0.7))
            .fixedSize(horizontal: false, vertical: true)
    }

    private func status(_ text: String, good: Bool) -> some View {
        Label(text, systemImage: good ? "checkmark.seal.fill" : "exclamationmark.circle.fill")
            .font(.system(size: 13, weight: .semibold))
            .foregroundStyle(good ? Palette.good : Palette.warn)
    }

    // MARK: choosing an archive

    private func pick() {
        let panel = NSOpenPanel()
        panel.title = "Choose your Delta Force: Black Hawk Down v1.5.0.5 disc image"
        panel.allowedContentTypes = ["7z", "zip", "bin", "cue", "iso", "img"].compactMap { UTType(filenameExtension: $0) }
        panel.allowsMultipleSelection = false
        if panel.runModal() == .OK, let url = panel.url { choose(url) }
    }

    private func choose(_ url: URL) {
        guard !locked else { return }
        if launcher.files == .missing || launcher.files == .unknown {
            launcher.install(url, replace: false)
        } else {
            ui.askReplace = url
        }
    }
}

// The output of the last install or build.
struct LogSheet: View {
    let lines: [String]
    let close: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Text("DETAILS").font(.system(size: 13, weight: .heavy)).tracking(1.5).foregroundStyle(.white)
                Spacer()
                Button("Copy") {
                    NSPasteboard.general.clearContents()
                    NSPasteboard.general.setString(lines.joined(separator: "\n"), forType: .string)
                }
                .buttonStyle(Pill(kind: .quiet)).disabled(lines.isEmpty)
                Button("Close", action: close).buttonStyle(Pill(kind: .main)).keyboardShortcut(.defaultAction)
            }
            if lines.isEmpty {
                Text("Nothing here yet. When you install or build, everything the launcher runs and prints shows up here.")
                    .font(.system(size: 13)).foregroundStyle(.white.opacity(0.7))
                    .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                    .padding(12)
                    .background(RoundedRectangle(cornerRadius: 10).fill(.black.opacity(0.35)))
            } else {
                ScrollViewReader { proxy in
                    ScrollView {
                        LazyVStack(alignment: .leading, spacing: 1) {
                            ForEach(Array(lines.enumerated()), id: \.offset) { i, line in
                                Text(line).font(.system(size: 11, design: .monospaced))
                                    .foregroundStyle(.white.opacity(0.85)).textSelection(.enabled)
                                    .id(i)
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .padding(10)
                    }
                    .background(RoundedRectangle(cornerRadius: 10).fill(.black.opacity(0.35)))
                    .onAppear { proxy.scrollTo(lines.count - 1, anchor: .bottom) }
                    .onChange(of: lines.count) { _, count in proxy.scrollTo(count - 1, anchor: .bottom) }
                }
            }
        }
        .padding(20)
        .frame(width: 680, height: 420)
        .background(LinearGradient(colors: [Palette.night, Palette.deep], startPoint: .top, endPoint: .bottom))
    }
}

final class WindowState: ObservableObject {
    @Published var askReplace: URL?
    @Published var dropping = false
    @Published var showLog = false
    @Published var showSetup = false
    @Published var askRemove = false
    var setupShown = false
}

struct Card<Content: View>: View {
    let number: Int
    let title: String
    let icon: String
    @ViewBuilder var content: Content

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 8) {
                Text("\(number)")
                    .font(.system(size: 12, weight: .black))
                    .frame(width: 22, height: 22)
                    .background(Circle().fill(Palette.sun))
                    .foregroundStyle(Palette.night)
                Text(title.uppercased()).font(.system(size: 13, weight: .heavy)).tracking(1.5)
                    .foregroundStyle(.white)
                Spacer()
                Image(systemName: icon).foregroundStyle(Palette.sun.opacity(0.9))
            }
            content
            Spacer(minLength: 0)
        }
        .padding(16)
        .frame(maxWidth: .infinity, minHeight: 150, alignment: .topLeading)
        .background(
            RoundedRectangle(cornerRadius: 16, style: .continuous)
                .fill(.black.opacity(0.3))
                .overlay(RoundedRectangle(cornerRadius: 16, style: .continuous)
                    .strokeBorder(.white.opacity(0.12)))
        )
    }
}

struct Pill: ButtonStyle {
    enum Kind { case main, quiet, play }
    let kind: Kind
    @Environment(\.isEnabled) private var enabled

    func makeBody(configuration: Configuration) -> some View {
        let fill: AnyShapeStyle = switch kind {
        case .main: AnyShapeStyle(LinearGradient(colors: [Palette.sun, Palette.ember], startPoint: .top, endPoint: .bottom))
        case .play: AnyShapeStyle(LinearGradient(colors: [Palette.good, Color(red: 0.16, green: 0.6, blue: 0.36)],
                                                 startPoint: .top, endPoint: .bottom))
        case .quiet: AnyShapeStyle(Color.white.opacity(0.14))
        }
        return configuration.label
            .font(.system(size: 13, weight: .bold))
            .padding(.horizontal, 16).padding(.vertical, kind == .play ? 11 : 7)
            .foregroundStyle(kind == .quiet ? Color.white : Palette.night)
            .background(Capsule().fill(fill))
            .opacity(enabled ? (configuration.isPressed ? 0.8 : 1) : 0.35)
            .scaleEffect(configuration.isPressed ? 0.97 : 1)
    }
}
