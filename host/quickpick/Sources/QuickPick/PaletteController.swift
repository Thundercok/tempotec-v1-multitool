import AppKit
import V1Control

/// The palette: a search line, the matching actions, and a status line.
/// Pick a row (Return, click, ⌘1-9): the command goes to the V1, then the
/// panel hides. A refusal stays on screen briefly so it can be read.
@MainActor
final class PaletteController: NSObject, NSTextFieldDelegate, NSTableViewDataSource, NSTableViewDelegate {
    private static let width: CGFloat = 520
    private static let rowHeight: CGFloat = 30
    private static let visibleRows = 9

    var transport: V1Transport
    var hotkeyLabel = ""

    private let panel: PalettePanel
    private let search = NSTextField()
    private let table = NSTableView()
    private let footer = NSTextField(labelWithString: "")

    private var state: DeviceState?
    private var all: [PaletteAction] = []
    private var rows: [PaletteAction] = []
    private var busy = false
    private var generation = 0   /* bumps on every show/hide; stale async results check it */
    private var statusError: String?

    init(transport: V1Transport) {
        self.transport = transport
        let height = 52 + CGFloat(Self.visibleRows) * Self.rowHeight + 30
        panel = PalettePanel(size: NSSize(width: Self.width, height: height))
        super.init()
        buildViews(height: height)
        panel.onCancel = { [weak self] in self?.hide() }
        panel.onResignKey = { [weak self] in self?.hide() }
        panel.onCommandDigit = { [weak self] d in self?.pick(row: d - 1) }
    }

    var isVisible: Bool { panel.isVisible }

    // MARK: Layout

    private func buildViews(height: CGFloat) {
        let root = NSVisualEffectView(frame: NSRect(x: 0, y: 0, width: Self.width, height: height))
        root.material = .popover
        root.blendingMode = .behindWindow
        root.state = .active
        root.wantsLayer = true
        root.layer?.cornerRadius = 12
        root.layer?.masksToBounds = true
        panel.contentView = root

        search.isBordered = false
        search.drawsBackground = false
        search.focusRingType = .none
        search.font = .systemFont(ofSize: 20, weight: .regular)
        search.placeholderString = "V1…"
        search.delegate = self
        search.cell?.usesSingleLineMode = true
        search.cell?.lineBreakMode = .byTruncatingTail

        let col = NSTableColumn(identifier: NSUserInterfaceItemIdentifier("action"))
        col.width = Self.width - 16
        table.addTableColumn(col)
        table.headerView = nil
        table.rowHeight = Self.rowHeight
        table.intercellSpacing = NSSize(width: 0, height: 0)
        table.backgroundColor = .clear
        table.style = .plain
        table.selectionHighlightStyle = .regular
        table.dataSource = self
        table.delegate = self
        table.target = self
        table.action = #selector(rowClicked)
        table.refusesFirstResponder = true   /* typing always goes to the search line */

        let scroll = NSScrollView()
        scroll.documentView = table
        scroll.drawsBackground = false
        scroll.hasVerticalScroller = true
        scroll.autohidesScrollers = true
        scroll.borderType = .noBorder

        footer.font = .systemFont(ofSize: 11)
        footer.textColor = .secondaryLabelColor
        footer.lineBreakMode = .byTruncatingTail

        let sep = NSBox()
        sep.boxType = .separator

        for v in [search, sep, scroll, footer] as [NSView] {
            v.translatesAutoresizingMaskIntoConstraints = false
            root.addSubview(v)
        }
        NSLayoutConstraint.activate([
            search.topAnchor.constraint(equalTo: root.topAnchor, constant: 12),
            search.leadingAnchor.constraint(equalTo: root.leadingAnchor, constant: 16),
            search.trailingAnchor.constraint(equalTo: root.trailingAnchor, constant: -16),
            search.heightAnchor.constraint(equalToConstant: 28),
            sep.topAnchor.constraint(equalTo: search.bottomAnchor, constant: 8),
            sep.leadingAnchor.constraint(equalTo: root.leadingAnchor),
            sep.trailingAnchor.constraint(equalTo: root.trailingAnchor),
            scroll.topAnchor.constraint(equalTo: sep.bottomAnchor),
            scroll.leadingAnchor.constraint(equalTo: root.leadingAnchor, constant: 6),
            scroll.trailingAnchor.constraint(equalTo: root.trailingAnchor, constant: -6),
            scroll.bottomAnchor.constraint(equalTo: footer.topAnchor, constant: -6),
            footer.leadingAnchor.constraint(equalTo: root.leadingAnchor, constant: 16),
            footer.trailingAnchor.constraint(equalTo: root.trailingAnchor, constant: -16),
            footer.bottomAnchor.constraint(equalTo: root.bottomAnchor, constant: -8),
        ])
    }

