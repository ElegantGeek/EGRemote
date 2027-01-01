#!/usr/bin/env python3
"""Align web/i18n/*.json packs with i18n.js EN_DICT: update auth and power confirmation keys."""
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
        'toolbar.powerAria': 'Remote-Computer herunterfahren',
        'toolbar.powerTitle': 'Herunterfahren',
        'power.requested': 'Herunterfahren angefordert',
        'power.failed': 'Herunterfahren fehlgeschlagen: {error}',
        'power.confirmTitle': 'Remote-Computer herunterfahren?',
        'power.confirmBody': 'Der Remote-Computer wird sofort heruntergefahren.',
        'power.confirm': 'Herunterfahren',
        'power.cancel': 'Abbrechen',
    },
    'es.json': {
        'conn.authPrompt': 'Introduce el código de verificación de 6 dígitos',
        'conn.authPlaceholder': 'Código de verificación de 6 dígitos',
        'conn.badToken': 'Código de verificación incorrecto.',
        'toolbar.power': 'Apagar',
        'toolbar.powerAria': 'Apagar el equipo remoto',
        'toolbar.powerTitle': 'Apagar',
        'power.requested': 'Apagado solicitado',
        'power.failed': 'No se pudo apagar: {error}',
        'power.confirmTitle': '¿Apagar el equipo remoto?',
        'power.confirmBody': 'El equipo remoto se apagará de inmediato.',
        'power.confirm': 'Apagar',
        'power.cancel': 'Cancelar',
    },
    'fr.json': {
        'conn.authPrompt': 'Saisissez le code de vérification à 6 chiffres',
        'conn.authPlaceholder': 'Code de vérification à 6 chiffres',
        'conn.badToken': 'Code de vérification incorrect.',
        'toolbar.power': 'Arrêter',
        'toolbar.powerAria': 'Arrêter l’ordinateur distant',
        'toolbar.powerTitle': 'Arrêter',
        'power.requested': 'Arrêt demandé',
        'power.failed': 'Impossible d’arrêter : {error}',
        'power.confirmTitle': 'Arrêter l’ordinateur distant ?',
        'power.confirmBody': 'L’ordinateur distant sera arrêté immédiatement.',
        'power.confirm': 'Arrêter',
        'power.cancel': 'Annuler',
    },
    'ja.json': {
        'conn.authPrompt': '6 桁の認証コードを入力してください',
        'conn.authPlaceholder': '6 桁の認証コード',
        'conn.badToken': '認証コードが正しくありません。',
        'toolbar.power': 'シャットダウン',
        'toolbar.powerAria': 'リモート PC をシャットダウン',
        'toolbar.powerTitle': 'シャットダウン',
        'power.requested': 'シャットダウンを要求しました',
        'power.failed': 'シャットダウンできませんでした：{error}',
        'power.confirmTitle': 'リモート PC をシャットダウンしますか？',
        'power.confirmBody': '確認するとリモート PC は直ちにシャットダウンされます。',
        'power.confirm': 'シャットダウン',
        'power.cancel': 'キャンセル',
    },
    'ko.json': {
        'conn.authPrompt': '6자리 인증 코드를 입력하세요',
        'conn.authPlaceholder': '6자리 인증 코드',
        'conn.badToken': '인증 코드가 올바르지 않습니다.',
        'toolbar.power': '종료',
        'toolbar.powerAria': '원격 컴퓨터 종료',
        'toolbar.powerTitle': '종료',
        'power.requested': '종료 요청을 보냈습니다',
        'power.failed': '종료할 수 없습니다: {error}',
        'power.confirmTitle': '원격 컴퓨터를 종료할까요?',
        'power.confirmBody': '확인하면 원격 컴퓨터가 즉시 종료됩니다.',
        'power.confirm': '종료',
        'power.cancel': '취소',
    },
    'pt.json': {
        'conn.authPrompt': 'Digite o código de verificação de 6 dígitos',
        'conn.authPlaceholder': 'Código de verificação de 6 dígitos',
        'conn.badToken': 'Código de verificação incorreto.',
        'toolbar.power': 'Desligar',
        'toolbar.powerAria': 'Desligar o computador remoto',
        'toolbar.powerTitle': 'Desligar',
        'power.requested': 'Desligamento solicitado',
        'power.failed': 'Não foi possível desligar: {error}',
        'power.confirmTitle': 'Desligar o computador remoto?',
        'power.confirmBody': 'O computador remoto será desligado imediatamente.',
        'power.confirm': 'Desligar',
        'power.cancel': 'Cancelar',
    },
    'zh-Hans.json': {
        'conn.authPrompt': '请输入 6 位验证码',
        'conn.authPlaceholder': '6 位验证码',
        'conn.badToken': '验证码不正确。',
        'toolbar.power': '关机',
        'toolbar.powerAria': '关闭远程电脑',
        'toolbar.powerTitle': '关机',
        'power.requested': '已发送关机指令',
        'power.failed': '关机失败：{error}',
        'power.confirmTitle': '关闭远程电脑？',
        'power.confirmBody': '确认后将立即关闭远程电脑。',
        'power.confirm': '确认关机',
        'power.cancel': '取消',
    },
    'zh-Hant.json': {
        'conn.authPrompt': '請輸入 6 位驗證碼',
        'conn.authPlaceholder': '6 位驗證碼',
        'conn.badToken': '驗證碼不正確。',
        'toolbar.power': '關機',
        'toolbar.powerAria': '關閉遠端電腦',
        'toolbar.powerTitle': '關機',
        'power.requested': '已傳送關機指令',
        'power.failed': '關機失敗：{error}',
        'power.confirmTitle': '關閉遠端電腦？',
        'power.confirmBody': '確認後將立即關閉遠端電腦。',
        'power.confirm': '確認關機',
        'power.cancel': '取消',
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
