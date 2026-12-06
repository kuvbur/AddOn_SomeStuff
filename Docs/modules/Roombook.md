# Roombook

> Модуль отделки зон: подготовка геометрии, расчёт и запись native-элементов.
> Состояние кода: `ea38262` + незакоммиченные на момент сверки изменения этого checkpoint; адресный срез 2026-12-06, AC25 Windows/C++14. Точные хеши исходников — `Docs/_generated/source_hashes.json`. [по коду]
> Область новой сверки: значение по умолчанию в `FloorLayer_IsEnabled` и native-only HTML-палитра. Остальные разделы сохранены без полной повторной проверки. Сборка AC25 Windows Debug успешна; новый native-прогон, общий C++-набор, другие AC/macOS не выполнялись. [по сборке; границы проверки]
> Номера строк в карточке не держим: координаты символов живут только в `Docs/_generated/symbols.json`.
> Проверка актуальности: `python Tools/check_docs.py`.

## Назначение

`Roombook::RoomBook_Run` собирает данные зон и оснований, готовит отделку, создаёт/изменяет/переиспользует native-элементы и пишет связи с основаниями и зонами. До стадии `OtdRooms_Draw` расчёт в модель не пишет. [по коду]

## Файлы модуля

| Файл | Ответственность |
|---|---|
| `Sources/AddOn/roombook/Roombook.cpp` | Вход `RoomBook_Run`, применение сочетания слоёв `*smstf_fin`, выбор целевых зон, оркестрация конвейера |
| `Sources/AddOn/roombook/RoombookData.cpp` | Чтение зон/конструкций/параметров, `RoomProcessingContext`, снимок поверхностей и partition, словарь избранного, подготовка участков отделки |
| `Sources/AddOn/roombook/RoombookDraw.cpp` | Писатели native-элементов (Create/Change/Delete), переиспользование, классификация, связи, сводка |
| `Sources/AddOn/roombook/RoombookQuantities.cpp` | Сводка площадей/материалов и запись данных в комнаты |
| `Sources/AddOn/roombook/Roombook.hpp` | Типы `OtdRoom`/`OtdWall`/`OtdSlab`/`OtdBeam`, `RoomBookFinishResult`, снимки поверхностей `RoomSurface*`, объявления API модуля |

Вспомогательные заголовки `roombook/`: `CoordinateSearchCache.hpp`, `FloorCoreGeometry.hpp`, `RoomAnalyticGeometry.hpp`, `RoombookConstants.hpp`. Отдельных `RoomSurfaces*.hpp` нет: типы снимка поверхности объявлены в `Roombook.hpp`. [по include]

Зависимости: `CommonFunction.hpp`, `Helpers.hpp`, `Propertycache.hpp`. [по include]

## Входные точки

| Вход | Цепочка |
|---|---|
| Меню | `MenuCommandHandler` → `Roombook::RoomBook_Run(results)` |
| JSON-команда `RoomBook` | `RoomBookCommand::Execute` → `Roombook::RoomBook_Run(results, zones)`; ответ сериализует `RoomBookFinishResult` |
| JSON-команда `FavoritesList` | `RoomBookGetFavoritesCommand::Execute` → `Roombook::Favorite_GetDict` |
| AC22/AC23 | заглушка `RoomBook_Run` — отчёт «Function not work in AC22 and AC23» |

## Выбор целевых зон

- `RoomBook_Run(results)` сохраняет прежний выбор: доступные выделенные зоны, иначе все доступные зоны. [по коду]
- `RoomBook_Run(results, zones)` использует переданный непустой список без чтения выделения; пустой список сохраняет автоматический выбор. Работа идёт по копии: Clear/Push не изменяют массив вызывающего. [по коду]
- JSON `SomeStuffCommand.RoomBook` принимает необязательный `zones: string[]`. Явный список должен быть непустым; до запуска проверяются формат GUID (с фигурными скобками или без), ненулевое значение, чтение заголовка, тип Zone и фильтры editable/visible/access/workspace/renovation. Дубли удаляются с сохранением порядка первого вхождения. Ошибка любого участника отклоняет весь запрос до запуска. [по коду]
- Ответ не изменён: `status: returned` означает возврат из void-функции, а не успешное построение всех элементов. Native-приёмка списка зон — [не проверено].

## Конвейер `RoomBook_Run`

