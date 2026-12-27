# Security Policy

## Security Model

PeerSeat is designed around peer-to-peer, end-to-end encrypted remote access:

- **Tailscale mode (default)**: All signaling and media run directly over your private Tailscale WireGuard tailnet via Tailscale Serve HTTPS (`7443`) and WebRTC DTLS/SRTP, with no third-party relay servers and no PeerSeat account.
- **Connection password (optional, off by default)**: Applies to Tailscale mode on top of Tailscale's own access rules. It can be set or removed only on the host. The host stores a salted PBKDF2-HMAC-SHA256 hash (600,000 rounds), limits wrong attempts per device address, and issues random session cookies (`HttpOnly`, `Secure`, `SameSite=Strict`). Changing the password ends live Tailscale sessions and signs out every device. If the stored password file is damaged, nobody can connect over Tailscale until it is set again. Without logging in, a device can still see the host's name and basic device information and use it to relay a wake packet.
- **Direct Mode (LAN / VPN)**: Serves the web UI, authentication, and signaling over plain HTTP (no built-in TLS) using a host-generated access token, per-IP rate limiting, and `HttpOnly`/`SameSite` session cookies, with WebRTC DTLS/SRTP for media and data. Because HTTP authentication and WebRTC signaling are unencrypted, an active or passive attacker on an untrusted LAN can intercept the access token or session cookie, or perform a man-in-the-middle attack on signaling SDP (including DTLS fingerprints). Use Direct Mode only on a trusted private LAN or inside an encrypted VPN/mesh tunnel, and never expose the Direct Mode port to the public internet or untrusted networks.
- **Privileged input (Remote Unlock)**: On macOS, uses a minimal local-only `SMAppService` LaunchDaemon that accepts input only from the authenticated local host process for the active console user. On Windows, runs via a `LocalSystem` Windows Service that launches the host in the active console session for Session 0, lock-screen capture, and SAS (`Ctrl+Alt+Del`) access, and requires a protected admin-only installation directory (such as the standard installer).

## Explicitly Out of Scope

The following are intentional design boundaries and are not treated as security vulnerabilities:

- **Tailnet peer trust**: In Tailscale mode without a connection password, access control is delegated to Tailscale ACLs and node sharing. PeerSeat is designed for unattended access and intentionally does not add per-session approval prompts or secondary account matching on top of Tailscale. Set a connection password if other people or devices share your tailnet.
- **Direct Mode transport and short codes**: Direct Mode is for trusted LAN/VPN networks only (plain HTTP signaling with a 6-character code and per-source exponential backoff).
- **Authorized viewer actions**: Once a viewer is authorized to control the remote desktop, normal desktop actions (such as file uploads or clipboard sync) are expected behavior, not privilege escalation.
- **Personal file transfers**: Files transferred between your own devices intentionally omit forced Mark-of-the-Web or quarantine attributes.
- **Update checks**: Periodic update checks read `latest.json` from this repository's GitHub releases. Updates are only announced; PeerSeat never downloads or installs one, and `/api/update/install` always refuses.
- **Unverified static/automated scans**: Reports must include a concrete, reproducible proof of concept against a running current release rather than unverified static-analysis or automated checklist output.

## Release Integrity & Privacy

- Releases on `github.com/d2n0s4ur/tailremote/releases` are built from public source on GitHub-hosted Actions runners and ship with SHA-256 checksums (`SHA256SUMS.txt`) and GitHub build provenance attestations (`gh attestation verify <file> --repo d2n0s4ur/tailremote`). macOS builds are self-signed and not notarized; Windows builds are unsigned.
- PeerSeat collects zero telemetry, analytics, or user data (aside from requests to GitHub for update checks and, on Windows, the virtual display driver). All video, audio, and input stays peer-to-peer on your own network.

## Supported Versions

Security fixes are released for the latest version of PeerSeat.

| Version | Supported |
| :--- | :--- |
| Latest release | Yes |
| Older releases | No (please update to the latest release) |

## Crash Dump & Diagnostic Privacy

- **Do not attach `.dmp` process/memory dumps or public cloud-drive dump links to public GitHub issues**, as memory dumps may contain private paths, clipboard contents, or session data.
- For public bug reports, share only redacted `peerseat status` output, `Copy for AI` diagnostics, or plain-text stack traces.
- If a crash dump is needed, attach it only to a private security advisory (see below).

## Reporting a Vulnerability

**Please do not report security vulnerabilities through public GitHub issues.**

Instead, use **[GitHub Private Vulnerability Reporting (Security Advisories)](https://github.com/d2n0s4ur/tailremote/security/advisories/new)** to send a private report. If the problem also affects the original TailRemote, report it to [that project](https://github.com/LewisOrton/tailremote/security) as well.

Please include:
- A clear description of the vulnerability and potential impact
- Steps to reproduce or a minimal proof of concept
- Affected platform (macOS, Windows, Linux / Omarchy, or Web viewer) and PeerSeat version


## Security Acknowledgments

Thanks to the following community members for responsibly reporting security improvements to TailRemote:

- **v2.3.0**: @ATTILA-KRB, @BenjaminJornet, @gavinmcfall, @imateusdev, @Laertees, @Liam-G, @sancri430-dev, @stilwellj1983, @sudoBrandino
