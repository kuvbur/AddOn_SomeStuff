# REPOMAP — Карта репозитория

> Обновлено 2026-11-25 для рабочего WIP-снимка поверх `51d6928`. Структура и compile DB сверены с диском; область свежего сбора символов и частичного графа вызовов указана в `Docs/_progress.md`. Полнота остального generated-корпуса не подтверждена.

## Корень
`D:/SomeStuff_addon` — git repo. Код и документация ведутся в `master`; создание новых веток запрещено (`AGENTS.md` §11). [по правилам проекта]

## Структура

```
D:/SomeStuff_addon/
├── Sources/AddOn/              # C++ source (ВСЕ исходники здесь)
│   ├── SomeStuff_Main.cpp/hpp  # Entry point
│   ├── Helpers.*               # Core helpers
│   ├── Propertycache.*         # Property cache
│   ├── Sync.*                  # Sync & monitoring
│   ├── Summ.*                  # Property summation
│   ├── ReNum.*                 # Renumbering
│   ├── Dimensions.*            # Dimensions (pen_original: строки 49/184 — DO NOT FIX, AGENTS.md §16)
│   ├── roombook/               # Finish schedule: Roombook (оркестратор),
│   │                            #   RoombookData (чтение + surface-pipeline),
│   │                            #   RoombookDraw/RoombookQuantities (писатели) — .cpp,
│   │                            #   + Roombook/RoombookConstants/CoordinateSearchCache/
│   │                            #   FloorCoreGeometry/RoomAnalyticGeometry (.hpp)
│   ├── ClassificationFunction.*# Auto-classification
│   ├── MEPv1.*                 # MEP
│   ├── CommonFunction.*        # Utils
│   ├── tests/                 # Local tests (TESTING only)
│   │   ├── TestFunc.*         # Registry of suites + TestKit backend
│   │   ├── TestKit.*          # Report file, counters, SMSTF_TEST filter
│   │   └── Test{Spec,Sync,Param,Format,Renum,Core,Util}.*
│   ├── dialogs/                # DG dialogs, HTML interface
│   │   ├── BrowserPalette.*    # Palette + JS bridge
│   │   ├── SyncSettings.*      # Settings (SyncSettings.dat)
│   │   ├── OtherDbDialog.*     # Choose DB/story for linked elements (#210)
│   │   ├── DG4rule.*
│   ├── json_commands/          # ArchiCAD JSON commands, AC25+ (#205/#206/#207/#208/#213)
│   │   ├── CommandBase.*, JsonCommandRegistrar.*
│   │   ├── RoomBookCommand.*, SpecCommand.*, SyncAllCommand.*, HealthCommand.*
│   │   └── How JSON Commands work.md
│   ├── spec/                   # Spec engine (Spec.*, SpecPlanning.*, SpecHelpers.*, Spec_libpart.*)
│   ├── pk/                     # Automation, reset, revision
│   ├── api_headers/            # AC API headers
│   └── third_party/            # qrcodegen
├── Sources/AddOnResources/     # Resources (RFIX/HTML/Interface_ru.html)
├── Sources/MacDarkModeIcon/    # macOS assets
├── Test_file/                  # AC test PLN files (DO NOT EDIT normally)
├── Tools/
│   ├── BuildAddOn.py           # Build/config script
│   ├── CMakeCommon.cmake       # CMake config
│   ├── CompileResources.py     # Resource compiler
│   ├── test_html.ps1           # HTML test (run after every Interface_ru.html edit)
│   ├── restart_archicad_for_test.ps1  # Final build + AC launch + JSON tests
│   └── AddOn.grc.in            # Resources (IDs, RU/EN strings)
├── Docs/
│   ├── _progress.md           # Состояние работ по документации (единственный источник resume)
│   ├── ARCHITECTURE.md         # Architecture overview
│   ├── REPOMAP.md              # This file
│   ├── DISCREPANCIES.md        # Comment/code mismatches
│   ├── SEQUENCES.md            # 11 sequence diagrams (Mermaid)
│   ├── modules/                # Per-module cards (26 файлов; корень + spec/,
│   │                            #   dialogs/, third_party/;
│   │                            #   dialogs/OtherDbDialog — описан в карточке Sync.md, #210)
│   ├── tools/
│   │   └── UPDATE_PROCEDURE.md  # Doc update procedure
│   └── _generated/
│       ├── symbols.json         # Символы, строки 1-based; свежий срез — в _progress.md
│       └── callgraph.json       # Частичный граф; непересобранные рёбра могут быть stale
├── compile_commands.json       # LSP compile commands (53 записи, AC25; не коммитится)
├── config.json                 # Build config
├── CMakeLists.txt              # CMake entry
├── package.json                # npm package
└── AGENTS.md                   # Repo rules
```

