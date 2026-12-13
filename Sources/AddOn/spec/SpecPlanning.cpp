//------------ kuvbur 2022 ------------
#include <cmath>

#include "SpecPlanning.hpp"

// Чтение вклада и сверка строк спецификации.
namespace Spec {
    namespace {
        // fromGDLArray имеет приоритет над fromMaterial: отказ в первой строке
        // массива считается ошибкой источника, в последующих — нет.
        inline bool ReadIsError (const ParamValue &pvalue, bool fromMaterial) {
            bool is_error = !fromMaterial;
            if (pvalue.fromGDLArray)
                is_error = pvalue.val.array_row_start == 1;
            return is_error;
        }
    } // namespace

    // Формирует первую часть вклада одного источника: проверяет флаг группы,
    // собирает ключ строки и читает суммы. Не читает выходные поля и не решает,
    // создавать ли строку; непрочитанные поля возвращает во вкладе вызывающему.
    RuleContribution BuildContribution (const API_Guid &elemguid,
                                        UInt32 groupIndex,
                                        const GroupSpec &group,
                                        const GroupSlotBinding &binding,
                                        const SpecValueReader &reader,
                                        const ParamDict &notFoundParame,
                                        const ParamDict &notFoundUnic) {
        RuleContribution contribution = {};
        contribution.source = elemguid;
        contribution.groupIndex = groupIndex;

        // --- флаг группы ---
        // Флаг читается до уникальных параметров; выключенный источник исключается.
        bool flag = true;
        if (!group.flag_paramrawname.IsEmpty ()) {
            ParamValue pvalue = {};
            if (reader.Read (elemguid, group.flag_paramrawname, pvalue, group.n_layer)) {
                flag = pvalue.val.boolValue;
            } else {
                contribution.flagReadFailed = true;
            }
        }
        if (!flag) {
            contribution.status = ContributionStatus::Excluded;
            return contribution;
        }

        // --- уникальные параметры и ключ строки ---
        // Даже при неудачном чтении в ключ добавляется ATSIGN с пустым значением.
        bool hasunic = true;
        GS::UniString key;
        for (const GS::UniString &rawname : group.unic_paramrawname) {
            ParamValue pvalue = {};
            if (!reader.Read (elemguid, rawname, pvalue, group.n_layer)) {
                hasunic = false;
                MissingField field = {};
                field.rawname = rawname;
                field.isError = ReadIsError (pvalue, group.fromMaterial);
                contribution.missingUnic.Push (field);
                if (field.isError)
                    contribution.hasReadError = true;
                // Счётчик notFoundUnic — на всё правило; вклад только читает
                // его, чтобы вызывающая не повторяла сообщение для того же поля.
                (void)notFoundUnic;
            }
            GS::UniString val = pvalue.val.uniStringValue;
            val.ReplaceAll ("  ", SPACESTRING);
            val.Trim ();
            key = key + ATSIGN + val;
        }
        contribution.key = key;
        contribution.hasKey = hasunic;
        if (!hasunic) {
            contribution.status = ContributionStatus::Excluded;
            return contribution;
        }
        contribution.isIncluded = true;

        // --- суммируемые слоты ---
        for (const SlotBinding &slot : binding.sumSlots) {
            const GS::UniString &rawname = *slot.rawname;
            ParamValue pvalue = {};
            if (slot.isSumLiteral) {
                ParamHelpers::ConvertIntToParamValue (pvalue, rawname, 1);
            } else {
                if (!reader.Read (elemguid, rawname, pvalue, group.n_layer)) {
                    pvalue.isValid = false;
                    MissingField field = {};
                    field.rawname = rawname;
                    field.isError = ReadIsError (pvalue, group.fromMaterial);
                    contribution.missingSum.Push (field);
                    if (field.isError)
                        contribution.hasReadError = true;
                    if (notFoundParame.ContainsKey ("sum:" + rawname))
                        (void)0; // счётчик уже содержит это поле: сообщение не повторяется
                }
            }
            // Суммирование адресует поля по позиции: пропуск не сдвигает следующие суммы.
            contribution.outSumParam.Push (pvalue);
        }

        // Выходные слоты здесь НЕ читаются: для этого нужно знать, первый ли
        // это представитель ключа, а словаря элементов у вклада нет. См.
        // ReadContributionOutputs.
        contribution.hasSumSlots = contribution.outSumParam.GetSize () > contribution.missingSum.GetSize ();
        contribution.status = ContributionStatus::Partial;
        return contribution;
    }

