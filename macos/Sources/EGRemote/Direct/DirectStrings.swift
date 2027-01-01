extension AppLanguage {
    static let pairKeys = [
        "pair.title", "pair.body", "pair.once", "pair.trust", "pair.deny", "pair.revoke", "pair.revokeFailed"
    ]

    static let pairStrings = [
        "en": [
            "Allow \"{name}\" to control this Mac?",
            "IP: {ip}\nDenying blocks this IP until EGRemote restarts.",
            "Allow Once", "Always Trust", "Deny", "Revoke Trust",
            "Couldn’t remove this device from the trusted list."
        ],
        "zh-Hans": [
            "允许“{name}”控制这台 Mac 吗？",
            "IP：{ip}\n拒绝将屏蔽此 IP，直到 EGRemote 重启。",
            "允许一次", "始终信任", "拒绝", "撤销信任",
            "无法将此设备从信任列表中移除。"
        ],
        "zh-Hant": [
            "允許「{name}」控制這台 Mac 嗎？",
            "IP：{ip}\n拒絕後將封鎖此 IP，直到 EGRemote 重新啟動。",
            "允許一次", "永遠信任", "拒絕", "撤銷信任",
            "無法從信任清單中移除此裝置。"
        ],
        "ja": [
            "「{name}」によるこのMacの操作を許可しますか？",
            "IP：{ip}\n拒否すると、EGRemoteを再起動するまでこのIPアドレスをブロックします。",
            "今回のみ許可", "常に信頼", "拒否", "信頼を取り消す",
            "このデバイスを信頼済みリストから削除できませんでした。"
        ],
        "ko": [
            "‘{name}’이(가) 이 Mac을 제어하도록 허용하시겠습니까?",
            "IP: {ip}\n거부하면 EGRemote를 다시 시작할 때까지 이 IP가 차단됩니다.",
            "한 번만 허용", "항상 신뢰", "거부", "신뢰 취소",
            "신뢰하는 기기 목록에서 이 기기를 삭제할 수 없습니다."
        ],
        "de": [
            "Darf „{name}“ diesen Mac steuern?",
            "IP: {ip}\nWenn du ablehnst, bleibt diese IP bis zum Neustart von EGRemote gesperrt.",
            "Einmal erlauben", "Immer vertrauen", "Ablehnen", "Vertrauen widerrufen",
            "Das Gerät konnte nicht aus der Liste der vertrauenswürdigen Geräte entfernt werden."
        ],
        "fr": [
            "Autoriser « {name} » à contrôler ce Mac ?",
            "IP : {ip}\nUn refus bloque cette adresse IP jusqu’au redémarrage de EGRemote.",
            "Autoriser une fois", "Toujours faire confiance", "Refuser", "Révoquer la confiance",
            "Impossible de retirer cet appareil de la liste des appareils de confiance."
        ],
        "es": [
            "¿Permitir que «{name}» controle este Mac?",
            "IP: {ip}\nSi rechazas la solicitud, esta IP quedará bloqueada hasta que se reinicie EGRemote.",
            "Permitir una vez", "Confiar siempre", "Rechazar", "Dejar de confiar",
            "No se pudo quitar el dispositivo de la lista de confianza."
        ],
        "pt": [
            "Permitir que “{name}” controle este Mac?",
            "IP: {ip}\nSe você recusar, este IP ficará bloqueado até que o EGRemote seja reiniciado.",
            "Permitir uma vez", "Confiar sempre", "Recusar", "Deixar de confiar",
            "Não foi possível remover este dispositivo da lista de dispositivos confiáveis."
        ]
    ]
}

extension AppLanguage {
    static let directTotpKeys = [
        "direct.totp.title", "direct.totp.pending", "direct.totp.bound",
        "direct.totp.pendingSub", "direct.totp.boundSub", "direct.totp.copyLink",
        "direct.totp.verify", "direct.totp.verifying", "direct.totp.placeholder",
        "direct.totp.invalidFormat", "direct.totp.verifyFailed", "direct.totp.boundNote",
        "direct.totp.reset", "direct.totp.resetConfirmTitle", "direct.totp.resetConfirmBody",
        "direct.totp.cancel"
    ]

    static let directTotpStrings = [
        "en": [
            "TOTP verification",
            "Pending",
            "Bound",
            "Scan the QR code, then enter a 6-digit code to finish binding.",
            "Authenticator verified. Next connection needs a 6-digit code.",
            "Copy TOTP link",
            "Verify & Bind",
            "Verifying…",
            "6-digit code",
            "Enter the 6-digit code.",
            "Invalid or expired code. Try again.",
            "Reset TOTP if you change devices.",
            "Reset TOTP",
            "Reset TOTP?",
            "This creates a new TOTP secret immediately. The current authenticator entry stops working and active Direct sessions are disconnected. Scan the new QR code and verify a code to bind again.",
            "Cancel"
        ],
        "zh-Hans": [
            "TOTP 双重验证",
            "待绑定",
            "已绑定",
            "用身份验证器扫描二维码，再输入 6 位动态码完成绑定。",
            "身份验证器已验证；下次连接需输入 6 位动态码。",
            "复制 TOTP 链接",
            "验证并绑定",
            "验证中…",
            "6 位动态码",
            "请输入 6 位动态码。",
            "验证码无效或已过期，请重试。",
            "更换设备时可重置 TOTP。",
            "重置 TOTP",
            "重置 TOTP？",
            "重置会立即生成新的 TOTP 密钥，当前验证器中的条目将失效，并断开已建立的直连会话。确认后需重新扫描二维码并输入动态码完成绑定。",
            "取消"
        ],
        "zh-Hant": [
            "TOTP 雙重驗證",
            "待綁定",
            "已綁定",
            "使用驗證器掃描 QR 碼，再輸入 6 位動態碼完成綁定。",
            "驗證器已驗證；下次連線需輸入 6 位動態碼。",
            "複製 TOTP 連結",
            "驗證並綁定",
            "驗證中…",
            "6 位動態碼",
            "請輸入 6 位動態碼。",
            "驗證碼無效或已過期，請重試。",
            "更換裝置時可重設 TOTP。",
            "重設 TOTP",
            "重設 TOTP？",
            "重設會立即產生新的 TOTP 密鑰，目前驗證器中的項目將失效，並中斷已建立的直連工作階段。確認後需重新掃描 QR 碼並輸入動態碼完成綁定。",
            "取消"
        ]
    ]
}
