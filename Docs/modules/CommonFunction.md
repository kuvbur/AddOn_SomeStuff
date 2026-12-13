# CommonFunction — Утилиты

## Checkpoint DIM-01–07 (#379), 2026-12-13

Адресный срез поверх `b2b50b1`: `ceil_mod`: модуль шага, остаток и результат вычисляются в Int64 до сужения. При выходе за диапазон Int32 используется существующая диагностика и насыщение `DoubleToInt32`; граница — аварийная подстановка, не обещание точного кратного. Нулевые n/k сохраняют возврат 0, `ceil_mod_classic` не изменён. Проверены оба потребителя: `DimParse` и `FormatStringFunc::NumToString`. [по коду; офлайн на извлечённых телах]

Проверка: пять полных TU MSVC C++14 `/c /WX`, новых диагностик clangd нет; офлайн SDK25 на извлечённых участках с подменой хоста. Полная сборка APX и нативная приёмка [не проверено]. Существующие координаты symbols/callgraph не обновлялись.


> Хеш коммита: 493caf5 (2026-09-22). Номера строк — определения в `.cpp` (1-based, проверены grep; выборочные).

> Адресная сверка #315: рабочее дерево к `c51ff77`, 2026-11-13, AC25 Windows/C++14; текущий контракт Story ниже проверен по исходникам. Остальные исторические координаты и callgraph не пересобраны.

## Назначение
Общие вспомогательные структуры и функции: чтение/запись свойств, этажи, форматирование, отладочный вывод, QR, строки. [из комментария, CommonFunction.hpp:47-48]

## Файлы
- `CommonFunction.cpp/hpp` (hpp 513 строк)

## Ключевые типы [из комментария]
`Story`/`Stories` — этажи; `FormatString` — параметры округления/формата; `ParamValueData` — унифицированное значение; `ParamValueComposite`/`ParamComposite` — слои конструкции; `ParamValue` — полное описание параметра с ~20 флагами источника (fromProperty, fromGDLparam, fromMaterial и др.); `ProcessWindowGuard` — RAII окна прогресса (InitProcessWindow/CloseProcessWindow, AC27+ ACAPI_ProcessWindow_*); `SuspendGroupsGuard` — RAII режима «приостановить группировку» (AC27+ ACAPI_View_IsSuspendGroupOn/ACAPI_Grouping_Tool, ниже ACAPI_Environment+ACAPI_Element_Tool). [из комментария, CommonFunction.hpp:53-260]

`ParamOptionalVal` содержит `intval = 0` и независимый `hasintval = false`. Флаг позволяет отдельно обозначить заданное числовое значение, включая 0; присваивание одному `intval` автоматически флаг не меняет. В #315 `SyncStringStory` устанавливает флаг только для явного целого литерала, включая 0; для ссылки/собственного этажа оставляет false. `ReadStory` различает ссылку, литерал и собственный API-этаж; блок подготовки зависимости `ParseSyncString` проверяет `!hasintval`. [по коду, CommonFunction.hpp:157–160; отдельный C++14-стенд поля: 10 проверок без отказов, не native; интеграция по коду Sync.cpp:2000–2015,1476–1481 / Helpers.cpp:7428–7464]

## Публичный API (выборка)