    // --------------------------------------------------------------------
    // Дополняет вклад выходными значениями и ключом выхода. Вызывающий делает
    // это только для первого источника с данным ключом строки; ошибки чтения
    // остаются во вкладе, а решение о сообщении принимает PlanRuleRows.
    // --------------------------------------------------------------------
    void ReadContributionOutputs (const API_Guid &elemguid,
                                  const GroupSpec &group,
                                  const GroupSlotBinding &binding,
                                  const SpecValueReader &reader,
                                  FormatString &fstr,
                                  RuleContribution &contribution) {
        GS::UniString keyOut;
        for (const SlotBinding &slot : binding.outSlots) {
            const GS::UniString &rawname = *slot.rawname;
            ParamValue pvalue = {};
            if (reader.Read (elemguid, rawname, pvalue, group.n_layer)) {
                contribution.outParam.Push (pvalue);
                keyOut = keyOut + ATSIGN + ParamHelpers::ToString (pvalue, fstr);
            } else {
                MissingField field = {};
                field.rawname = rawname;
                field.isError = ReadIsError (pvalue, group.fromMaterial);
                contribution.missingOut.Push (field);
                if (field.isError)
                    contribution.hasReadError = true;
            }
        }
        contribution.keyOut = keyOut;
        contribution.outputsRead = true;
        contribution.hasOutSlots = !contribution.outParam.IsEmpty ();
        contribution.isComplete = contribution.hasOutSlots && contribution.hasSumSlots &&
                                  contribution.missingOut.IsEmpty () && contribution.missingSum.IsEmpty ();
    }

    // Определяет статус вклада по включению источника, чтению выходных слотов
    // и фактическому числу прочитанных слотов. Не меняет вклад и не заменяет
    // проверку схемы перед добавлением строки.
    ContributionStatus ClassifyContribution (const RuleContribution &contribution,
                                             UInt32 schemaOutSlots,
                                             UInt32 schemaSumSlots) {
        if (!contribution.isIncluded)
            return ContributionStatus::Excluded;
        if (!contribution.outputsRead)
            return contribution.hasSumSlots ? ContributionStatus::Partial : ContributionStatus::Empty;
        // Ни одного прочитанного значения — вклад пустой, а не частичный:
        // различать это важно, потому что в агрегат пустой вклад не
        // добавляет ни источника, ни нулевого слота.
        if (contribution.outParam.IsEmpty () &&
            contribution.outSumParam.GetSize () == contribution.missingSum.GetSize ())
            return ContributionStatus::Empty;
        // Сравнение со схемой даёт статус вклада, но не отменяет проверку в
        // цикле: фактическое число слотов известно лишь после чтения.
        if (contribution.outParam.GetSize () == schemaOutSlots &&
            contribution.outSumParam.GetSize () == schemaSumSlots && contribution.missingSum.IsEmpty () &&
            contribution.missingOut.IsEmpty ())
            return ContributionStatus::Complete;
        return ContributionStatus::Partial;
    }