| Шаг | Функция | Что делает |
|---|---|---|
| 1 | `LayerCombination_ApplyFinishIfExists` | Применяет сочетание слоёв с именем, оканчивающимся на `smstf_fin`; отсутствие такого сочетания не ошибка |
| 2 | `Zone_CollectTargets` | Только при пустом списке зон: выделенные, иначе все доступные с фильтром editable/visible/access/workspace/renovation; пустой результат прерывает прогон |
| 3 | `RoomProcessingContext_Prepare` | Классификации, этажи и discovery Slab/Mesh; контуры зон из memo, отказ чтения останавливает прогон до записи. [по коду] |
| 4 | `RoomProcessingContext_BuildElementReadIndex` | Индекс прочитанных элементов; временные GUID зон очищаются перед обработкой оснований |
| 5 | `RoomProcessingContext_ProcessElementsForRoomData`, `RoomProcessingContext_PreparePartitions(context, zones)` | Проёмы, основания и разбиение контактов; ошибочные зоны исключаются из `roomsinfo` и `zones` до чтения старой отделки. `false` прерывает прогон. [по коду] |
| 6 | `RoomProcessingContext_ReadElementParameters` | Набор параметров и свойств к чтению |
| 7 | `ParamHelpers::ElementsRead` | Массовое чтение свойств элементов |
| 8 | `Favorite_GetDict` | Словарь избранного: выбор шаблона по материалу и типу поверхности |
| 9 | `Otd_GetOtd_ByZone` | Существующая отделка по связям zone (`Sync_GUID`) и индекс zone → основание → класс/роль |
| 10 | `OtdRooms_ProcessFinishes` | Геометрия, откосы, материалы, избранное; native-элементы ещё не создаются |
| 11 | `OtdData_AddRoomToMaterialSummary`, `OtdData_WriteRoomMaterialData` | Сводка по каждому `OtdRoom` с включённым построением; запись данных в комнаты |
| 12 | `Roombook_CheckFinishConfiguration` | Только если остались зоны: проверка классов и свойств перед записью; `false` прерывает |
| 13 | `OtdRooms_Draw` | Переиспользование, удаление неиспользованного, Create/Change по комнатам, связи, результаты |

## Карта вызовов

```
RoomBook_Run
├─ LayerCombination_ApplyFinishIfExists
├─ Zone_CollectTargets                        (только при пустом списке зон)
├─ RoomProcessingContext_Prepare
├─ RoomProcessingContext_BuildElementReadIndex
├─ RoomProcessingContext_ProcessElementsForRoomData
├─ RoomProcessingContext_PreparePartitions
├─ RoomProcessingContext_ReadElementParameters
├─ ParamHelpers::ElementsRead
├─ Favorite_GetDict
├─ Otd_GetOtd_ByZone
├─ OtdRooms_ProcessFinishes
├─ OtdData_AddRoomToMaterialSummary → OtdData_WriteRoomMaterialData
├─ Roombook_CheckFinishConfiguration          (только если остались зоны)
└─ OtdRooms_Draw
   ├─ RoofBatch_Validate → Roof_Prepare
   ├─ OtdRooms_AssignExistingWallFinishes → OtdWall_TakeExistingFinish   ← переиспользование
   ├─ PrepareElementsForUpdate
   ├─ ACAPI_Element_Delete (deletelist)
   ├─ OtdRoom_Draw                            (по каждой комнате)
   │  ├─ OtdWall_ShouldDrawFinish → OtdWall_Draw → Wall_Draw | Beam_Draw | Object_Draw_Linear
   │  ├─ OtdSlab_ShouldDrawFinish → OtdSlab_Draw → Roof_Draw | Slab_Draw | Object_Draw_Poly
   │  ├─ OtdBeam_Draw → Beam_Draw | Wall_Draw | Object_Draw_Linear
   │  ├─ Class_Set
   │  └─ Class_Set_OtdOpening
   ├─ CollectRoomFinishes
   └─ OtdElements_SetSync
```

Выбор варианта внутри `Otd*`-маршрутизаторов определяется типом шаблона избранного (`draw.favorite.type`). [по коду]

## Геометрические контракты рабочего снимка

### Зона и разбиение контактов

