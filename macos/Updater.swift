import Foundation

// Only published releases are offered, and an update never touches the player's files.
// A downloaded app points to the new download. An app built in a Git checkout can
// build and install the new release itself.
struct Release {
    let tag: String
    var commit = ""  // Only known in a checkout.
    let available: Bool
    var version: String { String(tag.dropFirst()) }
    var page: URL? { URL(string: "https://github.com/Deadpoodle/warbreeds-hd/releases/tag/" + tag) }

    init(tag: String, commit: String, available: Bool) {
        self.tag = tag
        self.commit = commit
        self.available = available
    }

    // GitHub redirects releases/latest to the newest release, never a draft or pre-release.
    init(redirect: String, installed: String) throws {
        let parts = redirect.components(separatedBy: "/releases/tag/v")
        guard parts.count == 2, parts[1].range(of: #"^[0-9]+(\.[0-9]+)+$"#, options: .regularExpression) != nil else {
            throw LauncherError("Could not read the latest release.", "Die neueste Version konnte nicht gelesen werden.")
        }
        self.init(tag: "v" + parts[1], commit: "",
                  available: installed.compare(parts[1], options: .numeric) == .orderedAscending)
    }
}

struct Updater {
    let application = Bundle.main.bundleURL.resolvingSymlinksInPath()
    let installed = Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "?"
    let log = Installation().root.appendingPathComponent("Update.log")

    private var project: URL { application.deletingLastPathComponent().deletingLastPathComponent() }
    private var script: URL { project.appendingPathComponent("script/update_macos.sh") }
    var inCheckout: Bool {
        FileManager.default.isExecutableFile(atPath: script.path)
            && FileManager.default.fileExists(atPath: project.appendingPathComponent(".git").path)
    }

    private func latest() throws -> Release {
        let task = Process()
        task.executableURL = URL(fileURLWithPath: "/usr/bin/curl")
        task.arguments = ["-fsSLI", "--max-time", "30", "-o", "/dev/null", "-w", "%{url_effective}",
                          "https://github.com/Deadpoodle/warbreeds-hd/releases/latest"]
        let result = Pipe()
        task.standardInput = FileHandle.nullDevice
        task.standardOutput = result
        task.standardError = FileHandle.nullDevice
        try task.run()
        let data = result.fileHandleForReading.readDataToEndOfFile()
        task.waitUntilExit()
        guard task.terminationStatus == 0 else {
            throw LauncherError("Could not look up the latest release. Check your internet connection.",
                                "Die neueste Version konnte nicht abgerufen werden. Prüfe deine Internetverbindung.")
        }
        return try Release(redirect: String(decoding: data, as: UTF8.self), installed: installed)
    }

    private func run(_ arguments: [String]) throws -> [String] {
        try FileManager.default.createDirectory(at: log.deletingLastPathComponent(), withIntermediateDirectories: true)
        try Data().write(to: log, options: .atomic)
        let diagnostics = try FileHandle(forWritingTo: log)
        defer { try? diagnostics.close() }
        let task = Process()
        task.executableURL = script
        task.currentDirectoryURL = project
        task.arguments = arguments
        var env = ProcessInfo.processInfo.environment
        env["PATH"] = "/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"
        env["GIT_TERMINAL_PROMPT"] = "0"
        task.environment = env
        task.standardInput = FileHandle.nullDevice
        let result = Pipe()
        task.standardOutput = result
        task.standardError = diagnostics
        try task.run()
        let data = result.fileHandleForReading.readDataToEndOfFile()
        task.waitUntilExit()
        guard task.terminationStatus == 0 else {
            let last = (try? String(contentsOf: log, encoding: .utf8))?.split(separator: "\n").last
            let detail = last.map { "\n\n" + $0.prefix(240) } ?? ""
            throw LauncherError("Update failed. See Update.log." + detail, "Update fehlgeschlagen. Details in Update.log." + detail)
        }
        return String(decoding: data, as: UTF8.self).split(whereSeparator: \.isWhitespace).map(String.init)
    }

    func check() throws -> Release {
        guard inCheckout else { return try latest() }
        let reply = try run(["check"])
        guard reply.count == 3, ["CURRENT", "AVAILABLE"].contains(reply[0]), reply[1].hasPrefix("v"),
              reply[2].count == 40, reply[2].allSatisfy(\.isHexDigit) else {
            throw LauncherError("Unrecognized update status.", "Unbekannter Update-Status.")
        }
        return Release(tag: reply[1], commit: reply[2], available: reply[0] == "AVAILABLE")
    }

    func install(_ release: Release) throws {
        guard try run(["install", release.commit]) == ["INSTALLED", release.tag, release.commit] else {
            throw LauncherError("Check the installed revision in Update.log.",
                                "Bitte prüfe die installierte Version in Update.log.")
        }
    }
}