    // Сборка общей схемы слотов строки. Внутренняя функция модуля: наружу она не
    // нужна, потому что схема всегда строится сама при создании строки.
    namespace {
        // Схема первого вклада: выходные слоты, затем суммы. Имена берутся
        // из правила по позиции, при отсутствии имени используется EMPTYSTRING.
        void BuildOutputSlots (Element &row, const SpecRule &rule, const RuleContribution &contribution) {
            row.out_slots.Clear ();
            for (UInt32 i = 0; i < contribution.outParam.GetSize (); i++) {
                OutputSlot slot = {};
                slot.rawname = i < rule.out_paramrawname.GetSize () ? rule.out_paramrawname[i] : EMPTYSTRING;
                slot.value = contribution.outParam[i];
                slot.isSum = false;
                row.out_slots.Push (slot);
            }
            for (UInt32 i = 0; i < contribution.outSumParam.GetSize (); i++) {
                OutputSlot slot = {};
                slot.rawname = i < rule.out_sum_paramrawname.GetSize () ? rule.out_sum_paramrawname[i] : EMPTYSTRING;
                slot.value = contribution.outSumParam[i];
                slot.isSum = true;
                row.out_slots.Push (slot);
            }
        }
    } // namespace

    // --------------------------------------------------------------------
    // Добавляет суммы очередного источника в уже существующую строку.
    // При разных длинах складывает только общую начальную часть суммарных
    // слотов; невалидные пары и оставшиеся слоты не меняет.
    // --------------------------------------------------------------------
    void SumContributionIntoRow (Element &row, const RuleContribution &contribution) {
        // Суммируются первые общие суммарные слоты; при неполном вкладе
        // отсутствующие слоты не создаются и оставшиеся значения не меняются.
        // Граница сумм ищется ОБРАТНЫМ проходом: схема строится как «сначала
        // выходные, затем суммы», поэтому суммарные слоты образуют суффикс.
        // Прямой проход по всем слотам был бы O(выход + суммы) на каждый merge,
        // то есть стоимость слияния зависела бы от числа выходных полей.
        UInt32 accumulated = 0;
        for (GSIndex i = row.out_slots.GetSize () - 1; i >= 0; --i) {
            if (!row.out_slots[i].isSum)
                break;
            ++accumulated;
        }
        const UInt32 incoming = contribution.outSumParam.GetSize ();
        const UInt32 nsumm = accumulated < incoming ? accumulated : incoming;
        // Суммарные слоты занимают ПОСЛЕДНИЕ accumulated позиций схемы (порядок
        // нарочно: сначала выходные, затем суммы), поэтому первый из них имеет
        // индекс outSlots - accumulated.
        const UInt32 firstSumSlot = row.out_slots.GetSize () - accumulated;
        for (UInt32 j = 0; j < nsumm; j++) {
            OutputSlot &slot = row.out_slots[firstSumSlot + j];
            if (slot.value.isValid && contribution.outSumParam[j].isValid)
                slot.value.val = slot.value.val + contribution.outSumParam[j].val;
        }
    }

    // Добавляет вклад к строке с тем же ключом либо создаёт новую строку.
    // При создании проверяет схему; при несовпадении строка не попадает в rows,
    // но связь keyOut -> key уже могла попасть в outParam. Возвращает исход.
    RowAddition AddContributionToRow (ElementDict &rows,
                                      const RuleContribution &contribution,
                                      const SpecRule &rule,
                                      UInt32 schemaOutSlots,
                                      UInt32 schemaSumSlots,
                                      GS::HashTable<GS::UniString, GS::UniString> &outParam,
                                      GS::HashSet<GS::UniString> *rejectedKeys) {
        if (rows.ContainsKey (contribution.key)) {
            Element &exsists_element = rows.Get (contribution.key);
            // Порядок 2: источник дописывается ДО суммирования.
            exsists_element.elements.Push (contribution.source);
            SumContributionIntoRow (exsists_element, contribution);
            return RowAddition::Merged;
        }

        // Порядок 1: запись в outParam делается ДО проверки схемы, поэтому
        // ключ попадает в словарь даже для строки, которая будет отброшена.
        if (!outParam.ContainsKey (contribution.keyOut))
            outParam.Add (contribution.keyOut, contribution.key);

        Element row = {};
        // Схема строится до проверки соответствия; ключ уже записан в outParam.
        BuildOutputSlots (row, rule, contribution);
        if (!contribution.missingSum.IsEmpty () || !OutSlotsMatchSchema (row, schemaOutSlots, schemaSumSlots)) {
            // Отброшенная строка пометим ПО КЛЮЧУ СТРОКИ, а не по ключу выхода:
            // по ключу выхода отметился бы и отказ всего правила (все строки
            // отброшены разом), а сверке нужен именно факт «этой строки нет по
            // вине расчёта». Ключ строки уникален для elements, поэтому отметка
            // не смешивается с реально созданными строками.
            if (rejectedKeys)
                rejectedKeys->Add (contribution.key);
            return RowAddition::SchemaMismatch;
        }
        // Значения первого источника берутся из уже собранной схемы.
        row.subguid_paramrawname = rule.runState.destinationParamGuidName;
        row.subguid_rulevalue = rule.subguid_rulevalue;
        row.subguid_rulename = rule.subguid_rulename;
        row.favorite_name = rule.favorite_name;
        row.elements.Push (contribution.source);
        rows.Add (contribution.key, row);
        return RowAddition::Created;
    }

