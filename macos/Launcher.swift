import SwiftUI
import AppKit

@main
struct Launcher {
    @MainActor static func main() {
        let args = Array(CommandLine.arguments.dropFirst())
        guard let action = args.first, ["--import", "--play", "--check", "--discover", "--check-updates"].contains(action) else {
            LauncherApp.main()
            return
        }
        let install = Installation()
        do {
            switch action {
            case "--import":
                guard args.count == 2 else { throw LauncherError("Use --import FOLDER", "Aufruf mit --import ORDNER") }
                try install.importGame(from: URL(fileURLWithPath: args[1]))
                print(install.game.path)
            case "--discover":
                guard let source = install.discoveredGame() else { exit(1) }
                print(source.path)
            case "--check-updates":
                let release = try Updater().check()
                print(release.available ? "AVAILABLE" : "CURRENT", release.tag, release.commit.isEmpty ? "download" : release.commit)
            case "--play":
                guard args.count <= 2 else { throw LauncherError("Use --play [en|de|fr]", "Aufruf mit --play [en|de|fr]") }
                try install.play(language: args.dropFirst().first)
            default:
                print("Wine", try install.check().wine.path)
                print("Game", install.game.path)
            }
        } catch {
            fputs(error.localizedDescription + "\n", stderr)
            exit(1)
        }
    }
}

private struct LauncherApp: App {
    var body: some Scene {
        Window("WarBreeds HD", id: "launcher") {
            LauncherView()
        }
        .windowStyle(.hiddenTitleBar)
        .windowResizability(.contentSize)
    }
}

// Wide small caps and the warm hover tint echo the game's original left-hand menu.
private struct MenuTitle: View {
    let title: String

    var body: some View {
        var label = AttributedString()
        var initial = true
        for char in title {
            var glyph = AttributedString(String(char).uppercased())
            glyph.font = .custom("AvenirNext-DemiBold", size: initial ? 33 : 27)
            label += glyph
            initial = char.isWhitespace
        }
        return Text(label).tracking(1.7).lineLimit(1).minimumScaleFactor(0.75)
    }
}

private struct MenuStyle: ButtonStyle {
    @State private var hovered = false
    @Environment(\.isEnabled) private var enabled
    func makeBody(configuration: Configuration) -> some View {
        let lit = (hovered || configuration.isPressed) && enabled
        return configuration.label
            .foregroundStyle(lit ? Color(red: 1, green: 0.79, blue: 0.45) : Color(white: 0.94))
            .shadow(color: lit ? .orange.opacity(0.7) : .black, radius: lit ? 9 : 3)
            .shadow(color: .black, radius: 1, x: 2, y: 2)
            .opacity(enabled ? 1 : 0.66)
            .frame(height: 42, alignment: .leading)
            .contentShape(Rectangle())
            .onHover { hovered = $0 }
    }
}

private struct LauncherView: View {
    private let install = Installation()
    @Environment(\.scenePhase) private var scenePhase
    @State private var installed = Installation().installed
    @State private var busy: String?
    @State private var error: String?
    @State private var controls = false
    @State private var searched = false
    @State private var language = Installation().gameLanguage()
    @State private var savingLanguage = false

    func tr(_ english: String, _ german: String, _ french: String) -> String {
        switch language {
        case "de": return german
        case "fr": return french
        default: return english
        }
    }

    private func message(for error: Error) -> String {
        (error as? LauncherError)?.description(for: language) ?? error.localizedDescription
    }

