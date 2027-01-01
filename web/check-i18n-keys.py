#!/usr/bin/env python3
"""Align web/i18n/*.json packs with i18n.js EN_DICT: update auth keys and add power keys."""
import json
import re
from pathlib import Path

WEB = Path(__file__).resolve().parent
I18N = WEB / 'i18n'

# --- Extract canonical EN_DICT order from i18n.js ---
src = (WEB / 'i18n.js').read_text(encoding='utf-8')
match = re.search(r'const EN_DICT = \{([\s\S]*?)\};', src)
EN_KEYS = [m.group(1) for m in re.finditer(r'^\s*"([^"]+)"\s*:', match.group(1), re.M)]
assert len(EN_KEYS) == len(set(EN_KEYS)), 'duplicate EN_DICT keys'

AUTH = {
    'de.json': {
        'conn.authPrompt': 'Geben Sie den 6-stelligen Bestätigungscode ein',
        'conn.authPlaceholder': '6-stelliger Bestätigungscode',
        'conn.badToken': 'Falscher Bestätigungscode.',
        'toolbar.power': 'Herunterfahren',
        'toolbar.powerAria': 'Gedrückt halten, um den Remote-Computer herunterzufahren',
        'toolbar.powerTitle': '1,5 s gedrückt halten zum Herunterfahren',
        'power.requested': 'Herunterfahren angefordert',
        'power.failed': 'Herunterfahren fehlgeschlagen: {error}',
    },
    'es.json': {
        'conn.authPrompt': 'Introduce el código de verificación de 6 dígitos',
        'conn.authPlaceholder': 'Código de verificación de 6 dígitos',
        'conn.badToken': 'Código de verificación incorrecto.',
        'toolbar.power': 'Apagar',
        'toolbar.powerAria': 'Mantén pulsado para apagar el equipo remoto',
        'toolbar.powerTitle': 'Mantén pulsado 1,5 s para apagar',
        'power.requested': 'Apagado solicitado',
        'power.failed': 'No se pudo apagar: {error}',
    },
    'fr.json': {
        'conn.authPrompt': 'Saisissez le code de vérification à 6 chiffres',
        'conn.authPlaceholder': 'Code de vérification à 6 chiffres',
        'conn.badToken': 'Code de vérification incorrect.',
        'toolbar.power': 'Arrêter',
        'toolbar.powerAria': 'Maintenir enfoncé pour arrêter l’ordinateur distant',
        'toolbar.powerTitle': 'Maintenir enfoncé 1,5 s pour arrêter',
        'power.requested': 'Arrêt demandé',
        'power.failed': 'Impossible d’arrêter : {error}',
    },
    'ja.json': {
        'conn.authPrompt': '6 桁の認証コードを入力してください',
        'conn.authPlaceholder': '6 桁の認証コード',
        'conn.badToken': '認証コードが正しくありません。',
        'toolbar.power': 'シャットダウン',
        'toolbar.powerAria': '長押ししてリモート PC をシャットダウン',
        'toolbar.powerTitle': '1.5 秒長押しでシャットダウン',
        'power.requested': 'シャットダウンを要求しました',
        'power.failed': 'シャットダウンできませんでした：{error}',
    },
    'ko.json': {
        'conn.authPrompt': '6자리 인증 코드를 입력하세요',
        'conn.authPlaceholder': '6자리 인증 코드',
        'conn.badToken': '인증 코드가 올바르지 않습니다.',
        'toolbar.power': '종료',
        'toolbar.powerAria': '길게 눌러 원격 컴퓨터 종료',
        'toolbar.powerTitle': '1.5초 길게 눌러 종료',
        'power.requested': '종료 요청을 보냈습니다',
        'power.failed': '종료할 수 없습니다: {error}',
    },
    'pt.json': {
        'conn.authPrompt': 'Digite o código de verificação de 6 dígitos',
        'conn.authPlaceholder': 'Código de verificação de 6 dígitos',
        'conn.badToken': 'Código de verificação incorreto.',
        'toolbar.power': 'Desligar',
        'toolbar.powerAria': 'Segure para desligar o computador remoto',
        'toolbar.powerTitle': 'Segure por 1,5 s para desligar',
        'power.requested': 'Desligamento solicitado',
        'power.failed': 'Não foi possível desligar: {error}',
    },
    'zh-Hans.json': {
        'conn.authPrompt': '请输入 6 位验证码',
        'conn.authPlaceholder': '6 位验证码',
        'conn.badToken': '验证码不正确。',
        'toolbar.power': '关机',
        'toolbar.powerAria': '长按关闭远程电脑',
        'toolbar.powerTitle': '长按 1.5 秒关机',
        'power.requested': '已发送关机指令',
        'power.failed': '关机失败：{error}',
    },
    'zh-Hant.json': {
        'conn.authPrompt': '請輸入 6 位驗證碼',
        'conn.authPlaceholder': '6 位驗證碼',
        'conn.badToken': '驗證碼不正確。',
        'toolbar.power': '關機',
        'toolbar.powerAria': '長按關閉遠端電腦',
        'toolbar.powerTitle': '長按 1.5 秒關機',
        'power.requested': '已傳送關機指令',
        'power.failed': '關機失敗：{error}',
    },
}

for fname, overrides in AUTH.items():
    path = I18N / fname
    data = json.loads(path.read_text(encoding='utf-8'))
    for k, v in overrides.items():
        data[k] = v
    # Reorder to canonical EN_DICT order; any extra keys (none expected) go to the end.
    ordered = {k: data[k] for k in EN_KEYS if k in data}
    for k, v in data.items():
        if k not in ordered:
            ordered[k] = v
    path.write_text(
        json.dumps(ordered, ensure_ascii=False, indent=2) + '\n',
        encoding='utf-8',
    )
    print(f'updated {fname}: {len(ordered)} keys')

# --- Verification: key sets equal ---
ok = True
for path in sorted(I18N.glob('*.json')):
    data = json.loads(path.read_text(encoding='utf-8'))
    missing = [k for k in EN_KEYS if k not in data]
    extra = [k for k in data if k not in EN_KEYS]
    if missing or extra:
        ok = False
        print(f'MISMATCH {path.name}: missing={missing} extra={extra}')
    else:
        print(f'OK {path.name}: {len(data)} keys aligned')
print('ALIGNED' if ok else 'NOT ALIGNED')