    // --------------------------------------------------------------------
    // Округление итоговых сумм вверх к кратному шагу (#318). Подробный
    // контракт — в объявлении SpecPlanning.hpp.
    // Арифметика: значение делим на шаг и округляем вверх; однако деление
    // точного кратного может дать чуть большее частное (0.49/0.07), и
    // ceil тогда сдвинул бы значение на целый шаг вверх. Защищаем только
    // частное в одном соседнем double от целого; общий is_equal здесь
    // мог бы выбрать нижнее кратное для действительно некратной суммы.
    // --------------------------------------------------------------------
    void RoundFinalSums (ElementDict &rows, double step) {
        if (!(step > 0.0))
            return;
        for (auto &cIt : rows) {
#ifdef ServerMainVers_2800
            Element &row = cIt.value;
#else
            Element &row = *cIt.value;
#endif
            for (OutputSlot &slot : row.out_slots) {
                // Суммирование касалось только суммарных слотов: выходные
                // значения первого источника округлять нельзя.
                if (!slot.isSum || !slot.value.isValid)
                    continue;
                if (!slot.value.val.canCalculate)
                    continue;
                const double value = slot.value.val.doubleValue;
                double rounded = value;
                if (value != 0.0) {
                    const double ratio = value / step;
                    if (!std::isfinite (ratio))
                        continue;
                    const double nearest = std::round (ratio);
                    const bool exactMultiple = ratio == nearest || std::nextafter (ratio, nearest) == nearest;
                    rounded = (exactMultiple ? nearest : std::ceil (ratio)) * step;
                    // Очень малое положительное частное может стать нулём:
                    // верхнее кратное положительной суммы всё равно равно шагу.
                    if (rounded == 0.0 && value > 0.0)
                        rounded = step;
                }
                // Экстремально малый шаг может переполнить частное до inf:
                // невыполнимое округление не пишем, слот остаётся как есть.
                if (!std::isfinite (rounded))
                    continue;
                if (slot.value.val.type == API_PropertyIntegerValueType) {
                    // Целый слот принимает только целый результат: 3 с шагом
                    // 0.7 дало бы 3.5, такое значение слот не представит.
                    const double nearestInt = std::floor (rounded + 0.5);
                    if (!is_equal (rounded, nearestInt))
                        continue;
                    rounded = nearestInt;
                }
                // Даже нулевая raw-сумма могла иметь ненулевой форматный итог.
                // Integer/String writers читают свои поля, а не doubleValue.
                slot.value.val.doubleValue = rounded;
                slot.value.val.rawDoubleValue = rounded;
                slot.value.val.hasrawDouble = true;
                slot.value.val.intValue = DoubleToInt32 (rounded, "Spec", "округление суммы до шага");
                slot.value.val.uniStringValue = ParamHelpers::ToString (slot.value);
            }
        }
    }

