# Состояние документации

## Checkpoint #384 — формат столбца отделки и округление площадей, 2026-12-23

- Поверх `cd51315`: `roombook/Roombook.hpp` (`ColumnFormat::needRound/n_zero/round_step`, `OtdData_GetColumnFormatForTest` под `TESTING`), `roombook/RoombookQuantities.cpp` (`OtdData_GetColumnFormat`, `OtdData_CalcForRoom`, `OtdData_WriteToRoom`, `OtdData_FormatArea`/`OtdData_RoundArea`), тесты `TestCore.cpp`/`TestFunc.cpp/.hpp` (`TestRoomColumnFormatParsing`, `TestRoomAreaNeedRoundRounding`, кейсы площади в `TestRoomMaterialFormatting`). Необязательные части описания столбца, числовой шаг по образцу Spec (`0.1`/`0.5`/`0.01`), вывод по `n_zero`/`round_step`, при `needRound` — округление площади помещения до записи и до суммирования по типам. [по коду]
- Карточки `Roombook` и `TestFunc` дополнены адресно. `symbols.json`/`callgraph.json` не пересобирались и координаты не переякорялись; `source_hashes.json` обновлён только для пяти исходников задачи. `ReNum.cpp` в коммит не включался. [по проверке]
- Проверено статически: `clang-format` по изменённым диапазонам, `git diff --check` чисто, clangd по изменённым файлам — 0 ошибок/предупреждений, `Tools/check_test_registry.py` 110/110/110 OK. Каноническая сборка APX и native-прогон TestKit не выполнялись: активный сеанс отладки Archicad 25/devenv. [по проверке и границам]

## Checkpoint #383 — боковой откос за границей зоны, 2026-12-23

- Поверх `5aac0c3`: `roombook/Roombook.hpp` (поля `OtdOpening::left_clipped`/`right_clipped`), `roombook/RoombookData.cpp` (`Opening_CalculateForWall`, `OtdOpening_CreateReveals`), тесты `TestCore.cpp`/`TestFunc.cpp/.hpp` (`TestRevealOutsideZone`). Боковой откос не строится по границе участка стены зоны; верхний откос и фактическая граница окна сохранены. [по коду]
- Карточки `Roombook` и `TestFunc` дополнены адресно. `symbols.json`/`callgraph.json` не пересобирались и координаты не переякорялись; `source_hashes.json` обновлён только для пяти исходников задачи. [по проверке]
- Офлайн SDK25 на точных извлечённых функциях, одинаковый набор: RED 147/34 → GREEN 167/0; MSVC-сборка стенда и clang-cl `/Zs` TestCore/TestFunc — exit 0, в RoombookData только три прежних unused-variable. Каноническая сборка APX и native-прогон не выполнялись: активный сеанс отладки Archicad 25/devenv. [по исполнению и границам проверки]

## Checkpoint #375 — запрет покрытия слоя, 2026-12-13

- Поверх `bd197a0`: адресная правка `roombook/RoombookData.cpp`, `roombook/Roombook.hpp`, `roombook/RoombookDraw.cpp` и карточки Roombook. `some_stuff_layer_has_finish=Ложь` больше не подставляет покрытие стройматериала: запрет выставляет `OtdMaterial::finish_disabled`, итоговая строка зоны не добавляется, писатели снимают переопределение поверхностей, включая прежнее. Физические слои и их описания сохранены. [по коду]
- `symbols.json`/`callgraph.json` не пересобирались: новая `OtdMaterial_DisableSurfaceOverride` и поле `OtdMaterial::finish_disabled` в generated не занесены, унаследованные координаты не переякорялись. `source_hashes.json` обновлён для четырёх исходников задачи. [границы]
- Офлайн-набор `TestFinalFinishMaterial` на реальных GS SDK25: RED 7042/982 → GREEN 8024/0; каноническая сборка рабочего дерева AC25 Debug успешна (APX `fdf1dd30…`), нативно в Archicad не проверялось. [по коду и сборке]

## Checkpoint DIM-01–07 (#379), 2026-12-13

- Поверх `b2b50b1`: адресные дополнения Dimensions, Propertycache, CommonFunction, Helpers (DimRule), TestFunc. Семантика CheckCustom согласована владельцем.
- Только изменённые контракты и исходные хеши задачи; symbols/callgraph и унаследованные координаты не переякорялись.
- Офлайн SDK25: размерные сценарии 26/21 → 47/0, расширенный набор 79/0, арифметика 91295/8824 → 100119/0. Пять TU MSVC `/c /WX`, новых диагностик clangd нет. APX и нативный прогон не выполнялись.


