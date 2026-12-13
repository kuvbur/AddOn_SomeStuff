# spec/Spec — движок спецификаций

> Состояние кода: `160c8ad` (2026-12-12); правки Spec по ревью SP-01–05 незакоммиченные. AC25 Windows/C++14; отличия по версиям AC отмечены в тексте.
> Карточка описывает контракт кода, а не приёмку: сборка APX и native-прогон этого снимка не заявлены.
> Номера строк не держим: координаты символов — только в `Docs/_generated/symbols.json`. Проверка актуальности — `python Tools/check_docs.py`.

## Назначение

Модуль строит спецификацию по правилам: читает описания правил из свойств элементов, отбирает источники, группирует их в строки, сверяет строки с ранее размещёнными объектами и создаёт/изменяет/удаляет элементы спецификации. Разбор описания и расчёт модель не меняют; к модели обращаются только этапы исполнения. [по коду]

## Файлы модуля

| Файл | Ответственность |
|---|---|
| `Sources/AddOn/spec/Spec.cpp/.hpp` | Оркестрация запуска, разбор описания правила, зависимости чтения, расчёт строки (`PlanRuleRows`), публичный API, read-only проверка правила |
| `Sources/AddOn/spec/SpecPlanning.cpp/.hpp` | Вклад одного источника (`RuleContribution`), раскладка вклада в строку, округление итоговых сумм, сверка с существующими строками |
| `Sources/AddOn/spec/SpecExecutor.cpp/.hpp` | Этапы с моделью: `PlaceElements` (создание, группировка, GDL) и `WriteSpecProperties` (удаление, запись свойств) |
| `Sources/AddOn/spec/SpecHelpers.cpp/.hpp` | Шаг сетки размещения, дамп значений элемента, общая сборка словаря записи строки (`BuildRowParamToWrite`) |
| `Sources/AddOn/spec/SpecCompat.cpp/.hpp` | Имена полей ответа/входа non-interactive запуска, `StatusText`, проверка формы контракта |
| `Sources/AddOn/spec/Spec_libpart.cpp/.hpp` | Разбор сметных данных библиотечных элементов (listdata) — карточка `Docs/modules/spec/Spec_libpart.md` |

Зависимости по include: `Helpers.hpp` (через `Spec.hpp`), `Sync.hpp`, `Propertycache.hpp`, `dialogs/DG4rule.hpp`; сметные типы приходят из `CommonFunction.hpp` через `Spec_libpart.hpp`. [по include]

## Ключевые типы

| Тип | Назначение |
|---|---|
| `GroupSpec` | Описание группы внутри правила: `unic_paramrawname`, `out_paramrawname`, `sum_paramrawname`, `flag_paramrawname`, `is_Valid`, `fromMaterial`, `fromLibData`, `n_layer` [из комментария, Spec.hpp] |
| `SpecRuleRunState` | Состояние одного запуска: `elements` (источники), `selected`, `destinationReady`, `destinationParamGuidName`, `exsist_elements` (найденные ранее созданные строки) [по коду] |
| `SpecRule` | Определение правила: `rule_name`, `groups`, выходные и суммарные имена, `sum_rounding_step` (0 — шаг не задан), `subguid_*` (маркер связи), `rule_definitions`, `favorite_name`, `parseValid`/`parseError`, флаги политики `delete_old`/`stop_on_error`/`only_visible`/`isKM`/`isKZH`, `IsRunnableForRun ()` [по коду] |
| `ParseError` | Причина отказа разбора описания — задаётся только парсером [по коду] |
| `SpecReadContext` | Три словаря одного запуска: `read`, `composite`, `listData` [по коду] |
| `SpecValueReader` | Read-only доступ к значению: `context` + `Read (elemguid, rawname, pvalue, n_layer)` [по коду] |
| `OutputSlot` / `OutputSlots` | Слот схемы строки: имя, значение, `isSum`; порядок — сначала выходные, затем суммы [по коду] |
| `Element` / `ElementDict` | Итоговая строка (владелец `out_slots`, `elements`, `exs_guid`, `subguid_*`, `favorite_name`) и словарь строк по ключу уникальных значений [по коду] |
| `SpecChangePlan` | Наблюдатель решений сверки: `removals` с причиной, `update`, `create`, `unchanged`, `deleteOld`, счётчики полноты, `Matches ()` [по коду] |
| `SlotBinding` / `GroupSlotBinding` | Привязка полей группы к слотам схемы, готовится один раз до цикла по элементам [по коду] |
| `RuleDependencies` | Объявленные зависимости правила: `read` и `write` [по коду] |
| `PlaceSourceInfo` | Источник чтения назначения: свойства, имя, `favoriteFound`, `fromDefaultElem` — признаки различаются намеренно [по коду] |
| `RuleFlagCheck`, `RuleFlagStatus`, `RuleFlagOrigin` | Состояние флага правила без схлопывания «недоступно»/«не вычислено» в `true` [по коду] |
| `RuleCheckResult` | Результат read-only проверки правила по GUID свойства [по коду] |
| `SpecRunResult`, `SpecStageCounters`, `SpecPrepareStage`, `SpecRuleStats`, `SpecMessage`, `SpecElementDump` | Результат запуска: счётчики этапов, этап отказа подготовки, статистика и сообщения по правилам, дампы элементов [по коду] |
| `MissingField`, `ContributionStatus`, `RuleContribution`, `RowAddition` | Вклад одного источника и исход его раскладки в строку (`SpecPlanning.hpp`) [по коду] |