    namespace {
        bool SameSources (const Element &row, const ParamValue &stored) {
            GS::HashSet<API_Guid> expectedSources;
            for (const API_Guid &source : row.elements)
                expectedSources.Add (source);
            GS::HashSet<API_Guid> storedSources;
            GS::Array<GS::UniString> parts;
            StringSplt (stored.val.uniStringValue, SEMICOLON, parts, false);
            for (GS::UniString part : parts) {
                part.Trim ();
                GS::Guid source;
                if (source.ConvertFromString (part) != NoError || source.IsNull ())
                    return false;
                storedSources.Add (GSGuid2APIGuid (source));
            }
            if (storedSources.GetSize () != expectedSources.GetSize ())
                return false;
            for (const API_Guid &source : expectedSources) {
                if (!storedSources.Contains (source))
                    return false;
            }
            return true;
        }

        bool SameValues (const Element &row, const SpecValueReader &reader, const API_Guid &guid) {
            for (const OutputSlot &slot : row.out_slots) {
                ParamValue stored;
                if (!reader.Read (guid, slot.rawname, stored, 0))
                    return false;
                ParamValue value = slot.value;
                value.val.formatstring = stored.val.formatstring;
                ParamHelpers::ConvertByFormatString (value);
                if (value != stored)
                    return false;
            }
            return true;
        }
    } // namespace

