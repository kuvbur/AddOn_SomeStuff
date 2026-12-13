#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""somestuff_updater.py — установка и обновление аддона SomeStuff в Archicad.

Возможности:
  1. Выбор канала обновления (релиз / тестовые сборки) и версии Archicad.
  2. Поиск папки аддонов (известные имена, маркер xreadcfg.txt) и установленного
     SomeStuff (папка аддонов или реестр Add-On Manager).
  3. Чтение версии из .apx (PE VERSIONINFO + строка «версия дата #коммит»).
  4. Последняя версия на канале: GitHub, а если он недоступен — резервный
     канал на сайте kuvbur.org (пока только для тестового канала).
  5. Проверка запущенного Archicad, ожидание закрытия.
  6. Бэкап: старый .apx переименовывается в <имя>.apx._old_version_<версия>.
  7. Замена файла с откатом при ошибке.
  8. Первичная установка: если SomeStuff в выбранной версии Archicad не найден,
     сборка канала ставится в папку аддонов (стандартную или «Actual Path»).
  9. Права администратора запрашиваются только когда в папку аддонов нельзя
     писать (GUI перезапускается через UAC и продолжает действие).

Запуск:
    python somestuff_updater.py                      # GUI
    python somestuff_updater.py --cli                # консоль: проверить и обновить
    python somestuff_updater.py --cli --install      # консоль: установить, если не найден
    python somestuff_updater.py --cli --check-only   # только проверка
    python somestuff_updater.py --cli --channel test --ac 25

Только Windows. Зависимости: стандартная библиотека Python 3.8+.
Для exe: pyinstaller --onefile --noconsole somestuff_updater.py
(права администратора запрашиваются самой программой).
"""

import argparse
import ctypes
import ctypes.wintypes
import hashlib
import http.client
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request
import urllib.error
import urllib.parse
import webbrowser
import winreg
import zipfile
from pathlib import Path

# ---------------------------------------------------------------------------
# Константы
# ---------------------------------------------------------------------------

REPO = "kuvbur/AddOn_SomeStuff"
SITE_URL = "https://kuvbur.org/go/archicad"
GITHUB_API = "https://api.github.com/repos/%s/releases?per_page=100" % REPO
GITHUB_LATEST_REDIRECT = "https://github.com/%s/releases/latest" % REPO
TEST_TAG = "test-latest"

# Резервный канал: страницы сайта со ссылками на сборки. Для релизного канала
# адрес страницы пока неизвестен — укажите его, и резерв заработает
# (имена файлов должны подходить под SITE_BUILD_NAME_RE).
SITE_BUILDS_PAGES = {
    "Test": "https://kuvbur.org/ru/addons/somestuff/test/",
    "Release": None,
}
SITE_BUILD_URL_RE = re.compile(r"""(?:https://kuvbur\.org)?/builds/somestuff/[^"'\s<>]+\.zip""")
SITE_BUILD_NAME_RE = re.compile(
    r"SomeStuff\.(AC\d+|Scripts)\.(Win|Mac)\.(\d{4}-\d{2}-\d{2}(?:-\d{2,4})?)\.zip$")

ADDON_NAME = "SomeStuff.apx"
UA = "SomeStuff-Updater/1.1"
_LOCAL_DIR = Path(os.environ.get("LOCALAPPDATA", os.path.expanduser("~"))) / "SomeStuff"
ETAG_CACHE = _LOCAL_DIR / "updater_etag.json"
STATE_FILE = _LOCAL_DIR / "updater_state.json"

# Локализованные имена папки аддонов внутри корня Archicad (факт: на RUS —
# "Расширения ARCHICAD/Дополнения", на INT — "ARCHICAD Extensions/Add-Ons").
ADDON_DIR_CANDIDATES = {
    "RUS": [r"Расширения ARCHICAD\Дополнения", r"ARCHICAD Extensions\Add-Ons"],
    "INT": [r"ARCHICAD Extensions\Add-Ons"],
}
# Fallback-кандидаты для всех языков (проверяем как есть, независимо от языка).
FALLBACK_DIRS = [r"ARCHICAD Extensions\Add-Ons", r"Расширения ARCHICAD\Дополнения"]

# Локализованные имена папки Add-Ons (список Graphisoft; большинство языков
# используют Add-Ons). Имя сверяется без учёта регистра.
LOCALIZED_ADDON_FOLDER_NAMES = [
    "Add-Ons",                      # INT и большинство языков
    "Extensões",                    # BRA, POR
    "Doplnky ArchiCADu",            # CZE
    "ArchiCAD-laajennukset",        # FIN
    "Extensions",                   # FRA
    "Kiegészítök",                  # HUN
    "Kiegészítők",                  # HUN, вариант написания
    "애드온",                        # KOR
    "Dodatki",                      # POL
    "Расширения ArchiCAD",          # RUS
    "Extensiones ArchiCAD",         # SPA
    "Add-On'lar",                   # TUR
]
# Маркер-файл папки аддонов — официально рекомендованный Graphisoft способ
# найти папку, если её имя неизвестно.
ADDONS_MARKER_FILE = "xreadcfg.txt"
ADDONS_MARKER_MAX_DEPTH = 2

# Сетевые сбои, после которых повтор скачивания имеет смысл: обрыв или
# таймаут соединения. Отказ в соединении и неразрешение имени не повторяем:
# офлайн за секунды не пройдёт.
TRANSIENT_NETWORK_ERRORS = (TimeoutError, socket.timeout, ConnectionResetError,
                            ConnectionAbortedError, BrokenPipeError)
# Ожидания между повторами скачивания; последний элемент None = не повторять дальше.
DOWNLOAD_RETRY_WAITS = (5, 15, 30)
# Запросы метаданных: один быстрый повтор, чтобы резервный канал включался без долгого ожидания.
META_RETRY_WAITS = (2,)
ZIP_SIGNATURE = b"PK\x03\x04"  # первые байты настоящего zip-архива


# ---------------------------------------------------------------------------
# Реестр: поиск установленных Archicad
# ---------------------------------------------------------------------------

def _open_key(root, path, wow64_64=True):
    """Открывает ключ реестра, при wow64_64 использует 64-битный вид."""
    access = winreg.KEY_READ
    if wow64_64:
        access |= winreg.KEY_WOW64_64KEY
    try:
        return winreg.OpenKey(root, path, 0, access)
    except FileNotFoundError:
        if wow64_64:  # запасной проход через 32-битный вид
            try:
                return winreg.OpenKey(root, path, 0, winreg.KEY_READ)
            except FileNotFoundError:
                return None
        return None



def find_archicad_installs():
    """Возвращает список установленных Archicad из реестра (HKLM Uninstall).

    Каждая запись: {version, lang, display_name, install_root}.
    """
    installs = {}
    uninstall_paths = [
        r"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall",
        r"SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall",
    ]
    for base in uninstall_paths:
        key = _open_key(winreg.HKEY_LOCAL_MACHINE, base, wow64_64=True)
        if key is None:
            continue
        try:
            i = 0
            while True:
                try:
                    subkey_name = winreg.EnumKey(key, i)
                except OSError:
                    break
                i += 1
                if not subkey_name.upper().startswith("ARCHICAD"):
                    continue
                sub = _open_key(winreg.HKEY_LOCAL_MACHINE, base + "\\" + subkey_name, wow64_64=True)
                if sub is None:
                    continue
                try:
                    display, _ = winreg.QueryValueEx(sub, "DisplayName")
                    location, _ = winreg.QueryValueEx(sub, "InstallLocation")
                except OSError:
                    continue
                finally:
                    winreg.CloseKey(sub)
                display = str(display or "")
                location = str(location or "").strip().rstrip("\\")
                if not location:  # Path("") == текущая папка — искать там нельзя
                    continue
                m = re.match(r"ARCHICAD\s+(\d+)", display, re.IGNORECASE)
                if not m:
                    continue
                ver = int(m.group(1))
                lang = "RUS" if "RUS" in display.upper() else "INT"
                if ver not in installs:  # первый встреченный приоритетнее
                    installs[ver] = {
                        "version": ver,
                        "lang": lang,
                        "display_name": display,
                        "install_root": location,
                    }
        finally:
            winreg.CloseKey(key)
    return [installs[v] for v in sorted(installs)]


# ---------------------------------------------------------------------------
# Поиск папки аддонов и установленного SomeStuff
# ---------------------------------------------------------------------------

def _marker_folder(folder, depth=0):
    """Ближайшая папка с маркер-файлом XReadCfg.txt под folder или None.

    Симлинки не следуем, чтобы поиск не вышел за пределы установки.
    Возвращает (путь, глубину), чтобы выбрать самую ближнюю из ветвей.
    """
    try:
        entries = os.listdir(folder)
    except OSError:
        return None
    if any(name.lower() == ADDONS_MARKER_FILE for name in entries):
        return folder, depth
    if depth >= ADDONS_MARKER_MAX_DEPTH:
        return None
    found = []
    for name in entries:
        sub = os.path.join(folder, name)
        if os.path.isdir(sub) and not os.path.islink(sub):
            hit = _marker_folder(sub, depth + 1)
            if hit is not None:
                found.append(hit)
    return min(found, key=lambda t: t[1]) if found else None


def find_addons_dir(install_root):
    """Возвращает путь к папке аддонов внутри корня Archicad или None.

    Порядок: прежние относительные кандидаты → прямая подпапка с
    локализованным именем → поиск по маркер-файлу XReadCfg.txt.
    """
    root = Path(install_root)
    # 1. прежние относительные пути (RUS-вложенная структура и INT)
    candidates = list(FALLBACK_DIRS)
    for sub in ADDON_DIR_CANDIDATES.values():
        for c in sub:
            if c not in candidates:
                candidates.append(c)
    for rel in candidates:
        p = root / rel
        if p.is_dir():
            return p
    # 2. прямая подпапка с локализованным именем (без учёта регистра)
    try:
        entries = sorted(os.listdir(root))
    except OSError:
        return None
    known = {name.casefold() for name in LOCALIZED_ADDON_FOLDER_NAMES}
    dirs = [root / e for e in entries if (root / e).is_dir()]
    for d in dirs:
        if d.name.casefold() in known:
            return d
    # 3. маркер-файл: папка с XReadCfg.txt, самая ближняя из ветвей
    best, best_depth = None, None
    for d in dirs:
        if d.is_symlink():
            continue
        hit = _marker_folder(str(d))
        if hit is not None and (best_depth is None or hit[1] < best_depth):
            best, best_depth = Path(hit[0]), hit[1]
    return best


def find_installed_addon(addons_dir):
    """Ищет SomeStuff*.apx в папке аддонов рекурсивно (все вложенные папки).

    Возвращает (path, None) или (None, все_варианты) если найдено несколько.
    """
    if addons_dir is None or not addons_dir.is_dir():
        return None, []
    # rglob обходит и саму папку, и вложенные на любую глубину
    found = sorted(addons_dir.rglob("SomeStuff*.apx"))
    if not found:
        return None, []
    if len(found) == 1:
        return found[0], []
    return None, found  # два экземпляра — конфликт, вернём все


# ---------------------------------------------------------------------------
# Реестр: пользовательские пути аддонов (Add-On Manager\Include)
# ---------------------------------------------------------------------------

def _decode_lan_flat(value):
    """'lan.flat:///C:/Program%20Files/x.apx' → 'C:/Program Files/x.apx' (или None)."""
    if not isinstance(value, str) or not value:
        return None
    prefix = "lan.flat:///"
    if value.startswith(prefix):
        return urllib.parse.unquote(value[len(prefix):])
    return None  # незнакомая схема (lan.dev, lan.hts и т.п.) — не сетевой путь


def _registry_addons(ac_version):
    """Ищет SomeStuff*.apx в реестре HKCU: Add-On Manager (Include + Actual Path).

    Ключи вида HKCU\\Software\\GRAPHISOFT\\ARCHICAD\\ARCHICAD <N>... <язык>...;
    Include — значения '#N.' = lan.flat:///URL-encoded/путь.apx;
    'Actual Path' под Add-On Manager — папка, назначенная пользователем в
    диспетчере аддонов (аддоны из неё тоже грузятся).
    Возвращает файлы SomeStuff и существующие папки Actual Path.
    """
    name_pat = re.compile(r"^ARCHICAD\s+%d(\D|$)" % ac_version, re.IGNORECASE)
    result, folders = [], []
    key = _open_key(winreg.HKEY_CURRENT_USER, r"Software\GRAPHISOFT\ARCHICAD", wow64_64=False)
    if key is None:
        return [], []
    try:
        i = 0
        while True:
            try:
                subkey_name = winreg.EnumKey(key, i)
            except OSError:
                break
            i += 1
            if not name_pat.match(subkey_name):
                continue
            am_path = r"Software\GRAPHISOFT\ARCHICAD\%s\Add-On Manager" % subkey_name
            # 1. значения Include — пути к конкретным .apx
            inc = _open_key(winreg.HKEY_CURRENT_USER, am_path + r"\Include", wow64_64=False)
            if inc is not None:
                try:
                    j = 0
                    while True:
                        try:
                            name, value, _ = winreg.EnumValue(inc, j)
                        except OSError:
                            break
                        j += 1
                        if name.startswith("Include "):  # счётчики вида 'Include Number'
                            continue
                        decoded = _decode_lan_flat(value)
                        if not decoded:
                            continue
                        p = Path(decoded)
                        if p.is_file() and p.name.lower().startswith("somestuff") and p.suffix.lower() == ".apx":
                            result.append(p)
                finally:
                    winreg.CloseKey(inc)
            # 2. Actual Path — пользовательская папка аддонов
            am = _open_key(winreg.HKEY_CURRENT_USER, am_path, wow64_64=False)
            if am is not None:
                try:
                    actual, _ = winreg.QueryValueEx(am, "Actual Path")
                except (FileNotFoundError, OSError):
                    actual = None
                finally:
                    winreg.CloseKey(am)
                if isinstance(actual, str) and actual.strip():
                    d = Path(_decode_lan_flat(actual) or actual)
                    if d.is_absolute() and d.is_dir():
                        folders.append(d)
                        result.extend(sorted(d.rglob("SomeStuff*.apx")))
    finally:
        winreg.CloseKey(key)
    return list(dict.fromkeys(result)), list(dict.fromkeys(folders))


def find_registry_custom_addons(ac_version):
    return _registry_addons(ac_version)[0]


def find_installed_addon_any(inst, addons_dir):
    """Один файл, папка назначения и конфликты по обоим источникам."""
    apx, dupes = find_installed_addon(addons_dir)
    registered, folders = _registry_addons(inst["version"])
    found = list(dict.fromkeys(([apx] if apx else dupes) + registered))
    if len(found) == 1:
        return found[0], found[0].parent, []
    if not addons_dir and len(folders) == 1:
        addons_dir = folders[0]
    return None, addons_dir, found


# ---------------------------------------------------------------------------
# Чтение версии из .apx
# ---------------------------------------------------------------------------

# Формат About-строки в бинарнике:
#   новый: "2.01 2026-10-22  #c46bf76"  (версия + дата + коммит, после 1.77)
#   старый: "v1.77 2025-10-01-21"       (версия с 'v' + дата-час, до 1.77)
#   коммит может отсутствовать, дата обязательна.
RE_VERSION_STRING = re.compile(
    rb"(v?)(\d{1,2}\.\d{1,2}(?:\.\d{1,2})?)\s+"       # версия (v1.77 / 2.01 / 2.01.0)
    rb"(\d{4}-\d{2}-\d{2})(?:-(\d{2,4}))?"            # дата и опциональный час/мин
    rb"\s*(?:#\s*([0-9a-fA-F]{7,40}))?"               # опциональный коммит
)


def version_tuple(version_str):
    """'v1.77' / '2.01' / '2.01.0' -> (1, 77) / (2, 1) / (2, 1, 0); иначе None."""
    if not version_str:
        return None
    m = re.fullmatch(r"[vV]?(\d+(?:\.\d+)*)", str(version_str).strip())
    if not m:
        return None
    return tuple(int(x) for x in m.group(1).split("."))


def _strip_zeros(t):
    t = list(t)
    while t and t[-1] == 0:
        t.pop()
    return tuple(t)


def _pe_translations(buf):
    """Кодовые страницы ресурса версии из \\VarFileInfo\\Translation (вида '040904B0')."""
    result = []
    try:
        ptr = ctypes.c_void_p()
        length = ctypes.c_uint(0)
        ok = ctypes.windll.version.VerQueryValueW(
            buf, u"\\VarFileInfo\\Translation", ctypes.byref(ptr), ctypes.byref(length))
        if ok and ptr.value and length.value >= 4:
            raw = ctypes.string_at(ptr.value, length.value)
            for off in range(0, len(raw) - 3, 4):
                lang, cp = struct.unpack_from("<HH", raw, off)
                result.append("%04X%04X" % (lang, cp))
    except Exception:
        pass
    return result


def read_apx_version_info(apx_path):
    """Читает версию из .apx.

    Возвращает {pe_version, version, date, commit, hour}; недоступные поля — None.
    PE VERSIONINFO используется для сверки, основной источник — About-строка.
    """
    result = {"pe_version": None, "version": None, "date": None, "commit": None, "hour": None}
    if not apx_path or not Path(apx_path).is_file():
        return result

    try:  # PE FileVersion
        size = ctypes.windll.version.GetFileVersionInfoSizeW(str(apx_path), None)
        if size:
            buf = ctypes.create_string_buffer(size)
            if ctypes.windll.version.GetFileVersionInfoW(str(apx_path), 0, size, buf):
                for cp in _pe_translations(buf) + ["040904B0", "040904E4", "04090000"]:
                    ptr = ctypes.c_void_p()
                    length = ctypes.c_uint(0)
                    query = u"\\StringFileInfo\\%s\\FileVersion" % cp
                    if ctypes.windll.version.VerQueryValueW(
                            buf, query, ctypes.byref(ptr), ctypes.byref(length)) and ptr.value:
                        result["pe_version"] = ctypes.wstring_at(ptr.value, length.value).rstrip("\x00").strip()
                        break
    except Exception:
        pass

    try:
        data = Path(apx_path).read_bytes()
    except OSError:
        return result
    matches = list(RE_VERSION_STRING.finditer(data))
    if matches:
        chosen = matches[-1]
        pe_t = version_tuple(result["pe_version"])
        if pe_t is not None:  # предпочитаем совпадение с PE-версией: защита от посторонних строк
            pe_t = _strip_zeros(pe_t)
            for m in reversed(matches):
                t = version_tuple(m.group(2).decode("ascii"))
                if t is not None and _strip_zeros(t) == pe_t:
                    chosen = m
                    break
        result["version"] = (chosen.group(1) + chosen.group(2)).decode("ascii").lstrip("v")
        result["date"] = chosen.group(3).decode("ascii")
        result["hour"] = chosen.group(4).decode("ascii") if chosen.group(4) else None
        result["commit"] = chosen.group(5).decode("ascii") if chosen.group(5) else None
    return result


def is_newer(installed_version, remote_version):
    """Сравнение номеров версий.

    True — на канале новее (или установленную версию прочитать не удалось);
    False — не новее; None — версию на канале разобрать нельзя.
    """
    b = version_tuple(remote_version)
    if b is None:
        return None
    a = version_tuple(installed_version)
    if a is None:
        return True
    n = max(len(a), len(b))
    return a + (0,) * (n - len(a)) < b + (0,) * (n - len(b))


def _same_commit(a, b):
    a, b = (a or "").lower(), (b or "").lower()
    return bool(a) and bool(b) and (a.startswith(b) or b.startswith(a))


def parse_commit_from_release_body(body):
    """Достаёт короткий коммит из тела тестового релиза.

    Формат: «Коммит сборки: [c46bf76](https://github.com/.../commit/c46bf76...)».
    """
    if not body:
        return None
    m = re.search(r"Коммит сборки: \[([0-9a-fA-F]{7,40})\]", body)
    return m.group(1) if m else None


def parse_sha256_from_body(body, asset_name):
    """Контрольная сумма из тела релиза, если она записана рядом с именем файла."""
    if not body or not asset_name:
        return None
    esc = re.escape(asset_name)
    m = (re.search(r"([0-9a-fA-F]{64})[\s*`|:=-]+%s" % esc, body)
         or re.search(r"%s[\s*`|:=-]+([0-9a-fA-F]{64})" % esc, body))
    return m.group(1) if m else None


def parse_stamp_from_asset_name(asset_name):
    """Из имени SomeStuff.AC25.Win.2026-10-22-1837.zip достаёт штамп (часы/минуты необязательны)."""
    if not asset_name:
        return None
    m = re.search(r"(\d{4}-\d{2}-\d{2}(?:-\d{2,4})?)\.zip$", asset_name)
    return m.group(1) if m else None


def is_test_newer(installed_date, installed_commit, remote_stamp, remote_commit, installed_stamp=None):
    """Новее ли тестовая сборка на канале.

    Дата в apx — только день, поэтому в пределах одного дня сравниваем коммиты
    (если известны оба), а для сборок без коммита (сайт) — запомненный штамп
    прошлой установки через этот апдейтер.
    """
    if not remote_stamp:
        return False
    if not installed_date:
        return True
    remote_date, inst_date = remote_stamp[:10], installed_date[:10]
    if remote_date != inst_date:
        return remote_date > inst_date
    have_stamps = bool(installed_stamp) and len(remote_stamp) > 10 and len(installed_stamp) > 10
    if installed_commit and remote_commit:
        if _same_commit(installed_commit, remote_commit):
            return False
        return remote_stamp > installed_stamp if have_stamps else True
    if have_stamps:
        return remote_stamp > installed_stamp
    return False


# ---------------------------------------------------------------------------
# Локальное состояние апдейтера (штамп последней установленной тестовой сборки)
# ---------------------------------------------------------------------------

def _read_json_file(path):
    try:
        return json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def load_state():
    state = _read_json_file(STATE_FILE)
    return state if isinstance(state, dict) else {}


def save_state(state):
    try:
        STATE_FILE.parent.mkdir(parents=True, exist_ok=True)
        STATE_FILE.write_text(json.dumps(state, ensure_ascii=False, indent=1), encoding="utf-8")
    except OSError:
        pass


def recorded_stamp(ac_ver, info):
    """Штамп последней установки через апдейтер, если он относится к установленному файлу."""
    rec = load_state().get("AC%d" % ac_ver)
    if not isinstance(rec, dict):
        return None
    stamp = rec.get("stamp") or ""
    if not info.get("date") or stamp[:10] != info["date"][:10]:
        return None
    if rec.get("commit") and info.get("commit") and not _same_commit(rec["commit"], info["commit"]):
        return None
    return stamp


def record_install(ac_ver, channel, stamp, new_info):
    """Запоминает штамп реально установленной сборки (имя архива, из которого ставили)."""
    state = load_state()
    key = "AC%d" % ac_ver
    if channel == "Test" and stamp:
        state[key] = {"stamp": stamp, "commit": (new_info or {}).get("commit")}
    else:
        state.pop(key, None)
    save_state(state)


# ---------------------------------------------------------------------------
# Сеть: запросы, повторы
# ---------------------------------------------------------------------------

def is_transient_download_error(error):
    """True для сбоев, при которых повтор имеет смысл:
    5xx, 408, 429, обрыв или таймаут соединения (у Tapir — тот же набор)."""
    if isinstance(error, urllib.error.HTTPError):
        return error.code >= 500 or error.code in (408, 429)
    if isinstance(error, urllib.error.URLError):
        return isinstance(error.reason, TRANSIENT_NETWORK_ERRORS)
    return isinstance(error, (http.client.HTTPException,) + TRANSIENT_NETWORK_ERRORS)


def with_download_retries(download, log_cb=None, waits=DOWNLOAD_RETRY_WAITS):
    """Выполняет download(), повторяя после каждого из waits, пока ошибка
    транзиентная; прочие поднимаются сразу."""

    def report(msg):
        if log_cb:
            log_cb(msg)

    for wait in tuple(waits) + (None,):
        try:
            return download()
        except Exception as exc:
            if wait is None or not is_transient_download_error(exc):
                raise
            report("Сбой запроса (%s), повтор через %d с..." % (exc, wait))
            time.sleep(wait)


def _http_get(url, timeout=15, etag=None, accept="application/json", waits=META_RETRY_WAITS):
    """HTTP GET с User-Agent.

    Возвращает (text, etag, status) при успехе, (None, etag, 304) при 304
    и (None, None, текст_ошибки) при сбое.
    """
    headers = {"User-Agent": UA, "Accept": accept}
    if etag:
        headers["If-None-Match"] = etag
    req = urllib.request.Request(url, headers=headers)

    def _read():
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            raw = resp.read()
            charset = resp.headers.get_content_charset() or "utf-8"
            return raw.decode(charset, "replace"), resp.headers.get("ETag"), resp.status

    try:
        return with_download_retries(_read, waits=waits)
    except urllib.error.HTTPError as e:
        if e.code == 304:
            return None, etag, 304
        if e.code in (403, 429) and e.headers.get("X-RateLimit-Remaining") == "0":
            return None, None, "HTTP %d: исчерпан лимит запросов GitHub API, попробуйте позже" % e.code
        return None, None, "HTTP %d" % e.code
    except Exception as exc:
        return None, None, str(exc)


# ---------------------------------------------------------------------------
# Каналы обновления: GitHub
# ---------------------------------------------------------------------------

class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


def _release_tag_from_redirect():
    """Тег последнего релиза через редирект /releases/latest (без лимитов API).

    Возвращает (tag, None) или (None, текст_ошибки)."""
    opener = urllib.request.build_opener(_NoRedirect)
    req = urllib.request.Request(GITHUB_LATEST_REDIRECT, headers={"User-Agent": UA})

    def _probe():
        try:
            opener.open(req, timeout=15)
        except urllib.error.HTTPError as e:
            if e.code in (301, 302, 303, 307, 308):
                return e.headers.get("Location", "")
            raise
        return ""

    try:
        location = with_download_retries(_probe, waits=META_RETRY_WAITS)
    except urllib.error.HTTPError as e:
        return None, "HTTP %d" % e.code
    except Exception as exc:
        return None, str(exc)
    m = re.search(r"/tag/([^/?#]+)", location or "")
    if not m:
        return None, "Не удалось определить тег последнего релиза"
    return urllib.parse.unquote(m.group(1)), None


def _get_releases():
    """Список релизов GitHub с условным запросом (ETag): ответ 304 не расходует лимит API.

    Возвращает (releases, None) или (None, текст_ошибки)."""
    data_file = ETAG_CACHE.with_suffix(".data.json")
    etag, cached = None, None
    meta = _read_json_file(ETAG_CACHE)
    if isinstance(meta, dict) and meta.get("url") == GITHUB_API and meta.get("etag"):
        cached = _read_json_file(data_file)
        if isinstance(cached, list):
            etag = meta["etag"]
        else:
            cached = None  # кэша данных нет — запрашиваем без ETag, иначе 304 зациклится
    text, new_etag, status = _http_get(GITHUB_API, etag=etag)
    if status == 304 and cached is not None:
        return cached, None
    if text is None:
        return None, str(status)
    try:
        releases = json.loads(text)
    except ValueError as exc:
        return None, "Не удалось разобрать ответ GitHub API: %s" % exc
    if not isinstance(releases, list):
        return None, "Неожиданный ответ GitHub API"
    if new_etag:  # сначала данные, потом ETag; ошибки записи кэша не критичны
        try:
            data_file.parent.mkdir(parents=True, exist_ok=True)
            data_file.write_text(text, encoding="utf-8")
            ETAG_CACHE.write_text(json.dumps({"etag": new_etag, "url": GITHUB_API}), encoding="utf-8")
        except OSError:
            pass
    return releases, None


def _pick_asset(rel, ac_ver):
    """Win-архив под нужную версию Archicad из релиза: {name, url, sha256} или None."""
    pat = re.compile(r"SomeStuff\.AC%d\.Win\..*\.zip$" % ac_ver)
    assets = [a for a in rel.get("assets") or []
              if pat.match(a.get("name", "")) and a.get("browser_download_url")]
    if not assets:
        return None
    a = max(assets, key=lambda x: x["name"])  # у одинаковых префиксов больший штамп — новее
    digest = a.get("digest") or ""
    sha = digest.split(":", 1)[1] if digest.lower().startswith("sha256:") else None
    if not sha:
        sha = parse_sha256_from_body(rel.get("body"), a["name"])
    return {"name": a["name"], "url": a["browser_download_url"], "sha256": sha}


def get_release_channel():
    """Тег последнего релиза. Возвращает (tag, None) или (None, текст_ошибки)."""
    tag, err = _release_tag_from_redirect()
    if tag and version_tuple(tag) is not None:
        return tag, None
    # Редирект не сработал либо /latest указывает не на версию (например,
    # test-latest не помечен как Pre-release) — берём первый версионный релиз из списка.
    releases, err2 = _get_releases()
    if releases is None:
        if tag:
            return None, "latest указывает на «%s» (не версия), а список релизов недоступен: %s" % (tag, err2)
        return None, err2 if err is None else "%s; %s" % (err, err2)
    for rel in releases:
        t = rel.get("tag_name") or ""
        if rel.get("draft") or rel.get("prerelease") or t == TEST_TAG:
            continue
        if version_tuple(t) is not None:
            return t, None
    return None, "В релизах нет тега, похожего на номер версии"


def get_test_channel(ac_ver):
    """Данные тестового релиза под нужную версию Archicad.

    Возвращает ({tag, asset_name, url, sha256, commit}, None) или (None, текст_ошибки)."""
    releases, err = _get_releases()
    if releases is None:
        return None, err
    for rel in releases:
        if rel.get("tag_name") != TEST_TAG:
            continue
        asset = _pick_asset(rel, ac_ver)
        if asset is None:
            return None, "В релизе %s нет сборки под AC%d (Windows)" % (TEST_TAG, ac_ver)
        return {"tag": TEST_TAG, "asset_name": asset["name"], "url": asset["url"],
                "sha256": asset["sha256"],
                "commit": parse_commit_from_release_body(rel.get("body"))}, None
    return None, "Релиз с тегом %s не найден" % TEST_TAG


def find_asset(remote, ac_ver):
    """Ссылка на архив в GitHub: (name, url, sha256, error)."""
    if remote.get("url"):
        return remote["asset_name"], remote["url"], remote.get("sha256"), None
    releases, err = _get_releases()
    if releases is None:
        return None, None, None, "GitHub API недоступен: %s" % err
    for rel in releases:
        if rel.get("tag_name") == remote.get("tag"):
            a = _pick_asset(rel, ac_ver)
            if a:
                return a["name"], a["url"], a["sha256"], None
            break
    return None, None, None, "Сборка под AC%d не найдена в релизе %s" % (ac_ver, remote.get("tag"))


# ---------------------------------------------------------------------------
# Резервный канал: сайт kuvbur.org
# ---------------------------------------------------------------------------

def parse_site_builds(html, page_url):
    """Ссылки на сборки со страницы сайта.

    Возвращает [{version: 'AC25'|'Scripts', platform, stamp, url, name}]."""
    builds, seen = [], set()
    for raw in SITE_BUILD_URL_RE.findall(html or ""):
        url = urllib.parse.urljoin(page_url, raw)
        if url in seen:
            continue
        seen.add(url)
        fname = urllib.parse.unquote(url.rsplit("/", 1)[-1])
        m = SITE_BUILD_NAME_RE.search(fname)
        if m:
            builds.append({"version": m.group(1), "platform": m.group(2),
                           "stamp": m.group(3), "url": url, "name": fname})
    return builds


def fetch_site_remote(channel, ac_ver):
    """Сборка на сайте под нужную версию Archicad (Windows).

    Возвращает remote-словарь (err=None) или {"err": текст[, "unconfigured": True]}."""
    page = SITE_BUILDS_PAGES.get(channel)
    if not page:
        return {"err": "резервный канал для этого канала не настроен", "unconfigured": True}
    html, _, status = _http_get(page, accept="text/html,*/*;q=0.8")
    if html is None:
        return {"err": str(status)}
    builds = [b for b in parse_site_builds(html, page)
              if b["version"] == "AC%d" % ac_ver and b["platform"] == "Win"]
    if not builds:
        return {"err": "на странице нет сборки AC%d для Windows" % ac_ver}
    b = max(builds, key=lambda x: x["stamp"])
    return {"err": None, "source": "site", "tag": TEST_TAG if channel == "Test" else None,
            "asset_name": b["name"], "url": b["url"], "sha256": None, "commit": None,
            "stamp": b["stamp"], "label": b["stamp"], "sub": "сайт kuvbur.org"}


# ---------------------------------------------------------------------------
# Последняя версия на канале
# ---------------------------------------------------------------------------

def fetch_remote(channel, ac_ver, log=None):
    """Данные о последней сборке канала: GitHub, при сбое — сайт.

    Возвращает словарь; при ошибке {"err": текст}."""
    if channel == "Test":
        res, err = get_test_channel(ac_ver)
        if res:
            stamp = parse_stamp_from_asset_name(res["asset_name"])
            if stamp:
                return {"err": None, "source": "github", "tag": res["tag"],
                        "asset_name": res["asset_name"], "url": res["url"],
                        "sha256": res["sha256"], "commit": res["commit"], "stamp": stamp,
                        "label": stamp,
                        "sub": ("коммит %s" % res["commit"]) if res["commit"] else ""}
            err = "в имени файла %s нет штампа даты" % res["asset_name"]
    else:
        tag, err = get_release_channel()
        if tag:
            return {"err": None, "source": "github", "tag": tag, "asset_name": None,
                    "url": None, "sha256": None, "commit": None, "stamp": None,
                    "label": tag, "sub": "релиз"}
    errors = ["GitHub: %s" % err]
    site = fetch_site_remote(channel, ac_ver)
    if not site.get("err"):
        if log:
            log("GitHub недоступен (%s) — используем резервный канал (сайт)" % err)
        return site
    if not site.get("unconfigured"):
        errors.append("сайт: %s" % site["err"])
    return {"err": "; ".join(errors)}


def remote_is_newer(channel, info, remote, installed_stamp=None):
    """True/False; None — версию на канале с установленной сравнить нельзя."""
    if channel == "Test":
        return is_test_newer(info.get("date"), info.get("commit"), remote.get("stamp"),
                             remote.get("commit"), installed_stamp)
    return is_newer(info.get("version"), remote.get("tag"))


def check_update(inst, channel, log=None):
    """Полная проверка для выбранной установки Archicad (без побочных эффектов).

    Возвращает словарь {state, message, info, remote, apx[, can_install, target_dir]};
    state: conflict | not_installed | error | uncomparable | uptodate | update.
    Для not_installed при известной папке установки и доступном канале
    выставляется can_install=True, а target_dir — куда ставить SomeStuff.apx."""
    log = log or (lambda msg: None)
    res = {"state": "error", "message": "", "info": None, "remote": None, "apx": None}
    addons = find_addons_dir(inst["install_root"])
    if addons:
        log("Папка аддонов: %s" % addons)
    apx, target, dupes = find_installed_addon_any(inst, addons)
    if dupes:
        for d in dupes:
            log("  найден: %s" % d)
        res.update(state="conflict", message="Найдено несколько файлов SomeStuff*.apx — оставьте один")
        return res
    if apx is None:
        if target is None:
            res.update(state="not_installed", message=(
                "SomeStuff не установлен, а папку аддонов в %s найти не удалось — "
                "установите аддон вручную" % inst["install_root"]))
            return res
        log("Папка установки: %s" % target)
        res["target_dir"] = target
        remote = fetch_remote(channel, inst["version"], log)
        res["remote"] = remote
        if remote.get("err"):
            res.update(state="not_installed", message=(
                "SomeStuff не установлен; не удалось получить версию канала: %s" % remote["err"]))
            return res
        if not remote.get("url"):
            name, url, sha, err = find_asset(remote, inst["version"])
            if err:
                res.update(state="error", message=err)
                return res
            remote.update(asset_name=name, url=url, sha256=sha)
        log("К установке: %s (%s)" % (remote["label"], remote["sub"] or remote["source"]))
        res.update(state="not_installed", can_install=True,
                   message="SomeStuff не установлен — можно установить %s" % remote["label"])
        return res

    res["apx"] = apx
    info = read_apx_version_info(apx)
    res["info"] = info
    log("Установлено: %s (%s)" % (apx, " ".join(
        x for x in (info["version"], info["date"], ("#" + info["commit"]) if info["commit"] else None) if x)
        or "версия не определена"))
    remote = fetch_remote(channel, inst["version"], log)
    res["remote"] = remote
    if remote.get("err"):
        res.update(state="error", message="Не удалось получить версию канала: %s" % remote["err"])
        return res
    log("На канале: %s (%s)" % (remote["label"], remote["sub"] or remote["source"]))
    installed_stamp = recorded_stamp(inst["version"], info) if channel == "Test" else None
    newer = remote_is_newer(channel, info, remote, installed_stamp)
    if newer is None:
        res.update(state="uncomparable", message=(
            "Не удалось сравнить версии: «%s» не похоже на номер версии. "
            "Проверьте, что релиз с тестовой сборкой помечен как Pre-release." % remote.get("tag")))
    elif newer:
        res.update(state="update", message="Доступно обновление")
    else:
        res.update(state="uptodate", message="Установлена актуальная версия")
    return res


# ---------------------------------------------------------------------------
# Запущенный Archicad
# ---------------------------------------------------------------------------

def get_archicad_processes(install_root=None):
    """PID запущенных ARCHICAD.exe (опционально — только из папки install_root)."""
    psapi = ctypes.WinDLL("psapi", use_last_error=True)
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    wt = ctypes.wintypes
    kernel32.OpenProcess.restype = wt.HANDLE
    kernel32.OpenProcess.argtypes = [wt.DWORD, wt.BOOL, wt.DWORD]
    kernel32.CloseHandle.argtypes = [wt.HANDLE]
    kernel32.QueryFullProcessImageNameW.argtypes = [wt.HANDLE, wt.DWORD, wt.LPWSTR, ctypes.POINTER(wt.DWORD)]
    PROCESS_QUERY_LIMITED_INFORMATION = 0x1000

    pids = (wt.DWORD * 4096)()
    returned = wt.DWORD()
    if not psapi.EnumProcesses(ctypes.byref(pids), ctypes.sizeof(pids), ctypes.byref(returned)):
        return []
    root = None
    if install_root:
        root = os.path.normcase(os.path.normpath(str(install_root))) + os.sep
    found = []
    for pid in pids[: returned.value // ctypes.sizeof(wt.DWORD)]:
        if not pid:
            continue
        handle = kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
        if not handle:
            continue
        try:
            buf = ctypes.create_unicode_buffer(1024)
            size = wt.DWORD(len(buf))
            if kernel32.QueryFullProcessImageNameW(handle, 0, buf, ctypes.byref(size)):
                path = os.path.normcase(os.path.normpath(buf.value))
                if os.path.basename(path) != "archicad.exe":
                    continue
                if root and not path.startswith(root):
                    continue
                found.append(pid)
        finally:
            kernel32.CloseHandle(handle)
    return found


# ---------------------------------------------------------------------------
# Права администратора
# ---------------------------------------------------------------------------

def is_admin():
    try:
        return bool(ctypes.windll.shell32.IsUserAnAdmin())
    except Exception:
        return False


def _dir_writable(path):
    """Можно ли создавать файлы в папке (os.access на Windows ненадёжен)."""
    try:
        fd, name = tempfile.mkstemp(prefix=".ss_write_", dir=str(path))
        os.close(fd)
        os.unlink(name)
        return True
    except OSError:
        return False


def relaunch_as_admin(extra_args):
    """Перезапускает программу с запросом UAC и аргументами extra_args.

    True — запрос принят, текущий процесс нужно завершить; False — отказ или сбой.
    Если администратор — другая учётная запись, HKCU у него свой (пути из Add-On Manager
    могут не найтись)."""
    try:
        if getattr(sys, "frozen", False):
            exe, params = sys.executable, list(extra_args)
        else:
            exe = sys.executable
            pyw = os.path.join(os.path.dirname(exe), "pythonw.exe")
            if os.path.basename(exe).lower() == "python.exe" and os.path.isfile(pyw):
                exe = pyw
            params = [os.path.abspath(sys.argv[0])] + list(extra_args)
        shell32 = ctypes.windll.shell32
        shell32.ShellExecuteW.restype = ctypes.c_void_p
        rc = shell32.ShellExecuteW(None, "runas", exe, subprocess.list2cmdline(params), None, 1)
        return (rc or 0) > 32
    except Exception:
        return False


# ---------------------------------------------------------------------------
# Скачивание и установка
# ---------------------------------------------------------------------------

def sha256_of_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def extract_apx_from_zip(zip_path, dest_dir):
    """Извлекает SomeStuff.apx из zip (защита от zip-slip: только конкретный член)."""
    with zipfile.ZipFile(zip_path, "r") as z:
        member_name = None
        for info in z.infolist():
            if Path(info.filename).name == ADDON_NAME:
                member_name = info.filename
                break
        if member_name is None:
            return None, "В архиве нет файла %s" % ADDON_NAME
        data = z.read(member_name)
    dest = Path(dest_dir) / ADDON_NAME
    dest.write_bytes(data)
    return dest, None


def download_file(url, dest, progress_cb=None, log_cb=None):
    """Скачивание с прогрессом и повторами при транзиентных сбоях.

    progress_cb(скачано_байт, всего_байт). После завершения сверяется
    размер с Content-Length и проверяется сигнатура zip: прокси или
    веб-фильтр может ответить собственной HTML-страницей.
    """
    req = urllib.request.Request(url, headers={"User-Agent": UA})

    def _download():
        with urllib.request.urlopen(req, timeout=60) as r, open(dest, "wb") as f:
            total = int(r.headers.get("Content-Length") or 0)
            done = 0
            while True:
                chunk = r.read(64 * 1024)
                if not chunk:
                    break
                f.write(chunk)
                done += len(chunk)
                if progress_cb:
                    progress_cb(done, total)
        # обрыв соединения может просто закрыть поток без исключения
        if total > 0 and done != total:
            raise ValueError("Скачивание оборвалось: получено %d из %d байт" % (done, total))
        with open(dest, "rb") as f:
            head = f.read(len(ZIP_SIGNATURE))
        if head != ZIP_SIGNATURE:
            raise ValueError(
                "Ответ не является zip-архивом (прокси или веб-фильтр?), первые байты: %r" % head)

    with_download_retries(_download, log_cb)


def resolve_download_candidates(channel, remote, ac_ver, log):
    """Источники скачивания по порядку: [(источник, имя, url, sha256)]. GitHub, затем сайт."""
    cands = []
    if remote.get("source") == "github":
        name, url, sha, err = find_asset(remote, ac_ver)
        if err:
            log("GitHub: %s" % err)
        else:
            cands.append(("GitHub", name, url, sha))
    if remote.get("source") == "site":
        cands.append(("сайт", remote["asset_name"], remote["url"], None))
    elif SITE_BUILDS_PAGES.get(channel):  # резерв на случай сбоя скачивания с GitHub
        site = fetch_site_remote(channel, ac_ver)
        if site.get("err"):
            log("Сайт: %s" % site["err"])
        elif remote.get("stamp") and site["stamp"] < remote["stamp"]:
            log("Сайт: сборка %s старее найденной на GitHub (%s) — пропускаем" % (site["stamp"], remote["stamp"]))
        else:
            cands.append(("сайт", site["asset_name"], site["url"], None))
    return cands


def do_update_flow(target, downloaded_zip, installed_stamp, log_cb=None, install_root=None, *, installing=False):
    """Ставит .apx без перезаписи либо обновляет с бэкапом и откатом.

    Возвращает (new_version, None) или (None, текст_ошибки)."""

    def log(msg):
        if log_cb:
            log_cb(msg)

    target = Path(target)
    addons_dir = target.parent
    if not _dir_writable(addons_dir):
        return None, "Нет прав на запись в %s — запустите программу от имени администратора" % addons_dir

    tmp_dir = Path(tempfile.mkdtemp(prefix="somestuff_update_"))
    try:
        log("Распаковка архива...")
        extracted, err = extract_apx_from_zip(downloaded_zip, tmp_dir)
        if err:
            return None, err
        with open(extracted, "rb") as f:
            if f.read(2) != b"MZ":
                return None, "Извлечённый файл не похож на исполняемый (нет сигнатуры MZ)"
        info = read_apx_version_info(extracted)
        if not info["version"]:
            log("Предупреждение: версия в новом файле не определена")

        stamp = re.sub(r'[\\/:*?"<>|]', "_", str(installed_stamp or "unknown"))
        fd, name = tempfile.mkstemp(dir=str(addons_dir), prefix=target.name + ".", suffix=".new")
        os.close(fd)
        new_file = Path(name)
        backup = target.with_name(target.name + "._old_version_" + stamp)

        def cleanup_new_file():
            try:
                if new_file.exists():
                    new_file.unlink()
            except OSError:
                pass

        log("Копирование рядом с целью: %s" % new_file.name)
        try:
            shutil.copy2(extracted, new_file)
        except OSError as exc:
            cleanup_new_file()
            return None, "Ошибка копирования в %s: %s" % (addons_dir, exc)

        # Загруженный .apx Windows переименовать позволяет, так что запущенный
        # Archicad по ошибке переименования не обнаружить: проверяем процессы заново.
        if install_root and get_archicad_processes(install_root):
            cleanup_new_file()
            return None, "Archicad запущен — закройте его и повторите операцию"

        if installing:
            # На Windows rename, в отличие от replace, не перезапишет появившийся файл.
            try:
                new_file.rename(target)
            except OSError as exc:
                cleanup_new_file()
                return None, "Не удалось установить %s: %s. Повторите проверку." % (target, exc)
            log("Файл установлен: %s" % target)
            return info["version"] or "?", None

        had_target = target.exists()
        try:
            if had_target:
                if backup.exists():
                    backup.unlink()
                log("Бэкап: %s -> %s" % (target.name, backup.name))
                target.rename(backup)
        except OSError as exc:
            cleanup_new_file()
            return None, "Не удалось переименовать %s (файл занят?): %s" % (target.name, exc)

        deadline = time.time() + 60
        last_exc = None
        while True:
            try:
                os.replace(new_file, target)
                last_exc = None
                break
            except OSError as exc:
                last_exc = exc
                if time.time() >= deadline:
                    break
                time.sleep(1)
        if last_exc is not None:
            if had_target:  # откат
                try:
                    backup.rename(target)
                    log("Откат: старый файл восстановлен")
                except OSError as exc2:
                    cleanup_new_file()
                    return None, ("Не удалось заменить файл (%s), а откат не удался (%s). "
                                  "Старая версия лежит в %s" % (last_exc, exc2, backup))
            cleanup_new_file()
            return None, "Не удалось заменить файл: %s" % last_exc
        log("Файл заменён: %s" % target)
        return info["version"] or "?", None
    finally:
        shutil.rmtree(tmp_dir, ignore_errors=True)


class UpdateCancelled(Exception):
    """Пользователь отменил обновление во время скачивания."""


def install_update(inst, channel, res, log, progress_cb=None, cancel_evt=None,
                   phase_cb=None, critical_evt=None):
    """Ожидание закрытия Archicad -> скачивание -> запись файла аддона.

    res — результат check_update (state == 'update' либо 'not_installed' с
    can_install для первичной установки).
    phase_cb(phase, badge_kind, badge_text, status) — для интерфейса.
    Возвращает (status, message, new_info); status: ok | cancelled | error."""
    phase = phase_cb or (lambda *a: None)
    apx, old, remote = res["apx"], res["info"], res["remote"]
    installing = apx is None
    if installing:
        target = Path(res["target_dir"]) / ADDON_NAME
        action = "Установка"
    else:
        target = Path(apx)
        action = "Обновление"
    cancelled = "Установка отменена" if installing else "Обновление отменено"
    root = inst["install_root"]

    if get_archicad_processes(root):
        log("Archicad запущен — ждём закрытия (до 5 минут)...")
        phase("wait", "warn", "Закройте Archicad — процесс продолжится автоматически",
              "Ожидание закрытия Archicad...")
        started = time.time()
        while get_archicad_processes(root):
            if cancel_evt is not None and cancel_evt.is_set():
                log("Отменено пользователем.")
                return "cancelled", cancelled, None
            if time.time() - started > 300:
                return "error", "Archicad не закрылся за 5 минут — %s" % cancelled.lower(), None
            time.sleep(1)
        log("Archicad закрыт.")

    phase("download", "info", "Скачивание сборки", "Подключение...")
    candidates = resolve_download_candidates(channel, remote, inst["version"], log)
    if not candidates:
        return "error", "Не найден источник для скачивания", None

    def _progress(done, total):
        if cancel_evt is not None and cancel_evt.is_set():
            raise UpdateCancelled()
        if progress_cb:
            progress_cb(done, total)

    work = Path(tempfile.mkdtemp(prefix="somestuff_dl_"))
    try:
        downloaded, used_name, last_err = None, None, None
        for source, name, url, sha in candidates:
            dest = work / "update.zip"
            log("Скачивание (%s): %s" % (source, url))
            try:
                download_file(url, dest, _progress, log)
                digest = sha256_of_file(dest)
                log("SHA-256: %s" % digest)
                if sha and digest.lower() != sha.lower():
                    raise ValueError("не совпала контрольная сумма (ожидалась %s)" % sha)
                downloaded, used_name = dest, name
                break
            except UpdateCancelled:
                log("Скачивание отменено пользователем.")
                return "cancelled", cancelled, None
            except Exception as exc:
                last_err = exc
                log("Источник «%s» не сработал: %s" % (source, exc))
        if downloaded is None:
            return "error", "Ошибка скачивания: %s" % last_err, None

        if installing:
            existing, folder, dupes = find_installed_addon_any(inst, find_addons_dir(root))
            if existing or dupes or folder != target.parent:
                return "error", "Состав аддонов или папка установки изменились. Повторите проверку.", None
        if cancel_evt is not None and cancel_evt.is_set():
            return "cancelled", cancelled, None
        phase("install", "info", "%s аддона" % action,
              "Запись файла аддона..." if installing else "Замена файла аддона...")
        if critical_evt is not None:
            critical_evt.set()
        try:
            new_version, err = do_update_flow(target, downloaded, (old or {}).get("version"), log, root, installing=installing)
        finally:
            if critical_evt is not None:
                critical_evt.clear()
        if err:
            return "error", err, None
        new_info = read_apx_version_info(target)
        record_install(inst["version"], channel, parse_stamp_from_asset_name(used_name), new_info)
        message = ("Установлено: %s" if installing else "Обновление установлено: %s")
        return "ok", message % (new_info["version"] or new_version), new_info
    finally:
        shutil.rmtree(work, ignore_errors=True)


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------

def _cli_progress(done, total):
    if total > 0 and sys.stdout is not None:
        sys.stdout.write("\r  %3d %%  (%.1f / %.1f МБ)" % (done * 100 // total, done / 1048576.0, total / 1048576.0))
        if done >= total:
            sys.stdout.write("\n")
        sys.stdout.flush()


def cli_main(args):
    """Консольный режим. Коды возврата: 0 — ок, 1 — Archicad не найден,
    2 — SomeStuff не найден/конфликт, 3 — ошибка проверки, 4 — ошибка установки."""
    installs = find_archicad_installs()
    if not installs:
        print("Archicad не найден в реестре.")
        return 1
    print("Найдено: " + ", ".join("AC%d (%s)" % (i["version"], i["lang"]) for i in installs))
    if args.ac:
        inst = next((i for i in installs if i["version"] == args.ac), None)
        if inst is None:
            print("Archicad %d не найден." % args.ac)
            return 1
    else:
        inst = installs[-1]
    channel = "Test" if args.channel == "test" else "Release"
    print("Archicad %d, канал: %s" % (inst["version"], "тестовый" if channel == "Test" else "релиз"))

    res = check_update(inst, channel, log=print)
    state = res["state"]
    if state == "conflict":
        print(res["message"])
        return 2
    if state in ("error", "uncomparable") or (res.get("remote") or {}).get("err"):
        print(res["message"])
        return 3
    if state == "not_installed":
        print(res["message"])
        if not res.get("can_install"):
            return 2
        if not args.install:
            print("Чтобы установить: --cli --install")
            return 2
        target_dir = res["target_dir"]
        print("Установка: %s -> %s" % (res["remote"]["label"], target_dir / ADDON_NAME))
        if not args.check_only and not _dir_writable(target_dir):
            print("Нет прав на запись в %s — запустите программу от имени администратора" % target_dir)
            return 4
    elif state == "uptodate" or args.install:
        print(res["message"] if state == "uptodate" else "SomeStuff уже установлен. Для обновления уберите --install.")
        return 0
    else:
        print("Доступно обновление: %s -> %s" % (res["info"]["version"] or "?", res["remote"]["label"]))
    if args.check_only:
        return 0
    try:
        status, message, _ = install_update(
            inst, channel, res, log=print, progress_cb=_cli_progress,
            phase_cb=lambda phase, kind, text, status="": print(text))
    except (OSError, zipfile.BadZipFile) as exc:
        print("Ошибка установки: %s" % exc)
        return 4
    except KeyboardInterrupt:
        print("\nПрервано.")
        return 4
    print(message)
    return 0 if status == "ok" else 4


def main():
    parser = argparse.ArgumentParser(description="Установка и обновление аддона SomeStuff для Archicad.")
    parser.add_argument("--cli", action="store_true", help="консольный режим")
    parser.add_argument("--channel", choices=("release", "test"), default="release",
                        help="канал обновления (по умолчанию release)")
    parser.add_argument("--ac", type=int, help="версия Archicad (по умолчанию самая новая)")
    parser.add_argument("--check-only", action="store_true", help="только проверить (с --cli)")
    parser.add_argument("--install", action="store_true",
                        help="установить SomeStuff, если он ещё не установлен (с --cli)")
    parser.add_argument("--auto-update", action="store_true",
                        help="GUI: после проверки сразу обновить (служебный, после запроса прав)")
    parser.add_argument("--auto-install", action="store_true",
                        help="GUI: после проверки сразу установить (служебный, после запроса прав)")
    parser.add_argument("--expected-target", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if not args.cli and (args.install or args.check_only):
        parser.error("--install и --check-only требуют --cli")
    if args.cli:
        sys.exit(cli_main(args))
    gui_main(args)


# ---------------------------------------------------------------------------
# GUI (tkinter)
# ---------------------------------------------------------------------------

FONT = "Segoe UI"
MONO = "Consolas"

# Палитры: светлая и тёмная (тема берётся из настроек Windows).
PALETTES = {
    "light": {
        "bg": "#f5f6f9", "card": "#ffffff", "border": "#e2e5ec",
        "text": "#1b1f2a", "muted": "#677084",
        "accent": "#2563eb", "accent_dark": "#1d4ed8", "accent_off": "#b9c7ea", "on_accent": "#ffffff",
        "seg_bg": "#eef0f5", "seg_hover": "#e3e7f0", "ghost_hover": "#eef1f6", "trough": "#e3e7ef",
        # вид плашки статуса: (фон, цвет текста и полосы)
        "badge": {
            "idle": ("#eef0f5", "#677084"),
            "info": ("#e0ebff", "#1d4ed8"),
            "ok": ("#dcfce7", "#15803d"),
            "warn": ("#fef3c7", "#b45309"),
            "err": ("#fee2e2", "#b91c1c"),
        },
    },
    "dark": {
        "bg": "#16181d", "card": "#1f2229", "border": "#2f333d",
        "text": "#e8eaf0", "muted": "#9aa1b2",
        "accent": "#3b82f6", "accent_dark": "#2563eb", "accent_off": "#2b3a5c", "on_accent": "#ffffff",
        "seg_bg": "#2a2e38", "seg_hover": "#343946", "ghost_hover": "#2a2e38", "trough": "#2f333d",
        "badge": {
            "idle": ("#262a33", "#9aa1b2"),
            "info": ("#172a52", "#93c5fd"),
            "ok": ("#0f2e1c", "#86efac"),
            "warn": ("#3a2a0a", "#fcd34d"),
            "err": ("#3f1414", "#fca5a5"),
        },
    },
}
# Значок дублирует цвет статуса: смысл не должен зависеть только от цвета.
BADGE_ICONS = {"idle": "•", "info": "↑", "ok": "✓", "warn": "!", "err": "✕"}

CHANNEL_HINTS = {
    "Release": "Стабильные версии. Рекомендуется для работы.",
    "Test": "Свежие сборки из разработки — возможны ошибки.",
}


def detect_theme():
    """'dark' или 'light' по настройке Windows (для проверки: SOMESTUFF_THEME=dark)."""
    forced = os.environ.get("SOMESTUFF_THEME", "").lower()
    if forced in PALETTES:
        return forced
    try:
        key = winreg.OpenKey(winreg.HKEY_CURRENT_USER,
                             r"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize")
        try:
            value, _ = winreg.QueryValueEx(key, "AppsUseLightTheme")
        finally:
            winreg.CloseKey(key)
        return "light" if value else "dark"
    except Exception:
        return "light"


def _version_big_sub(info, remote, channel):
    """Тексты блоков «Установлена» и «Доступна»: крупно — что сравниваем, мелко — детали.

    Релиз сравниваем по номерам версий, тест — по датам сборок."""
    def fmt_installed():
        if not info:
            return "—", ""
        ver, date, commit = info.get("version"), info.get("date"), info.get("commit")
        if channel == "Test":
            big = date or ver or "—"
            parts = [("v" + ver) if ver and date else None]
        else:
            big = ver or "—"
            parts = [date]
        parts.append(("#" + commit) if commit else None)
        return big, "  ·  ".join(p for p in parts if p)

    def fmt_remote():
        if not remote or remote.get("err"):
            return "—", ""
        src = "резерв: сайт" if remote.get("source") == "site" else "GitHub"
        if channel == "Test":
            stamp = remote.get("stamp") or ""
            big = stamp[:10] or remote.get("label") or "—"
            hhmm = "%s:%s" % (stamp[11:13], stamp[13:15]) if len(stamp) >= 15 else None
            parts = [hhmm, ("#" + remote["commit"]) if remote.get("commit") else None, src]
        else:
            big = (remote.get("tag") or remote.get("label") or "—").lstrip("vV")
            parts = [src]
        return big, "  ·  ".join(p for p in parts if p)

    return fmt_installed(), fmt_remote()


def _short_path(path, limit=58):
    """Путь с многоточием в середине, чтобы он помещался в одну строку."""
    path = str(path)
    if len(path) <= limit:
        return path
    return path[:12] + "…" + path[-(limit - 13):]


def gui_main(args=None):
    import queue
    import tkinter as tk
    from tkinter import messagebox, ttk

    class FlatProgress(tk.Canvas):
        """Тонкий индикатор: определённый (значение 0–100) и неопределённый режимы."""

        def __init__(self, parent, height, trough, fill, page_bg):
            tk.Canvas.__init__(self, parent, height=height, bg=page_bg, highlightthickness=0, bd=0)
            self._trough, self._fill, self._page_bg = trough, fill, page_bg
            self._mode, self._value, self._pos, self._job = None, 0, 0.0, None
            self._bar = self.create_rectangle(0, 0, 0, 0, width=0, fill=fill)
            self.bind("<Configure>", lambda e: self._draw())

        def _draw(self):
            w, h = self.winfo_width(), self.winfo_height()
            if self._mode is None:
                self.coords(self._bar, 0, 0, 0, 0)
            elif self._mode == "determinate":
                self.coords(self._bar, 0, 0, w * self._value / 100.0, h)
            else:
                seg = w * 0.3
                x0 = self._pos * (w + seg) - seg
                self.coords(self._bar, max(0, x0), 0, min(w, x0 + seg), h)

        def _tick(self):
            self._pos = (self._pos + 0.012) % 1.0
            self._draw()
            self._job = self.after(16, self._tick)

        def _stop_anim(self):
            if self._job is not None:
                self.after_cancel(self._job)
                self._job = None

        def hide(self):
            self._stop_anim()
            self._mode = None
            self.configure(bg=self._page_bg)
            self._draw()

        def determinate(self, value=0):
            self._stop_anim()
            self._mode, self._value = "determinate", max(0, min(100, value))
            self.configure(bg=self._trough)
            self._draw()

        def indeterminate(self):
            if self._mode == "indeterminate":
                return
            self._stop_anim()
            self._mode = "indeterminate"
            self.configure(bg=self._trough)
            self._tick()

    try:  # чёткий текст на мониторах с масштабом 125–150 %
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    except Exception:
        pass

    class UpdaterGUI:
        def __init__(self, root, args=None):
            self.root = root
            self.theme = detect_theme()
            self.pal = PALETTES[self.theme]
            self.installs = find_archicad_installs()
            self.q = queue.Queue()          # события из рабочих потоков → GUI
            self.cancel_evt = threading.Event()
            self.phase = "idle"             # idle | check | wait | download | install
            self.can_update = False
            self._last_pct = -1
            self.last_res = None            # результат последней проверки
            self.critical_evt = threading.Event()   # идёт замена файла — окно закрывать нельзя
            self.auto_update = bool(getattr(args, "auto_update", False))
            self.auto_install = bool(getattr(args, "auto_install", False))
            self.action = "update"          # update | install — что делает основная кнопка

            root.title("SomeStuff Updater")
            root.configure(bg=self.pal["bg"])
            root.minsize(self.px(560), 1)
            root.resizable(True, False)
            root.protocol("WM_DELETE_WINDOW", self._on_close)
            self._setup_style()
            self._build()
            self._apply_start_args(args)
            self._bind_keys()
            self._pump()
            self._center()
            root.after(0, self._apply_titlebar_theme)
            root.after(150, self.start_check)   # проверяем сразу при запуске

        def px(self, v):
            """Пиксели с учётом масштаба экрана."""
            return int(round(v * self.root.winfo_fpixels("1i") / 96.0))

        # ------------------------------------------------------------ стиль
        def _setup_style(self):
            P, px = self.pal, self.px
            s = ttk.Style(self.root)
            s.theme_use("clam")
            s.configure(".", background=P["bg"], foreground=P["text"], font=(FONT, 10))
            s.configure("TFrame", background=P["bg"])
            s.configure("TLabel", background=P["bg"])
            s.configure("Card.TFrame", background=P["card"])
            s.configure("Muted.TLabel", foreground=P["muted"])
            s.configure("Title.TLabel", font=(FONT, 17, "bold"))
            s.configure("Big.TLabel", font=(FONT, 20, "bold"), background=P["card"])
            s.configure("Arrow.TLabel", font=(FONT, 16), background=P["card"], foreground=P["muted"])
            s.configure("Cap.TLabel", font=(FONT, 8, "bold"), foreground=P["muted"], background=P["card"])
            s.configure("Small.TLabel", font=(FONT, 9), foreground=P["muted"], background=P["card"])
            s.configure("Status.TLabel", font=(FONT, 9), foreground=P["muted"], background=P["card"])

            s.configure("TCombobox", fieldbackground=P["card"], background=P["card"],
                        foreground=P["text"], bordercolor=P["border"], lightcolor=P["card"],
                        darkcolor=P["card"], arrowcolor=P["muted"], padding=px(6))
            s.map("TCombobox",
                  fieldbackground=[("readonly", P["card"]), ("disabled", P["bg"])],
                  foreground=[("disabled", P["muted"])],
                  bordercolor=[("focus", P["accent"])])
            self.root.option_add("*TCombobox*Listbox.font", (FONT, 10))
            self.root.option_add("*TCombobox*Listbox.background", P["card"])
            self.root.option_add("*TCombobox*Listbox.foreground", P["text"])
            self.root.option_add("*TCombobox*Listbox.selectBackground", P["accent"])
            self.root.option_add("*TCombobox*Listbox.selectForeground", P["on_accent"])

            # основная кнопка; кольцо фокуса остаётся видимым для работы с клавиатуры
            s.configure("Accent.TButton", background=P["accent"], foreground=P["on_accent"],
                        bordercolor=P["accent"], lightcolor=P["accent"], darkcolor=P["accent"],
                        focuscolor=P["on_accent"], focusthickness=1,
                        padding=(px(24), px(9)), font=(FONT, 10, "bold"))
            s.map("Accent.TButton",
                  background=[("disabled", P["accent_off"]), ("pressed", P["accent_dark"]),
                              ("active", P["accent_dark"])],
                  bordercolor=[("disabled", P["accent_off"]), ("active", P["accent_dark"])],
                  foreground=[("disabled", P["on_accent"])])
            s.configure("Ghost.TButton", background=P["card"], foreground=P["text"],
                        bordercolor=P["border"], lightcolor=P["card"], darkcolor=P["card"],
                        focuscolor=P["accent"], focusthickness=1, padding=(px(18), px(8)))
            s.map("Ghost.TButton", background=[("active", P["ghost_hover"])],
                  foreground=[("disabled", P["muted"])])
            # кнопка-ссылка: доступна с клавиатуры, при наведении подчёркивается
            s.configure("Link.TButton", background=P["bg"], foreground=P["accent"],
                        borderwidth=0, relief="flat", padding=(px(2), px(2)),
                        focuscolor=P["accent"], focusthickness=1, font=(FONT, 9))
            s.map("Link.TButton", background=[("active", P["bg"])],
                  foreground=[("disabled", P["muted"])],
                  font=[("active", (FONT, 9, "underline"))])

            # «сегментированный» переключатель канала
            s.configure("Seg.Toolbutton", background=P["seg_bg"], foreground=P["text"],
                        bordercolor=P["border"], lightcolor=P["seg_bg"], darkcolor=P["seg_bg"],
                        padding=(px(20), px(6)), focuscolor=P["accent"], focusthickness=1,
                        relief="flat")
            s.map("Seg.Toolbutton",
                  background=[("selected", P["accent"]), ("active", P["seg_hover"])],
                  foreground=[("selected", P["on_accent"]), ("disabled", P["muted"])])

            s.configure("Vertical.TScrollbar", background=P["seg_bg"], troughcolor=P["card"],
                        bordercolor=P["card"], arrowcolor=P["muted"], lightcolor=P["seg_bg"],
                        darkcolor=P["seg_bg"])

        def _card(self, parent):
            outer = tk.Frame(parent, bg=self.pal["border"])
            inner = ttk.Frame(outer, style="Card.TFrame", padding=(self.px(20), self.px(16)))
            inner.pack(fill="both", expand=True, padx=1, pady=1)
            return outer, inner

        # ---------------------------------------------------------- вёрстка
        def _build(self):
            P, px = self.pal, self.px
            main = ttk.Frame(self.root, padding=(px(24), px(22), px(24), px(18)))
            main.pack(fill="both", expand=True)

            # --- заголовок ---
            header = ttk.Frame(main)
            header.pack(fill="x")
            ttk.Label(header, text="SomeStuff Updater", style="Title.TLabel").pack(side="left")
            ttk.Button(header, text="Сайт ↗", style="Link.TButton",
                       command=lambda: webbrowser.open(SITE_URL)).pack(side="right")
            ttk.Label(main, text="Установка и обновление аддона SomeStuff для ARCHICAD",
                      style="Muted.TLabel").pack(anchor="w", pady=(0, px(16)))

            # --- карточка: куда ставим ---
            outer, card = self._card(main)
            outer.pack(fill="x")
            card.columnconfigure(1, weight=1)

            ttk.Label(card, text="ARCHICAD", style="Cap.TLabel").grid(
                row=0, column=0, sticky="w", padx=(0, px(20)))
            self.labels = ["Archicad %d  ·  %s" % (i["version"], i["lang"]) for i in self.installs]
            self.inst_var = tk.StringVar(value=self.labels[-1] if self.labels else "не найден")
            self.inst_box = ttk.Combobox(card, textvariable=self.inst_var, values=self.labels,
                                         state="readonly" if self.labels else "disabled")
            self.inst_box.grid(row=0, column=1, sticky="ew")
            self.inst_box.bind("<<ComboboxSelected>>", lambda e: self._on_changed())
            self.path_var = tk.StringVar()
            self.path_lbl = ttk.Label(card, textvariable=self.path_var, style="Small.TLabel", justify="left")
            self.path_lbl.grid(row=1, column=1, sticky="w", pady=(px(4), 0))
            card.bind("<Configure>", lambda e: self.path_lbl.configure(wraplength=max(120, e.width - px(120))))

            ttk.Label(card, text="КАНАЛ", style="Cap.TLabel").grid(
                row=2, column=0, sticky="w", pady=(px(16), 0), padx=(0, px(20)))
            seg = ttk.Frame(card, style="Card.TFrame")
            seg.grid(row=2, column=1, sticky="w", pady=(px(16), 0))
            self.channel_var = tk.StringVar(value="Release")
            self.seg_buttons = []
            for text, val in (("Релиз", "Release"), ("Тестовый", "Test")):
                b = ttk.Radiobutton(seg, text=text, value=val, variable=self.channel_var,
                                    style="Seg.Toolbutton", command=self._on_changed)
                b.pack(side="left")
                self.seg_buttons.append(b)
            self.hint_var = tk.StringVar(value=CHANNEL_HINTS["Release"])
            ttk.Label(card, textvariable=self.hint_var, style="Small.TLabel").grid(
                row=3, column=1, sticky="w", pady=(px(6), 0))

            # --- карточка: статус ---
            outer2, card2 = self._card(main)
            outer2.pack(fill="x", pady=(px(12), 0))
            card2.columnconfigure(0, weight=1, uniform="v")
            card2.columnconfigure(2, weight=1, uniform="v")

            self.inst_ver = tk.StringVar(value="—")
            self.inst_sub = tk.StringVar(value=" ")
            self.new_ver = tk.StringVar(value="—")
            self.new_sub = tk.StringVar(value=" ")
            self.arrow_var = tk.StringVar(value="→")
            for col, cap, v, sub in ((0, "УСТАНОВЛЕНА", self.inst_ver, self.inst_sub),
                                     (2, "ДОСТУПНА", self.new_ver, self.new_sub)):
                ttk.Label(card2, text=cap, style="Cap.TLabel").grid(row=0, column=col, sticky="w")
                ttk.Label(card2, textvariable=v, style="Big.TLabel").grid(
                    row=1, column=col, sticky="w", pady=(px(2), 0))
                ttk.Label(card2, textvariable=sub, style="Small.TLabel").grid(row=2, column=col, sticky="w")
            ttk.Label(card2, textvariable=self.arrow_var, style="Arrow.TLabel").grid(
                row=1, column=1, padx=px(14))

            # плашка статуса: цветная полоса + значок + текст с переносом строк
            self.banner = tk.Frame(card2)
            self.banner.grid(row=3, column=0, columnspan=3, sticky="ew", pady=(px(16), 0))
            self.banner_stripe = tk.Frame(self.banner, width=px(4))
            self.banner_stripe.pack(side="left", fill="y")
            self.banner_icon = tk.Label(self.banner, font=(FONT, 11, "bold"), width=2, anchor="n")
            self.banner_icon.pack(side="left", padx=(px(10), 0), pady=px(10), anchor="n")
            self.banner_text = tk.Label(self.banner, font=(FONT, 10), anchor="w", justify="left")
            self.banner_text.pack(side="left", fill="x", expand=True, padx=(px(4), px(12)), pady=px(10))
            self.banner.bind("<Configure>",
                             lambda e: self.banner_text.configure(wraplength=max(120, e.width - px(64))))
            self._set_badge("idle", "Проверка...")

            # место под индикатор и строку состояния занято всегда, поэтому окно не «прыгает»
            self.progress = FlatProgress(card2, px(6), P["trough"], P["accent"], P["card"])
            self.progress.grid(row=4, column=0, columnspan=3, sticky="ew", pady=(px(14), 0))
            self.status_var = tk.StringVar(value=" ")
            # width=1: длинный текст не должен расширять окно
            ttk.Label(card2, textvariable=self.status_var, style="Status.TLabel", width=1,
                      anchor="w").grid(row=5, column=0, columnspan=3, sticky="ew", pady=(px(8), 0))

            # --- кнопки (порядок создания = порядок Tab слева направо) ---
            btns = ttk.Frame(main)
            btns.pack(fill="x", pady=(px(16), 0))
            self.open_btn = ttk.Button(btns, text="Показать файл в папке", style="Link.TButton",
                                       command=self._open_folder)
            self.check_btn = ttk.Button(btns, text="Проверить снова", style="Ghost.TButton",
                                        command=self.start_check)
            self.update_btn = ttk.Button(btns, text="Обновить", style="Accent.TButton",
                                         command=self.on_action)
            self.update_btn.pack(side="right")
            self.check_btn.pack(side="right", padx=(0, px(8)))

            # --- подробности (журнал) ---
            self.details_open = False
            det_row = ttk.Frame(main)
            det_row.pack(fill="x", pady=(px(10), 0))
            self.toggle = ttk.Button(det_row, text="▸  Подробности", style="Link.TButton",
                                     command=self._toggle_details)
            self.toggle.pack(side="left")
            self.copy_btn = ttk.Button(det_row, text="Копировать журнал", style="Link.TButton",
                                       command=self._copy_log)
            self.log_frame = tk.Frame(main, bg=P["border"])
            self.log = tk.Text(self.log_frame, height=9, width=20, wrap="word", relief="flat",
                               font=(MONO, 9), bg=P["card"], fg=P["text"], padx=px(10), pady=px(8),
                               state="disabled", borderwidth=0, highlightthickness=0,
                               insertbackground=P["text"])
            sb = ttk.Scrollbar(self.log_frame, command=self.log.yview)
            self.log.configure(yscrollcommand=sb.set)
            sb.pack(side="right", fill="y", padx=(0, 1), pady=1)
            self.log.pack(side="left", fill="both", expand=True, padx=(1, 0), pady=1)
            self.log.tag_configure("err", foreground=P["badge"]["err"][1])
            self.log.tag_configure("ok", foreground=P["badge"]["ok"][1])
            self.log.tag_configure("warn", foreground=P["badge"]["warn"][1])
            self.log.tag_configure("dim", foreground=P["muted"])

            if self.installs:
                self._log("Найдено установок Archicad: %d" % len(self.installs), "dim")
                for i in self.installs:
                    self._log("  AC%d %s — %s" % (i["version"], i["lang"], i["install_root"]), "dim")
                self._on_install_selected()
            else:
                self._set_badge("err", "Archicad не найден. Установите его или проверьте, что он "
                                       "зарегистрирован в Windows.")
                self._log("Archicad в реестре не найден.", "err")
            self._set_phase("idle")

        def _bind_keys(self):
            r = self.root
            r.bind("<Return>", self._on_return)
            r.bind("<KP_Enter>", self._on_return)
            r.bind("<Escape>", self._on_escape)
            r.bind("<F5>", lambda e: self.start_check())
            r.bind("<Control-r>", lambda e: self.start_check())

        def _center(self):
            r = self.root
            r.update_idletasks()
            w, h = r.winfo_reqwidth(), r.winfo_reqheight()
            x = max(0, (r.winfo_screenwidth() - w) // 2)
            y = max(0, (r.winfo_screenheight() - h) // 3)
            r.geometry("+%d+%d" % (x, y))

        def _apply_titlebar_theme(self):
            """Тёмный заголовок окна в Windows 10/11 при тёмной теме."""
            try:
                hwnd = ctypes.windll.user32.GetParent(self.root.winfo_id())
                value = ctypes.c_int(1 if self.theme == "dark" else 0)
                for attr in (20, 19):   # DWMWA_USE_IMMERSIVE_DARK_MODE (новый и старый номер)
                    if ctypes.windll.dwmapi.DwmSetWindowAttribute(
                            hwnd, attr, ctypes.byref(value), ctypes.sizeof(value)) == 0:
                        break
            except Exception:
                pass

        # ---------------------------------------------------------- утилиты
        def _toggle_details(self, force=None):
            self.details_open = (not self.details_open) if force is None else force
            if self.details_open:
                self.toggle.configure(text="▾  Подробности")
                self.copy_btn.pack(side="right")
                self.log_frame.pack(fill="x", pady=(self.px(6), 0))
            else:
                self.toggle.configure(text="▸  Подробности")
                self.copy_btn.pack_forget()
                self.log_frame.pack_forget()
            self.root.geometry("")  # подогнать высоту окна под содержимое

        def _log(self, msg, tag=None):
            self.log.configure(state="normal")
            self.log.insert("end", time.strftime("%H:%M:%S  ") + msg + "\n", tag or ())
            self.log.see("end")
            self.log.configure(state="disabled")

        def _copy_log(self):
            text = self.log.get("1.0", "end").strip()
            self.root.clipboard_clear()
            self.root.clipboard_append(text)
            self.copy_btn.configure(text="Скопировано ✓")
            self.root.after(1500, lambda: self.copy_btn.configure(text="Копировать журнал"))

        def _open_folder(self):
            res = self.last_res or {}
            apx, target_dir = res.get("apx"), res.get("target_dir")
            try:
                if apx:
                    subprocess.Popen(["explorer", "/select,", str(apx)])
                elif target_dir:
                    subprocess.Popen(["explorer", str(target_dir)])
            except OSError as e:
                self._log("Не удалось открыть папку: %s" % e, "err")

        def _refresh_open_btn(self):
            res = self.last_res or {}
            if res.get("apx") or res.get("target_dir"):
                self.open_btn.configure(text="Показать файл в папке" if res.get("apx") else "Открыть папку установки")
                self.open_btn.pack(side="left")
            else:
                self.open_btn.pack_forget()

        def _set_badge(self, kind, text):
            bg, fg = self.pal["badge"][kind]
            self.banner.configure(bg=bg)
            self.banner_stripe.configure(bg=fg)
            self.banner_icon.configure(bg=bg, fg=fg, text=BADGE_ICONS[kind])
            self.banner_text.configure(bg=bg, fg=fg, text=text)

        def post(self, fn, *args):
            """Вызов функции в GUI-потоке из рабочего потока."""
            self.q.put(lambda: fn(*args))

        def log_t(self, msg, tag=None):
            self.post(self._log, msg, tag)

        def _pump(self):
            try:
                while True:
                    self.q.get_nowait()()
            except queue.Empty:
                pass
            except Exception as e:  # ошибка в обработчике не должна убить очередь
                self._log("Внутренняя ошибка интерфейса: %s" % e, "err")
            self.root.after(50, self._pump)

        def _selected_install(self):
            idx = self.inst_box.current()
            return self.installs[idx] if 0 <= idx < len(self.installs) else None

        def _on_install_selected(self):
            inst = self._selected_install()
            if inst is None and self.installs:
                self.inst_box.current(len(self.installs) - 1)
                inst = self._selected_install()
            self.path_var.set(inst["install_root"] if inst else "")

        def _on_changed(self):
            self.hint_var.set(CHANNEL_HINTS.get(self.channel_var.get(), ""))
            self._on_install_selected()
            self.start_check()

        def _set_phase(self, phase):
            self.phase = phase
            busy = phase != "idle"
            self.inst_box.configure(state="disabled" if busy or not self.installs else "readonly")
            for b in self.seg_buttons:
                b.configure(state="disabled" if busy else "normal")
            self.check_btn.configure(state="disabled" if busy or not self.installs else "normal")
            if phase in ("wait", "download"):       # эти этапы можно отменить
                self.update_btn.configure(text="Отмена", state="normal")
            else:
                self.update_btn.configure(
                    text="Установить" if self.action == "install" else "Обновить",
                    state="normal" if (self.can_update and not busy) else "disabled")
            if phase == "idle":
                self.progress.hide()
                self.status_var.set(self._idle_status())
            elif phase == "download":
                self.progress.determinate(0)
            else:
                self.progress.indeterminate()

        def _idle_status(self):
            res = self.last_res or {}
            if res.get("apx"):
                return "Файл: " + _short_path(res["apx"])
            if res.get("target_dir") and res.get("can_install"):
                return "Папка установки: " + _short_path(res["target_dir"])
            return " "

        def _render(self, info, remote, kind, text, can_update, note=""):
            (inst_big, inst_sub), (new_big, new_sub) = _version_big_sub(info, remote, self.channel_var.get())
            self.inst_ver.set(inst_big)
            self.inst_sub.set(inst_sub or " ")
            self.new_ver.set(new_big)
            self.new_sub.set(new_sub or " ")
            self.arrow_var.set("→" if (can_update or kind != "ok") else "=")
            self._set_badge(kind, text)
            self.can_update = can_update
            # без установленной версии кнопка означает первичную установку
            self.action = "install" if can_update and info is None else "update"
            self._set_phase("idle")
            self.status_var.set(note or self._idle_status())
            self._refresh_open_btn()
            if can_update:
                self.update_btn.focus_set()     # Enter сразу запускает действие
            if self.auto_update or self.auto_install:   # перезапуск с правами администратора
                expected = getattr(args, "expected_target", None)
                same_action = self.auto_install if self.action == "install" else self.auto_update
                self.auto_update = self.auto_install = False
                if (args is not None and can_update and same_action and expected and self.last_res
                        and self._selected_install()["version"] == args.ac
                        and self.channel_var.get().lower() == args.channel
                        and self._target(self.last_res) == Path(expected)):
                    self.on_action()

        def _fail(self, text, info=None, remote=None):
            self._render(info, remote, "err", text, False)
            self._log(text, "err")
            self._toggle_details(True)
            self.check_btn.focus_set()          # Enter повторяет проверку

        # ------------------------------------------------------ клавиатура
        def _on_return(self, event=None):
            w = self.root.focus_get()
            if isinstance(w, tk.Text):
                return
            if isinstance(w, ttk.Button) and str(w.cget("state")) != "disabled":
                w.invoke()
            elif str(self.update_btn.cget("state")) != "disabled":
                self.update_btn.invoke()

        def _on_escape(self, event=None):
            if self.phase in ("wait", "download"):
                self.on_action()            # то же, что «Отмена»
            elif self.phase == "idle":
                self._on_close()

        # --------------------------------------------------------- проверка
        def start_check(self):
            if self.phase != "idle":
                return
            inst = self._selected_install()
            if inst is None:
                return
            self.can_update = False
            self.last_res = None
            self._set_phase("check")
            self._set_badge("idle", "Проверяем...")
            self.status_var.set("Читаем установленную версию и запрашиваем канал обновлений")
            self._log("--- Проверка (%s) ---" % self.channel_var.get(), "dim")
            threading.Thread(target=self._check_worker, args=(inst, self.channel_var.get()),
                             daemon=True).start()

        def _check_worker(self, inst, channel):
            try:
                res = check_update(inst, channel, log=self.log_t)
                self.post(self._apply_check, res)
            except Exception as e:
                self.post(self._fail, "Ошибка проверки: %s" % e)

        def _apply_check(self, res):
            self.last_res = res
            state, info, remote, msg = res["state"], res["info"], res["remote"], res["message"]
            if state in ("conflict", "error"):
                self._fail(msg, info, remote)
            elif state == "not_installed":
                if res.get("can_install"):
                    self._render(None, remote, "info", msg, True)
                else:
                    self._render(None, None, "warn", msg, False)
                    self._log(msg, "warn")
            elif state == "uncomparable":
                self._render(info, remote, "warn", msg, False)
                self._log(msg, "warn")
            elif state == "update":
                self._render(info, remote, "info", msg, True)
            else:
                self._render(info, remote, "ok", msg, False)

        # ---------------------------------------------- установка/обновление
        def _target(self, res):
            """Файл, для которого подтверждено действие."""
            if not res:
                return None
            if res.get("can_install"):
                return res["target_dir"] / ADDON_NAME
            return res.get("apx")

        def on_action(self):
            if self.phase in ("wait", "download"):   # «Отмена»
                self.cancel_evt.set()
                self.update_btn.configure(text="Отмена…", state="disabled")
                return
            if self.phase != "idle" or not self.can_update:
                return
            inst = self._selected_install()
            if inst is None:
                return
            channel = self.channel_var.get()
            res = self.last_res
            target = self._target(res)
            if target is None:
                return
            action_dir = target.parent
            if not is_admin() and not _dir_writable(action_dir):
                self._log("Нет прав на запись в %s — запрашиваем права администратора" % action_dir, "warn")
                args = (["--auto-install"] if self.action == "install" else ["--auto-update"]) + [
                    "--ac", str(inst["version"]), "--expected-target", str(target),
                    "--channel", "test" if channel == "Test" else "release"]
                if relaunch_as_admin(args):
                    self.root.destroy()
                    return
                self._fail("Нет прав на запись в папку аддонов, а права администратора не получены. "
                           "Запустите программу от имени администратора.", (res or {}).get("info"),
                           (res or {}).get("remote"))
                return
            self.cancel_evt.clear()
            self._set_phase("install")
            self._set_badge("idle", "Подготовка...")
            self._log("--- Установка ---" if self.action == "install" else "--- Обновление ---", "dim")
            threading.Thread(target=self._update_worker, args=(inst, channel, self.action, target), daemon=True).start()

        def _phase(self, phase, badge_kind, badge_text, status=""):
            self._set_phase(phase)
            self._set_badge(badge_kind, badge_text)
            self.status_var.set(status or " ")

        def _on_progress(self, done, total):
            if total <= 0:
                self.status_var.set("Скачано %.1f МБ" % (done / 1048576.0))
                return
            pct = int(done * 100 / total)
            if pct == self._last_pct:
                return
            self._last_pct = pct
            self.progress.determinate(pct)
            self.status_var.set("%d %%  ·  %.1f / %.1f МБ" % (pct, done / 1048576.0, total / 1048576.0))

        def _update_worker(self, inst, channel, action, target):
            try:
                res = check_update(inst, channel, log=self.log_t)   # состояние могло измениться
                installing = res["state"] == "not_installed" and res.get("can_install")
                if (not (installing if action == "install" else res["state"] == "update")
                        or self._target(res) != target):
                    self.post(self._apply_check, res)
                    return
                self._last_pct = -1
                status, msg, new_info = install_update(
                    inst, channel, res, log=self.log_t,
                    progress_cb=lambda d, t: self.post(self._on_progress, d, t),
                    cancel_evt=self.cancel_evt,
                    phase_cb=lambda *a: self.post(self._phase, *a),
                    critical_evt=self.critical_evt)
                if status == "ok":
                    self.log_t(msg, "ok")
                    self.post(self._finished, target, new_info, res["remote"], msg)
                elif status == "cancelled":
                    self.post(self._render, res["info"], res["remote"], "idle", msg, True)
                else:
                    self.post(self._fail, msg, res["info"], res["remote"])
            except Exception as e:
                self.post(self._fail, "Ошибка: %s" % e)

        def _finished(self, target, info, remote, msg):
            self.last_res = dict(state="uptodate", apx=target, info=info, remote=remote, message=msg)
            self._render(info, remote, "ok", msg, False, "Теперь можно запускать Archicad.")

        # ---------------------------------------------------------- закрытие
        def _on_close(self):
            if self.critical_evt.is_set():
                messagebox.showinfo("SomeStuff Updater",
                                    "Идёт запись файла аддона. Дождитесь завершения.")
                return
            self.cancel_evt.set()
            self.root.destroy()

        def _apply_start_args(self, args):
            if args is None:
                return
            if getattr(args, "channel", None) == "test":
                self.channel_var.set("Test")
                self.hint_var.set(CHANNEL_HINTS["Test"])
            ac = getattr(args, "ac", None)
            if ac:
                for idx, i in enumerate(self.installs):
                    if i["version"] == ac:
                        self.inst_box.current(idx)
                        self._on_install_selected()
                        break

    root = tk.Tk()
    UpdaterGUI(root, args)
    root.mainloop()


if __name__ == "__main__":
    main()