    private var background: some View {
        ZStack {
            Color(red: 0.045, green: 0.04, blue: 0.10)
            if let url = Bundle.main.url(forResource: "Backdrop", withExtension: "png"),
               let image = NSImage(contentsOf: url) {
                Image(nsImage: image).resizable().scaledToFill()
            }
            LinearGradient(colors: [.black.opacity(0.66), .black.opacity(controls ? 0.63 : 0.08), .clear],
                           startPoint: .leading, endPoint: .trailing)
        }.ignoresSafeArea()
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            if controls {
                bindings
            } else {
                if let busy {
                    MenuTitle(title: busy).foregroundStyle(.white.opacity(0.8)).frame(height: 42)
                } else if installed {
                    Button { play() } label: { MenuTitle(title: tr("Play", "Spielen", "Jouer")) }
                        .keyboardShortcut(.defaultAction).disabled(savingLanguage)
                } else {
                    Button { discover() } label: { MenuTitle(title: tr("Find game", "Spiel suchen", "Rechercher le jeu")) }
                        .keyboardShortcut(.defaultAction)
                }
                if installed {
                    Button { NSWorkspace.shared.open(install.game) } label: {
                        MenuTitle(title: tr("Game folder", "Spielordner", "Dossier du jeu"))
                    }
                } else {
                    Button { selectFolder() } label: { MenuTitle(title: tr("Choose folder", "Ordner wählen", "Choisir un dossier")) }
                        .disabled(busy != nil)
                }
                Button { controls = true } label: { MenuTitle(title: tr("Controls", "Steuerung", "Commandes")) }
                Button { checkUpdates() } label: {
                    MenuTitle(title: tr("Check for updates", "Updates prüfen", "Rechercher des mises à jour"))
                }
                .disabled(busy != nil || savingLanguage)
                Button { NSApplication.shared.terminate(nil) } label: { MenuTitle(title: tr("Quit", "Beenden", "Quitter")) }
                    .disabled(busy != nil)
            }
            Spacer()
            if !controls && !installed && searched && busy == nil {
                Text(tr("No installation found. Choose the folder with WARBREED.EXE.",
                        "Keine Installation gefunden. Wähle den Ordner mit WARBREED.EXE.",
                        "Aucune installation trouvée. Choisissez le dossier contenant WARBREED.EXE."))
                    .font(.body).foregroundStyle(.white).frame(width: 290, alignment: .leading).padding(.bottom, 14)
            }
            languagePicker.padding(.bottom, 8)
            HStack(alignment: .lastTextBaseline) {
                Text("WarBreeds HD").font(.custom("AvenirNext-DemiBold", size: 17)).tracking(1.5)
                Text("v" + (Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? ""))
                    .font(.custom("AvenirNext-Medium", size: 13))
            }
            .foregroundStyle(Color(white: 0.83)).shadow(color: .black, radius: 2)
        }
        .buttonStyle(MenuStyle())
        .padding(.leading, 44).padding(.top, 38).padding(.bottom, 21)
        .frame(width: 800, height: 450, alignment: .topLeading)
        .background(background).clipped().preferredColorScheme(.dark)
        .onAppear { if !installed { discover() } }
        .onChange(of: scenePhase) { phase in
            if phase == .active && busy == nil && !install.installed && searched { discover() }
        }
        .alert("WarBreeds HD", isPresented: Binding(get: { error != nil }, set: { if !$0 { error = nil } })) {
            if installed {
                Button(tr("Show logs", "Protokolle zeigen", "Afficher les journaux")) { NSWorkspace.shared.open(install.root) }
            }
            Button("OK") { error = nil }
        } message: { Text(error ?? "") }
    }

    private var languagePicker: some View {
        let options = [("de", "🇩🇪", "Deutsch"), ("en", "🇬🇧", "English"), ("fr", "🇫🇷", "Français")]
        let gold = Color(red: 1, green: 0.79, blue: 0.45)
        let selectedName = options.first { $0.0 == language }?.2 ?? language.uppercased()
        return HStack(spacing: 5) {
            ForEach(options, id: \.0) { code, flag, name in
                let selected = code == language
                Button { chooseLanguage(code) } label: {
                    Text(flag).font(.system(size: 26))
                        .frame(width: 42, height: 35)
                        .background(selected ? gold.opacity(0.18) : .black.opacity(0.3),
                                    in: RoundedRectangle(cornerRadius: 6))
                        .overlay(RoundedRectangle(cornerRadius: 6).strokeBorder(selected ? gold : .clear, lineWidth: 1.5))
                        .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .help(tr("Set language to ", "Sprache ändern auf ", "Choisir la langue ") + name)
                .accessibilityLabel(name)
                .accessibilityAddTraits(selected ? .isSelected : [])
            }
            Text(selectedName).font(.custom("AvenirNext-DemiBold", size: 15))
                .foregroundStyle(gold).shadow(color: .black, radius: 2)
                .padding(.leading, 5).accessibilityHidden(true)
        }
        .disabled(!installed || busy != nil || savingLanguage)
    }

    private func chooseLanguage(_ code: String) {
        guard installed, busy == nil, !savingLanguage, language != code else { return }
        savingLanguage = true
        let copy = install
        Task {
            do {
                try await Task.detached { try copy.setGameLanguage(code) }.value
                language = code
            } catch { self.error = message(for: error) }
            savingLanguage = false
        }
    }

    private var bindings: some View {
        VStack(alignment: .leading, spacing: 13) {
            MenuTitle(title: tr("Controls", "Steuerung", "Commandes")).padding(.bottom, 6)
            shortcut(tr("Space", "Leertaste", "Espace"), tr("Skip movie", "Video überspringen", "Passer la vidéo"))
            shortcut("⌥  +  ↩", tr("Fullscreen", "Vollbild umschalten", "Plein écran"))
            shortcut(tr("Wheel", "Mausrad", "Molette"), tr("Zoom", "Zoomen", "Zoom"))
            shortcut("← ↑ ↓ →", tr("Move camera", "Kamera bewegen", "Déplacer la caméra"))
            shortcut("Esc", tr("Pause menu", "Pausenmenü", "Menu de pause"))
            Button { controls = false } label: { MenuTitle(title: tr("Back", "Zurück", "Retour")) }
                .keyboardShortcut(.cancelAction).padding(.top, 9)
        }
        .foregroundStyle(.white).shadow(color: .black, radius: 3)
    }

    private func shortcut(_ key: String, _ action: String) -> some View {
        HStack(spacing: 13) {
            Text(key).frame(width: 111, alignment: .leading).foregroundStyle(Color(red: 1, green: 0.79, blue: 0.45))
            Text(action)
        }.font(.custom("AvenirNext-DemiBold", size: 18))
    }

    private func updateAlert(_ title: String, _ detail: String, _ buttons: [String]) -> NSApplication.ModalResponse {
        let alert = NSAlert()
        alert.messageText = title
        alert.informativeText = detail
        for button in buttons { alert.addButton(withTitle: button) }
        // Only a deliberate selection may install an update.
        if buttons.count == 3 {
            alert.buttons[0].keyEquivalent = "\u{1b}"
            alert.buttons[1].keyEquivalent = ""
        }
        return alert.runModal()
    }

    private func checkUpdates() {
        guard busy == nil, !savingLanguage else { return }
        busy = tr("Checking for updates…", "Suche nach Updates …", "Recherche de mises à jour…")
        let updater = Updater()
        Task { @MainActor in
            defer { busy = nil }
            do {
                let release = try await Task.detached { try updater.check() }.value
                if !release.available {
                    _ = updateAlert(tr("WarBreeds HD is up to date.", "WarBreeds HD ist aktuell.",
                                       "WarBreeds HD est à jour."),
                                    tr("You have version \(updater.installed). The latest release is \(release.version).",
                                       "Du hast Version \(updater.installed). Die neueste Version ist \(release.version).",
                                       "Vous avez la version \(updater.installed). La dernière version est la \(release.version)."),
                                    ["OK"])
                    return
                }
                let versions = tr("Version \(release.version) is available. You have \(updater.installed).",
                                  "Version \(release.version) ist verfügbar. Du hast \(updater.installed).",
                                  "La version \(release.version) est disponible. Vous avez la \(updater.installed).") + "\n\n"
                if !updater.inCheckout {
                    let choice = updateAlert(tr("Update available", "Update verfügbar", "Mise à jour disponible"), versions + tr(
                        "Download the Mac version from the release page, quit this app and replace it with the new one. Your game and saved games stay where they are.",
                        "Lade die Mac-Version von der Release-Seite herunter, beende diese App und ersetze sie durch die neue. Dein Spiel und deine Spielstände bleiben, wo sie sind.",
                        "Téléchargez la version Mac depuis la page de la version, quittez cette app et remplacez-la par la nouvelle. Votre jeu et vos sauvegardes restent en place."), [
                        tr("Open download page", "Download-Seite öffnen", "Ouvrir la page de téléchargement"),
                        tr("Later", "Später", "Plus tard")
                    ])
                    if choice == .alertFirstButtonReturn, let url = release.page { NSWorkspace.shared.open(url) }
                    return
                }
                let title = tr("Install update?", "Update installieren?", "Installer la mise à jour ?")
                let detail = versions + tr(
                    "The launcher will update your local copy of the project and build this release on your Mac. The previous app will be saved in dist/Backups. Your saved games stay untouched.",
                    "Der Launcher aktualisiert deine lokale Kopie des Projekts und baut diese Version auf deinem Mac. Die bisherige App bleibt unter dist/Backups erhalten. Deine Spielstände bleiben unverändert.",
                    "Le lanceur mettra à jour votre copie locale du projet et compilera cette version sur votre Mac. L’ancienne app sera conservée dans dist/Backups. Vos sauvegardes resteront intactes.")
                let choice = updateAlert(title, detail, [
                    tr("Cancel", "Abbrechen", "Annuler"),
                    tr("Install", "Installieren", "Installer"),
                    tr("Release notes", "Versionshinweise", "Notes de version")
                ])
                if choice == .alertThirdButtonReturn,
                   let url = release.page {
                    NSWorkspace.shared.open(url)
                }
                guard choice == .alertSecondButtonReturn else { return }
                busy = tr("Installing update…", "Update läuft …", "Mise à jour en cours…")
                try await Task.detached { try updater.install(release) }.value
                _ = updateAlert(tr("Update installed", "Update installiert", "Mise à jour installée"),
                    tr("Quit and reopen WarBreeds HD to use the new version.",
                       "Beende WarBreeds HD und öffne die App erneut, um die neue Version zu nutzen.",
                       "Quittez puis rouvrez WarBreeds HD pour utiliser la nouvelle version."),
                    [tr("Quit", "Beenden", "Quitter")])
                NSApplication.shared.terminate(nil)
            } catch {
                let title = tr("Update failed", "Update fehlgeschlagen", "Échec de la mise à jour")
                var buttons = ["OK"]
                if FileManager.default.isReadableFile(atPath: updater.log.path) {
                    buttons.append(tr("Open Update.log", "Update.log öffnen", "Ouvrir Update.log"))
                }
                if updateAlert(title, message(for: error), buttons) == .alertSecondButtonReturn {
                    NSWorkspace.shared.open(updater.log)
                }
            }
        }
    }

    private func discover() {
        guard busy == nil else { return }
        busy = tr("Searching…", "Suche läuft …", "Recherche…")
        let copy = install
        Task {
            let folder = await Task.detached { copy.discoveredGame() }.value
            searched = true
            if let folder { importFolder(folder) }
            else { busy = nil }
        }
    }

    private func selectFolder() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.message = tr("Select the folder containing WARBREED.EXE.", "Wähle den Ordner mit WARBREED.EXE.", "Choisissez le dossier contenant WARBREED.EXE.")
        if panel.runModal() == .OK, let url = panel.url { importFolder(url) }
    }

    private func importFolder(_ source: URL) {
        busy = tr("Importing…", "Import läuft …", "Importation…")
        let copy = install
        Task {
            do { try await Task.detached { try copy.importGame(from: source) }.value }
            catch { self.error = message(for: error) }
            installed = copy.installed
            language = copy.gameLanguage()
            busy = nil
        }
    }

    private func play() {
        guard busy == nil, !savingLanguage else { return }
        busy = tr("Game running", "Spiel läuft", "Jeu en cours")
        let copy = install
        Task {
            do { try await Task.detached { try copy.play() }.value }
            catch { self.error = message(for: error) }
            installed = copy.installed
            language = copy.gameLanguage()
            busy = nil
        }
    }
}
