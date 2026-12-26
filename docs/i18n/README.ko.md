<div align="center">

<img src="../assets/logo.png" width="88" height="88" alt="PeerSeat" />

# PeerSeat

**Tailscale이나 LAN으로 macOS, Windows, Linux(Wayland)에 직접 연결하는 원격 데스크톱**

[English](../../README.md) · **한국어**

</div>

> **PeerSeat는 [Lewis Orton](https://lewiso.com/about)이 만든 [TailRemote](https://github.com/LewisOrton/tailremote)의 비공식 포크입니다.**
> 원본 프로젝트와 제휴하거나 보증을 받은 관계가 아닙니다. PeerSeat의 문제는 TailRemote가 아니라 [이곳](https://github.com/d2n0s4ur/tailremote/issues)에 알려 주세요.

## TailRemote와 다른 점

- **별도의 앱입니다.** 앱 이름, 번들 ID, Windows 서비스, 설정, 패키지가 모두 분리되어 TailRemote와 함께 설치할 수 있습니다. 다만 같은 포트를 쓰므로 동시에 실행할 수는 없습니다.
- **업데이트를 자동으로 설치하지 않습니다.** 새 버전이 나오면 알려 주고 다운로드 페이지를 엽니다. 스스로 내려받거나 실행하지 않으며, 원격 뷰어에서도 설치를 시작할 수 없습니다.
- **TailRemote 서버에 접속하지 않습니다.** 번역은 호스트가 직접 제공하고, 업데이트는 이 저장소의 GitHub 릴리스에서 확인합니다.

예정: 시스템 단축키(Win, Alt+Tab, Cmd+Tab)를 전달하는 Windows·macOS 전용 뷰어, 선택형 접속 비밀번호.

> [!WARNING]
> 접속 비밀번호 기능은 아직 없습니다. Tailscale 모드에서는 tailnet에서 7443 포트에 접근할 수 있는 모든 기기가 호스트를 조작할 수 있습니다. [Tailscale grants](https://tailscale.com/kb/1324/grants)로 접근을 제한하세요.

## 설치

[릴리스 페이지](https://github.com/d2n0s4ur/tailremote/releases)에서 받거나 [소스에서 빌드](../DEVELOPMENT.md)하세요. 파일을 열기 전에 `SHA256SUMS.txt`와 비교하세요.

유료 개발자 인증서로 서명하지 않으므로 처음 실행할 때 시스템 경고가 나옵니다.

- **macOS:** 앱을 한 번 연 뒤 **시스템 설정 → 개인정보 보호 및 보안 → 그래도 열기**를 선택합니다. 그다음 **화면 기록**과 **손쉬운 사용** 권한을 허용합니다.
- **Windows:** SmartScreen 창에서 **추가 정보 → 실행**을 선택합니다.
- **Linux:** `.deb` 또는 `.pkg.tar.zst`를 설치하고 `systemctl --user enable --now peerseat-host.service`를 실행합니다. [지원 환경](../../linux/README.md)을 참고하세요.

설치한 뒤:

1. [Tailscale 관리 콘솔](https://login.tailscale.com/admin/dns)에서 HTTPS 인증서를 켜거나, PeerSeat를 **LAN / VPN** 모드로 바꿉니다.
2. 다른 기기의 브라우저에서 `https://<컴퓨터 이름>.ts.net:7443`을 열거나 PeerSeat의 QR 코드를 스캔합니다.

웹 페이지는 `tcp:7443`을, 영상은 매번 바뀌는 UDP 포트를 씁니다. 방화벽과 Tailscale grants에서 둘 다 허용해야 합니다.

## 개인정보

계정, 분석, 원격 측정 기능이 없습니다. 화면, 소리, 입력은 기기끼리 직접 주고받습니다. 업데이트를 확인할 때와 Windows에서 가상 디스플레이 드라이버를 직접 요청해 내려받을 때만 GitHub에 접속합니다.

## 라이선스

TailRemote와 같은 [AGPL-3.0](../../LICENSE)입니다. 원저작물의 저작권은 Lewis Orton에게 있습니다(© 2025-2026).
