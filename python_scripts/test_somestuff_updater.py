#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Офлайн-регрессии поиска Archicad; реестр Windows не изменяется.

Запуск: python -B -m unittest discover -s python_scripts -p test_somestuff_updater.py
"""

import tempfile
import unittest
import winreg
from collections import Counter
from pathlib import Path
from unittest.mock import patch
from urllib.parse import quote

import somestuff_updater as updater


UNINSTALL = r"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall"
UNINSTALL_32 = r"SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall"
USER_ARCHICAD = r"Software\GRAPHISOFT\ARCHICAD"
SPELLINGS = ("ARCHICAD", "Archicad", "ArchiCAD", "archicad")


class RegistryDetectionTests(unittest.TestCase):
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


if __name__ == "__main__":
    unittest.main()