- `OtdRoom` хранит memo-контур `poly.poly` и абсолютный диапазон `zBottom` / `zBottom + height`; собственного `surfaceSnapshot` зоны нет. `RoomSurfaces_Partition(zoneGuid, zone, zBottom, zTop, sources)` ограничивает исходные грани этим контуром и отметками, не читает готовое тело зоны и не пишет модель. [по коду]
- `RoomSurfacePiece` сохраняет ссылки оснований и provenance в `sources`; зонных `zoneBodyIndex` / `zonePolygonIndex` нет. Разные владельцы контакта дают `Ambiguous`, а не выбор первого. Непокрытая оболочка зоны как `Unmatched` не достраивается: область разбиения — только объединение конечных контактов. [по коду]
- Внутренние горизонтальные торцы не отделываются. Граничные горизонтальные контакты получают нормаль по низу/верху зоны; прочие контакты ориентированы относительно источника. Непредставимый дуговой результат и конфликт нормалей сообщаются ошибкой. При локальной ошибке сохраняются пригодные участки; `complete` означает отсутствие ошибок разбиения, не готовность writer-геометрии. Корректный пустой набор контактов даёт `complete=true`. [по коду]
- `RoomProcessingContext_PreparePartitions` диагностирует ошибки кандидатов, исключает отвергнутые зоны из обоих входов дальнейшего collector/writer и не включает их в очистку старой отделки. Ошибки самого partition сообщаются отдельно с сохранением доступных результатов. [по коду]
- Вызывается из: `RoomProcessingContext_PreparePartitions` и `TestFunc::TestRoomSurfacePartition`; подтверждено точечным MCP callHierarchy. Полнота всей карты модуля — [не проверено].

### Основания и аналитические построители

- `RoomSurfaceCandidates_Read` получает связи зоны; Wall/Slab первоначально представлены отложенными источниками без чтения их 3D. `RoomProcessingContext_PreparePartitions` готовит обычные стены с реальными проёмами и Slab из параметров/memo. Непредставимая геометрия обычной стены или её неподдержанный Generic Opening исключает зону; непрочитанная стена и отказ прямого профиля диагностируются локально без возврата этой стены в legacy. [по коду]
- Колонная аналитика в `BaseElement_Read` включена только для одной проверенной секции: Basic, прямоугольная, однородная, `APICSect_Normal`, вертикальная колонна. `OtdColumn_BuildPreparedSource` получает этажную отметку; после выбора аналитики отказ не возвращает чтение тела. Иные колонны и многосегментные/профильные случаи сохраняют существующий маршрут сегментных снимков, не заменяются первым сегментом или прямоугольником. [по коду]
- `OtdBeam_BuildPreparedSource` — отдельный чистый построитель прямой горизонтальной односегментной Basic-прямоугольной балки: поворот сечения, offset и девять привязок, полный источник граней. Требуются прочитанные срезы, вертикальные торцы и отсутствие отверстий; отказ сбрасывает результат. Для Vertical неиспользуемый `customAngle` не определяет форму. Общий `BaseElement_Read` этот построитель **не вызывает**: production-dispatch балок остаётся сегментным/native. Наличие построителя не означает перевода всех горизонтальных балок на аналитику. [по коду]
- `RoomBeamFinish_Build` ограничивает конечные участки memo-полигоном зоны и её Z-диапазоном; тело зоны не требуется. Claims балок участвуют в partition до writer-фильтрации. Аналитический перевод наклонных балок отложен; существующий маршрут сохранён. [по коду; границы задачи в IDEA.md]

### Пол, Mesh и прямой профиль

