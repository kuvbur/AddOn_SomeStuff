//------------ kuvbur 2022 ------------`
#include "ACAPinc.h"

#include "api_headers/APIEnvir.h"

#include "Dimensions.hpp"

#include "OnExit.hpp"
#include "Propertycache.hpp"
#include "Sync.hpp"

#define DIM_NOCHANGE 0
#define DIM_HIGHLIGHT_ON 1
#define DIM_HIGHLIGHT_OFF 2
#define DIM_CHANGE_ON 1
#define DIM_CHANGE_FORCE 2
#define DIM_CHANGE_OFF 3

GSErrCode DimAutoRoundOne (const API_Guid &elemGuid, const SyncSettings &syncSettings, bool checktype) {
    if (!ACAPI_Element_Filter (elemGuid,
                               APIFilt_InMyWorkspace | APIFilt_HasAccessRight | APIFilt_IsEditable |
                                   APIFilt_IsVisibleByRenovation | APIFilt_IsInStructureDisplay | APIFilt_OnVisLayer)) {
        return NoError;
    }
    if (checktype) {
        API_ElemTypeID elementType;
        if (GetTypeByGUID (elemGuid, elementType) != NoError)
            return NoError;
        if (elementType != API_DimensionID)
            return NoError;
    }
    return DimAutoRound (elemGuid, syncSettings, false);
}

