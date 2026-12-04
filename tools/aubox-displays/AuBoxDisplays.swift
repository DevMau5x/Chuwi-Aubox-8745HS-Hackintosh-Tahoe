import AppKit

final class DisplayMenu: NSObject, NSApplicationDelegate, NSMenuDelegate {
    private let runtime = URL(fileURLWithPath:
        Bundle.main.object(forInfoDictionaryKey: "AuBoxRuntimePath") as? String ?? "/var/empty",
        isDirectory: true)
    private let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
    private let menu = NSMenu()
    private var busy = false
    private var ready = false
    private var rate: Int?

    func applicationDidFinishLaunching(_ notification: Notification) {
        menu.delegate = self
        item.menu = menu
        refresh()
    }

    private func render() {
        item.button?.image = NSImage(systemSymbolName: "display", accessibilityDescription: "AuBox Displays")
        item.button?.imagePosition = .imageLeading
        item.button?.title = busy ? " …" : rate.map { " \($0) Hz" } ?? ""
        item.button?.toolTip = "AuBox Displays"
        menu.removeAllItems()
        let heading = NSMenuItem(title: "ARZOPA · USB-C", action: nil, keyEquivalent: "")
        heading.isEnabled = false
        menu.addItem(heading)
        let detail = NSMenuItem(
            title: busy ? "Switching refresh rate…" : ready ? "1920 × 1080" : "Experimental framebuffer unavailable",
            action: nil, keyEquivalent: "")
        detail.isEnabled = false
        menu.addItem(detail)
        menu.addItem(.separator())
        for option in [60, 144] {
            let choice = NSMenuItem(title: "\(option) Hz", action: #selector(switchRate(_:)), keyEquivalent: "")
            choice.target = self
            choice.tag = option
            choice.state = rate == option ? .on : .off
            choice.isEnabled = ready && !busy && rate != option
            menu.addItem(choice)
        }
        menu.addItem(.separator())
        menu.addItem(withTitle: "Quit AuBox Displays", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
    }

    func menuWillOpen(_ menu: NSMenu) {
        if !busy { refresh() }
    }

    private func refresh() {
        let process = Process()
        let output = Pipe()
        process.executableURL = runtime.appendingPathComponent("fb1cfg")
        process.arguments = ["show"]
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        rate = nil
        ready = false
        if (try? process.run()) != nil {
            let data = output.fileHandleForReading.readDataToEndOfFile()
            process.waitUntilExit()
            ready = process.terminationStatus == 0
            let status = String(decoding: data, as: UTF8.self)
            if ready && status.hasPrefix("online 1 ") {
                rate = [60, 144].first { status.contains("  \($0).000 Hz ") }
            }
        }
        render()
    }

    @objc private func switchRate(_ sender: NSMenuItem) {
        guard !busy, ready, [60, 144].contains(sender.tag) else { return }
        busy = true
        render()
        let process = Process()
        let output = Pipe()
        let helper = runtime.appendingPathComponent("menu-switch.sh").path
        process.executableURL = URL(fileURLWithPath: "/usr/bin/osascript")
        process.arguments = [
            "-e", "on run argv",
            "-e", "do shell script (quoted form of item 1 of argv & space & quoted form of item 2 of argv) with administrator privileges",
            "-e", "end run", helper, String(sender.tag),
        ]
        process.standardOutput = output
        process.standardError = output
        process.terminationHandler = { process in
            let message = String(decoding: output.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
            DispatchQueue.main.async {
                self.busy = false
                self.refresh()
                if process.terminationStatus != 0 && !message.contains("(-128)") {
                    self.showError(message)
                }
            }
        }
        do {
            try process.run()
        } catch {
            busy = false
            refresh()
            showError(error.localizedDescription)
        }
    }

    private func showError(_ message: String) {
        let alert = NSAlert()
        alert.messageText = "Couldn’t switch USB-C refresh rate"
        alert.informativeText = message.trimmingCharacters(in: .whitespacesAndNewlines)
        alert.runModal()
    }
}

let app = NSApplication.shared
let delegate = DisplayMenu()
app.setActivationPolicy(.accessory)
app.delegate = delegate
app.run()