- Рабочая проекция Slab и смешанного пола использует footprint/отметку зоны, но snapshot-интерфейсы пола сохраняются: `OtdSlab_BuildProjectedFinishes`, `OtdSlab_BuildFiniteMixedGeometry`, `OtdSlab_BuildFiniteMixedGeometryWithProvenance` имеют вход `RoomSurfaceSnapshot`. Не считать их удалёнными или полностью мигрированными. [по коду]
- `Mesh_FindAll` отбирает Mesh по положительному XY-пересечению memo-контура с зоной; это discovery, не аналитическая замена рельефа. Геометрия Mesh остаётся на native-маршруте. Аналитическая формула Z на ненулевых storyLevel/mesh.level не подтверждена; неплоская Mesh не объявляется одной плоскостью. [по коду; не проверено для нового аналитического маршрута]
- Прямая профильная стена (`APIWtyp_Normal`, нулевой `angle`) идёт через `ProfileWall_ReadComponents` → `ProfileWall_BuildFinishes`, минуя сопоставление 3D-граней. Локальный состав хранится в `profile_composite`; `profileOwnerSections` задаёт привязку откосов, `ProfileWall_BuildOwnerBands` формирует рабочие полосы владельца, а не новые основные стены. Generic Openings этого маршрута не поддержаны. [по коду]
- `Floor_GetTopElevation` — единая точка физического верха отделочного пола для высотных проверок: для Slab-избранного это `OtdSlab::zBottom + slab_above`. `slab_above` — расстояние по нормали от выбранной плоскости привязки до внешнего верха полного состава; его считает `Favorite_GetDict` общим `Slab_GetReferenceOffsets` по полному упорядоченному составу из `PROPERTYCACHE().compositeCache`, а не по отфильтрованным отделочным слоям. Для GDL-объекта отметка остаётся равной `zBottom`, прежняя проверка проёма против `room.zBottom` сохранена. Непрочитанное или некорректное смещение не подменяется нулём: контур сохраняется, функция сообщает отказ. Поля `MatarialToFavorite::slab_above`/`slab_reference_valid` хранят это смещение. [по коду]
- `FloorContour_ExtendToOpening` и `FloorContours_ExtendToCore` сравнивают порог проёма, диапазон стены и сдвиг контакта наклонной стены с физическим верхом пола, а не с расчётной плоскостью `zBottom`; отметку размещения пола, плоскость избранного и выбор родителя это не меняет. Дверь доходит до середины коробки, окно в уровне пола — до грани, порог выше верха пола и стена, кончающаяся ниже него, контур не расширяют; повтор не сдвигает отметку. AC25 Windows: update/repeat зоны 300 сохранили GUID `33193DDF…` и `CoreBottom` -0.05, площадь 15.516055 → 16.292715969 м², контур 4 → 16 вершин с заходом в полосу двери. Roof/Mesh, остальные AC и macOS — [не проверено]. [по коду + native 2026-12-05]
- `profileFloorSources` хранит исходные компоненты и проёмы отдельно от surviving-участков отделки. `FloorContours_SubtractProfileWalls` корректирует горизонтальный Floor на его отметке по конечным контактам/маскам профиля; Ceil, Mesh и наклонные полы пропускаются. При разбиении существующий GUID остаётся только у первой части. [по коду]
- `ProfileWall_ReadComponents` отбирает отделочные компоненты по `some_stuff_layer_onoff`, сохраняя полный `floorComponents`. **Фильтр не принят:** при all-OFF builder не вызывается, `ownerSections` пусты и теряется маршрут расширения пола к проёму через `FloorContour_ExtendToOpening`. Полный набор компонентов сам по себе этого не исправляет; безопасное исправление и native-приёмка отсутствуют. [по коду; известная незавершённая блокировка IDEA.md]

### Ограничение слоя пола свойством материала

- `FloorLayer_IsEnabled` строит ключ свойства для индекса стройматериала. Нет значения, оно invalid, используется значение по умолчанию (`property.isDefault`) или прочитан не Boolean — слой не ограничивает пол. Только явно заданное валидное Boolean `false` запрещает слой; `true` разрешает. В частности, default `false` не останавливает контур на поверхности стены. [по коду]
- Гейт используется при чтении компонентов прямого профиля в `ProfileWall_ReadComponents` и подготовке базового состава в `Param_SetToBase`. Он читает уже подготовленный словарь, не пишет свойства и не изменяет геометрию модели самостоятельно. [по коду]
- Общая полнота legacy/profile-маршрутов и приёмка других версий не следуют из успешной сборки текущего AC25 snapshot. [не проверено]

### Потолок: вычитание сечений стен