// -----------------------------------------------------------------------------
// Обработка одного размера
// -----------------------------------------------------------------------------
GSErrCode DimAutoRound (const API_Guid &elemGuid, const SyncSettings &syncSettings, bool isUndo) {
    GSErrCode err = NoError;
    API_Element element = {};
    element.header.guid = elemGuid;
    err = ACAPI_Element_Get (&element);
    if (err != NoError) {
        msg_rep ("DimAutoRound", "ACAPI_Element_Get", err, elemGuid);
        return err;
    }
    if (!element.header.hasMemo)
        return err;
    // Повторно проверим тип - проверка бесплатная, но в DimRoundAll() мы можем вызвать DimAutoRound() на всех
    // элементах, а не только на размерах
    if (GetElemTypeID (element.header) != API_DimensionID)
        return NoError;
    // Проверяем - на находится ли размер в модуле
    if (element.header.hotlinkGuid != APINULLGuid)
        return NoError;
    short pen_dimenstion = element.dimension.linPen;
    short pen_original = element.dimension.defNote.notePen;
    short pen_rounded = 0;
    bool flag_change_rule = false;
    GS::UniString kstr = GS::UniString::Printf ("%d", pen_dimenstion);
    GS::Array<DimRule> rules = {}; // Массив найденных правил
    const DimRules &dimrules = PROPERTYCACHE ().dimrules;
    if (const auto *pd = dimrules.GetPtr (kstr)) {
        rules.Push (*pd);
    }
    // Если в файле только одно правило, и оно уже найдено - не смысла запрашивать имя слоя
    if (!(!rules.IsEmpty () && dimrules.GetSize () == 1) && PROPERTYCACHE ().hasLayerNameInDimRules) {
        GS::UniString layert = ParamHelpers::GetLayerFromCache (element.header.layer);
        for (GS::HashTable<GS::UniString, DimRule>::ConstPairIterator cIt = dimrules.EnumeratePairs (); cIt != NULL;
             ++cIt) {
#ifdef ServerMainVers_2800
            const DimRule &d = cIt->value;
#else
            const DimRule &d = *cIt->value;
#endif
            if (!d.layer.IsEmpty () && layert.Contains (d.layer))
                rules.Push (d);
        }
    }
    // Нет подходящего привали - выходим
    if (rules.IsEmpty ())
        return err;
    API_ElementMemo memo = {};
    auto cleanupMemoContentUStr = [&memo, &element] () {
        if (memo.dimElems != nullptr) {
            for (Int32 i = 0; i < element.dimension.nDimElem; i++) {
                if ((*memo.dimElems)[i].note.contentUStr != nullptr) {
                    delete (*memo.dimElems)[i].note.contentUStr;
                    (*memo.dimElems)[i].note.contentUStr = nullptr;
                }
            }
        }
    };
    const GS::OnExit memoGuard ([&memo, &cleanupMemoContentUStr] () {
        cleanupMemoContentUStr ();
        ACAPI_DisposeElemMemoHdls (&memo);
    });

    err = ACAPI_Element_GetMemo (element.header.guid, &memo);
    if (err != NoError) {
        msg_rep ("DimAutoRound", "ACAPI_Element_GetMemo", err, elemGuid);
        return err;
    }
    if (memo.dimElems == nullptr || element.dimension.nDimElem < 1) {
        return NoError;
    }

    API_ElemTypeID elementType = API_ZombieElemID;
#ifdef ServerMainVers_2600
    elementType = (*memo.dimElems)[0].base.base.type.typeID;
#else
    elementType = (*memo.dimElems)[0].base.base.typeID;
#endif // AC_26
    if (elementType == API_OpeningID) {
        return NoError;
    }
    if (is_equal ((*memo.dimElems)[0].dimVal, 0) && elementType == API_ColumnID) {
        return NoError;
    };
    API_Element mask = {};
    ACAPI_ELEMENT_MASK_CLEAR (mask);
    GS::UniString content;
    bool flag_write = false;
    // Правила одного размера используют один базовый элемент. Собираем требуемые
    // параметры в общий словарь, чтобы прочитать элемент только один раз.
    ParamDictValue pread_elem_base = {};
    for (const auto &dimrule : rules) {
        for (GS::HashTable<GS::UniString, ParamValue>::ConstPairIterator cIt = dimrule.paramDict.EnumeratePairs ();
             cIt != NULL;
             ++cIt) {
#ifdef ServerMainVers_2800
            if (!pread_elem_base.ContainsKey (cIt->key))
                pread_elem_base.Put (cIt->key, cIt->value);
#else
            if (!pread_elem_base.ContainsKey (*cIt->key))
                pread_elem_base.Put (*cIt->key, *cIt->value);
#endif
        }
    }

    bool opaque = element.dimension.defNote.opaque; // значение фона для всего размера
    for (Int32 k = 1; k < element.dimension.nDimElem; k++) {
        const API_NoteContentType originalContentType = (*memo.dimElems)[k].note.contentType;
        UInt32 flag_change = DIM_NOCHANGE;
        UInt32 flag_highlight = DIM_NOCHANGE;
#ifdef ServerMainVers_2600
        elementType = (*memo.dimElems)[k].base.base.type.typeID;
#else
        elementType = (*memo.dimElems)[k].base.base.typeID;
#endif // AC_26
       // TODO Баг в архикаде - при обработке размеров, привязанных к колонне - они слетают.
        if (is_equal ((*memo.dimElems)[k].dimVal, 0) && elementType == API_ColumnID) {
            return NoError;
        };
        if (elementType == API_OpeningID) {
            return NoError;
        }
        if (is_equal ((*memo.dimElems)[k].dimVal, 0)) {
            continue;
        }
        content = GS::UniString ((*memo.dimElems)[k].note.content);
        // Все правила сравниваются с исходным текстом. Изменения memo от предыдущего
        // правила не должны влиять на решение следующего.
        const GS::UniString originalContent = content;
        GS::UniString custom_txt;
        API_Guid ref_elemGuid = (*memo.dimElems)[k].base.base.guid;
        bool is_sameGUID = (ref_elemGuid == (*memo.dimElems)[k - 1].base.base.guid);
        if (!is_sameGUID)
            ref_elemGuid = APINULLGuid;
        // Для каждой размерной точки нужна своя копия: DimParse помечает
        // прочитанные параметры valid и не должен менять общий словарь.
        ParamDictValue pread_elem_dict = pread_elem_base;
        const bool pread_elem_need = (ref_elemGuid != APINULLGuid);
        if (pread_elem_need)
            ParamHelpers::Read (ref_elemGuid, pread_elem_dict);
        bool is_wall = (elementType == API_WallID);
        bool checkMeasuredPen = false;
        bool hasRoundingPen = false;
        for (const auto &dimrule : rules) {
            pen_rounded = dimrule.pen_rounded;
            flag_change_rule = dimrule.flag_change;
            short pen = pen_rounded;
            // До изменения пера возвращаем значение по умолчанию для всего размера.
            pen_original = pen_dimenstion;
            bool flag_deletewall =
                is_wall && is_sameGUID && dimrule.flag_deletewall && (element.dimension.nDimElem > 2);
            if (!flag_deletewall && !dimrule.flag_reset &&
                (dimrule.has_round_value || !dimrule.expression.IsEmpty ()) &&
                DimParse ((*memo.dimElems)[k].dimVal,
                          ref_elemGuid,
                          originalContentType,
                          originalContent,
                          custom_txt,
                          flag_change,
                          flag_highlight,
                          dimrule,
                          pread_elem_need ? &pread_elem_dict : nullptr)) {
                // Правило может запрещать замену текста. Выражение помечается FORCE,
                // поскольку его вычисленный результат должен быть записан независимо от флага.
                if (!flag_change_rule && flag_change != DIM_CHANGE_FORCE)
                    flag_change = DIM_CHANGE_OFF;
                // Записываем memo только если правило выбрало пользовательский текст.
                if (flag_change == DIM_CHANGE_ON || flag_change == DIM_CHANGE_FORCE) {
                    flag_write = true;
                    (*memo.dimElems)[k].note.contentType = API_NoteContent_Custom;
                    if ((*memo.dimElems)[k].note.contentUStr != nullptr)
                        delete (*memo.dimElems)[k].note.contentUStr;
                    (*memo.dimElems)[k].note.contentUStr = new GS::UniString (custom_txt);
                    (*memo.dimElems)[k].note.opaque = opaque;
                }
                // Возврат к измеренному значению нужен лишь после ранее записанного
                // пользовательского текста; иначе memo уже соответствует требуемому состоянию.
                if (flag_change == DIM_CHANGE_OFF && originalContentType != API_NoteContent_Measured &&
                    flag_change_rule) {
                    flag_write = true;
                    (*memo.dimElems)[k].note.contentType = API_NoteContent_Measured;
                    if ((*memo.dimElems)[k].note.contentUStr != nullptr)
                        delete (*memo.dimElems)[k].note.contentUStr;
                    (*memo.dimElems)[k].note.contentUStr = new GS::UniString ("");
                    (*memo.dimElems)[k].note.opaque = opaque;
                }
                if (flag_highlight != DIM_NOCHANGE)
                    hasRoundingPen = true;
                if (flag_highlight == DIM_HIGHLIGHT_OFF)
                    pen = pen_original;
                if (dimrule.flag_custom && originalContentType == API_NoteContent_Custom)
                    pen = pen_rounded;
                // Для подсветки меняем только реально отличающееся перо, чтобы не
                // создавать событие изменения при уже корректном оформлении.
                if (flag_highlight != DIM_NOCHANGE && (*memo.dimElems)[k].note.notePen != pen) {
                    flag_write = true;
                    (*memo.dimElems)[k].note.notePen = pen;
                    (*memo.dimElems)[k].note.opaque = opaque;
                }
            }
            // Удаление толщин стен
            if (flag_deletewall) {
                if (!content.IsEmpty ()) {
                    flag_write = true;
                    (*memo.dimElems)[k].note.contentType = API_NoteContent_Custom;
                    if ((*memo.dimElems)[k].note.contentUStr != nullptr)
                        delete (*memo.dimElems)[k].note.contentUStr;
                    (*memo.dimElems)[k].note.contentUStr = new GS::UniString ("");
                }
                if ((*memo.dimElems)[k].note.opaque) {
                    flag_write = true;
                    (*memo.dimElems)[k].note.opaque = false;
                }
            }
            // Сброс пользовательского текста
            if (dimrule.flag_reset && originalContentType != API_NoteContent_Measured) {
                flag_write = true;
                (*memo.dimElems)[k].note.notePen = pen_original;
                (*memo.dimElems)[k].note.contentType = API_NoteContent_Measured;
                if ((*memo.dimElems)[k].note.contentUStr != nullptr)
                    delete (*memo.dimElems)[k].note.contentUStr;
                (*memo.dimElems)[k].note.contentUStr = new GS::UniString ("");
                (*memo.dimElems)[k].note.opaque = opaque;
            }
            // Проверка перебитых размеров
            if (dimrule.flag_custom) {
                if (originalContentType == API_NoteContent_Custom && (*memo.dimElems)[k].note.notePen != pen_rounded) {
                    flag_write = true;
                    (*memo.dimElems)[k].note.notePen = pen_rounded;
                }
                if (originalContentType == API_NoteContent_Measured)
                    checkMeasuredPen = true;
            }
        }
        // Отдельный CheckCustom не должен отменять подсветку другого правила этой точки.
        if (checkMeasuredPen && !hasRoundingPen && (*memo.dimElems)[k].note.notePen != pen_original) {
            flag_write = true;
            (*memo.dimElems)[k].note.notePen = pen_original;
        }
    }
    if (flag_write) {
        if (!isUndo) {
            err = ACAPI_CallUndoableCommand ("Change dimension text", [&] () -> GSErrCode {
                return ACAPI_Element_Change (&element, &mask, &memo, APIMemoMask_All, true);
            });
        } else {
            err = ACAPI_Element_Change (&element, &mask, &memo, APIMemoMask_All, true);
        }
        if (err != NoError) {
            msg_rep ("DimAutoRound", "ACAPI_Element_Change", err, elemGuid);
        }
    }
    return err;
}