## Формат описания правила

Общий вид (после нормализации): `Spec_rule{<критерий>; g(...); ...; s(...)}` — критерий (имя избранного) отделяется первой точкой с запятой, далее группы `g()/gl()/gm()` и выходная схема `s()`. Группа: `g(U1,U2,U3; P1,P2,P3; F; Q1,Q2)` — уникальные поля, выходные поля, флаг, суммируемые поля. [по коду]

### Нормализация (`NormalizeRuleDescription`)

Убирает переводы строк, CR и табуляцию; схлопывает двойные пробелы (шесть проходов — действующее ограничение); подтягивает пробелы к `{`, `}`, `;`; убирает пробел перед `g(`, `gl(`, `gm(`, `s(`. Затем переписывает вызовы во внутренние маркеры: `g(` → `g@@`, `gl(` → `g@@libdata@`, `s(` → `s@@`, `)s` → `@@s`, `)g` → `@@g`, `))` → `)@@`, `gm(` → `g@@Material_all@`. Порядок замен значим и обязан сохраняться. Исходную строку функция не изменяет. [по коду]

### Политика правила (`ApplyRulePolicy`)

Имя проверяется в нижнем регистре по месту подстроки `pec_rule`, а не по префиксу целиком, поэтому вхождение в любой части строки тоже даёт политику. Ветвление: `v2` перед `v3`, `v3` перед `KM`/`KZH`, побеждает первое совпадение. [по коду]

| Маркер | Что включает |
|---|---|
| `pec_rule_v2` | `delete_old = true` |
| `pec_rule_v3` | `delete_old = true`, `stop_on_error = false`, `only_visible = false` |
| `pec_rule_km` / `pec_rule_kzh` | `isKM`/`isKZH`, затем перекрывают политику: `delete_old = false`, `stop_on_error = false`, `only_visible = true` |

### Добавление правила (`AddRule`)

Описание нормализуется, обрезается по первой `}`, содержащей `pec_rule` (хвост отбрасывается), ключом словаря служит текст внутри первых `{}`. Если ключ уже есть, повторное описание только дописывает элемент в `runState.elements` (при `parseValid` и заданном `elemguid`) и правило не пересобирает. Новое правило получает `rule_name`, `subguid_paramrawname`, `subguid_rulevalue` (полное имя свойства через `GetPropertyFullName`) и `rule_definitions`. Правило кладётся в словарь **и при отказе разбора** (`parseValid = false`, сообщение `Rule is not valid: <имя> (<причина>): <исходное описание>`), чтобы не обрабатывать его дважды. [по коду]

### Разбор (`GetRuleFromDescription`)

1. Применяется политика (`ApplyRulePolicy`).
2. Отбрасывается хвост после первой `}`, содержащей `pec_rule`.
3. Критерий — текст от `{` до первой `;`; кавычки снимаются, результат пишется в `favorite_name`, критерий удаляется из строки.
4. Строка режется по `s@@`; меньше двух частей — `NoSummary`.
5. `ParseOutputSchema` разбирает часть после `s@@`, `ParseGroups` — часть до неё.
6. Финальные проверки идут каскадом и не прерываются: пустая `groups` → `NoGroupsAccepted`, пустые выходные имена → `EmptyOutputSchema`, пустые суммы → `EmptySumSchema`. Поэтому в `parseError` остаётся **последняя** сработавшая причина. [по коду]

### Группы (`ParseGroups`, `ExpandGroup`)