Регламент: `Docs/tools/UPDATE_PROCEDURE.md`. Правило: `Docs/` правится только перед коммитом, по команде владельца.
Задачи — `IDEA.md`, история — `IDEA_ARCHIVE.md` и git.

## Checkpoint SP-01–05 — Spec

- Поверх `160c8ad`: адресно дополнены `spec/Spec`, `spec/SpecExecutor`, `spec/SpecPlanning` — ограничение подготовки целями, остановка до удаления/записи при отказе создания, сверка совпадений выхода по связям и значениям, счётчики после команды, окно без отмены, диагностика флага. [по коду]
- `symbols.json`: переякорены записи четырёх изменённых TU (Spec, SpecPlanning, SpecExecutor, TestSpec) свежими documentSymbols собственного clangd-сеанса на AC25 compile DB; добавлены `SameSources`/`SameValues`, остальные файлы и порядок сохранены. Callgraph не обновлялся: его рёбра изменения не затрагивают. [по clangd + source]
- Офлайн-проверки SDK25 (51 проверка расчёта, 19 — исполнения), четыре TU MSVC `/c /WX`, отдельный clangd без ошибок. Каноническая сборка APX и native-прогон не выполнялись — открыты в IDEA.md. [границы проверки]
- Унаследованные STALE не исправлялись: `Roombook`, `TestFunc` (описывают `aa92cac`, последний коммит по модулям — `160c8ad`), `spec/Spec_libpart` (`a2a388f` против `b14d889`).

## Checkpoint #375 — итоговый финиш из избранного

- Поверх `afbb78e`: адресно дополнены `Roombook` и `TestFunc` — окончательное покрытие/строка после избранного, запрет для Slab и постоянная регрессия. [по коду]
- Рабочее дерево собрано AC25 Debug; отдельный task-only snapshot проверен MSVC `/Zs`. Native-приёмка остаётся открытой в IDEA.md. Существующие symbols/callgraph и их координаты не обновлялись; полный refresh не выполнялся. [границы проверки]

## Текущий срез — толщина пола зоны (2026-12-12)

- База `4b346bc` + изменения текущего checkpoint: `OtdRoom_SetVerticalRange`, его рабочий caller и `TestZoneFloorThickness`. Карточки `Roombook`/`TestFunc` описывают signed толщину, сохранение прочитанной высоты, повтор и независимость плоскости плиты-родителя. [по коду]
- Собственный свежий clangd MCP собрал documentSymbols трёх изменённых TU и callHierarchy reader/helper/test на неизменном AC25 compile DB. В symbols переякорены 235 существующих записей, добавлены helper и набор; порядок и записи остальных файлов сохранены. [по MCP + source joins]
- В callgraph заменён только адресный район reader/helper/test: 11 унаследованных рёбер заменены 13 свежими; 1-based endpoints/sites проверены. Унаследованные пробелы и остальные stale-срезы этим проходом не исправлялись. [по MCP + source joins]
- Каноническая AC25 Debug-сборка и адресная native-приёмка выполнены до этого docs-прохода, хеши пяти исходников совпали. Границы native-проверки/отказы полного TestKit и оставшийся top link зафиксированы в `IDEA.md`; на docs/commit-проходе хост и APX не менялись. [границы проверки]

## Сейчас — отказ подготовки поверхностей и порядок выключателей (#376/#377/#282), 2026-12-12

- Снимок рабочего дерева поверх `aa92cac`: полный отказ `OtdRoom_BuildSurfaceFinishes` останавливает `OtdRooms_ProcessFinishes` до ведомости и удаления прежней отделки; `Param_SetToBase` проверяет `rawname_element_onoff` до выходов по отсутствию состава; `Param_SetToWindows` проверяет `some_stuff_reveal_onoff` до чтения `frame`/`sill`. Затронуты `RoombookData.cpp` и `TestRoombookGeometry.cpp`/`TestFunc.cpp/.hpp`. [по коду]
- Карточки `Roombook`/`TestFunc` дополнены адресно: новый раздел «Защитные проверки подготовки и выключателей» и порядок проверок; RB-D04 и неблокирующая обработка локальных ошибок не менялись. [по коду]
- Валидация: один неизменный офлайн-набор SDK25 на извлечённых телах — 34 отказа до правки, 589/0 после (после подготовки 36/0, выключатель основания 193/0, откосы 360/0); каноническая сборка AC25 Debug успешна (APX `b92e35e60c5c…`), обе PLN сохранены по SHA-256. Нативная приёмка в Archicad, другие AC/macOS и общий native TestKit — [не проверено]. [по исполнению и сборке]
- `symbols.json`/`callgraph.json` в этом проходе не переякорялись; хеши обновлены `Tools/check_docs.py --update`. Унаследованные STALE/COORD остаются долгом вне среза. [по проверке]