// -----------------------------------------------------------------------------
// Обрабатывает размер и решает - что с ним делать
//	flag_change - менять текст размера, сбросить или не менять (DIM_CHANGE_ON, DIM_CHANGE_OFF, DIM_NOCHANGE)
//	flag_highlight - изменять перо текста, сбросить на оригинальное или не менять (DIM_HIGHLIGHT_ON,
// DIM_HIGHLIGHT_OFF, DIM_NOCHANGE)
// -----------------------------------------------------------------------------
// Подстановка measuredvalue требует копии словаря правила.
bool DimParse (const double &dimVal,
               const API_Guid &elemGuid,
               const API_NoteContentType &contentType,
               const GS::UniString &content,
               GS::UniString &custom_txt,
               UInt32 &flag_change,
               UInt32 &flag_highlight,
               const DimRule &dimrule,
               const ParamDictValue *preadelem) {
    flag_change = DIM_NOCHANGE;
    flag_highlight = DIM_NOCHANGE;
    Int32 round_value = dimrule.round_value;
    bool only_show = (round_value < 1);
    if (only_show)
        round_value = 1;
    double dimVal_r = round (dimVal * 1000.0);
    Int32 dimValmm_round = 0;
    if (dimrule.classic_round_mode) {
        dimValmm_round =
            ceil_mod_classic (DoubleToInt32 (dimVal_r, "DimParse", "размер для округления", elemGuid), round_value);
    } else {
        dimValmm_round =
            ceil_mod (DoubleToInt32 (dimVal_r, "DimParse", "размер для округления", elemGuid), round_value);
    }
    double dx = only_show ? fabs (dimVal * 1000.0 - dimVal_r) : fabs (dimVal_r - dimValmm_round * 1.0);
    // Возвращаем вычисленный текст отдельно: content остаётся исходным для
    // сравнения каждого правила.
    custom_txt = GS::UniString::Printf ("%d", dimValmm_round);
    bool flag_expression = false; // В описании найдена формула
    if (!dimrule.expression.IsEmpty ()) {
        // Копия словаря нужна только для подстановки measuredvalue или параметров
        // привязанного элемента; иначе выражение использует исходные правила.
        const bool has_measuredvalue = (dimrule.paramDict.GetPtr ("{@gdl:measuredvalue}") != nullptr);
        const bool need_read_elem = (elemGuid != APINULLGuid);
        GS::UniString expression = dimrule.expression;
        bool replaced = false;
        if (has_measuredvalue || need_read_elem) {
            // Копия словаря — только при необходимости подстановки measuredvalue или чтения элемента
            ParamDictValue pdictvalue = dimrule.paramDict;
            if (has_measuredvalue) {
                if (ParamValue *pv = pdictvalue.GetPtr ("{@gdl:measuredvalue}")) {
                    ParamValue pvalue;
                    // В значение параметра передаётся уже округлённое измерение.
                    ParamHelpers::ConvertIntToParamValue (pvalue, "MeasuredValue", dimValmm_round);
                    pv->val = pvalue.val;
                    pv->isValid = true;
                }
            }
            if (preadelem != nullptr && !preadelem->IsEmpty ()) {
                // Dimensions.cpp-1: значения привязанного элемента предпрочитаны вызывающим
                // кодом (одно чтение на размер) — переносим их в копию словаря правила без
                // повторного ParamHelpers::Read. measuredvalue (уже подставлен выше) и прочие
                // уже заполненные значения не перезатираем — как и Read, который заполняет
                // только непрочитанные параметры. Отсутствующий ключ — страховочный fallback
                // на полное чтение.
                bool all_found = true;
                for (ParamDictValue::PairIterator cIt = pdictvalue.EnumeratePairs (); cIt != NULL; ++cIt) {
#ifdef ServerMainVers_2800
                    ParamValue &param = cIt->value;
                    const GS::UniString &key = cIt->key;
#else
                    ParamValue &param = *cIt->value;
                    const GS::UniString key = *cIt->key;
#endif
                    if (param.isValid)
                        continue;
                    if (const ParamValue *preadPtr = preadelem->GetPtr (key)) {
                        param.val = preadPtr->val;
                        param.isValid = preadPtr->isValid;
                    } else {
                        all_found = false;
                    }
                }
                if (!all_found)
                    ParamHelpers::Read (elemGuid, pdictvalue);
            } else if (need_read_elem) {
                // Fallback: словарь привязанного элемента не подготовлен вызывающим кодом
                // (вызов вне DimAutoRound) — читаем, как раньше.
                ParamHelpers::Read (elemGuid, pdictvalue);
            }
            replaced = ParamHelpers::ReplaceParamInExpression (pdictvalue, expression);
        } else {
            // Обычный путь: замена по оригинальному словарю правил без копии
            replaced = ParamHelpers::ReplaceParamInExpression (dimrule.paramDict, expression);
        }
        if (replaced) {
            // Вычисляем значения
            flag_expression = true;
            if (expression.Contains (STRFORMULASTART) && expression.Contains (STRFORMULAEND)) {
                flag_expression = EvalExpression (expression);
            }
            ReplaceCR (expression);
            custom_txt = expression;
        }
    }
    // Если указано округление до нуля - просто подсветим кривые размеры
    if (only_show) {
        flag_change = DIM_NOCHANGE;
        if (dx > 0.099) {
            flag_highlight = DIM_HIGHLIGHT_ON;
        } else {
            flag_highlight = DIM_HIGHLIGHT_OFF;
        }
    } else {
        // Если стоит пользовательский текст - сверим с вычисленным значением
        if (contentType == API_NoteContent_Custom) {
            if (flag_change == DIM_NOCHANGE && flag_expression == false && dx < 1.0) {
                flag_change = DIM_CHANGE_OFF;
                flag_highlight = DIM_HIGHLIGHT_OFF;
            }
            if (flag_change == DIM_NOCHANGE && custom_txt != content) {
                flag_highlight = DIM_HIGHLIGHT_ON;
                flag_change = DIM_CHANGE_ON;
            }
        }

        // Если стоит автотекст и формул нет - снимем выделение
        if (contentType == API_NoteContent_Measured) {
            if (flag_change == DIM_NOCHANGE && (flag_expression == true || dx >= 1.0)) {
                flag_change = DIM_CHANGE_ON;
                flag_highlight = DIM_HIGHLIGHT_ON;
            } else {
                flag_highlight = DIM_HIGHLIGHT_OFF;
            }
        }
    }
    if (flag_expression && flag_change == DIM_CHANGE_ON)
        flag_change = DIM_CHANGE_FORCE;
    // Принудительная запись выражения не зависит от обычного разрешения на замену текста.
    return (flag_change != DIM_NOCHANGE || flag_highlight != DIM_NOCHANGE);
}