    // MARK: Show / hide

    func toggle() {
        if panel.isVisible { hide() } else { show() }
    }

    func show() {
        generation += 1
        busy = false
        search.stringValue = ""
        all = ActionCatalog.actions(for: state)
        refilter(keepSelection: false)
        setFooter(summary(), error: false)
        placeOnActiveScreen()
        panel.makeKeyAndOrderFront(nil)
        panel.makeFirstResponder(search)
        refreshStatus()
    }

    func hide() {
        guard panel.isVisible else { return }
        generation += 1
        busy = false
        panel.orderOut(nil)
    }

    /* Upper third of the screen under the mouse, like Spotlight. */
    private func placeOnActiveScreen() {
        let mouse = NSEvent.mouseLocation
        let screen = NSScreen.screens.first(where: { NSMouseInRect(mouse, $0.frame, false) }) ?? NSScreen.main
        guard let vf = screen?.visibleFrame else { return }
        let size = panel.frame.size
        let x = vf.midX - size.width / 2
        let y = vf.minY + vf.height * 2 / 3 - size.height / 2
        panel.setFrameOrigin(NSPoint(x: x.rounded(), y: min(y, vf.maxY - size.height - 20).rounded()))
    }

    // MARK: Device

    private func refreshStatus() {
        let gen = generation
        let t = transport
        Task { [weak self] in
            let result: Result<CtlReply, Error>
            do { result = .success(try await t.send(.status)) } catch { result = .failure(error) }
            guard let self, self.generation == gen, !self.busy else { return }
            switch result {
            case .success(let reply):
                if let s = reply.state { self.state = s }
                self.statusError = reply.ok ? nil : (reply.error ?? "refused")
            case .failure(let e):
                self.statusError = String(describing: e)
            }
            self.all = ActionCatalog.actions(for: self.state)
            self.refilter(keepSelection: true)
            if let err = self.statusError { self.setFooter(err, error: true) } else { self.setFooter(self.summary(), error: false) }
        }
    }

    private func summary() -> String {
        var parts: [String] = []
        if let s = state {
            switch s.playback {
            case .playing: parts.append("▶ " + s.trackTitle)
            case .paused: parts.append("❚❚ " + s.trackTitle)
            case .stopped: parts.append("■ stopped")
            }
            parts.append("Vol \(s.volume)/\(s.volumeMax)")
            if s.eqOn && !s.eqName.isEmpty { parts.append("EQ \(s.eqName)") }
            if s.crossfeed != .off { parts.append("XF \(s.crossfeed.title)") }
            if s.usb != "off" { parts.append("USB \(s.usb)") }
        } else {
            parts.append("reading V1…")
        }
        if !hotkeyLabel.isEmpty { parts.append(hotkeyLabel) }
        return parts.joined(separator: "  ·  ")
    }

    private func setFooter(_ text: String, error: Bool) {
        footer.stringValue = text
        footer.textColor = error ? .systemRed : .secondaryLabelColor
    }

    private func pick(row: Int) {
        guard !busy, row >= 0, row < rows.count else { return }
        let action = rows[row]
        busy = true
        let gen = generation
        setFooter("→ \(action.title)…", error: false)
        let t = transport
        Task { [weak self] in
            let result: Result<CtlReply, Error>
            do { result = .success(try await t.send(action.command)) } catch { result = .failure(error) }
            guard let self, self.generation == gen else { return }
            self.busy = false
            switch result {
            case .success(let reply) where reply.ok:
                if let s = reply.state { self.state = s }
                self.setFooter("✓ \(action.title)", error: false)
                self.hide(after: 0.25, generation: gen)
            case .success(let reply):
                if let s = reply.state { self.state = s }
                self.setFooter("✗ \(action.title): \(reply.error ?? "refused")", error: true)
                self.hide(after: 2.5, generation: gen)
            case .failure(let e):
                self.setFooter("✗ \(e)", error: true)
                self.hide(after: 3.0, generation: gen)
            }
        }
    }

