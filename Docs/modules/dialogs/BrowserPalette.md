# dialogs/BrowserPalette — браузерная палитра и JS-мост

> Состояние кода: 51d6928; 2026-11-25. Срез исходников и MCP: AC25 Windows/C++14. [по коду]

## Назначение и файлы

Палитра управляет HTML-интерфейсом, пользовательской видимостью, обновлением выделения, монитором свойств, классификацией и проверкой правил Spec. [по коду]

- `Sources/AddOn/dialogs/BrowserPalette.cpp`, `Sources/AddOn/dialogs/BrowserPalette.hpp` — окно, события, допуск чтения модели, callbacks моста. [по коду]
- `Sources/AddOnResources/RFIX/HTML/Interface_ru.html` — редактируемый интерфейс; `Sources/AddOnResources/RFIX/HTML/Interface_en.html` — генерируемый перевод; `Sources/AddOnResources/RFIX/HTML/i18n/en.json` — каталог EN. [по коду]
- `Tools/localize_html.js` — инструменты локализации. `LoadHtmlFromResource` читает ресурс `DATA` с ID `ID_ADDON_HTML + isEng()`, освобождает handle и передаёт текст в `browser.LoadHTML`; это не прямое чтение HTML с диска во время работы палитры. [по коду]

## API и жизненный цикл

| Символ | Контракт |
|---|---|
| `ShowOrHideBrowserPalette` | Создаёт экземпляр при необходимости и переключает явную видимость через `SetUserVisible`. [по коду] |
| `BrowserPalette::CreateInstance`, `GetInstance`, `HasInstance` | Единственный экземпляр хранится в статическом `GS::Ref`; создание включает KeepInMemory. [по коду] |
| `BrowserPalette::DestroyInstance` | Сбрасывает статическую ссылку; деструктор завершает обработку событий и отсоединяет observer. [по коду] |
| `BrowserPalette::Show(bool)` | Показывает окно; с reload восстанавливает развёрнутую ширину и перезагружает HTML, без reload ставит pending-refresh. [по коду] |
| `BrowserPalette::Hide` | Временно скрывает окно без записи пользовательской настройки. [по коду] |
| `BrowserPalette::SetUserVisible` | Отменяет временное восстановление, показывает/скрывает окно и сохраняет `showpalette` через SyncSettings. [по коду] |
| `BrowserPalette::InitBrowserControl` | Регистрирует мост и подписку loading до загрузки страницы; успешное завершение loading ставит pending-refresh. [по коду] |
| `BrowserPalette::RegisterACAPIJavaScriptObject` | Создаёт объект `ACAPI`, регистрирует callbacks; результат `RegisterAsynchJSObject` хранится в `jsObjectRegistered`. [по коду] |
| `BrowserPalette::RegisterPaletteControlCallBack` | Регистрирует modeless-палитру для перечисленных в функции типов окон. [по коду] |

Мост принадлежит браузерному контролу: reload страницы не заменяет его. Крестик вызывает `SetUserVisible(false)`, а не уничтожение экземпляра. `HidePalette_Begin` запоминает только действительно видимое окно; `HidePalette_End` потребляет этот маркер и восстанавливает окно через `Show(false)` без сброса вкладки и фильтров. Обычные `Show`/`Hide` настройку не записывают. [по коду]

## Отложенное чтение и допуск модели

### `BrowserPalette::SelectionChangeHandler(const API_Neig*)`

Проверяет `suppressSelectionRefresh`, наличие/видимость палитры и `GetCatchSelectionChanges`. При допуске только ставит `selectionRefreshPending`, не читает выделение и не выполняет JS из уведомления. Программная подсветка/зум подавляют refresh своим guard. [по коду]

### `BrowserPalette::PanelIdle` и `ManualGetSelection`

`PanelIdle` проверяет pending и `CanAccessModel`, сбрасывает pending до попытки и вызывает `ManualGetSelection`. Чтение выделения идёт внутри `ACAPI_CallCommand` под `modelReadInProgress`; guard и команда завершаются до `UpdateSelectionInfoInUI`/`ExecuteJS`. `APIERR_REFUSEDCMD` оставляет повтор, другая ошибка не зацикливает его. Переданный пустой snapshot не перечитывается; NULL GUID исключаются перед передачей в HTML. [по коду]

### `BrowserPalette::CreateModelReadFunction`

- Общий wrapper для `GetPropertiesList`, `GetPropertyValue`, `GetSpecRuleProperties`, `CheckSpecRuleByPropertyGuid`. `CanAccessModel` требует видимости, enabled browser, нулевой `modelAccessBlockDepth` и отсутствия повторного чтения. [по коду]
- Callback исполняется внутри `ACAPI_CallCommand`; `GS::OnExit` снимает `modelReadInProgress`. Отказ допуска/команды даёт непустой ответ `status:busy`, прочая ошибка или null-ответ — `status:error`; `ok/success:false`, `common:null` и пустые совместимые поля не являются успешной проверкой. [по коду]
- Автоповтор через pending относится только к `GetPropertiesList`/`GetPropertyValue`; проверку правила пользователь повторяет явно. `DisableItems_Begin/End` учитывают глубину независимо от существования окна; включение/выключение items применяется и к скрытому экземпляру. [по коду]
- `ResetPropertyToDefault` готовит выделение и свойства внутри отдельной read-команды, затем выполняет undo-запись вне неё; при отказе чтения запись не запускается. Запись автоматически не повторяется. [по коду]

