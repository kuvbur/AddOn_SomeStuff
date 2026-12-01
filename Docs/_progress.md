# Состояние документации

Регламент: `Docs/tools/UPDATE_PROCEDURE.md`. Правило: `Docs/` правится только перед коммитом, по команде владельца.
Задачи — `IDEA.md`, история — `IDEA_ARCHIVE.md` и git.

## Сейчас — потолочные сечения стен (2026-12-01)

- Task-only snapshot: `b14d889` + незакоммиченный потолочный срез; AC25 Windows/C++14. Обновлён только потолочный контракт Roombook; остальные модульные контракты не пересверены. [по коду]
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