    /* Hides later unless the palette was hidden, reopened or typed in since. */
    private func hide(after seconds: Double, generation gen: Int) {
        Task { [weak self] in
            try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
            guard let self, self.generation == gen, !self.busy else { return }
            self.hide()
        }
    }

    // MARK: Filtering and keys

    private func refilter(keepSelection: Bool) {
        let selectedID = keepSelection && table.selectedRow >= 0 && table.selectedRow < rows.count
            ? rows[table.selectedRow].id : nil
        rows = Matcher.filter(all, query: search.stringValue)
        table.reloadData()
        var sel = 0
        if let selectedID, let i = rows.firstIndex(where: { $0.id == selectedID }) { sel = i }
        if !rows.isEmpty {
            table.selectRowIndexes(IndexSet(integer: sel), byExtendingSelection: false)
            table.scrollRowToVisible(sel)
        }
    }

    func controlTextDidChange(_ obj: Notification) {
        generation += 1   /* typing cancels a pending auto-hide */
        busy = false
        refilter(keepSelection: false)
        if statusError == nil { setFooter(summary(), error: false) }
    }

    func control(_ control: NSControl, textView: NSTextView, doCommandBy sel: Selector) -> Bool {
        switch sel {
        case #selector(NSResponder.moveDown(_:)):
            move(1)
            return true
        case #selector(NSResponder.moveUp(_:)):
            move(-1)
            return true
        case #selector(NSResponder.insertNewline(_:)):
            pick(row: table.selectedRow)
            return true
        case #selector(NSResponder.cancelOperation(_:)):
            hide()
            return true
        default:
            return false
        }
    }

    private func move(_ d: Int) {
        guard !rows.isEmpty else { return }
        let cur = table.selectedRow < 0 ? 0 : table.selectedRow
        let next = (cur + d + rows.count) % rows.count
        table.selectRowIndexes(IndexSet(integer: next), byExtendingSelection: false)
        table.scrollRowToVisible(next)
    }

    @objc private func rowClicked() {
        pick(row: table.clickedRow)
    }

    // MARK: Table

    func numberOfRows(in tableView: NSTableView) -> Int { rows.count }

    func tableView(_ tableView: NSTableView, viewFor tableColumn: NSTableColumn?, row: Int) -> NSView? {
        let id = NSUserInterfaceItemIdentifier("cell")
        let cell = (tableView.makeView(withIdentifier: id, owner: self) as? ActionCell) ?? ActionCell(identifier: id)
        let a = rows[row]
        cell.title.stringValue = (a.isCurrent ? "✓ " : "    ") + a.title
        let hint = row < 9 ? "⌘\(row + 1)" : ""
        cell.detail.stringValue = [a.detail, hint].filter { !$0.isEmpty }.joined(separator: "   ")
        return cell
    }
}

final class ActionCell: NSTableCellView {
    let title = NSTextField(labelWithString: "")
    let detail = NSTextField(labelWithString: "")

    init(identifier: NSUserInterfaceItemIdentifier) {
        super.init(frame: .zero)
        self.identifier = identifier
        title.font = .systemFont(ofSize: 14)
        title.lineBreakMode = .byTruncatingTail
        detail.font = .systemFont(ofSize: 12)
        detail.textColor = .secondaryLabelColor
        detail.alignment = .right
        detail.lineBreakMode = .byTruncatingHead
        title.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        detail.setContentHuggingPriority(.required, for: .horizontal)
        for v in [title, detail] {
            v.translatesAutoresizingMaskIntoConstraints = false
            addSubview(v)
        }
        NSLayoutConstraint.activate([
            title.leadingAnchor.constraint(equalTo: leadingAnchor, constant: 10),
            title.centerYAnchor.constraint(equalTo: centerYAnchor),
            detail.leadingAnchor.constraint(greaterThanOrEqualTo: title.trailingAnchor, constant: 12),
            detail.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -10),
            detail.centerYAnchor.constraint(equalTo: centerYAnchor),
            detail.widthAnchor.constraint(lessThanOrEqualToConstant: 220),
        ])
    }

    required init?(coder: NSCoder) { fatalError("not used") }
}