Вызывает/вызывается из: приведённые связи подтверждены телами функций и регистрацией callbacks, не полным свежим callHierarchy. Полнота внешних callers и старого generated-графа для палитры не подтверждена. [по коду; полнота графа не проверено]

## Монитор свойств

### Callback `GetPropertiesList`

Читает текущее выделение, пропускает непригодные типы через `FilterElementsByType` и применяет `maxSelectionCount`. Для каждого элемента запрашивает пользовательские определения и значения; при ошибке или отсутствии определений элемент пропускается. Возвращает JSON-строку с `elements` и фактическим `count`. [по коду]

Каждая запись свойства содержит `name`, `group`, строковое `value`, `valueType`, `propertyGuid`, `hasRule`, `isDefault`. Значение читается по элементу; `GetPropertyRuleFlag` даёт признак правила определения. `isDefault` сериализует именно `API_Property::isDefault`, а не результат строкового сравнения значения с default. Ошибка преобразования значения даёт пустую строку. [по коду]

### Локальные фильтры HTML

`ACBridge.getPropertiesList` объединяет записи по GUID свойства и собирает значения по элементам. `allEmpty` истинно, когда все собранные значения пусты или состоят из пробелов; `allDefault` — когда есть хотя бы одно значение и у всех собранных записей `isDefault === true`. Отсутствие свойства у части выделения не добавляет искусственных значений; признак наличия у всех (`allHave`) считается отдельно. [по коду]

`monitorPropertyVisible` последовательно применяет три независимых сессионных переключателя: только свойства с правилом (`monitorRulesOnly`), скрыть пустые (`monitorHideEmpty`), скрыть с дефолтным значением (`monitorHideDefault`). Все изначально выключены. Последние два пункта доступны в меню пресетов фильтра имён и работают по загруженным данным; фильтры имён и значений применяются вместе с этим предикатом. При смешанных пустых/непустых или default/custom значениях соответствующее свойство не скрывается целиком. [по коду]

`renderLoadedPropertyList` фильтрует копии списков, не меняя загруженный полный набор; пустые группы исключаются. Закрепления свойств и групп сессионные: закреплённые свойства формируют первую синтетическую группу, затем идут закреплённые группы без дублирования свойств. [по коду]

## Прочие контракты моста

- Строковые аргументы разбираются через `DynamicCast<JSValue>`, не `DynamicCast<JSArray>`. Сложные ответы сериализуются в JSON-строку; нельзя рассчитывать на передачу вложенного `JSObject`/`JSArray` через CEF. [по коду; ограничение моста — `AGENTS.md`]
- `GetSpecRuleProperties` собирает определения выделения либо проекта, дедуплицирует GUID и отмечает наличие описания Spec; `CheckSpecRuleByPropertyGuid` считает общую часть один раз, ограничивает число читаемых элементов и отдельно сериализует их результаты. [по коду]
- `GetPropertyValue` читает значения свойства отдельно по элементам; property-cache не является хранилищем этих значений. [по коду]
- Лимиты выделения задаются callbacks без аргументов (`SetLimit10`, `SetLimit50`, `SetLimit100`, `SetLimit200`, `SetLimit1000`); начальный лимит — 10. [по коду]
- `OpenWebsite` принимает строку, возвращает непустой `JSValue(bool)`; Windows использует `ShellExecuteW` с проверкой результата `> 32`, macOS — запуск `open` через `GS::Process`. Исполнение macOS-пути не подтверждено. [по коду; macOS не проверено]
- Сворачивание учитывает `expandedClientWidth`, `expandedMinClientWidth`, `collapsedClientWidth`; для изменения ширины docked-окно временно снимается с dock, минимальная ширина ослабляется перед сжатием. [по коду]
- В `BrowserPalette.cpp` отсутствуют вызовы `DBprnt` и замер через `std::clock`; обработка ошибок по-прежнему содержит возвращаемые fallback-ответы и `msg_rep` для ошибок сброса свойств. Отсутствие отладочных строк не означает отсутствия диагностики вообще. [по коду]

## Версионные условия

Псевдонимы `DG::JS*` на `JS::*` находятся под `ServerMainVers_2700`; `DGBrowser.hpp` подключён явно. Объявления callbacks учитывают `ServerMainVers_2800` для `__ACENV_CALL`, чтение пар HashTable — изменения представления value. Тип заголовка элемента извлекается через `GetElemTypeID`, а не прямой доступ к старому `typeID`. Здесь проверены условия живого исходника; совместимость всех поддерживаемых SDK/macOS этим проходом не проверена. [по коду; прочие сборки не проверено]

## Граница верификации

Свежий MCP documentSymbols для `BrowserPalette.cpp` сопряжён с текущими исходниками; исходник на проходе не изменялся. Два мониторных фильтра приняты владельцем ручной проверкой в Archicad 25, что зафиксировано в `IDEA.md`; это приёмка владельца, не самостоятельный native-прогон автора документации. [по MCP/исходникам и записи приёмки владельцем]

Исходный ODB assertion в nested-3D/Teamwork-сценарии, завершение приложения без LoaderLock и полная матрица платформ/SDK остаются непроверенными. `PanelIdle`/успешный admission не объявляются универсальным барьером всех контекстов чтения модели. Сборки, тесты и действия с host/PLN/APX в этом проходе не выполнялись. [не проверено]