## Предыдущий срез — выключатели плинтусов и расчёт без построения (#374), 2026-12-12

- Снимок рабочего дерева поверх `e5f1f51`: два свойства-выключателя `some_stuff_fin_create_floor_skirting` / `some_stuff_fin_create_ceil_cornice` (только построение, не расчёт), удаление create-гейтов из `FloorSkirtingSegments_Build`, `SkirtingSegments_Build` и `OtdBeam_ProcessFinishes`, `drawing_enabled` для балок отчёта; затронуты `Roombook.hpp`, `RoombookData.cpp`, `RoombookDraw.cpp`, тесты и wiki Finishing/AI-Context. [по коду]
- Карточки `Roombook`/`TestFunc` уточнены адресно: расчёт длин не зависит от create-флагов, но сохраняет проверки наличия/типа/геометрии; добавлен раздел о `TestSkirtingCalculationFlags` и `OtdBeam_ProcessFinishesForTest`. [по коду]
- Валидация: один неизменный извлечённый набор с реальными DTO/GS/Geometry SDK25 — 1248 отказов до правки, 2821/0 после; каноническая сборка AC25 Debug успешна (APX `dbb4516add17…`), build-PLN восстановлен. Нативная приёмка в Archicad и остальные AC/macOS — [не проверено]. [по исполнению и сборке]
- `symbols.json`/`callgraph.json` в этом проходе не переякорялись; хеши обновлены `Tools/check_docs.py --update`. Унаследованные STALE (Spec/Spec_libpart, DISCREPANCIES) и COORD остаются долгом вне среза. [по проверке]

## Предыдущий срез — числовые итоги зоны (#373), wiki и WIP-дельта (2026-12-12)

