// *****************************************************************************
// Source code for the RoomBookDG class — палитра настройки типов отделки.
// Проверки имён избранного и загрузка свойств читают данные проекта.
// Пресеты хранятся в выбранном JSON; настройки зон записываются через ElementsWrite.
// *****************************************************************************

// ---------------------------------- Includes ---------------------------------

#include <cmath>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <set>

#include "ACAPinc.h"

#include "api_headers/ResourceIds.hpp"

#include "dialogs/RoomBookDG.hpp"

#include "CommonFunction.hpp"
#include "File.hpp"
#include "FileSystem.hpp"
#include "Folder.hpp"
#include "Location.hpp"
#include "Name.hpp"
#include "OnExit.hpp"
#include "Propertycache.hpp"
#include "roombook/Roombook.hpp"
#include "roombook/RoombookConstants.hpp"

#ifdef __clang__
    #pragma clang diagnostic push
    #pragma clang diagnostic ignored "-Wnontrivial-memcall"
#endif
#ifdef ServerMainVers_3000
    #include "rapidjson/document.h"
    #include "rapidjson/prettywriter.h"
    #include "rapidjson/stringbuffer.h"
#else
    #include "document.h"
    #include "prettywriter.h"
    #include "stringbuffer.h"
#endif
#ifdef __clang__
    #pragma clang diagnostic pop
#endif

static GS::UniString FinishJsonString (const GS::UniString &value) {
    GS::UniString result = "\"";
    const char hex[] = "0123456789abcdef";
    for (UIndex i = 0; i < value.GetLength (); ++i) {
        const GS::UniChar c = value[i];
        const GS::UniChar::Layout code = c;
        if (c == '"' || c == '\\') {
            result.Append ("\\");
            result.Append (c);
        } else if (code < 0x20) {
            // Все управляющие символы экранируются, включая NUL, а не только переносы строк.
            result.Append ("\\u00");
            result.Append (hex[code >> 4]);
            result.Append (hex[code & 0x0f]);
        } else {
            result.Append (c);
        }
    }
    result.Append ("\"");
    return result;
}

static GS::UniString FinishReadError (const char *stage, GSErrCode error) {
    return GS::UniString ("{\"success\":false,\"stage\":") + FinishJsonString (stage) +
           ",\"errorCode\":" + GS::UniString::Printf ("%d", static_cast<Int32> (error)) + "}";
}

static const size_t finishProfileMaxBytes = 2 * 1024 * 1024;

static bool FinishParseJson (const std::string &text, rapidjson::Document &document) {
    if (text.empty () || text.size () > finishProfileMaxBytes || text.find ('\0') != std::string::npos)
        return false;
    // Ограничиваем вложенность до разбора: чужой файл не должен исчерпать стек парсера/DOM.
    int depth = 0;
    bool quoted = false, escaped = false;
    for (const char c : text) {
        if (quoted) {
            if (escaped)
                escaped = false;
            else if (c == '\\')
                escaped = true;
            else if (c == '"')
                quoted = false;
        } else if (c == '"') {
            quoted = true;
        } else if (c == '{' || c == '[') {
            if (++depth > 16)
                return false;
        } else if (c == '}' || c == ']') {
            --depth;
        }
    }
    const char *begin = text.c_str ();
    if (text.compare (0, 3, "\xEF\xBB\xBF") == 0)
        begin += 3;
    return !document.Parse<rapidjson::kParseValidateEncodingFlag> (begin).HasParseError () && document.IsObject ();
}

static bool FinishHasFields (const rapidjson::Value &value, std::initializer_list<const char *> fields) {
    if (!value.IsObject () || value.MemberCount () != fields.size ())
        return false;
    for (const char *field : fields)
        if (!value.HasMember (field))
            return false;
    return true;
}

static bool FinishValidString (const rapidjson::Value &value, bool nullable = false) {
    return (nullable && value.IsNull ()) ||
           (value.IsString () && value.GetStringLength () <= 4096 &&
            std::memchr (value.GetString (), '\0', value.GetStringLength ()) == nullptr);
}

static bool FinishValidHeight (const rapidjson::Value &value) {
    return value.IsNull () || (value.IsInt () && value.GetInt () >= 0);
}

static bool FinishValidType (const rapidjson::Value &type, bool projectDraft = false) {
    if (!FinishHasFields (type, {"id", "name", "ceiling", "aboveCeiling", "floor", "walls", "columns", "wallBottom"}) ||
        !FinishValidString (type["id"]) || type["id"].GetStringLength () == 0 || type["id"].GetStringLength () > 256 ||
        !FinishValidString (type["name"]))
        return false;
    const rapidjson::Value &ceiling = type["ceiling"], &above = type["aboveCeiling"], &floor = type["floor"],
                           &walls = type["walls"], &columns = type["columns"], &bottom = type["wallBottom"];
    // Только проектная карточка может не задавать смешанные поля. Перед записью сверяем их со свежим снимком.
    const bool validFloor = floor.IsObject () &&
                            (FinishHasFields (floor, {"type", "plinth"}) ||
                             (projectDraft && (floor.MemberCount () == 0 || FinishHasFields (floor, {"type"}) ||
                                               FinishHasFields (floor, {"plinth"})))) &&
                            (!floor.HasMember ("type") || FinishValidString (floor["type"], true)) &&
                            (!floor.HasMember ("plinth") || FinishValidString (floor["plinth"], true));
    return FinishHasFields (ceiling, {"type", "plinth", "heightMm", "byZoneHeight"}) &&
           FinishValidString (ceiling["type"], true) && FinishValidString (ceiling["plinth"], true) &&
           FinishValidHeight (ceiling["heightMm"]) && ceiling["byZoneHeight"].IsBool () &&
           FinishHasFields (above, {"type"}) && FinishValidString (above["type"], true) && validFloor &&
           FinishHasFields (walls, {"finish"}) && FinishValidString (walls["finish"], true) &&
           FinishHasFields (columns, {"sameAsWalls", "finish"}) && columns["sameAsWalls"].IsBool () &&
           FinishValidString (columns["finish"], true) && FinishHasFields (bottom, {"finish", "heightMm"}) &&
           FinishValidString (bottom["finish"], true) && FinishValidHeight (bottom["heightMm"]);
}

static bool FinishValidProfile (const rapidjson::Value &profile) {
    if (!FinishHasFields (profile, {"format", "version", "types"}) || !FinishValidString (profile["format"]) ||
        std::strcmp (profile["format"].GetString (), "SomeStuffFinishProfiles") != 0 || !profile["version"].IsInt () ||
        profile["version"].GetInt () != 1 || !profile["types"].IsArray () || profile["types"].Size () > 1000)
        return false;
    std::set<std::string> ids, names;
    for (auto it = profile["types"].Begin (); it != profile["types"].End (); ++it) {
        if (!FinishValidType (*it) || !ids.insert ((*it)["id"].GetString ()).second)
            return false;
        const std::string name = (*it)["name"].GetString ();
        if (!name.empty () && !names.insert (name).second)
            return false;
    }
    return true;
}

static std::string FinishSerializeJson (const rapidjson::Value &value) {
    rapidjson::StringBuffer buffer;
    rapidjson::PrettyWriter<rapidjson::StringBuffer> writer (buffer);
    if (!value.Accept (writer))
        return std::string ();
    return std::string (buffer.GetString (), buffer.GetSize ());
}

static bool FinishSafeText (const GS::UniString &value) {
    if (value.IsEmpty () || value.GetLength () > 4096)
        return false;
    for (UIndex i = 0; i < value.GetLength (); ++i)
        if (static_cast<GS::UniChar::Layout> (value[i]) < 0x20)
            return false;
    return true;
}

