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
- **Optional connection password.** Set one for Tailscale connections in the PeerSeat window or with `peerseat password set`.
- **No contact with TailRemote servers.** Translations are served by the host itself, and update checks go to this repository's GitHub releases.

Planned: native viewer apps for Windows and macOS that capture system shortcuts (Win, Alt+Tab, Cmd+Tab).

> [!WARNING]
> No password is set by default. Until you set one, any device your tailnet lets reach port 7443 can control the host. You can also limit access with [Tailscale grants](https://tailscale.com/kb/1324/grants).

## Install

Get the package for your system from the [releases page](https://github.com/d2n0s4ur/tailremote/releases), or [build it from source](docs/DEVELOPMENT.md). Compare the file with `SHA256SUMS.txt` before opening it.

PeerSeat is not signed with a paid developer certificate, so the system warns you the first time:

- **macOS:** open the app once, then choose **System Settings → Privacy & Security → Open Anyway**. Afterwards grant **Screen Recording** and **Accessibility**.
- **Windows:** in the SmartScreen dialog choose **More info → Run anyway**.
- **Linux:** install the `.deb` or `.pkg.tar.zst`, then run `systemctl --user enable --now peerseat-host.service`. See the [support matrix](linux/README.md).

Then:

1. Enable HTTPS certificates in the [Tailscale admin console](https://login.tailscale.com/admin/dns), or switch PeerSeat to **LAN / VPN** mode.
2. On another device, open `https://<your-machine>.ts.net:7443` in a browser or scan the QR code in PeerSeat.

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