- Снимок рабочего дерева поверх `32bc310`: числовые итоги зоны (`some_stuff_fin_length_skirting`, `some_stuff_fin_length_cornice`, `some_stuff_fin_area_reveal`), наследование `zoneRel` из избранного (#371, `RoombookDraw.cpp`), правки wiki Finishing/AI-Context, незавершённый ремонт переводчика wiki (#367). [по коду]
- Карточка `Roombook`: добавлен раздел «Числовые итоги зоны» с контрактом `OtdData_WriteRoomTotals` (необязательные rawname, запись до проверки текстовых ролей, нули перезаписывают прежние значения, разные условия подготовки плинтусов и откосов); баннер обновлён под границы проверки `/Zs`. Остальные карточки не пересматривались. [по коду]
- `symbols.json`: перечитан весь блок `RoombookQuantities.cpp` по свежему clangd documentSymbol (9 координат переякорены, добавлен `OtdData_WriteRoomTotals`) и добавлены три поля `OtdRoom`; остальные записи и порядок сохранены. `callgraph.json`: переякорены 55 endpoint-координат этого файла и добавлено ребро `OtdData_AddRoomToMaterialSummary` → `OtdData_WriteRoomTotals`; места вызова остальных рёбер в этом файле не пересчитывались. [по clangd и коду]
- Валидация снимка: MSVC `/Zs` четырёх изменённых TU под `/WX` exit 0; офлайн-проверки новых функциональностей и 59 офлайн-тестов переводчика пройдены. Каноническая сборка APX, нативная запись свойств и общий C++-набор — [не проверено: активный сеанс отладки].
- Хеши обновлены `Tools/check_docs.py --update`; унаследованные STALE/COORD вне среза остаются долгом, `--strict` не объявляется зелёным. [по проверке]

## Предыдущий срез — регистр имени Archicad в Updater (#368, 2026-12-11)

- В `python_scripts/somestuff_updater.py` исправлены три регистрозависимых фильтра установок и Add-On Manager; добавлены постоянные офлайн-тесты и их команда запуска в `python_scripts/Readme.md`. Срез — коммит этого шага поверх `0aa3b93`. [по коду]
- Карточки C++ не описывают эти Python-функции; C++, SDK-контракты, структура C++-модулей и generated-срезы не менялись. Пересборка symbols/callgraph не требуется; хеши C++ совпадают с записанными. [по коду и проверке]
- Офлайн-тесты и локальные сборка/CLI EXE проверены; GUI, обновление пользовательского аддона, компьютер с ранее пропавшей версией и новая hosted CI-сборка — [не проверено].

## Предыдущий срез — общий checkpoint Sync / пол / палитра / Updater (2026-12-06)

- Снимок рабочего дерева поверх `ea38262`: исправления внешнего Material и default-свойства слоя пола, native-only `Finish_ru.html`, архив `Somestuff Updater`. Свежая сборка AC25 Windows Debug успешна; модель Build восстановлена из побайтной резервной копии. Запуска Archicad и нового C++/CEF-прогона не было. [по коду и сборке]
- Карточки `Sync`, `Roombook`, `TestFunc` описывают адресно изменённые контракты; расхождение старого порядка распознавателей закрыто в `DISCREPANCIES.md`. Структура модулей не менялась. [по коду]
- `symbols.json`: 21 сместившаяся координата Sync/TestSync, два адресно переякоренных Roombook-caller и один добавленный `FloorLayer_IsEnabled`; остальные записи и порядок сохранены. Sync/TestSync сверены с MCP, Roombook MCP отклонён как stale и принят только адресный source-join. Унаследованная часть Roombook не является свежим сбором. [по MCP и коду]
- `callgraph.json`: добавлены только пять адресных рёбер (Material/Property/Coord и два caller `FloorLayer_IsEnabled`); сохранённый граф вне этого среза полностью не перепроверялся. [по MCP и коду]
- Хеши обновлены только для трёх реально изменившихся C++-исходников; прочие значения совпадают с HEAD. `check_docs.py` без ошибок; унаследованные STALE/COORD вне нового среза остаются долгом, `--strict` не объявляется зелёным. [по проверке]

## Предыдущий срез — высота поверхности пола для захода в проёмы (2026-12-05)

- Task-only checkpoint: AC25 Windows/C++14, база `e1138f7`; изменены `roombook/RoombookData.cpp`, `roombook/Roombook.hpp`, `tests/TestRoombookGeometry.cpp`, `tests/TestFunc.cpp/.hpp`. [по коду]
- Карточка `Docs/modules/Roombook.md`: добавлены контракт `Floor_GetTopElevation`, поля `MatarialToFavorite::slab_above`/`slab_reference_valid` и правило сравнения порога/стены с физическим верхом пола; потолочный срез сохранён. Остальные карточки не пересматривались. [по коду]
- `symbols.json`: точечный срез двух изменённых файлов — 4 координаты перечитаны по живому исходнику (две функции-гейта), добавлены 2 записи (`Roombook::Floor_GetTopElevation`, `TestFunc::TestFloorTopSurfaceExtensions`); остальные 1179 записей и порядок сохранены. Полный сбор через clangd MCP отклонён: выдача содержала структуру без новых символов (устаревший AST) и теряла 8 полей анонимных пространств — принят только source-join. [по коду]
- `callgraph.json`: 7 endpoint-координат двух гейтов переякорены на живой исходник, добавлены 2 ребра `FloorContour_ExtendToOpening`/`FloorContours_ExtendToCore` → `Floor_GetTopElevation` с проверенными местами вызова; 1337 унаследованных рёбер и порядок сохранены и НЕ из этого сбора. Полнота cross-TU не заявляется. [по коду]
- Валидация: `TestFloorTopSurfaceExtensions` — офлайн SDK25 RED 25/31 → GREEN 56/0 на точных извлечениях production-функций; MSVC `/Zs` четырёх полных TU exit 0; `BuildAddOn.py`/раннер — сборка AC25 Debug success, APX `966cef2b…`. Native update/repeat зоны 300: GUID, `CoreBottom` -0.05 и родитель -0.05 сохранены, площадь 15.516055 → 16.292715969, контур 4 → 16, Slab GUID 7→7. Общий C++-набор (отчёт раннера 44638/804 был прочитан до готовности хоста) и другие AC/macOS — [не проверено]. [по коду + native]

## Предыдущий срез — потолочные сечения стен (2026-12-01)

- Task-only checkpoint: `359f62e`; AC25 Windows/C++14. Обновлён только потолочный контракт Roombook; остальные модульные контракты не пересверены. [по коду]
- MCP напрямую на snapshot: 3 documentSymbols, 4 callHierarchy; raw-ответы и proof manifest сохранены в делегированном docs-evidence. В symbols обновлено 288 записей: RoombookData.cpp — 278, TestRoombookGeometry.cpp — 6, новые поля CeilingWallSource — 4; 895 остальных записей и их порядок сохранены. [по коду]
- Callgraph: 28 принятых точечных рёбер, 13 заменено, 15 добавлено; 1316 унаследованных рёбер и их порядок сохранены. Все координаты артефакта 1-based, columns 0-based. Пустые входящие sites и неподтверждённый внешний endpoint отклонены; полнота cross-TU графа и свежесть сохранённого контекста — [не проверено].
- Source hashes обновлены только для трёх task-only исходников; значения вне scope сохранены. Сборка/исполнение task-only snapshot этим документационным проходом не подтверждаются. [не проверено]
- `Tools/check_docs.py --update` и итоговая проверка выполнены на snapshot: exit 0, ERROR 0; сохранены унаследованные 8 STALE, 56 COORD и 27 несовпадающих source hashes вне scope. `--strict` не заявляется зелёным. [по коду]

## Предыдущий срез — карточки `spec/` переписаны как контракт (2026-11-26)

- Актуализированы шесть карточек `Docs/modules/spec/`: `Spec`, `SpecPlanning`, `SpecExecutor`, `SpecHelpers`, `SpecCompat`, `Spec_libpart`. Изложение переведено на контракт кода: удалены история этапов, номера issue, счётчики прогонов и номера строк. `Spec.md` — 215 КБ → 49 КБ.
- Сверено с исходниками снимка `a2a388f` по всем `spec/*.hpp` и `spec/*.cpp`; входы модуля перепроверены по `SomeStuff_Main.cpp`, `json_commands/SpecCommand.cpp`, `dialogs/BrowserPalette.cpp`.
- Контракт undo приведён к коду: одна транзакция `"Update spec elements"` в `SpecArray`; утверждения о вложенных транзакциях `"Create Spec element"`/`"Writing properties…"` из `SpecExecutor.hpp` не подтвердились и записаны в `DISCREPANCIES.md` (пункты 16–20).
- `Docs/DISCREPANCIES.md`: добавлены расхождения Spec (мёртвое объявление `Spec::GetParamValue`, устаревшие имена транзакций, обоснование «GDL вне транзакции», назначение `SpecChangePlan::create`, ветвь `elementsMod` без причины удаления).
- `symbols.json`/`callgraph.json` в этом проходе не пересобирались: карточки на координаты не ссылаются, срез Spec/Helpers отражает прежний сбор. `source_hashes.json` не обновлялся — исходники `spec/` в рабочем дереве не менялись.
- `python Tools/check_docs.py`: ошибок 0; в карточках `spec/` нет `COORD`; 4 STALE относятся к чужим незакоммиченным правкам (`Roombook.hpp`, `RoombookData.cpp`, `SomeStuff_Main.cpp`).

## Ранее — общий WIP-снимок 2026-11-26

- Актуализированы карточки Roombook, Spec, Spec_libpart, Helpers, Constants, TestFunc и BrowserPalette, а также обзоры и расхождения. Источник — рабочие изменения поверх `51d6928`, замороженные 2026-11-25; это описание кода, не native-приёмка.
- В незатронутых карточках остаётся 56 ссылок `файл:строка`; их миграция — отдельный проход, `--strict` из-за этого хвоста не зелёный gate.
- `symbols.json`: обновлены 620 записей десяти файлов по сохранённым ответам clangd MCP; parent сверил каждое имя с исходником. Остальные 556 записей и их порядок сохранены, они не входят в свежий сбор.
- `callgraph.json`: точечный срез трёх RoomBook и пяти Spec/Helpers anchors; 64 обновлённых ребра проверены по endpoints и местам вызова. Остальные унаследованные рёбра сохранены и могут быть stale. Координаты текущего артефакта — 1-based (`meta.lines`); полнота карты вызовов не заявляется.
- `Spec_libpart` generated-срез **not verified**: MCP вернул устаревший AST, новые кандидаты отклонены. Карточка сверена с живым кодом; унаследованные generated-координаты нельзя считать актуальными.
- Полная дополнительная parent-проверка raw-диапазонов **not verified**: остановлена после двух ложных отказов проверяющего скрипта на объявлениях функций с исключённой из LSP-диапазона точкой с запятой. Source joins выполнены; третьей попытки не было.
- `source_hashes.json` актуализируется штатным `Tools/check_docs.py --update`. Все 10 изменённых TU прошли AC25 Windows/MSVC `/Zs /std:c++14 /WX`; хеши совпадают. Это не сборка APX, не линковка и не native-тест. Артефакты — в архивной записи общего снимка.
- `generate_symbols.py` удалён (clangd-клиент без LSP-хендшейка → regex-скан); символы собираются только через clangd MCP.
- `Docs/lifecycle/` — задуманные стадии сквозной обработки; `finishing-wall` ещё не написан.

## Проверка

```bash
python Tools/check_docs.py            # ошибки путей, номера строк в карточках, STALE
python Tools/check_docs.py --update   # перезаписать source_hashes.json
python Tools/check_docs.py --strict   # STALE и номера строк — ошибка
```

Структура и точки входа: `Docs/REPOMAP.md`, `Docs/ARCHITECTURE.md`.