- Разбивка по `g@@`; отсутствие маркера → `NoGroupMarker` (при текущем `StringSplt` недостижимо, оставлено защитой).
- Тип группы: маркер `Material_all@` → `fromMaterial`; `libdata@` либо семейства `%elem./%arm./%mat./%prokat./%subpos.` в теле (`hasLibData`) → `fromLibData`.
- Тело режется по `;`, меньше двух частей → `GroupNotSplit`. Части: 0 — уникальные, 1 — выходные, 2 — флаг, 3 — суммы.
- Часть 0 из одного пустого значения (пустая строка либо `-`, `"-"`, `""` в кавычках, одиночный пробел) означает «уникальные = выходные».
- Имена чистятся от `@`, `%` (кроме материальных и listdata-групп), `{}`, пробелов; в части 1 одиночный `-` превращается в пустое имя.
- Суффикс `[N]` задаёт число строк массива: берётся минимум по всем `N`, допустимо 1..`max_group_mat`, иначе 10.
- Имя с `%` в материальной группе становится формулой `{@material:layers_auto,all;<выражение>}`; в listdata-группе — `{@formula:%@listdata:<семейство>.<поле>...}`, и `<>` добавляется только если в выражении нет ни `<`, ни `>`.
- Недостающие суммируемые поля дополняются литералом `"1"` до размера схемы (с сообщением «проверить число параметров количества»).
- `ExpandGroup` при `min_row > 0` разворачивает группу в `min_row` групп, подставляя `@arr_<j>_<j>_1_1_<ARRAY_UNIC>` вместо суффикса `[N]` во все четыре набора полей. Иначе группа сверяется со схемой: несовпадение числа выходных или суммарных полей делает группу невалидной (`APIERR_BADINDEX`), а валидная материальная группа размножается на `max_group_mat` слоёв, listdata — на `max_group_lib`, обычная остаётся одна. Оба лимита равны 50, слои 0..49. [по коду]

### Выходная схема (`ParseOutputSchema`)

`s(Pn1,...; Qn1,...)` — две обязательные части и необязательная третья «шаг округления». Число частей меньше двух или больше трёх, а также пустая первая или вторая часть → `OutputPartCount`. Шаг отвергается при длине ≥64, наличии пробелов/CR/LF, нечисловом, не конечном или неположительном значении → `InvalidRoundingStep`; иначе пишется в `sum_rounding_step`. Имена чистятся от `%`, `@`, `{}` и пробелов, суффикс `[N]` срезается и отбрасывается, пустые имена пропускаются. [по коду]

### Причины отказа (`ParseError`, `ParseErrorText`)

`None`, `NoGroupMarker`, `GroupNotSplit`, `OutputPartCount`, `NoSummary`, `NoGroupsAccepted`, `EmptyOutputSchema`, `EmptySumSchema`, `InvalidRoundingStep`. Текст строит `ParseErrorText`; описание правила вызывающий подставляет сам. [по коду]

## Готовность правила к запуску

Три независимых признака, каждый пишется своей стадией: `parseValid` (разбор описания, снимается только парсером), `runState.selected` (выбор пользователем в `SpecDG` либо перечисление в `ruleNames`), `runState.destinationReady` (у назначения нашлись все выходные свойства и суммы). Запуск проверяет `IsRunnableForRun () = parseValid && selected && destinationReady`. [по коду]

- `subguid_paramrawname` — неизменяемый маркер из описания; найденное у избранного свойство пишется в `runState.destinationParamGuidName` (`ResolveFavoriteLinks`). Обход ведётся по отдельному поисковому маркеру, который после успешного разрешения заменяется найденным именем, поэтому выбирается первое подходящее свойство, а определение правила не подменяется результатом.
- `runState.exsist_elements`: при пустом отборе — присваивание найденного списка, при непустом — дописывание без очистки. Это правило заполнения менять нельзя.
- `SpecDG` показывает только правила с `parseValid && selected`, поэтому пользователю видно меньше правил, чем в словаре. [по коду]

## Зависимости и чтение

`CollectRuleDependencies` перечисляет зависимости, не обращаясь к модели: пропускает материальные и listdata-группы с `n_layer > 0` (остальные слои читают то же самое), добавляет имя флага **до** проверки `is_Valid` (элементы невалидной группы всё равно отбрасываются по флагу), затем уникальные, суммируемые (кроме литерала `"1"`) и выходные имена; `write` — выходные имена и суммы схемы. [по коду]

`BuildReadParamDict` разворачивает имена в словарь одного элемента: обычное имя добавляется как есть; материальное имя разбирается `ParamHelpers::ParseParamNameMaterial`, к словарю добавляются `MAT_SOME_STUFF_TH`, `MAT_SOME_STUFF_UNITS`, `MAT_SOME_STUFF_KZAP` и `sync_name0..19`, а само выражение кладётся как значение с `composite_pen = -2`, `fromQuantity`, `fromMaterial`; формула снимает только внешний префикс `{@formula:` и последнюю `}`, внутренние теги остаются целыми. `GetParamToReadFromRule` сливает запросы всех правил в общие словари запуска (`AddParamDictValue2ParamDictElement` не трогает уже набранное). [по коду]

`SpecValueReader::Read` — единственное место, где решается «как читается значение»; контекст только читается:

- listdata-имя (`{@listdata:`): отрицательный `n_layer` — отказ; берётся выражение из `context.read[elem]`, `ParseParamName` собирает зависимости, non-listdata зависимости копируются из того же словаря; `ListData::AddLibdataToParamValueDict` заполняет поля строки для данного `n_layer`; затем `ReadFormula (..., true)`.
- неудача подстановки listdata или вычисления формулы даёт **успешный пустой** результат (`isValid = true`, `canCalculate = false`, ноль/пустая строка), а не отказ.
- обычное значение: `ParamHelpers::GetParamValueForElements` из `context.read`; если `pvalue.fromMaterial`, значение берётся из `context.composite[elem][rawname].composite[n_layer]`: отрицательный слой — отказ, отсутствующий элемент/поле/пустой состав — отказ, `n_layer` за концом — успешный пустой результат, превышение `max_group_mat` — сообщение; `intValue` считается через `DoubleToInt32`, `boolValue` — `!is_equal (x, 0)` для числового значения и `!пустая строка` иначе.
- при отказе `pvalue.isValid == false`; остальные поля результатом не являются. [по коду]

