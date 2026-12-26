#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""somestuff_updater.py — установка и обновление аддона SomeStuff в Archicad.

Возможности:
  1. Выбор канала обновления (релиз / тестовые сборки). Проверка и обновление/установка
     предлагаются во ВСЕ найденные установки Archicad, в том числе когда одна версия
     стоит в нескольких папках (разные языки, диски, portable-копии).
  2. Поиск папки аддонов (известные имена, маркер xreadcfg.txt) и установленного
     SomeStuff (папка аддонов или реестр Add-On Manager).
  3. Чтение версии из .apx (PE VERSIONINFO + строка «версия дата #коммит»).
  4. Последняя версия на канале: GitHub, а если он недоступен — резервный
     канал на сайте kuvbur.org (пока только для тестового канала).
  5. Проверка запущенного Archicad, ожидание закрытия.
  6. Бэкап: старый .apx переименовывается в <имя>.apx._old_version_<версия>_<хэш коммита>
     (хэш — из строки версии внутри старого файла; если его нет — только версия).
  7. Замена файла с откатом при ошибке.
  8. Первичная установка: если SomeStuff в установке Archicad не найден,
     сборка канала ставится в папку аддонов (стандартную или «Actual Path»).
  9. Права администратора запрашиваются только когда в папку аддонов нельзя
     писать (GUI перезапускается через UAC и продолжает действие).
 10. Язык интерфейса: русский или английский. По умолчанию — язык интерфейса
     Windows (русский → ru, любой другой → en); можно задать ключом --lang или
     переменной SOMESTUFF_LANG. В GUI язык переключается списком в заголовке окна;
     выбор не запоминается: при следующем запуске снова язык системы.

Запуск:
    python somestuff_updater.py                      # GUI
    python somestuff_updater.py --cli                # консоль: обновить во всех найденных Archicad
    python somestuff_updater.py --cli --install      # ...и установить туда, где SomeStuff нет
    python somestuff_updater.py --cli --check-only   # только проверка
    python somestuff_updater.py --cli --channel test --ac 25 --ac 26   # только эти версии
    python somestuff_updater.py --lang en            # язык интерфейса: ru | en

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
import locale
import msvcrt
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

# Коды языковых версий Archicad: «ARCHICAD 25 RUS», ключи реестра «ARCHICAD 25.0.0 RUS R1».
KNOWN_LANG_CODES = ("INT", "RUS", "GER", "FRA", "ITA", "SPA", "POR", "BRA", "JPN", "KOR", "CHI",
                    "TUR", "POL", "CZE", "HUN", "FIN", "NOR", "SWE", "DAN", "DUT", "GRE", "UKR")

# Сетевые сбои, после которых повтор скачивания имеет смысл: обрыв или
# таймаут соединения. Отказ в соединении и неразрешение имени не повторяем:
# офлайн за секунды не пройдёт.
TRANSIENT_NETWORK_ERRORS = (TimeoutError, socket.timeout, ConnectionResetError,
                            ConnectionAbortedError, BrokenPipeError)
# Ожидания между повторами скачивания; последний элемент None = не повторять дальше.
DOWNLOAD_RETRY_WAITS = (5, 15, 30)
# Запросы метаданных: один быстрый повтор, чтобы резервный канал включался без долгого ожидания.
META_RETRY_WAITS = (2,)

# Пределы ожидания для всех внешних операций. Сокетный таймаут ограничивает только
# обмен данными: DNS, SMB-путь или прокси могут висеть без него, поэтому у каждой
# операции есть ещё и общий срок (см. with_deadline).
HTTP_TIMEOUT = 15            # сокетный таймаут одного запроса метаданных
HTTP_DEADLINE = 20           # запас к сокетному: запрос целиком, включая DNS
DOWNLOAD_TIMEOUT = 60        # сокетный таймаут чтения блока при скачивании
DOWNLOAD_LIMIT = 900         # всё скачивание одного архива (15 минут)
CHECK_LIMIT = 180            # проверка одной установки
CHECK_TOTAL_LIMIT = 900      # проверка всего списка установок
ADDONS_SCAN_LIMIT = 20       # поиск папки аддонов по маркер-файлу
STARTUP_SCAN_LIMIT = 15      # каждый источник списка установок при старте
WRITE_PROBE_LIMIT = 10       # проба записи в папку аддонов
ARCHICAD_WAIT_LIMIT = 300    # ожидание закрытия Archicad
REPLACE_RETRY_LIMIT = 60     # повторы замены файла аддона
ZIP_SIGNATURE = b"PK\x03\x04"  # первые байты настоящего zip-архива


# ---------------------------------------------------------------------------
# Поиск установленных Archicad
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



def _norm_path(path):
    """Путь в сравнимом виде (регистр и разделители Windows не важны)."""
    return os.path.normcase(os.path.normpath(str(path)))


def _archicad_version_from_name(name):
    """'ARCHICAD 25 RUS' / 'GRAPHISOFT ARCHICAD 26.0.0' -> 25 / 26; иначе None."""
    m = re.search(r"archicad\s+(\d+)", name or "", re.IGNORECASE)
    return int(m.group(1)) if m else None


def _lang_from_name(name):
    """Код языковой версии из имени ('ARCHICAD 25 RUS' -> 'RUS') или None."""
    upper = (name or "").upper()
    for code in KNOWN_LANG_CODES:
        # границы по буквам: «CHI» не должно находиться внутри слова ARCHICAD
        if re.search(r"(?<![A-Z])%s(?![A-Z])" % code, upper):
            return code
    return None


def install_label(inst):
    """'Archicad 25 · RUS' (язык показываем, только если он известен)."""
    if inst.get("lang"):
        return "Archicad %d · %s" % (inst["version"], inst["lang"])
    return "Archicad %d" % inst["version"]


def _add_install(installs, name, folder, trusted=False):
    """Добавляет установку Archicad в словарь installs (ключ — нормализованный путь).

    Одна версия может стоять в нескольких папках (разные языки, разные диски,
    portable-копии), поэтому установки различаются по ПАПКЕ, а не по номеру версии.
    trusted — запись из списка программ Windows: берём, даже если папку аддонов
    не нашли. Остальные источники (поиск по реестру и папкам) принимаются, только
    если в папке есть папка аддонов, — так отсеиваются посторонние каталоги.
    """
    version = _archicad_version_from_name(name)
    folder = str(folder or "").strip().strip('"').rstrip("\\/")
    if version is None or not folder or not os.path.isdir(folder):
        return  # пустая строка = текущая папка, искать там нельзя
    key = _norm_path(folder)
    if key in installs:
        return
    addons = find_addons_dir(folder)
    if addons is None and not trusted:
        return
    lang = _lang_from_name(name) or _lang_from_name(os.path.basename(folder))
    if lang is None and addons is not None:
        try:
            rel = os.path.relpath(str(addons), folder)
        except ValueError:
            rel = ""
        if re.search("[А-Яа-яЁё]", rel):  # «Расширения ARCHICAD\Дополнения»
            lang = "RUS"
    installs[key] = {"key": key, "version": version, "lang": lang,
                     "display_name": name, "install_root": folder}


def _collect_from_uninstall_registry(installs):
    """Список программ Windows (HKLM Uninstall): DisplayName + InstallLocation.

    Имена подключей там часто GUID, поэтому смотрим на DisplayName, а не на имя ключа.
    """
    base = r"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall"
    for view in (winreg.KEY_WOW64_64KEY, winreg.KEY_WOW64_32KEY):
        try:
            key = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, base, 0, winreg.KEY_READ | view)
        except OSError:
            continue
        try:
            count = winreg.QueryInfoKey(key)[0]
            for i in range(count):
                try:
                    sub_name = winreg.EnumKey(key, i)
                    with winreg.OpenKey(key, sub_name) as sub:
                        display = str(winreg.QueryValueEx(sub, "DisplayName")[0] or "")
                        if _archicad_version_from_name(display) is None:
                            continue
                        location = winreg.QueryValueEx(sub, "InstallLocation")[0]
                except OSError:
                    continue
                # «ARCHICAD 25 RUS» — сам Archicad; «Add-on для Archicad 25» и т.п. —
                # посторонние записи: им нужна папка аддонов, а не доверие.
                own = bool(re.match(r"\s*(graphisoft\s+)?archicad\b", display, re.IGNORECASE))
                _add_install(installs, display, location, trusted=own)
        finally:
            winreg.CloseKey(key)


def _walk_vendor_key(installs, key_path, view, depth):
    try:
        key = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, key_path, 0, winreg.KEY_READ | view)
    except OSError:
        return
    sub_names = []
    try:
        sub_count, value_count = winreg.QueryInfoKey(key)[0:2]
        for j in range(value_count):
            try:
                value = winreg.EnumValue(key, j)[1]
            except OSError:
                continue
            if not isinstance(value, str) or _archicad_version_from_name(value) is None:
                continue
            folder = value.strip('"')
            _add_install(installs, os.path.basename(os.path.normpath(folder)), folder)
        for j in range(sub_count):
            try:
                sub_names.append(winreg.EnumKey(key, j))
            except OSError:
                continue
    finally:
        winreg.CloseKey(key)
    if depth < 4:
        for name in sub_names:
            _walk_vendor_key(installs, key_path + "\\" + name, view, depth + 1)


def _collect_from_vendor_registry(installs, key_path):
    """Обход HKLM\\SOFTWARE\\GRAPHISOFT: любое строковое значение, указывающее на папку
    Archicad. Устройство этих ключей нигде не описано и менялось от версии к версии,
    поэтому структура не предполагается."""
    for view in (winreg.KEY_WOW64_64KEY, winreg.KEY_WOW64_32KEY):
        _walk_vendor_key(installs, key_path, view, 0)


def _collect_from_program_files(installs):
    """Папки вида Program Files\\GRAPHISOFT*\\ARCHICAD NN."""
    roots = []
    for var in ("ProgramW6432", "ProgramFiles", "ProgramFiles(x86)"):
        value = os.environ.get(var)
        if value and value not in roots and os.path.isdir(value):
            roots.append(value)
    for root in roots:
        try:
            vendors = os.listdir(root)
        except OSError:
            continue
        for vendor in vendors:
            vendor_path = os.path.join(root, vendor)
            if not vendor.lower().startswith("graphisoft") or not os.path.isdir(vendor_path):
                continue
            try:
                folders = os.listdir(vendor_path)
            except OSError:
                continue
            for name in folders:
                _add_install(installs, name, os.path.join(vendor_path, name))


def find_archicad_installs(log=None):
    """Все найденные установки Archicad: [{key, version, lang, display_name, install_root}].

    Источники — как у установщика Tapir: список программ Windows, ключи
    HKLM\\SOFTWARE\\GRAPHISOFT и папки Program Files\\GRAPHISOFT*. Повторы убираются
    по папке, а не по версии: одинаковые версии в разных папках — разные установки.
    Список отсортирован по версии, затем по пути. Каждый источник ограничен по
    времени: медленный диск или реестр не должен подвешивать запуск.
    """
    installs = {}
    sources = (
        (tr("установленные программы"), _collect_from_uninstall_registry),
        (tr("ключи GRAPHISOFT"), lambda into: _collect_from_vendor_registry(into, r"SOFTWARE\GRAPHISOFT")),
        (tr("ключи GRAPHISOFT SE"), lambda into: _collect_from_vendor_registry(into, r"SOFTWARE\GRAPHISOFT SE")),
        (tr("папки Program Files"), _collect_from_program_files),
    )
    for name, collect in sources:
        part = {}           # отдельный словарь: незавершённый источник не трогает общий
        try:
            with_deadline(lambda into=part, fn=collect: fn(into),
                          STARTUP_SCAN_LIMIT, tr("поиск установок: %s") % name)
        except OperationTimeout as exc:
            message = str(exc)
            (log or print)(message)
            continue
        installs.update(part)
    return sorted(installs.values(), key=lambda i: (i["version"], i["install_root"].lower()))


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
    def scan():
        found = []
        for d in dirs:
            if d.is_symlink():
                continue
            hit = _marker_folder(str(d))
            if hit is not None:
                found.append(hit)
        return found

    try:
        hits = with_deadline(scan, ADDONS_SCAN_LIMIT, tr("поиск папки аддонов в %s") % root)
    except OperationTimeout:
        return None
    best, best_depth = None, None
    for hit in hits:
        if best_depth is None or hit[1] < best_depth:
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


def _registry_addons(inst):
    """Ищет SomeStuff*.apx в реестре HKCU: Add-On Manager (Include + Actual Path).

    Ключи вида HKCU\\Software\\GRAPHISOFT\\ARCHICAD\\ARCHICAD <N>... <язык>...;
    Include — значения '#N.' = lan.flat:///URL-encoded/путь.apx;
    'Actual Path' под Add-On Manager — папка, назначенная пользователем в
    диспетчере аддонов (аддоны из неё тоже грузятся).
    Возвращает файлы SomeStuff и существующие папки Actual Path.
    Если у установки известен язык, ключи другой языковой версии той же версии Archicad
    пропускаются (у «ARCHICAD 25 RUS» и «ARCHICAD 25 INT» разные настройки).
    """
    name_pat = re.compile(r"^ARCHICAD\s+%d(\D|$)" % inst["version"], re.IGNORECASE)
    lang = inst.get("lang")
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
            key_lang = _lang_from_name(subkey_name)
            if lang and key_lang and key_lang != lang:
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


