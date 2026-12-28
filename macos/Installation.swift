import Darwin
import Foundation

struct LauncherError: LocalizedError {
    let message: String
    private let german: String
    init(_ english: String, _ german: String) {
        message = english
        self.german = german
    }
    var errorDescription: String? { message }
    func description(for language: String) -> String { language == "de" ? german : message }
}

// Only the managed copy is patched. The original Steam/GOG folder is read-only.
struct Installation {
    private let files = FileManager.default
    private let appDirectory: URL
    let root: URL
    let patch: URL
    let wine: URL?
    var game: URL { root.appendingPathComponent("Game") }
    var installed: Bool { (try? executable(in: game)) != nil }

    init(bundle: Bundle = .main, env: [String: String] = ProcessInfo.processInfo.environment) {
        let support = files.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        root = env["WBHD_HOME"].map { URL(fileURLWithPath: $0) }
            ?? support.appendingPathComponent("WarBreeds HD")
        patch = (bundle.resourceURL ?? bundle.bundleURL).appendingPathComponent("Patch")
        let path = "Wine Stable.app/Contents/Resources/wine/bin/wine"
        appDirectory = bundle.bundleURL.resolvingSymlinksInPath().deletingLastPathComponent()
        let candidates = env["WBHD_WINE"].map { [$0] } ?? [
            appDirectory.appendingPathComponent("Runtime/" + path).path,
            files.homeDirectoryForCurrentUser.appendingPathComponent("Applications/" + path).path,
            "/Applications/" + path, "/opt/homebrew/bin/wine", "/usr/local/bin/wine"
        ]
        wine = candidates.first { $0.hasPrefix("/") && FileManager.default.isExecutableFile(atPath: $0) }
            .map { URL(fileURLWithPath: $0) }
    }

    func discoveredGame() -> URL? {
        discoveredGame(home: files.homeDirectoryForCurrentUser, beside: appDirectory)
    }

    // Probe known locations only. Never walk entire home directories or mounted volumes.
    func discoveredGame(home: URL, beside app: URL) -> URL? {
        func valid(_ dir: URL) -> Bool { (try? executable(in: dir)) != nil }
        func namedGame(in parent: URL) -> URL? {
            let names = ["WarBreeds", "Warbreeds", "WARBREEDS"]
            return names.lazy.map { parent.appendingPathComponent($0) }.first(where: valid)
        }
        func steamGame(_ library: URL) -> URL? {
            let apps = library.appendingPathComponent("steamapps")
            let depot = apps.appendingPathComponent("content/app_2464660/depot_2464661")
            if valid(depot) { return depot }
            return namedGame(in: apps.appendingPathComponent("common"))
        }
        let support = home.appendingPathComponent("Library/Application Support")
        let steam = support.appendingPathComponent("Steam")
        let bundled = steam.appendingPathComponent("Steam.AppBundle/Steam/Contents/MacOS")
        if let source = steamGame(bundled) ?? steamGame(steam) { return source }

        // Steam's modern VDF uses "path" fields, older versions use numbered keys.
        for path in ["steamapps/libraryfolders.vdf", "config/libraryfolders.vdf"] {
            let vdf = steam.appendingPathComponent(path)
            guard let file = try? FileHandle(forReadingFrom: vdf) else { continue }
            defer { try? file.close() }
            guard let bytes = try? file.read(upToCount: 1 << 20) else { continue }
            var remaining = 32
            for line in String(decoding: bytes, as: UTF8.self).split(whereSeparator: \.isNewline) {
                let fields = line.split(separator: "\"", omittingEmptySubsequences: false)
                guard fields.count >= 5, fields[1] == "path" || Int(fields[1]) != nil,
                      fields[3].hasPrefix("/") else { continue }
                if let source = steamGame(URL(fileURLWithPath: String(fields[3]))) { return source }
                remaining -= 1
                if remaining == 0 { break }
            }
        }
        if valid(app) { return app }
        for parent in [app, home, home.appendingPathComponent("Games"), home.appendingPathComponent("GOG Games")] {
            if let source = namedGame(in: parent) { return source }
        }
        let bottles = support.appendingPathComponent("CrossOver/Bottles")
        let prefixes = (try? files.contentsOfDirectory(at: bottles, includingPropertiesForKeys: nil,
                                                       options: .skipsHiddenFiles)) ?? []
        for prefix in [home.appendingPathComponent(".wine")] + prefixes.prefix(64) {
            let drive = prefix.appendingPathComponent("drive_c")
            guard files.fileExists(atPath: drive.path) else { continue }
            for path in ["GOG Games", "Games", "Program Files (x86)/GOG Galaxy/Games", "Program Files/GOG Galaxy/Games"] {
                if let source = namedGame(in: drive.appendingPathComponent(path)) { return source }
            }
            for path in ["Program Files (x86)/Steam", "Program Files/Steam"] {
                if let source = steamGame(drive.appendingPathComponent(path)) { return source }
            }
        }
        return nil
    }