`IsSourceVisible` при `only_visible` вызывает `ACAPI_Element_Filter` с флагами `APIFilt_OnVisLayer | APIFilt_IsVisibleByRenovation | APIFilt_IsInStructureDisplay`; проверка выполняется один раз на элемент до чтения значений, модель внутри цикла не меняется. [по коду]

## Расчёт строки (`PlanRuleRows`)

Порядок на элемент и группу: видимость → валидность группы → `BuildContribution` (флаг, уникальные, суммы) → при первом представителе ключа `ReadContributionOutputs` (выходные слоты) → `AddContributionToRow`. [по коду]

- `BuildContribution`: флаг читается первым; выключенный флаг или непрочитанный уникальный параметр → `Excluded`. Ключ строки — конкатенация значений уникальных полей через `@`; двойные пробелы схлопываются, значение обрезается. Суммы кладутся **по позиции**: непрочитанная сумма сохраняет место с `isValid = false`, следующие не сдвигаются. Литерал `"1"` даёт значение 1 без чтения. Нечитаемый флаг не исключает источник, а ставит `flagReadFailed`; сообщение «Group flag not readable; using enabled fallback» выдаётся один раз на поле правила — после чтения выходных слотов у `rowContribution` и только для полного вклада либо для слияния без непрочитанных сумм.
- Выходные слоты читаются только для первого представителя ключа: иначе состав отчёта об ошибках изменился бы. Выходное значение попадает в `outParam` только при успехе, `keyOut` склеивается из строковых представлений (формат `.2m`).
- `AddContributionToRow`: при существующем ключе источник дописывается **до** суммирования (`Merged`); при новом связь `keyOut -> key` записывается в `outParam` **до** проверки схемы, поэтому отброшенная строка оставляет пару в словаре выходов (`SchemaMismatch`, ключ строки попадает в `rejected_keys`). Схема строится `BuildOutputSlots`: выходные слоты, затем суммы, имена — по позиции схемы правила.
- `SumContributionIntoRow` складывает первые `MIN` суммарных слотов и только при `isValid` у обеих сторон; слоты сверх общей длины и невалидные пары не меняются. Граница сумм ищется обратным проходом (суммы — суффикс схемы).
- `OutSlotsMatchSchema` требует: схема непуста, есть и выходные, и суммарные слоты, числа совпадают со схемой, и ни один выходной слот не стоит после суммарного. Порядок обязателен, иначе суммирование адресовало бы чужой слот.
- Политика отказов — здесь: при `stop_on_error` непрочитанные поля дают сообщения, помечают элемент в `error_element` и, если отказ полный, отбрасывают все строки правила (строки помечаются в `rejected_keys` **до** `elements.Clear ()`).
- `ClassifyContribution` реализована и объявлена в `SpecPlanning.hpp`, но в продукте не вызывается — статус вклада `PlanRuleRows` решает сам; функция доступна только наборам тестов.

Итоговые суммы строк округляет `RoundFinalSums` — один раз, после агрегации и до сверки/создания (`GetElementsForRule`). Округляются только валидные числовые суммарные слоты, всегда вверх (включая отрицательные); защита от ложного «чуть больше целого» — сравнение частного с ближайшим целым и одним `nextafter`, а не общий допуск. Целый слот, для которого результат не представим целым, не меняется; согласованно обновляются `doubleValue`, `rawDoubleValue`, `intValue` и строковое представление. `step <= 0` оставляет словарь без изменений. [по коду]

## Сверка существующих строк (`ReconcileExistingRows`)

Порядок операций — контракт: обход `rule.runState.exsist_elements` в исходном порядке; `key_out` собирается из полей **выходной** схемы; затем ветви по порядку:

| Ветвь | Что происходит |
|---|---|
| не прочитался `key_out` | удаление, причина `NoUniqueFields` |
| `key_out` нет в `outParam` | удаление, причина `NoNewRow` |
| строки по ключу нет в `elements` | удаление; причина `RowRejectedByCalc`, если ключ есть в `rejected_keys`, иначе `RowAlreadyClaimed` |
| ключ уже в `elementsMod` | удаление (повторный объект с тем же ключом); причина в план не пишется. На текущем порядке ветвь недостижима: строка удаляется из `elements` в том же проходе, где попадает в `elementsMod`, поэтому срабатывает ветвь выше |
| сопоставлено | сравнение выходных слотов, затем суммарных, затем множества GUID источников |

