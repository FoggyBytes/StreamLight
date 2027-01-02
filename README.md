## <img src="installer/resources/streamlight.png" alt="" width="32" height="32" align="absmiddle"> StreamLight

[![Platform](https://img.shields.io/badge/Platform-Windows%2010%20%7C%2011-blue.svg)](https://github.com/FoggyBytes/StreamLight) [![Framework](https://img.shields.io/badge/Framework-Qt%206-brightgreen.svg)](https://www.qt.io/) [![Downloads](.badges/downloads.svg)](https://github.com/FoggyBytes/StreamLight/releases) [![Built on Moonlight](https://img.shields.io/badge/built%20on-Moonlight-blue?&logo=github)](https://github.com/moonlight-stream/moonlight-qt) [![Built with Claude Code](https://img.shields.io/badge/Built%20with-Claude%20Code-brightgreen.svg)](https://claude.ai/code) [![Support on Ko-fi](https://img.shields.io/badge/Support-Ko--fi-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/foggybytes)

<div align="center">
  <img width="3840" height="2160" alt="StreamLight in the light theme" src=".github/images/streamlight.png" />
</div>

**StreamLight** is the client half of the FoggyBytes streaming duo: a fork of [Moonlight](https://github.com/moonlight-stream/moonlight-qt) with a gamepad-first interface and native integration with its host-side companion, [**StreamTweak**](https://github.com/FoggyBytes/StreamTweak).

The streaming engine is upstream Moonlight's — FFmpeg, D3D11VA, DXVA2, libplacebo, `moonlight-common-c` — with Nonary's VRR pacing added in 6.0.0 and his PyroWave codec in 6.4.0. What is new sits around it: the interface, and everything the two apps can do together over a local TCP bridge — host link matching, host metrics in the overlay, the store each game comes from, session quality reports, remote power-off and Windows Update, Tailscale, and signing a woken host in with its PIN from the sofa.

<div align="center">
  <img width="3840" height="2160" alt="StreamLight in the dark theme" src=".github/images/streamdark.png" />
</div>

## ✅ Compatibility

Windows 10 and 11. Works as an ordinary Moonlight-compatible client against any **Sunshine / Apollo / Vibeshine / Vibepollo** host, and unlocks its paired feature set when [**StreamTweak**](https://github.com/FoggyBytes/StreamTweak) is running on the host.

> 🔐 **The bridge is authenticated.** Every command StreamLight sends is signed with its existing Moonlight identity certificate; the host approves each client once, via a 4-digit PIN shown on both screens. **Streaming never depends on it** — without approval you stream normally and simply lose the paired features. Each host card shows its state as a badge (AUTHORIZED / PENDING / DENIED).

> ⚠️ **Windows SmartScreen and Smart App Control.** StreamLight is not code-signed yet.
> - **SmartScreen** may warn you when you run the installer: choose *More info → Run anyway*.
> - **Smart App Control**, on the Windows 11 PCs where it is turned on, may block StreamLight outright, and it offers no per-app exception. The only way to run it there is to turn Smart App Control off (*Windows Security → App & browser control → Smart App Control settings*).
>
> Keeping Smart App Control on is a perfectly reasonable choice. Code signing is being looked into, and this note will be updated if that changes. The full source is in this repository.

> 🛡️ **Security and privacy.** No analytics, no telemetry, nothing sent to FoggyBytes. How StreamLight is protected and how to report a vulnerability is in [SECURITY.md](SECURITY.md); every connection it makes is listed in [PRIVACY.md](PRIVACY.md).

> ⚠️ **Not affiliated with or endorsed by the Moonlight project.** StreamLight is an independent fork. For upstream Moonlight support, use the [official client](https://github.com/moonlight-stream/moonlight-qt).

## 🔥 Features

Everything below is in the current release, whichever version first introduced it.

**🕹️ Gamepad-first, keyboard-equal**
- Every action is reachable from the pad: D-pad across host tabs, library, settings tabs and dialogs, with a clickable prompt bar along the bottom
- **Prompts follow the device in your hands** — touch the keyboard and each glyph becomes the key to press; pick the pad back up and they return to that controller's own icons (Xbox / PlayStation / Nintendo / Steam, auto-detected or forced; Steam *(6.5.1+)*). *Settings → Interface* can pin them to the controller or to the keyboard *(6.3.0+)*, for Steam Input and the Steam Deck, where one pad also sends clicks and keys — and on the controller a trackpad mapped to the mouse points without taking the focus away from the pad *(6.4.1+)*
- **Rebindable shortcuts** — every in-stream keyboard hotkey and controller combo, in *Settings → Shortcuts*, each with its own Off / On *(9.1.0+)*. Defaults are **LB + RB + A** quit (closes the game on the host), **+ Y** pause (leaves it running, to resume), *(9.5.0+)* **+ X** mute the microphone and, on the D-pad *(9.2.0+)*, **+ Up** the Bar, **+ Down** stream settings, and left and right the Card and the Quick menu — towards the Card's corner the Card. Chosen to stay clear of Steam's overlay
- **Quick menu** *(9.2.0+)* — a wheel of eight Windows commands for the host, each with the keys it sends: Task view, Switch window, Game Bar, Task Manager, Close window, Fullscreen, Copy and Paste. The right stick chooses, **A** sends
- **On-screen keyboard** *(8.0.0+)* — every field that needs typing (profile and host names, a host's address, the accent colour, a custom frame rate or resolution) opens a keyboard at the bottom of the screen when you reach it with a controller; the right stick moves it out of the way
- **Navigation sounds** *(7.0.0+)* — soft sounds for move, confirm and back from the controller and the keyboard, and *(7.0.3+)* from mouse clicks, never a hover; volume and switch in *Settings → Interface*
- **Controller charge** *(8.7.0+)* — the controllers connected without a cable appear in the top-right corner, beside the time, with their maker's logo over a four-step gauge — amber when one is about to run out, green with a bolt while it charges. Xbox (adapter or Bluetooth), DualSense and DualShock 4, Switch Pro and Joy-Con, Valve's newer controllers; the charge of the original Steam Controller and of the Switch 2 controllers cannot be read yet, as the SDL library does not provide it
- **DualSense haptics** *(7.0.0+)* — the fine vibration games play through the DualSense's actuators reaches the controller in your hands, over USB or Bluetooth, from a Vibeshine or Vibepollo 2.0.1+ host with its *DualSense USB audio and haptics* component

**🏠 Home and the host page**
- **Home** *(9.0.0+)* is a large tile with the game you last played on the selected host, on its wallpaper, the other games you played there lately and, along the foot, the host's dock — name, state, stream settings and actions at once (the addresses are in Options → Details). The hosts sit in a strip at the top: **LB / RB** move between them, **LT / RT** between that host's profiles — as on the host page *(7.0.0+)*
- **Moving background** *(6.0.0+)* — waves in your accent colour rise over the lower three quarters of Home, Settings, the StreamTweak section, the profiles and the PIN pad, twice as fast while a host is streaming. Still with *Reduce animations*, paused behind dialogs
- **Opening animation** *(6.0.0+)* — the waves rise, the icon fades in and a band of light writes STREAMLIGHT before Home appears; any button skips it, and *Settings → Interface* turns it off
- **Start at sign-in** *(8.2.0+)* — StreamLight opens when you sign in to Windows and asks where to go: **A** for StreamLight, **B** for the Windows desktop, StreamLight by itself after 10 seconds. No host is contacted before you choose. Switched on in *Settings → Interface*
- **The TV follows this PC** *(8.4.0+)* — with an LG webOS TV, *Settings → TV* pairs it once and then the TV comes on and switches to this PC's input when the PC starts, and goes off when it shuts down; a restart or sleep leaves it on. A small StreamLight service does it from boot, so the TV is on at the Windows sign-in screen too; *(9.2.0+)* with no TV paired it stops a few seconds after Windows starts. A TV showing another input or app is left alone, and a soundbar on HDMI goes off with it. LG webOS TVs only
- **The host page** *(9.0.0+)* stands on the focused game's wallpaper, with its logo and the right verb (*Resume* if it is already running, *Play* if not) above two rows of covers, GAMES and APPS
- **Grid of covers** *(8.1.0+)* — the left stick click or **V** turns the host page's rows into a wall of covers, keeping the selected game; the covers mark the game streaming now and the last one played. *Settings → Interface* picks the layout, how many full rows fit *(9.0.0+)* and whether titles show
- **Library search** *(8.4.0+)* — a magnifier before *GAMES* on the host page (**LB** from GAMES, **/** or **Ctrl+F**, a click) searches the library in both layouts as you type, ignoring case, accents and punctuation; with a controller **A** opens the on-screen keyboard, and **B** goes back to the tab you came from with the game found selected
- **Games and Apps** *(5.9.0+)* — **LB / RB** switch the host page between the games and everything else: Desktop, Virtual Display, Steam Big Picture and the host's controls, which open with *Open* and never count hours. The page reopens on the section you last chose on that host *(6.3.0+)*; **LT / RT** move the host's profile
- **Your own order** *(9.0.0+)* — **Start** or **P** sorts each section A–Z, by last launched or in your own order; the **right stick click** or **M** picks the selected entry up to carry it along the row or *(6.1.0+)* to the other section, remembered per host. The host's own controls stay on Apps
- **Remote Input and Remote Monitor** *(5.9.0+)* — the host controls of Vibeshine and Vibepollo 2.0 open beside a running game, and their results and confirmation requests appear as messages and Yes/No questions rather than errors
- **Last played** *(5.7.0+)* — the game you last streamed on that host stands in its tile on Home, with its logo, how long ago you left it and the hours you have played it in total. **Play** starts it without opening the library, and on the host page its cover says *Last played*. *(9.2.0+)* *Last played* Off in the host's *Options → Background* leaves the last game out of Home
- **Desktop from Home** *(9.3.0+)* — a **Desktop** button beside *Play* connects straight to the host's desktop without opening its library, and stands alone when there is no last game to show
- **Play time** *(5.7.0+)* — how long you have streamed each game, beside its name under the selected cover and on its page. Filed under the game's name, so it survives a reinstall, and resettable from the game's page
- **Resume from Home** *(6.0.0+)* — while a host is streaming, Home shows the game in progress, marked *Streaming now*, with **Resume** in place of *Play*; *(9.5.0+)* **X** on it quits the game without going back in, and a stream started from Home comes back to Home
- **Wake through a second network card** *(8.1.0+)* — the *Wake-on-LAN* tile in a host's Options takes the MAC address of another card of the same PC; **Wake** sends the magic packet to both
- **Per-host backgrounds** — *(7.0.0+: a small popup that previews on Home)* a picture of your own, and *(9.0.0+)* how dark Home makes it, up to 60%. Without a picture Home shows a soft colour background, in your accent or a colour of your own — all in the host's *Options → Background*
- **Your accent colour** *(7.0.0+: a palette of 24, previewed live)* — or any hex code. Status colours never follow it: online stays green, a pending link change amber, *Shutdown* red
- **Light or dark** *(7.0.0+)* — *Dark*, *Light*, *System* or *Auto* (sunrise and sunset, or two set hours), switched from the host's *Options* on Home too, and an interface scale of 90%, 100% or 110%
- **Time, date and battery** in the top right of every screen, in the clock and date format you read

**🎬 In-stream**
- **Performance overlay, built line by line** — thirteen lines to choose from, switched on and off *on the overlay itself* in Settings, plus corner, size and transparency. Minimal / Default / Full remain as starting points. *(8.3.0+)* A card in sections or a **bar** at the top centre with its own presets, in the app's fonts and accent, sized to the screen; a figure turns red when it signals a problem. *(9.2.0+)* Each on its own shortcut, and Settings shows the four in-stream panels together
- **Stream Settings panel** — change resolution, frame rate, bitrate, HDR and frame pacing **while streaming**, applied with a brief reconnect and host-agnostic. *(8.3.0+)* A row of tiles at the bottom centre, clear of the performance overlay. *(8.4.0+)* A sixth tile turns controller mouse control (hold Start) on or off, at once and without the reconnect, *(9.5.0+)* a seventh the microphone
- **Mouse control with the controller** — hold **Start** in a stream and the controller is the host's mouse. *(9.3.0+)* Smooth and with the ROG Ally's buttons: right stick the pointer, **RB** left click, **RT** right click, left stick the wheel, D-pad the arrow keys, **A** Enter, **B** Esc, **X** / **Y** Page Down / Up, **LB** Tab, **LT** Shift + Tab, and **View** opens the keyboard of Windows on the host — the touch one with StreamTweak 10.6.0, the classic one otherwise
- **Custom resolutions and frame rates** — any width and height, and any rate, not just the presets, from Settings or the in-stream panel
- **Your display's own values are offered too** *(5.5.0+)* — the resolution and refresh rate this machine reports appear in the pickers, so a 165 Hz or 16:10 screen needs nothing typed in. Marked with a dot in *Settings* and with the words *this display* in the in-stream panel, which offers the same list
- **Frame pacing** — Off or On, evening frames out with the same software pacer Moonlight uses
- **Fractional V-Sync** *(5.6.0+)* — shows each frame for a whole number of refreshes instead of once per refresh, so 60 FPS on a 120 Hz screen becomes one frame every two. Needs V-Sync and frame pacing, and a screen running at an exact multiple of the frame rate: at 60 FPS that is 120 / 180 / 240 Hz, and a 144 Hz screen wants 72 FPS. Off by default
- **VRR** *(6.0.0+, experimental)* — on a variable-refresh display each frame is shown as soon as it is ready, with three timing profiles (*Low latency*, *Balanced*, *Smooth*) and *Reduce judder*. Built on Nonary's VRR work for Moonlight; needs V-Sync, runs borderless, and switches Fractional V-Sync off while it is on
- **PyroWave** *(6.4.0+)* — a fifth video codec for wired networks: every frame is coded on its own, so decoding takes well under a millisecond and a lost packet blurs part of one picture instead of breaking the next ones. Needs hundreds of Mbps and a Vibeshine or Vibepollo 2.0 host; other hosts stream H.264
- **PyroWave Test** *(7.0.0+)* — from the host's Options: measures the wired network to the host and this device's decoder, offers a bitrate for the target you pick, and lets later PyroWave streams send their frames at the pace it found. Needs Vibeshine or Vibepollo 2.0.1+

**⚙️ Settings and profiles**
- **Guide** *(9.4.0+)* — a tab of 24 short animated lessons, one per feature that is hard to find by itself: the picture on the right, three steps with the buttons to press under it, in the marks of your controller or the keys of your keyboard and with your own shortcuts, and a button to the setting it is about. Still pictures with *Reduce animations*
- Ten tabs, pill-style selectors instead of dropdowns, inline subtitles instead of tooltips, and a bitrate slider with a **Default** prompt that speeds up while you hold a direction, *(9.5.0+)* the same in the profiles and on a game's page
- **Per-host profiles** — as many named profiles per host as you like *(three before 8.0.0)*, each overriding resolution, frame rate, bitrate, HDR, YUV 4:4:4, codec, display mode, V-Sync, frame pacing, fractional V-Sync, VRR, audio, link matching and launch wait. Switchable from Home or the host page, in an order you set *(8.8.0+)*; on Home, **A** on the profile's name opens a list of them
- **Per-game overrides** on top of the active profile, for the settings that vary by title
- **Profiles and games on their own pages** *(9.0.0+)* — *Profiles* on Home opens the host's profiles on the left and every setting of the selected one on the right, in sections; **View** (**G**) on a cover opens the same for that game
- **Inherited values look inherited** *(6.0.0+)* — the accent marks only what a profile or a game changes, and a changed row says what it would be otherwise; **X** gives the row back and **Y** resets them all
- A setting that cannot act says so wherever you meet it — greyed, with the reason on the line beneath, in Settings, in the profiles and on the game's page alike
- Every change is written to disk the moment you make it
- **Logs and cache** *(6.5.0+)* — *Settings → About* shows where logs, crash dumps and covers are kept and how much space they take, opens each folder and clears them after a confirmation. Logs and crash dumps can move to another folder, and the running log follows at once
- **Update from the app** *(5.8.0+)* — *Settings → About* downloads a newer release when there is one and checks it against GitHub's checksum. *(8.6.0+)* *Install now* installs it with the controller alone: no setup wizard and no Windows permission prompt, a full-screen page follows the update, and StreamLight reopens by itself. A newer version is also announced at startup

**🎯 Xbox app and Steam integration**
- Branded tile artwork in the Windows 11 Xbox app's "My apps" section, seeded during setup and re-applied automatically whenever the Xbox app overwrites it
- **Steam artwork** *(7.0.0+)* — added to Steam as a non-Steam game, StreamLight gets its own cover, header, background and logo in the library and in Big Picture from *Settings → Interface → Steam artwork*, on every Steam account on the PC; pictures you chose yourself are left alone. The images are also in the *Steam artwork* folder of the install, for assigning by hand

## 🔗 Paired Features (with StreamTweak)

These cross the bridge and need both apps. The version shown is the **minimum StreamTweak** on the host.

- **StreamTweak section** *(10.0.0+)* — StreamTweak's logo in the host's dock on Home opens the host's own pages, on the pad: a **Dashboard** of the host at rest (who is streaming from it, link speed with Match and Restore, spatial audio, Windows Update), its **Sessions** — the history with each verdict, its four checks and a timeline read with the right stick (from 10.0.4 with every series of Host compute and Host power), two sessions side by side, and *(8.2.0+, StreamTweak 10.0.6)* a session deleted with the right stick click —, its **Library** — the games the streaming server lists, and *Sync and restart* to add new ones without going to the host —, its **Apps** managed by StreamTweak and **NVIDIA Sentinel**. Changing anything needs **Host management** for this device, granted on the host; without it the pages are read-only, and only switches ever travel — no path, no command

All of them are switched on **per host**, in the **Setup** tab of the host's StreamTweak section *(Settings → StreamTweak before 8.0.0)* — a host added from StreamLight 5.2.0 on starts off, and hosts you were already using StreamTweak with are switched on for you on first run. Streaming itself is never affected either way.

- **Host link matching** *(8.1.0+)* — before each launch StreamLight measures the wired link that actually reaches that host, asks the host to come down to it, and starts the stream only once the host confirms. A host running faster than the client sends each frame as a burst the slower link cannot drain, and the packets that die first are the few carrying audio: the symptom is sound cutting out while the picture stays perfect. The client decides the speed because only the client knows its own connection; the host keeps the permission and the restore
- **Seamless launch** *(8.1.0+, opt-in)* — with **Wait for the game to appear** on, the stream window stays hidden until the host reports the game is really on screen, so you watch the game's cover art instead of the host's desktop rearranging itself. **B** or **Esc** reveals the host at any moment. A resume never waits: the game is already there
- **A game left open after Quit** *(9.2.3+)* — a few seconds after a **Quit session**, StreamLight asks StreamTweak whether the game is still running and says so when the streaming server could not close it, as with Xbox app games; *(8.2.0+)* a game that is only slow to close is asked about again for half a minute first
- **Remote PIN unlock** *(8.1.0+)* — after a **Wake**, or *(7.0.0+)* from the **Unlock** button of any host sitting at its lock screen and before any launch on it, a controller-navigable number pad takes its Windows PIN. The session carrying the PIN is never shown and never recorded on the host; wrong attempts stop at three, since Windows suspends the PIN after a few failures. *(9.2.1+)* A host that restarted by itself and sits at its sign-in screen without StreamTweak running gets the pad too, 20 s after it answers; the PIN is confirmed when StreamTweak starts
- **Host metrics in the overlay** *(4.4.0+)* — GPU %, encoder %, GPU temperature, VRAM, CPU and network TX, hidden entirely when StreamTweak is unreachable
- **Game wallpapers and logos** *(10.5.0+)* — the host looks up each synced game's wallpaper and logo from its store and sends StreamLight the addresses only; the host page, the game page and the launch curtain stand on them. Without it, StreamLight can ask Steam itself (Settings → Interface → *Game art from the internet*)
- **Store badges** *(5.0.0+)* — which store the selected game comes from, its mark beside its name on the host page: Steam, Epic, GOG, Ubisoft, Xbox, Battle.net and EA App
- **Session quality reporting** *(5.2.0+)* — FPS, drops, RTT, jitter, decode latency and bitrate sent every second; StreamTweak turns them into a grade and charts
- **Delivered vs target bitrate** *(8.0.0+)* — StreamLight reports the rate it was told to aim for, so the host can show what it actually delivered against it. Neither side can work that out alone
- **Touch keyboard** *(10.6.0+)* — with Mouse control on, **View** opens Windows' touch keyboard on the host and closes it again; without StreamTweak it is the classic On-Screen Keyboard
- **Remote host power-off** *(7.2.0+)* — a **Power…** chooser for the host, this PC, or both, on an authorized host only
- **Sleep and restart** *(8.6.0+)* — one row per machine in the Power chooser, each offering only what that machine supports
- **Remote Windows Update** *(7.3.0+)* — scan, classify and install updates on the host, rebooting only if required, with a backgroundable progress view. With updates waiting, the Power chooser's Restart reads *Update & restart*
- **Remote session pause** *(6.0.0+)* — the Pause button on StreamTweak's dashboard ends the stream client-side
- **Tailscale in one tile** *(6.3.0+)* — a host reachable both on the LAN and over Tailscale stays a single tile that tracks both addresses and uses whichever is available, with an option to force the `100.x` endpoint. Pairs with the **Auto-start Tailscale** toggle, so opening StreamLight is enough to stream from anywhere
- **Shared clipboard** *(8.7.0+)* — text copied on the host pastes on this device and the other way round while you stream, up to 32 KB, encrypted with a key that lasts one stream. Passwords from a password manager are cleared on the other side when the original is, within 60 seconds anyway. Off until you turn it on under *Clipboard* in the section's *Setup* tab; the host has its own switch
- **Shared microphone** *(10.8.0+)* — talk on this device and be heard in the host's games and voice apps, encrypted, while you stream. **LB + RB + X** or **Ctrl + Alt + Shift + N** mutes it, and an icon stays on screen for as long as it is muted. Off until you turn on *Share microphone* in the section's *Setup* tab, where you also pick which one; on the host, StreamTweak's *Microphone* page sets up the virtual microphone it arrives in. The voice needs **UDP 47997** let in by the host's firewall, beside TCP 47998
- **Hue Sync keeps the lights** *(10.1.0+)* — a Hue bridge syncs one area at a time, so the host's Hue Sync starting after a wake used to take the lights from this device's for good. The section's **Hue Sync** tab shows the bridge's areas and who has the lights, and sets the host to wait while they are in use — for any device, or only this one; StreamTweak then starts Hue Sync on the host itself, and only reads the bridge. **Take back** restarts Hue Sync here, by hand or by itself, and works with any host. *(9.2.1+)* With *Keep them on this device* the lights stay here from StreamLight's start until it closes

## ✨ What's New in 9.5.1 — Clear Signals

Works with any host, and with every StreamTweak as before.

- **Not reachable, not "not found"** — when StreamTweak does not answer, the host's *Setup* tab says what to check there: that it is installed and running, and Windows Firewall, which StreamTweak 10.8.1 asks about in its setup
- **Why the microphone is not shared** — the notice tells an unreachable StreamTweak from a host that accepts the microphone and then hears nothing of it

## ✨ What's New in 9.5.0 — Speak Up

Works with any host. The microphone needs StreamTweak 10.8.0 on the host.

- **Shared microphone** — talk on this device and be heard in the host's games and voice apps while you stream, encrypted; mute it from the controller, the keyboard or the Stream settings panel
- **Bitrate slider** — in the profiles and on a game's page it speeds up again while you hold a direction, as in Settings, and now with the left stick too
- **Home, there and back** — a stream started from Home returns to Home, and **X** on *Resume* quits the game from there
- **Navigation sounds** — they are back after a stream: since 9.0.0 they stayed silent until StreamLight was restarted
- **Epic wallpapers** — Epic games that Steam does not have show Epic's own picture, with StreamTweak 10.8.0

*Older releases are in [changelog.txt](changelog.txt).*

## 🏗️ Architecture

A Qt 6 / QML fork of Moonlight-Qt. The decoder pipeline — FFmpeg, D3D11VA, DXVA2, libplacebo — and the protocol, `moonlight-common-c`, are upstream's, and they track Moonlight's **development branch** rather than its releases — for two years there was none after v6.1.0, and as of 6.5.0 the security fixes and libraries of Moonlight 6.2.0 (October 2026) are in. As of 6.4.0 our copy of `moonlight-common-c` is master's plus Nonary's PyroWave commits, and upstream's application fixes are carried over as they land. The VRR pacing *(6.0.0+)* and PyroWave *(6.4.0+)* are Nonary's, imported unchanged so that they can be kept in step with the original. The UI layer is ours.

Integration with StreamTweak runs over a TCP bridge on **port 47998** (LAN, line-delimited ASCII), carrying link speed (`NETINFO`, `SETSPEED`), host metrics (`STATS`), store data (`APPSTORES`), telemetry (`SESSIONDATA`), the shared microphone (`MICSTART`, `MICEND`; the voice itself is encrypted UDP on **port 47997**), Tailscale presence, launch state (`GAMESTATE`), lock state, and the power and Windows Update commands. Each command is preceded by an `AUTH1` line signing it with the client's Moonlight certificate (RSA-SHA256); a one-time `ENROLL` registers the client with the host for approval.

```
StreamLight (Qt, client PC)
    │  TCP port 47998
    ▼
StreamTweak (WinUI 3, host PC)  →  Named Pipe  →  StreamTweakService (LocalSystem)
                                                           │
                                                           ▼
                                                NIC speed via CIM/WMI
                                                Host assets via filesystem
                                                Windows Update via WUA
```

## 📝 Installation

Download the latest installer from the [Releases](https://github.com/FoggyBytes/StreamLight/releases) page and run it.

Settings — paired hosts, video / audio / input preferences, client certificate — live under `HKCU\Software\FoggyBytes\StreamLight`, and box art is cached in `%LOCALAPPDATA%\FoggyBytes\StreamLight`. Upgrades from 5.4.0 onward keep everything.

Up to 5.3.0 both lived under `Moonlight Game Streaming Project\Moonlight` — upstream Moonlight's own store, shared with it. 5.4.0 moved out of it and does not migrate anything, so the upgrade to 5.4.0 resets settings and pairing once. The old store is left untouched: an older StreamLight, or a Moonlight installation, still finds its data there.

## 🙏 Support the Project

StreamLight is free, with no ads and no telemetry. If it made your streaming better, you can support its development on Ko-fi.

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/foggybytes)

## 🔏 Code signing policy

> ⏳ **Not in effect yet.** StreamLight has been accepted by the SignPath Foundation, but signing is still being set up and current releases are unsigned (see the note on Smart App Control above). The policy below applies from the first signed release, and this note will go when it is out.

Free code signing provided by [SignPath.io](https://about.signpath.io), certificate by [SignPath Foundation](https://signpath.org).

- **What is signed** — `StreamLight.exe`, `StreamLightService.exe`, `StreamLightUpdater.exe`, `AntiHooking.dll`, the installer and its uninstaller. They are built from this repository by GitHub Actions ([`build-windows.yml`](.github/workflows/build-windows.yml)) and signed through SignPath; nothing built elsewhere is signed. The other DLLs ship with their own publishers' signatures: Qt's by The Qt Company, the libraries from Moonlight's official release by its maintainer (see [`libs/README.md`](libs/README.md))
- **Team roles** — Authors, reviewers and approvers: [@FoggyBytes](https://github.com/FoggyBytes). Changes from other contributors are reviewed before they are merged, and every release is approved by hand before it is signed
- **Privacy** — StreamLight sends nothing to FoggyBytes. Every connection it makes on its own, and how to turn off the ones that can be, is listed in [PRIVACY.md](PRIVACY.md)

## 🤝 Acknowledgements

- [**StreamTweak**](https://github.com/FoggyBytes/StreamTweak) — the host-side companion, designed in lockstep with StreamLight
- [**Moonlight**](https://github.com/moonlight-stream/moonlight-qt) — the open-source client this fork is built on; full credit to its contributors
- [**Nonary's VRR work for Moonlight**](https://github.com/Nonary/moonlight-qt) — the VRR pacing in 6.0.0 and PyroWave support in 6.4.0 are Chase Payne's code, imported as it is (tag `v6.1.0-vrr18`) together with its test harness; the PyroWave codec itself is [Hans-Kristian Arntzen's](https://github.com/Themaister/pyrowave). The DualSense haptics and the PyroWave Test's measurements in 7.0.0 are his too, from the `master` branch
- [**simple-icons**](https://github.com/simple-icons/simple-icons) — the PlayStation logo beside a DualSense's charge *(8.7.0)*, CC0
- [**SAxense**](https://github.com/egormanga/SAxense) — Sdore's (Egor Vorontsov) research into the DualSense's Bluetooth haptics report, which the Bluetooth path is built on; MPL-2.0, kept with its notices in [`third-party/saxense`](third-party/saxense)
- [**Sunshine**](https://github.com/LizardByte/Sunshine) — the streaming host that started it all
- [**Apollo**](https://github.com/ClassicOldSong/Apollo) — community-driven Sunshine fork
- [**Vibeshine**](https://github.com/Nonary/vibeshine) and [**Vibepollo**](https://github.com/Nonary/Vibepollo) — fully supported

## License
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-green.svg)](https://www.gnu.org/licenses/gpl-3.0)

StreamLight is released under the GPL v3 License, in accordance with the upstream Moonlight license.
