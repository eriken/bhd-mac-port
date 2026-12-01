import AppKit
import Foundation

// Runs scripts/launcher.py and turns its output into state for the window.
// Lines starting with "@step", "@detail", "@ok" and "@fail" drive the progress;
// everything else goes to the log.
@MainActor
final class Launcher: ObservableObject {
    struct Step: Identifiable {
        enum State { case running, done, failed }
        let id: String
        let title: String
        var state: State
        var detail: String? = nil
    }

    enum Files: String { case unknown, ok, missing, mismatch }

    @Published var tools: [String: Bool] = [:]
    @Published var files: Files = .unknown
    @Published var appBuilt = false
    @Published var steps: [Step] = []
    @Published var log: [String] = []
    @Published var busy = false
    @Published var error: String?
    // Which card the current (or last failed) job belongs to.
    enum Job { case install, build, remove }
    @Published var job: Job?

    // Where launcher.py lives: inside the app when it carries the toolkit
    // (the downloadable build), else a checkout. macOS's own Python runs it.
    let scripts: URL?
    let python = URL(fileURLWithPath: "/usr/bin/python3")
    // Homebrew and rustup themselves, for the setup sheet.
    @Published var helpers: [String: Bool] = [:]
    // The data folder (install and build), as launcher.py reports it.
    @Published var dataFolder: URL?
    @Published var gameApp: URL? { didSet { checkPlaying() } }
    // The game is running (started here or elsewhere). Play, Rebuild, Replace
    // and Remove wait until it quits.
    @Published var playing = false
    private var watchers: [NSObjectProtocol] = []
    // Where launcher.py's build puts the game.
    private var builtApp: URL?
    // The downloadable app (it carries the toolkit) keeps the built game inside
    // itself, in Contents/Game, so the player sees one app. A checkout build
    // plays the checkout's game/build.
    var bundled: Bool
    var snapshotNotInApplications = false
    let gameInApp = Bundle.main.bundleURL.appendingPathComponent("Contents/Game/DFBHDRecomp.app")

