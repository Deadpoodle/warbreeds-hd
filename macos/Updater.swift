import Foundation

// The launcher is a local checkout build. Update the Mac branch, never the player's files.
struct Upstream {
    let commit: String
    let count: Int
    var shortID: String { String(commit.prefix(8)) }
}

struct Updater {
    let application = Bundle.main.bundleURL.resolvingSymlinksInPath()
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

    func check() throws -> Upstream {
        let reply = try run(["check"])
        if reply.count >= 2 && reply[1].count == 40 && reply[1].allSatisfy(\.isHexDigit) {
            if reply[0] == "CURRENT" { return Upstream(commit: reply[1], count: 0) }
            if reply[0] == "AVAILABLE", reply.count == 3, let count = Int(reply[2]), count > 0 {
                return Upstream(commit: reply[1], count: count)
            }
        }
        throw LauncherError("Unrecognized update status.", "Unbekannter Update-Status.")
    }

    func install(_ revision: Upstream) throws {
        guard try run(["install", revision.commit]) == ["INSTALLED", revision.commit] else {
            throw LauncherError("Check the installed revision in Update.log.",
                                "Bitte prüfe die installierte Version in Update.log.")
        }
    }
}
