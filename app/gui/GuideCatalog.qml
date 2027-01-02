import QtQuick

import ShortcutManager 1.0

/*
 * ── What the Guide explains (Settings → Guide) ──────────────────────────────────────────────────
 *
 * One entry per feature that is hard to find by itself, or that only makes sense once seen. A lesson
 * is added by drawing its scene (GuideScene, with GuideKit) and writing its entry here.
 *
 *   group    the heading it stands under (`groups`, in the list's order: StreamTweak's last)
 *   lead     one sentence beside the title, under the scene
 *   steps    three { title, desc, keys }, in step with the scene; `keys` are PadGlyph buttons, `kb`
 *            the same ones on the keyboard, one for one, and `kbDesc` the words when they name a
 *            control. No `kb` = the keyboard has no way to do it, and the pad's buttons stay
 *   note     the line under the lead, after `noteKey`'s glyph when it has one (kbNoteKey, kbNote)
 *   goes     where the button leads, and `button` its words: a setting's own row, "shortcut:<pad
 *            action>", "section:<tab>" of the host, "home", "profiles" — SettingsScreen.guideGo;
 *            `kbGoes` in its place while the keyboard is in use
 *
 * ⚠️⚠️ Nothing goes in here that was not checked in the code it describes (Marcello, 22/12/2026):
 * the gesture, the condition, where the setting is, and what happens without StreamTweak.
 * ⚠️ Words obey G7: a sentence at most, "this device" and "host", no button letters in the text —
 * the glyphs say them, in the controller's own marks.
 */