def find_installed_addon_any(inst, addons_dir):
    """Один файл, папка назначения и конфликты по обоим источникам."""
    apx, dupes = find_installed_addon(addons_dir)
    registered, folders = _registry_addons(inst)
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


def _state_key(apx):
    """Ключ записи состояния — файл аддона: у двух установок одной версии свои записи."""
    return "apx:" + _norm_path(apx)


def recorded_stamp(apx, info):
    """Штамп последней установки через апдейтер, если он относится к установленному файлу."""
    rec = load_state().get(_state_key(apx))
    if not isinstance(rec, dict):
        return None
    stamp = rec.get("stamp") or ""
    if not info.get("date") or stamp[:10] != info["date"][:10]:
        return None
    if rec.get("commit") and info.get("commit") and not _same_commit(rec["commit"], info["commit"]):
        return None
    return stamp


def record_install(target, channel, stamp, new_info):
    """Запоминает штамп реально установленной сборки (имя архива, из которого ставили)."""
    state = load_state()
    key = _state_key(target)
    if channel == "Test" and stamp:
        state[key] = {"stamp": stamp, "commit": (new_info or {}).get("commit")}
    else:
        state.pop(key, None)
    save_state(state)


# ---------------------------------------------------------------------------
# Язык интерфейса
# ---------------------------------------------------------------------------

LANGUAGES = (("ru", "Русский"), ("en", "English"))
DEFAULT_LANG = "en"         # язык по умолчанию, если язык системы не русский
LANG_RUSSIAN = 0x19         # основной идентификатор русского языка в Windows (LANGID & 0x3FF)
_lang = DEFAULT_LANG


def tr(text):
    """Строка интерфейса на текущем языке. Ключ — русский исходный текст;
    если перевода нет, остаётся русский."""
    if _lang == "ru":
        return text
    return _EN.get(text, text)


def get_language():
    return _lang


def system_language():
    """'ru', если язык интерфейса Windows русский; иначе 'en'."""
    try:
        langid = ctypes.windll.kernel32.GetUserDefaultUILanguage()
        return "ru" if (langid & 0x3FF) == LANG_RUSSIAN else DEFAULT_LANG
    except Exception:
        pass
    try:  # запасной путь: локаль процесса
        name = (locale.getlocale()[0] or "").lower()
        return "ru" if name.startswith(("ru", "russian")) else DEFAULT_LANG
    except Exception:
        return DEFAULT_LANG


def init_language(cli_value=None):
    """Выбирает язык: --lang → SOMESTUFF_LANG → язык системы."""
    global _lang
    codes = [code for code, _ in LANGUAGES]
    for value in (cli_value, os.environ.get("SOMESTUFF_LANG")):
        value = str(value or "").strip().lower()
        if value in codes:
            _lang = value
            return _lang
    _lang = system_language()
    return _lang


def set_language(code):
    """Переключает язык на время работы программы (не сохраняется)."""
    global _lang
    if code in [c for c, _ in LANGUAGES]:
        _lang = code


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


class OperationTimeout(TimeoutError):
    """Операция не уложилась в отведённый срок.

    Наследник TimeoutError: для сетевых вызовов считается транзиентным сбоем
    и повторяется по общим правилам."""


class DownloadLimitExceeded(Exception):
    """Скачивание превысило общий срок: повторять тот же источник бессмысленно."""


def with_deadline(func, seconds, what):
    """Выполняет func() не дольше seconds, иначе OperationTimeout.

    Нужен там, где сокетного таймаута недостаточно: разрешение имени (DNS),
    сетевой путь SMB или зависший прокси не реагируют на него вовсе. Поток-исполнитель
    демон, поэтому зависший вызов не держит выход из программы."""
    result = {}

    def run():
        try:
            result["value"] = func()
        except BaseException as exc:   # пробрасываем как есть в вызывающий поток
            result["error"] = exc

    thread = threading.Thread(target=run, daemon=True)
    thread.start()
    thread.join(seconds)
    if thread.is_alive():
        raise OperationTimeout(tr("Операция «%s» не ответила за %d с") % (what, seconds))
    if "error" in result:
        raise result["error"]
    return result.get("value")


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
            report(tr("Сбой запроса (%s), повтор через %d с...") % (exc, wait))
            time.sleep(wait)


def _http_get(url, timeout=HTTP_TIMEOUT, etag=None, accept="application/json", waits=META_RETRY_WAITS):
    """HTTP GET с User-Agent.

    Возвращает (text, etag, status) при успехе, (None, etag, 304) при 304
    и (None, None, текст_ошибки) при сбое.
    """
    headers = {"User-Agent": UA, "Accept": accept}
    if etag:
        headers["If-None-Match"] = etag
    req = urllib.request.Request(url, headers=headers)

    def _fetch():
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            raw = resp.read()
            charset = resp.headers.get_content_charset() or "utf-8"
            return raw.decode(charset, "replace"), resp.headers.get("ETag"), resp.status

    def _read():   # срок на запрос целиком: DNS и зависший прокси сокетным таймаутом не ловятся
        return with_deadline(_fetch, max(HTTP_DEADLINE, timeout + 5), tr("запрос %s") % url)

    try:
        return with_download_retries(_read, waits=waits)
    except urllib.error.HTTPError as e:
        if e.code == 304:
            return None, etag, 304
        if e.code in (403, 429) and e.headers.get("X-RateLimit-Remaining") == "0":
            return None, None, tr("HTTP %d: исчерпан лимит запросов GitHub API, попробуйте позже") % e.code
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
            opener.open(req, timeout=HTTP_TIMEOUT)
        except urllib.error.HTTPError as e:
            if e.code in (301, 302, 303, 307, 308):
                return e.headers.get("Location", "")
            raise
        return ""

    try:
        location = with_download_retries(
            lambda: with_deadline(_probe, HTTP_DEADLINE, tr("запрос %s") % GITHUB_LATEST_REDIRECT),
            waits=META_RETRY_WAITS)
    except urllib.error.HTTPError as e:
        return None, "HTTP %d" % e.code
    except Exception as exc:
        return None, str(exc)
    m = re.search(r"/tag/([^/?#]+)", location or "")
    if not m:
        return None, tr("Не удалось определить тег последнего релиза")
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
        return None, tr("Не удалось разобрать ответ GitHub API: %s") % exc
    if not isinstance(releases, list):
        return None, tr("Неожиданный ответ GitHub API")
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
            return None, tr("latest указывает на «%s» (не версия), а список релизов недоступен: %s") % (tag, err2)
        return None, err2 if err is None else "%s; %s" % (err, err2)
    for rel in releases:
        t = rel.get("tag_name") or ""
        if rel.get("draft") or rel.get("prerelease") or t == TEST_TAG:
            continue
        if version_tuple(t) is not None:
            return t, None
    return None, tr("В релизах нет тега, похожего на номер версии")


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
            return None, tr("В релизе %s нет сборки под AC%d (Windows)") % (TEST_TAG, ac_ver)
        return {"tag": TEST_TAG, "asset_name": asset["name"], "url": asset["url"],
                "sha256": asset["sha256"],
                "commit": parse_commit_from_release_body(rel.get("body"))}, None
    return None, tr("Релиз с тегом %s не найден") % TEST_TAG


def find_asset(remote, ac_ver):
    """Ссылка на архив в GitHub: (name, url, sha256, error)."""
    if remote.get("url"):
        return remote["asset_name"], remote["url"], remote.get("sha256"), None
    releases, err = _get_releases()
    if releases is None:
        return None, None, None, tr("GitHub API недоступен: %s") % err
    for rel in releases:
        if rel.get("tag_name") == remote.get("tag"):
            a = _pick_asset(rel, ac_ver)
            if a:
                return a["name"], a["url"], a["sha256"], None
            break
    return None, None, None, tr("Сборка под AC%d не найдена в релизе %s") % (ac_ver, remote.get("tag"))


# ---------------------------------------------------------------------------
# Резервный канал: сайт kuvbur.org
# ---------------------------------------------------------------------------

def parse_site_builds(html, page_url):
    """Ссылки на сборки со страницы сайта.

    Возвращает [{version: 'AC25'|'Scripts', platform, stamp, url, name, commit}]."""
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
    # Коммит указан на странице один раз и относится только к самым свежим файлам:
    # архивы от прошлых сборок остаются без него.
    text = re.sub(r"<[^>]+>", "", html or "").replace("&nbsp;", " ")
    m = re.search(r"Коммит сборки:\s*#?([0-9a-fA-F]{7,40})", text)
    newest = max((b["stamp"] for b in builds), default=None)
    for b in builds:
        b["commit"] = m.group(1) if m and b["stamp"] == newest else None
    return builds


def fetch_site_remote(channel, ac_ver):
    """Сборка на сайте под нужную версию Archicad (Windows).

    Возвращает remote-словарь (err=None) или {"err": текст[, "unconfigured": True]}."""
    page = SITE_BUILDS_PAGES.get(channel)
    if not page:
        return {"err": tr("резервный канал для этого канала не настроен"), "unconfigured": True}
    html, _, status = _http_get(page, accept="text/html,*/*;q=0.8")
    if html is None:
        return {"err": str(status)}
    builds = [b for b in parse_site_builds(html, page)
              if b["version"] == "AC%d" % ac_ver and b["platform"] == "Win"]
    if not builds:
        return {"err": tr("на странице нет сборки AC%d для Windows") % ac_ver}
    b = max(builds, key=lambda x: x["stamp"])
    return {"err": None, "source": "site", "tag": TEST_TAG if channel == "Test" else None,
            "asset_name": b["name"], "url": b["url"], "sha256": None, "commit": b["commit"],
            "stamp": b["stamp"], "label": b["stamp"], "sub": tr("сайт kuvbur.org")}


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
                        "sub": (tr("коммит %s") % res["commit"]) if res["commit"] else ""}
            err = tr("в имени файла %s нет штампа даты") % res["asset_name"]
    else:
        tag, err = get_release_channel()
        if tag:
            return {"err": None, "source": "github", "tag": tag, "asset_name": None,
                    "url": None, "sha256": None, "commit": None, "stamp": None,
                    "label": tag, "sub": tr("релиз")}
    errors = ["GitHub: %s" % err]
    site = fetch_site_remote(channel, ac_ver)
    if not site.get("err"):
        if log:
            log(tr("GitHub недоступен (%s) — используем резервный канал (сайт)") % err)
        return site
    if not site.get("unconfigured"):
        errors.append(tr("сайт: %s") % site["err"])
    return {"err": "; ".join(errors)}


def remote_is_newer(channel, info, remote, installed_stamp=None):
    """True/False; None — версию на канале с установленной сравнить нельзя."""
    if channel == "Test":
        return is_test_newer(info.get("date"), info.get("commit"), remote.get("stamp"),
                             remote.get("commit"), installed_stamp)
    return is_newer(info.get("version"), remote.get("tag"))


