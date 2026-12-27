<div align="center">

<img src="docs/assets/logo.png" width="88" height="88" alt="PeerSeat" />

# PeerSeat

**Peer-to-peer remote desktop for macOS, Windows, and Linux (Wayland) over Tailscale or your LAN.**

**English** · [한국어](docs/i18n/README.ko.md)

</div>

> **PeerSeat is an unofficial fork of [TailRemote](https://github.com/LewisOrton/tailremote) by [Lewis Orton](https://lewiso.com/about).**
> It is not affiliated with or endorsed by the original project. Please report PeerSeat problems [here](https://github.com/d2n0s4ur/tailremote/issues), not to TailRemote.

## What is different from TailRemote

- **Its own identity.** Separate app name, bundle ID, Windows service, settings, and packages, so it can be installed next to TailRemote. Only one can run at a time, because both use the same ports.
- **No automatic installs.** PeerSeat tells you when a new version exists and opens the download page. It never downloads or runs an update by itself, and a remote viewer cannot start one.
- **Viewer app for Windows and macOS.** It sends Win, Alt+Tab, Command+Tab, and other system shortcuts to the remote device, which a browser cannot do.
- **Optional connection password.** Set one for Tailscale connections in the PeerSeat window or with `peerseat password set`.
- **No contact with TailRemote servers.** Translations are served by the host itself, and update checks go to this repository's GitHub releases.

> [!WARNING]
> No password is set by default. Until you set one, any device your tailnet lets reach port 7443 can control the host. You can also limit access with [Tailscale grants](https://tailscale.com/kb/1324/grants).

## Install

Get the package for your system from the [releases page](https://github.com/d2n0s4ur/tailremote/releases), or [build it from source](docs/DEVELOPMENT.md). Compare the file with `SHA256SUMS.txt` before opening it.

PeerSeat is not signed with a paid developer certificate, so the system warns you the first time:

- **macOS:** open the app once, then choose **System Settings → Privacy & Security → Open Anyway**. Afterwards grant **Screen Recording** and **Accessibility**.
- **Windows:** in the SmartScreen dialog choose **More info → Run anyway**.
- **Linux:** install the `.deb` or `.pkg.tar.zst`, then run `systemctl --user enable --now peerseat-host.service`. See the [support matrix](linux/README.md).

If TailRemote is installed, quit it first. On Windows with Remote Unlock, also stop its service (`Stop-Service TailRemote` in an administrator PowerShell) or uninstall it.

Then:

1. Enable HTTPS certificates in the [Tailscale admin console](https://login.tailscale.com/admin/dns), or switch PeerSeat to **LAN / VPN** mode.
2. On another device, open `https://<your-machine>.ts.net:7443` in a browser or scan the QR code in PeerSeat.

### Viewer app (Windows)

On Windows, devices you pick in the PeerSeat window open in PeerSeat Viewer. You can also start **PeerSeat Viewer** from the Start menu and type an address. Browsers still work, and are what other systems use.

- Win, Alt+Tab, Alt+F4, Ctrl+Esc, and Print Screen go to the remote device while its screen has the focus.
- Tap **Ctrl+Alt** and let go to use these keys on your own PC. They go to the remote device again when you come back to the viewer from another window, click the remote screen, or tap Ctrl+Alt again.
- **Win+L** always locks your own PC. To lock the remote one, open **Stream → Lock remote PC**. It needs Remote Unlock on that PC, because you could not sign in again otherwise.

The viewer uses the Microsoft WebView2 Runtime, which is part of Windows 11 and most Windows 10 PCs. Without it, it offers to open your browser.

### Viewer app (macOS)

Devices you pick in the PeerSeat window or menu open in PeerSeat Viewer, which is part of PeerSeat.app. Choose **PeerSeat Viewer** in the menu bar to type an address. If the viewer cannot start, your browser opens instead.

- To send system shortcuts, turn on **PeerSeat Viewer** under **System Settings → Privacy & Security → Accessibility**. This is separate from the permission for PeerSeat. Everything else works without it.
- Command+Tab, Command+Space, Command+Q, and Control+arrows then go to the remote device while its screen has the focus.
- Tap **Control+Option** and let go to use these keys on your own Mac. They go to the remote device again when you come back to the viewer from another window, click the remote screen, or tap Control+Option again.
- **Control+Command+Q** (lock) and **Command+Option+Esc** (Force Quit) always stay on your own Mac. **Control+Command+F** makes the viewer full screen.

### Resolution

Open **Display** in the viewer toolbar and set **When connecting**: keep the host's resolution (default), match your screen, or use a fixed size. The choice is remembered on that device for each display. On Windows and macOS hosts, the old resolution comes back a few seconds after the last viewer disconnects.

A monitor can only show sizes it supports. If yours is not in the list, the closest one of the same shape is used. For the exact size, choose **Add virtual display**. That is an extra screen, so windows on the host's monitor do not move to it.

On a Windows host with Remote Unlock turned on, set **Screen to use** to **Virtual display only** to have everything on the virtual display at the size you chose. The PC's monitors go off while you are connected, and the old layout comes back about 10 seconds after the last viewer disconnects. If PeerSeat stops unexpectedly, the monitors come back when it starts again, or after a restart of the PC. On the PC itself, **Win+P** also turns them on.

### Connection password

Choose **Set Password** in the PeerSeat window (macOS / Windows), or run `peerseat password set` (all systems, the only way on Linux). Devices then have to enter it once, and can stay signed in for 30 days. Changing it disconnects everyone and signs every device out. If you forget it, set a new one on the host.

The password covers Tailscale connections. **LAN / VPN** mode uses its own 6-character code instead.

### Network

The web page uses `tcp:7443`; video uses direct UDP on changing ports. Firewalls and Tailscale grants must allow both.

## Command line

```sh
peerseat start         # Start the host and print its URL (Linux: peerseat up)
peerseat status        # URL, displays, permissions, sessions, and peers
peerseat password set  # Ask for a password on Tailscale connections (also: clear, status)
peerseat wake <peer>   # Wake a sleeping device (macOS / Windows)
peerseat update        # Check for a new version and print the download link
peerseat stop          # Stop the host
```

[SKILL.md](SKILL.md) covers setup and troubleshooting in more detail, for people and AI agents.

## Privacy

PeerSeat has no account, analytics, or telemetry. Screen, sound, and input go directly between your devices. It contacts GitHub to check for updates and, on Windows, to download the virtual display driver when you ask for it. See [SECURITY.md](SECURITY.md).

## License

[AGPL-3.0](LICENSE), the same as TailRemote. The original work is © 2025-2026 Lewis Orton; see [third-party licenses](THIRD_PARTY_LICENSES.md). If you distribute a modified version, you must offer its source code under the same license.
