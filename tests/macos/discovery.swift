// Build with macos/Installation.swift. No Steam client, Wine or game data needed.
import Darwin
import Foundation

@main
struct DiscoveryTest {
    static func main() throws {
        let files = FileManager.default
        let home = files.temporaryDirectory.appendingPathComponent("WBHD " + UUID().uuidString)
        defer { try? files.removeItem(at: home) }
        let app = home.appendingPathComponent("Launcher")
        let steam = home.appendingPathComponent("Library/Application Support/Steam")
        let volume = home.appendingPathComponent("External SSD")
        let install = Installation(env: ["WBHD_HOME": home.appendingPathComponent("Local").path,
                                         "WBHD_WINE": "/usr/bin/true"])
        func discover() -> String? { install.discoveredGame(home: home, beside: app)?.resolvingSymlinksInPath().path }
        func write(_ data: Data, _ destination: URL) throws {
            try files.createDirectory(at: destination.deletingLastPathComponent(), withIntermediateDirectories: true)
            try data.write(to: destination)
        }

        // Minimal PE headers for validation only. These files are never executed.
        var header = Data(repeating: 0, count: 90)
        header[0...1] = Data("MZ".utf8)
        header[60] = 64
        header[64...69] = Data([80, 69, 0, 0, 0x4c, 1])
        header[88...89] = Data([0x0b, 1])
        let vdf = steam.appendingPathComponent("steamapps/libraryfolders.vdf")
        try write(Data("\"libraryfolders\"\n{\n\"0\"\n{\n\"path\"  \"\(volume.path)\"\n}\n}\n".utf8), vdf)
        let depot = "steamapps/content/app_2464660/depot_2464661"
        for folder in [
            steam.appendingPathComponent("Steam.AppBundle/Steam/Contents/MacOS/" + depot),
            steam.appendingPathComponent(depot),
            volume.appendingPathComponent("steamapps/common/WarBreeds"),
            home.appendingPathComponent(".wine/drive_c/GOG Games/WarBreeds"),
            home.appendingPathComponent("Library/Application Support/CrossOver/Bottles/One/drive_c/Program Files (x86)/Steam/steamapps/common/WarBreeds"),
            app.appendingPathComponent("WarBreeds")
        ] {
            let exe = folder.appendingPathComponent("WARBREED.EXE")
            try write(Data([1]), folder.appendingPathComponent("DATA/TERRAIN.MHK"))
            try write(Data("MZ".utf8), exe)
            precondition(discover() == nil, "Accepted a partial file")
            try write(header, exe)
            precondition(discover() == folder.resolvingSymlinksInPath().path, "Did not find \(folder.path)")
            try files.removeItem(at: folder)
        }

        try write(header, install.game.appendingPathComponent("WARBREED.EXE"))
        try write(Data([1]), install.game.appendingPathComponent("DATA/TERRAIN.MHK"))
        let ini = install.game.appendingPathComponent("WarBreedsHD.ini")
        precondition(Installation.defaultLanguage == "en")
        precondition(install.gameLanguage() == "en")
        try install.setGameLanguage("fr")
        precondition(install.gameLanguage() == "fr")
        precondition(Installation.defaultLanguage == "en")
        let prefix = Data([0xef, 0xbb, 0xbf]) + Data("[Other]\r\nLanguage=it\r\n [dISPLAY] ; x\r\n;Language=en\r\n LaNGuaGE = \"".utf8)
        let suffix = Data("\" ; note ".utf8) + Data([0xfc]) + Data("\r\n[Render]\r\nRenderer=gdi".utf8)
        try write(prefix + Data("ES".utf8) + suffix, ini)
        precondition(install.gameLanguage() == "es")
        try install.setGameLanguage("DE")
        let updated = try Data(contentsOf: ini)
        precondition(updated == prefix + Data("de".utf8) + suffix)
        do {
            try install.setGameLanguage("es")
            fatalError("Unsupported language was written")
        } catch is LauncherError {}
        for (original, expected) in [
            ("[Display]\r\n[Other]\r\nLanguage=it", "[Display]\r\nLanguage=en\r\n[Other]\r\nLanguage=it"),
            ("[Other]\nLanguage=it", "[Other]\nLanguage=it\n[Display]\nLanguage=en\n"),
            ("[Display]", "[Display]\nLanguage=en\n"),
            ("[Display]\nLanguage= ; x", "[Display]\nLanguage=en ; x"),
            ("[Display]\nLanguage=fr#ok", "[Display]\nLanguage=en#ok")
        ] {
            try write(Data(original.utf8), ini)
            try install.setGameLanguage("en")
            let result = try Data(contentsOf: ini)
            precondition(result == Data(expected.utf8), "Unexpected output for \(original)")
            precondition(install.gameLanguage() == "en")
        }

        let lock = open(install.root.appendingPathComponent("Game.lock").path, O_CREAT | O_RDWR | O_EXLOCK, 0o600)
        precondition(lock >= 0)
        defer { close(lock) }
        do {
            try install.play()
            fatalError("Second launch accepted")
        } catch let error as LauncherError {
            precondition(error.message.contains("WarBreeds"), "Unexpected error: \(error)")
        }
        do {
            try install.setGameLanguage("fr")
            fatalError("Language changed while playing")
        } catch is LauncherError {}
        precondition(install.gameLanguage() == "en")
        print("PASS: game discovery, incomplete downloads, language settings and launch lock")
    }
}
