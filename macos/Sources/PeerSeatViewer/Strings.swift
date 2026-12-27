import Foundation

/// The viewer's own text: en, zh-Hans, zh-Hant, ja, ko, de, fr, es, pt.
/// Some of it goes into the start page's HTML: no quotes, & or <.
enum Str: CaseIterable {
    case badAddress, crashed, crashedHint, openInBrowser, cancel
    case keysHere, noticeOn, noticeOff, noticeHint
    case title, connect, help, invalid, offline
    case permissionTitle, permissionBody, openSettings, notNow, allowKeys
    case newConnection, quit, edit, cut, copy, paste, selectAll, window, close, minimize, fullScreen

    static let languages = ["en", "zh-Hans", "zh-Hant", "ja", "ko", "de", "fr", "es", "pt"]

    private static let index = languageIndex(Locale.preferredLanguages)

    var text: String { translations[Self.index] }

    static func languageIndex(_ preferred: [String]) -> Int {
        for name in preferred {
            if name.hasPrefix("zh") {
                let traditional = ["zh-Hant", "zh-TW", "zh-HK", "zh-MO"].contains { name.hasPrefix($0) }
                return traditional ? 2 : 1
            }
            if let index = languages.firstIndex(of: String(name.prefix(2))) { return index }
        }
        return 0
    }