`Story` содержит API-индекс `index`, отображаемый номер `ui_index`, `level` и `height` (метры). Конструктор принимает `(index, ui_index, level, height = 0)`. `GetStories()` сохраняет порядок и только реальные этажи; высота каждого — разность следующего и текущего уровней SDK. Для верхнего реального этажа используется дополнительный виртуальный уровень из `API_StoryInfo.data`, сам виртуальный этаж в массив не включается. При `skipNullFloor` отображаемые номера неотрицательных API-индексов увеличиваются на один; `index` сохраняется для существующих геометрических потребителей. [по коду, CommonFunction.cpp:99–121/CommonFunction.hpp:56–66; установленный SDK25 API_StoryInfo.html и Examples/Environment_Control/Src/Environment_Control.c:963–968; #315]

| Функция | .cpp строка | Назначение |
|---------|-------------|------------|
| `GetUnicGuid` | 29 | Оставляет в массиве только уникальные GUID с сохранением порядка [из комментария] |
| `GetStories` | 99 | Читает этажи проекта (индекс–уровень) [из комментария] |
| `TextToQRCode` | 169/231 | Генерация QR-кода из текста [из комментария] |
| `GetSelectedElements2` | 806 | Выбор элементов без чтения настроек (assertIfNoSel, onlyEditable) [из комментария] |
| `GetTypeByGUID` | 897 | Тип объекта по GUID [из комментария] |
| `IsTeamwork` | 1315 | Статус и ID пользователя Teamwork [из комментария] |
| `EvalExpression` | 1336 | Вычисление выражений в `< >`; невычислимое → пустота [из комментария] |
| `UnhideUnlockElementLayer` | 2448/2472/2496? | Снятие скрытия/блокировки слоя (3 перегрузки) [из комментария; строки 3-й не проверены] |
| `DBprnt` / `DBtest` / `msg_rep` | — | Отладочный вывод / тест / сообщение об ошибке [из комментария; строки не проверены] |
| `StringSplt`, `StringUnic`, `UniStringToDouble`, `round_nzero`, `is_equal`, `check_accuracy` | — | Строки и числа [из комментария; строки не проверены] |
| `DoubleToInt32` / `DoubleToInt32RoundUp` | 955 / 991 | Приведение `double` к `Int32` с насыщением на границах диапазона (NaN → 0, вне диапазона → `INT32_MIN/MAX`), сообщение через `msg_rep` [CommonFunction.cpp, проверено grep] |

## Карточки

### `ConvertPolygon2DToAPIPolygon(const Geometry::Polygon2D &, API_Polygon &, API_ElementMemo &) -> GSErrCode` (#298, 2026-11-08)
- Определение: `Sources/AddOn/CommonFunction.cpp:2368`; обратный converter `ConstructPolygon2DFromElementMemo` — :2316. Адресное дополнение поверх `e0dfc7d`; исторические координаты остальной карточки не пересобраны. [по коду]
- Освобождает прежние coords/pends/vertexIDs/parcs перед заполнением нового polygon/memo. Копирует все дуги из `Polygon2DData.arcs[1..nArcs]` в `memo.parcs[0..nArcs-1]`, сохраняя индексы вершин и знак угла. В #298 исправлены только два аргумента `BNCopyMemory`, размеры и смещение `+1` сохранены. [по коду; SDK25 GSRoot/BM.hpp:93 и Geometry/Polygon2DDataConv.h:429–437]
- Побочные эффекты: заменяет перечисленные handles выходного memo; переданный Polygon2D сохраняется. Сам не пишет элементы проекта. Потребители: Roof_Prepare, Slab_Draw и OtdSlab_SetRoofEdgeTrims в `roombook/RoombookDraw.cpp`; также независимый reference в TestMeshFloor.cpp. [по live source; cached callgraph имеет исторические координаты]
- `TestPolygonConversion` проверяет прямой контур, положительную/отрицательную дугу, замыкающее ребро, дуги отверстия, координаты/pends/IDs, повторное использование memo, исходный Polygon2D и обратную конвертацию с площадью. SDK25/C++14 standalone исполняет точные извлечения обоих converters и постоянный suite на реальной Geometry/BM; подменён только вывод DBtest. RED110/22 → GREEN134/0: дополнительные 24 проверки обратной конвертации безопасно пропускались на повреждённых дугах RED. [исполненный SDK-linked стенд]
- Canonical AC25 Windows RelWithDebInfo INT BuildAddOn.py успешен; тестовая TU и registry отдельно скомпилированы MSVC/C++14 с TESTING. Native Create/Change writers, полный TestKit в Archicad, остальные SDK и macOS не проверены. Evidence: Hermes scratch/issue298/. [build и ограничение приёмки]

### `SafeWriteReport(GS::UniString text, bool withDial) -> void` (#264, рабочее дерево)
- Определение: `Sources/AddOn/CommonFunction.cpp:410`; объявление: `CommonFunction.hpp:339`. [по коду после clang-format]
- Принимает готовый текст по значению; удаляет все `%` через `ReplaceAll` из копии и передаёт её в `ACAPI_WriteReport`. Значение `withDial` сохраняется; исходные правила не меняются. Не является вариадической форматной функцией. [по коду]
- `msg_rep` использует обёртку; обе перегрузки `DBprnt` очищают копии строк также перед отладочным форматным выводом. В Roombook/Sync/MEPv1 заменены только авторские вызовы отчёта; api_headers/APICommon не мигрировались по указанию владельца. [по коду]
- Компиляция/runtime не выполнялись по решению владельца; LSP/generated not verified: MCP вернул дерево CommonFunction без новой функции. Падение после исправления не воспроизводилось.

### `UnhideUnlockElementLayer(const API_Guid &elemGuid)`
- Расположение: `Sources/AddOn/CommonFunction.cpp:2448`
- Назначение: если слой элемента скрыт или заблокирован — делает видимым/разблокированным (по GUID → заголовок → индекс слоя). [из комментария, CommonFunction.hpp:467-476]
- Контракт: 3 перегрузки; по SDK ACAPI_Attribute_Get/Set сбрасывает flags & 1 (hidden) и & 2 (locked). [из комментария]
- Побочные эффекты: **меняет атрибут слоя** (видимость/блокировка) — влияет на весь слой. [из комментария]

### `EvalExpression(GS::UniString &unistring_expression) -> bool`
- Расположение: `Sources/AddOn/CommonFunction.cpp:1336`
- Назначение: вычисление выражений в `< >`; что не может вычислить — заменит на пустоту. [из комментария]
- Побочные эффекты: мутирует входную строку. [из комментария]

### `DoubleToInt32(double value, const GS::UniString &modulename, const GS::UniString &info = EMPTYSTRING, const API_Guid &elemGuid = APINULLGuid) -> Int32` (#221)
- Расположение: `Sources/AddOn/CommonFunction.cpp:955`, объявление — `CommonFunction.hpp:428`
- Назначение: приведение `double` к `Int32` с насыщением на границах диапазона. [по коду]
- Контракт: `NaN` → `0`; `value > INT32_MAX` → `INT32_MAX`; `value < INT32_MIN` → `INT32_MIN`; внутри диапазона — усечение к нулю, как при обычном C-касте. Каждый выход за границы (включая `NaN`) выводится через `msg_rep` с `APIERR_BADVALUE`; тип результата не меняется. [по коду]
- Побочные эффекты: запись в отчёт ArchiCAD (`msg_rep`); `elemGuid` добавляется в текст сообщения при ненулевом значении. [по коду]

### `DoubleToInt32RoundUp(double value, ...) -> Int32` (#221)
- Расположение: `Sources/AddOn/CommonFunction.cpp:990`, объявление — `CommonFunction.hpp:437`
- Назначение: то же, что `DoubleToInt32`, но с округлением дробной части вверх — для мест, где прежде каст сопровождался `if (intValue / 1 < doubleValue) intValue += 1`. [по коду]
- Контракт: инкремент выполняется только если результат строго меньше значения **и** меньше `INT32_MAX` — без второй проверки насыщение до `INT32_MAX` переполнило бы переменную. [по коду]
- Побочные эффекты: те же, что у `DoubleToInt32`. [по коду]

Вызывается из: `Helpers.cpp` (`ReadID`, `NumToString`, `ConvertToParamValue` ×3, `ConvertToParamValue(API_Property)` ×3, `ConvertStringToParamValue`, `ConvertDoubleToParamValue`, `ConvertToParamValue(API_IFCProperty)` ×2, `ConvertByFormatString`), `Dimensions.cpp::DimParse`, `Roombook.cpp` ×3, `spec/Spec.cpp` ×3, а также внутри `CommonFunction.cpp` — `ceil_mod_classic` (:1079), `DoubleM2IntMM` (:1093), `DelimTextLine` (:1244), `API_AttributeIndexFindByName` (:2564). [проверено grep по `Sources/AddOn`]


## Зависимости
- `api_headers/*` (APICommon22-29), `Constants.hpp`, `third_party/alphanum.h`, `third_party/exprtk.h`, `DG.h`, `Point2D.hpp` [по include]

## Зависимости (используется в)
Практически все модули [по include]

## Инварианты
- `ProcessWindowGuard` — окно прогресса закрывается автоматически даже при исключении [из комментария, CommonFunction.hpp:214-232]
- `SuspendGroupsGuard` — если режим «приостановить группировку» уже включён (`suspGrp == true`, группировка отключена), guard ничего не делает. Если группировка активна (`suspGrp == false`) — включает режим на время своей жизни и выключает в деструкторе. Если переключение не удалось — восстанавливать нечего, деструктор молчит. `APITool_SuspendGroups` — переключатель On/Off, массив GUID игнорируется. Копирование запрещено. AC22 — заглушка, `APIEnv_IsSuspendGroupOnID` не существует. [из комментария, CommonFunction.hpp:211-253]
