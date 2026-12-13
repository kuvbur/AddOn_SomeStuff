#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Офлайн-регрессии поиска Archicad; реестр Windows не изменяется.

Запуск: python -B -m unittest discover -s python_scripts -p test_somestuff_updater.py
"""

import shutil
import sys
import tempfile
import unittest
import winreg
import zipfile
from collections import Counter
from pathlib import Path
from unittest.mock import patch
from urllib.parse import quote

import somestuff_updater as updater


UNINSTALL = r"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall"
UNINSTALL_32 = r"SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall"
USER_ARCHICAD = r"Software\GRAPHISOFT\ARCHICAD"
SPELLINGS = ("ARCHICAD", "Archicad", "ArchiCAD", "archicad")


class RegistryFixture(unittest.TestCase):
    def setUp(self):
        self.nodes = {}
        self.children = {}
        self.opened = []
        self.closed = []
        self.addCleanup(self.assert_keys_closed)
        for name, implementation in (
                ("_open_key", self.open_key),):
            mock = patch.object(updater, name, side_effect=implementation)
            mock.start()
            self.addCleanup(mock.stop)
        for name, implementation in (
                ("EnumKey", self.enum_key),
                ("EnumValue", self.enum_value),
                ("QueryValueEx", self.query_value),
                ("CloseKey", self.closed.append)):
            mock = patch.object(winreg, name, side_effect=implementation)
            mock.start()
            self.addCleanup(mock.stop)
        temporary = tempfile.TemporaryDirectory(prefix="updater_detection_")
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name) / "Custom Addons"
        self.folder.mkdir()
        self.addon = self.folder / "SomeStuff.apx"
        self.addon.touch()

    def assert_keys_closed(self):
        self.assertEqual(Counter(self.opened), Counter(self.closed))

    def add_key(self, hive, path, values=None):
        handle = (hive, path)
        self.nodes[handle] = dict(values or {})
        self.children.setdefault(handle, [])
        parent, separator, name = path.rpartition("\\")
        if separator:
            siblings = self.children.setdefault((hive, parent), [])
            if name not in siblings:
                siblings.append(name)
        return handle

    def open_key(self, hive, path, wow64_64=True):
        handle = (hive, path)
        if handle not in self.nodes:
            return None
        self.opened.append(handle)
        return handle

    def enum_key(self, handle, index):
        try:
            return self.children[handle][index]
        except (KeyError, IndexError):
            raise OSError("end of fixture keys")

    def enum_value(self, handle, index):
        try:
            name, value = list(self.nodes[handle].items())[index]
        except (KeyError, IndexError):
            raise OSError("end of fixture values")
        return name, value, winreg.REG_SZ

    def query_value(self, handle, name):
        try:
            return self.nodes[handle][name], winreg.REG_SZ
        except KeyError:
            raise FileNotFoundError(name)

    def add_install(self, name, display, location, base=UNINSTALL):
        self.add_key(winreg.HKEY_LOCAL_MACHINE, base)
        self.add_key(winreg.HKEY_LOCAL_MACHINE, base + "\\" + name, {
            "DisplayName": display,
            "InstallLocation": location,
        })

    def add_manager(self, name, include=True):
        self.add_key(winreg.HKEY_CURRENT_USER, USER_ARCHICAD)
        self.add_key(winreg.HKEY_CURRENT_USER, USER_ARCHICAD + "\\" + name)
        manager = USER_ARCHICAD + "\\" + name + r"\Add-On Manager"
        if include:
            self.add_key(winreg.HKEY_CURRENT_USER, manager + r"\Include", {
                "Include Number": 1,
                "#1.": "lan.flat:///" + quote(self.addon.as_posix(), safe="/:"),
            })
        else:
            self.add_key(winreg.HKEY_CURRENT_USER, manager, {
                "Actual Path": str(self.folder),
            })


class RegistryDetectionTests(RegistryFixture):
    def test_install_key_and_display_case_matrix_ac22_to_ac30(self):
        for version in range(22, 31):
            for key_case in SPELLINGS:
                for display_case in SPELLINGS:
                    with self.subTest(version=version, key=key_case, display=display_case):
                        self.nodes.clear()
                        self.children.clear()
                        display = "%s %d R1 RUS" % (display_case, version)
                        self.add_install(
                            "%s %d.0 RUS FULL R1 1" % (key_case, version),
                            display, (r"C:\Example\Archicad %d" % version) + "\\")
                        self.assertEqual(updater.find_archicad_installs(), [{
                            "version": version,
                            "lang": "RUS",
                            "display_name": display,
                            "install_root": r"C:\Example\Archicad %d" % version,
                        }])

    def test_multiple_versions_sorted_and_first_install_kept(self):
        for version in (30, 23, 25, 29):
            self.add_install("Archicad %d primary" % version,
                             "Archicad %d INT" % version, "C:/Primary/%d" % version)
        self.add_install("ARCHICAD 25 secondary", "ARCHICAD 25 RUS",
                         "C:/Secondary/25", base=UNINSTALL_32)
        found = updater.find_archicad_installs()
        self.assertEqual([item["version"] for item in found], [23, 25, 29, 30])
        self.assertEqual(found[1]["install_root"], "C:/Primary/25")
        self.assertEqual(found[1]["lang"], "INT")

    def test_goodies_and_auxiliary_products_not_used_as_installations(self):
        self.add_install("Goodies 29 RUS", "Archicad 29 Goodies Suite RUS", "C:/Goodies")
        self.add_install("BIMcloud", "BIMcloud", "C:/BIMcloud")
        self.add_install("Archicad 29 update", "Update for Archicad 29", "C:/Updater")
        self.assertEqual(updater.find_archicad_installs(), [])
        self.add_install("Archicad 29 FULL", "Archicad 29 INT", "C:/Real")
        self.assertEqual([item["install_root"] for item in updater.find_archicad_installs()], ["C:/Real"])

    def test_empty_and_missing_install_values_are_skipped(self):
        self.add_install("ARCHICAD 25 empty", "ARCHICAD 25 RUS", "  ")
        self.add_install("ARCHICAD 26 missing location", "ARCHICAD 26 INT", "C:/unused")
        del self.nodes[(winreg.HKEY_LOCAL_MACHINE, UNINSTALL + r"\ARCHICAD 26 missing location")]["InstallLocation"]
        self.add_install("ARCHICAD 27 missing display", "ARCHICAD 27 INT", "C:/unused")
        del self.nodes[(winreg.HKEY_LOCAL_MACHINE, UNINSTALL + r"\ARCHICAD 27 missing display")]["DisplayName"]
        self.assertEqual(updater.find_archicad_installs(), [])

    def test_no_registry_roots(self):
        self.assertEqual(updater.find_archicad_installs(), [])
        self.assertEqual(updater.find_registry_custom_addons(29), [])

    def test_custom_include_case_matrix_ac22_to_ac30(self):
        for version in range(22, 31):
            for spelling in SPELLINGS:
                with self.subTest(version=version, spelling=spelling):
                    self.nodes.clear()
                    self.children.clear()
                    self.add_manager("%s %d.0.0 RUS R1" % (spelling, version))
                    self.assertEqual(updater.find_registry_custom_addons(version), [self.addon])

    def test_custom_actual_path_case_matrix_ac22_to_ac30(self):
        for version in range(22, 31):
            for spelling in SPELLINGS:
                with self.subTest(version=version, spelling=spelling):
                    self.nodes.clear()
                    self.children.clear()
                    self.add_manager("%s %d.0.0 INT R1" % (spelling, version), include=False)
                    self.assertEqual(updater.find_registry_custom_addons(version), [self.addon])

    def test_custom_addons_do_not_match_different_or_prefix_versions(self):
        for name in ("Archicad 28.0 RUS", "Archicad 290 RUS", "Other 29 RUS"):
            self.add_manager(name)
        self.assertEqual(updater.find_registry_custom_addons(29), [])

    def test_custom_addon_duplicates_removed_between_case_variants(self):
        for spelling in SPELLINGS:
            self.add_manager("%s 29 RUS" % spelling)
        self.assertEqual(updater.find_registry_custom_addons(29), [self.addon])

    def test_custom_include_missing_or_unrelated_files_are_skipped(self):
        self.add_manager("ARCHICAD 29 RUS")
        include = (winreg.HKEY_CURRENT_USER, USER_ARCHICAD + r"\ARCHICAD 29 RUS\Add-On Manager\Include")
        other = self.folder / "Other.apx"
        other.touch()
        self.nodes[include] = {
            "Include Number": 3,
            "#1.": "lan.flat:///" + quote(other.as_posix(), safe="/:"),
            "#2.": "lan.flat:///" + quote((self.folder / "SomeStuffMissing.apx").as_posix(), safe="/:"),
            "#3.": "lan.dev:///SomeStuff.apx",
        }
        self.assertEqual(updater.find_registry_custom_addons(29), [])

    def test_custom_registry_fallback_reaches_installed_addon(self):
        self.add_manager("Archicad 29.0 RUS")
        inst = {"version": 29, "install_root": "C:/Example/Archicad 29"}
        self.assertEqual(updater.find_installed_addon_any(inst, None),
                         (self.addon, self.folder, []))


class InstallTargetTests(RegistryFixture):
    """Куда ставится SomeStuff, если в версии Archicad его ещё нет."""

    def test_standard_addons_dir_preferred_over_actual_path(self):
        with tempfile.TemporaryDirectory(prefix="updater_install_") as tmp:
            root = Path(tmp)
            addons = root / "ARCHICAD Extensions" / "Add-Ons"
            addons.mkdir(parents=True)
            self.addon.unlink()
            self.add_manager("ARCHICAD 25 RUS", include=False)
            inst = {"version": 25, "install_root": str(root)}
            self.assertEqual(
                updater.find_installed_addon_any(inst, addons)[1], addons)

    def test_actual_path_used_when_addons_dir_missing(self):
        with tempfile.TemporaryDirectory(prefix="updater_empty_") as tmp:
            self.addon.unlink()
            self.add_manager("Archicad 25 INT R1", include=False)
            inst = {"version": 25, "install_root": tmp}
            self.assertEqual(
                updater.find_installed_addon_any(inst, updater.find_addons_dir(tmp))[1], self.folder)

    def test_install_dir_absent_without_addons_and_actual_path(self):
        with tempfile.TemporaryDirectory(prefix="updater_empty_") as tmp:
            inst = {"version": 25, "install_root": tmp}
            self.assertIsNone(updater.find_installed_addon_any(inst, updater.find_addons_dir(tmp))[1])

    def test_actual_path_case_matrix_ac22_to_ac30(self):
        self.addon.unlink()
        for version in range(22, 31):
            for spelling in SPELLINGS:
                with self.subTest(version=version, spelling=spelling):
                    self.nodes.clear()
                    self.children.clear()
                    self.add_manager("%s %d.0.0 RUS" % (spelling, version), include=False)
                    self.assertEqual(updater.find_installed_addon_any({"version": version}, None)[1], self.folder)

    def test_actual_path_ignores_other_versions_and_names(self):
        for name in ("Archicad 28.0 RUS", "Archicad 250 RUS", "Other 25 RUS"):
            self.add_manager(name, include=False)
        self.assertIsNone(updater.find_installed_addon_any({"version": 25}, None)[1])

    def test_actual_path_ignores_missing_directory(self):
        self.add_manager("ARCHICAD 25 RUS", include=False)
        manager = (winreg.HKEY_CURRENT_USER, USER_ARCHICAD + r"\ARCHICAD 25 RUS\Add-On Manager")
        self.nodes[manager]["Actual Path"] = str(self.folder / "removed")
        self.assertIsNone(updater.find_installed_addon_any({"version": 25}, None)[1])

    def test_check_update_offers_install_when_addon_absent(self):
        with tempfile.TemporaryDirectory(prefix="updater_install_") as tmp:
            root = Path(tmp)
            addons = root / "ARCHICAD Extensions" / "Add-Ons"
            addons.mkdir(parents=True)
            remote = {"err": None, "source": "github", "tag": "test-latest",
                      "asset_name": "SomeStuff.AC25.Win.2026-10-22.zip",
                      "url": "https://example.invalid/update.zip", "sha256": None,
                      "commit": "c46bf76", "stamp": "2026-10-22",
                      "label": "2026-10-22", "sub": "коммит c46bf76"}
            with patch.object(updater, "fetch_remote", return_value=remote):
                res = updater.check_update({"version": 25, "install_root": str(root)}, "Test")
            self.assertEqual(res["state"], "not_installed")
            self.assertTrue(res["can_install"])
            self.assertEqual(res["target_dir"], addons)
            self.assertEqual(res["remote"], remote)
            self.assertIn("2026-10-22", res["message"])

    def test_check_update_install_unknown_without_channel(self):
        with tempfile.TemporaryDirectory(prefix="updater_install_") as tmp:
            root = Path(tmp)
            (root / "ARCHICAD Extensions" / "Add-Ons").mkdir(parents=True)
            with patch.object(updater, "fetch_remote", return_value={"err": "HTTP 500"}):
                res = updater.check_update({"version": 25, "install_root": str(root)}, "Release")
            self.assertEqual(res["state"], "not_installed")
            self.assertFalse(res.get("can_install"))
            self.assertIn("HTTP 500", res["message"])

    def test_check_update_install_without_target_dir_skips_network(self):
        with tempfile.TemporaryDirectory(prefix="updater_empty_") as tmp:
            with patch.object(updater, "fetch_remote",
                              side_effect=AssertionError("канал запрашиваться не должен")):
                res = updater.check_update({"version": 25, "install_root": tmp}, "Release")
            self.assertEqual(res["state"], "not_installed")
            self.assertFalse(res.get("can_install"))
            self.assertNotIn("target_dir", res)
            self.assertIn("вручную", res["message"])


APX_BYTES = b"MZ" + b"\x00" * 120 + b"2.01 2026-10-22  #c46bf76\x00"


def make_update_zip(folder):
    path = Path(folder) / "SomeStuff.AC25.Win.2026-10-22.zip"
    with zipfile.ZipFile(path, "w") as archive:
        archive.writestr(updater.ADDON_NAME, APX_BYTES)
    return path


class InstallFlowTests(RegistryFixture):
    """Первичная установка и прежнее обновление на временных папках."""

    def setUp(self):
        super().setUp()
        state_dir = tempfile.TemporaryDirectory(prefix="updater_state_")
        self.addCleanup(state_dir.cleanup)
        mock = patch.object(updater, "STATE_FILE", Path(state_dir.name) / "state.json")
        mock.start()
        self.addCleanup(mock.stop)

    def _patch_download(self, zip_path):
        for mock in (
                patch.object(updater, "get_archicad_processes", return_value=[]),
                patch.object(updater, "resolve_download_candidates", return_value=[
                    ("GitHub", Path(zip_path).name, "https://example.invalid/update.zip", None)]),
                patch.object(updater, "download_file",
                             side_effect=lambda url, dest, progress=None, log_cb=None:
                             shutil.copyfile(zip_path, dest))):
            mock.start()
            self.addCleanup(mock.stop)

    def test_do_update_flow_creates_absent_addon_without_backup(self):
        with tempfile.TemporaryDirectory(prefix="updater_zip_") as ztmp, \
                tempfile.TemporaryDirectory(prefix="updater_addons_") as atmp:
            zip_path = make_update_zip(ztmp)
            addons = Path(atmp)
            target = addons / updater.ADDON_NAME
            version, err = updater.do_update_flow(target, zip_path, None, lambda msg: None, installing=True)
            self.assertIsNone(err)
            self.assertEqual(version, "2.01")
            self.assertEqual(target.read_bytes(), APX_BYTES)
            self.assertEqual([p.name for p in addons.iterdir()], [updater.ADDON_NAME])

    def test_install_update_writes_new_addon(self):
        with tempfile.TemporaryDirectory(prefix="updater_zip_") as ztmp, \
                tempfile.TemporaryDirectory(prefix="updater_addons_") as atmp:
            zip_path = make_update_zip(ztmp)
            addons = Path(atmp) / "Add-Ons"
            addons.mkdir()
            self._patch_download(zip_path)
            res = {"state": "not_installed", "message": "", "info": None, "apx": None,
                   "target_dir": addons, "can_install": True,
                   "remote": {"err": None, "source": "github", "tag": "test-latest",
                              "asset_name": zip_path.name, "url": "https://example.invalid/update.zip",
                              "sha256": None, "commit": "c46bf76", "stamp": "2026-10-22",
                              "label": "2026-10-22", "sub": ""}}
            status, message, info = updater.install_update(
                {"version": 25, "install_root": atmp}, "Test", res, lambda msg: None)
            self.assertEqual(status, "ok")
            self.assertEqual(message, "Установлено: 2.01")
            self.assertEqual(info["version"], "2.01")
            self.assertEqual((addons / updater.ADDON_NAME).read_bytes(), APX_BYTES)
            self.assertEqual([p.name for p in addons.iterdir()], [updater.ADDON_NAME])

    def test_install_update_keeps_backup_for_existing_addon(self):
        with tempfile.TemporaryDirectory(prefix="updater_zip_") as ztmp, \
                tempfile.TemporaryDirectory(prefix="updater_addons_") as atmp:
            zip_path = make_update_zip(ztmp)
            addons = Path(atmp)
            target = addons / updater.ADDON_NAME
            target.write_bytes(b"MZ old build")
            self._patch_download(zip_path)
            res = {"state": "update", "message": "", "apx": target,
                   "info": {"version": "1.77", "date": "2025-10-01", "commit": None},
                   "remote": {"err": None, "source": "github", "tag": "2.01",
                              "asset_name": zip_path.name, "url": "https://example.invalid/update.zip",
                              "sha256": None, "commit": None, "stamp": None,
                              "label": "2.01", "sub": "релиз"}}
            status, message, info = updater.install_update(
                {"version": 25, "install_root": str(addons)}, "Release", res, lambda msg: None)
            self.assertEqual(status, "ok")
            self.assertEqual(message, "Обновление установлено: 2.01")
            self.assertEqual(target.read_bytes(), APX_BYTES)
            backups = [p.name for p in addons.iterdir() if "._old_version_" in p.name]
            self.assertEqual(backups, [updater.ADDON_NAME + "._old_version_1.77"])

    def test_late_file_survives_install(self):
        archive = make_update_zip(self.folder.parent)
        self.addon.write_bytes(b"original")
        _, err = updater.do_update_flow(self.addon, archive, None, installing=True)
        self.assertTrue(err)
        self.assertEqual(self.addon.read_bytes(), b"original")
        self.assertEqual(list(self.folder.iterdir()), [self.addon])

    def test_conflict_across_standard_and_registry(self):
        self.add_manager("Archicad 25 RUS")
        standard = self.folder.parent / "Add-Ons"
        standard.mkdir()
        (standard / updater.ADDON_NAME).touch()
        inst = {"version": 25, "install_root": str(standard.parent)}
        with patch.object(updater, "fetch_remote") as fetch:
            self.assertEqual(updater.check_update(inst, "Test")["state"], "conflict")
            fetch.assert_not_called()

    def test_cli_release_first_install_and_repeat(self):
        root = self.folder.parent
        addons = root / "Add-Ons"
        addons.mkdir()
        target = addons / updater.ADDON_NAME
        archive = make_update_zip(root)
        asset = {"name": archive.name, "browser_download_url": archive.as_uri()}
        releases = [{"tag_name": "2.01", "assets": [asset]}]
        self.add_install("Archicad 25", "Archicad 25 INT", str(root))

        def run(code, *args):
            with patch.object(sys, "argv", ["updater", "--cli", "--ac", "25", *args]), \
                    self.assertRaises(SystemExit) as raised:
                updater.main()
            self.assertEqual(raised.exception.code, code)

        with patch.object(updater, "get_release_channel", return_value=("2.01", None)), \
                patch.object(updater, "_get_releases", return_value=(releases, None)), \
                patch.object(updater, "get_archicad_processes", return_value=[]), patch("builtins.print"):
            run(2)
            run(0, "--install", "--check-only")
            with patch.object(updater, "_dir_writable", return_value=False):
                run(4, "--install")
            asset["name"] = archive.name.replace("AC25", "AC26")
            run(3, "--install")
            self.assertFalse(target.exists())
            asset["name"] = archive.name
            run(0, "--install")
            self.assertEqual(target.read_bytes(), APX_BYTES)
            run(0, "--install")
            target.write_bytes(b"MZ1.77 2025-10-01")
            run(0, "--install")
            self.assertEqual(target.read_bytes(), b"MZ1.77 2025-10-01")
            self.assertEqual(list(addons.iterdir()), [target])


class CliArgumentTests(unittest.TestCase):
    def test_cli_accepts_install_flag(self):
        with patch.object(sys, "argv", ["somestuff_updater.py", "--cli", "--install"]), \
                patch.object(updater, "find_archicad_installs", return_value=[]):
            with self.assertRaises(SystemExit) as raised:
                updater.main()
        self.assertEqual(raised.exception.code, 1)


if __name__ == "__main__":
    unittest.main()