Сравнение значений идёт по слоту схемы: чтение существующего значения, приведение формата строки, сравнение. GUID-связь читается из `destinationParamGuidName`; сравниваются множества GUID источников — порядок и повторы обновления не требуют; ошибка чтения, null-GUID или повреждённая запись дают обновление. При пустом имени свойства связи проверка пропускается. [по коду]

Совпадение выходных значений не делает пару единственной: два разных уникальных ключа могут иметь одинаковый набор выходных полей. Нормальный путь остаётся словарём `outParam` (`keyOut -> key`); второй индекс `alternatives` (`keyOut -> все ключи с этим выходом`) строится только при непустом списке существующих строк и признаке неоднозначности — строк больше, чем пар `outParam`, либо есть `rejected_keys`. Существующие объекты распределяются проходами: точное совпадение значений (`Exact`) → совпадение GUID-связи (`Sources`) → совпадение значений (`Values`) → остаток в исходном порядке (`Remaining`); закреплённый ключ второй раз не выдаётся, поэтому изменившаяся строка не забирает GUID у следующей, оставшейся без изменений. Нераспределённый объект идёт прежними ветвями: если первый ключ выхода уже закреплён, объект удаляется с причиной `RowAlreadyClaimed`, иначе сравнивается с первым ключом как раньше. [по коду]

Результат: изменённая строка получает `exs_guid` и попадает в `elementsMod`; неизменённая увеличивает `plan->unchanged`; в любом случае строка удаляется из `elements` (создавать нечего), а объект помечается обработанным. Второй обход удаляет все объекты, не попавшие в обработанные. Остаток `elements` — строки под создание. [по коду]

`SpecChangePlan` — только наблюдатель: заполняется в тех же точках, что и реальные списки, и решения не принимает; рабочий путь передаёт `plan == nullptr`. `create` получает GUID **первого источника** строки (создаваемого элемента ещё не существует), `unchanged` — счётчик, а не копия строки. `Matches ()` сверяет план с фактическими списками (удаления — только суффикс этого правила от `deleteOffset`). [по коду]

`GetElementsForRule` = `PlanRuleRows` → `RoundFinalSums` → (при `delete_old`) `ReconcileExistingRows` → проверка `plan->Matches`; возвращает число удалений этого правила, изменений и оставшихся к созданию строк. [по коду]

## Исполнение и undo

Модель меняет одна undo-транзакция на весь запуск — `ACAPI_CallUndoableCommand ("Update spec elements")` в `SpecArray`. Внутри, в этом порядке:

1. `PrepareElementsForUpdate` для набора из ключей `paramOut` (изменяемые строки) и `elements_delete`: разблокировка и резервирование ограничены этими целями, элементы вне расчёта и удаления не затрагиваются; отказ → `hasRecoveryError`, `prepareFailureStage = ExistingElementsLocked`, `APIERR_GENERAL`.
2. `PlaceElements` — создание элементов и группировка, затем GDL-скрипты (`ACAPI_LibraryManagement_RunGDLParScript` / `APIAny_RunGDLParScriptID`).
3. `WriteSpecProperties` — `ACAPI_Element_Delete` устаревших строк и `ParamHelpers::ElementsWrite` свойств; выполняется только после успешного шага 2.

Отказ создания (`PlaceElements` → `APIERR_GENERAL`) возвращается из лямбды до шага 3, поэтому старые строки не удаляются и свойства не пишутся; `SpecArray` в этом случае не вызывает `SyncArray`. Транзакция открывается только когда предстоит создание либо набор подготовки непуст; иначе она не открывается — пустая undo-операция вернула бы `APIERR_UNDOEMPTY`, а штатный no-op должен оставаться успехом. Транзакцию открывает вызывающий: вложенные `ACAPI_CallUndoableCommand` запрещены (`APIERR_NOTMINE`), поэтому обе функции исполнителя собственных транзакций не имеют и обязаны вызываться внутри открытой. Отказ GDL-скрипта или группировки не меняет возвращаемое значение, поэтому уже созданный элемент не откатывается; такие отказы учтены как `hasRecoveryError` и в счётчиках `grouping`/`gdl`/`deleteOld`. [по коду]

`PlaceElements` возвращает `APIERR_GENERAL` только при отказе первичного этапа (создание) и отдаёт вызывающему подтверждённое число созданий по словарям (`createdByRuleIndex`); `paramOut` получает только подтверждённо созданные элементы, дамп созданного элемента собирается **до** `ACAPI_Element_Create` (GDL-параметры после записи в memo удаляются из `param`), GUID проставляется после успеха. `WriteSpecProperties` возвращает **ошибку удаления**, а не записи; `SpecArray` присваивает её накопителю и при отказе не выполняет `SyncArray`. Подтверждённое число созданий выдаётся и при частичном отказе. `SyncArray` в исполнитель не входит — его вызывает `SpecArray` после транзакции. Подробности — `Docs/modules/spec/SpecExecutor.md`. [по коду]