def check_update(inst, channel, log=None, remote_cache=None):
    """Полная проверка для выбранной установки Archicad (без побочных эффектов).

    Возвращает словарь {state, message, info, remote, apx, target[, can_install, target_dir]};
    state: conflict | not_installed | error | uncomparable | uptodate | update.
    target — файл, который будет записан (для update — установленный .apx).
    Для not_installed при известной папке установки и доступном канале
    выставляется can_install=True, а target_dir — куда ставить SomeStuff.apx.
    remote_cache — общий словарь на одну проверку: версию канала для одной и той же
    версии Archicad не запрашиваем повторно у каждой установки.
    """
    log = log or (lambda msg: None)
    res = {"state": "error", "message": "", "info": None, "remote": None, "apx": None, "target": None}

    def get_remote():
        if remote_cache is None:
            return fetch_remote(channel, inst["version"], log)
        cache_key = (channel, inst["version"])
        if cache_key not in remote_cache:
            remote_cache[cache_key] = fetch_remote(channel, inst["version"], log)
        return dict(remote_cache[cache_key])  # копия: ниже словарь дополняется

    addons = find_addons_dir(inst["install_root"])
    if addons:
        log(tr("Папка аддонов: %s") % addons)
    apx, target, dupes = find_installed_addon_any(inst, addons)
    if dupes:
        for d in dupes:
            log(tr("  найден: %s") % d)
        res.update(state="conflict", message=tr("Найдено несколько файлов SomeStuff*.apx — оставьте один"))
        return res
    if apx is None:
        if target is None:
            res.update(state="not_installed", message=(
                tr("SomeStuff не установлен, а папку аддонов в %s найти не удалось — "
                "установите аддон вручную") % inst["install_root"]))
            return res
        log(tr("Папка установки: %s") % target)
        res["target_dir"] = target
        remote = get_remote()
        res["remote"] = remote
        if remote.get("err"):
            res.update(state="not_installed", message=(
                tr("SomeStuff не установлен; не удалось получить версию канала: %s") % remote["err"]))
            return res
        if not remote.get("url"):
            name, url, sha, err = find_asset(remote, inst["version"])
            if err:
                res.update(state="error", message=err)
                return res
            remote.update(asset_name=name, url=url, sha256=sha)
        log(tr("К установке: %s (%s)") % (remote["label"], remote["sub"] or remote["source"]))
        res.update(state="not_installed", can_install=True, target=Path(target) / ADDON_NAME,
                   message=tr("SomeStuff не установлен — можно установить %s") % remote["label"])
        return res

    res["apx"] = apx
    res["target"] = Path(apx)
    info = read_apx_version_info(apx)
    res["info"] = info
    log(tr("Установлено: %s (%s)") % (apx, " ".join(
        x for x in (info["version"], info["date"], ("#" + info["commit"]) if info["commit"] else None) if x)
        or tr("версия не определена")))
    remote = get_remote()
    res["remote"] = remote
    if remote.get("err"):
        res.update(state="error", message=tr("Не удалось получить версию канала: %s") % remote["err"])
        return res
    log(tr("На канале: %s (%s)") % (remote["label"], remote["sub"] or remote["source"]))
    installed_stamp = recorded_stamp(apx, info) if channel == "Test" else None
    newer = remote_is_newer(channel, info, remote, installed_stamp)
    if newer is None:
        res.update(state="uncomparable", message=(
            tr("Не удалось сравнить версии: «%s» не похоже на номер версии. "
            "Проверьте, что релиз с тестовой сборкой помечен как Pre-release.") % remote.get("tag")))
    elif newer:
        res.update(state="update", message=tr("Доступно обновление"))
    else:
        res.update(state="uptodate", message=tr("Установлена актуальная версия"))
    return res


def check_update_timed(inst, channel, log=None, remote_cache=None, limit=CHECK_LIMIT) -> dict:
    """check_update с общим сроком: сетевая или дисковая заминка не подвесит проверку.

    По истечении срока возвращается понятная ошибка вместо ожидания."""
    log = log or (lambda msg: None)
    # копия кэша: брошенный по таймауту поток не должен менять общий словарь
    cache = dict(remote_cache) if remote_cache is not None else None
    try:
        result = with_deadline(lambda: check_update(inst, channel, log=log, remote_cache=cache),
                               limit, tr("проверка %s") % install_label(inst))
    except OperationTimeout as exc:
        log(str(exc))
        return {"state": "error", "message": str(exc), "info": None, "remote": None,
                "apx": None, "target": None}
    if remote_cache is not None and cache is not None:
        remote_cache.update(cache)      # сливаем только завершённый вызов
    return result


def result_action(res):
    """'update' | 'install' | None — что можно сделать по результату check_update."""
    if not res:
        return None
    if res["state"] == "update":
        return "update"
    if res["state"] == "not_installed" and res.get("can_install"):
        return "install"
    return None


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
    """Можно ли создавать файлы в папке (os.access на Windows ненадёжен).

    Проба ограничена по времени: на сетевом (SMB) пути она может висеть
    минутами, а вызывается в том числе из интерфейса."""
    def probe():
        fd, name = tempfile.mkstemp(prefix=".ss_write_", dir=str(path))
        os.close(fd)
        os.unlink(name)
        return True

    try:
        return with_deadline(probe, WRITE_PROBE_LIMIT, tr("проба записи в %s") % path)
    except (OSError, OperationTimeout):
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
            return None, tr("В архиве нет файла %s") % ADDON_NAME
        data = z.read(member_name)
    dest = Path(dest_dir) / ADDON_NAME
    dest.write_bytes(data)
    return dest, None