// -----------------------------------------------------------------------------
// Округление всего доступного согласно настроек
// -----------------------------------------------------------------------------
void DimRoundAll (const SyncSettings &syncSettings, bool isUndo) {
    if (!PROPERTYCACHE ().hasDimAutotext)
        return;
#if defined(TESTING)
    DBprnt ("DimRoundAll start");
#endif
    GSErrCode err = NoError;
    if (!isUndo) {
        err = ACAPI_CallUndoableCommand ("Change dimension text", [&] () -> GSErrCode {
            DimRoundByType (API_DimensionID, syncSettings, true);
            return NoError;
        });
        if (err != NoError)
            msg_rep ("DimRoundAll", "ACAPI_CallUndoableCommand", err, APINULLGuid);
    } else {
        DimRoundByType (API_DimensionID, syncSettings, true);
    }
#if defined(TESTING)
    DBprnt ("DimRoundAll end");
#endif
}

// -----------------------------------------------------------------------------
// Флаг изменений элементов для отложенного округления размеров
// -----------------------------------------------------------------------------
// Любое уведомление об изменении элемента взводит флаг; смена выделения
// проверяет флаг и запускает общий обход размеров.
static bool g_ElementsChanged = false;
static bool g_DimScanInProgress = false;

// -----------------------------------------------------------------------------
// Взводит флаг изменений элементов
// -----------------------------------------------------------------------------
void NoteElementChanged () {
    // Собственный обход размеров не должен взводить флаг заново.
    if (!g_DimScanInProgress)
        g_ElementsChanged = true;
}