## Результат запуска

`SpecRunResult` накапливается по ходу работы и обнуляется в начале `SpecAll`/`SpecArray` с сохранением `includeDetails` (сброс не должен стирать запрошенный дамп). Поля:

- `elementsToCreate`/`elementsToModify`/`elementsToDelete` — плановые числа; после размещения `elementsToCreate` заменяется подтверждённым приростом `paramOut`.
- `create`, `grouping`, `gdl`, `deleteOld` — `attempted`/`succeeded`/`failed` по этапам. Успех подтверждается возвратом ACAPI, а не чтением модели обратно.
- `hasPrimaryError` — ошибка первичного этапа; `hasRecoveryError` — ошибка восстановления (группировка, GDL, удаление, разблокировка), не заменяет первичную; `hasUnconfirmedCreate` — попытка создания без подтверждения.
- `prepareFailureStage` — отказ **до** этапов модели (`RulesNotFound`, `ReadParamsNotFound`, `WriteParamsNotFound`, `PlaceParamsNotFound`, `TooManyErrorElements`, `EmptyElementsList`, `NothingCreated`, `CanceledByUser`, `ExistingElementsLocked`); иначе все счётчики остались бы нулевыми и причину было бы не отличить.
- `ruleNames`/`ruleStats` — статистика по правилам в порядке обхода (параллельные массивы, не словарь); `EnsureRuleStats` при повторе имени возвращает существующий индекс. Плановое `created` заменяется подтверждённым, расхождение даёт сообщение «Created N of M elements» и красную строку. Счётчики пишутся после команды: при отказе команды `created` остаются числом принятых вызовов создания, `modified`/`deleted` не заполняются и добавляется сообщение «Spec update failed; creation counts reflect calls only».
- `messages` — `SpecMessage { ruleName, text }`; пустое `ruleName` — ошибка без правила, идёт вниз окна без привязки. Подсветка строки определяется наличием сообщения (`HasRuleError`), а не счётчиками.
- `includeDetails` → `created`/`modified`/`deleted`: значения в rawname-виде, GDL-числа через `%g`, `modified.gdlParameter` всегда пуст (`FillDumpFromParamDict` исключает `{@gdl:`), `created` заполнен. Непустой список не доказывает, что запись состоялась: дампы собираются до применения операций.

## Оркестрация запуска

`SpecAll` — точка входа: сбрасывает накопитель (сохраняя `includeDetails`), берёт текущее выделение; пустое выделение → `GetRuleFromDefaultElem` (правила из свойств объекта по умолчанию, флаг у каждого элемента, найденное — в `runState.elements`); если и правил нет — все видимые элементы (`APIFilt_OnVisLayer | APIFilt_IsVisibleByRenovation | APIFilt_IsInStructureDisplay`). Если нет ни выделения, ни включённых элементов default-правила — `NoError` без `SpecArray`, но с показом накопленного сообщения (отказ «все флаги выключены»). Иначе `SpecArray`, затем при `showUserInterface` — `ShowRunResult`; отмена выбора точки (`APIERR_CANCEL`) окно не открывает, чтобы плановые числа не выглядели результатом. `showUserInterface = (placementPoint == nullptr)`: JSON-путь окон не открывает. [по коду]

`SpecArray` — конвейер одного запуска: `GetRuleFromElement` по каждому элементу выделения → при заданном `ruleNames` выбор правил (`parseValid && destinationReady`, иначе `APIERR_BADPARS`) → `GetParamToReadFromRule` для запускаемых правил → проверки «параметры чтения/записи не найдены» → чтение свойств избранного (`GetElementForPlaceProperties`, кэш по имени избранного) → `MatchDestinationProperties` (сверка выходной схемы с избранным) → `ResolveFavoriteLinks` (носитель имени правила и носитель GUID) → поиск существующих объектов (`GetElementByPropertyDescription` по значению свойства-правила; отбор — `SelectExistingElements`) → `SelectExistingElements` + `AddExistingReadRequests` → `SpecDG` (интерактивно) → одно пакетное `ParamHelpers::ElementsRead` → `GetElementsForRule` по каждому правилу → подсветка изменяемых и ошибочных элементов → запрос точки размещения (`ClickAPoint`, до транзакции) → undo-транзакция (см. выше) → `SyncArray` по записанным элементам, только при успехе команды. [по коду]

`GetRuleFromDefaultElem` для AC22 всегда возвращает `false` (блок под `ServerMainVers_2300`). `ShowRunResult` показывает окно, только если есть строки правил или сообщения; окно read-only, подписи колонок берутся из ресурсов. [по коду]

## Проверка правила без запуска

`CheckRuleByPropertyGuid (propertyGuid, elemguid, result)` — read-only: читает определение свойства по GUID (без перебора описаний), нормализует и разбирает описание теми же функциями, что и запуск, читает назначение тем же `GetElementForPlaceProperties` с наблюдателем источника, ищет служебные носители `ResolveFavoriteLinks`, сверяет схему `MatchDestinationProperties`, проверяет флаг у назначения. При `elemguid == APINULLGuid` читается только проект: наличие определений зависимостей и записи в кэше свойств. `result.rule` возвращается всегда, в том числе неразобранным; признак успеха — `result.definitionFound`. [по коду]