    var translations: [String] {
        switch self {
        case .badAddress: return ["This device address is not valid.", "设备地址无效。", "裝置位址無效。", "デバイスのアドレスが正しくありません。", "기기 주소가 올바르지 않습니다.", "Diese Geräteadresse ist ungültig.", "L’adresse de cet appareil n’est pas valide.", "La dirección del dispositivo no es válida.", "O endereço do dispositivo não é válido."]
        case .crashed: return ["The viewer stopped working", "查看器已停止工作", "檢視器已停止運作", "ビューアーが停止しました", "뷰어가 멈췄습니다", "Der Viewer funktioniert nicht mehr", "La visionneuse a cessé de fonctionner", "El visor ha dejado de funcionar", "O visualizador parou de funcionar"]
        case .crashedHint: return ["You can open this device in your browser instead.", "你可以改用浏览器打开此设备。", "你可以改用瀏覽器開啟此裝置。", "代わりにブラウザーでこのデバイスを開けます。", "대신 브라우저에서 이 기기를 열 수 있습니다.", "Du kannst dieses Gerät stattdessen im Browser öffnen.", "Vous pouvez ouvrir cet appareil dans le navigateur.", "Puedes abrir este dispositivo en el navegador.", "Você pode abrir este dispositivo no navegador."]
        case .openInBrowser: return ["Open in Browser", "在浏览器中打开", "在瀏覽器中開啟", "ブラウザーで開く", "브라우저에서 열기", "Im Browser öffnen", "Ouvrir dans le navigateur", "Abrir en el navegador", "Abrir no navegador"]
        case .cancel: return ["Cancel", "取消", "取消", "キャンセル", "취소", "Abbrechen", "Annuler", "Cancelar", "Cancelar"]
        case .keysHere: return ["system keys: this Mac", "系统按键：此 Mac", "系統按鍵：此 Mac", "システムキー: この Mac", "시스템 키: 이 Mac", "Systemtasten: dieser Mac", "touches système : ce Mac", "teclas del sistema: este Mac", "teclas do sistema: este Mac"]
        case .noticeOn: return ["System keys go to the remote device", "系统按键将发送到远程设备", "系統按鍵將傳送至遠端裝置", "システムキーはリモートデバイスに送られます", "시스템 키를 원격 기기로 보냅니다", "Systemtasten gehen an das entfernte Gerät", "Les touches système vont à l’appareil distant", "Las teclas del sistema van al dispositivo remoto", "As teclas do sistema vão para o dispositivo remoto"]
        case .noticeOff: return ["System keys stay on this Mac", "系统按键保留在此 Mac", "系統按鍵保留在此 Mac", "システムキーはこの Mac で使われます", "시스템 키를 이 Mac에서 씁니다", "Systemtasten bleiben auf diesem Mac", "Les touches système restent sur ce Mac", "Las teclas del sistema se quedan en este Mac", "As teclas do sistema ficam neste Mac"]
        case .noticeHint: return ["Tap Control+Option to switch", "轻按 Control+Option 切换", "輕按 Control+Option 切換", "Control+Option を短く押すと切り替わります", "Control+Option을 짧게 누르면 전환됩니다", "Control+Option kurz drücken zum Umschalten", "Appuyez brièvement sur Control+Option pour changer", "Pulsa brevemente Control+Opción para cambiar", "Toque em Control+Option para alternar"]
        case .title: return ["Connect to a device", "连接到设备", "連線至裝置", "デバイスに接続", "기기에 연결", "Mit einem Gerät verbinden", "Se connecter à un appareil", "Conectar a un dispositivo", "Conectar a um dispositivo"]
        case .connect: return ["Connect", "连接", "連線", "接続", "연결", "Verbinden", "Connecter", "Conectar", "Conectar"]
        case .help: return ["Command+Tab, Command+Space and other system keys go to the remote device. Press Control+Option together and let go to switch this off or on. Command+Option+Esc always works on this Mac.", "Command+Tab、Command+空格等系统按键会发送到远程设备。同时按下 Control+Option 再松开即可关闭或开启此功能。Command+Option+Esc 始终作用于此 Mac。", "Command+Tab、Command+空白鍵等系統按鍵會傳送至遠端裝置。同時按下 Control+Option 再放開即可關閉或開啟此功能。Command+Option+Esc 一律作用於此 Mac。", "Command+Tab や Command+スペースなどのシステムキーはリモートデバイスに送られます。Control+Option を同時に押して離すと、オン・オフを切り替えられます。Command+Option+Esc は常にこの Mac で使われます。", "Command+Tab, Command+Space 같은 시스템 키가 원격 기기로 전달됩니다. Control+Option을 함께 눌렀다 떼면 이 기능을 끄거나 켤 수 있습니다. Command+Option+Esc는 항상 이 Mac에서 동작합니다.", "Command+Tab, Command+Leertaste und andere Systemtasten gehen an das entfernte Gerät. Drücke Control+Option zusammen und lass los, um dies aus- oder einzuschalten. Command+Option+Esc wirkt immer auf diesem Mac.", "Command+Tab, Command+Espace et les autres touches système vont à l’appareil distant. Appuyez sur Control+Option puis relâchez pour désactiver ou activer cette fonction. Command+Option+Esc agit toujours sur ce Mac.", "Command+Tab, Command+Espacio y otras teclas del sistema van al dispositivo remoto. Pulsa Control+Opción a la vez y suelta para desactivarlo o activarlo. Command+Opción+Esc siempre actúa en este Mac.", "Command+Tab, Command+Espaço e outras teclas do sistema vão para o dispositivo remoto. Pressione Control+Option juntos e solte para desativar ou ativar. Command+Option+Esc sempre funciona neste Mac."]
        case .invalid: return ["Enter a device address such as my-pc.example.ts.net.", "请输入设备地址，例如 my-pc.example.ts.net。", "請輸入裝置位址，例如 my-pc.example.ts.net。", "my-pc.example.ts.net のようなデバイスのアドレスを入力してください。", "my-pc.example.ts.net 같은 기기 주소를 입력하세요.", "Gib eine Geräteadresse wie my-pc.example.ts.net ein.", "Saisissez une adresse d’appareil comme my-pc.example.ts.net.", "Introduce una dirección como my-pc.example.ts.net.", "Digite um endereço como my-pc.example.ts.net."]
        case .offline: return ["Could not reach this device. Check that it is on, PeerSeat is running, and both devices are connected to Tailscale or the same network.", "无法连接到此设备。请确认设备已开机、PeerSeat 正在运行，并且两台设备都已连接 Tailscale 或位于同一网络。", "無法連線至此裝置。請確認裝置已開機、PeerSeat 正在執行，且兩台裝置都已連線 Tailscale 或位於同一網路。", "このデバイスに接続できませんでした。電源が入っていて PeerSeat が動作しており、両方のデバイスが Tailscale または同じネットワークに接続されているか確認してください。", "이 기기에 연결하지 못했습니다. 기기가 켜져 있고 PeerSeat가 실행 중인지, 두 기기가 Tailscale이나 같은 네트워크에 연결되어 있는지 확인하세요.", "Dieses Gerät ist nicht erreichbar. Prüfe, ob es eingeschaltet ist, PeerSeat läuft und beide Geräte mit Tailscale oder demselben Netzwerk verbunden sind.", "Impossible de joindre cet appareil. Vérifiez qu’il est allumé, que PeerSeat fonctionne et que les deux appareils sont connectés à Tailscale ou au même réseau.", "No se pudo conectar con este dispositivo. Comprueba que esté encendido, que PeerSeat esté en ejecución y que ambos dispositivos estén conectados a Tailscale o a la misma red.", "Não foi possível acessar este dispositivo. Verifique se ele está ligado, se o PeerSeat está em execução e se os dois dispositivos estão conectados ao Tailscale ou à mesma rede."]
        case .permissionTitle: return ["Send system keys to the remote device?", "要将系统按键发送到远程设备吗？", "要將系統按鍵傳送至遠端裝置嗎？", "システムキーをリモートデバイスに送りますか？", "시스템 키를 원격 기기로 보낼까요?", "Systemtasten an das entfernte Gerät senden?", "Envoyer les touches système à l’appareil distant ?", "¿Enviar las teclas del sistema al dispositivo remoto?", "Enviar as teclas do sistema para o dispositivo remoto?"]
        case .permissionBody: return ["To send Command+Tab, Command+Space and similar keys, turn on PeerSeat Viewer under Privacy & Security → Accessibility. This is separate from the permission for PeerSeat. Keys are only captured while a remote screen has the keyboard. Everything else works without it.", "要发送 Command+Tab、Command+空格等按键，请在“隐私与安全性 → 辅助功能”中开启 PeerSeat Viewer。此权限与 PeerSeat 的权限分开。仅当远程屏幕使用键盘时才会捕获按键。不开启也可使用其他功能。", "若要傳送 Command+Tab、Command+空白鍵等按鍵，請在「隱私權與安全性 → 輔助使用」中開啟 PeerSeat Viewer。此權限與 PeerSeat 的權限分開。只有遠端畫面使用鍵盤時才會擷取按鍵。不開啟也能使用其他功能。", "Command+Tab や Command+スペースなどを送るには、「プライバシーとセキュリティ → アクセシビリティ」で PeerSeat Viewer をオンにしてください。PeerSeat 本体の許可とは別です。キーを取得するのはリモート画面を操作している間だけです。許可しなくてもほかの機能は使えます。", "Command+Tab, Command+Space 같은 키를 보내려면 개인정보 보호 및 보안 → 손쉬운 사용에서 PeerSeat Viewer를 켜세요. PeerSeat의 권한과는 별개입니다. 원격 화면을 조작하는 동안에만 키를 가져옵니다. 켜지 않아도 나머지 기능은 쓸 수 있습니다.", "Um Command+Tab, Command+Leertaste und ähnliche Tasten zu senden, aktiviere PeerSeat Viewer unter „Datenschutz & Sicherheit → Bedienungshilfen“. Diese Berechtigung ist von der für PeerSeat getrennt. Tasten werden nur erfasst, solange ein entfernter Bildschirm die Tastatur nutzt. Alles andere funktioniert auch ohne.", "Pour envoyer Command+Tab, Command+Espace et d’autres touches, activez PeerSeat Viewer dans Confidentialité et sécurité → Accessibilité. Cette autorisation est distincte de celle de PeerSeat. Les touches ne sont capturées que lorsqu’un écran distant utilise le clavier. Le reste fonctionne sans elle.", "Para enviar Command+Tab, Command+Espacio y teclas similares, activa PeerSeat Viewer en Privacidad y seguridad → Accesibilidad. Este permiso es independiente del de PeerSeat. Las teclas solo se capturan mientras una pantalla remota usa el teclado. Todo lo demás funciona sin él.", "Para enviar Command+Tab, Command+Espaço e teclas semelhantes, ative o PeerSeat Viewer em Privacidade e Segurança → Acessibilidade. Essa permissão é separada da do PeerSeat. As teclas só são capturadas enquanto uma tela remota usa o teclado. Todo o resto funciona sem ela."]
        case .openSettings: return ["Open Settings", "打开设置", "打開設定", "設定を開く", "설정 열기", "Einstellungen öffnen", "Ouvrir les réglages", "Abrir ajustes", "Abrir ajustes"]
        case .notNow: return ["Not Now", "以后再说", "稍後再說", "あとで", "나중에", "Nicht jetzt", "Plus tard", "Ahora no", "Agora não"]
        case .allowKeys: return ["Allow System Keys…", "允许系统按键…", "允許系統按鍵…", "システムキーを許可…", "시스템 키 허용…", "Systemtasten erlauben …", "Autoriser les touches système…", "Permitir teclas del sistema…", "Permitir teclas do sistema…"]
        case .newConnection: return ["New Connection…", "新建连接…", "新增連線…", "新規接続…", "새 연결…", "Neue Verbindung …", "Nouvelle connexion…", "Nueva conexión…", "Nova conexão…"]
        case .quit: return ["Quit PeerSeat Viewer", "退出 PeerSeat Viewer", "結束 PeerSeat Viewer", "PeerSeat Viewer を終了", "PeerSeat Viewer 종료", "PeerSeat Viewer beenden", "Quitter PeerSeat Viewer", "Salir de PeerSeat Viewer", "Encerrar PeerSeat Viewer"]
        case .edit: return ["Edit", "编辑", "編輯", "編集", "편집", "Bearbeiten", "Édition", "Edición", "Editar"]
        case .cut: return ["Cut", "剪切", "剪下", "カット", "오려두기", "Ausschneiden", "Couper", "Cortar", "Recortar"]
        case .copy: return ["Copy", "拷贝", "拷貝", "コピー", "복사하기", "Kopieren", "Copier", "Copiar", "Copiar"]
        case .paste: return ["Paste", "粘贴", "貼上", "ペースト", "붙여넣기", "Einsetzen", "Coller", "Pegar", "Colar"]
        case .selectAll: return ["Select All", "全选", "全選", "すべてを選択", "전체 선택", "Alles auswählen", "Tout sélectionner", "Seleccionar todo", "Selecionar Tudo"]
        case .window: return ["Window", "窗口", "視窗", "ウインドウ", "윈도우", "Fenster", "Fenêtre", "Ventana", "Janela"]
        case .close: return ["Close", "关闭", "關閉", "閉じる", "닫기", "Schließen", "Fermer", "Cerrar", "Fechar"]
        case .minimize: return ["Minimize", "最小化", "縮到最小", "しまう", "최소화", "Im Dock ablegen", "Placer dans le Dock", "Minimizar", "Minimizar"]
        case .fullScreen: return ["Toggle Full Screen", "切换全屏", "切換全螢幕", "フルスクリーンの切り替え", "전체 화면 전환", "Vollbild umschalten", "Activer/désactiver le plein écran", "Alternar pantalla completa", "Alternar Tela Cheia"]
        }
    }
}