## Модули и файлы (сводка)

| Каталог | Назначение | Файлы |
|---------|-----------|--------|
| Core | Entry point, helpers, properties | SomeStuff_Main, Helpers, Propertycache, Sync, CommonFunction |
| Data | Суммирование, перенумерация, отделка | Summ, ReNum, roombook/ |
| Rules | Спецификации, авто-классификация, MEP | spec/, ClassificationFunction, MEPv1 |
| Automation | Выравнивание, сброс, ревизии | pk/ (AutomateFunction, ResetProperty, Revision) |
| UI | Dialogs, palette, HTML interface | dialogs/ (BrowserPalette, SyncSettings, OtherDbDialog, DG4rule) |
| JSON commands | HTTP/JSON API AC25+ | json_commands/ (CommandBase, JsonCommandRegistrar, RoomBook, Spec, SyncAll, Health) |
| Tests | TESTING-тесты | tests/ (TestFunc, TestKit, TestSpec/Sync/Param/Format/Renum/Core/Util) |
| Third-party | Embedded libraries | third_party/qrcodegen |

## Статистика (из текущего compile_commands.json, 2026-11-25, AC25)
- Всего записей: 53; из них 50 с расширением `.cpp`, остальные 3 — служебные записи. [по файлу]
- `.cpp`: корень 10, `dialogs/` 4, `json_commands/` 6, `pk/` 3, `spec/` 6, `tests/` 16, `third_party/` 1, `roombook/` 4. [по файлу]
- В `roombook/` на диске 9 файлов: 4 `.cpp` и 5 `.hpp`; в `Docs/modules/` 26 карточек. [по файлам]
- Compile DB не пересоздавалась для этого снимка и не включается в git. Наличие записи не подтверждает сборку или native-приёмку. [по файлу; не проверено исполнением]

## Изменения с предыдущей ревизии карты (2026-10-30, коммит `b199125`)
- `roombook/` сжат до 9 файлов (4 .cpp + 5 .hpp): surface-модули (`RoomSurfaces`/`Candidates`/`Partition`/`Finish`) слиты в `RoombookData.cpp`; писатели вынесены в `RoombookDraw.cpp` (2745 стр.) и `RoombookQuantities.cpp` (584 стр.).
- `symbols.json` полностью пересобран по диску (1128 записей, 47 файлов; roombook-файлы — clangd MCP + дисковая привязка строк после `b199125`).
- `callgraph.json` roombook-срез пересобран (807 рёбер из 1329; входные рёбра `MenuCommandHandler`/`RoomBookCommand::Execute`/`RoomBookGetFavoritesCommand::Execute` добавлены явно); не-spec срезы — прежнего прогона, 140 известных устаревших рёбер (`meta.known_stale_non_spec`).
- `dialogs/CommandHelpers` удалён (коммит `485072d`): `ParsePropertyDescriptionToRules` перенесён в `Propertycache.cpp:1344`; карточка `Docs/modules/dialogs/CommandHelpers.md` удалена.
- `compile_commands.json` (AC25): 54 записи; `tests/` 10 → 15 (`TestMeshFloor`, `TestFinishReuse`, `TestRoombookGeometry`, regression-файлы под `#ifdef`).
- `Helpers.cpp` — фильтр `GetAttributeValues` возвращён к `fromAttribDefinition` (включён в `b199125`; #209 — открыт).