    // A DOS stub alone doesn't identify the 32-bit Windows executable.
    private func isX86Executable(_ exe: URL) throws -> Bool {
        guard try exe.resourceValues(forKeys: [.isRegularFileKey]).isRegularFile == true else { return false }
        let file = try FileHandle(forReadingFrom: exe)
        defer { try? file.close() }
        guard let header = try file.read(upToCount: 64), header.count == 64, header.starts(with: [0x4d, 0x5a])
        else { return false }
        let offset = header.withUnsafeBytes { $0.loadUnaligned(fromByteOffset: 60, as: UInt32.self) }
        guard offset >= 64 else { return false }
        try file.seek(toOffset: UInt64(offset))
        guard let pe = try file.read(upToCount: 26), pe.count == 26 else { return false }
        return pe.starts(with: [0x50, 0x45, 0, 0, 0x4c, 1]) && pe[24] == 0x0b && pe[25] == 1
    }

    private func executable(in folder: URL) throws -> URL {
        let contents = try files.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil)
        guard let exe = contents.first(where: { $0.lastPathComponent.uppercased() == "WARBREED.EXE" }),
              let data = contents.first(where: { $0.lastPathComponent.uppercased() == "DATA" }),
              try files.contentsOfDirectory(atPath: data.path).contains(where: { $0.uppercased() == "TERRAIN.MHK" }),
              try isX86Executable(exe) else {
            throw LauncherError("Select the Windows folder containing WARBREED.EXE and DATA/TERRAIN.MHK.",
                                "Wähle den Windows-Spielordner mit WARBREED.EXE und DATA/TERRAIN.MHK.")
        }
        return exe
    }

    func importGame(from source: URL) throws {
        _ = try executable(in: source)
        guard !files.fileExists(atPath: game.path) else {
            throw LauncherError("A local copy already exists. Move it aside before importing again.",
                                "Es existiert bereits eine lokale Kopie. Verschiebe sie vor einem erneuten Import.")
        }
        try files.createDirectory(at: root, withIntermediateDirectories: true)
        let staging = root.appendingPathComponent("Import-" + UUID().uuidString)
        defer { try? files.removeItem(at: staging) }
        guard !staging.resolvingSymlinksInPath().path.hasPrefix(source.resolvingSymlinksInPath().path + "/") else {
            throw LauncherError("Select a separate game folder.", "Wähle einen separaten Spielordner.")
        }
        try files.copyItem(at: source.resolvingSymlinksInPath(), to: staging)
        try applyPatch(in: staging)
        try files.moveItem(at: staging, to: game)
    }

    private func applyPatch(in folder: URL) throws {
        let dll = patch.appendingPathComponent("wsock32.dll")
        guard files.isReadableFile(atPath: dll.path) else {
            throw LauncherError("The app is missing wsock32.dll. Rebuild the app.",
                                "In der App fehlt wsock32.dll. Bitte baue die App erneut.")
        }
        // Merge only packaged files. Keep the player's saves, settings, extra languages and artwork.
        func update(_ src: URL, _ dest: URL) throws {
            if (try? dest.resourceValues(forKeys: [.isSymbolicLinkKey]).isSymbolicLink) == true {
                throw LauncherError("Cannot patch a symbolic link.", "Ein symbolischer Link kann nicht aktualisiert werden.")
            }
            if try src.resourceValues(forKeys: [.isDirectoryKey]).isDirectory == true {
                try files.createDirectory(at: dest, withIntermediateDirectories: true)
                for child in try files.contentsOfDirectory(at: src, includingPropertiesForKeys: nil, options: .skipsHiddenFiles) {
                    try update(child, dest.appendingPathComponent(child.lastPathComponent))
                }
            } else if !files.contentsEqual(atPath: src.path, andPath: dest.path) {
                try Data(contentsOf: src).write(to: dest, options: .atomic)
            }
        }
        try update(patch, folder)
        try createSettingsIfMissing(in: folder, language: Self.defaultLanguage)
    }

    static let defaultLanguage = "en"

    private func createSettingsIfMissing(in folder: URL, language: String) throws {
        let ini = folder.appendingPathComponent("WarBreedsHD.ini")
        if !files.fileExists(atPath: ini.path) {
            let settings = """
            [Display]
            DisplayMode=windowed
            Resolution=auto
            Language=\(language)
            MenuArt=widescreen
            [Render]
            Renderer=gdi
            [Network]
            UPnP=0

            """
            try Data(settings.utf8).write(to: ini, options: .withoutOverwriting)
        }
    }

    // Locate only the value's bytes. This keeps comments, CRLF and legacy
    // encodings outside the language token intact, including non-UTF-8 text.
    private func languageField(in data: Data) -> (value: Range<Int>?, section: Int?) {
        var section: Int?
        let trim = CharacterSet.whitespacesAndNewlines.union(CharacterSet(charactersIn: "\u{feff}"))
        for line in data.split(separator: 10, omittingEmptySubsequences: false) {
            let body = line.prefix { $0 != 59 && $0 != 35 } // ; or # comment
            let key = body.prefix { $0 != 61 } // =
            let name = String(decoding: key, as: UTF8.self).trimmingCharacters(in: trim).lowercased()
            if name.hasPrefix("[") {
                if section != nil { break }
                if name == "[display]" { section = min(line.endIndex + 1, data.endIndex) }
            } else if section != nil, name == "language", key.endIndex < body.endIndex {
                let start = key.endIndex + 1
                var value = body[start...].drop { $0 == 32 || $0 == 9 }
                if value.isEmpty { return (start..<start, section) }
                if value.first == 34 || value.first == 39 { value = value.dropFirst() }
                let token = value.prefix { $0 > 32 && $0 != 34 && $0 != 39 }
                return (token.startIndex..<token.endIndex, section)
            }
        }
        return (nil, section)
    }

    func gameLanguage() -> String {
        let ini = game.appendingPathComponent("WarBreedsHD.ini")
        guard let data = try? Data(contentsOf: ini), let value = languageField(in: data).value,
              !value.isEmpty else { return Self.defaultLanguage }
        return String(decoding: data[value], as: UTF8.self).lowercased()
    }

    func setGameLanguage(_ code: String) throws {
        let lock = try gameLock(for: executable(in: game))
        defer { close(lock) }
        try writeLanguage(code)
    }

    // Both the picker and play() hold Game.lock before editing the INI.
    private func writeLanguage(_ code: String) throws {
        let language = code.lowercased()
        guard ["de", "en", "fr"].contains(language) else {
            throw LauncherError("Unsupported language.", "Nicht unterstützte Sprache.")
        }
        let ini = game.appendingPathComponent("WarBreedsHD.ini")
        try createSettingsIfMissing(in: game, language: language)
        var data = try Data(contentsOf: ini)
        let field = languageField(in: data)
        if let value = field.value {
            if data[value].elementsEqual(language.utf8) { return }
            data.replaceSubrange(value, with: language.utf8)
        } else {
            let newline = data.range(of: Data("\r\n".utf8)) == nil ? "\n" : "\r\n"
            let index = field.section ?? data.endIndex
            let separator = index > 0 && data[index - 1] != 10 ? newline : ""
            let header = field.section == nil ? "[Display]" + newline : ""
            data.insert(contentsOf: (separator + header + "Language=" + language + newline).utf8, at: index)
        }
        try data.write(to: ini, options: .atomic)
    }

    func check() throws -> (wine: URL, exe: URL) {
        let exe = try executable(in: game)
        guard let wine else {
            throw LauncherError("Wine Stable is missing. Download it from github.com/Gcenx/macOS_Wine_builds/releases and move it to Applications.",
                                "Wine Stable fehlt. Lade es von github.com/Gcenx/macOS_Wine_builds/releases herunter und verschiebe es in den Ordner „Programme“.")
        }
        return (wine, exe)
    }

    // Older launchers don't hold our lock. Look only for a Wine process using
    // this particular installation, not games running in another prefix.
    private func alreadyPlaying(_ exe: URL) -> Bool {
        for url in [exe, game.appendingPathComponent("WarBreedsHD.log")] {
            var pids = [pid_t](repeating: 0, count: 32)
            let bytes = pids.withUnsafeMutableBytes {
                proc_listpidspath(UInt32(PROC_UID_ONLY), getuid(), url.path, 0, $0.baseAddress, Int32($0.count))
            }
            guard bytes > 0 else { continue }
            for pid in pids.prefix(Int(bytes) / MemoryLayout<pid_t>.stride) {
                var name = [CChar](repeating: 0, count: 256)
                guard proc_name(pid, &name, UInt32(name.count)) > 0 else { continue }
                let process = String(cString: name).lowercased()
                if process.hasPrefix("wine") || process == "warbreed.exe" { return true }
            }
        }
        return false
    }

    private func gameLock(for exe: URL) throws -> Int32 {
        let busy = LauncherError("WarBreeds is already running. Switch to the game or quit it first.",
                                 "WarBreeds läuft bereits. Wechsle zum Spiel oder beende es zuerst.")
        let lock = open(root.appendingPathComponent("Game.lock").path,
                        O_CREAT | O_RDWR | O_EXLOCK | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW, 0o600)
        guard lock >= 0 else {
            if errno == EWOULDBLOCK { throw busy }
            throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO)
        }
        if alreadyPlaying(exe) {
            close(lock)
            throw busy
        }
        return lock
    }

    // Called off the main thread. The process owns the prefix for the entire game session.
    // Without a language, the player's saved setting is left alone.
    func play(language: String? = nil) throws {
        let (binary, exe) = try check()
        let lock = try gameLock(for: exe)
        defer { close(lock) }
        try applyPatch(in: game)
        if let language { try writeLanguage(language) }
        let process = Process()
        process.executableURL = binary
        process.currentDirectoryURL = game
        process.arguments = ["./" + exe.lastPathComponent]
        var env = ProcessInfo.processInfo.environment
        env["WINEARCH"] = nil
        // Only the digital release with its local Ogg player needs the helper.
        let digitalAudio = files.isReadableFile(atPath: game.appendingPathComponent("_inmm.dll").path)
            && files.fileExists(atPath: game.appendingPathComponent("MUSIC").path)
        env["WBHD_MAC_MUSIC"] = digitalAudio ? "1" : nil
        // Buffered movie drawing. Off everywhere else.
        env["WBHD_MAC_RENDER"] = "1"
        env["WINEPREFIX"] = root.appendingPathComponent("Prefix").path
        env["WINEDLLOVERRIDES"] = "wsock32=n,b;mscoree,mshtml="
        // Include Wine errors and exceptions even for a normal Finder launch.
        env["WINEDEBUG"] = env["WINEDEBUG"] ?? "-all,err+all,warn+seh"
        env["MVK_CONFIG_LOG_LEVEL"] = env["MVK_CONFIG_LOG_LEVEL"] ?? "0"
        process.environment = env
        let diagnostics = root.appendingPathComponent("Wine.log")
        if let size = try? diagnostics.resourceValues(forKeys: [.fileSizeKey]).fileSize,
           (1...4 * 1024 * 1024).contains(size), let prior = try? Data(contentsOf: diagnostics) {
            try? prior.write(to: root.appendingPathComponent("Wine.previous.log"), options: .atomic)
        }
        try Data().write(to: diagnostics, options: .atomic)
        let output = try FileHandle(forWritingTo: diagnostics)
        defer { try? output.close() }
        process.standardOutput = output
        process.standardError = output
        try process.run()
        process.waitUntilExit()
        if process.terminationStatus != 0 {
            throw LauncherError("Wine exited with code \(process.terminationStatus). See Wine.log and Game/WarBreedsHD.log.",
                                "Wine wurde mit Code \(process.terminationStatus) beendet. Details in Wine.log und Game/WarBreedsHD.log.")
        }
    }
}
