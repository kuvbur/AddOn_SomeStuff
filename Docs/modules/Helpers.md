# Helpers — Ядро: чтение/запись параметров и свойств

## Checkpoint DIM-01–07 (#379), 2026-12-13

Адресный срез поверх `b2b50b1`: `DimRule.has_round_value` отличает отсутствие числового шага (false) от явно заданного нуля (true, только подсветка). Поле заполняет `DimParsePref`, потребляет `DimAutoRound`. `Helpers.cpp` и политика `pen_original` не изменены. [по коду]

Проверка: пять полных TU MSVC C++14 `/c /WX`, новых диагностик clangd нет; офлайн SDK25 на извлечённых участках с подменой хоста. Полная сборка APX и нативная приёмка [не проверено]. Существующие координаты symbols/callgraph не обновлялись.


> Состояние кода: `51d6928` + незакоммиченные изменения (2026-11-25). AC25 Windows/C++14.

> Адресно проверены `ReplaceProcToBrace` и `hasLibData`; свежие MCP-диапазоны
> `Helpers.cpp` сверены с диском. Остальные разделы — справочное покрытие,
> не полный аудит всех контрактов Helpers; полная карта вызовов [не проверено].

## Назначение
Ядро add-on: чтение из свойств/GDL/IFC/атрибутов/координат/морфов в единый ParamValue и запись обратно; большинство модулей зависят от него. [по коду include-графа]

## Файлы
- `Sources/AddOn/Helpers.cpp/hpp`

## Подстановки формул и распознавание listdata

- `ParamHelpers::ReplaceProcToBrace(expression, fromMaterial)` обходит пары `%...%`, оставляет обычный текст и непарный хвост как есть; пустая пара остаётся `%%`. Непустое имя переводится в нижний регистр и закрывается `}`. Если токен содержит `@` либо `:`, добавляется только `{`, без второго property-префикса. Для нетипизированного имени при `fromMaterial` добавляется `PROPERTYNAMEPREFIX`, иначе только `{`. Типизированное имя не нормализуется в другой источник. [по коду]
- `ParseParamNameMaterial` вызывает `ReplaceProcToBrace(..., true)`, затем `ParseParamName`; таким путём общие `%Имя%` формулы становятся свойствами, а `%@listdata:...%`/`%gdl:...%` сохраняют явно заданный тип. [по коду]
- `hasLibData` независимо проверяет формы `@listdata:elem./prokat./mat./arm./subpos.` и `%elem./%prokat./%mat./%arm./%subpos.`. Наличие постороннего `%` не выключает поиск typed-тегов; открывающая `{` для typed-проверки не требуется. [по коду]
- Свежий адресный MCP: `ParseParamNameMaterial` → `ReplaceProcToBrace`; `ParseGroups`, `SpecValueReader::Read` и `ReadFormula` → `hasLibData`. Это частичный срез, не доказательство отсутствия других callers. [по коду; MCP]
- Проверки текущего gl/listdata-пути перечислены в `spec/Spec.md` и `IDEA.md`: offline SDK25 и синтаксические полные TU не являются APX/native-приёмкой. Полный прогон текущего снимка [не проверено].

## Чтение этажей (#315)

- `ParamHelpers::Read` передаёт `elem_head` в `ReadStory(const API_Elem_Head&, ParamDictValue&)` (`Helpers.cpp`, объявление `Helpers.hpp`). Нового предварительного чтения нет: используется зависимость, подготовленная `ParseSyncString`. [по коду]
- `ParseStoryIndex(const GS::UniString&, int&)` (Helpers.cpp / Helpers.hpp) обрезает внешние пробелы, принимает целый десятичный токен со знаком целиком и только в диапазоне short; ошибки `stoi`, хвост, дробь и переполнение отвергаются. Выход изменяется лишь при успехе. [по коду]
- `ReadStory` сначала сбрасывает `isValid` у Story-записи. Непустая `val.uniStringValue` — канонический ключ уже прочитанной зависимости в том же словаре. При известном `fromPropertyDefinition` допустим только `API_PropertySingleCollectionType`. Принимаются Integer, конечный целочисленный Real (исходный `rawDoubleValue`, либо `doubleValue` только при `!hasrawDouble`) и строгий String через `ParseStoryIndex`; Bool/прочие типы, invalid/missing и выход из short отвергаются. [по коду, Helpers.cpp]
- Ссылка и литерал `optval.hasintval` используют `GetStory(UI-index)`; без ссылки и флага используется `GetStoryByIndex(elem_head.floorInd)` — собственный API-этаж, независимо от UI-смещения. Не найденный этаж не подменяется другим. `level`/`height` преобразуются штатным `ConvertDoubleToParamValue`, возвращаемый bool означает найденный результат. [по коду, Helpers.cpp]
- Поддерживается обычный caller, который заново разбирает правила и готовит зависимости на каждой синхронизации. Повторное чтение уже преобразованного выходного словаря напрямую не является гарантией этого контракта. Нативная приёмка не выполнена. [по коду; граница проверки]