- `CeilingWallSource` хранит прочитанный элемент стены, абсолютный `wallBase`, полный профиль и проёмы независимо от surviving-участков отделки. `CeilingWalls_ReadSources` получает стены из самостоятельного `ACAPI_Element_GetElemList(API_WallID)` с фильтрами видимого слоя и реконструкции: связь стены с зоной не обязательна. Стены с классом отделки исключаются; отметка основания берётся по точному `story.index == floorInd` и `bottomOffset`, а не по позиции этажа в массиве. Ошибка необходимого чтения не подменяется пустым результатом. [по коду]
- `CeilingWall_BuildSection` строит полное сечение обычной прямой вертикальной стены по `AnalyticGeometry::WallSides` с толщиной, смещением и flipped; профильная стена использует все hatch-полигоны `APIMemoMask_StretchedProfile`, а не только включённые отделочные компоненты. Сечение вычисляется на окончательном `Ceil.zBottom`; диапазон стены полуоткрытый: нижняя отметка включена, верхняя исключена с допуском. [по коду]
- Связанные Window/Door читаются независимо через `ConnectedElements_Read` с фильтром реконструкции и проверкой owner. Для сечения используются прямоугольные width/height, objLoc и абсолютный низ проёма. Generic Opening либо ошибка его чтения отклоняет требуемый источник. Произвольная форма custom/GDL-проёма этими размерами не доказана. [по коду; произвольные формы не проверено]
- Грубый XY/Z-отбор лишь исключает заведомо удалённые стены. Если потенциально затрагивающая потолок стена не представима поддержанным сечением (кривая, наклонная, трапециевидная, полигональная, бревенчатая либо другая отвергнутая гвардами форма), подготовка возвращает false до записи отделки. Чтения готового 3D-тела и native3D fallback в этом маршруте нет; непредставимая форма не заменяется хордой. [по коду]
- `CeilingContours_SubtractWalls` меняет только valid горизонтальные `Ceil` (оба уклона в допуске). Объединение сечений вычитается из контура, включая отверстия и несвязные остатки; полностью перекрытый потолок исчезает из расчётного массива. При разбиении существующий GUID сохраняется только у первой части, остальные получают `APINULLGuid`. Новый массив присваивается комнате только после успешного завершения всего вычитания; ошибка/исключение возвращает false без частичного присваивания. Floor, Mesh и наклонные участки эта функция не корректирует. [по коду]
- `OtdRooms_ProcessFinishes` вызывает потолочное вычитание после потребителей исходной геометрии/provenance пола (в том числе профильных исключений и дедупликации контактов), но до `OtdRoom_FilterSmallFinishes` и расчёта плинтусов/карнизов. Отказ останавливает дальнейший расчёт перед `OtdRooms_Draw`; отдельную native-запись эти функции не выполняют. Контракт расчёта Floor этим потолочным проходом не заменяется. [по коду]
- Вызывает: `OtdRooms_ProcessFinishes` → `CeilingWalls_ReadSources` / `CeilingContours_SubtractWalls`; обе функции сечения используют `CeilingWall_BuildSection`, который вызывает `ProfileWall_BuildFloorExclusion`. Точечные исходящие рёбра подтверждены MCP и сверкой snapshot; полнота cross-TU входящих вызовов — [не проверено]. [по коду]

## Палитра «Отделка зон»

- `Sources/AddOnResources/RFIX/HTML/Finish_ru.html` обменивается данными только через `ACBridge` и реальные методы `window.ACAPI`. Отсутствующий/null/частичный мост не подменяется каталогом, типами отделки, именами JSON или успешными ответами записи; вызовы отклоняются с ошибкой. [по коду]
- `STATE.bridgePending` обозначает ожидание нативного подключения. После позднего подключения bootstrap перечитывает снимок проекта/профиля и не принимает устаревшие ответы. Счётчики зон берутся из прочитанного inventory, результат обновления — из проверенного backend-отчёта; fake-success и preview-веток нет. [по коду]
- Локальный JS-стенд проверяет страницу с doubles DOM/ACAPI; HTML/ESLint и этот стенд не доказывают работу реального CEF, создание избранного или запись в зоны. Native-приёмка палитры остаётся отдельной. [границы проверки]

## Рождение, изменение, удаление

Все записи SDK сосредоточены в `RoombookDraw.cpp`. Шаблон каждого писателя:

1. Прочитать существующий элемент по GUID, если отделка уже существует.
2. Посчитать гвард: `Elems_Check_Update` (сравнение `floorInd`, `layer`, `renovationStatus` по маске) плюс собственные сравнения полей и memo.
3. Развилка: `is_new` → `ACAPI_Element_Create`; изменилось → `ACAPI_Element_Change` с маской; иначе no-op — GUID и успешный результат сохраняются, Change не вызывается.

| Тип отделки | Писатель | Изменение |
|---|---|---|
| Отделочная стена | `Wall_Draw` | Да, при расхождении гварда |
| Отделка-объект по линейному основанию | `Object_Draw_Linear` | Да |
| Линейная балка/плинтус | `Beam_Draw` | Да; мемо-сегменты входят в гвард |
| Отделочная плита | `Slab_Draw` | Да |
| Отделка-объект по полигону | `Object_Draw_Poly` | Да |
| Отделочная кровля | `Roof_WritePrepared` (подготовка `Roof_Prepare`) | Да |
| Проём в отделочной стене | `OtdOpening_Draw` | Нет: проём прорезается внутри стены; отдельным элементом не обновляется |

Удаления:

