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
- **Windows와 macOS용 전용 뷰어가 있습니다.** 브라우저로는 보낼 수 없는 Win, Alt+Tab, Command+Tab 같은 시스템 단축키를 원격 기기로 전달합니다.
- **연결 비밀번호를 설정할 수 있습니다.** Tailscale 연결에 쓸 비밀번호를 PeerSeat 창이나 `peerseat password set`으로 설정합니다. 선택 사항입니다.
- **TailRemote 서버에 접속하지 않습니다.** 번역은 호스트가 직접 제공하고, 업데이트는 이 저장소의 GitHub 릴리스에서 확인합니다.

> [!WARNING]
> 처음에는 비밀번호가 설정되어 있지 않습니다. 설정하기 전에는 tailnet에서 7443 포트에 접근할 수 있는 모든 기기가 호스트를 조작할 수 있습니다. [Tailscale grants](https://tailscale.com/kb/1324/grants)로 접근을 제한할 수도 있습니다.

## 설치

[릴리스 페이지](https://github.com/d2n0s4ur/tailremote/releases)에서 받거나 [소스에서 빌드](../DEVELOPMENT.md)하세요. 파일을 열기 전에 `SHA256SUMS.txt`와 비교하세요.

유료 개발자 인증서로 서명하지 않으므로 처음 실행할 때 시스템 경고가 나옵니다.

- **macOS:** 앱을 한 번 연 뒤 **시스템 설정 → 개인정보 보호 및 보안 → 그래도 열기**를 선택합니다. 그다음 **화면 기록**과 **손쉬운 사용** 권한을 허용합니다.
- **Windows:** SmartScreen 창에서 **추가 정보 → 실행**을 선택합니다.
- **Linux:** `.deb` 또는 `.pkg.tar.zst`를 설치하고 `systemctl --user enable --now peerseat-host.service`를 실행합니다. [지원 환경](../../linux/README.md)을 참고하세요.

TailRemote가 설치되어 있다면 먼저 종료하세요. Windows에서 원격 잠금 해제를 켜 두었다면 서비스도 중지하거나(관리자 PowerShell에서 `Stop-Service TailRemote`) TailRemote를 제거해야 합니다.

설치한 뒤:

1. [Tailscale 관리 콘솔](https://login.tailscale.com/admin/dns)에서 HTTPS 인증서를 켜거나, PeerSeat를 **LAN / VPN** 모드로 바꿉니다.
2. 다른 기기의 브라우저에서 `https://<컴퓨터 이름>.ts.net:7443`을 열거나 PeerSeat의 QR 코드를 스캔합니다.

### 전용 뷰어 (Windows)

Windows에서는 PeerSeat 창에서 고른 기기가 PeerSeat Viewer로 열립니다. 시작 메뉴에서 **PeerSeat Viewer**를 열고 주소를 직접 입력해도 됩니다. 브라우저 접속도 그대로 쓸 수 있고, 다른 시스템에서는 브라우저를 사용합니다.

- 원격 화면을 조작하는 동안 Win, Alt+Tab, Alt+F4, Ctrl+Esc, Print Screen이 원격 기기로 전달됩니다.
- **Ctrl+Alt**를 짧게 눌렀다 떼면 이 키들을 내 PC에서 씁니다. 다른 창에 갔다가 뷰어로 돌아오거나, 원격 화면을 클릭하거나, Ctrl+Alt를 다시 누르면 원격 기기로 보냅니다.
- **Win+L**은 항상 내 PC를 잠급니다. 원격 PC는 **스트림 → 원격 PC 잠그기**로 잠급니다. 잠근 뒤 다시 로그인할 수 있도록, 그 PC에 원격 잠금 해제가 켜져 있어야 합니다.

뷰어는 Windows 11과 대부분의 Windows 10에 포함된 Microsoft WebView2 Runtime을 사용합니다. 없으면 브라우저로 열지 묻습니다.

### 전용 뷰어 (macOS)

PeerSeat 창이나 메뉴에서 고른 기기는 PeerSeat.app에 포함된 PeerSeat Viewer로 열립니다. 주소를 직접 입력하려면 메뉴 막대에서 **PeerSeat Viewer**를 선택하세요. 뷰어를 실행할 수 없으면 브라우저로 열립니다.

- 시스템 단축키를 보내려면 **시스템 설정 → 개인정보 보호 및 보안 → 손쉬운 사용**에서 **PeerSeat Viewer**를 켜세요. PeerSeat의 권한과는 별개이며, 켜지 않아도 나머지 기능은 쓸 수 있습니다.
- 그러면 원격 화면을 조작하는 동안 Command+Tab, Command+Space, Command+Q, Control+방향키가 원격 기기로 전달됩니다.
- **Control+Option**을 함께 눌렀다 떼면 이 키들을 내 Mac에서 씁니다. 다른 창에 갔다가 뷰어로 돌아오거나, 원격 화면을 클릭하거나, Control+Option을 다시 누르면 원격 기기로 보냅니다.
- **Control+Command+Q**(잠금)와 **Command+Option+Esc**(강제 종료)는 항상 내 Mac에서 동작합니다. **Control+Command+F**를 누르면 뷰어가 전체 화면이 됩니다.

### 해상도

뷰어 도구 막대의 **디스플레이**에서 **접속할 때**를 고르세요. 호스트 해상도 유지(기본값), 내 화면에 맞추기, 특정 해상도 중에서 선택할 수 있고, 접속하는 기기에 디스플레이별로 기억됩니다. Windows와 macOS 호스트는 마지막 뷰어가 연결을 끊고 몇 초 뒤 원래 해상도로 돌아갑니다.

모니터는 지원하는 해상도만 표시할 수 있습니다. 원하는 크기가 목록에 없으면 비슷한 비율 중 가장 가까운 크기를 사용합니다. 정확히 맞추려면 가상 디스플레이를 추가하세요. 가상 디스플레이는 추가 화면이므로 호스트 모니터에 있던 창이 자동으로 옮겨 오지는 않습니다.

원격 잠금 해제를 켠 Windows 호스트에서는 **사용할 화면**을 **가상 디스플레이만**으로 바꾸면 모든 창을 원하는 크기의 가상 디스플레이에서 볼 수 있습니다. 접속 중에는 PC의 모니터가 꺼지고, 마지막 뷰어가 연결을 끊고 약 10초 뒤 원래 배치로 돌아옵니다. PeerSeat가 비정상 종료되면 다시 시작할 때 또는 PC를 재부팅할 때 모니터가 돌아옵니다. PC 앞에서는 **Win+P**로도 켤 수 있습니다.

### 연결 비밀번호

PeerSeat 창에서 **비밀번호 설정**을 누르거나(macOS·Windows) `peerseat password set`을 실행합니다(모든 시스템, Linux는 이 방법만 가능). 접속하는 기기는 비밀번호를 한 번 입력하면 되고, 원하면 30일 동안 로그인을 유지합니다. 비밀번호를 바꾸면 모든 연결이 끊기고 모든 기기가 다시 로그인해야 합니다. 잊어버렸다면 호스트에서 새로 설정하세요.

비밀번호는 Tailscale 연결에 적용됩니다. **LAN / VPN** 모드는 별도의 6자리 코드를 씁니다.

### 네트워크

웹 페이지는 `tcp:7443`을, 영상은 매번 바뀌는 UDP 포트를 씁니다. 방화벽과 Tailscale grants에서 둘 다 허용해야 합니다.

## 개인정보

계정, 분석, 원격 측정 기능이 없습니다. 화면, 소리, 입력은 기기끼리 직접 주고받습니다. 업데이트를 확인할 때와 Windows에서 가상 디스플레이 드라이버를 직접 요청해 내려받을 때만 GitHub에 접속합니다.

## 라이선스

TailRemote와 같은 [AGPL-3.0](../../LICENSE)입니다. 원저작물의 저작권은 Lewis Orton에게 있습니다(© 2025-2026).