## Ключевые типы [из комментария / по коду, Helpers.hpp]
`SortGUID`/`SortInx` — массивы для сортировки; `OrientedSegments` — отрезки с точкой начала (hpp); `SkipValues` — правила игнорирования (hpp); `DimRule`/`DimRules` — правила округления размеров (hpp).

## FormatStringFunc — формат из формулы [из комментариев]
| Функция | Назначение |
|---|---|
| `GetFormatStringFromFormula` | Разбор формата из формулы |
| `GetFormatString` | Обработка нулей/единиц в имени свойства; удаляет единицы измерения, возвращает строку для NumToString |
| `IsValid` | Проверка строки формата |
| `ParseFormatString` | Извлечение единиц измерения и округления из строки |
| `NumToString` | Число → строка по формату |
| `ReplaceMeters` | Замена в строке формата |

## Топ-уровневые функции [из комментариев]
| Функция | Назначение |
|---|---|
| `GetRuleFromSelected` (2 перегрузки) | Правила из выбранных элементов по имени (+скобки); перегрузка — один элемент |
| `GetElementForPropertyDefinition` | Элементы, в которых видимо свойство |
| `AttachObserver` | Подключение отслеживания изменений (по версиям AC) |
| `CheckElementType` | Тип элемента в активных настройках синхронизации |
| `IsElementEditable` (3 перегрузки) | Доступность элемента для редактирования (модуль/блокировка/резерв); вариант с возвратом типа |
| `GetSelectedElements` (4 перегрузки) | GUID выбранных (+подэлементы/зоны/связанные; с/без чтения настроек) |
| `GetParentGUIDSectElem` | GUID родителя секционного элемента |
| `CallOnSelectedElemSettings` | Вызов функции (Guid, SyncSettings) для выбранных |
| `GetRelationsElement` (3 перегрузки) | Связанные элементы (+зоны/связи; по типу) |
| `CoordNorthAngle` | Ориентация по углу поворота и северу (RUS+ENG текст) |
| `CoordRotAngle` | Угол поворота по началу/концу |
| `CoordCorrectAngle` | Дробная часть угла с точностью |
| `GetPropertyENGName` | Английское имя свойства по локализованному |
| `GetElemState` / `GetElemStateReverse` | Свойство-флаг в описании: нужно ли обрабатывать элемент |
| `hasLibData` | Наличие GDL-компонент в описании |
| `test` | [назначение не установлено — нет комментария; тестовый стублика по имени] |

## PropertyHelpers [по коду, hpp]
`ToString` ×4 — API_Variant/API_Property (± FormatString) → строка. Для AC25+ перечисления читаются без копирования списка допустимых значений; множественный выбор сохраняет порядок определений при поиске выбранных GUID. [по коду Helpers.cpp]

## ParamHelpers — чтение/запись источников [из комментариев]