def download_file(url, dest, progress_cb=None, log_cb=None):
    """Скачивание с прогрессом и повторами при транзиентных сбоях.

    progress_cb(скачано_байт, всего_байт). После завершения сверяется
    размер с Content-Length и проверяется сигнатура zip: прокси или
    веб-фильтр может ответить собственной HTML-страницей.
    Общий срок DOWNLOAD_LIMIT страхует от сервера, который отдаёт данные
    «тонкой струёй»: сокетный таймаут на такой поток не срабатывает.
    """
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    started = time.time()

    def _download():
        with urllib.request.urlopen(req, timeout=DOWNLOAD_TIMEOUT) as r, open(dest, "wb") as f:
            total = int(r.headers.get("Content-Length") or 0)
            done = 0
            while True:
                if time.time() - started > DOWNLOAD_LIMIT:
                    raise DownloadLimitExceeded(
                        tr("Скачивание идёт дольше %d мин — прервано") % (DOWNLOAD_LIMIT // 60))
                chunk = r.read(64 * 1024)
                if not chunk:
                    break
                f.write(chunk)
                done += len(chunk)
                if progress_cb:
                    progress_cb(done, total)
        # обрыв соединения может просто закрыть поток без исключения
        if total > 0 and done != total:
            raise ValueError(tr("Скачивание оборвалось: получено %d из %d байт") % (done, total))
        with open(dest, "rb") as f:
            head = f.read(len(ZIP_SIGNATURE))
        if head != ZIP_SIGNATURE:
            raise ValueError(
                tr("Ответ не является zip-архивом (прокси или веб-фильтр?), первые байты: %r") % head)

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
        cands.append((tr("сайт"), remote["asset_name"], remote["url"], None))
    elif SITE_BUILDS_PAGES.get(channel):  # резерв на случай сбоя скачивания с GitHub
        site = fetch_site_remote(channel, ac_ver)
        if site.get("err"):
            log(tr("Сайт: %s") % site["err"])
        elif remote.get("stamp") and site["stamp"] < remote["stamp"]:
            log(tr("Сайт: сборка %s старее найденной на GitHub (%s) — пропускаем") % (site["stamp"], remote["stamp"]))
        else:
            cands.append((tr("сайт"), site["asset_name"], site["url"], None))
    return cands


def backup_tag(info):
    """Метка старой сборки для имени бэкапа: «версия_хэш коммита» (например 2.01_c46bf76).

    Версия в тестовых сборках одна и та же много дней подряд, поэтому хэш коммита
    отличает бэкапы друг от друга. Нет хэша (старые релизы) — только версия."""
    info = info or {}
    parts = [info.get("version") or "unknown"]
    if info.get("commit"):
        parts.append(info["commit"][:7])
    return re.sub(r'[\\/:*?"<>|\s]', "_", "_".join(parts))


def do_update_flow(target, downloaded_zip, old_info, log_cb=None, install_root=None, *, installing=False):
    """Ставит .apx без перезаписи либо обновляет с бэкапом и откатом.

    Возвращает (new_version, None) или (None, текст_ошибки)."""

    def log(msg):
        if log_cb:
            log_cb(msg)

    target = Path(target)
    addons_dir = target.parent
    if not _dir_writable(addons_dir):
        return None, tr("Нет прав на запись в %s — запустите программу от имени администратора") % addons_dir

    tmp_dir = Path(tempfile.mkdtemp(prefix="somestuff_update_"))
    try:
        log(tr("Распаковка архива..."))
        extracted, err = extract_apx_from_zip(downloaded_zip, tmp_dir)
        if err:
            return None, err
        with open(extracted, "rb") as f:
            if f.read(2) != b"MZ":
                return None, tr("Извлечённый файл не похож на исполняемый (нет сигнатуры MZ)")
        info = read_apx_version_info(extracted)
        if not info["version"]:
            log(tr("Предупреждение: версия в новом файле не определена"))

        fd, name = tempfile.mkstemp(dir=str(addons_dir), prefix=target.name + ".", suffix=".new")
        os.close(fd)
        new_file = Path(name)
        backup = target.with_name(target.name + "._old_version_" + backup_tag(old_info))

        def cleanup_new_file():
            try:
                if new_file.exists():
                    new_file.unlink()
            except OSError:
                pass

        log(tr("Копирование рядом с целью: %s") % new_file.name)
        try:
            shutil.copy2(extracted, new_file)
        except OSError as exc:
            cleanup_new_file()
            return None, tr("Ошибка копирования в %s: %s") % (addons_dir, exc)

        # Загруженный .apx Windows переименовать позволяет, так что запущенный
        # Archicad по ошибке переименования не обнаружить: проверяем процессы заново.
        if install_root and get_archicad_processes(install_root):
            cleanup_new_file()
            return None, tr("Archicad запущен — закройте его и повторите операцию")

        if installing:
            # На Windows rename, в отличие от replace, не перезапишет появившийся файл.
            try:
                new_file.rename(target)
            except OSError as exc:
                cleanup_new_file()
                return None, tr("Не удалось установить %s: %s. Повторите проверку.") % (target, exc)
            log(tr("Файл установлен: %s") % target)
            return info["version"] or "?", None

        had_target = target.exists()
        try:
            if had_target:
                if backup.exists():
                    backup.unlink()
                log(tr("Бэкап: %s -> %s") % (target.name, backup.name))
                target.rename(backup)
        except OSError as exc:
            cleanup_new_file()
            return None, tr("Не удалось переименовать %s (файл занят?): %s") % (target.name, exc)

        deadline = time.time() + REPLACE_RETRY_LIMIT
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
                    log(tr("Откат: старый файл восстановлен"))
                except OSError as exc2:
                    cleanup_new_file()
                    return None, (tr("Не удалось заменить файл (%s), а откат не удался (%s). "
                                  "Старая версия лежит в %s") % (last_exc, exc2, backup))
            cleanup_new_file()
            return None, tr("Не удалось заменить файл: %s") % last_exc
        log(tr("Файл заменён: %s") % target)
        return info["version"] or "?", None
    finally:
        shutil.rmtree(tmp_dir, ignore_errors=True)


class UpdateCancelled(Exception):
    """Пользователь отменил обновление во время скачивания."""


def install_update(inst, channel, res, log, progress_cb=None, cancel_evt=None,
                   phase_cb=None, critical_evt=None, dl_cache=None):
    """Ожидание закрытия Archicad -> скачивание -> запись файла аддона.

    res — результат check_update (state == 'update' либо 'not_installed' с
    can_install для первичной установки).
    phase_cb(phase, badge_kind, badge_text, status) — для интерфейса.
    dl_cache — {"dir": папка, "files": {}} общий кэш скачанных архивов: при установке
    в несколько папок одна и та же сборка скачивается один раз. Папку создаёт и
    удаляет вызывающий.
    Возвращает (status, message, new_info); status: ok | cancelled | error."""
    phase = phase_cb or (lambda *a: None)
    apx, old, remote = res["apx"], res["info"], res["remote"]
    installing = apx is None
    if installing:
        target = Path(res["target_dir"]) / ADDON_NAME
        action = tr("Установка")
    else:
        target = Path(apx)
        action = tr("Обновление")
    cancelled = tr("Установка отменена") if installing else tr("Обновление отменено")
    root = inst["install_root"]

    if get_archicad_processes(root):
        log(tr("Archicad запущен — ждём закрытия (до %d минут)...") % (ARCHICAD_WAIT_LIMIT // 60))
        phase("wait", "warn", tr("Закройте Archicad — процесс продолжится автоматически"),
              tr("Ожидание закрытия Archicad..."))
        started = time.time()
        while get_archicad_processes(root):
            if cancel_evt is not None and cancel_evt.is_set():
                log(tr("Отменено пользователем."))
                return "cancelled", cancelled, None
            if time.time() - started > ARCHICAD_WAIT_LIMIT:
                return "error", tr("Archicad не закрылся за %d минут — %s") % (
                    ARCHICAD_WAIT_LIMIT // 60, cancelled.lower()), None
            time.sleep(1)
        log(tr("Archicad закрыт."))

    phase("download", "info", tr("Скачивание сборки"), tr("Подключение..."))
    candidates = resolve_download_candidates(channel, remote, inst["version"], log)
    if not candidates:
        return "error", tr("Не найден источник для скачивания"), None

    def _progress(done, total):
        if cancel_evt is not None and cancel_evt.is_set():
            raise UpdateCancelled()
        if progress_cb:
            progress_cb(done, total)

    work = Path(tempfile.mkdtemp(prefix="somestuff_dl_"))
    try:
        downloaded, used_name, last_err = None, None, None
        for source, name, url, sha in candidates:
            cached = dl_cache["files"].get(url) if dl_cache else None
            if cached and Path(cached).is_file():
                log(tr("Архив уже скачан для другой установки — используем его (%s)") % name)
                downloaded, used_name = Path(cached), name
                break
            if dl_cache:
                dest = Path(dl_cache["dir"]) / ("dl_%d.zip" % len(dl_cache["files"]))
            else:
                dest = work / "update.zip"
            log(tr("Скачивание (%s): %s") % (source, url))
            try:
                download_file(url, dest, _progress, log)
                digest = sha256_of_file(dest)
                log("SHA-256: %s" % digest)
                if sha and digest.lower() != sha.lower():
                    raise ValueError(tr("не совпала контрольная сумма (ожидалась %s)") % sha)
                downloaded, used_name = dest, name
                if dl_cache:
                    dl_cache["files"][url] = dest
                break
            except UpdateCancelled:
                log(tr("Скачивание отменено пользователем."))
                return "cancelled", cancelled, None
            except Exception as exc:
                last_err = exc
                log(tr("Источник «%s» не сработал: %s") % (source, exc))
        if downloaded is None:
            return "error", tr("Ошибка скачивания: %s") % last_err, None

        if installing:
            existing, folder, dupes = find_installed_addon_any(inst, find_addons_dir(root))
            if existing or dupes or folder != target.parent:
                return "error", tr("Состав аддонов или папка установки изменились. Повторите проверку."), None
        if cancel_evt is not None and cancel_evt.is_set():
            return "cancelled", cancelled, None
        phase("install", "info", tr("%s аддона") % action,
              tr("Запись файла аддона...") if installing else tr("Замена файла аддона..."))
        if critical_evt is not None:
            critical_evt.set()
        try:
            new_version, err = do_update_flow(target, downloaded, old, log, root, installing=installing)
        finally:
            if critical_evt is not None:
                critical_evt.clear()
        if err:
            return "error", err, None
        new_info = read_apx_version_info(target)
        record_install(target, channel, parse_stamp_from_asset_name(used_name), new_info)
        message = (tr("Установлено: %s") if installing else tr("Обновление установлено: %s"))
        return "ok", message % (new_info["version"] or new_version), new_info
    finally:
        shutil.rmtree(work, ignore_errors=True)


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------

def _cli_progress(done, total):
    if total > 0 and sys.stdout is not None:
        sys.stdout.write(tr("\r  %3d %%  (%.1f / %.1f МБ)") % (done * 100 // total, done / 1048576.0, total / 1048576.0))
        if done >= total:
            sys.stdout.write("\n")
        sys.stdout.flush()


def cli_main(args):
    """Консольный режим: проверяет ВСЕ найденные установки Archicad (или только
    выбранные через --ac) и обновляет их; с --install ставит SomeStuff и туда, где
    его ещё нет. Коды возврата (берётся наибольший): 0 — ок, 1 — Archicad не найден,
    2 — SomeStuff не найден/конфликт, 3 — ошибка проверки, 4 — ошибка установки."""
    installs = find_archicad_installs()
    if not installs:
        print(tr("Archicad не найден."))
        return 1
    print(tr("Найдено установок Archicad: %d") % len(installs))
    for i in installs:
        print("  %s — %s" % (install_label(i), i["install_root"]))
    if args.ac:
        installs = [i for i in installs if i["version"] in args.ac]
        if not installs:
            print(tr("Archicad %s не найден.") % ", ".join(str(v) for v in args.ac))
            return 1
    channel = "Test" if args.channel == "test" else "Release"
    print(tr("Канал: %s") % (tr("тестовый") if channel == "Test" else tr("релиз")))

    code = 0
    plan, seen = [], {}
    remote_cache = {}
    deadline = time.time() + CHECK_TOTAL_LIMIT
    for inst in installs:
        print("\n== %s — %s ==" % (install_label(inst), inst["install_root"]))
        if time.time() > deadline:
            res = {"state": "error", "message": tr(
                       "Проверка списка идёт дольше %d минут — прервано") % (CHECK_TOTAL_LIMIT // 60),
                   "info": None, "remote": None, "apx": None, "target": None}
        else:
            res = check_update_timed(inst, channel, log=print, remote_cache=remote_cache)
        state, action = res["state"], result_action(res)
        if state == "conflict":
            print(res["message"])
            code = max(code, 2)
        elif state in ("error", "uncomparable") or (res.get("remote") or {}).get("err"):
            print(res["message"])
            code = max(code, 3)
        elif state == "not_installed" and not action:
            print(res["message"])
            code = max(code, 2)
        elif state == "not_installed" and not args.install:
            print(res["message"])
            print(tr("Чтобы установить: --cli --install"))
            code = max(code, 2)
        elif state == "uptodate":
            print(res["message"])
        elif action:
            target = res["target"]
            if _norm_path(target) in seen:
                print(tr("Тот же файл, что в «%s» — будет обработан один раз") % seen[_norm_path(target)])
                continue
            seen[_norm_path(target)] = install_label(inst)
            if action == "install":
                print(tr("Будет установлено: %s -> %s") % (res["remote"]["label"], target))
            else:
                print(tr("Доступно обновление: %s -> %s") % (res["info"]["version"] or "?", res["remote"]["label"]))
            plan.append((inst, res, action))
    if args.check_only or not plan:
        return code

    cache_dir = Path(tempfile.mkdtemp(prefix="somestuff_dlcache_"))
    dl_cache = {"dir": cache_dir, "files": {}}
    try:
        # сначала установки, где Archicad не запущен: им не нужно ждать
        plan.sort(key=lambda p: bool(get_archicad_processes(p[0]["install_root"])))
        for inst, res, action in plan:
            print("\n== %s: %s ==" % (install_label(inst), tr("установка") if action == "install" else tr("обновление")))
            if not _dir_writable(Path(res["target"]).parent):
                print(tr("Нет прав на запись в %s — запустите программу от имени администратора") % Path(res["target"]).parent)
                code = max(code, 4)
                continue
            try:
                status, message, _ = install_update(
                    inst, channel, res, log=print, progress_cb=_cli_progress,
                    phase_cb=lambda phase, kind, text, status="": print(text), dl_cache=dl_cache)
            except (OSError, zipfile.BadZipFile) as exc:
                print(tr("Ошибка установки: %s") % exc)
                code = max(code, 4)
                continue
            except KeyboardInterrupt:
                print(tr("\nПрервано."))
                return 4
            print(message)
            if status != "ok":
                code = max(code, 4)
    finally:
        shutil.rmtree(cache_dir, ignore_errors=True)
    return code


_console_attached = None


def _attached_console():
    """Подключение к консоли родителя; решение кэшируется (AttachConsole — один раз)."""
    global _console_attached
    if _console_attached is None:
        try:
            _console_attached = bool(ctypes.windll.kernel32.AttachConsole(-1))   # ATTACH_PARENT_PROCESS
        except Exception:
            _console_attached = False
    return _console_attached


def _windowed_stream(handle_id):
    """Поток вывода для windowed-exe (sys.stdout/sys.stderr в нём = None).

    Без потока любой print, в том числе --help, падает с AttributeError.
    Источники по порядку: унаследованный std-хэндл (перенаправление
    `exe --cli --help > файл` — пишем UTF-8), консоль терминала (в её кодовой
    странице, чтобы не потерять кириллицу), пустышка."""
    kernel32 = ctypes.windll.kernel32
    kernel32.GetStdHandle.restype = ctypes.c_void_p
    handle = kernel32.GetStdHandle(ctypes.c_uint(handle_id))
    if handle:
        mode = ctypes.c_uint()
        encoding = ("cp%d" % kernel32.GetConsoleOutputCP()
                    if kernel32.GetConsoleMode(ctypes.c_void_p(handle), ctypes.byref(mode)) else "utf-8")
        try:
            fd = msvcrt.open_osfhandle(handle, os.O_WRONLY)
            return open(fd, "w", encoding=encoding, errors="replace", buffering=1)
        except (OSError, ValueError):
            pass
    if _attached_console():
        try:
            return open("CONOUT$", "w", encoding="cp%d" % kernel32.GetConsoleOutputCP(),
                        errors="replace", buffering=1)
        except OSError:
            pass
    return open(os.devnull, "w", encoding="utf-8", errors="replace")


def _configure_console():
    """Потоки для консольного режима и замена символов вне кодовой страницы
    консоли (кириллица в путях на английской Windows) на «?»."""
    if sys.stdout is None:
        sys.stdout = _windowed_stream(-11)   # STD_OUTPUT_HANDLE
    if sys.stderr is None:
        sys.stderr = _windowed_stream(-12)   # STD_ERROR_HANDLE
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(errors="replace")
        except Exception:   # поток без reconfigure — например, пустышка
            pass


def main():
    _configure_console()
    pre = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
    pre.add_argument("--lang")
    init_language(pre.parse_known_args()[0].lang)   # язык нужен до разбора остальных аргументов
    parser = argparse.ArgumentParser(description=tr("Установка и обновление аддона SomeStuff для Archicad."))
    parser.add_argument("--lang", choices=[code for code, _ in LANGUAGES],
                        help=tr("язык интерфейса: ru или en (по умолчанию — язык системы)"))
    parser.add_argument("--cli", action="store_true", help=tr("консольный режим"))
    parser.add_argument("--channel", choices=("release", "test"), default="release",
                        help=tr("канал обновления (по умолчанию release)"))
    parser.add_argument("--ac", type=int, action="append",
                        help=tr("ограничить версией Archicad; можно повторять (по умолчанию — все найденные)"))
    parser.add_argument("--check-only", action="store_true", help=tr("только проверить (с --cli)"))
    parser.add_argument("--install", action="store_true",
                        help=tr("установить SomeStuff и туда, где его ещё нет (с --cli)"))
    parser.add_argument("--auto-run", action="store_true",
                        help=tr("GUI: после проверки сразу выполнить подтверждённые действия "
                             "(служебный, после запроса прав)"))
    parser.add_argument("--auto-update", action="store_true", help=argparse.SUPPRESS)   # старое имя
    parser.add_argument("--auto-install", action="store_true", help=argparse.SUPPRESS)  # старое имя
    parser.add_argument("--expected-target", action="append", help=argparse.SUPPRESS)
    args = parser.parse_args()
    args.auto_run = args.auto_run or args.auto_update or args.auto_install
    if not args.cli and (args.install or args.check_only):
        parser.error(tr("--install и --check-only требуют --cli"))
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

def channel_hint(channel):
    """Подсказка под переключателем канала (на текущем языке интерфейса)."""
    return {"Release": tr("Стабильные версии. Рекомендуется для работы."),
            "Test": tr("Свежие сборки из разработки — возможны ошибки.")}.get(channel, "")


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
        src = tr("резерв: сайт") if remote.get("source") == "site" else "GitHub"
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


def result_chip(res):
    """(вид плашки, текст) для результата check_update."""
    action = result_action(res)
    if action == "update":
        return "info", tr("Обновить")
    if action == "install":
        return "info", tr("Установить")
    return {"uptodate": ("ok", tr("Актуально")), "conflict": ("err", tr("Конфликт")),
            "error": ("err", tr("Ошибка")), "uncomparable": ("warn", tr("Не сравнить")),
            "not_installed": ("warn", tr("Не установлен"))}.get(res.get("state"), ("idle", "—"))


def result_versions(res, channel):
    """((крупно, детали) установленной, (крупно, детали) доступной, знак).

    None — версии показывать нельзя: конфликт, ошибка или ручная установка.
    Знак «=» — обновлять нечего, «→» — есть действие. Источник канала (GitHub или
    резервный сайт) в строку не выводится: журнал его и так знает, а место в
    карточке ограничено."""
    state = res.get("state")
    if not res or state in ("conflict", "error", "uncomparable") or (
            state == "not_installed" and not res.get("can_install")):
        return None
    (inst_big, inst_sub), (new_big, new_sub) = _version_big_sub(res.get("info"), res.get("remote"), channel)
    parts = [p for p in new_sub.split("  ·  ") if p and p not in ("GitHub", tr("резерв: сайт"))]
    return (inst_big, inst_sub), (new_big, "  ·  ".join(parts)), ("→" if result_action(res) else "=")


def result_line(res):
    """Причина, по которой версии не показываются (или пустая строка)."""
    return res.get("message") or ""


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

    class CardCheck(tk.Canvas):
        """Флажок выбора установки: крупный квадрат с «птичкой».

        Индикатор ttk на карточке почти не виден, поэтому флажок рисуется сам:
        заметный размер, акцентная заливка при выборе, подсветка при наведении.
        """

        def __init__(self, parent, pal, var, command):
            try:   # тот же масштаб, что у остальных размеров окна
                self._scale = float(parent.tk.call("tk", "scaling")) / (96.0 / 72.0)
            except Exception:
                self._scale = 1.0
            self._box = self._px(24)
            super().__init__(parent, width=self._box, height=self._box, bg=pal["card"],
                             highlightthickness=0, bd=0, takefocus=1, cursor="arrow")
            self._pal = pal
            self._var, self._command = var, command
            self._enabled = False
            self._hover = False
            self.bind("<Button-1>", self._click)
            self.bind("<space>", self._click)
            self.bind("<Return>", self._click)
            self.bind("<Enter>", lambda e: self._hover_set(True))
            self.bind("<Leave>", lambda e: self._hover_set(False))
            self.bind("<FocusIn>", lambda e: self._draw())
            self.bind("<FocusOut>", lambda e: self._draw())
            var.trace_add("write", lambda *_: self._draw())
            self._draw()

        def _px(self, v: float) -> int:
            return int(round(v * self._scale))

        def set_enabled(self, enabled):
            self._enabled = bool(enabled)
            self.configure(cursor="hand2" if self._enabled else "arrow")
            self._draw()

        def _hover_set(self, hover: bool):
            self._hover = hover
            self._draw()

        def _click(self, event=None):
            if not self._enabled:
                return
            self.focus_set()
            self._var.set(not self._var.get())
            self._command()

        def _draw(self):
            P = self._pal
            self.delete("all")
            on, s = self._var.get(), self._box
            w = max(2, self._px(2))
            if not self._enabled:
                edge, fill = (P["muted"] if on else P["border"]), (P["seg_bg"] if on else P["card"])
            else:
                edge = P["accent"]
                fill = P["accent"] if on else P["card"]
            if self.focus_get() is self and self._enabled:
                self.create_rectangle(0, 0, s - 1, s - 1, outline=P["accent"], width=1)
            r = max(2, self._px(5))
            x0, y0, x1, y1 = w / 2, w / 2, s - w / 2, s - w / 2
            self.create_polygon(x0 + r, y0, x1 - r, y0, x1, y0, x1, y0 + r, x1, y1 - r, x1, y1,
                                x1 - r, y1, x0 + r, y1, x0, y1, x0, y1 - r, x0, y0 + r, x0, y0,
                                fill=fill, outline=edge, width=w, smooth=True)
            if on:   # «птичка»
                self.create_line(float(s) * 0.28, float(s) * 0.52, float(s) * 0.43,
                                 float(s) * 0.68, float(s) * 0.73, float(s) * 0.34,
                                 fill=P["on_accent"] if self._enabled else P["card"],
                                 width=max(2, self._px(3)), capstyle="round", joinstyle="round")

    class InstallRow:
        """Строка списка: флажок, название установки, путь, версии и плашка состояния."""

        def __init__(self, gui, parent, inst, first):
            P, px = gui.pal, gui.px
            self.gui, self.inst, self.key = gui, inst, inst["key"]
            self.var = tk.BooleanVar(value=False)
            if not first:
                tk.Frame(parent, height=1, bg=P["border"]).pack(fill="x")
            self.frame = ttk.Frame(parent, style="Card.TFrame", padding=(0, px(10)))
            self.frame.pack(fill="x")
            self.check = CardCheck(self.frame, gui.pal, self.var, gui._refresh_action_button)
            self.check.grid(row=0, column=0, sticky="n", padx=(0, px(12)))

            body = ttk.Frame(self.frame, style="Card.TFrame")
            body.grid(row=0, column=1, sticky="ew")
            self.frame.columnconfigure(1, weight=1)

            # заголовок и плашка состояния: плашка пакуется первой, чтобы длинное
            # название уступало ей место, а не выдавливало за край окна
            head = ttk.Frame(body, style="Card.TFrame")
            head.pack(fill="x")
            self.chip = tk.Label(head, font=(FONT, 9, "bold"), padx=px(10), pady=px(2))
            self.chip.pack(side="right", padx=(px(10), 0))
            self.title_lbl = ttk.Label(head, text=install_label(inst), style="Row.TLabel")
            self.title_lbl.pack(side="left")

            # путь и кнопка «Папка»
            path_row = ttk.Frame(body, style="Card.TFrame")
            path_row.pack(fill="x", pady=(px(2), 0))
            self.folder_btn = ttk.Button(path_row, text=tr("Папка"), style="Link.TButton",
                                         command=lambda: gui._open_row(self.key))
            self.folder_btn.pack(side="right", padx=(px(10), 0))
            self.path_lbl = ttk.Label(path_row, text=_short_path(inst["install_root"], 62),
                                      style="Small.TLabel")
            self.path_lbl.pack(side="left")

            # версии: как в прежнем окне статуса — «УСТАНОВЛЕНА → ДОСТУПНА»,
            # крупно то, что сравниваем, мелко — детали сборки
            self.vers = tk.Frame(body, bg=P["card"], height=px(60))
            self.vers.pack_propagate(False)
            self.vers.pack(fill="x", pady=(px(6), 0))
            self.inst_cap = ttk.Label(self.vers, text=tr("УСТАНОВЛЕНА"), style="VersCap.TLabel")
            self.new_cap = ttk.Label(self.vers, text=tr("ДОСТУПНА"), style="VersCap.TLabel")
            self.inst_big = ttk.Label(self.vers, text="—", style="VersBig.TLabel")
            self.new_big = ttk.Label(self.vers, text="—", style="VersBig.TLabel")
            self.inst_sub = ttk.Label(self.vers, text=" ", style="VersSub.TLabel")
            self.new_sub = ttk.Label(self.vers, text=" ", style="VersSub.TLabel")
            self.arrow = ttk.Label(self.vers, text="→", style="VersArrow.TLabel")
            self.inst_cap.grid(row=0, column=0, sticky="w")
            self.new_cap.grid(row=0, column=2, sticky="w")
            self.inst_big.grid(row=1, column=0, sticky="w")
            self.new_big.grid(row=1, column=2, sticky="w")
            self.inst_sub.grid(row=2, column=0, sticky="w")
            self.new_sub.grid(row=2, column=2, sticky="w")
            self.arrow.grid(row=1, column=1, sticky="w", padx=px(10))
            self.vers.columnconfigure(0, weight=1, uniform="vers")
            self.vers.columnconfigure(2, weight=1, uniform="vers")

            # текст причины вместо версий (конфликт, ошибка, ручная установка)
            self.line = tk.StringVar(value=" ")
            self.line_lbl = ttk.Label(body, textvariable=self.line, style="Small.TLabel", justify="left")

            self.set_chip("idle", tr("Проверка…"))
            body.bind("<Configure>", self._fit_columns)

        def _fit_columns(self, event):
            """Детали версий переносятся по половинам блока — под ширину окна."""
            half = max(self.gui.px(80), event.width // 2 - self.gui.px(30))
            self.inst_sub.configure(wraplength=half)
            self.new_sub.configure(wraplength=half)
            self.line_lbl.configure(wraplength=max(120, event.width - self.gui.px(24)))

        def set_chip(self, kind, text):
            bg, fg = self.gui.pal["badge"][kind]
            self.chip.configure(bg=bg, fg=fg, text=text)

        def set_versions(self, installed, available, arrow="→"):
            """installed/available — (крупная часть, детали) версии установленной и доступной."""
            self.inst_big.configure(text=installed[0] or "—")
            self.inst_sub.configure(text=installed[1] or " ")
            self.new_big.configure(text=available[0] or "—")
            self.new_sub.configure(text=available[1] or " ")
            self.arrow.configure(text=arrow)
            self.line_lbl.pack_forget()
            self.vers.pack(fill="x", pady=(self.gui.px(6), 0))

        def set_line(self, text):
            self.line.set(text or " ")
            self.vers.pack_forget()
            self.line_lbl.pack(fill="x", pady=(self.gui.px(6), 0))

    class UpdaterGUI:
        ROWS_VISIBLE = 3        # сколько строк списка установок видно без прокрутки

        def __init__(self, root, args=None):
            self.root = root
            self.theme = detect_theme()
            self.pal = PALETTES[self.theme]
            installs = find_archicad_installs()
            wanted = set(getattr(args, "ac", None) or [])
            self.installs = [i for i in installs if i["version"] in wanted] or installs
            self.q = queue.Queue()          # события из рабочих потоков → GUI
            self.cancel_evt = threading.Event()
            self.phase = "idle"             # idle | check | wait | download | install
            self._last_pct = -1
            self.rows = {}                  # key установки -> InstallRow
            self.results = {}               # key установки -> результат check_update
            self.dups = {}                  # key установки -> key той, что пишет в тот же файл
            self.critical_evt = threading.Event()   # идёт замена файла — окно закрывать нельзя
            self.auto_run = bool(getattr(args, "auto_run", False))
            self.expected = {_norm_path(p) for p in (getattr(args, "expected_target", None) or [])}

            root.title("SomeStuff Updater")
            root.configure(bg=self.pal["bg"])
            root.minsize(self.px(600), 1)
            root.resizable(True, False)
            root.protocol("WM_DELETE_WINDOW", self._on_close)
            self._log_history = []          # строки журнала: переживают пересборку окна при смене языка
            self._setup_style()
            self._build()
            self._log_found()
            self._apply_start_args(args)
            self._bind_keys()
            self._pump()
            self._center()
            root.after(0, self._apply_titlebar_theme)
            root.after(150, self.start_check)   # проверяем сразу при запуске

        def px(self, v):
            """Логические пиксели (96 dpi) → экранные.

            Опора на масштаб шрифтов Tk (пикселей на пункт), а не на fpixels:
            при DPI-unaware процессе шрифты уже увеличены, и размеры должны
            расти так же, иначе отступы не совпадают с текстом."""
            try:
                scaling = float(self.root.tk.call("tk", "scaling"))
            except Exception:
                scaling = 96.0 / 72.0
            return int(round(v * scaling / (96.0 / 72.0)))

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
            s.configure("Row.TLabel", font=(FONT, 11, "bold"), foreground=P["text"], background=P["card"])
            s.configure("VersCap.TLabel", font=(FONT, 8, "bold"), foreground=P["muted"], background=P["card"])
            s.configure("VersBig.TLabel", font=(FONT, 14, "bold"), foreground=P["text"], background=P["card"])
            s.configure("VersSub.TLabel", font=(FONT, 8), foreground=P["muted"], background=P["card"])
            s.configure("VersArrow.TLabel", font=(FONT, 14), foreground=P["muted"], background=P["card"])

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
            main = self.main = ttk.Frame(self.root, padding=(px(24), px(22), px(24), px(18)))
            main.pack(fill="both", expand=True)

            # --- заголовок ---
            header = ttk.Frame(main)
            header.pack(fill="x")
            ttk.Label(header, text="SomeStuff Updater", style="Title.TLabel").pack(side="left")
            ttk.Button(header, text=tr("Сайт ↗"), style="Link.TButton",
                       command=lambda: webbrowser.open(SITE_URL)).pack(side="right")
            codes = [code for code, _ in LANGUAGES]
            self.lang_box = ttk.Combobox(header, state="readonly", width=9,
                                         values=[name for _, name in LANGUAGES])
            self.lang_box.current(codes.index(get_language()))
            self.lang_box.pack(side="right", padx=(0, px(12)))
            self.lang_box.bind("<<ComboboxSelected>>", self._on_lang_changed)
            ttk.Label(main, text=tr("Установка и обновление аддона SomeStuff для ARCHICAD"),
                      style="Muted.TLabel").pack(anchor="w", pady=(0, px(16)))

            # --- карточка: канал и найденные установки ---
            outer, card = self._card(main)
            outer.pack(fill="x")
            card.columnconfigure(1, weight=1)

            ttk.Label(card, text=tr("КАНАЛ"), style="Cap.TLabel").grid(
                row=0, column=0, sticky="w", padx=(0, px(20)))
            seg = ttk.Frame(card, style="Card.TFrame")
            seg.grid(row=0, column=1, sticky="w")
            self.channel_var = tk.StringVar(value="Release")
            self.seg_buttons = []
            for text, val in ((tr("Релиз"), "Release"), (tr("Тестовый"), "Test")):
                b = ttk.Radiobutton(seg, text=text, value=val, variable=self.channel_var,
                                    style="Seg.Toolbutton", command=self._on_changed)
                b.pack(side="left")
                self.seg_buttons.append(b)
            self.hint_var = tk.StringVar(value=channel_hint("Release"))
            ttk.Label(card, textvariable=self.hint_var, style="Small.TLabel").grid(
                row=1, column=1, sticky="w", pady=(px(6), 0))

            ttk.Label(card, text=tr("НАЙДЕННЫЕ УСТАНОВКИ ARCHICAD"), style="Cap.TLabel").grid(
                row=2, column=0, columnspan=2, sticky="w", pady=(px(18), px(2)))
            # список в прокручиваемой области: несколько найденных версий не должны
            # растягивать окно на весь экран
            list_wrap = ttk.Frame(card, style="Card.TFrame")
            list_wrap.grid(row=3, column=0, columnspan=2, sticky="ew")
            list_wrap.columnconfigure(0, weight=1)
            self.rows_canvas = tk.Canvas(list_wrap, bg=str(P["card"]), highlightthickness=0, bd=0,
                                         height=px(110))
            self.rows_canvas.grid(row=0, column=0, sticky="ew")
            self.rows_scroll = ttk.Scrollbar(list_wrap, orient="vertical",
                                             style="Vertical.TScrollbar",
                                             command=self.rows_canvas.yview)
            self.rows_scroll.grid(row=0, column=1, sticky="ns", padx=(px(8), 0))
            self.rows_frame = ttk.Frame(self.rows_canvas, style="Card.TFrame")
            self._rows_item = self.rows_canvas.create_window((0, 0), window=self.rows_frame,
                                                             anchor="nw")
            self.rows_canvas.configure(yscrollcommand=self.rows_scroll.set)
            for n, inst in enumerate(self.installs):
                self.rows[inst["key"]] = InstallRow(self, self.rows_frame, inst, n == 0)
            self._bind_rows_wheel(self.rows_frame)
            self.rows_canvas.bind("<MouseWheel>", self._on_rows_wheel)
            self.rows_frame.bind("<Configure>", lambda e: self._sync_rows_scroll())
            self.rows_canvas.bind("<Configure>",
                                  lambda e: self._size_rows_region(e.width))
            self.root.after_idle(self._sync_rows_scroll)

            # --- карточка: общий статус ---
            outer2, card2 = self._card(main)
            outer2.pack(fill="x", pady=(px(12), 0))
            card2.columnconfigure(0, weight=1)

            # плашка статуса: цветная полоса + значок + текст с переносом строк
            self.banner = tk.Frame(card2)
            self.banner.grid(row=0, column=0, sticky="ew")
            self.banner_stripe = tk.Frame(self.banner, width=px(4))
            self.banner_stripe.pack(side="left", fill="y")
            self.banner_icon = tk.Label(self.banner, font=(FONT, 11, "bold"), width=2, anchor="n")
            self.banner_icon.pack(side="left", padx=(px(10), 0), pady=px(10), anchor="n")
            self.banner_text = tk.Label(self.banner, font=(FONT, 10), anchor="w", justify="left")
            self.banner_text.pack(side="left", fill="x", expand=True, padx=(px(4), px(12)), pady=px(10))
            self.banner.bind("<Configure>",
                             lambda e: self.banner_text.configure(wraplength=max(120, e.width - px(64))))
            self._set_badge("idle", tr("Проверка..."))

            # место под индикатор и строку состояния занято всегда, поэтому окно не «прыгает»
            self.progress = FlatProgress(card2, px(6), P["trough"], P["accent"], P["card"])
            self.progress.grid(row=1, column=0, sticky="ew", pady=(px(14), 0))
            self.status_var = tk.StringVar(value=" ")
            # width=1: длинный текст не должен расширять окно
            ttk.Label(card2, textvariable=self.status_var, style="Status.TLabel", width=1,
                      anchor="w").grid(row=2, column=0, sticky="ew", pady=(px(8), 0))

            # --- кнопки (порядок создания = порядок Tab слева направо) ---
            btns = ttk.Frame(main)
            btns.pack(fill="x", pady=(px(16), 0))
            self.check_btn = ttk.Button(btns, text=tr("Проверить снова"), style="Ghost.TButton",
                                        command=self.start_check)
            self.update_btn = ttk.Button(btns, text=tr("Обновить"), style="Accent.TButton",
                                         command=self.on_action)
            self.update_btn.pack(side="right")
            self.check_btn.pack(side="right", padx=(0, px(8)))

            # --- подробности (журнал) ---
            self.details_open = False
            det_row = ttk.Frame(main)
            det_row.pack(fill="x", pady=(px(10), 0))
            self.toggle = ttk.Button(det_row, text=tr("▸  Подробности"), style="Link.TButton",
                                     command=self._toggle_details)
            self.toggle.pack(side="left")
            self.copy_btn = ttk.Button(det_row, text=tr("Копировать журнал"), style="Link.TButton",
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

            if not self.installs:
                self._set_badge("err", tr("Archicad не найден. Установите его или проверьте, что он "
                                       "зарегистрирован в Windows."))
            for line, tag in self._log_history:     # после смены языка журнал сохраняется
                self._write_log(line, tag)
            self._set_phase("idle")

        def _log_found(self):
            if self.installs:
                self._log(tr("Найдено установок Archicad: %d") % len(self.installs), "dim")
                for i in self.installs:
                    self._log("  %s — %s" % (install_label(i), i["install_root"]), "dim")
            else:
                self._log(tr("Archicad не найден (реестр, Program Files)."), "err")

        def _on_lang_changed(self, event=None):
            codes = [code for code, _ in LANGUAGES]
            code = codes[self.lang_box.current()]
            if self.phase != "idle" or code == get_language():
                self.lang_box.current(codes.index(get_language()))
                return
            set_language(code)
            channel, details = self.channel_var.get(), self.details_open
            self.main.destroy()
            self.rows.clear()
            self.results.clear()
            self.dups.clear()
            self._build()
            self.channel_var.set(channel)
            self.hint_var.set(channel_hint(channel))
            if details:
                self._toggle_details(True)
            self.root.geometry("")
            self.start_check()      # тексты результатов строятся при проверке — перепроверяем на новом языке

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
            # размер задаём явно: после geometry("+x+y") Tk перестаёт подгонять
            # окно под содержимое, и широкие строки обрезались бы по краю
            r.geometry("%dx%d+%d+%d" % (max(w, self.px(600)), h, x, y))

        def _fit_window(self):
            """Держит окно по размеру содержимого: строки проверки не должны его раздувать."""
            try:
                self.root.update_idletasks()
                need_w = max(self.root.winfo_reqwidth(), self.px(600))
                need_h = self.root.winfo_reqheight()
                if (abs(self.root.winfo_width() - need_w) > 2 or
                        abs(self.root.winfo_height() - need_h) > 2):
                    self.root.geometry("%dx%d" % (need_w, need_h))
            except tk.TclError:      # окно уже закрыто или пересобирается
                pass

        def _size_rows_region(self, width):
            """Строки списка растягиваются по ширине области — без горизонтальной прокрутки."""
            if width > 1:
                self.rows_canvas.itemconfigure(self._rows_item, width=width)

        def _sync_rows_scroll(self):
            """Высота списка: до ROWS_VISIBLE строк, дальше — вертикальная прокрутка."""
            try:
                self._apply_rows_scroll()
            except tk.TclError:      # окно уже пересобирается (смена языка)
                pass

        def _apply_rows_scroll(self):
            self.rows_canvas.configure(scrollregion=self.rows_canvas.bbox("all"))
            heights = [row.frame.winfo_reqheight() for row in self.rows.values()]
            heights = [h for h in heights if h > 1]
            row_height = max(heights) if heights else self.px(110)
            need = self.rows_frame.winfo_reqheight()
            # не больше трёх строк и не больше половины экрана, иначе окно не влезет
            limit = min(row_height * self.ROWS_VISIBLE,
                        int(self.root.winfo_screenheight() * 0.45))
            wanted = min(need, limit) if need > 1 else row_height
            if abs(self.rows_canvas.winfo_reqheight() - wanted) > 1:
                self.rows_canvas.configure(height=wanted)
                self.root.after_idle(self._fit_window)
            if need > self.rows_canvas.winfo_height() + 1:
                self.rows_scroll.grid()
            else:
                self.rows_scroll.grid_remove()
                self.rows_canvas.yview_moveto(0)

        def _bind_rows_wheel(self, widget):
            """Колесо мыши над любой строкой списка прокручивает список."""
            widget.bind("<MouseWheel>", self._on_rows_wheel)
            for child in widget.winfo_children():
                self._bind_rows_wheel(child)

        def _on_rows_wheel(self, event):
            if self.rows_frame.winfo_reqheight() <= self.rows_canvas.winfo_height():
                return
            self.rows_canvas.yview_scroll(-1 if event.delta > 0 else 1, "units")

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
                self.toggle.configure(text=tr("▾  Подробности"))
                self.copy_btn.pack(side="right")
                self.log_frame.pack(fill="x", pady=(self.px(6), 0))
            else:
                self.toggle.configure(text=tr("▸  Подробности"))
                self.copy_btn.pack_forget()
                self.log_frame.pack_forget()
            self.root.geometry("")  # подогнать высоту окна под содержимое

        def _log(self, msg, tag=None):
            line = time.strftime("%H:%M:%S  ") + msg + "\n"
            self._log_history.append((line, tag))
            self._write_log(line, tag)

        def _write_log(self, line, tag):
            self.log.configure(state="normal")
            self.log.insert("end", line, tag or ())
            self.log.see("end")
            self.log.configure(state="disabled")

        def _copy_log(self):
            text = self.log.get("1.0", "end").strip()
            self.root.clipboard_clear()
            self.root.clipboard_append(text)
            self.copy_btn.configure(text=tr("Скопировано ✓"))
            self.root.after(1500, self._reset_copy_label)

        def _reset_copy_label(self):
            try:
                self.copy_btn.configure(text=tr("Копировать журнал"))
            except tk.TclError:     # кнопку пересоздали при смене языка
                pass

        def _open_row(self, key):
            res = self.results.get(key) or {}
            apx, target_dir = res.get("apx"), res.get("target_dir")
            try:
                if apx and Path(apx).exists():
                    subprocess.Popen(["explorer", "/select,", str(apx)])
                else:
                    subprocess.Popen(["explorer", str(target_dir or self.rows[key].inst["install_root"])])
            except OSError as e:
                self._log(tr("Не удалось открыть папку: %s") % e, "err")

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
                self._log(tr("Внутренняя ошибка интерфейса: %s") % e, "err")
            self.root.after(50, self._pump)

        # ------------------------------------------------- выбор и состояние
        def _actionable(self, key):
            """'update' | 'install' | None; установка, пишущая в уже учтённый файл, — None."""
            if key in self.dups:
                return None
            return result_action(self.results.get(key))

        def _selected_jobs(self):
            return [(row.inst, self.results[key]) for key, row in self.rows.items()
                    if row.var.get() and self._actionable(key)]

        def _refresh_action_button(self):
            if self.phase in ("wait", "download"):      # там кнопка — «Отмена»
                return
            jobs = self._selected_jobs()
            kinds = {result_action(res) for _, res in jobs}
            if kinds == {"install"}:
                text = tr("Установить")
            elif "install" in kinds:
                text = tr("Обновить и установить")
            else:
                text = tr("Обновить")
            if len(jobs) > 1:
                text += " (%d)" % len(jobs)
            self.update_btn.configure(text=text, state="normal" if jobs and self.phase == "idle" else "disabled")

        def _on_changed(self):
            self.hint_var.set(channel_hint(self.channel_var.get()))
            self.start_check()

        def _set_phase(self, phase):
            self.phase = phase
            busy = phase != "idle"
            for b in self.seg_buttons:
                b.configure(state="disabled" if busy else "normal")
            for key, row in self.rows.items():
                row.check.set_enabled(not busy and bool(self._actionable(key)))
            self.check_btn.configure(state="disabled" if busy or not self.installs else "normal")
            self.lang_box.configure(state="disabled" if busy else "readonly")
            if phase in ("wait", "download"):       # эти этапы можно отменить
                self.update_btn.configure(text=tr("Отмена"), state="normal")
            else:
                self._refresh_action_button()
            if phase == "idle":
                self.progress.hide()
                self.status_var.set(" ")
            elif phase == "download":
                self.progress.determinate(0)
            else:
                self.progress.indeterminate()

        def _apply_result(self, key, res):
            """Показывает результат проверки (или установки) в строке списка."""
            self.results[key] = res
            row = self.rows[key]
            row.set_chip(*result_chip(res))
            versions = result_versions(res, self.channel_var.get())
            if versions:
                row.set_versions(*versions)
            else:
                row.set_line(result_line(res))
            row.var.set(bool(self._actionable(key)))
            self.root.after_idle(self._fit_window)    # доступное действие выбрано по умолчанию
            self.root.after_idle(self._sync_rows_scroll)
            if res.get("state") in ("conflict", "error", "uncomparable") or (
                    res.get("state") == "not_installed" and not res.get("can_install")):
                self._log("%s: %s" % (install_label(row.inst), res["message"]),
                          "err" if res["state"] in ("conflict", "error") else "warn")

        def _fail(self, text):
            self._set_phase("idle")
            self._set_badge("err", text)
            self._log(text, "err")
            self._toggle_details(True)
            self.check_btn.focus_set()          # Enter повторяет проверку

        # ------------------------------------------------------ клавиатура
        def _on_return(self, event=None):
            try:
                w = self.root.focus_get()
            except KeyError:        # tkinter: фокус во всплывающем списке combobox
                return
            if isinstance(w, (tk.Text, ttk.Combobox)):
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
            if self.phase != "idle" or not self.installs:
                return
            self.results.clear()
            self.dups.clear()
            for row in self.rows.values():
                row.set_chip("idle", tr("Проверка…"))
                row.set_line(" ")
                row.var.set(False)
            self._set_phase("check")
            self._set_badge("idle", tr("Проверяем..."))
            self.status_var.set(tr("Читаем установленные версии и запрашиваем канал обновлений"))
            self._log(tr("--- Проверка (%s), установок: %d ---") % (self.channel_var.get(), len(self.installs)), "dim")
            threading.Thread(target=self._check_worker, args=(list(self.installs), self.channel_var.get()),
                             daemon=True).start()

        def _check_worker(self, installs, channel):
            remote_cache = {}       # версия канала одна на все установки одной версии Archicad
            deadline = time.time() + CHECK_TOTAL_LIMIT
            try:
                for inst in installs:
                    if time.time() > deadline:
                        res = {"state": "error", "message": tr(
                                   "Проверка списка идёт дольше %d минут — прервано, нажмите «Проверить снова»")
                                   % (CHECK_TOTAL_LIMIT // 60),
                               "info": None, "remote": None, "apx": None, "target": None}
                        self.log_t(res["message"], "err")
                    else:
                        self.log_t("[%s] %s" % (install_label(inst), inst["install_root"]), "dim")
                        try:
                            res = check_update_timed(inst, channel, log=self.log_t,
                                                     remote_cache=remote_cache)
                        except Exception as e:
                            res = {"state": "error", "message": tr("Ошибка проверки: %s") % e,
                                   "info": None, "remote": None, "apx": None, "target": None}
                    self.post(self._apply_result, inst["key"], res)
                self.post(self._check_done)
            except Exception as e:
                self.post(self._fail, tr("Ошибка проверки: %s") % e)

        def _check_done(self):
            # несколько установок могут указывать на один и тот же файл (путь из Add-On Manager)
            seen = {}
            self.dups.clear()
            for key in self.rows:
                res = self.results.get(key)
                if result_action(res) and res.get("target"):
                    norm = _norm_path(res["target"])
                    if norm in seen:
                        self.dups[key] = seen[norm]
                    else:
                        seen[norm] = key
            for key, first in self.dups.items():
                self.rows[key].var.set(False)
                self.rows[key].set_line(tr("Тот же файл, что в «%s» — будет обработан один раз")
                                        % install_label(self.rows[first].inst))
            self._set_phase("idle")
            self._show_summary()
            if self.auto_run:       # перезапуск с правами администратора: выполняем подтверждённое
                self.auto_run = False
                picked = 0
                for key, row in self.rows.items():
                    res = self.results.get(key) or {}
                    want = bool(self._actionable(key) and res.get("target")
                                and _norm_path(res["target"]) in self.expected)
                    row.var.set(want)
                    picked += want
                self._refresh_action_button()
                if picked:
                    self.on_action()
                    return
                self._log(tr("Права получены, но подтверждённых действий не осталось — проверьте список."), "warn")
            if self.update_btn.instate(["!disabled"]):
                self.update_btn.focus_set()     # Enter сразу запускает действие

        def _show_summary(self):
            if not self.installs:
                return
            total = len(self.rows)
            upd = ins = ok = bad = 0
            has_err = False
            for key in self.rows:
                res = self.results.get(key) or {}
                action = result_action(res)
                if key in self.dups:
                    continue
                if action == "update":
                    upd += 1
                elif action == "install":
                    ins += 1
                elif res.get("state") == "uptodate":
                    ok += 1
                else:
                    bad += 1
                    has_err = has_err or res.get("state") in ("conflict", "error")
            if upd or ins:
                parts = []
                if upd:
                    parts.append(tr("обновить — %d") % upd)
                if ins:
                    parts.append(tr("установить — %d") % ins)
                text = tr("Найдено установок: %d. Доступно: %s.") % (total, ", ".join(parts))
                if bad:
                    text += tr(" У некоторых установок есть проблемы — см. список.")
                self._set_badge("info", text)
            elif bad:
                self._set_badge("err" if has_err else "warn",
                                tr("Проверено установок: %d. Есть проблемы — см. список.") % total)
            else:
                self._set_badge("ok", tr("Установлена актуальная версия") if total == 1
                                else tr("Во всех найденных установках (%d) актуальная версия") % total)

        # ---------------------------------------------- установка/обновление
        def on_action(self):
            if self.phase in ("wait", "download"):   # «Отмена»
                self.cancel_evt.set()
                self.update_btn.configure(text=tr("Отмена…"), state="disabled")
                return
            if self.phase != "idle":
                return
            jobs = self._selected_jobs()
            if not jobs:
                return
            channel = self.channel_var.get()
            dirs = {Path(res["target"]).parent for _, res in jobs}
            if not is_admin() and any(not _dir_writable(d) for d in dirs):
                blocked = [str(d) for d in sorted(dirs) if not _dir_writable(d)]
                self._log(tr("Нет прав на запись в %s — запрашиваем права администратора") % ", ".join(blocked), "warn")
                args = ["--auto-run", "--channel", "test" if channel == "Test" else "release",
                        "--lang", get_language()]
                for ver in sorted({inst["version"] for inst, _ in jobs}):
                    args += ["--ac", str(ver)]
                for _, res in jobs:
                    args += ["--expected-target", str(res["target"])]
                if relaunch_as_admin(args):
                    self.root.destroy()
                    return
                self._fail(tr("Нет прав на запись в папку аддонов, а права администратора не получены. "
                           "Запустите программу от имени администратора."))
                return
            self.cancel_evt.clear()
            for inst, _ in jobs:
                self.rows[inst["key"]].set_chip("idle", tr("В очереди"))
            self._set_phase("install")
            self._set_badge("idle", tr("Подготовка..."))
            self._log(tr("--- Установка и обновление: %d ---") % len(jobs), "dim")
            threading.Thread(target=self._batch_worker, args=(jobs, channel), daemon=True).start()

        def _phase(self, phase, badge_kind, badge_text, status="", key=None):
            self._set_phase(phase)
            self._set_badge(badge_kind, badge_text)
            self.status_var.set(status or " ")
            row = self.rows.get(key)
            chip = {"wait": ("warn", tr("Ждём Archicad")), "download": ("info", tr("Скачивание")),
                    "install": ("info", tr("Запись файла"))}.get(phase)
            if row is not None and chip:
                row.set_chip(*chip)

        def _on_progress(self, done, total, prefix=""):
            lead = prefix + "  ·  " if prefix else ""
            if total <= 0:
                self.status_var.set(tr("%sСкачано %.1f МБ") % (lead, done / 1048576.0))
                return
            pct = int(done * 100 / total)
            if pct == self._last_pct:
                return
            self._last_pct = pct
            self.progress.determinate(pct)
            self.status_var.set(tr("%s%d %%  ·  %.1f / %.1f МБ") % (lead, pct, done / 1048576.0, total / 1048576.0))

        def _row_done(self, key, status, msg):
            kind, text = {"ok": ("ok", tr("Готово")), "cancelled": ("warn", tr("Отменено")),
                          "changed": ("warn", tr("Изменилось"))}.get(status, ("err", tr("Ошибка")))
            row = self.rows[key]
            row.set_chip(kind, text)
            if status != "ok":      # у успешной строки остаётся строка с версиями
                row.set_line(msg)

        def _batch_worker(self, jobs, channel):
            outcomes = {}       # key -> (status, message, действие)
            cache_dir = Path(tempfile.mkdtemp(prefix="somestuff_dlcache_"))
            dl_cache = {"dir": cache_dir, "files": {}}
            try:
                # сначала установки, где Archicad не запущен: им не нужно ждать закрытия
                jobs = sorted(jobs, key=lambda j: bool(get_archicad_processes(j[0]["install_root"])))
                total = len(jobs)
                for n, (inst, old_res) in enumerate(jobs, 1):
                    key, action = inst["key"], result_action(old_res)
                    label = install_label(inst)
                    tag = ("[%d/%d] %s" % (n, total, label)) if total > 1 else ""
                    if self.cancel_evt.is_set():
                        outcomes[key] = ("cancelled", tr("Отменено"), action)
                        self.post(self._row_done, key, "cancelled", tr("Отменено"))
                        continue
                    self.log_t("[%s] %s" % (label, inst["install_root"]), "dim")
                    try:
                        res = check_update(inst, channel, log=self.log_t)   # состояние могло измениться
                        if result_action(res) != action or _norm_path(res.get("target") or "") != _norm_path(old_res["target"]):
                            msg = tr("Состояние изменилось — нажмите «Проверить снова»")
                            outcomes[key] = ("changed", msg, action)
                            self.post(self._apply_result, key, res)
                            self.post(self._row_done, key, "changed", msg)
                            continue
                        self._last_pct = -1

                        def phase_cb(phase, kind, text, status="", _key=key, _tag=tag):
                            self.post(self._phase, phase, kind, ("%s — %s" % (_tag, text)) if _tag else text,
                                      status, _key)

                        status, msg, new_info = install_update(
                            inst, channel, res, log=self.log_t,
                            progress_cb=lambda d, t, _tag=tag: self.post(self._on_progress, d, t, _tag),
                            cancel_evt=self.cancel_evt, phase_cb=phase_cb,
                            critical_evt=self.critical_evt, dl_cache=dl_cache)
                    except Exception as e:
                        status, msg, new_info, res = "error", tr("Ошибка: %s") % e, None, old_res
                    outcomes[key] = (status, msg, action)
                    if status == "ok":
                        target = Path(res["target"])
                        self.log_t("[%s] %s" % (label, msg), "ok")
                        self.post(self._apply_result, key, dict(
                            state="uptodate", apx=target, target=target, info=new_info,
                            remote=res["remote"], message=msg))
                    else:
                        self.log_t("[%s] %s" % (label, msg), "err" if status == "error" else "warn")
                    self.post(self._row_done, key, status, msg)
            except Exception as e:
                self.post(self._fail, tr("Ошибка: %s") % e)
            finally:
                shutil.rmtree(cache_dir, ignore_errors=True)
            self.post(self._batch_done, outcomes)

        def _batch_done(self, outcomes):
            for key, first in list(self.dups.items()):      # тот же файл уже обработан
                if outcomes.get(first, (None,))[0] == "ok":
                    del self.dups[key]
                    self._apply_result(key, dict(self.results[first]))
                    self.rows[key].set_chip("ok", tr("Готово"))
            done = [o for o in outcomes.values() if o[0] == "ok"]
            failed = [o for o in outcomes.values() if o[0] in ("error", "changed")]
            cancelled = [o for o in outcomes.values() if o[0] == "cancelled"]
            installed = sum(1 for o in done if o[2] == "install")
            parts = []
            if len(done) - installed:
                parts.append(tr("обновлено %d") % (len(done) - installed))
            if installed:
                parts.append(tr("установлено %d") % installed)
            self._set_phase("idle")
            summary = ", ".join(parts)
            if failed:
                self._set_badge("err", tr("%s; с ошибками: %d. Подробности — в журнале.") % (
                    (tr("Готово: ") + summary) if summary else tr("Не выполнено"), len(failed)))
                self._toggle_details(True)
            elif cancelled:
                self._set_badge("warn", tr("Отменено.") + ((tr(" Успели: ") + summary + ".") if summary else ""))
            elif summary:
                self._set_badge("ok", tr("Готово: ") + summary)
            if done:
                self.status_var.set(tr("Теперь можно запускать Archicad."))
            self._refresh_action_button()
            if failed:
                self.check_btn.focus_set()

        # ---------------------------------------------------------- закрытие
        def _on_close(self):
            if self.critical_evt.is_set():
                messagebox.showinfo("SomeStuff Updater",
                                    tr("Идёт запись файла аддона. Дождитесь завершения."))
                return
            self.cancel_evt.set()
            self.root.destroy()

        def _apply_start_args(self, args):
            if args is None:
                return
            if getattr(args, "channel", None) == "test":
                self.channel_var.set("Test")
                self.hint_var.set(channel_hint("Test"))

    root = tk.Tk()
    UpdaterGUI(root, args)
    root.mainloop()


# ---------------------------------------------------------------------------
# Переводы интерфейса (English). Ключ — русский исходный текст из tr("...").
# Нет перевода — показывается русский текст. Порядок и типы %-подстановок
# в переводе должны совпадать с исходной строкой.
# ---------------------------------------------------------------------------

_EN = {
    "Сбой запроса (%s), повтор через %d с...": "Request failed (%s), retrying in %d s...",
    "Операция «%s» не ответила за %d с": "Operation “%s” did not respond within %d s",
    "запрос %s": "request %s",
    "проба записи в %s": "write test in %s",
    "поиск папки аддонов в %s": "searching for the add-on folder in %s",
    "поиск установок: %s": "searching installations: %s",
    "установленные программы": "installed programs",
    "ключи GRAPHISOFT": "GRAPHISOFT registry keys",
    "ключи GRAPHISOFT SE": "GRAPHISOFT SE registry keys",
    "папки Program Files": "Program Files folders",
    "Скачивание идёт дольше %d мин — прервано": "Download takes longer than %d min — aborted",
    "проверка %s": "checking %s",
    "Проверка списка идёт дольше %d минут — прервано": "The list check takes longer than %d min — aborted",
    "Проверка списка идёт дольше %d минут — прервано, нажмите «Проверить снова»":
        "The list check takes longer than %d min — aborted, press “Check again”",
    "HTTP %d: исчерпан лимит запросов GitHub API, попробуйте позже":
        "HTTP %d: GitHub API rate limit exceeded, try again later",
    "Не удалось определить тег последнего релиза": "Could not determine the latest release tag",
    "Не удалось разобрать ответ GitHub API: %s": "Could not parse the GitHub API response: %s",
    "Неожиданный ответ GitHub API": "Unexpected GitHub API response",
    "latest указывает на «%s» (не версия), а список релизов недоступен: %s":
        "latest points to “%s” (not a version number), and the release list is unavailable: %s",
    "В релизах нет тега, похожего на номер версии": "No release tag that looks like a version number",
    "В релизе %s нет сборки под AC%d (Windows)": "Release %s has no build for AC%d (Windows)",
    "Релиз с тегом %s не найден": "Release with tag %s not found",
    "GitHub API недоступен: %s": "GitHub API unavailable: %s",
    "Сборка под AC%d не найдена в релизе %s": "No build for AC%d found in release %s",
    "резервный канал для этого канала не настроен": "no fallback channel is configured for this channel",
    "на странице нет сборки AC%d для Windows": "the page has no AC%d build for Windows",
    "сайт kuvbur.org": "kuvbur.org site",
    "коммит %s": "commit %s",
    "в имени файла %s нет штампа даты": "no date stamp in file name %s",
    "релиз": "release",
    "GitHub недоступен (%s) — используем резервный канал (сайт)":
        "GitHub is unavailable (%s) — using the fallback channel (site)",
    "сайт: %s": "site: %s",
    "Папка аддонов: %s": "Add-ons folder: %s",
    "  найден: %s": "  found: %s",
    "Найдено несколько файлов SomeStuff*.apx — оставьте один": "Several SomeStuff*.apx files found — keep only one",
    "SomeStuff не установлен, а папку аддонов в %s найти не удалось — установите аддон вручную":
        "SomeStuff is not installed, and the add-ons folder could not be found in %s — install the add-on manually",
    "Папка установки: %s": "Install folder: %s",
    "SomeStuff не установлен; не удалось получить версию канала: %s":
        "SomeStuff is not installed; could not get the channel version: %s",
    "К установке: %s (%s)": "To install: %s (%s)",
    "SomeStuff не установлен — можно установить %s": "SomeStuff is not installed — %s can be installed",
    "Установлено: %s (%s)": "Installed: %s (%s)",
    "версия не определена": "version unknown",
    "Не удалось получить версию канала: %s": "Could not get the channel version: %s",
    "На канале: %s (%s)": "On channel: %s (%s)",
    "Не удалось сравнить версии: «%s» не похоже на номер версии. Проверьте, что релиз с тестовой сборкой помечен как Pre-release.":
        "Could not compare versions: “%s” does not look like a version number. Check that the release with the test build is marked as Pre-release.",
    "Доступно обновление": "Update available",
    "Установлена актуальная версия": "The latest version is installed",
    "В архиве нет файла %s": "No file %s in the archive",
    "Скачивание оборвалось: получено %d из %d байт": "Download was interrupted: received %d of %d bytes",
    "Ответ не является zip-архивом (прокси или веб-фильтр?), первые байты: %r":
        "The response is not a zip archive (proxy or web filter?), first bytes: %r",
    "сайт": "site",
    "Сайт: %s": "Site: %s",
    "Сайт: сборка %s старее найденной на GitHub (%s) — пропускаем":
        "Site: build %s is older than the one found on GitHub (%s) — skipping",
    "Нет прав на запись в %s — запустите программу от имени администратора":
        "No write access to %s — run the program as administrator",
    "Распаковка архива...": "Extracting the archive...",
    "Извлечённый файл не похож на исполняемый (нет сигнатуры MZ)":
        "The extracted file does not look like an executable (no MZ signature)",
    "Предупреждение: версия в новом файле не определена": "Warning: could not determine the version of the new file",
    "Копирование рядом с целью: %s": "Copying next to the target: %s",
    "Ошибка копирования в %s: %s": "Error copying to %s: %s",
    "Archicad запущен — закройте его и повторите операцию":
        "Archicad is running — close it and repeat the operation",
    "Не удалось установить %s: %s. Повторите проверку.": "Could not install %s: %s. Check again.",
    "Файл установлен: %s": "File installed: %s",
    "Бэкап: %s -> %s": "Backup: %s -> %s",
    "Не удалось переименовать %s (файл занят?): %s": "Could not rename %s (file in use?): %s",
    "Откат: старый файл восстановлен": "Rollback: the old file has been restored",
    "Не удалось заменить файл (%s), а откат не удался (%s). Старая версия лежит в %s":
        "Could not replace the file (%s), and the rollback failed (%s). The old version is in %s",
    "Не удалось заменить файл: %s": "Could not replace the file: %s",
    "Файл заменён: %s": "File replaced: %s",
    "Установка": "Installing",
    "Обновление": "Updating",
    "Установка отменена": "Installation cancelled",
    "Обновление отменено": "Update cancelled",
    "Archicad запущен — ждём закрытия (до %d минут)...":
        "Archicad is running — waiting for it to close (up to %d minutes)...",
    "Закройте Archicad — процесс продолжится автоматически":
        "Close Archicad — the process will continue automatically",
    "Ожидание закрытия Archicad...": "Waiting for Archicad to close...",
    "Отменено пользователем.": "Cancelled by the user.",
    "Archicad не закрылся за %d минут — %s": "Archicad did not close within %d minutes — %s",
    "Archicad закрыт.": "Archicad closed.",
    "Скачивание сборки": "Downloading the build",
    "Подключение...": "Connecting...",
    "Не найден источник для скачивания": "No download source found",
    "Архив уже скачан для другой установки — используем его (%s)":
        "The archive was already downloaded for another installation — reusing it (%s)",
    "Скачивание (%s): %s": "Downloading (%s): %s",
    "не совпала контрольная сумма (ожидалась %s)": "checksum mismatch (expected %s)",
    "Скачивание отменено пользователем.": "Download cancelled by the user.",
    "Источник «%s» не сработал: %s": "Source “%s” failed: %s",
    "Ошибка скачивания: %s": "Download error: %s",
    "Состав аддонов или папка установки изменились. Повторите проверку.":
        "The set of add-ons or the install folder has changed. Check again.",
    "%s аддона": "%s the add-on",
    "Запись файла аддона...": "Writing the add-on file...",
    "Замена файла аддона...": "Replacing the add-on file...",
    "Установлено: %s": "Installed: %s",
    "Обновление установлено: %s": "Update installed: %s",
    "\r  %3d %%  (%.1f / %.1f МБ)": "\r  %3d %%  (%.1f / %.1f MB)",
    "Archicad не найден.": "Archicad not found.",
    "Найдено установок Archicad: %d": "Archicad installations found: %d",
    "Archicad %s не найден.": "Archicad %s not found.",
    "Канал: %s": "Channel: %s",
    "тестовый": "test",
    "Чтобы установить: --cli --install": "To install: --cli --install",
    "Тот же файл, что в «%s» — будет обработан один раз": "Same file as in “%s” — it will be processed once",
    "Будет установлено: %s -> %s": "Will be installed: %s -> %s",
    "Доступно обновление: %s -> %s": "Update available: %s -> %s",
    "установка": "installation",
    "обновление": "update",
    "Ошибка установки: %s": "Installation error: %s",
    "\nПрервано.": "\nInterrupted.",
    "Установка и обновление аддона SomeStuff для Archicad.": "Install and update the SomeStuff add-on for Archicad.",
    "консольный режим": "console mode",
    "канал обновления (по умолчанию release)": "update channel (default: release)",
    "ограничить версией Archicad; можно повторять (по умолчанию — все найденные)":
        "limit to an Archicad version; can be repeated (default: all found)",
    "только проверить (с --cli)": "check only (with --cli)",
    "установить SomeStuff и туда, где его ещё нет (с --cli)":
        "also install SomeStuff where it is not installed yet (with --cli)",
    "GUI: после проверки сразу выполнить подтверждённые действия (служебный, после запроса прав)":
        "GUI: after the check, immediately run the confirmed actions (internal, used after the admin prompt)",
    "--install и --check-only требуют --cli": "--install and --check-only require --cli",
    "Стабильные версии. Рекомендуется для работы.": "Stable versions. Recommended for regular use.",
    "Свежие сборки из разработки — возможны ошибки.": "Fresh development builds — may contain bugs.",
    "резерв: сайт": "fallback: site",
    "Обновить": "Update",
    "Установить": "Install",
    "Актуально": "Up to date",
    "Конфликт": "Conflict",
    "Ошибка": "Error",
    "Не сравнить": "Can't compare",
    "Не установлен": "Not installed",
    "УСТАНОВЛЕНА": "INSTALLED",
    "ДОСТУПНА": "AVAILABLE",
    "Папка": "Folder",
    "Проверка…": "Checking…",
    "Сайт ↗": "Website ↗",
    "Установка и обновление аддона SomeStuff для ARCHICAD": "Install and update the SomeStuff add-on for ARCHICAD",
    "КАНАЛ": "CHANNEL",
    "Релиз": "Release",
    "Тестовый": "Test",
    "НАЙДЕННЫЕ УСТАНОВКИ ARCHICAD": "ARCHICAD INSTALLATIONS FOUND",
    "Проверка...": "Checking...",
    "Проверить снова": "Check again",
    "▸  Подробности": "▸  Details",
    "Копировать журнал": "Copy log",
    "Archicad не найден. Установите его или проверьте, что он зарегистрирован в Windows.":
        "Archicad not found. Install it or check that it is registered in Windows.",
    "Archicad не найден (реестр, Program Files).": "Archicad not found (registry, Program Files).",
    "▾  Подробности": "▾  Details",
    "Скопировано ✓": "Copied ✓",
    "Не удалось открыть папку: %s": "Could not open the folder: %s",
    "Внутренняя ошибка интерфейса: %s": "Internal interface error: %s",
    "Обновить и установить": "Update and install",
    "Отмена": "Cancel",
    "Проверяем...": "Checking...",
    "Читаем установленные версии и запрашиваем канал обновлений":
        "Reading installed versions and querying the update channel",
    "--- Проверка (%s), установок: %d ---": "--- Check (%s), installations: %d ---",
    "Ошибка проверки: %s": "Check error: %s",
    "Права получены, но подтверждённых действий не осталось — проверьте список.":
        "Permissions granted, but no confirmed actions remain — review the list.",
    "обновить — %d": "%d to update",
    "установить — %d": "%d to install",
    "Найдено установок: %d. Доступно: %s.": "Installations found: %d. Available: %s.",
    " У некоторых установок есть проблемы — см. список.": " Some installations have problems — see the list.",
    "Проверено установок: %d. Есть проблемы — см. список.":
        "Installations checked: %d. There are problems — see the list.",
    "Во всех найденных установках (%d) актуальная версия": "All installations found (%d) are up to date",
    "Отмена…": "Cancelling…",
    "Нет прав на запись в %s — запрашиваем права администратора":
        "No write access to %s — requesting administrator rights",
    "Нет прав на запись в папку аддонов, а права администратора не получены. Запустите программу от имени администратора.":
        "No write access to the add-ons folder, and administrator rights were not granted. Run the program as administrator.",
    "В очереди": "Queued",
    "Подготовка...": "Preparing...",
    "--- Установка и обновление: %d ---": "--- Install and update: %d ---",
    "Ждём Archicad": "Waiting for Archicad",
    "Скачивание": "Downloading",
    "Запись файла": "Writing file",
    "%sСкачано %.1f МБ": "%sDownloaded %.1f MB",
    "%s%d %%  ·  %.1f / %.1f МБ": "%s%d %%  ·  %.1f / %.1f MB",
    "Готово": "Done",
    "Отменено": "Cancelled",
    "Изменилось": "Changed",
    "Состояние изменилось — нажмите «Проверить снова»": "State changed — click “Check again”",
    "Ошибка: %s": "Error: %s",
    "обновлено %d": "updated %d",
    "установлено %d": "installed %d",
    "%s; с ошибками: %d. Подробности — в журнале.": "%s; with errors: %d. See the log for details.",
    "Готово: ": "Done: ",
    "Не выполнено": "Not completed",
    "Отменено.": "Cancelled.",
    " Успели: ": " Completed: ",
    "Теперь можно запускать Archicad.": "You can now start Archicad.",
    "Идёт запись файла аддона. Дождитесь завершения.":
        "The add-on file is being written. Please wait for it to finish.",
    "язык интерфейса: ru или en (по умолчанию — язык системы)":
        "interface language: ru or en (default: the system language)",
}


if __name__ == "__main__":
    main()