// -----------------------------------------------------------------------------
// Сброс флага изменений
// -----------------------------------------------------------------------------
// Фиксирует состояние как неизменённое: смена окна/этажа/базы не является изменением.
void DimResetProjectChangeMark () { g_ElementsChanged = false; }

// -----------------------------------------------------------------------------
// Округление размеров после смены выделения
// -----------------------------------------------------------------------------
void DimRoundAllOnSelectionChange () {
    if (!PROPERTYCACHE ().hasDimAutotext)
        return;
    if (!g_ElementsChanged)
        return; // между выделениями изменений не было
    if (IsDimensionScanThrottled ())
        return; // флаг сохраняется: изменение обработает следующая смена выделения
    g_ElementsChanged = false;
    SyncSettings syncSettings;
    LoadSyncSettingsFromPreferences (syncSettings, false);
    g_DimScanInProgress = true;
    DimRoundAll (syncSettings, false);
    g_DimScanInProgress = false;
}

// -----------------------------------------------------------------------------
// Округление одного типа размеров
// -----------------------------------------------------------------------------
bool DimRoundByType (const API_ElemTypeID &typeID, const SyncSettings &syncSettings, bool isUndo) {
    GSErrCode err = NoError;
    GS::Array<API_Guid> guidArray = {};
    err = ACAPI_Element_GetElemList (API_DimensionID,
                                     &guidArray,
                                     APIFilt_InMyWorkspace | APIFilt_HasAccessRight | APIFilt_IsEditable |
                                         APIFilt_IsVisibleByRenovation | APIFilt_IsInStructureDisplay |
                                         APIFilt_OnVisLayer);
    if (err != NoError)
        msg_rep ("DimAutoRound", "ACAPI_Element_GetElemList", err, APINULLGuid);
    if (guidArray.IsEmpty ())
        return false;
    for (const auto &guid : guidArray) {
        err = DimAutoRound (guid, syncSettings, isUndo);
        if (err != NoError)
            msg_rep ("DimAutoRound", "DimAutoRound", err, guid);
#ifdef ServerMainVers_2700
        if (ACAPI_ProcessWindow_IsProcessCanceled ())
            return true;
#else
        if (ACAPI_Interface (APIIo_IsProcessCanceledID, nullptr, nullptr))
            return true;
#endif
    }
    return false;
}