`CheckRuleElementByRule` — элементная часть без повторного разбора: флаг элемента (`ReadElementRuleFlag` → `EvaluateRuleFlag`), одно чтение элемента теми же зависимостями, `CollectUnreadRuleNames`. Нужна там, где одно правило проверяется на многих элементах: `CheckRuleByPropertyGuid` начинается с `result = {}` и затёр бы предыдущий результат. [по коду]

`EvaluateRuleFlag` не схлопывает состояния: `NotPresent` (нет свойства либо набор/тип не одиночный булев), `NotAvailable`, `NotEvaluated`, `HasValue`; значение из определения берётся только когда свойство не вычислено и `isDefault` (`RuleFlagOrigin::DefaultDefinition`). До AC24 вычисленность выражает `isEvaluated`, с AC24 — `status`, приведение к общему полю живёт только здесь. [по коду]

## Публичный API `Spec.cpp`

| Функция | Назначение |
|---|---|
| `GetRuleFromDefaultElem` | Правила из свойств объекта по умолчанию и сбор их источников; отказ «все флаги выключены» пишет в накопитель результата [по коду] |
| `SpecAll` | Создание спецификации из выбора, видимых элементов или правил по умолчанию; non-interactive при заданной точке [по коду] |
| `SpecFilter` (одиночный / массив) | Исключение неподходящих типов и элементов чужих баз данных; одиночный вариант заменяет GUID на `APINULLGuid` [по коду] |
| `SpecDG` | Диалог выбора правил; `true` — подтверждено и включено хотя бы одно правило [по коду] |
| `ShowRunResult` | Одно окно результата: счётчики по правилам, ошибки правил и сообщения без правила [по коду] |
| `SpecArray` | Оркестрация запуска по словарю правил [по коду] |
| `GetRuleFromElement` | Правила из свойств выбранного элемента (значение свойства-флага определяет включение) [по коду] |
| `NormalizeRuleDescription` | Приведение описания к разбираемому виду [по коду] |
| `ApplyRulePolicy` | Политика правила по имени описания [по коду] |
| `AddRule` | Разбор описания и добавление правила в словарь [по коду] |
| `GetRuleFromDescription` | Разбор нормализованного описания в `SpecRule` [по коду] |
| `ParseGroups` | Разбор групп `g()`, включая раскрытие массивов [по коду] |
| `ParseOutputSchema` | Разбор схемы `s()` и шага округления [по коду] |
| `ExpandGroup` | Раскрытие группы в слои материала/listdata либо по строкам массива [по коду] |
| `ParseErrorText` | Текст причины отказа разбора [по коду] |
| `CollectRuleDependencies` | Перечисление зависимостей правила (чтение и запись) [по коду] |
| `BuildReadParamDict` | Разворачивание имён в словарь параметров одного элемента [по коду] |
| `GetParamToReadFromRule` | Слияние зависимостей правила в общие словари запуска [по коду] |
| `MatchDestinationProperties` | Сверка выходной схемы с набором свойств избранного; снимает `destinationReady` [по коду] |
| `ResolveFavoriteLinks` | Поиск носителя имени правила и носителя GUID у избранного [по коду] |
| `SelectExistingElements` | Отбор ранее созданных элементов правила по выделению [по коду] |
| `AddExistingReadRequests` | Запрос чтения выходных имён, сумм и GUID-связи у существующих строк [по коду] |
| `SpecValueReader::Read` | Чтение одного значения: свойство, формула, материал слоя, listdata [по коду] |
| `IsSourceVisible` | Видимость источника на момент расчёта [по коду] |
| `PrepareSlotBindings` | Привязка полей групп к слотам схемы (один раз на правило) [по коду] |
| `OutSlotsMatchSchema` | Сверка фактической схемы строки с ожидаемым числом слотов и порядком [по коду] |
| `PlanRuleRows` | Расчётная часть правила: строки и `out_param` без обращения к модели [по коду] |
| `GetElementsForRule` | Расчёт + округление сумм + сверка существующих строк [по коду] |
| `EvaluateRuleFlag` | Разбор `API_Property` как флага правила без схлопывания состояний [по коду] |
| `CollectUnreadRuleNames` | Имена зависимостей, которых нет в прочитанном словаре либо значение невалидно [по коду] |
| `CheckRuleByPropertyGuid` | Read-only проверка правила по GUID свойства [по коду] |
| `CheckRuleElementByRule` | Проверка одного элемента по уже разобранному правилу [по коду] |
| `GetElementForPlaceProperties` | Свойства и GDL-параметры источника размещения (избранное либо объект по умолчанию) с наблюдателем источника [по коду] |
| `GetElementForPlace` | Элемент и memo для размещения (избранное либо настройки по умолчанию) [по коду] |
| `GetParamValue` | **Объявление в `Spec.hpp` без определения** — функциональность живёт в `SpecValueReader::Read`; см. `Docs/DISCREPANCIES.md` |
| `PlaceElements` | Вынесена в `spec/SpecExecutor.cpp` — карточка `Docs/modules/spec/SpecExecutor.md` |