static bool FinishValidFolderPath (const GS::UniString &value) {
    if (!FinishSafeText (value))
        return false;
#ifdef _WIN32
    const GS::UniChar::Layout first = value[0];
    return (value.GetLength () >= 3 && ((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z')) &&
            value[1] == ':' && (value[2] == '/' || value[2] == '\\')) ||
           (value.GetLength () >= 3 &&
            ((value[0] == '\\' && value[1] == '\\') || (value[0] == '/' && value[1] == '/')));
#else
    return value[0] == '/';
#endif
}

static bool FinishValidFileName (const GS::UniString &value) {
    if (!FinishSafeText (value) || value.GetLength () > 255 || value.Contains ("/") || value.Contains ("\\") ||
        value.Contains (":") || value[value.GetLength () - 1] == ' ' || value[value.GetLength () - 1] == '.')
        return false;
    const IO::Name name (value);
    GS::UniString extension = name.GetExtension ();
    extension.SetToLowerCase ();
    return name.IsLegal () && extension == "json";
}

static GSErrCode FinishReadFile (const IO::Location &location, std::string &text) {
    IO::File file (location);
    GSErrCode error = file.GetStatus ();
    if (error != NoError || (error = file.Open (IO::File::ReadMode)) != NoError)
        return error;
    bool opened = true;
    GS::OnExit closeFile ([&] {
        if (opened)
            file.Close ();
    });
    UInt64 size = 0;
    if ((error = file.GetDataLength (&size)) != NoError)
        return error;
    if (size == 0 || size > finishProfileMaxBytes)
        return APIERR_BADPARS;
    std::string candidate (static_cast<size_t> (size), '\0');
    USize read = 0;
    error = file.ReadBin (&candidate[0], static_cast<USize> (size), &read);
    if (error != NoError || read != size)
        return error != NoError ? error : APIERR_GENERAL;
    opened = false;
    error = file.Close ();
    if (error == NoError)
        text.swap (candidate);
    return error;
}

static GS::UniString FinishStorageError (const char *stage, GSErrCode error, const GS::UniString &recoveryFile) {
    return GS::UniString ("{\"success\":false,\"stage\":") + FinishJsonString (stage) +
           ",\"errorCode\":" + GS::UniString::Printf ("%d", static_cast<Int32> (error)) +
           ",\"recoveryFile\":" + FinishJsonString (recoveryFile) + "}";
}

static GS::UniString FinishWriteProfile (const IO::Location &folderLocation,
                                         const GS::UniString &name,
                                         const std::string &expected,
                                         const std::string &replacement,
                                         bool create) {
    if (replacement.empty () || replacement.size () > finishProfileMaxBytes)
        return FinishReadError ("size", APIERR_BADPARS);
    IO::Folder folder (folderLocation);
    if (folder.GetStatus () != NoError)
        return FinishReadError ("folder", folder.GetStatus ());
    const IO::Name targetName (name);
    const IO::Location target (folderLocation, targetName);
    bool exists = false;
    GSErrCode error = folder.Contains (targetName, &exists);
    if (error != NoError)
        return FinishReadError ("exists", error);
    if (create && exists)
        return FinishReadError ("exists", IO::Folder::TargetExists);
    if (!create) {
        IO::Folder::EntryType entryType;
        if ((error = folder.GetType (targetName, &entryType)) != NoError || entryType != IO::Folder::FileEntry)
            return FinishReadError ("fileType", error != NoError ? error : APIERR_BADPARS);
        std::string actual;
        if ((error = FinishReadFile (target, actual)) != NoError)
            return FinishReadError ("read", error);
        if (actual != expected)
            return FinishReadError ("conflict", APIERR_GENERAL);
    }
    IO::Name temporaryName;
    if ((error = folder.GenerateUnusedName (&temporaryName, "SomeStuffFinish-", "tmp")) != NoError ||
        (error = folder.CreateFile (temporaryName)) != NoError)
        return FinishReadError ("temporary", error);
    bool preserveTemporary = false;
    GS::OnExit removeTemporary ([&] {
        if (!preserveTemporary)
            folder.Delete (temporaryName);
    });
    const IO::Location temporary (folderLocation, temporaryName);
    {
        IO::File file (temporary);
        if ((error = file.GetStatus ()) != NoError || (error = file.Open (IO::File::WriteEmptyMode)) != NoError)
            return FinishReadError ("write", error);
        USize written = 0;
        error = file.WriteBin (replacement.data (), static_cast<USize> (replacement.size ()), &written);
        if (error == NoError && written != replacement.size ())
            error = APIERR_GENERAL;
        if (error == NoError)
            error = file.Flush ();
        const GSErrCode closeError = file.Close ();
        if (error != NoError || closeError != NoError)
            return FinishReadError ("write", error != NoError ? error : closeError);
    }
    std::string written;
    if ((error = FinishReadFile (temporary, written)) != NoError || written != replacement)
        return FinishReadError ("verifyTemporary", error != NoError ? error : APIERR_GENERAL);
    // Перед заменой повторно сверяем снимок. Это защита от внешних правок, не межпроцессная блокировка.
    if (!create) {
        std::string actual;
        if ((error = FinishReadFile (target, actual)) != NoError || actual != expected)
            return FinishReadError ("conflict", error != NoError ? error : APIERR_GENERAL);
    }
    // Exchange сохраняет прежнее содержимое под временным именем до проверки результата.
    // Гарантию атомарности при аварии/на сетевом диске здесь не предполагаем.
    preserveTemporary = true;
    error = create ? folder.Rename (temporaryName, targetName) : folder.Exchange (temporaryName, targetName);
    if (error != NoError)
        return FinishStorageError ("replace", error, temporary.ToDisplayText ());
    written.clear ();
    if ((error = FinishReadFile (target, written)) != NoError || written != replacement)
        return FinishStorageError (
            "verifyTarget", error != NoError ? error : APIERR_GENERAL, temporary.ToDisplayText ());
    // Временный файл наш: после Exchange в нём лежит прежняя версия профиля вместе
    // с атрибутом "только чтение". Такой файл удаляем принудительно, иначе успешная
    // замена отчитывалась бы ошибкой и оставляла мусор в папке профилей.
    if (!create && (error = folder.Delete (temporaryName, IO::Folder::IgnoreWriteProtection)) != NoError)
        return FinishStorageError ("cleanup", error, temporary.ToDisplayText ());
    return GS::UniString ();
}

static GS::UniString FinishProfileState (const GS::UniString &folder,
                                         const GS::UniString &name,
                                         const rapidjson::Value &profile) {
    const std::string types = FinishSerializeJson (profile["types"]);
    return GS::UniString ("{\"success\":true,\"storageReady\":true,\"folder\":") + FinishJsonString (folder) +
           ",\"name\":" + FinishJsonString (name) +
           ",\"types\":" + GS::UniString (types.data (), static_cast<USize> (types.size ()), CC_UTF8) + "}";
}

static GS::UniString ReadFinishProperties () {
    GS::Array<API_PropertyGroup> groups;
    GSErrCode error = ACAPI_Property_GetPropertyGroups (groups);
    if (error != NoError)
        return FinishReadError ("propertyGroups", error);

    GS::UniString json = "{\"success\":true,\"properties\":[";
    bool first = true;
    for (const API_PropertyGroup &group : groups) {
        if (group.groupType != API_PropertyCustomGroupType)
            continue;
        GS::Array<API_PropertyDefinition> definitions;
        error = ACAPI_Property_GetPropertyDefinitions (group.guid, definitions);
        // Частичный список нельзя выдавать за успешную проверку отсутствующих маркеров.
        if (error != NoError)
            return FinishReadError ("propertyDefinitions", error);
        for (const API_PropertyDefinition &definition : definitions) {
            if (definition.definitionType != API_PropertyCustomDefinitionType)
                continue;
            if (!first)
                json += ",";
            first = false;
            json += GS::UniString ("{\"id\":") + FinishJsonString (APIGuidToString (definition.guid)) +
                    ",\"name\":" + FinishJsonString (group.name + "/" + definition.name) +
                    ",\"description\":" + FinishJsonString (definition.description) + "}";
        }
    }
    return json + "]}";
}

// Один снимок чтения: определения свойств проекта и оба источника значений каждой зоны.
// Значения остаются вместе с rawName и метаданными ParamValue для последующей записи.
struct FinishZoneReadData {
    ParamDictValue definitions;
    GS::Array<API_Guid> zones;
    ParamDictElement values;
};

static GSErrCode ReadFinishZoneParameters (FinishZoneReadData &data) {
    GS::Array<API_PropertyGroup> groups;
    GSErrCode error = ACAPI_Property_GetPropertyGroups (groups);
    if (error != NoError)
        return error;
    for (const API_PropertyGroup &group : groups) {
        if (group.groupType != API_PropertyCustomGroupType)
            continue;
        GS::Array<API_PropertyDefinition> definitions;
        if ((error = ACAPI_Property_GetPropertyDefinitions (group.guid, definitions)) != NoError)
            return error;
        for (const API_PropertyDefinition &definition : definitions) {
            if (definition.definitionType != API_PropertyCustomDefinitionType ||
                !definition.description.Contains ("some_stuff_fin_"))
                continue;
            ParamValue parameter;
            if (!ParamHelpers::ConvertToParamValue (parameter, definition))
                return APIERR_GENERAL;
            data.definitions.Put (parameter.rawName, parameter);
        }
    }

    // Не отбрасываем скрытые/заблокированные зоны при чтении: они нужны в отчёте.
    error = ACAPI_Element_GetElemList (API_ZoneID, &data.zones, APIFilt_None);
    if (error != NoError)
        return error;
    ParamDictValue requests = data.definitions;
    const Roombook::ReadParams roomParameters = Roombook::Param_GetForRooms ();
    for (auto it = roomParameters.EnumeratePairs (); it != nullptr; ++it) {
#ifdef ServerMainVers_2800
        const Roombook::ReadParam &parameter = it->value;
#else
        const Roombook::ReadParam &parameter = *it->value;
#endif
        for (const GS::UniString &rawName : parameter.rawnames)
            if (rawName.BeginsWith ("{@gdl:"))
                ParamHelpers::AddValueToParamDictValue (requests, rawName);
    }
    ParamHelpers::AddValueToParamDictValue (requests, "{@gdl:auto_mat}");
    for (const API_Guid &zone : data.zones)
        ParamHelpers::AddParamDictValue2ParamDictElement (zone, requests, data.values);
    // Выбор GDL/свойства выполняется только после общего чтения, не до него.
    ParamHelpers::ElementsRead (data.values);
    return NoError;
}

static const ParamValue *FinishZoneTypeParameter (const FinishZoneReadData &data,
                                                  const ParamDictValue &values,
                                                  bool &ambiguous) {
    ambiguous = false;
    const ParamValue *gdl = values.GetPtr ("{@gdl:tip_otd}");
    // Пустое, но успешно прочитанное значение GDL также имеет приоритет.
    if (gdl != nullptr && gdl->isValid)
        return gdl;
    const ParamValue *result = nullptr;
    for (auto it = data.definitions.EnumeratePairs (); it != nullptr; ++it) {
#ifdef ServerMainVers_2800
        const ParamValue &definition = it->value;
#else
        const ParamValue &definition = *it->value;
#endif
        if (!definition.definition.description.Contains ("some_stuff_fin_type") ||
            definition.definition.description.Contains ("some_stuff_fin_type_"))
            continue;
        const ParamValue *property = values.GetPtr (definition.rawName);
        if (property == nullptr || !property->isValid)
            continue;
        if (result != nullptr) {
            ambiguous = true;
            return nullptr;
        }
        result = property;
    }
    return result;
}

static GS::UniString FinishProjectPreset (const FinishZoneReadData &data,
                                          const ParamDictValue &values,
                                          const API_Guid &zone,
                                          const ParamValue &typeParameter);

static GS::UniString ReadFinishZoneInventory () {
    FinishZoneReadData data;
    const GSErrCode error = ReadFinishZoneParameters (data);
    if (error != NoError)
        return FinishReadError ("zoneParameters", error);
    GS::UniString json = "{\"success\":true,\"zones\":[";
    bool first = true;
    for (const API_Guid &zone : data.zones) {
        const ParamDictValue *values = data.values.GetPtr (zone);
        bool ambiguous = false;
        const ParamValue *parameter = values != nullptr ? FinishZoneTypeParameter (data, *values, ambiguous) : nullptr;
        const bool stringValue = parameter != nullptr && parameter->val.type == API_PropertyStringValueType;
        const GS::UniString type = stringValue ? parameter->val.uniStringValue : GS::UniString ();
        const char *status = ambiguous ? "ambiguous" : !stringValue ? "unread" : type.IsEmpty () ? "empty" : "ready";
        const bool editable = ACAPI_Element_Filter (zone,
                                                    APIFilt_IsEditable | APIFilt_OnVisLayer | APIFilt_HasAccessRight |
                                                        APIFilt_InMyWorkspace | APIFilt_IsVisibleByRenovation);
        if (!first)
            json += ",";
        first = false;
        json += GS::UniString ("{\"id\":") + FinishJsonString (APIGuidToString (zone)) +
                ",\"type\":" + FinishJsonString (type) + ",\"status\":" + FinishJsonString (status) + ",\"source\":" +
                FinishJsonString (parameter == nullptr      ? "none"
                                  : parameter->fromGDLparam ? "gdl"
                                                            : "property") +
                ",\"rawName\":" + FinishJsonString (parameter == nullptr ? GS::UniString () : parameter->rawName) +
                ",\"editable\":" + (editable ? "true" : "false");
        if (stringValue && !type.IsEmpty ())
            json += FinishProjectPreset (data, *values, zone, *parameter);
        else
            json += ",\"presetStatus\":\"unread\",\"presetField\":\"name\",\"preset\":null";
        json += "}";
    }
    return json + "]}";
}

// Источник записи выбирается по типу зоны: не дублируем GDL-настройки в свойствах.
static const ParamValue *FinishZoneWriteParameter (const FinishZoneReadData &data,
                                                   const ParamDictValue &values,
                                                   bool useGDL,
                                                   const char *marker,
                                                   std::initializer_list<const char *> gdlNames,
                                                   bool &ambiguous) {
    ambiguous = false;
    if (useGDL) {
        for (const char *rawName : gdlNames) {
            const ParamValue *parameter = values.GetPtr (rawName);
            if (parameter != nullptr && parameter->isValid)
                return parameter;
        }
        return nullptr;
    }
    const ParamValue *result = nullptr;
    const GS::UniString description (marker);
    for (auto it = data.definitions.EnumeratePairs (); it != nullptr; ++it) {
#ifdef ServerMainVers_2800
        const ParamValue &definition = it->value;
#else
        const ParamValue &definition = *it->value;
#endif
        if (!definition.definition.description.Contains (description) ||
            definition.definition.description.Contains (description + "_"))
            continue;
        const ParamValue *parameter = values.GetPtr (definition.rawName);
        if (parameter == nullptr || !parameter->isValid)
            continue;
        if (result != nullptr) {
            ambiguous = true;
            return nullptr;
        }
        result = parameter;
    }
    return result;
}

// Числовое значение покрытия (индекс материала) превращаем в имя; обычное имя не трогаем.
static bool FinishMaterialIndex (const ParamValue &value, Int32 &index) {
    switch (value.val.type) {
    case API_PropertyIntegerValueType:
        index = value.val.intValue;
        return index > 0;
    case API_PropertyRealValueType: {
        const double raw = value.val.hasrawDouble ? value.val.rawDoubleValue : value.val.doubleValue;
        if (!std::isfinite (raw) || raw <= 0 || raw > 2147483647.0 || std::fabs (raw - std::round (raw)) > 0.000001)
            return false;
        index = static_cast<Int32> (std::round (raw));
        return index > 0;
    }
    case API_PropertyStringValueType: {
        const GS::UniString &text = value.val.uniStringValue;
        if (text.IsEmpty () || text.GetLength () > 10)
            return false;
        long long parsed = 0;
        for (UIndex i = 0; i < text.GetLength (); ++i) {
            const GS::UniChar c = text[i];
            const GS::UniChar::Layout code = c;
            if (code < '0' || code > '9')
                return false;
            parsed = parsed * 10 + (code - '0');
        }
        if (parsed <= 0 || parsed > 2147483647LL)
            return false;
        index = static_cast<Int32> (parsed);
        return true;
    }
    default:
        return false;
    }
}

static bool FinishMaterialName (Int32 index, GS::UniString &name) {
    if (index <= 0)
        return false;
    API_Attribute attribute = {};
    attribute.header.typeID = API_MaterialID;
    attribute.header.uniStringNamePtr = &name;
    GS::OnExit disposeTexture ([&attribute] { delete attribute.material.texture.fileLoc; });
#ifdef ServerMainVers_2700
    attribute.header.index = ACAPI_CreateAttributeIndex (index);
#else
    attribute.header.index = static_cast<API_AttributeIndex> (index);
#endif
    return ACAPI_Attribute_Get (&attribute) == NoError && !name.IsEmpty ();
}

// true — значение прочитано (имя или разрешённый индекс); false — индекс не разрешился.
static bool FinishMaterialText (const ParamValue &value, GS::UniString &name) {
    // При очистке покрытия числовому параметру записывается индекс 0 — это не удалённый атрибут.
    if ((value.val.type == API_PropertyIntegerValueType && value.val.intValue == 0) ||
        (value.val.type == API_PropertyRealValueType &&
         (value.val.hasrawDouble ? value.val.rawDoubleValue : value.val.doubleValue) == 0)) {
        name.Clear ();
        return true;
    }
    Int32 index = 0;
    if (value.val.type == API_PropertyStringValueType && !FinishMaterialIndex (value, index)) {
        name = value.val.uniStringValue;
        return true;
    }
    return FinishMaterialIndex (value, index) && FinishMaterialName (index, name);
}

// Проекция не зависит от доступности записи. Неизвестное значение не означает OFF.
static GS::UniString FinishProjectPreset (const FinishZoneReadData &data,
                                          const ParamDictValue &values,
                                          const API_Guid &zone,
                                          const ParamValue &typeParameter) {
    const bool useGDL = typeParameter.fromGDLparam;
    GS::UniString name = typeParameter.val.uniStringValue;
    name.Trim ();
    if (name.IsEmpty () || typeParameter.fromGDLArray ||
        (!useGDL && typeParameter.definition.collectionType != API_PropertySingleCollectionType &&
         typeParameter.definition.collectionType != API_PropertySingleChoiceEnumerationCollectionType))
        return ",\"presetStatus\":\"unsupported\",\"presetField\":\"name\",\"preset\":null";
    GS::UniString field;
    const char *status = "unread";
    Int32 unresolvedIndex = 0;
    const auto select =
        [&] (const char *path, const char *marker, std::initializer_list<const char *> aliases) -> const ParamValue * {
        field = path;
        bool ambiguous = false;
        // Даже непрочитанный дубль маркера не даёт выбрать единственный источник.
        if (!useGDL) {
            unsigned matches = 0;
            const GS::UniString description (marker);
            for (auto it = data.definitions.EnumeratePairs (); it != nullptr; ++it) {
#ifdef ServerMainVers_2800
                const ParamValue &definition = it->value;
#else
                const ParamValue &definition = *it->value;
#endif
                if (definition.definition.description.Contains (description) &&
                    !definition.definition.description.Contains (description + "_"))
                    ++matches;
            }
            if (matches > 1) {
                status = "unsupported";
                return nullptr;
            }
        }
        const ParamValue *value = FinishZoneWriteParameter (data, values, useGDL, marker, aliases, ambiguous);
        status = ambiguous ? "unsupported" : "unread";
        if (value == nullptr)
            return nullptr;
        status = "unsupported";
        if (value->fromGDLArray ||
            (!useGDL && value->definition.collectionType != API_PropertySingleCollectionType &&
             value->definition.collectionType != API_PropertySingleChoiceEnumerationCollectionType))
            return nullptr;
        return value;
    };
    const auto text = [&] (const char *path,
                           const char *marker,
                           std::initializer_list<const char *> aliases,
                           GS::UniString &out) -> bool {
        const ParamValue *value = select (path, marker, aliases);
        if (value == nullptr || value->val.type != API_PropertyStringValueType)
            return false;
        // Метки типов и имена избранного, включая «1» и «01», не являются индексами покрытий.
        out = value->val.uniStringValue;
        return true;
    };
    const auto material = [&] (const char *path,
                               const char *marker,
                               std::initializer_list<const char *> aliases,
                               GS::UniString &out) -> bool {
        const ParamValue *value = select (path, marker, aliases);
        if (value == nullptr)
            return false;
        if (FinishMaterialText (*value, out))
            return true;
        // Значение есть, но имя не получено — это непрочитанные настройки, а не
        // «неподдерживаемое состояние». Индекс без атрибута сообщаем в интерфейс.
        status = "unread";
        Int32 failedIndex = 0;
        if (FinishMaterialIndex (*value, failedIndex))
            unresolvedIndex = failedIndex;
        return false;
    };
    const auto number = [&] (const char *path,
                             const char *marker,
                             std::initializer_list<const char *> aliases,
                             double &out,
                             bool flag) -> bool {
        const ParamValue *value = select (path, marker, aliases);
        if (value == nullptr)
            return false;
        if (value->val.type == API_PropertyRealValueType)
            out = value->val.hasrawDouble ? value->val.rawDoubleValue : value->val.doubleValue;
        else if (value->val.type == API_PropertyIntegerValueType)
            out = value->val.intValue;
        else if (flag && value->val.type == API_PropertyBooleanValueType)
            out = value->val.boolValue ? 1 : 0;
        else
            return false;
        if (!std::isfinite (out) || out < 0)
            return false;
        if (flag)
            return out == 0 || out == 1;
        const double mm = out * 1000;
        if (!std::isfinite (mm) || mm > 2147483647 || std::fabs (mm - std::round (mm)) > 0.000001)
            return false;
        out = std::round (mm);
        return true;
    };
    const auto failure = [&] () -> GS::UniString {
        return GS::UniString (",\"presetStatus\":") + FinishJsonString (status) +
               ",\"presetField\":" + FinishJsonString (field) + ",\"preset\":null" +
               (unresolvedIndex > 0 ? GS::UniString::Printf (",\"presetIndex\":%d", unresolvedIndex)
                                    : GS::UniString ());
    };
    GS::UniString ceiling, cornice, floor, skirting, walls, columns, above, bottom;
    double ceilingHeight = 0, bottomHeight = 0, ceilingOn = 0, floorOn = 0;
    if (!text ("ceiling.type", "some_stuff_fin_type_ceil", {"{@gdl:tip_pot}"}, ceiling) ||
        !text ("ceiling.plinth", "some_stuff_fin_type_ceil_cornice", {"{@gdl:tip_plint_pot}"}, cornice) ||
        !text ("floor.type", "some_stuff_fin_type_floor", {"{@gdl:tip_pol}"}, floor) ||
        !text ("floor.plinth", "some_stuff_fin_type_floor_skirting", {"{@gdl:tip_plint_pol}"}, skirting) ||
        !material ("walls.finish", "some_stuff_fin_main_material", {"{@gdl:stwallmat}", "{@gdl:votw}"}, walls) ||
        !material (
            "columns.finish", "some_stuff_fin_column_material", {"{@gdl:stcolumnmat}", "{@gdl:votc}"}, columns) ||
        !number ("ceiling.heightMm", "some_stuff_fin_main_height", {"{@gdl:hroom_pot}"}, ceilingHeight, false) ||
        !number ("wallBottom.heightMm",
                 "some_stuff_fin_down_height",
                 {"{@gdl:hpan}", "{@gdl:z17}", "{@gdl:walldownhigh}"},
                 bottomHeight,
                 false) ||
        (ceilingHeight != 0 &&
         !material ("aboveCeiling.type", "some_stuff_fin_up_material", {"{@gdl:votw2}"}, above)) ||
        (bottomHeight != 0 &&
         !material (
             "wallBottom.finish", "some_stuff_fin_down_material", {"{@gdl:stwalldownmat}", "{@gdl:votp}"}, bottom)) ||
        !number ("ceiling.enabled", "some_stuff_fin_has_ceil", {"{@gdl:ispot}"}, ceilingOn, true) ||
        !number ("floor.enabled", "some_stuff_fin_has_floor", {"{@gdl:ispol}"}, floorOn, true))
        return failure ();
    ceiling.Trim ();
    floor.Trim ();
    // Расчёт при выключенном потолке/поле игнорирует их тип и плинтус: остаточное
    // имя в зоне не должно блокировать импорт действующих настроек.
    if (ceilingOn == 0) {
        ceiling.Clear ();
        cornice.Clear ();
    }
    if (floorOn == 0) {
        floor.Clear ();
        skirting.Clear ();
    }
    // ON с пустым типом схемой пресета не выражается: null в пресете означает OFF.
    if ((ceilingOn != 0) != !ceiling.IsEmpty ()) {
        field = "ceiling.enabled";
        return failure ();
    }
    if ((floorOn != 0) != !floor.IsEmpty ()) {
        field = "floor.enabled";
        return failure ();
    }
    // Такие значения нельзя применить существующим полным пресетом без изменения смысла.
    if (!ceiling.IsEmpty () && ceilingHeight != 0 && ceilingHeight < 100) {
        field = "ceiling.heightMm";
        return failure ();
    }
    if (bottom.IsEmpty () && bottomHeight != 0) {
        field = "wallBottom.heightMm";
        return failure ();
    }
    if (useGDL && bottomHeight != 0) {
        bool ambiguous = false;
        const ParamValue *height = FinishZoneWriteParameter (data,
                                                             values,
                                                             true,
                                                             "some_stuff_fin_down_height",
                                                             {"{@gdl:hpan}", "{@gdl:z17}", "{@gdl:walldownhigh}"},
                                                             ambiguous);
        if (height != nullptr && height->rawName == "{@gdl:walldownhigh}") {
            double bottomOn = 0;
            if (!number ("wallBottom.enabled", "", {"{@gdl:busewalldown}"}, bottomOn, true))
                return failure ();
            if ((bottomOn != 0) != !bottom.IsEmpty ()) {
                field = "wallBottom.enabled";
                return failure ();
            }
        }
    }
    const auto nullable = [&] (const GS::UniString &value) {
        return value.IsEmpty () ? GS::UniString ("null") : FinishJsonString (value);
    };
    const auto heightJson = [&] (double mm) {
        return mm == 0 ? GS::UniString ("null") : GS::UniString::Printf ("%d", static_cast<Int32> (mm));
    };
    // Из зоны читается только фактическое покрытие колонн: было оно задано отдельно
    // или получено флажком «как у стен» — неизвестно. Импорт не восстанавливает флаг
    // и не выставляет его по совпадению со стенами, иначе смысл типа изменится
    // при последующей правке отделки стен.
    const bool byZone = ceilingHeight == 0 && above.IsEmpty ();
    const GS::UniString preset =
        GS::UniString ("{\"id\":") + FinishJsonString (GS::UniString ("project:") + APIGuidToString (zone)) +
        ",\"name\":" + FinishJsonString (typeParameter.val.uniStringValue) +
        ",\"ceiling\":{\"type\":" + nullable (ceiling) + ",\"plinth\":" + nullable (cornice) +
        ",\"heightMm\":" + heightJson (ceilingHeight) + ",\"byZoneHeight\":" + (byZone ? "true" : "false") +
        "},\"aboveCeiling\":{\"type\":" + nullable (above) + "},\"floor\":{\"type\":" + nullable (floor) +
        ",\"plinth\":" + nullable (skirting) + "},\"walls\":{\"finish\":" + nullable (walls) +
        "},\"columns\":{\"sameAsWalls\":false,\"finish\":" + nullable (columns) +
        "},\"wallBottom\":{\"finish\":" + nullable (bottom) + ",\"heightMm\":" + heightJson (bottomHeight) + "}}";
    rapidjson::Document check;
    if (!FinishParseJson (preset.ToCStr (0, MaxUSize, CC_UTF8).Get (), check) || !FinishValidType (check)) {
        field = "schema";
        status = "unsupported";
        return failure ();
    }
    return GS::UniString (",\"presetStatus\":\"ready\",\"presetField\":\"\",\"preset\":") + preset;
}

static bool FinishValuesEqual (const ParamValue &expected, const ParamValue &actual) {
    if (!actual.isValid || expected.val.type != actual.val.type)
        return false;
    switch (expected.val.type) {
    case API_PropertyStringValueType:
        return expected.val.uniStringValue == actual.val.uniStringValue;
    case API_PropertyBooleanValueType:
        return expected.val.boolValue == actual.val.boolValue;
    case API_PropertyIntegerValueType:
        return expected.val.intValue == actual.val.intValue;
    case API_PropertyRealValueType: {
        const double value = actual.val.hasrawDouble ? actual.val.rawDoubleValue : actual.val.doubleValue;
        return std::isfinite (value) && std::fabs (expected.val.doubleValue - value) <= 0.000001;
    }
    default:
        return false;
    }
}

static bool FinishZoneValuesEqual (const ParamDictValue &expected, const ParamDictValue &actual, GS::UniString &field) {
    for (auto it = expected.EnumeratePairs (); it != nullptr; ++it) {
#ifdef ServerMainVers_2800
        const ParamValue &parameter = it->value;
#else
        const ParamValue &parameter = *it->value;
#endif
        const ParamValue *read = actual.GetPtr (parameter.rawName);
        if (read == nullptr || !FinishValuesEqual (parameter, *read)) {
            field = parameter.rawName;
            return false;
        }
    }
    return true;
}

// Не используем подготовленные значения как доказательство записи: каждое чтение
// начинается с невалидных значений, без сохранённого API_Property предыдущего чтения.
static bool FinishVerifyZoneWrite (const API_Guid &zone, const ParamDictValue &expected, GS::UniString &field) {
    ParamDictValue requests = expected;
    for (auto it = requests.EnumeratePairs (); it != nullptr; ++it) {
#ifdef ServerMainVers_2800
        ParamValue &parameter = it->value;
#else
        ParamValue &parameter = *it->value;
#endif
        parameter.isValid = false;
        parameter.val.Clear ();
        parameter.property = {};
    }
    ParamDictElement read;
    read.Put (zone, requests);
    ParamHelpers::ElementsRead (read);
    const ParamDictValue *actual = read.GetPtr (zone);
    return actual != nullptr && FinishZoneValuesEqual (expected, *actual, field);
}

static GS::UniString FinishPresetString (const rapidjson::Value &value) {
    return value.IsNull () ? GS::UniString () : GS::UniString (value.GetString (), value.GetStringLength (), CC_UTF8);
}

enum class FinishWriteKind { Text, Material, Height, Flag };

struct FinishFloorField {
    bool seen = false;
    bool mixed = false;
    GS::UniString first;

    void Observe (const ParamValue *value) {
        if (value == nullptr || value->val.type != API_PropertyStringValueType)
            return;
        if (!seen) {
            first = value->val.uniStringValue;
            seen = true;
        } else if (first != value->val.uniStringValue) {
            mixed = true;
        }
    }
};

struct FinishFloorFields {
    FinishFloorField type, plinth;
};

// Собираем весь набор до первой мутации. Неизвестное/неоднозначное поле запрещает
// запись зоны целиком, иначе полная перезапись незаметно стала бы частичной.
static bool FinishBuildZoneWrite (const FinishZoneReadData &data,
                                  const ParamDictValue &values,
                                  bool useGDL,
                                  const rapidjson::Value &type,
                                  const FinishFloorFields &floors,
                                  const ParamValue *renameTarget,
                                  GS::Array<const ParamValue *> &preserved,
                                  ParamDictValue &planned,
                                  GS::UniString &field) {
    auto add = [&] (const char *name,
                    const char *marker,
                    std::initializer_list<const char *> aliases,
                    FinishWriteKind kind,
                    const GS::UniString &text,
                    double number,
                    bool preserve = false,
                    const ParamValue *explicitTarget = nullptr) -> bool {
        field = name;
        bool ambiguous = false;
        const ParamValue *target = explicitTarget != nullptr
                                       ? explicitTarget
                                       : FinishZoneWriteParameter (data, values, useGDL, marker, aliases, ambiguous);
        if (target == nullptr) {
            if (ambiguous)
                field = GS::UniString ("ambiguous:") + marker;
            return false;
        }
        if (preserve) {
            // Не записываем даже прежнее значение: проверяем его только после выполнения GDL.
            preserved.Push (target);
            return true;
        }
        if (target->fromGDLArray ||
            (!useGDL && (!target->definition.canValueBeEditable ||
                         (target->definition.collectionType != API_PropertySingleCollectionType &&
                          target->definition.collectionType != API_PropertySingleChoiceEnumerationCollectionType))))
            return false;
        ParamValue value = *target;
        value.needResetToDef = false;
        value.val.Clear ();
        value.val.type = target->val.type;
        if (kind == FinishWriteKind::Text || kind == FinishWriteKind::Material) {
            if (target->val.type == API_PropertyStringValueType) {
                if (useGDL && text.GetLength () > 511)
                    return false; // WriteGDL обрезает CString до 511 символов — это не полная запись.
                value.val.uniStringValue = text;
            } else if (kind == FinishWriteKind::Material && !useGDL &&
                       (target->val.type == API_PropertyIntegerValueType ||
                        target->val.type == API_PropertyRealValueType)) {
                API_AttributeIndex index = {};
                if (!text.IsEmpty () && !API_AttributeIndexFindByName (text, API_MaterialID, index))
                    return false;
                value.val.intValue = AttributeIndexGetShort (index);
                value.val.doubleValue = value.val.intValue;
            } else {
                return false;
            }
        } else if (kind == FinishWriteKind::Height) {
            if (target->val.type != API_PropertyRealValueType && target->val.type != API_PropertyIntegerValueType)
                return false;
            if (target->val.type == API_PropertyIntegerValueType && std::floor (number) != number)
                return false;
            value.val.doubleValue = number;
            value.val.intValue = static_cast<Int32> (number);
        } else {
            if (target->val.type != API_PropertyBooleanValueType && target->val.type != API_PropertyIntegerValueType &&
                target->val.type != API_PropertyRealValueType)
                return false;
            value.val.boolValue = number != 0;
            value.val.intValue = number != 0 ? 1 : 0;
            value.val.doubleValue = value.val.intValue;
        }
        value.val.rawDoubleValue = value.val.doubleValue;
        value.val.hasrawDouble = true;
        if (const ParamValue *previous = planned.GetPtr (value.rawName))
            if (!FinishValuesEqual (*previous, value))
                return false;
        planned.Put (value.rawName, value);
        return true;
    };
    const auto &ceiling = type["ceiling"], &floor = type["floor"], &bottom = type["wallBottom"];
    const bool byZone = ceiling["byZoneHeight"].GetBool ();
    const GS::UniString ceilingType = FinishPresetString (ceiling["type"]);
    const GS::UniString floorType = floors.type.mixed ? GS::UniString () : FinishPresetString (floor["type"]);
    const GS::UniString wallMaterial = FinishPresetString (type["walls"]["finish"]);
    const GS::UniString bottomMaterial = bottom["heightMm"].IsNull () || bottom["heightMm"].GetInt () == 0
                                             ? GS::UniString ()
                                             : FinishPresetString (bottom["finish"]);
    const double ceilingHeight = byZone || ceiling["heightMm"].IsNull () ? 0 : ceiling["heightMm"].GetInt () / 1000.0;
    const double bottomHeight =
        bottomMaterial.IsEmpty () || bottom["heightMm"].IsNull () ? 0 : bottom["heightMm"].GetInt () / 1000.0;
    if (renameTarget != nullptr &&
        !add ("name", "", {}, FinishWriteKind::Text, FinishPresetString (type["name"]), 0, false, renameTarget))
        return false;
    if (!add ("ceiling.type", "some_stuff_fin_type_ceil", {"{@gdl:tip_pot}"}, FinishWriteKind::Text, ceilingType, 0) ||
        !add ("ceiling.plinth",
              "some_stuff_fin_type_ceil_cornice",
              {"{@gdl:tip_plint_pot}"},
              FinishWriteKind::Text,
              FinishPresetString (ceiling["plinth"]),
              0) ||
        !add ("floor.type",
              "some_stuff_fin_type_floor",
              {"{@gdl:tip_pol}"},
              FinishWriteKind::Text,
              floorType,
              0,
              floors.type.mixed) ||
        !add ("floor.plinth",
              "some_stuff_fin_type_floor_skirting",
              {"{@gdl:tip_plint_pol}"},
              FinishWriteKind::Text,
              floors.plinth.mixed ? GS::UniString () : FinishPresetString (floor["plinth"]),
              0,
              floors.plinth.mixed) ||
        !add ("walls.finish",
              "some_stuff_fin_main_material",
              {"{@gdl:stwallmat}", "{@gdl:votw}"},
              FinishWriteKind::Material,
              wallMaterial,
              0) ||
        !add ("columns.finish",
              "some_stuff_fin_column_material",
              {"{@gdl:stcolumnmat}", "{@gdl:votc}"},
              FinishWriteKind::Material,
              type["columns"]["sameAsWalls"].GetBool () ? wallMaterial : FinishPresetString (type["columns"]["finish"]),
              0) ||
        !add ("aboveCeiling.type",
              "some_stuff_fin_up_material",
              {"{@gdl:votw2}"},
              FinishWriteKind::Material,
              byZone ? GS::UniString () : FinishPresetString (type["aboveCeiling"]["type"]),
              0) ||
        !add ("wallBottom.finish",
              "some_stuff_fin_down_material",
              {"{@gdl:stwalldownmat}", "{@gdl:votp}"},
              FinishWriteKind::Material,
              bottomMaterial,
              0) ||
        !add ("ceiling.heightMm",
              "some_stuff_fin_main_height",
              {"{@gdl:hroom_pot}"},
              FinishWriteKind::Height,
              "",
              ceilingHeight) ||
        !add ("wallBottom.heightMm",
              "some_stuff_fin_down_height",
              {"{@gdl:hpan}", "{@gdl:z17}", "{@gdl:walldownhigh}"},
              FinishWriteKind::Height,
              "",
              bottomHeight) ||
        !add ("ceiling.enabled",
              "some_stuff_fin_has_ceil",
              {"{@gdl:ispot}"},
              FinishWriteKind::Flag,
              "",
              !ceilingType.IsEmpty ()) ||
        !add ("floor.enabled",
              "some_stuff_fin_has_floor",
              {"{@gdl:ispol}"},
              FinishWriteKind::Flag,
              "",
              !floorType.IsEmpty (),
              floors.type.mixed))
        return false;
    if (useGDL && planned.ContainsKey ("{@gdl:walldownhigh}"))
        if (!add ("wallBottom.enabled",
                  "",
                  {"{@gdl:busewalldown}"},
                  FinishWriteKind::Flag,
                  "",
                  !bottomMaterial.IsEmpty ()))
            return false;
    const ParamValue *automatic = values.GetPtr ("{@gdl:auto_mat}");
    if (automatic != nullptr && automatic->isValid) {
        field = automatic->rawName;
        const ParamValueData &value = automatic->val;
        if (!automatic->fromGDLparam || automatic->fromGDLArray ||
            (value.type != API_PropertyBooleanValueType && value.type != API_PropertyIntegerValueType &&
             value.type != API_PropertyRealValueType))
            return false;
        const double enabled = value.type == API_PropertyBooleanValueType   ? value.boolValue
                               : value.type == API_PropertyIntegerValueType ? value.intValue
                               : value.hasrawDouble                         ? value.rawDoubleValue
                                                                            : value.doubleValue;
        if (!std::isfinite (enabled) || (enabled != 0 && enabled != 1))
            return false;
        // Параметр необязателен: не создаём его у марок, где он не прочитан.
        ParamValue manual = *automatic;
        manual.val.Clear ();
        manual.val.type = value.type;
        manual.needResetToDef = false;
        planned.Put (manual.rawName, manual);
    }
    field.Clear ();
    return true;
}

static bool FinishUpdateTypeValid (const rapidjson::Value &type, bool projectDraft = false) {
    if (!FinishValidType (type, projectDraft))
        return false;
    GS::UniString name = FinishPresetString (type["name"]);
    name.Trim ();
    if (name.IsEmpty ())
        return false;
    const auto &ceiling = type["ceiling"], &bottom = type["wallBottom"];
    // Пустое поле при выбранной отделке низа — ошибка; 0 означает «низ отключён».
    if (!FinishPresetString (bottom["finish"]).IsEmpty () && bottom["heightMm"].IsNull ())
        return false;
    // Reader трактует < 0.1 м как высоту зоны: такую явную высоту не обещаем применить.
    return FinishPresetString (ceiling["type"]).IsEmpty () || ceiling["byZoneHeight"].GetBool () ||
           (!ceiling["heightMm"].IsNull () && ceiling["heightMm"].GetInt () >= 100);
}

static GS::UniString UpdateFinishZoneTypes (const rapidjson::Value &types,
                                            const rapidjson::Value &renames,
                                            const std::function<void (const char *, USize, USize)> &onProgress = {},
                                            bool projectDraft = false) {
    if (!types.IsArray () || types.Size () > 1000)
        return FinishReadError ("types", APIERR_BADPARS);
    std::set<std::string> ids, names;
    for (const auto &type : types.GetArray ())
        if (!FinishUpdateTypeValid (type, projectDraft) || !ids.insert (type["id"].GetString ()).second ||
            !names.insert (type["name"].GetString ()).second)
            return FinishReadError ("type", APIERR_BADPARS);
    // Ошибка отображения прогресса не должна менять результат записи или откат.
    const auto reportProgress = [&] (const char *stage, USize current, USize total) {
        if (onProgress) {
            try {
                onProgress (stage, current, total);
            } catch (...) {
            }
        }
    };
    reportProgress ("read", 0, 1);
    FinishZoneReadData data;
    const GSErrCode readError = ReadFinishZoneParameters (data);
    if (readError != NoError)
        return FinishReadError ("zoneParameters", readError);
    reportProgress ("read", 1, 1);
    GS::HashTable<GS::UniString, GS::Array<API_Guid>> byType;
    UInt32 unread = 0, ambiguous = 0;
    USize scanned = 0;
    reportProgress ("scan", 0, data.zones.GetSize ());
    for (const API_Guid &zone : data.zones) {
        GS::OnExit scanProgress ([&] { reportProgress ("scan", ++scanned, data.zones.GetSize ()); });
        const ParamDictValue *values = data.values.GetPtr (zone);
        bool multiple = false;
        const ParamValue *type = values == nullptr ? nullptr : FinishZoneTypeParameter (data, *values, multiple);
        if (multiple) {
            ++ambiguous;
            continue;
        }
        if (type == nullptr || type->val.type != API_PropertyStringValueType) {
            ++unread;
            continue;
        }
        if (type->val.uniStringValue.IsEmpty ())
            continue;
        if (!byType.ContainsKey (type->val.uniStringValue))
            byType.Put (type->val.uniStringValue, GS::Array<API_Guid> ());
        byType.Get (type->val.uniStringValue).Push (zone);
    }

    struct ZoneUpdate {
        API_Guid zone = APINULLGuid;
        UIndex typeIndex = 0;
        const char *status = "failed";
        GS::UniString field;
        GSErrCode error = NoError;
        bool pending = false;
    };

    // Сверяем подтверждённый состав группы, а не только число зон: после открытия палитры проект мог измениться.
    GS::HashTable<GS::UniString, GS::UniString> renameSources;
    if (!renames.IsArray () || renames.Size () > types.Size ())
        return FinishReadError ("rename", APIERR_BADPARS);
    std::set<std::string> sources;
    for (const auto &rename : renames.GetArray ()) {
        if (!FinishHasFields (rename, {"id", "from", "to", "zones"}) || !FinishValidString (rename["id"]) ||
            !FinishValidString (rename["from"]) || !FinishValidString (rename["to"]) || !rename["zones"].IsArray ())
            return FinishReadError ("rename", APIERR_BADPARS);
        const GS::UniString from = FinishPresetString (rename["from"]), to = FinishPresetString (rename["to"]);
        const auto *group = byType.GetPtr (from);
        const bool sameProjectGroup = projectDraft && from == to;
        if (group == nullptr || group->GetSize () != rename["zones"].Size () ||
            (!sameProjectGroup && (byType.ContainsKey (to) || names.count (rename["from"].GetString ()) != 0)) ||
            !sources.insert (rename["from"].GetString ()).second || renameSources.ContainsKey (to))
            return FinishReadError ("renameConflict", APIERR_BADPARS);
        bool known = false;
        for (const auto &item : types.GetArray ())
            if (item["id"] == rename["id"] && item["name"] == rename["to"])
                known = true;
        if (!known)
            return FinishReadError ("renameConflict", APIERR_BADPARS);
        std::set<std::string> confirmed;
        for (const auto &id : rename["zones"].GetArray ())
            if (!FinishValidString (id) || !confirmed.insert (id.GetString ()).second)
                return FinishReadError ("rename", APIERR_BADPARS);
        for (const API_Guid &zone : *group)
            if (confirmed.count (APIGuidToString (zone).ToCStr ().Get ()) == 0)
                return FinishReadError ("renameConflict", APIERR_BADPARS);
        if (!sameProjectGroup)
            renameSources.Put (to, from);
    }
    auto sourceName = [&] (const GS::UniString &name) -> GS::UniString {
        const auto *source = renameSources.GetPtr (name);
        return source == nullptr ? name : *source;
    };
    USize matched = 0, prepared = 0;
    for (const auto &type : types.GetArray ())
        if (const auto *zones = byType.GetPtr (sourceName (FinishPresetString (type["name"]))))
            matched += zones->GetSize ();
    reportProgress ("prepare", 0, matched);
    GS::Array<ZoneUpdate> updates;
    ParamDictElement write, expected, manualMode;
    UIndex typeIndex = 0;
    // Готовим все типы до первой записи: Undo охватывает весь вызов, а не зону.
    for (const auto &type : types.GetArray ()) {
        const GS::UniString name = FinishPresetString (type["name"]);
        const bool rename = renameSources.ContainsKey (name);
        const GS::Array<API_Guid> *zones = byType.GetPtr (sourceName (name));
        if (zones != nullptr) {
            // Один свежий снимок для обеих команд. Заблокированные зоны также участвуют в сравнении.
            FinishFloorFields floors;
            for (const API_Guid &zone : *zones) {
                const ParamDictValue &values = data.values.Get (zone);
                bool multiple = false;
                const bool gdl = FinishZoneTypeParameter (data, values, multiple)->fromGDLparam;
                floors.type.Observe (FinishZoneWriteParameter (
                    data, values, gdl, "some_stuff_fin_type_floor", {"{@gdl:tip_pol}"}, multiple));
                floors.plinth.Observe (FinishZoneWriteParameter (
                    data, values, gdl, "some_stuff_fin_type_floor_skirting", {"{@gdl:tip_plint_pol}"}, multiple));
                if (floors.type.mixed && floors.plinth.mixed)
                    break;
            }
            if ((!floors.type.mixed && !type["floor"].HasMember ("type")) ||
                (!floors.plinth.mixed && !type["floor"].HasMember ("plinth")))
                return FinishReadError ("floorConflict", APIERR_BADPARS);
            for (const API_Guid &zone : *zones) {
                GS::OnExit prepareProgress ([&] { reportProgress ("prepare", ++prepared, matched); });
                ZoneUpdate update;
                update.zone = zone;
                update.typeIndex = typeIndex;
                if (!ACAPI_Element_Filter (zone,
                                           APIFilt_IsEditable | APIFilt_OnVisLayer | APIFilt_HasAccessRight |
                                               APIFilt_InMyWorkspace | APIFilt_IsVisibleByRenovation)) {
                    update.status = "locked";
                } else {
                    try {
                        const ParamDictValue &values = data.values.Get (zone);
                        bool multiple = false;
                        const ParamValue *typeParameter = FinishZoneTypeParameter (data, values, multiple);
                        ParamDictValue planned;
                        GS::Array<const ParamValue *> preserved;
                        if (!FinishBuildZoneWrite (data,
                                                   values,
                                                   typeParameter->fromGDLparam,
                                                   type,
                                                   floors,
                                                   rename ? typeParameter : nullptr,
                                                   preserved,
                                                   planned,
                                                   update.field)) {
                            update.error = APIERR_BADPARS;
                        } else if (FinishZoneValuesEqual (planned, values, update.field)) {
                            update.status = "unchanged";
                        } else {
                            write.Put (zone, planned);
                            const ParamValue *manual = planned.GetPtr ("{@gdl:auto_mat}");
                            const ParamValue *automatic = values.GetPtr ("{@gdl:auto_mat}");
                            if (manual != nullptr && automatic != nullptr && !FinishValuesEqual (*manual, *automatic)) {
                                ParamDictValue transition;
                                transition.Put (manual->rawName, *manual);
                                manualMode.Put (zone, transition);
                            }
                            // При переименовании в плане уже стоит новое имя, иначе проверяем сохранность прежнего.
                            if (!rename)
                                planned.Put (typeParameter->rawName, *typeParameter);
                            for (const ParamValue *original : preserved)
                                planned.Put (original->rawName, *original);
                            expected.Put (zone, planned);
                            update.field.Clear ();
                            update.pending = true;
                        }
                    } catch (...) {
                        // Незавершённый план не должен попасть в общий пакет.
                        write.Delete (zone);
                        expected.Delete (zone);
                        manualMode.Delete (zone);
                        update.field = "exception";
                        update.error = APIERR_GENERAL;
                    }
                }
                if (rename && !update.pending)
                    return FinishReadError ("renameUnavailable", APIERR_GENERAL);
                updates.Push (update);
            }
        }
        ++typeIndex;
    }

    if (!write.IsEmpty ()) {
        GSErrCode transactionError = APIERR_GENERAL;
        try {
            transactionError = ACAPI_CallUndoableCommand (FinishPresetString (types[0]["name"]), [&] () -> GSErrCode {
                // Повторная проверка всего пакета до мутации: отказ не оставляет
                // успешно записанные зоны других типов в отдельном Undo-шаге.
                for (ZoneUpdate &update : updates) {
                    if (!update.pending)
                        continue;
                    if (!ACAPI_Element_Filter (update.zone,
                                               APIFilt_IsEditable | APIFilt_OnVisLayer | APIFilt_HasAccessRight |
                                                   APIFilt_InMyWorkspace | APIFilt_IsVisibleByRenovation)) {
                        update.field = "unavailable";
                        return APIERR_GENERAL;
                    }
                }
                // Общий writer неделим: здесь считаем пакет, а не успешные зоны.
                reportProgress ("write", 0, 1);
                if (!manualMode.IsEmpty ()) {
                    // Сначала снимаем управление из модельного вида: скрипт иначе
                    // перезаписывает покрытия во время применения самого пресета.
                    ParamHelpers::ElementsWrite (manualMode);
                    for (ZoneUpdate &update : updates) {
                        const ParamDictValue *manual = manualMode.GetPtr (update.zone);
                        if (manual != nullptr && !FinishVerifyZoneWrite (update.zone, *manual, update.field))
                            return APIERR_GENERAL;
                    }
                }
                ParamHelpers::ElementsWrite (write);
                reportProgress ("write", 1, 1);
                GSErrCode verifyError = NoError;
                USize verified = 0;
                reportProgress ("verify", 0, write.GetSize ());
                for (ZoneUpdate &update : updates) {
                    if (update.pending) {
                        if (!FinishVerifyZoneWrite (update.zone, expected.Get (update.zone), update.field))
                            verifyError = APIERR_GENERAL;
                        reportProgress ("verify", ++verified, write.GetSize ());
                    }
                }
                return verifyError;
            });
        } catch (...) {
            transactionError = APIERR_GENERAL;
        }
        USize finalized = 0;
        reportProgress ("finalize", 0, write.GetSize ());
        for (ZoneUpdate &update : updates) {
            if (!update.pending)
                continue;
            if (transactionError != NoError) {
                // Ошибка одной записи отменяет общий пакет. Не публикуем updated
                // даже для зон, успевших пройти чтение до отката транзакции.
                update.error = transactionError;
                if (update.field.IsEmpty ())
                    update.field = "transaction";
            } else {
                try {
                    if (FinishVerifyZoneWrite (update.zone, expected.Get (update.zone), update.field)) {
                        update.status = "updated";
                        update.field.Clear ();
                    } else {
                        update.error = APIERR_GENERAL;
                    }
                } catch (...) {
                    update.field = "verify";
                    update.error = APIERR_GENERAL;
                }
            }
            reportProgress ("finalize", ++finalized, write.GetSize ());
        }
    }

    GS::UniString json = "{\"success\":true,\"results\":[";
    typeIndex = 0;
    for (const auto &type : types.GetArray ()) {
        UInt32 updated = 0, unchanged = 0, locked = 0, failed = 0;
        GS::UniString rows;
        for (const ZoneUpdate &update : updates) {
            if (update.typeIndex == typeIndex) {
                if (std::strcmp (update.status, "updated") == 0)
                    ++updated;
                else if (std::strcmp (update.status, "unchanged") == 0)
                    ++unchanged;
                else if (std::strcmp (update.status, "locked") == 0)
                    ++locked;
                else
                    ++failed;
                if (!rows.IsEmpty ())
                    rows += ",";
                rows += GS::UniString ("{\"id\":") + FinishJsonString (APIGuidToString (update.zone)) +
                        ",\"status\":" + FinishJsonString (update.status) +
                        ",\"field\":" + FinishJsonString (update.field) +
                        ",\"errorCode\":" + GS::UniString::Printf ("%d", static_cast<Int32> (update.error)) + "}";
            }
        }
        if (typeIndex > 0)
            json += ",";
        ++typeIndex;
        json += GS::UniString ("{\"id\":") + FinishJsonString (FinishPresetString (type["id"])) +
                GS::UniString::Printf (
                    ",\"matched\":%u,\"updated\":%u,\"unchanged\":%u,\"locked\":%u,\"failed\":%u,\"zones\":[",
                    updated + unchanged + locked + failed,
                    updated,
                    unchanged,
                    locked,
                    failed) +
                rows + "]}";
    }
    return json + GS::UniString::Printf ("],\"unread\":%u,\"ambiguous\":%u}", unread, ambiguous);
}

// Нормализованные имена избранного по всем инструментам, которые читает Roombook.
static GSErrCode FinishFavoriteKeys (GS::Array<GS::UniString> &keys) {
    keys.Clear ();
    const API_ElemTypeID types[] = {
        API_WindowID, API_DoorID, API_WallID, API_ColumnID, API_SlabID, API_ObjectID, API_ZoneID, API_BeamID};
    for (const API_ElemTypeID type : types) {
        short count = 0;
        GS::Array<GS::UniString> names;
        const GSErrCode error = Favorite_GetNum (type, &count, nullptr, &names);
        if (error != NoError)
            return error;
        for (GS::UniString name : names) {
            name.SetToLowerCase ();
            name.Trim ();
            keys.Push (name);
        }
    }
    return NoError;
}

static GS::UniString CheckFinishFavoriteNames () {
    GS::Array<GS::UniString> keys;
    const GSErrCode error = FinishFavoriteKeys (keys);
    if (error != NoError)
        return FinishReadError ("favorites", error);

    GS::UniString json = "{\"success\":true,\"items\":[";
    bool first = true;
    for (const GS::UniString &name : Roombook::favorite_all) {
        if (!first)
            json += ",";
        first = false;
        json += GS::UniString ("{\"name\":") + FinishJsonString (name) +
                ",\"found\":" + (keys.Contains (name) ? "true" : "false") + "}";
    }
    return json + "]}";
}

// Рекомендуемое имя -> тип отделки для Favorite_CreateOtd.
static bool FinishFavoriteType (const GS::UniString &name, Roombook::TypeOtd &type) {
    if (name == Roombook::favorite_wall)
        type = Roombook::Wall_Main;
    else if (name == Roombook::favorite_reveal_up)
        type = Roombook::Reveal_Up;
    else if (name == Roombook::favorite_reveal_side)
        type = Roombook::Reveal_Main;
    else if (name == Roombook::favorite_ceil)
        type = Roombook::Ceil;
    else if (name == Roombook::favorite_ceil_wall)
        type = Roombook::Wall_Up;
    else if (name == Roombook::favorite_floor)
        type = Roombook::Floor;
    else if (name == Roombook::favorite_floor_wall)
        type = Roombook::Wall_Down;
    else if (name == Roombook::favorite_floor_skirting)
        type = Roombook::Floor_Skirting;
    else if (name == Roombook::favorite_ceil_cornice)
        type = Roombook::Ceil_Cornice;
    else
        return false;
    return true;
}

// Для проёма готового типа отделки нет: берём настройки инструмента «Окно».
static bool FinishCreateWindowFavorite (const GS::UniString &name) {
    API_Element element = {};
    SetElemTypeID (element, API_WindowID);
    API_ElementMemo memo = {};
    const GSErrCode error = ACAPI_Element_GetDefaults (&element, &memo);
    GS::OnExit disposeMemo ([&memo] { ACAPI_DisposeElemMemoHdls (&memo); });
    if (error != NoError)
        return false;
    API_Favorite favorite (name);
    favorite.element = element;
    return ACAPI_Favorite_Create (favorite) == NoError;
}

// Создание отсутствующих избранных: повторно читаем список и пропускаем существующие имена.
// Все создания выполняются одной undoable-командой.
static GS::UniString CreateMissingFinishFavorites (const GS::UniString &argument) {
    rapidjson::Document request;
    if (!FinishParseJson (argument.ToCStr (0, MaxUSize, CC_UTF8).Get (), request) ||
        !FinishHasFields (request, {"names"}) || !request["names"].IsArray () || request["names"].Size () > 64)
        return FinishReadError ("argument", APIERR_BADPARS);
    GS::Array<GS::UniString> requested;
    for (const auto &item : request["names"].GetArray ()) {
        if (!FinishValidString (item) || item.GetStringLength () == 0)
            return FinishReadError ("argument", APIERR_BADPARS);
        const GS::UniString name (item.GetString (), item.GetStringLength (), CC_UTF8);
        if (!requested.Contains (name))
            requested.Push (name);
    }
    GS::Array<GS::UniString> existing;
    GSErrCode error = FinishFavoriteKeys (existing);
    if (error != NoError)
        return FinishReadError ("favorites", error);

    GS::UniString createdJson, failedJson, skippedJson;
    const auto append = [] (GS::UniString &json, const GS::UniString &item) {
        if (!json.IsEmpty ())
            json += ",";
        json += item;
    };
    const GSErrCode transactionError =
        ACAPI_CallUndoableCommand ("Create missing finish favorites", [&] () -> GSErrCode {
            for (const GS::UniString &name : requested) {
                GS::UniString key = name;
                key.SetToLowerCase ();
                key.Trim ();
                if (existing.Contains (key)) {
                    append (skippedJson,
                            GS::UniString ("{\"name\":") + FinishJsonString (name) + ",\"reason\":\"exists\"}");
                    continue;
                }
                Roombook::TypeOtd type = Roombook::NoSet;
                bool created = false;
                if (FinishFavoriteType (name, type)) {
                    created = Roombook::Favorite_CreateOtd (type, name, GS::EmptyUniString);
                } else if (name == Roombook::favorite_window) {
                    created = FinishCreateWindowFavorite (name);
                } else {
                    append (skippedJson,
                            GS::UniString ("{\"name\":") + FinishJsonString (name) + ",\"reason\":\"unknown\"}");
                    continue;
                }
                if (created) {
                    append (createdJson, FinishJsonString (name));
                } else {
                    append (failedJson,
                            GS::UniString ("{\"name\":") + FinishJsonString (name) + ",\"errorCode\":" +
                                GS::UniString::Printf ("%d", static_cast<Int32> (APIERR_GENERAL)) + "}");
                }
            }
            return NoError;
        });
    if (transactionError != NoError)
        return FinishReadError ("favorites", transactionError);
    return GS::UniString ("{\"success\":true,\"created\":[") + createdJson + "],\"failed\":[" + failedJson +
           "],\"skipped\":[" + skippedJson + "]}";
}

// Временный общий каталог полных имён: не выводим назначение или метку типа
// из соглашений об именах. Скрытые инструменты нужны, в частности, для аксессуаров.
static GSErrCode FinishReadFavoriteOptions (GS::UniString &options) {
#ifndef ServerMainVers_2300
    (void)options;
    return APIERR_GENERAL;
#else
    API_ToolBoxInfo toolbox = {};
    GS::OnExit disposeTools ([&] { BMKillHandle ((GSHandle *)&toolbox.data); });
    #ifdef ServerMainVers_2700
    GSErrCode error = ACAPI_Toolbox_GetToolBoxInfo (&toolbox, true);
    #else
    GSErrCode error = ACAPI_Environment (APIEnv_GetToolBoxInfoID, &toolbox, (void *)(GS::IntPtr) true);
    #endif
    if (error != NoError)
        return error;
    if (toolbox.nTools < 0 || (toolbox.nTools > 0 && (toolbox.data == nullptr || *toolbox.data == nullptr)))
        return APIERR_GENERAL;

    GS::Array<GS::UniString> seen;
    for (Int32 index = 0; index < toolbox.nTools; ++index) {
        const API_ToolBoxItem &tool = (*toolbox.data)[index];
        short count = 0;
        GS::Array<GS::UniString> names;
    #ifdef ServerMainVers_2600
        error = ACAPI_Favorite_GetNum (tool.type, &count, nullptr, &names);
    #else
        error = ACAPI_Favorite_GetNum (tool.typeID, tool.variationID, &count, nullptr, &names);
    #endif
        if (error != NoError)
            return error;
        if (count < 0 || static_cast<USize> (count) != names.GetSize ())
            return APIERR_GENERAL;
        for (const GS::UniString &name : names) {
            if (name.IsEmpty () || seen.Contains (name))
                continue;
            if (!seen.IsEmpty ())
                options += ",";
            seen.Push (name);
            options +=
                GS::UniString ("{\"id\":") + FinishJsonString (name) + ",\"name\":" + FinishJsonString (name) + "}";
        }
    }
    return NoError;
#endif
}

// Поля покрытий принимают имена материалов проекта. Четыре поля типов пока
// показывают всё избранное без фильтрации; ручная метка типа остаётся допустимой.
static GS::UniString ReadFinishOptions () {
    GS::UniString favorites;
    GSErrCode error = FinishReadFavoriteOptions (favorites);
    if (error != NoError)
        return FinishReadError ("favorites", error);
    GS::Array<API_Attribute> attributes;
#ifdef ServerMainVers_2700
    error = ACAPI_Attribute_GetAttributesByType (API_MaterialID, attributes);
#else
    error = ParamHelpers::ACAPI_Attribute_GetAttributesByType (API_MaterialID, attributes);
#endif
    GS::OnExit disposeAttributes ([&] {
        for (auto &attribute : attributes)
            delete attribute.material.texture.fileLoc;
    });
    if (error != NoError)
        return FinishReadError ("materials", error);

    GS::UniString materials;
    UInt32 listed = 0;
    for (const API_Attribute &entry : attributes) {
        API_Attribute attribute = {};
        GS::UniString name;
        attribute.header.typeID = API_MaterialID;
        attribute.header.index = entry.header.index;
        attribute.header.uniStringNamePtr = &name;
        GS::OnExit disposeTexture ([&] { delete attribute.material.texture.fileLoc; });
        error = ACAPI_Attribute_Get (&attribute);
        if (error == APIERR_DELETED)
            continue;
        if (error != NoError)
            return FinishReadError ("material", error);
        if (name.IsEmpty ())
            continue;
        if (listed++ > 0)
            materials += ",";
        materials +=
            GS::UniString ("{\"id\":") + FinishJsonString (name) + ",\"name\":" + FinishJsonString (name) + "}";
    }
    return GS::UniString ("{\"success\":true,\"ceilingTypes\":[") + favorites + "],\"ceilingPlinths\":[" + favorites +
           "],\"aboveCeiling\":[" + materials + "],\"floorTypes\":[" + favorites + "],\"floorPlinths\":[" + favorites +
           "],\"wallFinishes\":[" + materials + "],\"columnFinishes\":[" + materials + "],\"wallBottomFinishes\":[" +
           materials + "]}";
}

// Блок форматирования столбца внутри описания свойства: «{ширина; ...}»;
// так его разбирает OtdData_GetColumnFormat. Возвращается вместе со скобками
// или пустой строкой, если блока нет.
static GS::UniString FinishDescriptionBlock (const GS::UniString &description) {
    if (!description.Contains ("{") || !description.Contains ("}"))
        return GS::UniString ();
    const GS::UniString inner = description.GetSubstring ('{', '}', 0);
    if (inner.IsEmpty () || !inner.Contains (";"))
        return GS::UniString ();
    return GS::UniString ("{") + inner + "}";
}

// Маркер свойства ограничен собственным префиксом: писать в описания произвольный
// текст нельзя, иначе поиск маркеров отделки начнёт срабатывать на чужих свойствах.
static bool FinishValidFinishMarker (const GS::UniString &marker) {
    if (!FinishSafeText (marker) || marker.GetLength () > 64)
        return false;
    const std::string text = marker.ToCStr (0, MaxUSize, CC_UTF8).Get ();
    static const char prefix[] = "some_stuff_fin_";
    if (text.size () <= sizeof (prefix) - 1 || text.compare (0, sizeof (prefix) - 1, prefix) != 0)
        return false;
    for (const char c : text)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
            return false;
    return true;
}

// Запись описаний выбранных пользовательских свойств. Маркер остаётся в описании,
// блок форматирования столбца переносится без изменений. Ошибка одного свойства не
// отменяет остальные; undo-поведение здесь не заявляется.
static GS::UniString ApplyFinishDescriptions (const GS::UniString &argument) {
    rapidjson::Document request;
    if (!FinishParseJson (argument.ToCStr (0, MaxUSize, CC_UTF8).Get (), request) ||
        !FinishHasFields (request, {"overwrite", "items"}) || !request["overwrite"].IsBool () ||
        !request["items"].IsArray () || request["items"].Size () > 64)
        return FinishReadError ("argument", APIERR_BADPARS);
    const bool overwrite = request["overwrite"].GetBool ();

    GS::UniString results = "{\"success\":true,\"results\":[";
    bool first = true;
    for (auto it = request["items"].Begin (); it != request["items"].End (); ++it) {
        const rapidjson::Value &item = *it;
        if (!FinishHasFields (item, {"id", "marker", "description"}) || !FinishValidString (item["id"]) ||
            !FinishValidString (item["marker"]) || !FinishValidString (item["description"]))
            return FinishReadError ("item", APIERR_BADPARS);
        const GS::UniString id (item["id"].GetString (), item["id"].GetStringLength (), CC_UTF8);
        const GS::UniString marker (item["marker"].GetString (), item["marker"].GetStringLength (), CC_UTF8);
        const GS::UniString text (item["description"].GetString (), item["description"].GetStringLength (), CC_UTF8);
        if (id.IsEmpty () || id.GetLength () > 256 || !FinishValidFinishMarker (marker) || !FinishSafeText (text) ||
            text.GetLength () > 1024)
            return FinishReadError ("item", APIERR_BADPARS);

        const char *status = "written";
        GSErrCode error = NoError;
        API_PropertyDefinition definition;
        definition.guid = APIGuidFromString (id.ToCStr (0, MaxUSize, CC_UTF8).Get ());
        if (definition.guid == APINULLGuid) {
            status = "badid";
            error = APIERR_BADID;
        } else if ((error = ACAPI_Property_GetPropertyDefinition (definition)) != NoError) {
            status = "missing";
        } else if (definition.definitionType != API_PropertyCustomDefinitionType) {
            status = "builtin";
            error = APIERR_READONLY;
        } else {
            GS::UniString target = text;
            const GS::UniString block = FinishDescriptionBlock (definition.description);
            if (!block.IsEmpty () && !target.Contains (block))
                target += " " + block;
            if (!overwrite && definition.description.Contains (marker)) {
                status = "skipped";
            } else if (definition.description == target) {
                status = "unchanged";
            } else {
                definition.description = target;
                if ((error = ACAPI_Property_ChangePropertyDefinition (definition)) != NoError) {
                    status = "failed";
                } else {
                    API_PropertyDefinition written;
                    written.guid = definition.guid;
                    if ((error = ACAPI_Property_GetPropertyDefinition (written)) != NoError) {
                        status = "verify";
                    } else if (written.description != target) {
                        status = "verify";
                        error = APIERR_GENERAL;
                    }
                }
            }
        }
        if (!first)
            results += ",";
        first = false;
        results += GS::UniString ("{\"id\":") + FinishJsonString (id) + ",\"status\":" + FinishJsonString (status) +
                   ",\"errorCode\":" + GS::UniString::Printf ("%d", static_cast<Int32> (error)) + "}";
    }
    return results + "]}";
}

// GUID палитры: должен быть уникальным и стабильным между запусками.
static const GS::Guid roomBookDGPaletteGuid ("{7A1C4B2E-9D38-4C6F-A1B5-2E8F53D7C904}");

// Макет палитры из ресурса (Tools/AddOn.grc.in, ID_ADDON_FINISH_DLG).
static const short roomBookFinishPaletteWidth = 760;
static const short roomBookFinishPaletteHeight = 700;

GS::Ref<RoomBookDG> RoomBookDG::instance;
UInt32 RoomBookDG::disableItemsDepth = 0;

static Int32 GetRoomBookPaletteReferenceId () {
#if !defined(ServerMainVers_2500)
    return static_cast<Int32> (GS::GenerateHashValue (roomBookDGPaletteGuid));
#else
    return static_cast<Int32> (GS::CalculateHashValue (roomBookDGPaletteGuid));
#endif
}

namespace {
    class RoomBookStartDialog final : public DG::ModalDialog, public DG::ButtonItemObserver {
      public:
        enum { ConfigureButtonId = 1, CreateButtonId = 2 };

        RoomBookStartDialog ()
            : DG::ModalDialog (ACAPI_GetOwnResModule (), ID_ADDON_ROOMBOOK_START_DLG, ACAPI_GetOwnResModule ()),
              configureButton (GetReference (), ConfigureButtonId), createButton (GetReference (), CreateButtonId) {
            const Int32 stringsId = ID_ADDON_STRINGS + isEng ();
            DGSetDialogTitle (ID_ADDON_ROOMBOOK_START_DLG,
                              RSGetIndString (stringsId, RoomBookTitleStringID, ACAPI_GetOwnResModule ()));
            configureButton.SetText (RSGetIndString (stringsId, RoomBookConfigureStringID, ACAPI_GetOwnResModule ()));
            createButton.SetText (RSGetIndString (stringsId, RoomBookCreateStringID, ACAPI_GetOwnResModule ()));
            configureButton.Attach (*this);
            createButton.Attach (*this);
        }

        ~RoomBookStartDialog () override {
            createButton.Detach (*this);
            configureButton.Detach (*this);
        }

        RoomBookAction GetAction () const { return action; }

      private:
        DG::Button configureButton;
        DG::Button createButton;
        RoomBookAction action = RoomBookAction::Cancel;

        void ButtonClicked (const DG::ButtonClickEvent &ev) override {
            if (ev.GetSource () == &configureButton) {
                action = RoomBookAction::Configure;
                PostCloseRequest (Accept);
            } else if (ev.GetSource () == &createButton) {
                action = RoomBookAction::Create;
                PostCloseRequest (Accept);
            }
        }
    };
} // namespace

RoomBookAction ShowRoomBookStartDialog () {
    RoomBookStartDialog dialog;
    return dialog.Invoke () ? dialog.GetAction () : RoomBookAction::Cancel;
}

// -----------------------------------------------------------------------------
// HTML палитры вшит ресурсом 'DATA' и берётся из того же модуля, что и диалог.
// -----------------------------------------------------------------------------
static GS::UniString LoadFinishHtmlFromResource () {
    GS::UniString resourceData;
    GSHandle data = RSLoadResource ('DATA', ACAPI_GetOwnResModule (), ID_ADDON_HTML_FINISH);
    // Проверка на null ДО вызова BMhGetSize — иначе UB при отсутствии ресурса.
    if (data == nullptr) {
        DBprnt ("RoomBookDG: Finish html resource not found");
        return resourceData;
    }
    const GSSize handleSize = BMhGetSize (data);
    resourceData.Append (*data, handleSize);
    BMhKill (&data);
    return resourceData;
}

// -----------------------------------------------------------------------------
// Show or Hide RoomBook finish palette
// -----------------------------------------------------------------------------
void ShowRoomBookFinishPalette () {
    if (!RoomBookDG::HasInstance ())
        RoomBookDG::CreateInstance ();
    RoomBookDG::GetInstance ().Show ();
}

// --- Class definition: RoomBookDG --------------------------------------------

RoomBookDG::RoomBookDG ()
    : DG::Palette (ACAPI_GetOwnResModule (), ID_ADDON_FINISH_DLG, ACAPI_GetOwnResModule (), roomBookDGPaletteGuid),
      browser (GetReference (), BrowserId) {
    Attach (*this);
    BeginEventProcessing ();
    InitBrowserControl ();
    if (disableItemsDepth > 0)
        DisableItems ();
    // Проект помнит геометрию палитры (DG::Palette::Store), поэтому прежний размер
    // мог остаться меньше нового макета. Увеличиваем только недостающее, чтобы не
    // уменьшать размер, выбранный пользователем вручную.
    const short clientWidth = GetClientWidth ();
    const short clientHeight = GetClientHeight ();
    // Нулевой/непрочитанный размер не трогаем: тогда действует размер из ресурса.
    const bool sizeKnown = clientWidth > 0 && clientHeight > 0;
    if (sizeKnown && (clientWidth < roomBookFinishPaletteWidth || clientHeight < roomBookFinishPaletteHeight)) {
        const short targetWidth = clientWidth < roomBookFinishPaletteWidth ? roomBookFinishPaletteWidth : clientWidth;
        const short targetHeight =
            clientHeight < roomBookFinishPaletteHeight ? roomBookFinishPaletteHeight : clientHeight;
        // Сначала окно, затем браузер: элемент не растягивается сам без этого вызова.
        browser.Resize (targetWidth - clientWidth, targetHeight - clientHeight);
        SetClientSize (targetWidth, targetHeight);
    }
}

RoomBookDG::~RoomBookDG () {
    EndEventProcessing ();
    Detach (*this);
}

void RoomBookDG::CreateInstance () {
    DBASSERT (!HasInstance ());
    instance = new RoomBookDG ();
}

void RoomBookDG::DestroyInstance () { instance = nullptr; }

bool RoomBookDG::HasInstance () { return instance != nullptr; }

RoomBookDG &RoomBookDG::GetInstance () {
    DBASSERT (HasInstance ());
    return *instance;
}

void RoomBookDG::Show () {
    hiddenByArchicad = false;
    DG::Palette::Show ();
    // Повторное открытие читает текущий проект; начальную загрузку выполняет сама страница.
    browser.ExecuteJS ("if (typeof window.refreshFinishProject === 'function') window.refreshFinishProject();");
}

void RoomBookDG::Hide () {
    hiddenByArchicad = false;
    DG::Palette::Hide ();
}

void RoomBookDG::InitBrowserControl () {
    // Мост регистрируется до загрузки страницы: иначе первые вызовы ACAPI.*
    // из HTML придут в пустой объект.
    RegisterACAPIJavaScriptObject ();
    browser.LoadHTML (LoadFinishHtmlFromResource ());
    DBprnt ("RoomBookDG::InitBrowserControl () — HTML load started");
}

// -----------------------------------------------------------------------------
// Мост возвращает одну строку-ответ на вызов; nullptr из JSFunction роняет
// CEF-мост, поэтому каждая ветка возвращает DG::JSValue.
// -----------------------------------------------------------------------------
GS::UniString RoomBookDG::HandleFinishStorageRequest (const char *method, const GS::UniString &argument) {
    if (argument.GetLength () > finishProfileMaxBytes)
        return FinishReadError ("size", APIERR_BADPARS);
    for (UIndex i = 0; i < argument.GetLength (); ++i)
        if (argument[i] == '\0')
            return FinishReadError ("argument", APIERR_BADPARS);

    if (std::strcmp (method, "GetFinishProfiles") == 0) {
        if (!FinishValidFolderPath (argument))
            return FinishReadError ("folderPath", APIERR_BADPARS);
        IO::Folder folder{IO::Location (argument)};
        if (folder.GetStatus () != NoError)
            return FinishReadError ("folder", folder.GetStatus ());
        GS::Array<GS::UniString> names;
        GSErrCode itemError = NoError;
        const GSErrCode error = folder.Enumerate ([&] (const IO::Name &name, bool isFolder) {
            if (isFolder || itemError != NoError || !FinishValidFileName (name.ToString ()))
                return;
            IO::Folder::EntryType type;
            itemError = folder.GetType (name, &type);
            if (itemError == NoError && type == IO::Folder::FileEntry) {
                if (names.GetSize () >= 1000)
                    itemError = APIERR_BADPARS;
                else
                    names.Push (name.ToString ());
            }
        });
        if (error != NoError || itemError != NoError)
            return FinishReadError ("enumerate", error != NoError ? error : itemError);
        GS::UniString result = "{\"success\":true,\"profiles\":[";
        bool first = true;
        for (const GS::UniString &name : names) {
            if (!first)
                result += ",";
            first = false;
            result += FinishJsonString (name);
        }
        return result + "]}";
    }

    if (std::strcmp (method, "OpenFinishProfile") == 0) {
        rapidjson::Document request;
        if (!FinishParseJson (argument.ToCStr (0, MaxUSize, CC_UTF8).Get (), request) ||
            !FinishHasFields (request, {"folder", "name", "create"}) || !FinishValidString (request["folder"]) ||
            !FinishValidString (request["name"]) || !request["create"].IsBool ())
            return FinishReadError ("argument", APIERR_BADPARS);
        const GS::UniString folderPath (request["folder"].GetString (), request["folder"].GetStringLength (), CC_UTF8);
        const GS::UniString name (request["name"].GetString (), request["name"].GetStringLength (), CC_UTF8);
        if (!FinishValidFolderPath (folderPath) || !FinishValidFileName (name))
            return FinishReadError ("profilePath", APIERR_BADPARS);
        const IO::Location folderLocation (folderPath);
        IO::Folder folder (folderLocation);
        if (folder.GetStatus () != NoError)
            return FinishReadError ("folder", folder.GetStatus ());
        GS::UniString canonicalFolder;
        GSErrCode error = folderLocation.ToPath (&canonicalFolder);
        if (error != NoError)
            return FinishReadError ("folderPath", error);
        std::string text;
        if (request["create"].GetBool ()) {
            text = "{\"format\":\"SomeStuffFinishProfiles\",\"version\":1,\"types\":[]}";
            const GS::UniString writeError = FinishWriteProfile (folderLocation, name, "", text, true);
            if (!writeError.IsEmpty ())
                return writeError;
        } else {
            IO::Folder::EntryType type;
            error = folder.GetType (IO::Name (name), &type);
            if (error != NoError || type != IO::Folder::FileEntry)
                return FinishReadError ("fileType", error != NoError ? error : APIERR_BADPARS);
            if ((error = FinishReadFile (IO::Location (folderLocation, IO::Name (name)), text)) != NoError)
                return FinishReadError ("read", error);
        }
        rapidjson::Document profile;
        if (!FinishParseJson (text, profile) || !FinishValidProfile (profile))
            return FinishReadError ("schema", APIERR_BADPARS);
        // Не меняем активный файл и формы при неуспешном открытии/создании.
        finishProfileFolder = canonicalFolder;
        finishProfileName = name;
        finishProfileSnapshot = text;
        return FinishProfileState (finishProfileFolder, finishProfileName, profile);
    }

    GS::UniString progressId;
    rapidjson::Document renames;
    renames.SetArray ();
    // Служебный идентификатор относится к вызову, а не к сохраняемому пресету.
    const auto takeProgressId = [&] (rapidjson::Value &request) {
        if (!request.IsObject ())
            return false;
        if (request.HasMember ("renames")) {
            if (!request["renames"].IsArray ())
                return false;
            renames.CopyFrom (request["renames"], renames.GetAllocator ());
            request.RemoveMember ("renames");
        }
        if (!request.HasMember ("progressId"))
            return true;
        const auto &id = request["progressId"];
        if (!FinishValidString (id) || id.GetStringLength () == 0 || id.GetStringLength () > 128)
            return false;
        progressId = GS::UniString (id.GetString (), id.GetStringLength (), CC_UTF8);
        request.RemoveMember ("progressId");
        return true;
    };
    const auto onProgress = [this, &progressId] (const char *stage, USize current, USize total) {
        const GS::UniString script =
            GS::UniString (
                "if (typeof window.setFinishUpdateProgress === 'function') window.setFinishUpdateProgress({\"stage\":") +
            FinishJsonString (stage) +
            GS::UniString::Printf (",\"current\":%u,\"total\":%u,\"progressId\":", current, total) +
            FinishJsonString (progressId) + "});";
        browser.ExecuteJS (script);
    };
    rapidjson::Document singleEntry;
    const bool updateOne = std::strcmp (method, "UpdateFinishZones") == 0;
    if (updateOne) {
        if (!FinishParseJson (argument.ToCStr (0, MaxUSize, CC_UTF8).Get (), singleEntry) || !singleEntry.IsObject ())
            return FinishReadError ("argument", APIERR_BADPARS);
        if (singleEntry.HasMember ("projectGroup") && singleEntry.HasMember ("renames"))
            return FinishReadError ("rename", APIERR_BADPARS);
        if (!takeProgressId (singleEntry))
            return FinishReadError ("progressId", APIERR_BADPARS);
        if (singleEntry.HasMember ("zoneCount"))
            singleEntry.RemoveMember ("zoneCount");
        // Проектный тип не зависит от файла. Даже без переименования сверяем все подтверждённые GUID.
        if (singleEntry.HasMember ("projectGroup")) {
            renames.PushBack (singleEntry["projectGroup"], renames.GetAllocator ());
            singleEntry.RemoveMember ("projectGroup");
            rapidjson::Value selected (rapidjson::kArrayType);
            selected.PushBack (static_cast<rapidjson::Value &> (singleEntry), renames.GetAllocator ());
            return UpdateFinishZoneTypes (selected, renames, onProgress, true);
        }
    }

    if (finishProfileName.IsEmpty ()) {
        if (std::strcmp (method, "GetFinishState") == 0) {
            IO::Location documents;
            GSErrCode error = IO::fileSystem.GetSpecialLocation (IO::FileSystem::UserDocuments, &documents);
            if (error != NoError)
                return FinishReadError ("documentsFolder", error);
            GS::UniString defaultFolder;
            if ((error = documents.ToPath (&defaultFolder)) != NoError)
                return FinishReadError ("documentsFolder", error);
            if (!FinishValidFolderPath (defaultFolder))
                return FinishReadError ("documentsFolder", APIERR_BADPARS);
            // Начальный путь не означает открытый профиль и не создаёт файл.
            return GS::UniString (
                       "{\"success\":true,\"storageReady\":false,\"folder\":\"\",\"name\":\"\",\"types\":[],\"defaultFolder\":") +
                   FinishJsonString (defaultFolder) + "}";
        }
        return FinishReadError ("noProfile", APIERR_BADPARS);
    }
    const IO::Location folderLocation (finishProfileFolder);
    IO::Folder folder (folderLocation);
    IO::Folder::EntryType type;
    GSErrCode error = folder.GetType (IO::Name (finishProfileName), &type);
    if (error != NoError || type != IO::Folder::FileEntry)
        return FinishReadError ("fileType", error != NoError ? error : APIERR_BADPARS);
    std::string text;
    error = FinishReadFile (IO::Location (folderLocation, IO::Name (finishProfileName)), text);
    if (error != NoError)
        return FinishReadError ("read", error);
    if (text != finishProfileSnapshot)
        return FinishReadError ("conflict", APIERR_GENERAL);
    rapidjson::Document profile;
    if (!FinishParseJson (text, profile) || !FinishValidProfile (profile))
        return FinishReadError ("schema", APIERR_BADPARS);
    if (std::strcmp (method, "GetFinishState") == 0)
        return FinishProfileState (finishProfileFolder, finishProfileName, profile);

    rapidjson::Value &types = profile["types"];
    if (std::strcmp (method, "UpdateAllFinishZones") == 0) {
        if (!argument.IsEmpty ()) {
            rapidjson::Document request;
            if (!FinishParseJson (argument.ToCStr (0, MaxUSize, CC_UTF8).Get (), request) ||
                !takeProgressId (request) || request.MemberCount () != 0)
                return FinishReadError ("progressId", APIERR_BADPARS);
        }
        return UpdateFinishZoneTypes (types, renames, onProgress);
    }
    if (updateOne) {
        const auto &entry = singleEntry;
        if (!FinishUpdateTypeValid (entry))
            return FinishReadError ("type", APIERR_BADPARS);
        for (const auto &stored : types.GetArray ()) {
            if (FinishPresetString (stored["id"]) != FinishPresetString (entry["id"]))
                continue;
            // Защищаемся от несохранённой формы/смены профиля между Save и Update.
            if (stored != static_cast<const rapidjson::Value &> (entry))
                return FinishReadError ("typeConflict", APIERR_GENERAL);
            rapidjson::Document selected;
            selected.SetArray ();
            rapidjson::Value copy;
            copy.CopyFrom (stored, selected.GetAllocator ());
            selected.PushBack (copy, selected.GetAllocator ());
            return UpdateFinishZoneTypes (selected, renames, onProgress);
        }
        return FinishReadError ("missingType", APIERR_BADPARS);
    }
    GS::UniString response = "{\"success\":true}";
    const bool saveProfile = std::strcmp (method, "SaveFinishProfile") == 0;
    if (saveProfile) {
        rapidjson::Document request;
        if (!FinishParseJson (argument.ToCStr (0, MaxUSize, CC_UTF8).Get (), request) ||
            !FinishHasFields (request, {"types"}) || !request["types"].IsArray ())
            return FinishReadError ("argument", APIERR_BADPARS);
        // Весь список заменяется одной операцией сохранения, без записи зон.
        types.CopyFrom (request["types"], profile.GetAllocator ());
    } else if (std::strcmp (method, "AddFinishType") == 0) {
        GS::Guid guid;
        if ((error = guid.Generate ()) != NoError)
            return FinishReadError ("id", error);
        const GS::UniString newType =
            GS::UniString ("{\"id\":") + FinishJsonString (guid.ToUniString ()) +
            ",\"name\":\"\",\"ceiling\":{\"type\":null,\"plinth\":null,\"heightMm\":null,\"byZoneHeight\":true},"
            "\"aboveCeiling\":{\"type\":null},\"floor\":{\"type\":null,\"plinth\":null},\"walls\":{\"finish\":null},"
            "\"columns\":{\"sameAsWalls\":true,\"finish\":null},\"wallBottom\":{\"finish\":null,\"heightMm\":null}}";
        rapidjson::Document entry;
        if (!FinishParseJson (newType.ToCStr (0, MaxUSize, CC_UTF8).Get (), entry) || !FinishValidType (entry))
            return FinishReadError ("schema", APIERR_BADPARS);
        rapidjson::Value copy;
        copy.CopyFrom (entry, profile.GetAllocator ());
        types.PushBack (copy, profile.GetAllocator ());
        response = GS::UniString ("{\"success\":true,\"type\":") + newType + "}";
    } else if (std::strcmp (method, "SaveFinishType") == 0 || std::strcmp (method, "DeleteFinishType") == 0) {
        rapidjson::Document entry;
        GS::UniString id = argument;
        const bool save = std::strcmp (method, "SaveFinishType") == 0;
        if (save) {
            if (!FinishParseJson (argument.ToCStr (0, MaxUSize, CC_UTF8).Get (), entry))
                return FinishReadError ("argument", APIERR_BADPARS);
            // Счётчик зон — вычисляемое поле UI, в файл пресета он не попадает.
            if (entry.HasMember ("zoneCount"))
                entry.RemoveMember ("zoneCount");
            if (!FinishValidType (entry))
                return FinishReadError ("type", APIERR_BADPARS);
            id = GS::UniString (entry["id"].GetString (), entry["id"].GetStringLength (), CC_UTF8);
        }
        bool found = false;
        for (auto it = types.Begin (); it != types.End (); ++it) {
            const rapidjson::Value &storedId = (*it)["id"];
            if (GS::UniString (storedId.GetString (), storedId.GetStringLength (), CC_UTF8) != id)
                continue;
            if (save)
                it->CopyFrom (entry, profile.GetAllocator ());
            else
                types.Erase (it);
            found = true;
            break;
        }
        if (!found)
            return FinishReadError ("missingType", APIERR_BADPARS);
    } else {
        return FinishReadError ("method", APIERR_BADPARS);
    }
    if (!FinishValidProfile (profile))
        return FinishReadError ("schema", APIERR_BADPARS);
    const std::string replacement = FinishSerializeJson (profile);
    const GS::UniString writeError = FinishWriteProfile (folderLocation, finishProfileName, text, replacement, false);
    if (!writeError.IsEmpty ())
        return writeError;
    finishProfileSnapshot = replacement;
    if (saveProfile)
        return FinishProfileState (finishProfileFolder, finishProfileName, profile);
    return response;
}

void RoomBookDG::RegisterACAPIJavaScriptObject () {
    DG::JSObject *jsACAPI = new DG::JSObject ("ACAPI");

    jsACAPI->AddItem (new DG::JSFunction ("GetFinishProperties", [this] (GS::Ref<DG::JSBase>) -> GS::Ref<DG::JSBase> {
        try {
            if (disableItemsDepth > 0 || modelReadInProgress)
                return new DG::JSValue (FinishReadError ("unavailable", APIERR_GENERAL));
            modelReadInProgress = true;
            GS::OnExit resetReadState ([this] { modelReadInProgress = false; });
            return new DG::JSValue (ReadFinishProperties ());
        } catch (...) {
            return new DG::JSValue (FinishReadError ("exception", APIERR_GENERAL));
        }
    }));

    jsACAPI->AddItem (
        new DG::JSFunction ("GetFinishZoneInventory", [this] (GS::Ref<DG::JSBase>) -> GS::Ref<DG::JSBase> {
            try {
                if (disableItemsDepth > 0 || modelReadInProgress)
                    return new DG::JSValue (FinishReadError ("unavailable", APIERR_GENERAL));
                modelReadInProgress = true;
                GS::OnExit resetState ([this] { modelReadInProgress = false; });
                return new DG::JSValue (ReadFinishZoneInventory ());
            } catch (...) {
                return new DG::JSValue (FinishReadError ("exception", APIERR_GENERAL));
            }
        }));

    jsACAPI->AddItem (new DG::JSFunction ("CheckFinishFavorites", [this] (GS::Ref<DG::JSBase>) -> GS::Ref<DG::JSBase> {
        try {
            if (disableItemsDepth > 0 || modelReadInProgress)
                return new DG::JSValue (FinishReadError ("unavailable", APIERR_GENERAL));
            modelReadInProgress = true;
            GS::OnExit resetReadState ([this] { modelReadInProgress = false; });
            return new DG::JSValue (CheckFinishFavoriteNames ());
        } catch (...) {
            return new DG::JSValue (FinishReadError ("exception", APIERR_GENERAL));
        }
    }));

    // Создание отсутствующих избранных меняет проект: нужен аргумент и защита от реентера.
    jsACAPI->AddItem (
        new DG::JSFunction ("CreateMissingFinishFavorites", [this] (GS::Ref<DG::JSBase> args) -> GS::Ref<DG::JSBase> {
            try {
                if (disableItemsDepth > 0 || modelReadInProgress)
                    return new DG::JSValue (FinishReadError ("unavailable", APIERR_GENERAL));
                const GS::Ref<DG::JSValue> value = GS::DynamicCast<DG::JSValue> (args);
                if (value == nullptr || value->GetType () != DG::JSValue::STRING)
                    return new DG::JSValue (FinishReadError ("argument", APIERR_BADPARS));
                modelReadInProgress = true;
                GS::OnExit resetState ([this] { modelReadInProgress = false; });
                return new DG::JSValue (CreateMissingFinishFavorites (value->GetString ()));
            } catch (...) {
                return new DG::JSValue (FinishReadError ("exception", APIERR_GENERAL));
            }
        }));

    // Запись описаний маркеров: меняет определения пользовательских свойств проекта.
    jsACAPI->AddItem (
        new DG::JSFunction ("ApplyFinishDescriptions", [this] (GS::Ref<DG::JSBase> args) -> GS::Ref<DG::JSBase> {
            try {
                if (disableItemsDepth > 0 || modelReadInProgress)
                    return new DG::JSValue (FinishReadError ("unavailable", APIERR_GENERAL));
                const GS::Ref<DG::JSValue> value = GS::DynamicCast<DG::JSValue> (args);
                if (value == nullptr || value->GetType () != DG::JSValue::STRING)
                    return new DG::JSValue (FinishReadError ("argument", APIERR_BADPARS));
                modelReadInProgress = true;
                GS::OnExit resetState ([this] { modelReadInProgress = false; });
                return new DG::JSValue (ApplyFinishDescriptions (value->GetString ()));
            } catch (...) {
                return new DG::JSValue (FinishReadError ("exception", APIERR_GENERAL));
            }
        }));

    jsACAPI->AddItem (new DG::JSFunction ("GetFinishOptions", [this] (GS::Ref<DG::JSBase>) -> GS::Ref<DG::JSBase> {
        try {
            if (disableItemsDepth > 0 || modelReadInProgress)
                return new DG::JSValue (FinishReadError ("unavailable", APIERR_GENERAL));
            modelReadInProgress = true;
            GS::OnExit resetState ([this] { modelReadInProgress = false; });
            return new DG::JSValue (ReadFinishOptions ());
        } catch (...) {
            return new DG::JSValue (FinishReadError ("exception", APIERR_GENERAL));
        }
    }));

    auto addStorageMethod = [this, jsACAPI] (const char *method, bool hasArgument) {
        jsACAPI->AddItem (
            new DG::JSFunction (method, [this, method, hasArgument] (GS::Ref<DG::JSBase> args) -> GS::Ref<DG::JSBase> {
                try {
                    if (disableItemsDepth > 0 || modelReadInProgress)
                        return new DG::JSValue (FinishReadError ("unavailable", APIERR_GENERAL));
                    GS::UniString argument;
                    const GS::Ref<DG::JSValue> value = GS::DynamicCast<DG::JSValue> (args);
                    const bool optionalProgress = std::strcmp (method, "UpdateAllFinishZones") == 0 &&
                                                  value != nullptr && value->GetType () == DG::JSValue::STRING;
                    if (hasArgument || optionalProgress) {
                        if (value == nullptr || value->GetType () != DG::JSValue::STRING)
                            return new DG::JSValue (FinishReadError ("argument", APIERR_BADPARS));
                        argument = value->GetString ();
                    }
                    modelReadInProgress = true;
                    GS::OnExit resetState ([this] { modelReadInProgress = false; });
                    return new DG::JSValue (HandleFinishStorageRequest (method, argument));
                } catch (...) {
                    return new DG::JSValue (FinishReadError ("exception", APIERR_GENERAL));
                }
            }));
    };
    addStorageMethod ("GetFinishProfiles", true);
    addStorageMethod ("OpenFinishProfile", true);
    addStorageMethod ("GetFinishState", false);
    addStorageMethod ("SaveFinishType", true);
    addStorageMethod ("SaveFinishProfile", true);
    addStorageMethod ("AddFinishType", false);
    addStorageMethod ("DeleteFinishType", true);
    addStorageMethod ("UpdateFinishZones", true);
    addStorageMethod ("UpdateAllFinishZones", false);

    jsObjectRegistered = browser.RegisterAsynchJSObject (jsACAPI);
    if (!jsObjectRegistered)
        DBprnt ("RoomBookDG: browser.RegisterAsynchJSObject failed for object 'ACAPI'");
}

GSErrCode RoomBookDG::RegisterPaletteControlCallBack () {
    return ACAPI_RegisterModelessWindow (GetRoomBookPaletteReferenceId (),
                                         PaletteControlCallBack,
                                         API_PalEnabled_FloorPlan + API_PalEnabled_Section + API_PalEnabled_Elevation +
                                             API_PalEnabled_InteriorElevation + API_PalEnabled_3D +
                                             API_PalEnabled_Detail + API_PalEnabled_Worksheet + API_PalEnabled_Layout +
                                             API_PalEnabled_DocumentFrom3D,
                                         GSGuid2APIGuid (roomBookDGPaletteGuid));
}

GSErrCode RoomBookDG::UnregisterPaletteControlCallBack () {
    return ACAPI_UnregisterModelessWindow (GetRoomBookPaletteReferenceId ());
}

#ifdef ServerMainVers_2800
GSErrCode RoomBookDG::PaletteControlCallBack (Int32, API_PaletteMessageID messageID, GS::IntPtr param) {
#else
GSErrCode __ACENV_CALL RoomBookDG::PaletteControlCallBack (Int32, API_PaletteMessageID messageID, GS::IntPtr param) {
#endif
    switch (messageID) {
    case APIPalMsg_OpenPalette:
        ShowRoomBookFinishPalette ();
        break;
    case APIPalMsg_ClosePalette:
        if (HasInstance ())
            GetInstance ().Hide ();
        break;
    case APIPalMsg_HidePalette_Begin:
        if (HasInstance () && GetInstance ().IsVisible ()) {
            GetInstance ().hiddenByArchicad = true;
            GetInstance ().DG::Palette::Hide ();
        }
        break;
    case APIPalMsg_HidePalette_End:
        if (HasInstance () && GetInstance ().hiddenByArchicad)
            GetInstance ().Show ();
        break;
    case APIPalMsg_DisableItems_Begin:
        ++disableItemsDepth;
        if (HasInstance ())
            GetInstance ().DisableItems ();
        break;
    case APIPalMsg_DisableItems_End:
        if (disableItemsDepth > 0)
            --disableItemsDepth;
        if (disableItemsDepth == 0 && HasInstance ())
            GetInstance ().EnableItems ();
        break;
    case APIPalMsg_IsPaletteVisible:
        if (param != 0)
            *reinterpret_cast<bool *> (param) = HasInstance () && GetInstance ().IsVisible ();
        break;
    default:
        break;
    }
    return NoError;
}

void RoomBookDG::PanelResized (const DG::PanelResizeEvent &ev) {
    BeginMoveResizeItems ();
    browser.Resize (ev.GetHorizontalChange (), ev.GetVerticalChange ());
    EndMoveResizeItems ();
}

void RoomBookDG::PanelCloseRequested (const DG::PanelCloseRequestEvent &, bool *accepted) {
    Hide ();
    *accepted = true;
}