QtObject {
    id: catalog

    readonly property var groups: [
        { key: "around",      title: qsTr("Getting around") },
        { key: "stream",      title: qsTr("While streaming") },
        { key: "sofa",        title: qsTr("From the sofa") },
        { key: "streamtweak", title: qsTr("With StreamTweak") }
    ]

    // A step whose buttons are a shortcut of Settings → Shortcuts: drawn with the buttons it has now,
    // greyed and saying so when it is off. `rev` is ShortcutManager.revision, passed so that the binding
    // that calls this depends on it: a call alone registers no dependency.
    // `kbAction` is the same shortcut on the keyboard, -1 when there is none; `rows` the keyboard's.
    function _shortcut(rev, rows, action, kbAction, title, desc) {
        var isOff = qsTr("This shortcut is off. Turn it on in Shortcuts.")
        var sc = ShortcutManager.padShortcut(action)
        var on = sc.enabled === true
        var s = { title: title, desc: on ? desc : isOff,
                  keys: sc.buttons ? sc.buttons.map(function(b) { return b.key }) : [], off: !on }
        for (var i = 0; i < rows.length; i++) {
            if (rows[i].action !== kbAction) continue
            var mods = ShortcutManager.modifierLabel(rows[i].modifiers)
            s.kb = (mods !== "" ? mods.split(" + ") : []).concat([rows[i].label])
            s.kbOff = rows[i].enabled !== true
            s.kbDesc = s.kbOff ? isOff : desc
        }
        return s
    }
    function _step(title, desc, keys, kb, kbDesc) {
        return { title: title, desc: desc, keys: keys || [], kb: kb || null, kbDesc: kbDesc || "" }
    }

    readonly property var lessons: {
        var rev = ShortcutManager.revision
        var kb = ShortcutManager.keyboardModel()
        return [
        // ═══ Getting around ═══
        {
            id: "hosts", group: "around", scene: "GuideSceneHosts.qml",
            name: qsTr("Hosts and profiles"),
            lead: qsTr("Change host and profile from anywhere on Home"),
            steps: [
                _step(qsTr("Change host"), qsTr("The hosts are in the strip at the top. It goes round, and ends on Add a host."), ["LB", "RB"], ["PgUp", "PgDn"]),
                _step(qsTr("Change profile"), qsTr("The host’s profile moves to the next one, with its own stream settings."), ["LT", "RT"], ["Q", "E"]),
                _step(qsTr("Or pick it from a list"), qsTr("On the profile’s name, it opens all of them with what each one sets."), ["A"], ["Enter"])
            ],
            noteKey: "", note: qsTr("The profile changes the same way on the host’s page"),
            goes: "home", button: qsTr("Go to Home")
        },
        {
            id: "library", group: "around", scene: "GuideSceneLibrary.qml",
            name: qsTr("Library"),
            lead: qsTr("The host’s page: its games, its apps, and a search over both"),
            steps: [
                _step(qsTr("Shelf or Grid"), qsTr("Click the left stick: two rows of covers become a wall of them, and back."), ["LS"],
                      ["V"], qsTr("Two rows of covers become a wall of them, and back.")),
                _step(qsTr("Search, Games, Apps"), qsTr("The three stops at the top. The page opens on the section you used last."), ["LB", "RB"], ["PgUp", "PgDn"]),
                _step(qsTr("Search"), qsTr("It opens the keyboard. Part of the name is enough, capitals and accents do not matter."), ["A"],
                      ["/"], qsTr("From anywhere on the page. Part of the name is enough, capitals and accents do not matter."))
            ],
            noteKey: "", note: qsTr("With a keyboard, / or Ctrl+F opens the search"),
            kbNote: qsTr("Ctrl+F opens the search too"),
            goes: "library", button: qsTr("Open Interface")
        },
        {
            id: "order", group: "around", scene: "GuideSceneOrder.qml",
            name: qsTr("Your own order"),
            lead: qsTr("Every host keeps its own order for the library"),
            steps: [
                _step(qsTr("Choose the order"), qsTr("On the host’s page: A-Z, Custom or Last launched, for games and apps together."), ["START"], ["P"]),
                _step(qsTr("Pick a cover up"), qsTr("Only in Custom: click the right stick and the cover is in your hand."), ["RS"],
                      ["M"], qsTr("Only in Custom: it takes the cover in your hand.")),
                _step(qsTr("Put it down"), qsTr("Left and right carry it along, up and down move it between Games and Apps."), ["DPADX", "A"], ["◀ ▶", "Enter"])
            ],
            noteKey: "B", note: qsTr("Puts everything back · in Grid, the click moves it to the other section at once"),
            kbNoteKey: "Esc", kbNote: qsTr("Puts everything back · in Grid, the cover moves to the other section at once"),
            goes: "home", button: qsTr("Go to Home")
        },
        {
            id: "profiles", group: "around", scene: "GuideSceneProfiles.qml",
            name: qsTr("Profiles and games"),
            lead: qsTr("Where a stream takes each of its settings from"),
            steps: [
                _step(qsTr("Global"), qsTr("What you choose in Settings is where every stream starts from.")),
                _step(qsTr("A host’s profile"), qsTr("It changes only the rows you choose, on that host. The others stay Global.")),
                _step(qsTr("One game"), qsTr("On its cover, it opens the game’s own settings. They go over the profile."), ["SELECT"], ["G"])
            ],
            noteKey: "X", kbNoteKey: "X", note: qsTr("On a changed row, gives it back the value it had before"),
            goes: "profiles", button: qsTr("Open Profiles")
        },
        // ═══ While streaming ═══
        {
            id: "quickmenu", group: "stream", scene: "GuideSceneQuickMenu.qml",
            name: qsTr("Quick menu"),
            lead: qsTr("Eight Windows commands for the host, sent from the controller while you stream"),
            steps: [
                _shortcut(rev, kb, ShortcutManager.PAD_QUICK_MENU, -1, qsTr("Open the wheel"),
                          qsTr("Press these together. The wheel opens on the side away from the Card.")),
                _step(qsTr("Choose a command"), qsTr("Lean the right stick towards it. Let go and it stays chosen."), ["RSMOVE"]),
                _step(qsTr("Send it"), qsTr("The host receives the keys shown on the wheel, and the wheel closes."), ["A"])
            ],
            noteKey: "B", note: qsTr("Closes the wheel without sending · works with any host"),
            goes: "shortcut:" + ShortcutManager.PAD_QUICK_MENU, button: qsTr("Open Shortcuts")
        },
        {
            // Thresholds: FFmpegVideoDecoder::overlayThresholds; only the Default preset's lines turn red.
            id: "overlay", group: "stream", scene: "GuideSceneOverlay.qml",
            name: qsTr("Card and Bar"),
            lead: qsTr("The stream’s live figures, as one line or as a panel"),
            steps: [
                _shortcut(rev, kb, ShortcutManager.PAD_BAR, ShortcutManager.KB_BAR, qsTr("The Bar"), qsTr("The main figures in one line at the top. The same shortcut hides it.")),
                _shortcut(rev, kb, ShortcutManager.PAD_STATS, ShortcutManager.KB_STATS, qsTr("The Card"), qsTr("The figures in a corner, by section. It takes the Bar’s place.")),
                _step(qsTr("A red figure"), qsTr("Something is wrong: 1% of frames lost, latency over 60\u00a0ms, or decoding too slow."))
            ],
            noteKey: "", note: qsTr("What each one shows is chosen in Overlay, on the Card and the Bar themselves"),
            goes: "overlay", button: qsTr("Open Overlay")
        },
        {
            id: "streamsettings", group: "stream", scene: "GuideSceneStreamSettings.qml",
            name: qsTr("Stream settings"),
            lead: qsTr("Change resolution, frame rate, bitrate and more without leaving the game"),
            steps: [
                _shortcut(rev, kb, ShortcutManager.PAD_STREAM_SETTINGS, ShortcutManager.KB_STREAM_SETTINGS, qsTr("Open the panel"), qsTr("Seven tiles at the bottom of the stream, with the values in use.")),
                _step(qsTr("Change a value"), qsTr("Left and right choose the tile, up and down its value."), ["DPADX", "DPAD_UP", "DPAD_DOWN"], ["◀ ▶", "▲", "▼"]),
                _step(qsTr("Apply"), qsTr("The stream reconnects for a moment and goes on with the new values."), ["A"], ["Enter"])
            ],
            noteKey: "Y", kbNoteKey: "S", note: qsTr("Saves them too, where the label at the top right says: Global, the profile or the game"),
            goes: "shortcut:" + ShortcutManager.PAD_STREAM_SETTINGS, kbGoes: "kbshortcut:" + ShortcutManager.KB_STREAM_SETTINGS,
            button: qsTr("Open Shortcuts")
        },
        {
            id: "mouse", group: "stream", scene: "GuideSceneMouse.qml",
            name: qsTr("Mouse control"),
            lead: qsTr("The controller becomes the host’s mouse, for a desktop or a launcher"),
            steps: [
                _step(qsTr("Hold, then let go"), qsTr("Keep it down for about a second while streaming. A notice says the mouse is on."), ["START"]),
                _step(qsTr("Point and click"), qsTr("The right stick moves the pointer, the other two are the left and the right click."), ["RSMOVE", "RB", "RT"]),
                _step(qsTr("Type"), qsTr("Opens a keyboard on the host’s screen, and closes it again."), ["SELECT"])
            ],
            noteKey: "START", note: qsTr("Hold it again to turn the mouse off · the left stick scrolls"),
            goes: "mouse", button: qsTr("Open Input")
        },
        {
            id: "end", group: "stream", scene: "GuideSceneEnd.qml",
            name: qsTr("Pause and Quit"),
            lead: qsTr("Two ways out of a stream: one leaves the game open on the host, one closes it"),
            steps: [
                _shortcut(rev, kb, ShortcutManager.PAD_PAUSE, ShortcutManager.KB_PAUSE, qsTr("Pause"), qsTr("The stream ends here. On the host the game stays open.")),
                _step(qsTr("Resume"), qsTr("Home says Streaming now, and takes you back into the game."), ["A"], ["Enter"]),
                _shortcut(rev, kb, ShortcutManager.PAD_QUIT, ShortcutManager.KB_QUIT, qsTr("Quit"), qsTr("The stream ends and the host closes the game. Save first."))
            ],
            noteKey: "X", kbNoteKey: "X",
            note: qsTr("On Resume, quits the game without going back into it · some games, such as Xbox app ones, can stay open"),
            goes: "shortcut:" + ShortcutManager.PAD_PAUSE, kbGoes: "kbshortcut:" + ShortcutManager.KB_PAUSE,
            button: qsTr("Open Shortcuts")
        },
        {
            id: "pacing", group: "stream", scene: "GuideScenePacing.qml",
            name: qsTr("Frame pacing and VRR"),
            lead: qsTr("Three ways to keep motion even. All three need V-Sync."),
            steps: [
                _step(qsTr("Frame pacing"), qsTr("Frames arrive a little early or late, and are shown at an even beat.")),
                _step(qsTr("Fractional V-Sync"), qsTr("Each frame stays for whole refreshes: 72\u00a0FPS on 144\u00a0Hz. Needs Frame pacing.")),
                _step(qsTr("VRR"), qsTr("The screen waits for the frame instead. Needs a variable-refresh display."))
            ],
            noteKey: "", note: qsTr("Fractional V-Sync and VRR are experimental · VRR turns Fractional V-Sync off"),
            goes: "pacing", button: qsTr("Open Video")
        },
        {
            id: "pyrowave", group: "stream", scene: "GuideScenePyroWave.qml",
            name: qsTr("PyroWave"),
            lead: qsTr("A video codec for wired networks: very fast, and very hungry"),
            steps: [
                _step(qsTr("Every frame on its own"), qsTr("A lost packet blurs part of one frame, and the next one is clean.")),
                _step(qsTr("Hundreds of Mbps"), qsTr("It needs a cable and a Vibeshine or Vibepollo host. The others stream H.264.")),
                _step(qsTr("Test it first"), qsTr("PyroWave Test, in the host’s Options, measures network and device and offers a bitrate."))
            ],
            noteKey: "", note: qsTr("The test needs Vibeshine or Vibepollo 2.0.1 or later"),
            goes: "codec", button: qsTr("Open Video")
        },
        // ═══ From the sofa ═══
        {
            id: "wake", group: "sofa", scene: "GuideSceneWake.qml",
            name: qsTr("Wake and unlock"),
            lead: qsTr("Turn a host on and sign it in without getting up"),
            steps: [
                _step(qsTr("Wake"), qsTr("On an offline host, it sends the wake signal and follows each step."), ["A"], ["Enter"]),
                _step(qsTr("Type its PIN"), qsTr("If the host stops at its sign-in screen, this pad opens. Three tries."), ["A"],
                      ["0–9"], qsTr("If the host stops at its sign-in screen, this pad opens. Type the PIN, then Enter.")),
                _step(qsTr("Ready"), qsTr("The host is signed in, and nothing is left running on it."))
            ],
            noteKey: "", note: qsTr("Wake needs Wake-on-LAN on the host · the PIN pad needs StreamTweak there"),
            goes: "home", button: qsTr("Go to Home")
        },
        {
            id: "tv", group: "sofa", scene: "GuideSceneTv.qml",
            name: qsTr("TV"),
            lead: qsTr("An LG TV that comes on and goes off with this PC"),
            steps: [
                _step(qsTr("Pair it once"), qsTr("StreamLight finds the TV on the network. Press Allow with the TV’s remote.")),
                _step(qsTr("This PC starts"), qsTr("The TV comes on and shows this PC, at the sign-in screen too.")),
                _step(qsTr("This PC shuts down"), qsTr("The TV goes off with it. A restart or sleep leaves it on."))
            ],
            noteKey: "", note: qsTr("LG webOS TVs only · a TV showing something else is left alone"),
            goes: "tv", button: qsTr("Open TV")
        },
        {
            id: "signin", group: "sofa", scene: "GuideSceneSignIn.qml",
            name: qsTr("Start at sign-in"),
            lead: qsTr("StreamLight opens when you sign in to Windows, and asks where to go"),
            steps: [
                _step(qsTr("Sign in to Windows"), qsTr("StreamLight comes up first and waits for your choice.")),
                _step(qsTr("Start StreamLight"), qsTr("Or do nothing: it opens by itself after 10\u00a0seconds."), ["A"], ["Enter"]),
                _step(qsTr("Windows desktop"), qsTr("StreamLight closes, and the desktop is there."), ["B"], ["Esc"])
            ],
            noteKey: "", note: qsTr("Off until you turn it on · no host is contacted before you choose"),
            goes: "signin", button: qsTr("Open Interface")
        },
        // ═══ With StreamTweak ═══
        {
            // Facts: linkmatcher.cpp (only downward, wired paths only, before connecting, waits for
            // the host), HomeScreen.maybeAskLinkRestore (the question, on Home) and the measures of
            // §38 — losses fall by some 90 times, they do not reach zero: never write "none".
            id: "link", group: "streamtweak", scene: "GuideSceneLink.qml",
            name: qsTr("Link matching"),
            lead: qsTr("The host comes down to this device’s wired speed before the stream starts"),
            steps: [
                _step(qsTr("Without StreamTweak"), qsTr("Each frame leaves in a burst. What the slower link cannot take is lost, often the sound.")),
                _step(qsTr("StreamLight asks first"), qsTr("Before connecting, it asks the host for this device’s speed and waits for the change.")),
                _step(qsTr("With StreamTweak"), qsTr("The bursts fit the link. Back on Home, StreamLight asks whether to restore the speed."))
            ],
            noteKey: "", note: qsTr("Needs a cable on both sides"),
            goes: "link", button: qsTr("Open Network")
        },
        {
            id: "wait", group: "streamtweak", scene: "GuideSceneWait.qml",
            name: qsTr("Wait for the game"),
            lead: qsTr("The launch screen stays up until the game is really on screen"),
            steps: [
                _step(qsTr("Without it"), qsTr("The stream opens on the host’s desktop while the game is still starting.")),
                _step(qsTr("With it"), qsTr("StreamTweak tells when the game appears, and the launch screen goes.")),
                _step(qsTr("See the host"), qsTr("Ends the wait at once, for a launcher that wants an answer."), ["B"], ["Esc"])
            ],
            noteKey: "", note: qsTr("Off until you turn it on · a resumed game never waits"),
            goes: "section:setup", button: qsTr("Open Setup")
        },
        {
            id: "sessions", group: "streamtweak", scene: "GuideSceneSessions.qml",
            name: qsTr("Session report"),
            lead: qsTr("Every stream leaves a verdict, and the figures behind it"),
            steps: [
                _step(qsTr("The history"), qsTr("Every session with its game, how long it lasted and its verdict.")),
                _step(qsTr("Four checks"), qsTr("Frame drops, RTT, host latency and late frames decide the verdict.")),
                _step(qsTr("The timeline"), qsTr("Open it and move the right stick to read any moment of the stream."), ["A", "RSCROLLX"],
                      ["Enter", "◀ ▶"], qsTr("Open it and move along it to read any moment of the stream."))
            ],
            noteKey: "", note: qsTr("In the host’s StreamTweak pages, under Sessions"),
            goes: "section:sessions", button: qsTr("Open Sessions")
        },
        {
            id: "power", group: "streamtweak", scene: "GuideScenePower.qml",
            name: qsTr("Host power"),
            lead: qsTr("Sleep, restart or shut down the host and this device from one window"),
            steps: [
                _step(qsTr("Open Power"), qsTr("On Home. One row for the host, one for this device."), ["X"], ["X"]),
                _step(qsTr("Choose"), qsTr("Each row offers only what that machine can do."), ["DPADX"], ["◀ ▶"]),
                _step(qsTr("Confirm"), qsTr("The host goes first, this device only after the host has answered."), ["A"], ["Enter"])
            ],
            noteKey: "", note: qsTr("With updates waiting, Restart becomes Update & restart"),
            goes: "home", button: qsTr("Go to Home")
        },
        {
            id: "figures", group: "streamtweak", scene: "GuideSceneFigures.qml",
            name: qsTr("The host’s figures"),
            lead: qsTr("How hard the host is working, live in the Card"),
            steps: [
                _step(qsTr("Without StreamTweak"), qsTr("The Card stops at the stream, the network and this device.")),
                _step(qsTr("Turn on Host metrics"), qsTr("In Overlay the Card is the list: go to the line and switch it on."), ["A"], ["Enter"]),
                _step(qsTr("With StreamTweak"), qsTr("GPU, encoder, temperature, video memory, CPU and network, once a second."))
            ],
            noteKey: "", note: qsTr("GPU temperature comes from NVIDIA hosts only"),
            goes: "overlay", button: qsTr("Open Overlay")
        },
        {
            id: "pages", group: "streamtweak", scene: "GuideScenePages.qml",
            name: qsTr("The host’s pages"),
            lead: qsTr("The host’s own controls, on this device"),
            steps: [
                _step(qsTr("StreamTweak’s button"), qsTr("On Home, between Profiles and Options."), ["A"], ["Enter"]),
                _step(qsTr("Approve this device"), qsTr("Once, on the host: check that the PIN is the same on both screens.")),
                _step(qsTr("Go through the tabs"), qsTr("Dashboard, Sessions, Library, Apps and more. Setup is always the last."), ["LB", "RB"], ["PgUp", "PgDn"])
            ],
            noteKey: "", note: qsTr("To change things on the host, this device needs Host management there"),
            goes: "section:dashboard", button: qsTr("Open StreamTweak")
        },
        {
            id: "clipboard", group: "streamtweak", scene: "GuideSceneClipboard.qml",
            name: qsTr("Shared clipboard"),
            lead: qsTr("Copy on one side and paste on the other, while you stream"),
            steps: [
                _step(qsTr("From here to the host"), qsTr("Text copied on this device can be pasted in the stream.")),
                _step(qsTr("And back"), qsTr("Text copied in the stream can be pasted on this device.")),
                _step(qsTr("Passwords"), qsTr("Copied from a password manager, they are cleared on the other side within 60\u00a0seconds."))
            ],
            noteKey: "", note: qsTr("Off until you turn it on · text only, up to 32\u00a0KB"),
            goes: "section:setup", button: qsTr("Open Setup")
        },
        {
            // Facts: shareMicrophone (off by default), MicShare (asks the host as the stream starts, no
            // voice before), MicSender (muting closes the microphone), OverlayManager::setMicMuted.
            id: "microphone", group: "streamtweak", scene: "GuideSceneMicrophone.qml",
            name: qsTr("Shared microphone"),
            lead: qsTr("Talk from this device in the host’s games and voice apps"),
            steps: [
                _step(qsTr("Turn it on"), qsTr("Share microphone, in the host’s Setup tab. It starts with the next stream.")),
                _step(qsTr("Talk"), qsTr("The host hears you through a virtual microphone, its default one meanwhile.")),
                _shortcut(rev, kb, ShortcutManager.PAD_MIC, ShortcutManager.KB_MIC, qsTr("Mute"),
                          qsTr("The microphone closes, and an icon stays on screen until you unmute."))
            ],
            noteKey: "", note: qsTr("Needs StreamTweak 10.8 · on the host, set up Microphone and allow UDP 47997"),
            goes: "section:setup", button: qsTr("Open Setup")
        },
        {
            id: "hue", group: "streamtweak", scene: "GuideSceneHue.qml",
            name: qsTr("Hue Sync"),
            lead: qsTr("A Hue bridge follows one device at a time. This decides which one."),
            steps: [
                _step(qsTr("Without StreamTweak"), qsTr("Hue Sync starts on the host and takes the lights from this device.")),
                _step(qsTr("The host waits"), qsTr("With this rule, Hue Sync starts there only when no other device is syncing.")),
                _step(qsTr("Take back"), qsTr("Restarts Hue Sync on this device, and the lights come back."), ["A"], ["Enter"])
            ],
            noteKey: "", note: qsTr("Needs Philips Hue Sync, and the bridge paired in the host’s Hue Sync tab"),
            goes: "section:hue", button: qsTr("Open Hue Sync")
        },
        {
            id: "art", group: "streamtweak", scene: "GuideSceneArt.qml",
            name: qsTr("Game art and stores"),
            lead: qsTr("The host’s page takes the look of the game in focus"),
            steps: [
                _step(qsTr("Without StreamTweak"), qsTr("The blurred cover, or what Steam has under the same name if you allow it.")),
                _step(qsTr("With StreamTweak"), qsTr("The host finds each game’s wallpaper and logo, StreamLight downloads them.")),
                _step(qsTr("Which store"), qsTr("Beside the hours you have played, the mark of the store the game comes from."))
            ],
            noteKey: "", note: qsTr("Wallpapers and logos need StreamTweak 10.5 on the host"),
            goes: "art", button: qsTr("Open Interface")
        }
        ]
    }

    function inGroup(key) { return lessons.filter(function(l) { return l.group === key }) }
    // Every lesson, in the order the list shows them.
    function ordered() {
        var out = []
        for (var i = 0; i < groups.length; i++) out = out.concat(inGroup(groups[i].key))
        return out
    }
    function byId(id) {
        for (var i = 0; i < lessons.length; i++) if (lessons[i].id === id) return lessons[i]
        return null
    }
}