### Источники чтения
| Функция | Назначение |
|---|---|
| `Read` (2 перегрузки) | Заполнение словаря параметров элемента (± состав конструкции/ListData) |
| `ElementsRead` (2 перегрузки) | То же для множества элементов |
| `ReadProperty` | Чтение значений свойств в ParamDictValue |
| `ReadIFC` | IFC-свойства (до AC29) |
| `ReadClassification` | Данные классификации |
| `ReadAttributeValues` | Слой из заголовка элемента; для Wall/Slab/Roof/Shell считывает активный состав/стройматериал и тип Basic/Composite. Профиль и колонны/балки не обрабатываются (#235). [по коду] |
| `ReadID` | ID элемента |
| `ReadGDL` | GDL-параметр по имени или описанию |
| `ReadMorphParam` | Морф: координаты → словарь |
| `ReadCoords` | Координаты (symb_pos_*; панель CW — центр, колонна/объект — центр+отм., зона — без отм.) |
| `ReadMaterial` | Материалы и состав конструкции; в шаблоне слоя `%structype%` выводит локализованные ядро/отделка/другое по типу текущего компонента. [по коду Helpers.cpp, #312] |
| `ReadFormula` | Свойства с формулами |
| `ReadListData` | GDL COMPONENT-данные |
| `ReadQuantities` | Количества |
| `ReadElementValues` | [назначение не установлено — по имени: значения элемента] |
| `ReadFile` | Поиск значений в файлах: индекс строк по файлу и первой колонке поиска создаётся на время вызова; совпадения проверяются в исходном порядке. [по коду Helpers.cpp] |
| `Components` | «Вытаскивает всё из состава элемента» |
| `ComponentsBasicStructure` | Однородная конструкция |
| `ComponentsCompositeStructure` | Многослойная конструкция |
| `ComponentsProfileStructure` | Сложный профиль (AC24+): повторный `GetAttributeValues` пропускается после успешного чтения того же индекса материала в рамках профиля. [по коду Helpers.cpp] |
| `ComponentsGetUnic` | Уникальные слои |
| `GetAttributeValues` | Данные одного слоя (определение — Helpers.cpp); для чтения определений свойств материала допускает только параметры с `fromAttribDefinition` (рабочее дерево #209, open). Расширение на произвольный `fromPropertyDefinition` отменено. [по коду] |
| `ReadMaterial_ReadAddParam` | Доп. параметры материалов |
| `SubGuid_GetDefinition` / `SubGuid_GetParamValue` | Описания/значения с GUID родителя |
| `GDLParamByDescription` / `GDLParamByName` | Поиск GDL-параметра (только чтение / чтение+запись) |

### Запись
| Функция | Назначение |
|---|---|
| `ElementsWrite` | Запись словаря параметров для множества элементов. На время записи создаёт `SuspendGroupsGuard` — запись в сгруппированный элемент не проходит (ACAPI_Element_ChangeMemo → APIERR_BADPARS), см. #222 |
| `Write` | Запись ParamDictValue в один элемент |
| `WriteInfo` | Запись в информацию о проекте |
| `WriteClassification` / `WriteID` / `WriteAttribute` / `WriteCoord` / `WriteGDL` / `WriteProperty` | Запись в классификацию / ID / атрибуты / координаты / GDL / свойства |

`WriteProperty` (`Helpers.cpp`): если свойство ещё не загружено, уже известное определение добавляется в общую выборку `ACAPI_Element_GetPropertyValues`; поиск определения по имени нужен только при пустом GUID. Оба пути после загрузки проходят через существующий пакетный `ACAPI_Element_SetProperties`. [по коду Helpers.cpp; read-back AC25 #223]

`WriteAttribute` (#235): прежняя запись слоя через `API_AttributeIndexFindByName` сохранена; чтение только Layer не запрашивает полный `API_Element`, поэтому `Read` переносит полученный `elem_head` в `element.header` перед `ReadAttributeValues` — иначе теряется GUID/слой. Для Wall/Slab/Roof/Shell разрешены только Basic ↔ Composite, не профиль. `Composite`/`BuildingMaterial` ищутся в кэше по имени (текст) либо индексу (число); выбранный индекс и пригодность состава для типа элемента проверяются через `ACAPI_Attribute_Get` и `APICWall_For*` до изменения. `CompositeType` принимает «многослойка» и «строительный материал» только при наличии валидного сохранённого индекса соответствующего атрибута. Пустое/невалидное значение не меняет конструкцию; колонны, балки и стены в режиме Profile пропускаются. Если одновременно заданы оба атрибута, приоритет у `Composite`. Изменение модели через `ACAPI_Element_Change`; runtime именно этих правил пока **not verified**. [по коду Helpers.cpp, DevKit-25]

### Преобразования ParamValue [из комментариев]
`NameToRawName`  — имя → rawname (скобки); `GetRawnamePrefixByTypeInx`/`GetTypeInxByRawnamePrefix`  — префикс источника; `SetParamValueSourseByName`  — источник по rawName; `SetArrayByRawname` ; `ReplaceParamInExpression`  — подстановка значений; `GetParamValueForElements` ; `ReplaceProcToBrace` ; `ParseParamNameMaterial`  — имена в %% ; `ParseParamName`  — имена в {}; `AddValueToParamDictValue` ; `needAdd` ; `AddParamValue2ParamDict`  и `AddParamValue2ParamDictElement` ×2 ; `CheckIgnoreVal` ; `CompareParamValue` ; `AddParamDictValue2ParamDictElement` ; `AddProperty` ; `AddBool/Length/Double/StringValueToParamDictValue` ; `CompareParamDictValue` ×2 ; `CompareParamDictElement` ; `Array2ParamValue` ; конвертации `ConvertToParamValue` — GDL, свойство, определение, IFC, строка, int, double ; `ConvertBoolToParamValue` ; `ConvertAttributeToParamValue` ; `SetrawNameFromProperty` ; `ConvertToParamValue_CheckAttrib` ; `ConvertByFormatString` ; `GetUnitsPrefix` ; `SetUnitsAndQty2ParamValueComposite` ; `ToString` ×4 — ParamValue, API_Variant/Property ; `isEng`-независимые единицы.

### Прочее
`ACAPI_Attribute_GetAttributesByType` (inline, до AC27) — обёртка GetNum+Get.

### Приведение double к целым — #221
Все приведения `double` → `Int32` из данных проекта идут через `CommonFunction::DoubleToInt32` / `DoubleToInt32RoundUp` (насыщение на границах диапазона + сообщение через `msg_rep`): `ReadID`, `NumToString`, `ConvertToParamValue` (GDL/строка/угол), `ConvertToParamValue(API_Property)`, `ConvertStringToParamValue`, `ConvertDoubleToParamValue`, `ConvertToParamValue(API_IFCProperty)`, `ConvertByFormatString`. [по коду, Helpers.cpp]

Не охвачены и остаются прямыми кастами там, где диапазон гарантирован кодом выше, а не данными: нормализованный угол направления (`CoordNorthAngle`, `dir %= 8` сразу после приведения) и индексы `API_AttributeIndex` (`ComponentsCompositeStructure`, `GetAttributeValues`). [по коду Helpers.cpp]

## Операторы сравнения [по коду, hpp]
`operator+` (ParamValueData), `operator==`/`!=` (ParamValue), `operator==` (API_Variant, SingleVariant, ListVariant, SingleEnumerationVariant, MultipleEnumerationVariant <AC25, PropertyGroup, PropertyDefinition, Property), `Equals` (PropertyDefaultValue, PropertyValue).

## Зависимости
- `ClassificationFunction.hpp`, `CommonFunction.hpp`, `dialogs/SyncSettings.hpp`, `spec/Spec_libpart.hpp`, `StringConversion.hpp` [по include]

## Зависимые модули
Sync, Summ, Spec, ReNum, Dimensions, Roombook, MEPv1, Propertycache, pk/*, dialogs/* [по include]

## Инварианты и подводные камни
- `ParamValueComposite::structype` несёт **тип слоя**, а не флаги SDK: только `0`,
  `APICWallComp_Core` или `APICWallComp_Finish`. Сырые флаги (`API_CompositeQuantity.flags`,
  `API_CWallComponent.flagBits`) нормализует `LayerStructype (short flags)` — вызывать при
  каждом чтении флагов. Маска `~0x0F` неприменима: `APICWallComp_Core == APICWall_ForSlab
  == 0x02`. Проверять `Core` раньше `Finish`, как в примерах SDK. Сентинел `-1`
  (`roombook/RoombookData.cpp`, «слой не ядро») с этим набором не пересекается [проверено, #248; путь актуализирован после рефакторинга roombook 2026-10-30]
- `ReadQuantities`: для `API_ProfileStructure` длинный путь — **основной**, не запасной.
  Профиль задаёт порядок слоёв расстоянием от начала (`rfromstart`), а состав приходит в
  порядке компонентов ArchiCAD, поэтому сопоставление по номеру слоя неприменимо;
  признак — `longWayIsMain`, сообщение «Old method» для профиля не печатается [проверено, #248]
- `ReadQuantities`: длинный путь, как и короткий, читает только композиты со всеми слоями
  (`composite_pen <= 0`) и переносит `unit`/`kzap` из уже найденного `qtyPtr` перед
  `SetUnitsAndQty2ParamValueComposite`. Без переноса `kzap` количество считалось с
  `kzap = 1` — на кирпиче с запасом 2,5 это занижало объём в 2,5 раза
  [проверено на модели, #248]
- `ReadQuantities` длинный путь: `break` после первого непустого композита — проектное
  решение, не дефект; при нескольких заполнениях с `composite_pen < 0` остальные молча
  игнорируются [решение владельца 2026-10-02, не чинить]
- `ConvertToProperty` — TODO «Переписать всё под запись ParamValue» [из комментария, hpp]
- Мемо: все 7 объявлений `API_ElementMemo` в Helpers.cpp — `= {}` (проверено, DISCREPANCIES #7) [проверено]
- Дубликат `CompareParamDictValue` (hpp и 443 — два одинаковых объявления) [по коду — кандидат в ревью]