- `Wall_Draw` удаляет старые проёмы стены при её обновлении, до создания новых.
- Отказ проёма не удаляет существующую стену: требование отката передаётся общей undo-команде (`draw.require_rollback`). Удаляется только что созданная стена, если прорезать проём в ней не удалось. [по коду]
- `OtdRooms_Draw` удаляет `deletelist` — неиспользованную существующую отделку, собранную `OtdRooms_CollectUnusedFinishingElements` (сбор без удаления, удаление одним пакетом, `PrepareElementsForUpdate` перед ним).

## Повторное использование существующей отделки

- `OtdRooms_AssignExistingWallFinishes` назначает соответствия только окончательным участкам; один GUID не может использоваться в двух зонах.
- Пул кандидатов строится по зоне, основанию и классу/роли (`Class_GetClassGuid`, `Class_GetOtdTypeByClass`); уже использованные GUID и недоступные записи исключаются.
- `OtdWall_TakeExistingFinish` фильтрует совместимость: совпадение типа элемента, для стен — не `APIWtyp_Poly` и не `API_ProfileStructure`, для объекта — `libInd`, для балки — 1 сегмент / 1 схема / 2 среза, для кровли — плоская.
- Внутри пула выбирается **лексикографически минимальный GUID**; геометрия не сравнивается. [по коду]
- Найденный элемент идёт по ветке `ACAPI_Element_Change`, дубликат не создаётся.

## Классификация

| Функция | SDK-вызов | Вызывается из |
|---|---|---|
| `Class_Set` | `ACAPI_Element_AddClassificationItem` | `OtdRoom_Draw` (стены, плиты, балки) |
| `Class_Set_OtdOpening` | `ACAPI_Element_AddClassificationItem` | `OtdRoom_Draw` (проёмы) |

GUID класса выбирается словарём `Class_GetClassGuid`; для проёмов — класс NoSet, при его отсутствии Wall_Main.

## Финализация

- `CollectRoomFinishes` → `AppendRoomFinish` наполняет `GS::Array<RoomBookFinishResult>` по комнатам (стены, плиты, кровли, плинтусы); площади считает `OtdWall_GetArea`.
- `OtdElements_SetSync` пишет связи отделки с основаниями и зонами и общую запись накопленных свойств, включая сводку площадей.
- `RoomBookCommand::Execute` сериализует `RoomBookFinishResult` в JSON-ответ.

## Видимость оснований

- При обработке оснований зоны проверка видимости слоя и реконструкции выполняется перед проверкой класса отделки. Она применяется к кандидатам поверхностей, обработке связанных элементов, спискам Slab/Mesh и участкам балок. Участки балок дополнительно проверяются по отображению конструкций; класс сегмента проверяется отдельно. [по коду]
- Политика ошибок чтения классификации: в сборе кандидатов ошибка делает набор неполным, в legacy-проверке трактуется как отсутствие класса отделки. Путь generic Opening отдельно не изменён; полная видимость по нему в Archicad не проверена. [по коду]
- При пересчёте штатная очистка может удалить прежнюю отделку исключённого скрытого основания; владелец подтвердил такую политику. [решение владельца; по коду]

## Различия версий (текущее поведение)

- AC27+: переопределение материалов сегментов балки — `APIOptional<API_AttributeIndex>` (`hasValue`/`value`, индекс через `ACAPI_CreateAttributeIndex`); в младших версиях — `API_OverriddenAttribute`. [по коду DevKit]
- AC27: `ACAPI_ElementGroup_Create` → `ACAPI_ElementSet_Create` (без параметра родительской группы). [по коду DevKit]
- AC26–30: `GetElemTypeID`/`SetElemTypeID` вместо прямого `typeID`; variation через `type` (AC26+). [по коду DevKit]

## Актуальность

- Для `RoombookData.cpp`, `Roombook.hpp`, `TestRoombookGeometry.cpp` получены documentSymbols непосредственно task-only snapshot; в generated включён полный срез двух CPP и только поля нового `CeilingWallSource` из заголовка. Остальные symbols сохранены, не считаются новым сбором. [по коду]
- `Docs/_generated/callgraph.json`: точечные callHierarchy для трёх потолочных функций и `OtdRooms_ProcessFinishes`; endpoints и места принятых вызовов сверены со snapshot. Пустые входящие call_sites и неподтверждённый внешний endpoint не импортированы. Остальные рёбра сохранены и могут иметь устаревшие координаты; полная карта модуля — [не проверено].
- `Docs/_generated/source_hashes.json`: обновлены только три исходника потолочного среза; чужие значения сохранены. Общая свежесть документации вне этой области — [не проверено].