    // --------------------------------------------------------------------
    // Сопоставляет рассчитанные строки с ранее размещёнными объектами правила.
    // Сопоставленные строки вынимает из elements; изменённые добавляет в
    // elementsMod, лишние GUID — в elementsDelete, остальные строки оставляет
    // для создания. plan, если передан, наблюдает те же решения, но не управляет ими.
    // --------------------------------------------------------------------
    void ReconcileExistingRows (const SpecRule &rule,
                                const SpecValueReader &reader,
                                const FormatString &fstr,
                                const GS::HashTable<GS::UniString, GS::UniString> &outParam,
                                const GS::HashSet<GS::UniString> *rejectedKeys,
                                ElementDict &elements,
                                ElementDict &elementsMod,
                                GS::Array<API_Guid> &elementsDelete,
                                SpecChangePlan *plan) {
        // План лишь отражает решения сверки; реальные изменения списков
        // выполняются независимо от того, передан ли plan.
        if (plan)
            plan->deleteOld = 1;
        // Отклонения в сверке сообщаются через msg_rep.
        auto report = [] (const GS::UniString &text) { msg_rep ("Spec", text, NoError, APINULLGuid); };

        // Обычный путь остаётся без второго индекса. При совпадении выходов
        // сохраняем все ключи, не меняя группировку вкладов по уникальным полям.
        GS::HashTable<GS::UniString, GS::Array<GS::UniString>> alternatives;
        GS::HashTable<API_Guid, GS::UniString> matches;
        if (!rule.runState.exsist_elements.IsEmpty () &&
            (elements.GetSize () > outParam.GetSize () || (rejectedKeys != nullptr && !rejectedKeys->IsEmpty ()))) {
            for (const auto &pair : elements) {
#ifdef ServerMainVers_2800
                const auto &key = pair.key;
                const Element &row = pair.value;
#else
                const auto &key = *pair.key;
                const Element &row = *pair.value;
#endif
                GS::UniString output;
                for (const OutputSlot &slot : row.out_slots) {
                    if (!slot.isSum)
                        output += ATSIGN + ParamHelpers::ToString (slot.value, fstr);
                }
                const auto *first = outParam.GetPtr (output);
                if (first == nullptr || *first == key)
                    continue;
                if (!alternatives.ContainsKey (output)) {
                    alternatives.Add (output, {});
                    if (elements.ContainsKey (*first))
                        alternatives.Get (output).Push (*first);
                }
                alternatives.Get (output).Push (key);
            }
        }
        auto readOutput = [&] (const API_Guid &guid, GS::UniString &output) {
            for (const GS::UniString &name : rule.out_paramrawname) {
                ParamValue value = {};
                if (!reader.Read (guid, name, value, 0))
                    return false;
                output += ATSIGN + ParamHelpers::ToString (value, fstr);
            }
            return true;
        };
        if (!alternatives.IsEmpty ()) {
            // Сначала закрепляем точные связи всей группы: изменившаяся строка
            // не должна забрать GUID у следующей, оставшейся без изменений.
            const auto &link = rule.runState.destinationParamGuidName;
            GS::HashSet<GS::UniString> claimed;
            enum class Match { Exact, Sources, Values, Remaining };
            for (Match pass : {Match::Exact, Match::Sources, Match::Values, Match::Remaining}) {
                const bool bySources = pass == Match::Exact || pass == Match::Sources;
                if (bySources && link.IsEmpty ())
                    continue;
                for (const API_Guid &guid : rule.runState.exsist_elements) {
                    GS::UniString output;
                    if (matches.ContainsKey (guid) || !readOutput (guid, output))
                        continue;
                    const auto *keys = alternatives.GetPtr (output);
                    if (keys == nullptr)
                        continue;
                    ParamValue stored = {};
                    if (bySources && !reader.Read (guid, link, stored, 0))
                        continue;
                    for (const auto &key : *keys) {
                        if (claimed.Contains (key))
                            continue;
                        const Element &row = elements.Get (key);
                        if (bySources && !SameSources (row, stored))
                            continue;
                        if ((pass == Match::Exact || pass == Match::Values) && !SameValues (row, reader, guid))
                            continue;
                        matches.Add (guid, key);
                        claimed.Add (key);
                        break;
                    }
                }
            }
        }
        UnicGuid guids = {};
        for (const API_Guid &elemguid : rule.runState.exsist_elements) {
            GS::UniString key_out;
            if (!readOutput (elemguid, key_out)) {
                report ("!hasunic " + key_out);
                elementsDelete.Push (elemguid);
                if (plan)
                    plan->removals.Push ({elemguid, SpecChangePlan::DeleteReason::NoUniqueFields});
                guids.Add (elemguid, false);
                continue;
            }
            if (!outParam.ContainsKey (key_out)) {
                report ("out_param.ContainsKey (key_out) " + key_out);
                elementsDelete.Push (elemguid);
                if (plan)
                    plan->removals.Push ({elemguid, SpecChangePlan::DeleteReason::NoNewRow});
                guids.Add (elemguid, false);
                continue;
            }
            const auto *matched = matches.GetPtr (elemguid);
            const GS::UniString &key = matched != nullptr ? *matched : outParam.Get (key_out);
            if ((matched == nullptr && alternatives.ContainsKey (key_out)) || !elements.ContainsKey (key)) {
                // Строка по key_out есть в словаре выходов, но её нет в словаре
                // строк. Две причины, и их надо различать: строку могла забрать
                // другая пара раньше по этому же выходу, а могла отбросить
                // расчёт (проверка схемы либо отказ правила целиком). Порядок
                // сверки не меняется — меняется только НАЗВАНИЕ причины.
                const bool rejectedByCalc = rejectedKeys != nullptr && rejectedKeys->Contains (key);
                report (rejectedByCalc ? "!elements.ContainsKey (key), row rejected by calc " + key_out
                                       : "!elements.ContainsKey (key) " + key_out);
                elementsDelete.Push (elemguid);
                if (plan)
                    plan->removals.Push ({elemguid,
                                          rejectedByCalc ? SpecChangePlan::DeleteReason::RowRejectedByCalc
                                                         : SpecChangePlan::DeleteReason::RowAlreadyClaimed});
                guids.Add (elemguid, false);
                continue;
            }
            // Нашли в создаваемых элементах уже существующую комбинацию значений
            // Такой элемент можно модифицировать
            Element el = elements.Get (key);
            if (elementsMod.ContainsKey (key)) {
                report ("elementsMod.ContainsKey (key) " + key_out);
                elementsDelete.Push (elemguid);
                guids.Add (elemguid, false);
                continue;
            }
            bool flag_change = false;
            // Сравниваются значения и имена слотов самой строки: сначала
            // выходные, затем суммарные.
            for (const OutputSlot &slot : el.out_slots) {
                if (slot.isSum)
                    continue;
                const GS::UniString &rawname = slot.rawname;
                ParamValue pvalue = {};
                ParamValue elvalue = slot.value;
                if (!reader.Read (elemguid, rawname, pvalue, 0)) {
                    report ("Param not valid: " + rawname);
                    flag_change = true;
                }
                elvalue.val.formatstring = pvalue.val.formatstring;
                ParamHelpers::ConvertByFormatString (elvalue);
                if (elvalue != pvalue) {
                    GS::UniString old_s = "old ";
                    GS::UniString new_s;
                    if (pvalue.type != API_PropertyStringValueType) {
                        old_s += FormatStringFunc::NumToString (pvalue.val.doubleValue, pvalue.val.formatstring);
                        new_s += FormatStringFunc::NumToString (elvalue.val.doubleValue, pvalue.val.formatstring);
                    } else {
                        old_s += pvalue.val.uniStringValue;
                        new_s += elvalue.val.uniStringValue;
                    }
                    new_s += " new";
                    report ("Param diff: " + rawname + SPACESTRING + old_s + " <=> " + new_s);
                    flag_change = true;
                }
            }
            for (const OutputSlot &slot : el.out_slots) {
                if (!slot.isSum)
                    continue;
                const GS::UniString &rawname = slot.rawname;
                ParamValue pvalue = {};
                ParamValue elvalue = slot.value;
                if (!reader.Read (elemguid, rawname, pvalue, 0)) {
                    report ("Param not valid: " + rawname);
                    flag_change = true;
                }
                elvalue.val.formatstring = pvalue.val.formatstring;
                ParamHelpers::ConvertByFormatString (elvalue);
                if (elvalue != pvalue) {
                    GS::UniString old_s = "old ";
                    GS::UniString new_s;
                    if (pvalue.type != API_PropertyStringValueType) {
                        old_s += FormatStringFunc::NumToString (pvalue.val.doubleValue, pvalue.val.formatstring);
                        new_s += FormatStringFunc::NumToString (elvalue.val.doubleValue, pvalue.val.formatstring);
                    } else {
                        old_s += pvalue.val.uniStringValue;
                        new_s += elvalue.val.uniStringValue;
                    }
                    report ("Sum diff: " + rawname + SPACESTRING + old_s + " <=> " + new_s);
                    flag_change = true;
                }
            }

            // GUID-связь читается из разрешённого свойства правила.
            GS::UniString rawname = rule.runState.destinationParamGuidName;
            if (!rawname.IsEmpty ()) {
                ParamValue pvalue = {};
                if (!reader.Read (elemguid, rawname, pvalue, 0)) {
                    report ("Param not valid: " + rawname);
                    flag_change = true;
                } else if (!SameSources (el, pvalue)) {
                    flag_change = true;
                }
            }
            // Если нашли изменения - добавим в список модифицированных
            if (flag_change) {
                el.exs_guid = elemguid;
                elementsMod.Add (key, el);
                if (plan)
                    plan->update.Add (key, el);
            } else if (plan) {
                // Для неизменённой строки хранится только счётчик.
                plan->unchanged += 1;
            }
            // Удаляем из списка новых элементов и добавляем в словарь обработанных
            elements.Delete (key);
            guids.Add (elemguid, true);
        }
        // Удаляем все существующие устаревшие элементы
        for (const API_Guid &elemguid : rule.runState.exsist_elements) {
            if (!guids.ContainsKey (elemguid)) {
                elementsDelete.Push (elemguid);
                if (plan)
                    plan->removals.Push ({elemguid, SpecChangePlan::DeleteReason::Obsolete});
            }
        }
        // Оставшиеся в elements строки — те, что не сопоставлены ни одному
        // существующему объекту; их создание. Порядок — порядок словаря строк.
        if (plan) {
            for (auto &cIt : elements) {
#ifdef ServerMainVers_2800
                const GS::UniString &rowKey = cIt.key;
                const Element &row = cIt.value;
#else
                const GS::UniString &rowKey = *cIt.key;
                const Element &row = *cIt.value;
#endif
                if (elementsMod.ContainsKey (rowKey))
                    continue;
                if (row.elements.IsEmpty ())
                    continue;
                plan->create.Push (row.elements[0]);
            }
        }
    }

} // namespace Spec
