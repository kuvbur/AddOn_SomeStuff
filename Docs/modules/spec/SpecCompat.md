# spec/SpecCompat — контракт запуска Spec (имена полей и их инварианты)

> Состояние кода: `a2a388f` (2026-11-26). AC25 Windows/C++14.
> Карточка описывает контракт кода, а не приёмку. Номера строк не держим: координаты символов — в `Docs/_generated/symbols.json`.

## Назначение

Явная фиксация публичного контракта non-interactive запуска Spec: имена полей ответа и входа, порядок счётчиков этапов, перевод кода запуска в строку статуса. Модуль не преобразует формат и не меняет значения — он объявляет, что считается контрактом; сборка ответа остаётся в `SpecCommand`, но обязана брать имена полей отсюда. Отступление от контракта — намеренное изменение, а не случайность. [из комментария, SpecCompat.hpp]

Модуль **не** под `#ifdef TESTING`: контракт обязан быть защищён в обычной сборке, иначе адаптер был бы недостижим из порта. [по коду]

## Публичный API

| Объект | Содержимое |
|---|---|
| `ResponseFieldNames` | 16 имён верхнего уровня: `status`, `resultCode`, `elementsToCreate`, `elementsToModify`, `elementsToDelete`, `elapsedSeconds`, `includeParameters`, `hasPrimaryError`, `hasRecoveryError`, `hasUnconfirmedCreate`, `prepareFailureStage`, `created`, `modified`, `deleted`, `rules`, `messages` |
| `NestedFieldNames` | `attempted`, `succeeded`, `failed`, `element`, `guid`, `rule`, `message` (`guid` объявлено, но в проверяемую группу не входит) |
| `RuleFieldNames` | `name`, `created`, `modified`, `deleted` — строка статистики по правилу |
| `MessageFieldNames` | `ruleName`, `text` |
| `ElementFieldNames` | `guid`, `property`, `sourceElement`, `gdlParameter` |
| `PropertyFieldNames` | `name`, `value` |
| `InputFieldNames` | `placementPoint`, `ruleNames`, `includeParameters`, `x`, `y` |
| `ErrorFieldNames` | `errorCode`, `errorMessage` |
| `StageCounterNames[4]` | `create`, `grouping`, `gdl`, `deleteOld` — порядок совпадает с полями ответа |
| `StatusText (GSErrCode)` | `NoError` → `"completed"`, любой другой код → `"failed"` |
| `VerifyResponseFields ()` | Проверка формы контракта; возвращает число нарушений (0 — форма в порядке) |

Внутренние функции анонимного namespace: `IsUsableName` (непустое имя без `/` и `:`), `CountGroupFailures` (число непригодных и повторяющихся имён в группе).

## Контракт формы

`VerifyResponseFields` проверяет **инварианты имён**, а не их совпадение с литералами из этого же модуля (такое сравнение всегда зелёное и ничего не ловит):

1. имя непустое и не `nullptr` — иначе поле теряет форму ответа;
2. в имени нет разделителей `/` и `:` — иначе ломается разбор дампа на стенде;
3. имена внутри группы попарно различны — иначе второе добавление в `ObjectState` отвергается и поле молча пропадает;
4. имя этапа не совпадает ни с одним полем верхнего уровня — иначе вложенный объект и строка столкнулись бы в одном `ObjectState`.

Группы проверяются раздельно: 16 имён ответа, 5 имён входа, 4 поля элемента, 2 поля свойства, 6 вложенных, 4 поля статистики правила, 2 поля сообщения, 4 имени счётчиков этапов. Значения полей не проверяются — они зависят от модели; для этого есть прогоны на стенде.

Обе ветви статуса проверяются вместе с третьей (`APIERR_CANCEL` → не `"completed"`): ошибка в любой сделала бы ответ неоднозначным. [по коду]

## Границы

- Модуль не обращается к модели: `ACAPI_*` в нём нет.
- Модуль не собирает ответ — объявляет имена. Проверка формы в обычной сборке не вызывается: единственный вызов — из набора тестов, поэтому нарушение формы попадёт в продуктовую сборку и будет замечено только набором.
- `required: ["placementPoint"]` JSON-схемы остаётся литералом в порту и здесь не проверяется.

## Зависимости

- `ACAPinc.h`, `spec/Spec.hpp` [по include]
- Используется в: `json_commands/SpecCommand.cpp` (`ResponseFieldNames::status` + `StatusText` при сборке ответа), `tests/TestSpec.cpp` (`VerifyResponseFields`, `StatusText`)