    init() {
        if let res = Bundle.main.resourceURL,
           FileManager.default.fileExists(atPath: res.appendingPathComponent("scripts/launcher.py").path) {
            scripts = res
            bundled = true
        } else {
            scripts = Launcher.findRoot()
            bundled = false
        }
        if scripts == nil {
            error = "Can't find the launcher's scripts. Download the launcher again."
        }
        let center = NSWorkspace.shared.notificationCenter
        for name in [NSWorkspace.didLaunchApplicationNotification, NSWorkspace.didTerminateApplicationNotification] {
            watchers.append(center.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                MainActor.assumeIsolated { self?.checkPlaying() }
            })
        }
    }

    // The game's bundle id, from whichever copy Play would open.
    private var gameID: String? {
        guard let gameApp else { return nil }
        return Bundle(url: gameApp)?.bundleIdentifier
    }

    func checkPlaying() {
        guard let id = gameID else { playing = false; return }
        playing = NSWorkspace.shared.runningApplications.contains { $0.bundleIdentifier == id && !$0.isTerminated }
    }

    // Why the app can't hold the game where it is: run from the disc image, or
    // from Downloads (macOS then runs a read-only copy of it).
    var notInApplications: Bool {
        guard bundled else { return false }
        if snapshotNotInApplications { return true }
        guard Bundle.main.bundleURL.pathExtension == "app" else { return false }
        let path = Bundle.main.bundleURL.path
        return path.contains("/AppTranslocation/") || path.hasPrefix("/Volumes/") ||
            !FileManager.default.isWritableFile(atPath: Bundle.main.bundleURL.appendingPathComponent("Contents").path)
    }

    var missingTools: [String] {
        let names = ["xcode": "Apple's Command Line Tools", "python": "Python 3.11+", "cmake": "CMake",
                     "ninja": "Ninja", "rust": "Rust (rustup)", "bison": "Bison 3",
                     "toolkit": "the recomp toolkit (git submodule)"]
        return ["xcode", "python", "cmake", "ninja", "rust", "bison", "toolkit"]
            .filter { tools[$0] == false }.map { names[$0]! }
    }

    // MARK: actions

    func refresh() {
        guard scripts != nil, !busy else { return }
        // Without the Command Line Tools /usr/bin/python3 is only a stub that
        // pops up Apple's installer, so check for them first.
        let select = Process()
        select.executableURL = URL(fileURLWithPath: "/usr/bin/xcode-select")
        select.arguments = ["-p"]
        select.standardOutput = FileHandle.nullDevice
        select.standardError = FileHandle.nullDevice
        if (try? select.run()) == nil { tools = ["xcode": false]; return }
        select.waitUntilExit()
        if select.terminationStatus != 0 { tools = ["xcode": false]; return }
        var output = ""
        run(["status"], quiet: true, line: { output += $0 + "\n" }) { [weak self] _ in
            guard let self, let data = output.data(using: .utf8),
                  let json = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else { return }
            self.tools = json["tools"] as? [String: Bool] ?? [:]
            self.files = Files(rawValue: json["files"] as? String ?? "") ?? .unknown
            self.appBuilt = json["app"] as? Bool ?? false
            if let path = json["root"] as? String { self.dataFolder = URL(fileURLWithPath: path) }
            if let path = json["app_path"] as? String {
                self.builtApp = URL(fileURLWithPath: path)
                self.gameApp = self.builtApp
            }
            if self.bundled {
                self.appBuilt = FileManager.default.fileExists(atPath: self.gameInApp.path)
                self.gameApp = self.gameInApp
            }
            self.helpers = json["helpers"] as? [String: Bool] ?? [:]
        }
    }

    // Install from an archive, then build straight away.
    func install(_ archive: URL, replace: Bool) {
        var args = ["install", archive.path]
        if replace { args.append("--replace") }
        start(args, job: .install) { [weak self] success in
            guard let self else { return }
            if success { self.build(keepSteps: true) } else { self.refresh() }
        }
    }

    func build(keepSteps: Bool = false) {
        start(["build"], job: .build, keepSteps: keepSteps) { [weak self] success in
            guard let self else { return }
            if success, self.bundled { self.placeGame() } else { self.refresh() }
        }
    }

    // Moves the built game into this app, then lets launcher.py delete the
    // build files. Done here, not by the script: macOS lets an app change its
    // own bundle in Applications, but not other programs.
    private func placeGame() {
        guard let built = builtApp else { refresh(); return }
        steps.append(Step(id: "place", title: "Adding the game to the launcher", state: .running))
        let fm = FileManager.default
        do {
            try fm.createDirectory(at: gameInApp.deletingLastPathComponent(), withIntermediateDirectories: true)
            if fm.fileExists(atPath: gameInApp.path) { try fm.removeItem(at: gameInApp) }
            try fm.moveItem(at: built, to: gameInApp)
        } catch {
            steps[steps.count - 1].state = .failed
            self.error = "Couldn't add the game to the launcher: \(error.localizedDescription)"
            log.append("\(error)")
            refresh()
            return
        }
        steps[steps.count - 1].state = .done
        start(["cleanup"], job: .build, keepSteps: true) { [weak self] _ in self?.refresh() }
    }

    // Deletes the game (inside this app), the game files and any build files.
    // The saves stay.
    func remove() {
        let fm = FileManager.default
        if fm.fileExists(atPath: gameInApp.path) {
            do {
                try fm.removeItem(at: gameInApp.deletingLastPathComponent())
            } catch {
                self.job = .remove
                self.error = "Couldn't remove the game: \(error.localizedDescription)"
                return
            }
        }
        appBuilt = false
        start(["remove"], job: .remove) { [weak self] _ in self?.refresh() }
    }

    func play() {
        guard let app = gameApp, !playing else { return }
        // Busy right away; the launch notification confirms it a moment later.
        playing = true
        NSWorkspace.shared.openApplication(at: app, configuration: .init()) { _, err in
            Task { @MainActor in self.checkPlaying() }
            if let err {
                Task { @MainActor in
                    self.playing = false
                    self.job = nil
                    self.error = "Couldn't start the game: \(err.localizedDescription)"
                }
            }
        }
    }

    func revealData() {
        guard let dataFolder else { return }
        try? FileManager.default.createDirectory(at: dataFolder, withIntermediateDirectories: true)
        NSWorkspace.shared.activateFileViewerSelecting([dataFolder])
    }

    // Apple's installer window for the Command Line Tools; check again after.
    func installTools() {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/xcode-select")
        process.arguments = ["--install"]
        try? process.run()
    }

    // MARK: running the script

    private func start(_ args: [String], job: Job, keepSteps: Bool = false, done: @escaping (Bool) -> Void) {
        if !keepSteps { steps = []; log = [] }
        error = nil
        self.job = job
        busy = true
        run(args, quiet: false, line: { [weak self] in self?.handle($0) }) { [weak self] success in
            guard let self else { return }
            self.busy = false
            if !success, self.error == nil { self.error = "Something went wrong; see Details." }
            if !success, let i = self.steps.lastIndex(where: { $0.state == .running }) {
                self.steps[i].state = .failed
            }
            done(success)
        }
    }

    private func handle(_ line: String) {
        if line.hasPrefix("@step ") {
            let rest = line.dropFirst(6)
            let id = String(rest.prefix { $0 != " " })
            let title = String(rest.drop { $0 != " " }.dropFirst())
            steps.append(Step(id: id, title: title, state: .running))
        } else if line.hasPrefix("@detail ") {
            if let i = steps.lastIndex(where: { $0.state == .running }) {
                steps[i].detail = String(line.dropFirst(8))
            }
        } else if line.hasPrefix("@ok ") {
            let id = String(line.dropFirst(4))
            if let i = steps.lastIndex(where: { $0.id == id }) { steps[i].state = .done }
        } else if line.hasPrefix("@fail ") {
            let message = String(line.dropFirst(6))
            error = message.prefix(1).uppercased() + message.dropFirst() + "."
            if let i = steps.lastIndex(where: { $0.state == .running }) { steps[i].state = .failed }
        } else {
            log.append(line)
            if log.count > 2000 { log.removeFirst(log.count - 2000) }
        }
    }

    private func run(_ args: [String], quiet: Bool, line: @escaping (String) -> Void,
                     done: @escaping (Bool) -> Void) {
        guard let scripts else { done(false); return }
        let process = Process()
        process.executableURL = python
        process.arguments = ["-I", "-u", scripts.appendingPathComponent("scripts/launcher.py").path] + args
        process.currentDirectoryURL = scripts
        let pipe = Pipe()
        process.standardOutput = pipe
        process.standardError = pipe
        do {
            try process.run()
        } catch {
            self.error = "Couldn't run Python: \(error.localizedDescription)"
            done(false)
            return
        }
        // One reader thread: split the output into lines, hand them to the
        // main actor, then report how the script ended.
        let handle = pipe.fileHandleForReading
        DispatchQueue.global(qos: .userInitiated).async {
            var pending = Data()
            while true {
                let chunk = (try? handle.read(upToCount: 4096)) ?? nil
                guard let chunk, !chunk.isEmpty else { break }
                pending.append(chunk)
                var lines: [String] = []
                while let nl = pending.firstIndex(of: 0x0a) {
                    lines.append(String(decoding: pending[pending.startIndex..<nl], as: UTF8.self))
                    pending.removeSubrange(pending.startIndex...nl)
                }
                if !lines.isEmpty { DispatchQueue.main.async { lines.forEach(line) } }
            }
            process.waitUntilExit()
            let last = pending.isEmpty ? nil : String(decoding: pending, as: UTF8.self)
            let success = process.terminationStatus == 0
            DispatchQueue.main.async {
                if let last { line(last) }
                done(success)
            }
        }
    }

    // A checkout build records the project folder when it is built; `swift run`
    // finds it by walking up from the executable.
    private static func findRoot() -> URL? {
        let fm = FileManager.default
        func valid(_ url: URL) -> Bool {
            fm.fileExists(atPath: url.appendingPathComponent("scripts/launcher.py").path)
        }
        if let path = Bundle.main.object(forInfoDictionaryKey: "DFBHDProjectRoot") as? String {
            let url = URL(fileURLWithPath: path)
            if valid(url) { return url }
        }
        var url = URL(fileURLWithPath: CommandLine.arguments[0]).resolvingSymlinksInPath()
        for _ in 0..<8 {
            url.deleteLastPathComponent()
            if valid(url) { return url }
        }
        return nil
    }
}
