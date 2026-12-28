import Foundation

// The launcher is a local checkout build. Only published releases are offered, and
// an update never touches the player's files.
struct Release {
    let tag: String
    let commit: String
    let available: Bool
    var version: String { String(tag.dropFirst()) }
    var notes: URL? { URL(string: "https://github.com/Deadpoodle/warbreeds-hd/releases/tag/" + tag) }
}

struct Updater {
    let application = Bundle.main.bundleURL.resolvingSymlinksInPath()
    let installed = Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "?"
    let log = Installation().root.appendingPathComponent("Update.log")

    private func run(_ arguments: [String]) throws -> [String] {
        let project = application.deletingLastPathComponent().deletingLastPathComponent()
        let script = project.appendingPathComponent("script/update_macos.sh")
        guard FileManager.default.isExecutableFile(atPath: script.path),
              FileManager.default.fileExists(atPath: project.appendingPathComponent(".git").path) else {
            throw LauncherError("Open the app from the repository’s dist folder.",
                                "Öffne die App aus dem dist-Ordner des Git-Projekts.")
        }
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