## Карта вызовов

Входы в модуль (продуктовые):

| Вход | Цепочка |
|---|---|
| Меню | `MenuCommandHandler` (`SomeStuff_Main.cpp`) → `Spec::SpecAll (syncSettings)` — интерактивный путь с `SpecDG` и `ClickAPoint` |
| JSON-команда | `SpecCommand::Execute` (`json_commands/SpecCommand.cpp`) → `Spec::SpecAll (syncSettings, &ruleNames, &placementPoint, &runResult)`; ответ собирается через имена `SpecCompat` |
| Палитра | `BrowserPalette.cpp` → `Spec::CheckRuleByPropertyGuid` / `CheckRuleElementByRule` и типы `RuleFlagCheck`, `RuleCheckResult`, `ParseError` |

Внутри модуля (продуктовый путь): `SpecAll` → `GetRuleFromDefaultElem` / `SpecFilter` / `SpecArray` → (`GetRuleFromElement` → `AddRule` → `NormalizeRuleDescription` → `GetRuleFromDescription` → `ApplyRulePolicy` / `ParseOutputSchema` / `ParseGroups` → `ExpandGroup`) и (`GetParamToReadFromRule` → `CollectRuleDependencies` → `BuildReadParamDict`), (`GetElementForPlaceProperties` → `MatchDestinationProperties` / `ResolveFavoriteLinks`), (`GetElementsForRule` → `PlanRuleRows` → `PrepareSlotBindings` / `IsSourceVisible` / `SpecValueReader::Read` / `BuildContribution` / `ReadContributionOutputs` / `AddContributionToRow` / `OutSlotsMatchSchema`, затем `RoundFinalSums` → `ReconcileExistingRows`; `PlaceElements` → `GetElementForPlace` / `GetSizePlaceElement` / `BuildRowParamToWrite` / `FillDumpFromParamDict` / `FillDumpGDLParameter`; `WriteSpecProperties` → `ParamHelpers::ElementsWrite`). [по коду]

Разбор описания в конвейер расчёта не входит: `GetRuleFromDescription` вызывается только при добавлении правила и в read-only проверке. Полная межмодульная карта вызовов и координаты рёбер — `Docs/_generated/callgraph.json` (срез может отставать; для правок сверять с исходником). [по коду]

## Зависимости

- `Helpers.hpp`, `Propertycache.hpp` (кэш определений и значений свойств), `Sync.hpp` (`SyncArray`, `SyncSettings`), `dialogs/DG4rule.hpp` (`RuleSelectDialog`, `RuleSelectData`)
- `spec/SpecHelpers.hpp`, `spec/SpecPlanning.hpp`, `spec/SpecExecutor.hpp`, `spec/Spec_libpart.hpp` — внутренние модули
- Используется в: `SomeStuff_Main.cpp`, `json_commands/SpecCommand.cpp`, `dialogs/BrowserPalette.cpp`, `tests/TestSpec.cpp`

## Границы и инварианты

- Разбор описания, зависимости и расчёт строк правила к модели не обращаются; к модели обращаются только `SpecExecutor`, поиск существующих элементов, подсветка и `ParamHelpers::ElementsRead`.
- Одна undo-транзакция на запуск; вложенных транзакций нет. Расширять объём транзакции или дробить её — решение, меняющее поведение отката.
- Отказ первичного этапа не даёт перейти к удалению и записи: порядок «создание → свойства/удаление» внутри одной транзакции — контракт, а не деталь реализации.
- Подготовка (разблокировка, резервирование) ограничена изменяемыми и удаляемыми строками; элемент вне расчёта не должен попадать в запрос подготовки.
- `stop_on_error` — остановка обработки правила при ошибке чтения; `only_visible` — только видимые источники; `delete_old` — сверка с ранее созданными строками (иначе только создание). [по коду]
- Ключ строки — сцепка уникальных полей через `@`, ключ выхода — сцепка выходных значений; порядок первого представителя ключа задаёт выходные значения строки и через него порядок размещения.
- Неполное чтение не считается полным: полнота плана считается по вкладам (`notFoundUnicCount`, `notFoundParamCount`, `contributionsPartial`, `schemaMismatchCount`), а не по словарям `not_found_*`, которые зависят от `stop_on_error`.
- Ошибка `GetElementForPlaceProperties` при найденном по имени избранном означает откат на настройки объекта по умолчанию, поэтому успешное чтение **не** доказывает существование избранного; различать случаи можно только по `PlaceSourceInfo.favoriteFound` / `fromDefaultElem`.
