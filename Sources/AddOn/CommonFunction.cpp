//------------ kuvbur 2022 ------------
#include <APIdefs_Environment.h>
#include <bitset>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <limits>
#include <string>

#include "api_headers/APIEnvir.h"

#include "CommonFunction.hpp"

#include "OnExit.hpp"
#include "Propertycache.hpp"
#include "third_party/qrcodegen.hpp"
#if defined(_MAC)
    #include <xlocale.h>
#endif

// -----------------------------------------------------------------------------
// Общие служебные функции для работы с проектом, этажами, строками, отладкой и QR-кодами.
// Сборка этих утилит позволяет не дублировать базовую логику по всему addon.
// -----------------------------------------------------------------------------

// -----------------------------------------------------------------------------
// Оставляет в массиве только уникальные API_Guid, сохраняя порядок первого появления.
// -----------------------------------------------------------------------------
void GetUnicGuid (GS::Array<API_Guid> &guidArray) {
    if (guidArray.GetSize () < 2)
        return;
    // В словаре запоминаем уже встреченные GUID. При первом попадании элемент сохраняется,
    // а последующие дубликаты отбрасываются без изменения порядка.
    UnicGuid seen = {};
    GS::Array<API_Guid> result = {};
    result.SetCapacity (guidArray.GetSize ());
    for (const auto &guid : guidArray) {
        if (!seen.ContainsKey (guid)) {
            seen.Put (guid, true);
            result.Push (guid);
        }
    }
    // Заменяем исходный массив на новый, без повторов
    guidArray = std::move (result);
}

GS::UniString GetDBName (API_DatabaseInfo &databaseInfo) {
    GS::UniString рname;
    // Определяем строковое имя базы данных по её типу
    switch (databaseInfo.typeID) {
    case (APIWind_FloorPlanID):
        рname = "FloorPlan";
        break;
    case (APIWind_SectionID):
        рname = "Section";
        break; // section window type
    case (APIWind_DetailID):
        рname = "Detail";
        break; // detail window type
    case (APIWind_3DModelID):
        рname = "3DModel";
        break; // 3D model window type
    case (APIWind_LayoutID):
        рname = "Layout";
        break; // layout window type
    case (APIWind_DrawingID):
        рname = "Drawing";
        break; // drawing's database type
    case (APIWind_MyTextID):
        рname = "MyText";
        break; // custom text window type
    case (APIWind_MyDrawID):
        рname = "MyDraw";
        break; // custom draw window type
    case (APIWind_MasterLayoutID):
        рname = "MasterLayout";
        break; // master layout window type
    case (APIWind_ElevationID):
        рname = "Elevation";
        break; // elevation window type
    case (APIWind_InteriorElevationID):
        рname = "InteriorElevation";
        break; // interior elevation window type
    case (APIWind_WorksheetID):
        рname = "Worksheet";
        break; // worksheet window type
    case (APIWind_DocumentFrom3DID):
        рname = "DocumentFrom3D";
        break; // 3D Document window type
    default:
        break;
    }
    // Добавляем к имени пробел и заголовок окна
    рname += SPACESTRING;
    рname += databaseInfo.title;
    return рname;
}

Stories GetStories () {
    Stories stories;
    API_StoryInfo storyInfo = {};
#ifdef ServerMainVers_2700
    GSErrCode err = ACAPI_ProjectSetting_GetStorySettings (&storyInfo);
#else
    GSErrCode err = ACAPI_Environment (APIEnv_GetStorySettingsID, &storyInfo, nullptr);
#endif
    if (err == NoError) {
        const short numberOfStories = storyInfo.lastStory - storyInfo.firstStory + 1;
        // Создаём список этажей, полученный из настроек проекта
        for (short i = 0; i < numberOfStories; ++i) {
            // После верхнего реального этажа SDK возвращает виртуальный уровень для расчёта его высоты.
            const double height = (*storyInfo.data)[i + 1].level - (*storyInfo.data)[i].level;
            short ui_inx = (*storyInfo.data)[i].index;
            if (ui_inx >= 0 && storyInfo.skipNullFloor)
                ui_inx += 1;
            stories.PushNew ((*storyInfo.data)[i].index, ui_inx, (*storyInfo.data)[i].level, height);
        }
        // Освобождаем память, выделенную ArchiCAD для массива storyInfo.data
        BMKillHandle ((GSHandle *)&storyInfo.data);
    }
    return stories;
}

GS::Pair<short, double> GetFloorIndexAndOffset (const double zPos, const Stories &stories) {
    if (stories.IsEmpty ()) {
        return {0, zPos};
    }

    // Проходим по этажам от нижнего к верхнему и выбираем последний этаж,
    // уровень которого не выше заданной координаты Z.
    const Story *storyPtr = &stories[0];
    for (const auto &story : stories) {
        if (story.level > zPos) {
            break;
        }
        storyPtr = &story;
    }
    // Возвращаем индекс этажа и относительное смещение от его уровня.
    return {storyPtr->index, zPos - storyPtr->level};
}

double GetOffsetFromStory (const double zPos, const short floorInd, const Stories &stories) {
    if (stories.IsEmpty ()) {
        return zPos;
    }
    const Story *storyPtr = &stories[0];
    for (const auto &story : stories) {
        if (story.index == floorInd) {
            return zPos - story.level;
        }
        storyPtr = &story;
    }
    return zPos;
}

double GetzPos (const double bottomOffset, const short floorInd, const Stories &stories) {
    if (stories.IsEmpty ()) {
        return 0;
    }
    const Story *storyPtr = &stories[0];
    for (const auto &story : stories) {
        if (story.index == floorInd) {
            return story.level + bottomOffset;
        }
        storyPtr = &story;
    }
    // Если этаж не найден, возвращаем нулевое смещение, чтобы сохранить безопасный fallback.
    return 0;
}

// -----------------------------------------------------------------------------
// Преобразует текст в QR-код заданного уровня коррекции ошибок
// -----------------------------------------------------------------------------
GS::UniString TextToQRCode (const GS::UniString &text, const int error_lvl) {
    GS::UniString qr_txt;
    if (text.IsEmpty ())
        return qr_txt;
    // Определяем уровень коррекции ошибок QR-кода
    qrcodegen::QrCode::Ecc lvl = qrcodegen::QrCode::Ecc::HIGH;
    switch (error_lvl) {
    case 1:
        lvl = qrcodegen::QrCode::Ecc::LOW;
        break;
    case 2:
        lvl = qrcodegen::QrCode::Ecc::MEDIUM;
        break;
    case 3:
        lvl = qrcodegen::QrCode::Ecc::QUARTILE;
        break;
    case 4:
        lvl = qrcodegen::QrCode::Ecc::HIGH;
        break;
    default:
        break;
    }
    const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText (text.ToCStr ().Get (), lvl);
    qr_txt = GS::UniString::Printf ("%d;", qr.getSize ());
    for (int x = 0; x < qr.getSize (); x++) {
        for (int y = 0; y < qr.getSize (); y += 4) {
            // Группируем четыре соседних модуля QR-кода в один nibble и кодируем его
            // в один символ для компактного представления данных.
            std::bitset<4> b1 (0);
            b1.set (0, qr.getModule (x, y));
            b1.set (1, qr.getModule (x, y + 1));
            b1.set (2, qr.getModule (x, y + 2));
            b1.set (3, qr.getModule (x, y + 3));
            int d = b1.to_ulong ();
            if (d < 10) {
                qr_txt.Append (GS::UniString::Printf ("%d", d));
            } else {
                if (d == 10)
                    qr_txt.Append ("A");
                if (d == 11)
                    qr_txt.Append ("B");
                if (d == 12)
                    qr_txt.Append ("C");
                if (d == 13)
                    qr_txt.Append ("D");
                if (d == 14)
                    qr_txt.Append ("E");
                if (d == 15)
                    qr_txt.Append ("F");
            }
        }
        qr_txt.Append ("=");
    }
    // Разделитель '=' отмечает конец строки данных для одной строки QR-кода.
    return qr_txt;
}

// -----------------------------------------------------------------------------
// Преобразует текст в QR-код с автоматическим подбором уровня коррекции ошибок
// -----------------------------------------------------------------------------
GS::UniString TextToQRCode (const GS::UniString &text) {
    if (text.IsEmpty ())
        return "";
    // Пробуем уровни коррекции от самого надёжного к самому лёгкому.
    // Это помогает избежать ошибки, если исходный текст слишком длинный для выбранного уровня.
    for (int level = 4; level >= 1; --level) {
        try {
            return TextToQRCode (text, level);
        } catch (const std::length_error &) {
            continue;
        }
    }
    return "ERROR: data Too long";
}

// -----------------------------------------------------------------------------
// Проверяет, относится ли текущий открытый проект к тестовому файлу.
// -----------------------------------------------------------------------------
bool IsTestProjectOpen () {
    API_ProjectInfo projectInfo = {};
    GSErrCode err = NoError;
#ifdef ServerMainVers_2700
    err = ACAPI_ProjectOperation_Project (&projectInfo);
#else
    err = ACAPI_Environment (APIEnv_ProjectID, &projectInfo);
#endif
    if (err != NoError || projectInfo.untitled || projectInfo.projectName == nullptr) {
        return false;
    }

    return UniStringToLower (*projectInfo.projectName).Contains ("test");
}

// -----------------------------------------------------------------------------
// Выводит числовое значение и дополнительное сообщение в отладочный вывод ArchiCAD.
// Сообщения используются в режиме TESTING и помогают быстро локализовать проблему.
// -----------------------------------------------------------------------------
void DBprnt (double a, GS::UniString reportString) {
#if defined(TESTING)
    reportString.ReplaceAll ("%", "");
    // Форматируем число и выводим отладочный префикс
    GS::UniString msg = GS::UniString::Printf ("%f", a);
    std::string reportString_str;
    if (!reportString.IsEmpty ()) {
        reportString_str = reportString.ToCStr (0, MaxUSize, CC_UTF8).Get ();
    #ifndef ServerMainVers_2300
        DBPrintf (reportString_str.c_str ());
        DBPrintf (" : ");
    #else
        DBPrint (reportString_str.c_str ());
        DBPrint (" : ");
    #endif
    }
    std::string var_str = msg.ToCStr (0, MaxUSize, CC_UTF8).Get ();
    #ifndef ServerMainVers_2300
    DBPrintf ("== SMSTF == ");
    if (!reportString_str.empty ()) {
        DBPrintf (reportString_str.c_str ());
        DBPrintf (" : ");
    }
    DBPrintf (var_str.c_str ());
    DBPrintf ("\n");
    #else
    DBPrint ("== SMSTF == ");
    if (!reportString_str.empty ()) {
        DBPrint (reportString_str.c_str ());
        DBPrint (" : ");
    }
    DBPrint (var_str.c_str ());
    DBPrint ("\n");
    #endif
#else
    UNUSED_VARIABLE (a);
    UNUSED_VARIABLE (reportString);
#endif
}

// -----------------------------------------------------------------------------
// Выводит строковое сообщение и дополнительный отчёт в отладочный вывод ArchiCAD
// -----------------------------------------------------------------------------
void DBprnt (GS::UniString msg, GS::UniString reportString) {
#if defined(TESTING)
    msg.ReplaceAll ("%", "");
    reportString.ReplaceAll ("%", "");
    // Если хоть одно сообщение выглядит как ошибка, добавляем ERROR-префикс
    if (msg.Contains ("err") || msg.Contains ("ERROR") || reportString.Contains ("err") ||
        reportString.Contains ("ERROR")) {
    #ifndef ServerMainVers_2300
        DBPrintf ("== ERROR == ");
    #else
        DBPrint ("== ERROR == ");
    #endif
    #if !defined(PRINTDBG) // если PRINTDBG не задан - печатаем только ошибки
    } else {
        return;
    #endif
    }
    std::string var_str = msg.ToCStr (0, MaxUSize, CC_UTF8).Get ();
    std::string reportString_str;
    if (!reportString.IsEmpty ()) {
        reportString_str = reportString.ToCStr (0, MaxUSize, CC_UTF8).Get ();
    #ifndef ServerMainVers_2300
        DBPrintf (" : ");
        DBPrintf (reportString_str.c_str ());
    #else
        DBPrint (" : ");
        DBPrint (reportString_str.c_str ());
    #endif
    }
    #ifndef ServerMainVers_2300
    DBPrintf ("== SMSTF == ");
    DBPrintf (var_str.c_str ());
    DBPrintf ("\n");
    #else
    DBPrint ("== SMSTF == ");
    DBPrint (var_str.c_str ());
    DBPrint ("\n");
    #endif
#else
    UNUSED_VARIABLE (msg);
    UNUSED_VARIABLE (reportString);
#endif
}

// -----------------------------------------------------------------------------
// Логическая тестовая проверка: выводит результат и может выполнять assert
// -----------------------------------------------------------------------------
void DBtest (bool usl, GS::UniString reportString) {
#if defined(TESTING)
    // Сообщаем результат теста и при необходимости вызываем assert
    if (usl) {
    #if !defined(PRINTDBG) // если PRINTDBG не задан - печатаем только ошибки
        DBprnt (reportString, "ok");
    #endif
    } else {
        DBprnt ("=== ERROR IN TEST ===", reportString);
    }
#else
    UNUSED_VARIABLE (usl);
    UNUSED_VARIABLE (reportString);
#endif
}

// -----------------------------------------------------------------------------
// Тестирует равенство двух строк и выводит результат
// -----------------------------------------------------------------------------
void DBtest (GS::UniString a, GS::UniString b, GS::UniString reportString) {
#if defined(TESTING)
    // Сравниваем строки, выводим результат и при необходимости assert
    GS::UniString out = a + " = " + b;
    if (a.IsEqual (b)) {
        reportString = "test " + reportString + " ok";
    #if !defined(PRINTDBG) // если PRINTDBG не задан - печатаем только ошибки
        DBprnt (out, reportString);
    #endif
    } else {
        out = "=== ERROR IN TEST === " + out;
        DBprnt (out, reportString);
    }
#else
    UNUSED_VARIABLE (a);
    UNUSED_VARIABLE (b);
    UNUSED_VARIABLE (reportString);
#endif
}

// -----------------------------------------------------------------------------
// Сравнивает два числовых значения с учётом точности и выводит результат
// -----------------------------------------------------------------------------
void DBtest (double a, double b, GS::UniString reportString) {
#if defined(TESTING)
    // Сравниваем числа с учётом точности и выводим результат
    GS::UniString out = GS::UniString::Printf ("%f = %f", a, b);
    if (is_equal (a, b)) {
        reportString = "test " + reportString + " ok";
    #if !defined(PRINTDBG) // если PRINTDBG не задан - печатаем только ошибки
        DBprnt (out, reportString);
    #endif
    } else {
        out = "=== ERROR IN TEST === " + out;
        DBprnt (out, reportString);
    }
#else
    UNUSED_VARIABLE (a);
    UNUSED_VARIABLE (b);
    UNUSED_VARIABLE (reportString);
#endif
}

// -----------------------------------------------------------------------------
// Вывод сообщения в отчёт
// -----------------------------------------------------------------------------
void SafeWriteReport (GS::UniString text, bool withDial) {
    // Текст правила может содержать %n: SDK не должен воспринимать его как формат.
    text.ReplaceAll ("%", "");
    ACAPI_WriteReport (text, withDial);
}

void msg_rep (const GS::UniString &modulename,
              const GS::UniString &reportString,
              const GSErrCode &err,
              const API_Guid &elemGuid,
              bool show) {
    // Формируем строковое описание ошибки для репорта
    GS::UniString error_type;
    if (err != NoError) {
        switch (err) {
        case APIERR_GENERAL:
            error_type = "APIERR_GENERAL - General error code";
            break;
        case APIERR_MEMFULL:
            error_type = "APIERR_MEMFULL Insufficient memory.";
            break;
        case APIERR_CANCEL:
            error_type = "APIERR_CANCEL The operation has been canceled by the user, in case of a long process.";
            break;
        case APIERR_BADID:
            error_type = "APIERR_BADID The passed identifier is not a valid one, or valid, but not proper for the "
                         "given operation.";
            break;
        case APIERR_BADINDEX:
            error_type = "APIERR_BADINDEX The passed index is out of range.";
            break;
        case APIERR_BADNAME:
            error_type = "APIERR_BADNAME The passed name is not proper or not found in the existing list.";
            break;
        case APIERR_BADPARS:
            error_type = "APIERR_BADPARS The passed parameters are inconsistent.";
            break;
        case APIERR_BADPOLY:
            error_type = "APIERR_BADPOLY The passed polygon cannot be interpreted.";
            break;
        case APIERR_BADDATABASE:
            error_type = "APIERR_BADDATABASE The command cannot be executed on the current database.";
            break;
        case APIERR_BADWINDOW:
            error_type = "APIERR_BADWINDOW The command cannot be executed while the current window is active.";
            break;
        case APIERR_BADKEYCODE:
            error_type = "APIERR_BADKEYCODE The key code cannot be found in the listing database.";
            break;
        case APIERR_BADPLATFORMSIGN:
            error_type = "APIERR_BADPLATFORMSIGN The passed platform sign is not valid";
            break;
        case APIERR_BADPLANE:
            error_type = "APIERR_BADPLANE The plane equation is incorrect.";
            break;
        case APIERR_BADUSERID:
            error_type = "APIERR_BADUSERID The passed user ID(TeamWork client) is not valid.";
            break;
        case APIERR_BADVALUE:
            error_type = "APIERR_BADVALUE The passed autotext value is not valid";
            break;
        case APIERR_BADELEMENTTYPE:
            error_type = "APIERR_BADELEMENTTYPE The function cannot be applied to the passed element type";
            break;
        case APIERR_IRREGULARPOLY:
            error_type = "APIERR_IRREGULARPOLY The passed polygon or polyline is irregular.See API_RegularizedPoly.";
            break;
        case APIERR_BADEXPRESSION:
            error_type = "The passed expression string is syntactically incorrect.";
            break;
        case -2130313100:
            error_type = "The passed guid is invalid or valid, but not proper for the given operation..";
            break;
        case APIERR_NO3D:
            error_type = "There is no 3D information assigned to the passed element.";
            break;
        case APIERR_NOMORE:
            error_type = "No more database items can be returned.";
            break;
        case APIERR_NOPLAN:
            error_type = "There is no open project.The operation cannot be executed without an open project.";
            break;
        case APIERR_NOLIB:
            error_type =
                "No library was loaded.The operation cannot be executed without a loaded library.Can be returned by "
                "ACAPI_LibPart_Create.";
            break;
        case APIERR_NOLIBSECT:
            error_type = "The requested LibPart section is not found.";
            break;
        case APIERR_NOSEL:
            error_type = "No selection.The operation cannot be executed without any element selected.";
            break;
        case APIERR_NOTEDITABLE:
            error_type = "The referenced element is not editable.";
            break;
        case APIERR_NOTSUBTYPEOF:
            error_type =
                "The specified first library part unique ID does not refer to a subtype of the second unique ID.See "
                "APIAny_CheckLibPartSubtypeOfID.";
            break;
        case APIERR_NOTEQUALMAIN:
            error_type = "The main GUID parts of the specified two library part unique IDs are not equal.See "
                         "APIAny_CompareLibPartUnIdsID.";
            break;
        case APIERR_NOTEQUALREVISION:
            error_type =
                "The main GUID parts of the specified two library part unique IDs are equal but their revision IDs "
                "differ.See APIAny_CompareLibPartUnIdsID.";
            break;
        case APIERR_NOTEAMWORKPROJECT:
            error_type = "There is no open project, or not in Teamwork mode.";
            break;
        case APIERR_NOUSERDATA:
            error_type = "Attempt to get user data assigned to an element, but there isn’t any.";
            break;
        case APIERR_MOREUSER:
            error_type =
                "The user data cannot be assigned to the element, since there is no free storage block avaliable.";
            break;
        case APIERR_LINKEXIST:
            error_type = "The link already exists.";
            break;
        case APIERR_LINKNOTEXIST:
            error_type = "The link doesn’t exist.";
            break;
        case APIERR_WINDEXIST:
            error_type = "The window to be opened already exists.";
            break;
        case APIERR_WINDNOTEXIST:
            error_type = "The referenced window does not exist.";
            break;
        case APIERR_UNDOEMPTY:
            error_type = "No undoable entry has got into the opened undo operation.";
            break;
        case APIERR_REFERENCEEXIST:
            error_type = "The reference already exists.";
            break;
        case APIERR_NAMEALREADYUSED:
            error_type = "The resource must have a unique name but the specified one is already taken.";
            break;
        case APIERR_ATTREXIST:
            error_type = "The attribute already exists.";
            break;
        case APIERR_DELETED:
            error_type = "Reference to a deleted, purged or non - existent database item.";
            break;
        case APIERR_LOCKEDLAY:
            error_type = "The referenced layer is locked.";
            break;
        case APIERR_HIDDENLAY:
            error_type = "The referenced layer is hidden.";
            break;
        case APIERR_INVALFLOOR:
            error_type = "The passed floor index is out of range.";
            break;
        case APIERR_NOTMINE:
            error_type = "The database item is not in the user’s workspace.";
            break;
        case APIERR_NOACCESSRIGHT:
            error_type = "Can’t access / create / modify / delete an item in a teamwork server.";
            break;
#ifndef ServerMainVers_2400
        case APIERR_BADPROPERTYFORELEM:
            error_type = "The property for the passed element or attribute is not available.";
            break;
        case APIERR_BADCLASSIFICATIONFORELEM:
            error_type = "Can’t set the classification for the passed element or attribute.";
            break;
#else
        case APIERR_BADPROPERTY:
            error_type = "The property for the passed element or attribute is not available.";
            break;
        case APIERR_BADCLASSIFICATION:
            error_type = "Can’t set the classification for the passed element or attribute.";
            break;
#endif // AC_22 or AC_23
        case APIERR_MODULNOTINSTALLED:
            error_type = "The referenced add - on is not installed.For more details see the Communication Manager.";
            break;
        case APIERR_MODULCMDMINE:
            error_type = "The target add - on is the caller add - on.For more details see the Communication Manager.";
            break;
        case APIERR_MODULCMDNOTSUPPORTED:
            error_type = "The referenced command is not supported by the target add - on.For more details see the "
                         "Communication Manager.";
            break;
        case APIERR_MODULCMDVERSNOTSUPPORTED:
            error_type =
                "The requested command version is newer than the version of the command that the target add - on "
                "can support.For more details see the Communication Manager.";
            break;
        case APIERR_NOMODULEDATA:
            error_type =
                "No custom data section is saved into the project file identified by the add - on’s unique ID.See "
                "ACAPI_ModulData_Get and ACAPI_ModulData_GetInfo.";
            break;
        case APIERR_PAROVERLAP:
            error_type =
                "Two or more paragraphs are overlapped.The end offset of one is greater than the beginner offset of "
                "the next one.";
            break;
        case APIERR_PARMISSING:
            error_type = "Number of paragraphs – the size of paragraphs handle – is zero.";
            break;
        case APIERR_PAROVERFLOW:
            error_type = "Paragraph end offset is run over the content length.";
            break;
        case APIERR_PARIMPLICIT:
            error_type =
                "The content string contains line end character(CR) at invalid position(inside the paragraph range).";
            break;
        case APIERR_RUNOVERLAP:
            error_type = "Two or more runs are overlapped.The end offset of one is greater than the beginner offset of "
                         "the next one.";
            break;
        case APIERR_RUNMISSING:
            error_type = "Number of runs – the size of run pointer – is zero.";
            break;
        case APIERR_RUNOVERFLOW:
            error_type = "Run end offset is run over the content length.";
            break;
        case APIERR_RUNIMPLICIT:
            error_type = "The beginner offset of one is greater than the end offset of the previous one.";
            break;
        case APIERR_RUNPROTECTED:
            error_type = "Attempted to overwrite a protected text run(not used yet).";
            break;
        case APIERR_EOLOVERLAP:
            error_type = "The EOL array is not a monotonous ascendant sequence.";
            break;
        case APIERR_TABOVERLAP:
            error_type = "The tabulator array is not a monotonous ascendant sequence.";
            break;
        case APIERR_NOTINIT:
            error_type = "The command needs initialization by an other API call.";
            break;
        case APIERR_NESTING:
            error_type = "The API function is not reentrant.Nesting occurred.";
            break;
        case APIERR_NOTSUPPORTED:
            error_type =
                "The command is not supported by the server application.It is not environment dependent.The server "
                "application cannot execute the command generally.";
            break;
        case APIERR_REFUSEDCMD:
            error_type = "The passed identifier is not subject to the operation.";
            break;
        case APIERR_REFUSEDPAR:
            error_type = "The command cannot be executed with the passed parameters.";
            break;
        case APIERR_READONLY:
            error_type = "The specified location is read - only.Can be returned by ACAPI_LibPart_Create.";
            break;
        case APIERR_SERVICEFAILED:
            error_type = "The invoked Teamwork service has failed.";
            break;
        case APIERR_COMMANDFAILED:
            error_type =
                "The invoked undoable command threw an exception.Can be returned by ACAPI_CallUndoableCommand.";
            break;
        case APIERR_NEEDSUNDOSCOPE:
            error_type = "The called command should be encapsulated in a ACAPI_CallUndoableCommand scope.";
            break;
        case APIERR_MISSINGCODE:
            error_type = "The function is not implemented yet.";
            break;
        case APIERR_MISSINGDEF:
            error_type = "The originating library part file is missing.The document name is still filled.";
            break;
        default:
            break;
        }
    }
    if (elemGuid != APINULLGuid) {
        error_type = "GUID element: " + APIGuid2GSGuid (elemGuid).ToUniString () + SPACESTRING + error_type;
        API_Elem_Head elem_head = {};
        elem_head.guid = elemGuid;
        if (ACAPI_Element_GetHeader (&elem_head) == NoError) {
            if (elem_head.hotlinkGuid != APINULLGuid)
                error_type += " IN HOTLINK";
            switch (elem_head.renovationStatus) {
            case API_UndefinedStatus:
                error_type += " Undefined renovation Status";
                break;
            case API_NewStatus:
                error_type += " New renovation Status";
                break;
            case API_DemolishedStatus:
                error_type += " Demolished renovation Status";
                break;
            default:
                break;
            }
            if (elem_head.renovationFilterGuid != APINULLGuid)
                error_type += " IN renovationFilter";
            GS::UniString elemName;
#ifdef ServerMainVers_2700
            if (ACAPI_Element_GetElemTypeName (elem_head.type, elemName) == NoError) {
#else
    #ifdef ServerMainVers_2600
            if (ACAPI_Goodies_GetElemTypeName (elem_head.type, elemName) == NoError) {
    #else
            if (ACAPI_Goodies (APIAny_GetElemTypeNameID, (void *)elem_head.typeID, &elemName) == NoError) {
    #endif
#endif
                error_type = error_type + " type:" + elemName;
            }
            API_Attribute layer = {};
            layer.header.typeID = API_LayerID;
            layer.header.index = elem_head.layer;
            if (ACAPI_Attribute_Get (&layer) == NoError)
                error_type = error_type + " layer:" + layer.header.name;
            GS::UniString infoString;
            GSErrCode err = NoError;
#ifdef ServerMainVers_2700
            if (ACAPI_Element_GetElementInfoString (&elem_head.guid, &infoString) == NoError)
                error_type = error_type + " ID:" + infoString;
#else
            if (ACAPI_Database (APIDb_GetElementInfoStringID, &elem_head.guid, &infoString) == NoError)
                error_type = error_type + " ID:" + infoString;
#endif
        }
    }

    GS::UniString msg = modulename + ": " + reportString;
    if (err != NoError)
        msg = "!! ERROR !!" + msg;
    if (!show)
        msg = msg + SPACESTRING + error_type;
    GS::UniString version = RSGetIndString (ID_ADDON_STRINGS, VersionId, ACAPI_GetOwnResModule ());
#if defined(TESTING)
    version = version + " =TESTING ON= ";
#endif
    msg = version + msg + LINEBRAKE;
    SafeWriteReport (msg, false);
    if (show)
        SafeWriteReport (msg, show);
    if (err != NoError) {
        msg = "== SMSTF ERROR ==" + msg;
    }
#if defined(TESTING)
    DBprnt (msg);
#endif
}

// --------------------------------------------------------------------
// Отмечает заданный пункт активным/неактивным
// --------------------------------------------------------------------
void MenuItemCheckAC (short itemInd, bool checked) {
    API_MenuItemRef itemRef = {};
    GSFlags itemFlags = 0;
    itemRef.menuResID = ID_ADDON_MENU;
    itemRef.itemIndex = itemInd;
#ifdef ServerMainVers_2700
    ACAPI_MenuItem_GetMenuItemFlags (&itemRef, &itemFlags);
#else
    ACAPI_Interface (APIIo_GetMenuItemFlagsID, &itemRef, &itemFlags);
#endif
    if (checked)
        itemFlags |= API_MenuItemChecked;
    else
        itemFlags &= ~API_MenuItemChecked;
#ifdef ServerMainVers_2700
    ACAPI_MenuItem_SetMenuItemFlags (&itemRef, &itemFlags);
#else
    ACAPI_Interface (APIIo_SetMenuItemFlagsID, &itemRef, &itemFlags);
#endif
    return;
}

// -----------------------------------------------------------------------------
// Получить массив Guid выбранных элементов
// Версия без чтения настроек
// -----------------------------------------------------------------------------
GS::Array<API_Guid> GetSelectedElements2 (bool assertIfNoSel /* = true*/, bool onlyEditable /*= true*/) {
    GSErrCode err;
    API_SelectionInfo selectionInfo = {};
    GS::UniString errorString = "Empty";
#ifndef ServerMainVers_2300
    API_Neig **selNeigs;
#else
    GS::Array<API_Neig> selNeigs;
#endif
    err = ACAPI_Selection_Get (&selectionInfo, &selNeigs, onlyEditable);
    BMKillHandle ((GSHandle *)&selectionInfo.marquee.coords);
    if (err == APIERR_NOSEL || selectionInfo.typeID == API_SelEmpty) {
        if (assertIfNoSel) {
            DGAlert (DG_ERROR, "Error", errorString, EMPTYSTRING, "Ok");
        }
    }
    if (err != NoError) {
#ifndef ServerMainVers_2300
        BMKillHandle ((GSHandle *)&selNeigs);
#endif // AC_22
        return GS::Array<API_Guid> ();
    }
    GS::Array<API_Guid> guidArray;
    guidArray.SetCapacity (selNeigs.GetSize ());
#ifndef ServerMainVers_2300
    USize nSel = BMGetHandleSize ((GSHandle)selNeigs) / sizeof (API_Neig);
    for (USize i = 0; i < nSel; i++) {
        guidArray.Push ((*selNeigs)[i].guid);
    }
    BMKillHandle ((GSHandle *)&selNeigs);
#else
    for (const API_Neig &neig : selNeigs) {

        // Получаем список связанных элементов
        guidArray.Push (neig.guid);
    }
#endif // AC_22
    return guidArray;
}

// -----------------------------------------------------------------------------
// Вызов функции для выбранных элементов
//	(функция должна принимать в качетве аргумента API_Guid
// Версия без чтения настроек
// -----------------------------------------------------------------------------
void CallOnSelectedElem2 (void (*function) (const API_Guid &),
                          bool assertIfNoSel /* = true*/,
                          bool onlyEditable /* = true*/,
                          GS::UniString &funcname) {
    GS::Array<API_Guid> guidArray = GetSelectedElements2 (assertIfNoSel, onlyEditable);
    if (!guidArray.IsEmpty ()) {
        long time_start = clock ();
        GS::UniString subtitle ("working...");
        GS::Int32 nPhase = 1;
#ifdef ServerMainVers_2700
        bool showPercent = true;
        Int32 maxval = guidArray.GetSize ();
#endif
        ProcessWindowGuard pwGuard (funcname, nPhase);
        for (UInt32 i = 0; i < guidArray.GetSize (); i++) {
            if (AdvanceProcessPhase (subtitle, nPhase))
                return;
            function (guidArray[i]);
        }
        long time_end = clock ();
        GS::UniString time =
            GS::UniString::Printf (" %.0f ms", (double)(time_end - time_start) * 1000.0 / CLOCKS_PER_SEC);
        GS::UniString intString = GS::UniString::Printf (" %d qty", guidArray.GetSize ());
        msg_rep (funcname + " Selected", intString + time, NoError, APINULLGuid);
    } else if (!assertIfNoSel) {
        function (APINULLGuid);
    }
}

// -----------------------------------------------------------------------------
// Получение типа объекта по его API_Guid
// -----------------------------------------------------------------------------
GSErrCode GetTypeByGUID (const API_Guid &elemGuid, API_ElemTypeID &elementType) {
    GSErrCode err = NoError;
    API_Elem_Head elem_head = {};
    elem_head.guid = elemGuid;
    err = ACAPI_Element_GetHeader (&elem_head);
    if (err != NoError) {
        msg_rep ("GetTypeByGUID", EMPTYSTRING, err, elemGuid);
        return err;
    }
    elementType = GetElemTypeID (elem_head);
    return err;
}

#ifdef ServerMainVers_2600
// -----------------------------------------------------------------------------
// Получение названия типа элемента
// -----------------------------------------------------------------------------
bool GetElementTypeString (API_ElemType elemType, char *elemStr) {
    GS::UniString ustr;
    GSErrCode err = NoError;
    #ifdef ServerMainVers_2700
    err = ACAPI_Element_GetElemTypeName (elemType, ustr);
    #else
    err = ACAPI_Goodies_GetElemTypeName (elemType, ustr);
    #endif
    if (err == NoError) {
        CHTruncate (ustr.ToCStr (), elemStr, ELEMSTR_LEN - 1);
        return true;
    }
    return false;
}
#else
// -----------------------------------------------------------------------------
// Получение названия типа элемента
// -----------------------------------------------------------------------------
bool GetElementTypeString (API_ElemTypeID typeID, char *elemStr) {
    GS::UniString ustr;
    GSErrCode err = ACAPI_Goodies (APIAny_GetElemTypeNameID, (void *)typeID, &ustr);
    if (err == NoError) {
        CHTruncate (ustr.ToCStr (), elemStr, ELEMSTR_LEN - 1);
        return true;
    }
    return false;
}
#endif // !AC_26

// --------------------------------------------------------------------
// Проверяет, что значение уже приведено к нужной точности.
// Используется как защитная проверка перед записью числовых значений.
// --------------------------------------------------------------------
bool check_accuracy (double rval, double tolerance) {
    if (std::isinf (rval) || std::isnan (rval))
        return true;
    if (is_equal (tolerance, 0))
        return true;
    double val = std::fabs (rval * 1000.0);
    if (val < std::numeric_limits<double>::epsilon ())
        return true;
    // Для сравнения переводим значение в тысячные доли и округляем с учётом заданной точности.
    double reciprocal = std::round ((1 / tolerance));              // Коэффицент домножения для заданной точности
    double val_round = std::round (val * reciprocal) / reciprocal; // Приведённое к заданной точности значение
    if (val_round < std::numeric_limits<double>::epsilon () && val > tolerance)
        return false;
    double val_correct1 = std::fabs (val_round - std::round (val_round));
    double val_correct2 = std::fabs (val_round - std::floor (val_round));
    bool bval1 = val_correct1 < tolerance;
    bool bval2 = val_correct2 < tolerance;
    return bval1 && bval2;
}

// --------------------------------------------------------------------
// Сравнение double с учётом допустимой погрешности.
// Нужен для чисел, полученных из ArchiCAD и округлённых в разных местах.
// --------------------------------------------------------------------
bool is_equal (double x, double y) {
    if (x == y)
        return true;
    double absTol = 1e-12;
    double relTol = 1e-9;
    double diff = std::fabs (x - y);
    if (diff <= absTol)
        return true;
    return diff <= relTol * std::max (std::fabs (x), std::fabs (y));
}

// --------------------------------------------------------------------
// Приводит double к Int32 с насыщением на границах диапазона.
// Тип результата не меняется: значение за пределами диапазона Int32 не отбрасывается,
// а заменяется ближайшей границей, о выходе за границы выводится сообщение через msg_rep.
// --------------------------------------------------------------------
Int32 DoubleToInt32 (double value,
                     const GS::UniString &modulename,
                     const GS::UniString &info,
                     const API_Guid &elemGuid) {
    const double max_int = static_cast<double> (std::numeric_limits<Int32>::max ());
    const double min_int = static_cast<double> (std::numeric_limits<Int32>::min ());
    if (std::isnan (value)) {
        msg_rep (modulename, info + " - значение NaN заменено на 0", APIERR_BADVALUE, elemGuid);
        return 0;
    }
    GS::UniString valtext = GS::UniString::Printf ("%g", value);
    if (value > max_int) {
        msg_rep (modulename,
                 info + " - значение " + valtext + " больше максимума Int32, присвоено " +
                     GS::UniString::Printf ("%d", std::numeric_limits<Int32>::max ()),
                 APIERR_BADVALUE,
                 elemGuid);
        return std::numeric_limits<Int32>::max ();
    }
    if (value < min_int) {
        msg_rep (modulename,
                 info + " - значение " + valtext + " меньше минимума Int32, присвоено " +
                     GS::UniString::Printf ("%d", std::numeric_limits<Int32>::min ()),
                 APIERR_BADVALUE,
                 elemGuid);
        return std::numeric_limits<Int32>::min ();
    }
    return static_cast<Int32> (value);
}

// --------------------------------------------------------------------
// То же, что DoubleToInt32, но с округлением вверх дробной части.
// Применяется там, где целое значение используется для округления размера
// вверх, поэтому инкремент выполняется с той же проверкой диапазона.
// --------------------------------------------------------------------
Int32 DoubleToInt32RoundUp (double value,
                            const GS::UniString &modulename,
                            const GS::UniString &info,
                            const API_Guid &elemGuid) {
    Int32 result = DoubleToInt32 (value, modulename, info, elemGuid);
    if (result < value && result < std::numeric_limits<Int32>::max ())
        result += 1;
    return result;
}

// --------------------------------------------------------------------
// Переводит строку в число с поддержкой локали и разделителей, которые могут отличаться
// от привычной точки (например, запятая в европейских форматах).
// --------------------------------------------------------------------
bool UniStringToDouble (const GS::UniString &var, double &x) {
    if (var.IsEmpty ())
        return false;

    GSCharCode chcode = GetCharCode (var);
    auto cStr = var.ToCStr (0, MaxUSize, chcode);
    const char *src = cStr.Get ();
    if (src == nullptr || *src == '\0')
        return false;
    char buf[64];
    size_t dstIdx = 0;
    const size_t maxDst = sizeof (buf) - 1;
    // Считываем символы по одному и нормализуем разделители, чтобы строка корректно
    // обрабатывалась функцией strtod/strtod_l даже при наличии пробелов и неразрывных пробелов.
    while (*src != '\0' && dstIdx < maxDst) {
        char ch = *src;
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            src++;
            continue;
        }
        if (static_cast<unsigned char> (ch) == 0xA0) {
            src++;
            continue;
        }
        if (ch == ',')
            ch = '.';
        buf[dstIdx++] = ch;
        src++;
    }
    buf[dstIdx] = '\0';
    if (dstIdx == 0)
        return false;
    char *endPtr = nullptr;
#if defined(_WIN32)
    static _locale_t cLocale = _create_locale (LC_NUMERIC, "C");
    x = _strtod_l (buf, &endPtr, cLocale);
#elif defined(_MAC)
    static locale_t cLocale = newlocale (LC_NUMERIC_MASK, "C", nullptr);
    x = strtod_l (buf, &endPtr, cLocale);
#else
    x = std::strtod (buf, &endPtr);
#endif
    return (endPtr == buf + dstIdx);
}

// -----------------------------------------------------------------------------
// Округляет число до заданного количества знаков после запятой.
// Используется в логике форматирования свойств и вывода значений в текст.
// -----------------------------------------------------------------------------
double round_nzero (double var, Int32 n_zero) {
    double scale = pow (10, n_zero);
    if (!is_equal (scale, 0)) {
        return round (var * scale) / scale;
    } else {
        return round (var);
    }
}

// --------------------------------------------------------------------
// Округлить целое n вверх до ближайшего целого числа, кратного k
// --------------------------------------------------------------------
Int32 ceil_mod (Int32 n, Int32 k) {
    if (!k)
        return 0;
    if (!n)
        return 0;
    const Int64 step = k < 0 ? -static_cast<Int64> (k) : static_cast<Int64> (k);
    const Int64 remainder = static_cast<Int64> (n) % step;
    const Int64 result = static_cast<Int64> (n) + (remainder > 0 ? step - remainder : -remainder);
    if (result > std::numeric_limits<Int32>::max () || result < std::numeric_limits<Int32>::min ())
        return DoubleToInt32 (static_cast<double> (result), "ceil_mod", "результат округления до кратного");
    return static_cast<Int32> (result);
}

// --------------------------------------------------------------------
// Округлить целое n до ближайшего целого числа, кратного k
// --------------------------------------------------------------------
Int32 ceil_mod_classic (Int32 n, Int32 k) {
    if (!k)
        return 0;
    if (!n)
        return 0;
    double n_real = n / 1.0;
    double k_real = k / 1.0;
    double param_real = round (n_real / k_real) * k;
    return DoubleToInt32 (param_real, "ceil_mod_classic", "результат округления до кратного");
}

// --------------------------------------------------------------------
// Перевод метров, заданных типом double в мм Int32
// --------------------------------------------------------------------
Int32 DoubleM2IntMM (double value) {
    return DoubleToInt32 (std::round (value * 1000.0), "DoubleM2IntMM", "перевод метров в миллиметры");
}

// -----------------------------------------------------------------------------
// Заменяет escape-последовательность \n на реальный перевод строки.
// В режиме clear удаляет её полностью, что нужно для некоторых форматов текста.
// -----------------------------------------------------------------------------
void ReplaceCR (GS::UniString &val, bool clear) {
    GS::UniString p = "\\n";
    if (val.Contains (p)) {
        if (!clear) {
            const UInt32 cnt = val.Count (p);
            for (UInt32 i = 0; i < cnt; i++) {
                UIndex inx = val.FindFirst (p);
                val.SetChar (inx, CharCR);
                // Сдвигаем хвост: удаляем освободившийся '\'
                val.Delete (inx + 1, 1);
            }
        } else {
            val.ReplaceAll (p, EMPTYSTRING);
        }
    }
}

// -----------------------------------------------------------------------------
// Добавляет к строке нужное количество пробелов или табуляций по шаблону вида ~3.
// Это используется для выравнивания текстовых блоков перед записью в свойства.
// -----------------------------------------------------------------------------
void GetNumSymbSpase (GS::UniString &outstring, GS::UniChar symb, char charrepl) {
    // Ищем указание длины строки
    Int32 stringlen = 0;
    GS::UniString part;
    if (outstring.Contains (symb)) {
        part = outstring.GetSubstring (symb, ' ', 0);
        if (!part.IsEmpty () && part.GetLength () < 4)
            try {
                stringlen = std::stoi (part.ToCStr (0, MaxUSize, CC_UTF8).Get ());
            } catch (const std::exception &) {
                stringlen = 0;
            } catch (...) {
                stringlen = 0;
            }
        if (stringlen > 0)
            part = symb + part;
    }
    if (stringlen > 0) {
        Int32 modlen = outstring.GetLength () - part.GetLength () - 1;
        Int32 addspace = stringlen - modlen;
        if (modlen > stringlen) {
            addspace = modlen % stringlen;
        }
        outstring.ReplaceAll (part + ' ', GS::UniString::Printf ("%s", std::string (addspace, charrepl).c_str ()));
    }
}

// -----------------------------------------------------------------------------
// Замена символов \\TAB и др. на юникод
// -----------------------------------------------------------------------------
void ReplaceSymbSpase (GS::UniString &outstring) {
    GetNumSymbSpase (outstring, '~', ' ');
    GetNumSymbSpase (outstring, '@', CharTAB);
#ifndef ServerMainVers_2900
    outstring.ReplaceAll ("\\TAB", reinterpret_cast<const char *> (u8"\u0009"));
    outstring.ReplaceAll ("\\CRLF", reinterpret_cast<const char *> (u8"\u000D\u000A"));
    outstring.ReplaceAll ("\\CR", reinterpret_cast<const char *> (u8"\u000D"));
    outstring.ReplaceAll ("\\LF", reinterpret_cast<const char *> (u8"\u000A"));
    outstring.ReplaceAll ("\\PS", reinterpret_cast<const char *> (u8"\u2029"));
    outstring.ReplaceAll ("\\LS", reinterpret_cast<const char *> (u8"\u2028"));
    outstring.ReplaceAll ("\\NEL", reinterpret_cast<const char *> (u8"\u0085"));
    outstring.ReplaceAll ("\\NL", reinterpret_cast<const char *> (u8"\u2424"));
#endif
}

short GetFontIndex (GS::UniString &fontname) {
    GSErrCode err = NoError;
    short inx = 0;
#ifdef ServerMainVers_2700
    API_FontType font;
    BNZeroMemory (&font, sizeof (API_FontType));
    font.head.index = 0;
    font.head.uniStringNamePtr = &fontname;
    err = ACAPI_Font_SearchFont (font);
    inx = font.head.index;
#else
    API_Attribute attrib = {};
    attrib.header.typeID = API_FontID;
    attrib.header.index = 0;
    attrib.header.uniStringNamePtr = &fontname;
    err = ACAPI_Attribute_Search (&attrib.header);
    inx = attrib.header.index;
#endif
    return inx;
}

// -----------------------------------------------------------------------------
// Вычисляет ширину строки текста для заданного шрифта и размера
// -----------------------------------------------------------------------------
double GetTextWidth (short font, double fontsize, GS::UniString &var) {
    GSErrCode err = NoError;
    double width = 0.0;
    API_TextLinePars tlp = {};
    tlp.drvScaleCorr = false;
    tlp.index = 0;
    tlp.wantsLongestIndex = false;
    tlp.lineUniStr = &var;
    tlp.wFace = APIFace_Plain;
    tlp.wFont = font;
    tlp.wSize = fontsize;
    tlp.wSlant = PI / 2.0;
#ifdef ServerMainVers_2700
    err = ACAPI_Element_GetTextLineLength (&tlp, &width);
#else
    err = ACAPI_Goodies (APIAny_GetTextLineLengthID, &tlp, &width);
#endif
    if (err != NoError || width < 0.001) {
#if defined(TESTING)
        DBprnt ("GetTextWidth err", "zero width text = ~" + var + "~");
#endif
    }
    return width;
}

// -----------------------------------------------------------------------------
// Разбивает длинный текст на несколько строк с учётом ширины контейнера.
// Внутри алгоритма специально заменяются обычные пробелы на неразрывные, чтобы строка
// переносилась по смысловым блокам, а не ломалась внутри слова.
// -----------------------------------------------------------------------------
GS::Array<GS::UniString> DelimTextLine (short font,
                                        double fontsize,
                                        double width,
                                        GS::UniString &var,
                                        GS::UniString &no_break_space,
                                        GS::UniString &narrow_space) {
    GS::Array<GS::UniString> str;
    if (var.IsEmpty ())
        return str;

    double width_in = GetTextWidth (font, fontsize, var);
    if (std::fabs (width_in - width) < 0.01) {
        str.Push (var);
        return str;
    }

    // Обычные пробелы заменяем на неразрывные, чтобы перенос происходил только между словами.
    var.ReplaceAll (SPACESTRING, no_break_space);
    double width_space = GetTextWidth (font, fontsize, narrow_space);

    auto padLineWithSpaces = [&] (GS::UniString &text, double currentWidth) {
        if (width_space > 0.001 && currentWidth < width) {
            Int32 addspace =
                DoubleToInt32 ((width - currentWidth) / width_space, "DelimTextLine", "число пробелов по ширине");
            if (std::fabs (addspace * width_space - width + currentWidth) > 0.01) {
                addspace -= 1;
            }
            for (Int32 j = 0; j < addspace; j++) {
                text.Append (narrow_space);
            }
        }
    };

    if (width_in < width) {
        GS::UniString paddedTxt = var;
        padLineWithSpaces (paddedTxt, width_in);
        str.Push (paddedTxt);
        return str;
    }

    GS::Array<GS::UniString> parts;
    GS::UniString currentPart;

    for (UIndex i = 0; i < var.GetLength (); ++i) {
        GS::UniChar ch = var[i];
        currentPart.Append (ch);

        // Если символ является естественным разделителем, текущий блок завершается на нём.
        // Это помогает не разрывать строку в середине выражения или числа.
        if (ch == ',' || ch == '.' || ch == ')' || ch == ':' || ch == '-' ||
            (!no_break_space.IsEmpty () && ch == no_break_space[0])) {
            parts.Push (currentPart);
            currentPart.Clear ();
        }
    }
    if (!currentPart.IsEmpty ()) {
        parts.Push (currentPart);
    }

    // Сборка строк с контролем ширины
    GS::UniString currentLine;
    double currentLineWidth = 0.0;
    UInt32 npart = parts.GetSize ();

    for (UInt32 i = 0; i < npart; i++) {
        const GS::UniString &part = parts[i];

        GS::UniString testLine = currentLine + part;
        double testWidth = GetTextWidth (font, fontsize, testLine);

        if (testWidth > width && !currentLine.IsEmpty ()) {
            // Перед переносом убираем «висячие» пробелы на конце строки, если они есть,
            // чтобы выравнивание по ширине (narrow_space) считалось корректно
            while (!currentLine.IsEmpty () && currentLine.EndsWith (no_break_space)) {
                currentLine.Delete (currentLine.GetLength () - no_break_space.GetLength (),
                                    no_break_space.GetLength ());
            }
            currentLineWidth = GetTextWidth (font, fontsize, currentLine);

            padLineWithSpaces (currentLine, currentLineWidth);
            str.Push (currentLine);

            // Начинаем новую строку с элемента, который не поместился
            currentLine = part;
            currentLineWidth = GetTextWidth (font, fontsize, currentLine);
        } else {
            currentLine = testLine;
            currentLineWidth = testWidth;
        }

        // Если это самый последний кусочек текста
        if (i == npart - 1) {
            while (!currentLine.IsEmpty () && currentLine.EndsWith (no_break_space)) {
                currentLine.Delete (currentLine.GetLength () - no_break_space.GetLength (),
                                    no_break_space.GetLength ());
            }
            currentLineWidth = GetTextWidth (font, fontsize, currentLine);
            padLineWithSpaces (currentLine, currentLineWidth);
            str.Push (currentLine);
        }
    }
    return str;
}

// -----------------------------------------------------------------------------
// Проверка статуса и получение ID пользователя Teamwork
// -----------------------------------------------------------------------------
GSErrCode IsTeamwork (bool &isteamwork, short &userid) {
    isteamwork = false;
    userid = 0;
    API_ProjectInfo projectInfo = {};
    GSErrCode err = NoError;
#ifdef ServerMainVers_2700
    err = ACAPI_ProjectOperation_Project (&projectInfo);
#else
    err = ACAPI_Environment (APIEnv_ProjectID, &projectInfo);
#endif
    if (err == NoError) {
        isteamwork = projectInfo.teamwork;
        userid = projectInfo.userId;
    }
    return err;
}

// -----------------------------------------------------------------------------
// Вычисляет выражения, заключённые в угловые скобки, например <3+5>.
// Если выражение не удалось вычислить, оно заменяется пустой строкой.
// -----------------------------------------------------------------------------
bool EvalExpression (GS::UniString &unistring_expression) {
    if (unistring_expression.IsEmpty ())
        return false;

    if (!unistring_expression.Contains (CHARFORMULASTART) &&
        !unistring_expression.Contains (CHARFORMULAEND)) // TODO - проверить, нужна ли эта проверка?
        return false;
    // TODO Оценить выигрыш от кэширования результатов вычислений выражений. Если выражения повторяются часто, кэш может
    // ускорить работу. Счётчики попаданий и сбросов: см. #217.
    GS::UniString fullkey = unistring_expression;
    static GS::HashTable<GS::UniString, GS::UniString> exprResultFullCache; // Кэш для строковых результатов
    if (exprResultFullCache.GetSize () > 4096) {
        exprResultFullCache.Clear ();
    }
    if (const GS::UniString *cachedPtr = exprResultFullCache.GetPtr (fullkey)) {
        unistring_expression = *cachedPtr; // Используем кэшированный результат
        return (!unistring_expression.IsEmpty ());
    }

    // В зависимости от локали выбираем, какой десятичный разделитель использовать.
    GS::UniString delim = DOT;
    GS::UniString baddelim = COMMA;
    GS::UniString delim_test = GS::UniString::Printf ("%.3f", 3.1456);
    if (delim_test.Contains (baddelim)) {
#if defined(TESTING)
        DBprnt ("EvalExpression", "delimetr change");
#endif
        baddelim = DOT;
        delim = COMMA;
    }

    const GSCharCode chcode = GetCharCode (unistring_expression);

    UIndex startPos = 0;
    while ((startPos = unistring_expression.FindFirst (CHARFORMULASTART, startPos)) != MaxUSize) {

        UIndex endPos = unistring_expression.FindFirst (CHARFORMULAEND, startPos + 1);
        if (endPos == MaxUSize) {
            break;
        }

        UIndex formulaLength = endPos - startPos - 1;
        GS::UniString part = unistring_expression.GetSubstring (startPos + 1, formulaLength);
        GS::UniString stringformat;
        GS::UniString rezult_txt;
        FormatString fstring;
        if (!part.IsEmpty ()) {
            fstring = FormatStringFunc::GetFormatStringFromFormula (unistring_expression, part, stringformat);
            if (!part.IsEmpty ()) {
                // Конвертируем в std::string для безопасной посимвольной обработки
                std::string expression_string (part.ToCStr (0, MaxUSize, chcode).Get ());
                if (baddelim == COMMA && expression_string.length () > 2) {
                    for (size_t j = 1; j < expression_string.length () - 1; ++j) {
                        if (expression_string[j] == ',') {
                            // Меняем запятую на точку только в том случае, если она действительно
                            // разделяет целую и дробную части числа, а не служит просто символом.
                            if (std::isdigit (static_cast<unsigned char> (expression_string[j - 1])) &&
                                std::isdigit (static_cast<unsigned char> (expression_string[j + 1]))) {
                                expression_string[j] = '.';
                            }
                        }
                    }
                }
                typedef double T;
                typedef exprtk::expression<T> expression_t;
                typedef exprtk::parser<T> parser_t;

                struct ExprResult {
                    bool ok = false;
                    double value = 0.0;
                };

                static GS::HashTable<GS::UniString, ExprResult> exprResultCache;
                if (exprResultCache.GetSize () > 4096) {
                    exprResultCache.Clear (); // защита от неограниченного роста на длинной сессии
                }

                const GS::UniString cacheKey (expression_string.c_str (), chcode);
                ExprResult result;
                if (const ExprResult *cachedPtr = exprResultCache.GetPtr (cacheKey)) {
                    result = *cachedPtr;
                } else {
                    expression_t expression;
                    parser_t parser;
                    result.ok = parser.compile (expression_string, expression);
                    if (result.ok)
                        result.value = expression.value ();
                    result.ok = result.ok && !std::isnan (result.value);
#if defined(TESTING)
                    if (!result.ok) {
                        DBprnt ("ExprTk Compile Error in formula");
                    }
#endif
                    exprResultCache.Put (cacheKey, result);
                }
                if (result.ok) {
                    rezult_txt = FormatStringFunc::NumToString (result.value, fstring);
                }
            }
        }
        // Формируем токен для удаления
        GS::UniString totalToken = CHARFORMULASTART + part + CHARFORMULAEND + stringformat;

        unistring_expression.Delete (startPos, totalToken.GetLength ());
        unistring_expression.Insert (startPos, rezult_txt);

        startPos += rezult_txt.GetLength ();
    }
    exprResultFullCache.Put (fullkey, unistring_expression);
    return (!unistring_expression.IsEmpty ());
}

// -----------------------------------------------------------------------------
// Toggle a checked menu item
// -----------------------------------------------------------------------------
bool MenuInvertItemMark (short menuResID, short itemIndex) {
    API_MenuItemRef itemRef = {};
    GSFlags itemFlags = 0;
    itemRef.menuResID = menuResID;
    itemRef.itemIndex = itemIndex;
#ifdef ServerMainVers_2700
    ACAPI_MenuItem_GetMenuItemFlags (&itemRef, &itemFlags);
#else
    ACAPI_Interface (APIIo_GetMenuItemFlagsID, &itemRef, &itemFlags);
#endif
    if ((itemFlags & API_MenuItemChecked) == 0)
        itemFlags |= API_MenuItemChecked;
    else
        itemFlags &= ~API_MenuItemChecked;
#ifdef ServerMainVers_2700
    ACAPI_MenuItem_SetMenuItemFlags (&itemRef, &itemFlags);
#else
    ACAPI_Interface (APIIo_SetMenuItemFlagsID, &itemRef, &itemFlags);
#endif
    return (bool)((itemFlags & API_MenuItemChecked) != 0);
}

// -----------------------------------------------------------------------------
// Возвращает уникальные вхождения текста
// -----------------------------------------------------------------------------
GS::UniString StringUnic (const GS::UniString &instring, const GS::UniString &delim) {
    if (!instring.Contains (delim))
        return instring;
    GS::Array<GS::UniString> partstring;
    GS::UniString outsting;
    UInt32 n = StringSpltUnic (instring, delim, partstring);
    outsting.SetCapacity (partstring.GetSize ());
    for (UInt32 i = 0; i < n; i++) {
        outsting.Append (partstring[i]);
        if (i < n - 1)
            outsting.Append (delim);
    }
    return outsting;
}

// -----------------------------------------------------------------------------
// Возвращает уникальные вхождения текста
// -----------------------------------------------------------------------------
UInt32 StringSpltUnic (const GS::UniString &instring,
                       const GS::UniString &delim,
                       GS::Array<GS::UniString> &partstring) {
    if (!instring.Contains (delim)) {
        partstring.Push (instring);
        return 1;
    }
    bool findecode = true;
    GSCharCode chcode = GetCharCode (instring, findecode);
    GSCharCode chcode_ = chcode;
    GS::Array<GS::UniString> tpartstring;
    StringSplt (instring, delim, tpartstring, true);
    std::map<std::string, GSCharCode, doj::alphanum_less<std::string>> unic = {};
    for (const auto &part : tpartstring) {
        if (!findecode)
            chcode_ = GetCharCode (part);
        std::string s = part.ToCStr (0, MaxUSize, chcode_).Get ();
        unic[s] = chcode_;
    }
    UInt32 nout = 0;
    for (std::map<std::string, GSCharCode, doj::alphanum_less<std::string>>::iterator k = unic.begin ();
         k != unic.end ();
         ++k) {
        std::string s = k->first;
        chcode_ = k->second;
        GS::UniString unis = GS::UniString (s.c_str (), chcode_);
        partstring.Push (std::move (unis));
        nout = nout + 1;
    }
    return nout;
}

GSCharCode GetCharCode (const std::string &instring) {
    if (ProbeCharCode (instring, CC_Cyrillic))
        return CC_Cyrillic;
    if (ProbeCharCode (instring, CC_Korean))
        return CC_Korean;
    if (ProbeCharCode (instring, CC_Application))
        return CC_Application;
    if (ProbeCharCode (instring, CC_UTF8))
        return CC_UTF8;
    if (ProbeCharCode (instring, CC_UniCode))
        return CC_UniCode;
    if (ProbeCharCode (instring, CC_UTF16))
        return CC_UTF16;
    if (ProbeCharCode (instring, CC_WestEuropean))
        return CC_WestEuropean;
    if (ProbeCharCode (instring, CC_EastEuropean))
        return CC_EastEuropean;
    if (ProbeCharCode (instring, CC_Greek))
        return CC_Greek;
    if (ProbeCharCode (instring, CC_Turkish))
        return CC_Turkish;
    if (ProbeCharCode (instring, CC_Hebrew))
        return CC_Hebrew;
    if (ProbeCharCode (instring, CC_Arabic))
        return CC_Arabic;
    if (ProbeCharCode (instring, CC_Thai))
        return CC_Thai;
    if (ProbeCharCode (instring, CC_Japanese))
        return CC_Japanese;
    if (ProbeCharCode (instring, CC_TradChinese))
        return CC_TradChinese;
    if (ProbeCharCode (instring, CC_SimpChinese))
        return CC_SimpChinese;
    if (ProbeCharCode (instring, CC_Symbol))
        return CC_Symbol;
    return CC_Cyrillic;
}

GSCharCode GetCharCode (const GS::UniString &instring) {
    bool findecode = true;
    return GetCharCode (instring, findecode);
}

GSCharCode GetCharCode (const GS::UniString &instring, bool &findecode) {
    // Вход уже декодирован в UTF-16, поэтому искать «однобайтовую кодировку,
    // в которой строка случайно выглядит правильной» бессмысленно: жёсткий
    // порядок проб отдавал не-ASCII строки в CC_Korean (второй по списку) —
    // кириллица в CP949 представима. Такая строка — уже Unicode, и кодировать
    // её надо в UTF-8. CC_System неприменим: проект создаётся на машинах с
    // разными кодовыми страницами, ради чего механизм проверки и появился.
    findecode = true;
    return CC_UTF8;
}

bool ProbeCharCode (const std::string &instring, GSCharCode chcode) {
    GS::UniString unis = GS::UniString (instring.c_str (), chcode);
    std::string s = unis.ToCStr (0, MaxUSize, chcode).Get ();
    bool b = (instring == s);
    return b;
}

bool ProbeCharCode (const GS::UniString &instring, GSCharCode chcode) {
    std::string s = instring.ToCStr (0, MaxUSize, chcode).Get ();
    GS::UniString unis = GS::UniString (s.c_str (), chcode);
    bool b = unis.IsEqual (instring);
    return b;
}

// -----------------------------------------------------------------------------
// Делит строку по разделителю, возвращает кол-во частей
// -----------------------------------------------------------------------------
UInt32 StringSplt (const GS::UniString &instring,
                   const GS::UniString &delim,
                   GS::Array<GS::UniString> &partstring,
                   bool filter_empty,
                   GS::Array<GS::UniString> *scratch_parts) {
    // Если внешний буфер передан — используем его, если нет — создаем локальный
    GS::Array<GS::UniString> local_scratch;
    if (scratch_parts != nullptr) {
        scratch_parts->Clear ();
    }
    GS::Array<GS::UniString> &working_scratch = (scratch_parts != nullptr) ? *scratch_parts : local_scratch;
    instring.Split (delim, &working_scratch);
    UInt32 n = 0;
    if (working_scratch.GetSize () > 1)
        partstring.SetCapacity (partstring.GetSize () + working_scratch.GetSize ());
    for (GS::UniString &part : working_scratch) {
        part.Trim ();
        part.Trim ('\r');
        part.Trim ('\n');
        if (!filter_empty || !part.IsEmpty ()) {
            partstring.Push (std::move (part));
            n += 1;
        }
    }
    return n;
}

// -----------------------------------------------------------------------------
// Делит строку по разделителю, возвращает кол-во частей
// Записывает в массив только части, содержащие строку filter
// -----------------------------------------------------------------------------
UInt32 StringSpltFilter (const GS::UniString &instring,
                         const GS::UniString &delim,
                         GS::Array<GS::UniString> &partstring,
                         const GS::UniString &filter,
                         GS::Array<GS::UniString> *scratch_parts) {
    GS::Array<GS::UniString> local_scratch;
    if (scratch_parts != nullptr) {
        scratch_parts->Clear ();
    }
    GS::Array<GS::UniString> &working_scratch = (scratch_parts != nullptr) ? *scratch_parts : local_scratch;
    instring.Split (delim, &working_scratch);
    UInt32 n = 0;
    if (working_scratch.GetSize () > 1)
        partstring.SetCapacity (partstring.GetSize () + working_scratch.GetSize ());
    for (GS::UniString &part : working_scratch) {
        part.Trim ();
        part.Trim ('\r');
        part.Trim ('\n');
        if (!part.IsEmpty () && part.Contains (filter)) {
            partstring.Push (std::move (part));
            n += 1;
        }
    }
    return n;
}

// -----------------------------------------------------------------------------
// Возвращает elemType и elemGuid для корректного чтение параметров элементов навесной стены
// -----------------------------------------------------------------------------
void GetGDLParametersHead (const API_Element &element,
                           const API_Elem_Head &elem_head,
                           API_ElemTypeID &elemType,
                           API_Guid &elemGuid) {
    API_ElemTypeID elemtype_ = GetElemTypeID (elem_head);
    switch (elemtype_) {
    case API_CurtainWallPanelID:
        elemGuid = element.cwPanel.symbolID;
        elemType = API_ObjectID;
        break;
    case API_CurtainWallJunctionID:
        elemGuid = element.cwJunction.symbolID;
        elemType = API_ObjectID;
        break;
    case API_CurtainWallAccessoryID:
        elemGuid = element.cwAccessory.symbolID;
        elemType = API_ObjectID;
        break;
    default:
        UNUSED_VARIABLE (element);
        elemGuid = elem_head.guid;
        elemType = elemtype_;
        break;
    }
    return;
}

// --------------------------------------------------------------------
// Получение списка GUID панелей, рам и аксессуаров навесной стены
// --------------------------------------------------------------------
GSErrCode GetRElementsForCWall (const API_Guid &cwGuid, GS::Array<API_Guid> &elementsSymbolGuids) {
    API_Element element = {};
    element.header.guid = cwGuid;
    GSErrCode err = ACAPI_Element_Get (&element);
    if (err != NoError || !element.header.hasMemo) {
        return err;
    }
    API_ElementMemo memo = {};
    const GS::OnExit memoGuard ([&memo] () { ACAPI_DisposeElemMemoHdls (&memo); });
    UInt64 mask =
        APIMemoMask_CWallFrames | APIMemoMask_CWallPanels | APIMemoMask_CWallJunctions | APIMemoMask_CWallAccessories;
    err = ACAPI_Element_GetMemo (cwGuid, &memo, mask);
    if (err != NoError) {
        return err;
    }
    bool isDegenerate = false;
    const GSSize nPanels = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.cWallPanels)) / sizeof (API_CWPanelType);
    if (nPanels > 0) {
        for (Int32 idx = 0; idx < nPanels; ++idx) {
#ifdef ServerMainVers_2700
            err = ACAPI_CurtainWall_IsCWPanelDegenerate (&memo.cWallPanels[idx].head.guid, &isDegenerate);
#else
            err =
                ACAPI_Database (APIDb_IsCWPanelDegenerateID, (void *)(&memo.cWallPanels[idx].head.guid), &isDegenerate);
#endif
            if (err == NoError && !isDegenerate && memo.cWallPanels[idx].hasSymbol && !memo.cWallPanels[idx].hidden) {
                elementsSymbolGuids.Push (std::move (memo.cWallPanels[idx].head.guid));
            }
        }
    }
    const GSSize nWallFrames = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.cWallFrames)) / sizeof (API_CWFrameType);
    if (nWallFrames > 0) {
        for (Int32 idx = 0; idx < nWallFrames; ++idx) {
            if (memo.cWallFrames[idx].hasSymbol && !memo.cWallFrames[idx].deleteFlag &&
                memo.cWallFrames[idx].objectType != APICWFrObjectType_Invisible) {
                elementsSymbolGuids.Push (std::move (memo.cWallFrames[idx].head.guid));
            }
        }
    }
    const GSSize nWallJunctions =
        BMGetPtrSize (reinterpret_cast<GSPtr> (memo.cWallJunctions)) / sizeof (API_CWJunctionType);
    if (nWallJunctions > 0) {
        for (Int32 idx = 0; idx < nWallJunctions; ++idx) {
            if (memo.cWallJunctions[idx].hasSymbol) {
                elementsSymbolGuids.Push (std::move (memo.cWallJunctions[idx].head.guid));
            }
        }
    }
    const GSSize nWallAccessories =
        BMGetPtrSize (reinterpret_cast<GSPtr> (memo.cWallAccessories)) / sizeof (API_CWAccessoryType);
    if (nWallAccessories > 0) {
        for (Int32 idx = 0; idx < nWallAccessories; ++idx) {
            if (memo.cWallAccessories[idx].hasSymbol) {
                elementsSymbolGuids.Push (std::move (memo.cWallAccessories[idx].head.guid));
            }
        }
    }
    return err;
}

// --------------------------------------------------------------------
// Получение списка GUID элементов ограждения
// --------------------------------------------------------------------
GSErrCode GetRElementsForRailing (const API_Guid &elemGuid, GS::Array<API_Guid> &elementsGuids) {
    API_Element element = {};
    element.header.guid = elemGuid;
    GSErrCode err = ACAPI_Element_Get (&element);
    if (err != NoError) {
        return err;
    }
    API_ElementMemo memo = {};
    const GS::OnExit memoGuard ([&memo] () { ACAPI_DisposeElemMemoHdls (&memo); });
    UInt64 mask = APIMemoMask_RailingNode | APIMemoMask_RailingSegment | APIMemoMask_RailingPost |
                  APIMemoMask_RailingInnerPost | APIMemoMask_RailingRail | APIMemoMask_RailingHandrail |
                  APIMemoMask_RailingToprail | APIMemoMask_RailingPanel | APIMemoMask_RailingBaluster |
                  APIMemoMask_RailingPattern | APIMemoMask_RailingBalusterSet | APIMemoMask_RailingRailEnd |
                  APIMemoMask_RailingHandrailEnd | APIMemoMask_RailingToprailEnd | APIMemoMask_RailingRailConnection |
                  APIMemoMask_RailingHandrailConnection | APIMemoMask_RailingToprailConnection;
    err = ACAPI_Element_GetMemo (elemGuid, &memo, mask);
    if (err != NoError) {
        return err;
    }
    GSSize n = 0;
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingRailConnections)) / sizeof (API_RailingRailConnectionType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            elementsGuids.Push (std::move (memo.railingRailConnections[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingHandrailConnections)) /
        sizeof (API_RailingRailConnectionType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            elementsGuids.Push (std::move (memo.railingHandrailConnections[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingToprailConnections)) /
        sizeof (API_RailingRailConnectionType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            elementsGuids.Push (std::move (memo.railingToprailConnections[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingRailEnds)) / sizeof (API_RailingRailEndType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            elementsGuids.Push (std::move (memo.railingRailEnds[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingHandrailEnds)) / sizeof (API_RailingRailEndType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            elementsGuids.Push (std::move (memo.railingHandrailEnds[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingToprailEnds)) / sizeof (API_RailingRailEndType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            elementsGuids.Push (std::move (memo.railingToprailEnds[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingPosts)) / sizeof (API_RailingPostType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            elementsGuids.Push (std::move (memo.railingPosts[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingRails)) / sizeof (API_RailingRailType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            if (memo.railingRails[idx].visible)
                elementsGuids.Push (std::move (memo.railingRails[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingToprails)) / sizeof (API_RailingToprailType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            if (memo.railingToprails[idx].visible)
                elementsGuids.Push (std::move (memo.railingToprails[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingHandrails)) / sizeof (API_RailingHandrailType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            if (memo.railingHandrails[idx].visible)
                elementsGuids.Push (std::move (memo.railingHandrails[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingInnerPosts)) / sizeof (API_RailingInnerPostType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            elementsGuids.Push (std::move (memo.railingInnerPosts[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingBalusters)) / sizeof (API_RailingBalusterType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            elementsGuids.Push (std::move (memo.railingBalusters[idx].head.guid));
        }
    }
    n = BMGetPtrSize (reinterpret_cast<GSPtr> (memo.railingPanels)) / sizeof (API_RailingPanelType);
    if (n > 0) {
        for (Int32 idx = 0; idx < n; ++idx) {
            if (memo.railingPanels[idx].visible)
                elementsGuids.Push (std::move (memo.railingPanels[idx].head.guid));
        }
    }
    return err;
}

// --------------------------------------------------------------------
// Возвращает координаты заданной точки после трансформации матрицей
// --------------------------------------------------------------------
API_Coord3D GetWordCoord3DTM (const API_Coord3D vtx, const API_Tranmat &tm) {
    API_Coord3D trCoord = {}; // world coordinates
    trCoord.x = tm.tmx[0] * vtx.x + tm.tmx[1] * vtx.y + tm.tmx[2] * vtx.z + tm.tmx[3];
    trCoord.y = tm.tmx[4] * vtx.x + tm.tmx[5] * vtx.y + tm.tmx[6] * vtx.z + tm.tmx[7];
    trCoord.z = tm.tmx[8] * vtx.x + tm.tmx[9] * vtx.y + tm.tmx[10] * vtx.z + tm.tmx[11];
    return trCoord;
}

Point2D GetWordPoint2DTM (const Point2D vtx, const API_Tranmat &tm) {
    API_Coord3D c = GetWordCoord3DTM ({vtx.x, vtx.y, 0}, tm);
    return {c.x, c.y};
}

// -----------------------------------------------------------------------------
// Просит пользователя указать точку и возвращает координаты
// -----------------------------------------------------------------------------

bool ClickAPoint (const char *prompt, Point2D *c) {
    API_GetPointType pointInfo = {};
    GSErrCode err;
    CHTruncate (prompt, pointInfo.prompt, sizeof (pointInfo.prompt));
    pointInfo.changeFilter = false;
    pointInfo.changePlane = false;
#ifdef ServerMainVers_2700
    err = ACAPI_UserInput_GetPoint (&pointInfo);
#else
    err = ACAPI_Interface (APIIo_GetPointID, &pointInfo, nullptr);
#endif
    if (err != NoError) {
        return false;
    }
    c->x = pointInfo.pos.x;
    c->y = pointInfo.pos.y;
    return true;
} // ClickAPoint

#ifdef ServerMainVers_2600
// -----------------------------------------------------------------------------
// Convert the NeigID to element type
// -----------------------------------------------------------------------------
API_ElemType Neig_To_ElemID (API_NeigID neigID) {
    API_ElemType type;
    GSErrCode err;
    #ifndef ServerMainVers_2700
    err = ACAPI_Goodies_NeigIDToElemType (neigID, type);
    #else
    err = ACAPI_Element_NeigIDToElemType (neigID, type);
    #endif
    if (err != NoError)
        type = API_ZombieElemID;

    return type;
}
#else
// -----------------------------------------------------------------------------
// Convert the NeigID to element type
// -----------------------------------------------------------------------------
API_ElemTypeID Neig_To_ElemID (API_NeigID neigID) {
    API_ElemTypeID typeID;
    GSErrCode err;
    err = ACAPI_Goodies (APIAny_NeigIDToElemTypeID, &neigID, &typeID);
    if (err != NoError)
        typeID = API_ZombieElemID;
    return typeID;
}
#endif

// -----------------------------------------------------------------------------
// Convert the element header to a neig
// -----------------------------------------------------------------------------
bool ElemHead_To_Neig (API_Neig *neig, const API_Elem_Head *elemHead) {
    API_ElemTypeID typeID = API_ZombieElemID;
#ifdef ServerMainVers_2600
    *neig = {};
    neig->guid = elemHead->guid;
    API_ElemType type = elemHead->type;
    typeID = type.typeID;
    if (type == API_ZombieElemID && neig->guid != APINULLGuid) {
        API_Elem_Head elemHeadCopy = {};
        elemHeadCopy.guid = elemHead->guid;
        ACAPI_Element_GetHeader (&elemHeadCopy);
        typeID = elemHeadCopy.type.typeID;
    }
#else
    BNZeroMemory (neig, sizeof (API_Neig));
    API_Elem_Head head = *elemHead;
    neig->guid = elemHead->guid;
    typeID = head.typeID;
    if (head.typeID == API_ZombieElemID && neig->guid != APINULLGuid) {
        BNZeroMemory (&head, sizeof (API_Elem_Head));
        head.guid = neig->guid;
        ACAPI_Element_GetHeader (&head);
        typeID = head.typeID;
    }
#endif
    switch (typeID) {
    case API_WallID:
        neig->neigID = APINeig_Wall;
        neig->inIndex = 1;
        break;
    case API_ColumnID:
        neig->neigID = APINeig_Colu;
        neig->inIndex = 0;
        break;
    case API_BeamID:
        neig->neigID = APINeig_Beam;
        neig->inIndex = 1;
        break;
    case API_WindowID:
        neig->neigID = APINeig_WindHole;
        neig->inIndex = 0;
        break;
    case API_DoorID:
        neig->neigID = APINeig_DoorHole;
        neig->inIndex = 0;
        break;
    case API_ObjectID:
        neig->neigID = APINeig_Symb;
        neig->inIndex = 1;
        break;
    case API_LampID:
        neig->neigID = APINeig_Light;
        neig->inIndex = 1;
        break;
    case API_SlabID:
        neig->neigID = APINeig_Ceil;
        neig->inIndex = 1;
        break;
    case API_RoofID:
        neig->neigID = APINeig_Roof;
        neig->inIndex = 1;
        break;
    case API_MeshID:
        neig->neigID = APINeig_Mesh;
        neig->inIndex = 1;
        break;

    case API_DimensionID:
        neig->neigID = APINeig_DimOn;
        neig->inIndex = 1;
        break;
    case API_RadialDimensionID:
        neig->neigID = APINeig_RadDim;
        neig->inIndex = 1;
        break;
    case API_LevelDimensionID:
        neig->neigID = APINeig_LevDim;
        neig->inIndex = 1;
        break;
    case API_AngleDimensionID:
        neig->neigID = APINeig_AngDimOn;
        neig->inIndex = 1;
        break;

    case API_TextID:
        neig->neigID = APINeig_Word;
        neig->inIndex = 1;
        break;
    case API_LabelID:
        neig->neigID = APINeig_Label;
        neig->inIndex = 1;
        break;
    case API_ZoneID:
        neig->neigID = APINeig_Room;
        neig->inIndex = 1;
        break;

    case API_HatchID:
        neig->neigID = APINeig_Hatch;
        neig->inIndex = 1;
        break;
    case API_LineID:
        neig->neigID = APINeig_Line;
        neig->inIndex = 1;
        break;
    case API_PolyLineID:
        neig->neigID = APINeig_PolyLine;
        neig->inIndex = 1;
        break;
    case API_ArcID:
        neig->neigID = APINeig_Arc;
        neig->inIndex = 1;
        break;
    case API_CircleID:
        neig->neigID = APINeig_Circ;
        neig->inIndex = 1;
        break;
    case API_SplineID:
        neig->neigID = APINeig_Spline;
        neig->inIndex = 1;
        break;
    case API_HotspotID:
        neig->neigID = APINeig_Hot;
        neig->inIndex = 1;
        break;

    case API_CutPlaneID:
        neig->neigID = APINeig_CutPlane;
        neig->inIndex = 1;
        break;
    case API_ElevationID:
        neig->neigID = APINeig_Elevation;
        neig->inIndex = 1;
        break;
    case API_InteriorElevationID:
        neig->neigID = APINeig_InteriorElevation;
        neig->inIndex = 1;
        break;
    case API_CameraID:
        neig->neigID = APINeig_Camera;
        neig->inIndex = 1;
        break;
    case API_CamSetID:
        return false;

    case API_PictureID:
        neig->neigID = APINeig_PictObj;
        neig->inIndex = 1;
        break;
    case API_DetailID:
        neig->neigID = APINeig_Detail;
        neig->inIndex = 1;
        break;
    case API_WorksheetID:
        neig->neigID = APINeig_Worksheet;
        neig->inIndex = 1;
        break;

    case API_SectElemID:
        neig->neigID = APINeig_VirtSy;
        neig->inIndex = 1;
        break;
    case API_DrawingID:
        neig->neigID = APINeig_DrawingCenter;
        neig->inIndex = 1;
        break;

    case API_CurtainWallID:
        neig->neigID = APINeig_CurtainWall;
        neig->inIndex = 1;
        break;
    case API_CurtainWallSegmentID:
        neig->neigID = APINeig_CWSegment;
        neig->inIndex = 1;
        break;
    case API_CurtainWallFrameID:
        neig->neigID = APINeig_CWFrame;
        neig->inIndex = 1;
        break;
    case API_CurtainWallPanelID:
        neig->neigID = APINeig_CWPanel;
        neig->inIndex = 1;
        break;
    case API_CurtainWallJunctionID:
        neig->neigID = APINeig_CWJunction;
        neig->inIndex = 1;
        break;
    case API_CurtainWallAccessoryID:
        neig->neigID = APINeig_CWAccessory;
        neig->inIndex = 1;
        break;
    case API_ShellID:
        neig->neigID = APINeig_Shell;
        neig->inIndex = 1;
        break;
    case API_SkylightID:
        neig->neigID = APINeig_SkylightHole;
        neig->inIndex = 0;
        break;
    case API_MorphID:
        neig->neigID = APINeig_Morph;
        neig->inIndex = 1;
        break;
    case API_ChangeMarkerID:
        neig->neigID = APINeig_ChangeMarker;
        neig->inIndex = 1;
        break;

    case API_GroupID:
    case API_HotlinkID:
    default:
        return false;
    }

    return true;
} // ElemHead_To_Neig

// -----------------------------------------------------------------------------
// Ask the user to click an element
// 'needTypeID' specifies the requested element type
//	- API_ZombieElemID: all types pass
//	- API_XXXID: 		only this type will pass
// Return:
//	true:	the user clicked the correct element
//	false:	the input is canceled or wrong type of element was clicked
// -----------------------------------------------------------------------------
#ifdef ServerMainVers_2600
bool ClickAnElem (const char *prompt,
                  const API_ElemType &needType,
                  API_Neig *neig /*= nullptr*/,
                  API_ElemType *type /*= nullptr*/,
                  API_Guid *guid /*= nullptr*/,
                  API_Coord3D *c /*= nullptr*/,
                  bool ignorePartialSelection /*= true*/) {
    API_GetPointType pointInfo = {};
    API_ElemType clickedType;
    GSErrCode err;

    CHTruncate (prompt, pointInfo.prompt, sizeof (pointInfo.prompt));
    pointInfo.changeFilter = false;
    pointInfo.changePlane = false;
    #ifdef ServerMainVers_2700
    err = ACAPI_UserInput_GetPoint (&pointInfo);
    #else
    err = ACAPI_Interface (APIIo_GetPointID, &pointInfo, nullptr);
    #endif
    if (err != NoError) {
        return false;
    }

    if (pointInfo.neig.neigID == APINeig_None) { // try to find polygonal element clicked inside the polygon area
        API_Elem_Head elemHead = {};
        API_ElemSearchPars pars = {};
        pars.type = needType;
        pars.loc.x = pointInfo.pos.x;
        pars.loc.y = pointInfo.pos.y;
        pars.z = 1.00E6;
        pars.filterBits = APIFilt_OnVisLayer | APIFilt_OnActFloor;
    #ifdef ServerMainVers_2700
        err = ACAPI_Element_SearchElementByCoord (&pars, &elemHead.guid);
    #else
        err = ACAPI_Goodies (APIAny_SearchElementByCoordID, &pars, &elemHead.guid);
    #endif
        if (err == NoError) {
            elemHead.type = pars.type;
            ElemHead_To_Neig (&pointInfo.neig, &elemHead);
        }
    }

    if (pointInfo.neig.elemPartType != APINeigElemPart_None && ignorePartialSelection) {
        pointInfo.neig.elemPartType = APINeigElemPart_None;
        pointInfo.neig.elemPartIndex = 0;
    }

    clickedType = Neig_To_ElemID (pointInfo.neig.neigID);

    if (neig != nullptr)
        *neig = pointInfo.neig;
    if (type != nullptr)
        *type = clickedType;
    if (guid != nullptr)
        *guid = pointInfo.neig.guid;
    if (c != nullptr)
        *c = pointInfo.pos;

    if (clickedType == API_ZombieElemID)
        return false;

    bool good = (needType == API_ZombieElemID || needType == clickedType);

    if (!good && clickedType == API_SectElemID) {
        API_Element element = {};
        element.header.guid = pointInfo.neig.guid;
        if (ACAPI_Element_Get (&element) == NoError)
            good = (needType == element.sectElem.parentType);
    }

    return good;
} // ClickAnElem
#else
bool ClickAnElem (const char *prompt,
                  API_ElemTypeID needTypeID,
                  API_Neig *neig /*= nullptr*/,
                  API_ElemTypeID *typeID /*= nullptr*/,
                  API_Guid *guid /*= nullptr*/,
                  API_Coord3D *c /*= nullptr*/,
                  bool ignorePartialSelection /*= true*/) {
    API_GetPointType pointInfo = {};
    API_ElemTypeID clickedID;
    GSErrCode err;

    CHTruncate (prompt, pointInfo.prompt, sizeof (pointInfo.prompt));
    pointInfo.changeFilter = false;
    pointInfo.changePlane = false;
    err = ACAPI_Interface (APIIo_GetPointID, &pointInfo, nullptr);
    if (err != NoError) {
        if (err != APIERR_CANCEL)
            return false;
    }

    if (pointInfo.neig.neigID == APINeig_None) { // try to find polygonal element clicked inside the polygon area
        API_Elem_Head elemHead = {};
        API_ElemSearchPars pars = {};
        pars.typeID = needTypeID;
        pars.loc.x = pointInfo.pos.x;
        pars.loc.y = pointInfo.pos.y;
        // pars.z = 1.00E6;
        // pars.filterBits = APIFilt_OnVisLayer | APIFilt_OnActFloor;
        // err = ACAPI_Goodies (APIAny_SearchElementByCoordID, &pars, &elemHead.guid);
        if (err == NoError) {
            elemHead.typeID = pars.typeID;
            ElemHead_To_Neig (&pointInfo.neig, &elemHead);
        }
    }

    if (pointInfo.neig.elemPartType != APINeigElemPart_None && ignorePartialSelection) {
        pointInfo.neig.elemPartType = APINeigElemPart_None;
        pointInfo.neig.elemPartIndex = 0;
    }

    clickedID = Neig_To_ElemID (pointInfo.neig.neigID);

    if (neig != nullptr)
        *neig = pointInfo.neig;
    if (typeID != nullptr)
        *typeID = clickedID;
    if (guid != nullptr)
        *guid = pointInfo.neig.guid;
    if (c != nullptr)
        *c = pointInfo.pos;

    if (clickedID == API_ZombieElemID)
        return false;

    bool good = (needTypeID == API_ZombieElemID || needTypeID == clickedID);

    if (!good && clickedID == API_SectElemID) {
        API_Element element = {};
        element.header.guid = pointInfo.neig.guid;
        if (ACAPI_Element_Get (&element) == NoError)
            good = (needTypeID == element.sectElem.parentID);
    }

    return good;
} // ClickAnElem
#endif

// -----------------------------------------------------------------------------
// Конструирует Geometry::Polygon2D из данных API_ElementMemo
// -----------------------------------------------------------------------------
GSErrCode ConstructPolygon2DFromElementMemo (const API_ElementMemo &memo, Geometry::Polygon2D &poly) {
    GSErrCode err = NoError;
    Geometry::Polygon2DData polygon2DData;
    Geometry::InitPolygon2DData (&polygon2DData);
    static_assert (sizeof (API_Coord) == sizeof (Coord), "sizeof (API_Coord) != sizeof (Coord)");
    static_assert (sizeof (API_PolyArc) == sizeof (PolyArcRec), "sizeof (API_PolyArc) != sizeof (PolyArcRec)");

    if (memo.coords == nullptr || BMGetHandleSize (reinterpret_cast<GSHandle> (memo.coords)) < sizeof (API_Coord)) {
        return APIERR_BADPARS;
    }
    if (memo.pends == nullptr || BMGetHandleSize (reinterpret_cast<GSHandle> (memo.pends)) < sizeof (Int32)) {
        return APIERR_BADPARS;
    }

    polygon2DData.nVertices = BMGetHandleSize (reinterpret_cast<GSHandle> (memo.coords)) / sizeof (Coord) - 1;
    polygon2DData.vertices = reinterpret_cast<Coord **> (
        BMAllocateHandle ((polygon2DData.nVertices + 1) * sizeof (Coord), ALLOCATE_CLEAR, 0));
    if (polygon2DData.vertices != nullptr)
        BNCopyMemory (*polygon2DData.vertices, *memo.coords, (polygon2DData.nVertices + 1) * sizeof (Coord));
    else
        err = APIERR_MEMFULL;
    if (err == NoError && memo.parcs != nullptr) {
        polygon2DData.nArcs = BMGetHandleSize (reinterpret_cast<GSHandle> (memo.parcs)) / sizeof (PolyArcRec);
        if (polygon2DData.nArcs > 0) {
            polygon2DData.arcs = reinterpret_cast<PolyArcRec **> (
                BMAllocateHandle ((polygon2DData.nArcs + 1) * sizeof (PolyArcRec), ALLOCATE_CLEAR, 0));
            if (polygon2DData.arcs != nullptr)
                BNCopyMemory (*polygon2DData.arcs + 1, *memo.parcs, polygon2DData.nArcs * sizeof (PolyArcRec));
            else
                err = APIERR_MEMFULL;
        }
    }
    if (err == NoError) {
        polygon2DData.nContours = BMGetHandleSize (reinterpret_cast<GSHandle> (memo.pends)) / sizeof (Int32) - 1;
        polygon2DData.contourEnds = reinterpret_cast<UIndex **> (
            BMAllocateHandle ((polygon2DData.nContours + 1) * sizeof (UIndex), ALLOCATE_CLEAR, 0));
        if (polygon2DData.contourEnds != nullptr)
            BNCopyMemory (*polygon2DData.contourEnds, *memo.pends, (polygon2DData.nContours + 1) * sizeof (UIndex));
        else
            err = APIERR_MEMFULL;
    }
    if (err == NoError) {
        Geometry::GetPolygon2DDataBoundBox (polygon2DData, &polygon2DData.boundBox);
        polygon2DData.status.isBoundBoxValid = true;
        Geometry::MultiPolygon2D multi;
        Geometry::ConvertPolygon2DDataToPolygon2D (multi, polygon2DData);
        poly = multi.PopLargest ();
    }
    Geometry::FreePolygon2DData (&polygon2DData);
    return err;
}

GSErrCode ConvertPolygon2DToAPIPolygon (const Geometry::Polygon2D &polygon, API_Polygon &poly, API_ElementMemo &memo) {
    GSErrCode err = NoError;
    BMhKill ((GSHandle *)&memo.coords);
    BMhKill ((GSHandle *)&memo.pends);
    BMhKill ((GSHandle *)&memo.vertexIDs);
    BMhKill ((GSHandle *)&memo.parcs);
    BNZeroMemory (&poly, sizeof (API_Polygon));

    Geometry::Polygon2DData polygon2DData;
    Geometry::InitPolygon2DData (&polygon2DData);
    Geometry::ConvertPolygon2DToPolygon2DData (polygon2DData, polygon);

    poly.nCoords = polygon2DData.nVertices;
    poly.nSubPolys = polygon2DData.nContours;
    poly.nArcs = polygon2DData.nArcs;

    UInt32 vId = 1;
    memo.coords =
        reinterpret_cast<API_Coord **> (BMAllocateHandle ((poly.nCoords + 1) * sizeof (API_Coord), ALLOCATE_CLEAR, 0));
    memo.pends =
        reinterpret_cast<Int32 **> (BMAllocateHandle ((poly.nSubPolys + 1) * sizeof (Int32), ALLOCATE_CLEAR, 0));
    memo.parcs =
        reinterpret_cast<API_PolyArc **> (BMAllocateHandle (poly.nArcs * sizeof (API_PolyArc), ALLOCATE_CLEAR, 0));
    memo.vertexIDs =
        reinterpret_cast<UInt32 **> (BMAllocateHandle ((poly.nCoords + 1) * sizeof (Int32), ALLOCATE_CLEAR, 0));
    if (memo.coords != nullptr && memo.pends != nullptr && polygon2DData.vertices != nullptr) {
        static_assert (sizeof (API_Coord) == sizeof (Coord), "sizeof (API_Coord) != sizeof (Coord)");
        BNCopyMemory (*memo.coords, *polygon2DData.vertices, (poly.nCoords + 1) * sizeof (API_Coord));
        BNCopyMemory (*memo.pends, *polygon2DData.contourEnds, (poly.nSubPolys + 1) * sizeof (Int32));
        (*memo.vertexIDs)[0] = poly.nCoords;
        for (Int32 k = 1; k <= poly.nCoords; ++k) {
            (*memo.vertexIDs)[vId] = vId;
            vId++;
        }
        (*memo.vertexIDs)[0] = vId - 1;
    } else {
        err = APIERR_MEMFULL;
    }
    if (err == NoError && polygon2DData.arcs != nullptr && memo.parcs != nullptr) {
        static_assert (sizeof (API_PolyArc) == sizeof (PolyArcRec), "sizeof (API_PolyArc) != sizeof (PolyArcRec)");
        BNCopyMemory (*memo.parcs, *polygon2DData.arcs + 1, poly.nArcs * sizeof (API_PolyArc));
    }
    Geometry::FreePolygon2DData (&polygon2DData);
    return err;
}

// --------------------------------------------------------------------
// Снимает скрытие и блокировку слоя элемента
// Назначение: если слой элемента скрыт или заблокирован - делает его видимым и разблокированным
// Параметры:
//   elemGuid - GUID элемента
// Алгоритм:
//   1. Проверяет, на видимом ли слое элемент (APIFilt_OnVisLayer)
//   2. Получает заголовок элемента
//   3. Вызывает перегрузку с заголовком
// --------------------------------------------------------------------
void UnhideUnlockElementLayer (const API_Guid &elemGuid) {
    GSErrCode err = NoError;
    if (ACAPI_Element_Filter (elemGuid, APIFilt_OnVisLayer))
        return;
    API_Elem_Head elem_head = {};
    elem_head.guid = elemGuid;
    err = ACAPI_Element_GetHeader (&elem_head);
    if (err != NoError) {
        msg_rep ("UnhideUnlockElementLayer", EMPTYSTRING, err, elemGuid);
        return;
    }
    UnhideUnlockElementLayer (elem_head);
}

// --------------------------------------------------------------------
// Снимает скрытие и блокировку слоя элемента (по заголовку)
// Назначение: проверяет флаги заголовка, если слой заблокирован или скрыт - разблокирует/показывает
// Параметры:
//   elem_head - заголовок элемента
// Алгоритм:
//   1. Проверяет флаг floorInd & 0x8000 (заблокированный слой)
//   2. Проверяет layer.head.flags & 1 (скрытый слой)
//   3. При необходимости вызывает ACAPI_Attribute_Set для атрибута слоя
// --------------------------------------------------------------------
void UnhideUnlockElementLayer (const API_Elem_Head &elem_head) {
    API_ElemTypeID typeID = GetElemTypeID (elem_head);
    if (typeID == API_DoorID)
        return;
    if (typeID == API_WindowID)
        return;
    if (ACAPI_Element_Filter (elem_head.guid, APIFilt_OnVisLayer))
        return;
    UnhideUnlockElementLayer (elem_head.layer);
}

// --------------------------------------------------------------------
// Снимает скрытие и блокировку слоя (по индексу слоя)
// Назначение: если слой скрыт или заблокирован - меняет флаги атрибута
// Параметры:
//   layer - индекс атрибута слоя (API_AttributeIndex)
// Алгоритм:
//   1. Получает атрибут слоя через ACAPI_Attribute_Get
//   2. Проверяет attrib.layer.head.flags & 1 (скрытый)
//   3. Проверяет attrib.layer.head.flags & 2 (заблокированный)
//   4. Если нужно - сбрасывает флаги и вызывает ACAPI_Attribute_Set
// --------------------------------------------------------------------
void UnhideUnlockElementLayer (const API_AttributeIndex &layer) {
    API_Attribute attrib = {};
    GSErrCode err = NoError;
    attrib.header.typeID = API_LayerID;
    attrib.header.index = layer;
    err = ACAPI_Attribute_Get (&attrib);
    if (err != NoError) {
        msg_rep ("UnhideUnlockElementLayer", "ACAPI_Attribute_Get", err, APINULLGuid);
        return;
    }
    bool flag_write = false;
    if (attrib.header.flags & APILay_Hidden) {
        attrib.header.flags ^= APILay_Hidden;
        flag_write = true;
    }
    if (attrib.header.flags & APILay_Locked) {
        attrib.header.flags ^= APILay_Locked;
        flag_write = true;
    }
    if (flag_write) {
        err = ACAPI_Attribute_Modify (&attrib, NULL);
        if (err != NoError)
            msg_rep ("UnhideUnlockElementLayer", attrib.header.name, err, APINULLGuid);
    }
}

// -----------------------------------------------------------------------------
// Готовит существующие элементы к обновлению: снимает блокировку с самих
// элементов и с их слоёв, затем резервирует их в Teamwork.
//
// Разблокировка элемента и разблокировка слоя - разные вещи. Слой снимается
// вызовом UnhideUnlockElementLayer, а сам элемент - инструментом
// APITool_Unlock. Без второго заблокированная строка не находится при отборе
// существующих строк (GetElementByPropertyDescription фильтрует
// APIFilt_IsEditable), и вместо обновления создаются дубликаты.
//
// ACAPI_Element_Tool существует только до AC26, в AC27+ тот же инструмент
// доступен как ACAPI_Grouping_Tool с тем же API_ToolCmdID.
// Параметр pars в обоих случаях не используется для Unlock и передаётся nullptr.
//
// reserv_elements - элементы, которые будут изменяться. Причина неудачи
// возвращается по ссылке result, а не через текст сообщения: вызывающий
// обязан различать отказ разблокировки и конфликт резервирования, они требуют
// разных действий пользователя. Возвращает false, если готовить не удалось
// или делать было нечего.
// --------------------------------------------------------------------
bool PrepareElementsForUpdate (UnicGuid &reserv_elements, PrepareElementsResult &result) {
    result = PrepareElementsResult::NothingToDo;
    GSErrCode err = NoError;
    if (reserv_elements.IsEmpty ())
        return true;

    GS::Array<API_Guid> reserv;
    GS::HashTable<API_Guid, short> conflicts;
    for (UnicGuid::PairIterator cIt = reserv_elements.EnumeratePairs (); cIt != NULL; ++cIt) {
#ifdef ServerMainVers_2800
        API_Guid guid = cIt->key;
#else
        API_Guid guid = *cIt->key;
#endif
        // Слой разблокируется раньше элемента: разблокировка элемента сама по
        // себе не снимает блокировку слоя, а без неё инструмент откажет.
        UnhideUnlockElementLayer (guid);
        reserv.Push (guid);
    }

    // Снимаем блокировку с самих элементов одним вызовом на весь набор: иначе
    // пришлось бы делать вызов на каждый элемент отдельно.
    //
    // Вызов НЕ оборачивается здесь в ACAPI_CallUndoableCommand: инструмент
    // меняет модель и требует undo-контекста, но собственная транзакция на
    // каждый вызов даёт отдельную запись в истории Undo. Вызывающий обязан
    // обеспечить undo-контекст сам - тогда запись в истории одна на операцию.
#if defined(ServerMainVers_2700)
    err = ACAPI_Grouping_Tool (reserv, APITool_Unlock, nullptr);
#else
    err = ACAPI_Element_Tool (reserv, APITool_Unlock, nullptr);
#endif
    if (err != NoError) {
        msg_rep ("PrepareElementsForUpdate", "Unlock elements", err, APINULLGuid);
        result = PrepareElementsResult::UnlockFailed;
        return false;
    }

#if defined(ServerMainVers_2700)
    if (ACAPI_Teamwork_HasConnection () && !reserv.IsEmpty ()) {
        err = ACAPI_Teamwork_ReserveElements (reserv, &conflicts, true);
    }
#elif defined(ServerMainVers_2500)
    if (ACAPI_TeamworkControl_HasConnection () && !reserv.IsEmpty ()) {
        err = ACAPI_TeamworkControl_ReserveElements (reserv, &conflicts);
    }
#else
    // В AC23/24 ReserveElements принимает const GS::PagedArray<API_Guid> — конвертируем.
    if (ACAPI_TeamworkControl_HasConnection () && !reserv.IsEmpty ()) {
        GS::PagedArray<API_Guid> pagedReserv;
        for (const API_Guid &guid : reserv)
            pagedReserv.Push (guid);
        err = ACAPI_TeamworkControl_ReserveElements (pagedReserv, &conflicts);
    }
#endif
    if (err != NoError) {
        msg_rep ("PrepareElementsForUpdate", "ReserveElements", err, APINULLGuid);
        result = PrepareElementsResult::ReserveFailed;
        return false;
    }
    if (!conflicts.IsEmpty ()) {
        msg_rep ("PrepareElementsForUpdate", "Can't reserve elements", err, APINULLGuid);
        result = PrepareElementsResult::Conflict;
        return false;
    }

    result = PrepareElementsResult::Ok;
    return true;
}

void ClearElementHighlight () {
#ifdef ServerMainVers_2700
    ACAPI_UserInput_ClearElementHighlight ();
#else
    #ifdef ServerMainVers_2600
    ACAPI_Interface_ClearElementHighlight ();
    #else
    ACAPI_Interface (APIIo_HighlightElementsID);
    #endif
#endif
}

GSErrCode HighlightElements (const UnicGuid &guids) {
    GSErrCode hlErr = NoError;
    GS::HashTable<API_Guid, API_RGBAColor> hlElems;
    const API_RGBAColor hlColor = {1.0, 0.65, 0.0, 1.0};
    for (const auto &cIt : guids) {
#ifdef ServerMainVers_2800
        API_Guid el = cIt.key;
#else
        API_Guid el = *cIt.key;
#endif
        hlElems.Add (el, hlColor);
    }
    ClearElementHighlight ();
#ifdef ServerMainVers_2700
    ACAPI_UserInput_SetElementHighlight (hlElems);
#else
    #ifdef ServerMainVers_2600
    ACAPI_Interface_SetElementHighlight (hlElems);
    #else
    hlErr = ACAPI_Interface (APIIo_HighlightElementsID, &hlElems);
    #endif
#endif
    return hlErr;
}

GSErrCode HighlightElements (const GS::Array<API_Guid> &guids) {
    GSErrCode hlErr = NoError;
    GS::HashTable<API_Guid, API_RGBAColor> hlElems;
    const API_RGBAColor hlColor = {1.0, 0.65, 0.0, 1.0};
    for (const API_Guid &guid : guids)
        hlElems.Put (guid, hlColor);
    ClearElementHighlight ();
#ifdef ServerMainVers_2700
    ACAPI_UserInput_SetElementHighlight (hlElems);
#else
    #ifdef ServerMainVers_2600
    ACAPI_Interface_SetElementHighlight (hlElems);
    #else
    hlErr = ACAPI_Interface (APIIo_HighlightElementsID, &hlElems);
    #endif
#endif
    return hlErr;
}

short AttributeIndexGetShort (const API_AttributeIndex &attribinx) {
    short attribinxint = 0;
#ifdef ServerMainVers_2700
    attribinxint = attribinx.ToInt32_Deprecated ();
#else
    attribinxint = attribinx;
#endif
    return attribinxint;
}

// -----------------------------------------------------------------------------
// Переход к следующей фазе расчёта: увеличивает счётчик, сообщает прогресс и
// проверяет отмену.
// -----------------------------------------------------------------------------
bool AdvanceProcessPhase (GS::UniString &funcname, GS::Int32 &nPhase) {
    nPhase += 1;
    bool showPercent = true;
#ifdef ServerMainVers_2700
    if (nPhase % 10 == 0 || nPhase < 10)
        ACAPI_ProcessWindow_SetNextProcessPhase (&funcname, &nPhase, &showPercent);
    return ACAPI_ProcessWindow_IsProcessCanceled ();
#else
    if (nPhase % 10 == 0 || nPhase < 10)
        ACAPI_Interface (APIIo_SetNextProcessPhaseID, &funcname, &nPhase, &showPercent);
    return ACAPI_Interface (APIIo_IsProcessCanceledID, nullptr, nullptr) != NoError;
#endif
}

// -----------------------------------------------------------------------------
// Ищет индекс атрибута по имени или числовому значению
// -----------------------------------------------------------------------------
bool API_AttributeIndexFindByName (GS::UniString name, const API_AttrTypeID &type, API_AttributeIndex &attribinx) {
    BNZeroMemory (&attribinx, sizeof (API_AttributeIndex));
    if (type == API_ZombieAttrID)
        return false;
    GSErrCode err = NoError;
    API_Attribute attrib = {};
    attrib.header.uniStringNamePtr = &name;
    attrib.header.typeID = type;
    attrib.header.guid = APINULLGuid;
    err = ACAPI_Attribute_Search (&attrib.header);
    attrib.header.uniStringNamePtr = nullptr;
    if (err == NoError) {
        attribinx = attrib.header.index;
        return true;
    } else {
        msg_rep ("API_AttributeIndexFindByName", "ACAPI_Attribute_Search" + name, err, APINULLGuid);
    }
    double inx = 0;
    if (UniStringToDouble (name, inx)) {
        const Int32 attribinx_value = DoubleToInt32 (inx, "API_AttributeIndexFindByName", "индекс атрибута " + name);
#ifdef ServerMainVers_2700
        attribinx = ACAPI_CreateAttributeIndex (attribinx_value);
#else
        attribinx = attribinx_value;
#endif
        attrib.header.typeID = type;
        attrib.header.index = attribinx;
        err = ACAPI_Attribute_Get (&attrib);
        if (err != NoError) {
            msg_rep (
                "API_AttributeIndexFindByName", "ACAPI_Attribute_Search - UniStringToDouble" + name, err, APINULLGuid);
            return false;
        }
        return true;
    }
    msg_rep ("API_AttributeIndexFindByName", "ACAPI_Attribute_Search - " + name, err, APINULLGuid);
    return false;
}

// -----------------------------------------------------------------------------
// Получает количество избранных элементов заданного типа
// -----------------------------------------------------------------------------
GSErrCode Favorite_GetNum (const API_ElemTypeID &type,
                           short *count,
                           GS::Array<API_FavoriteFolderHierarchy> *folders,
                           GS::Array<GS::UniString> *names) {
#ifndef ServerMainVers_2300
    return APIERR_GENERAL;
#else
    #ifdef ServerMainVers_2600
    API_ElemType type_;
    type_.typeID = type;
    return ACAPI_Favorite_GetNum (type, count, folders, names);
    #else
    return ACAPI_Favorite_GetNum (type, APIVarId_Generic, count, folders, names);
    #endif
#endif
}

// -----------------------------------------------------------------------------
// Возвращает тип элемента по GUID элемента
// -----------------------------------------------------------------------------
API_ElemTypeID GetElemTypeID (const API_Guid &guid) {
    API_ElemTypeID eltype = API_ZombieElemID;
    API_Elem_Head elementHead = {};
    elementHead.guid = guid;
    GSErrCode err = NoError;
    err = ACAPI_Element_GetHeader (&elementHead);
    if (err == NoError)
        eltype = GetElemTypeID (elementHead);
    return eltype;
}

// -----------------------------------------------------------------------------
// Возвращает тип элемента по заголовку API_Elem_Head
// -----------------------------------------------------------------------------
API_ElemTypeID GetElemTypeID (const API_Elem_Head &elementhead) {
    API_ElemTypeID eltype = API_ZombieElemID;
#ifdef ServerMainVers_2600
    eltype = elementhead.type.typeID;
#else
    eltype = elementhead.typeID;
#endif
    return eltype;
}

// -----------------------------------------------------------------------------
// Возвращает тип элемента по структуре API_Element
// -----------------------------------------------------------------------------
API_ElemTypeID GetElemTypeID (const API_Element &element) {
    API_ElemTypeID eltype = API_ZombieElemID;
#ifdef ServerMainVers_2600
    eltype = element.header.type.typeID;
#else
    eltype = element.header.typeID;
#endif
    return eltype;
}

// -----------------------------------------------------------------------------
// Устанавливает тип элемента в заголовке API_Element
// -----------------------------------------------------------------------------
void SetElemTypeID (API_Element &element, const API_ElemTypeID eltype) {
#ifdef ServerMainVers_2600
    element.header.type.typeID = eltype;
#else
    element.header.typeID = eltype;
#endif
}

// -----------------------------------------------------------------------------
// Устанавливает тип элемента в заголовке API_Elem_Head
// -----------------------------------------------------------------------------
void SetElemTypeID (API_Elem_Head &elementhead, const API_ElemTypeID eltype) {
#ifdef ServerMainVers_2600
    elementhead.type.typeID = eltype;
#else
    elementhead.typeID = eltype;
#endif
}

// -----------------------------------------------------------------------------
// Находит элементы по описанию значения свойства внутри классификации
//
// Заблокированные элементы включаются в результат и разблокируются: без этого
// движок считает, что размещённых строк нет, и создаёт дубликаты вместо
// обновления. Блокировку снимает PrepareElementsForUpdate - она же различает
// отказ разблокировки и конфликт Teamwork.
//
// Порядок проверок именно такой: сначала разблокировка и только потом
// остальные фильтры. Сначала снять блокировку слоя, потом элемента - иначе
// инструмент разблокировки откажет.
//
// Параметр lockResult - [OUT] причина неудачи разблокировки. Значим только при
// возврате false: элементы найдены, но разблокировать их не удалось, и читать
// их свойства бессмысленно.
// -----------------------------------------------------------------------------
GSErrCode GetElementByPropertyDescription (API_PropertyDefinition &definition,
                                           const GS::UniString value,
                                           GS::Array<API_Guid> &elements) {
    const GS::UniString lowerValue = UniStringToLower (value);
    GSErrCode error = NoError;
    elements.Clear ();
#ifndef ServerMainVers_2300
    return NoError;
#else
    GS::Array<API_Guid> elemGuids = {};
    API_Property propertyflag = {};
    // Кандидаты, у которых свойство совпадает, но которые могут быть
    // заблокированы. Они попадут в результат только после разблокировки.
    GS::Array<API_Guid> candidates = {};
    for (const auto &classificationItemGuid : definition.availability) {
        elemGuids.Clear ();
        error = ACAPI_Element_GetElementsWithClassification (classificationItemGuid, elemGuids);
        if (error != NoError) {
            msg_rep ("GetElementByPropertyDescription",
                     "ACAPI_Element_GetElementsWithClassification",
                     error,
                     classificationItemGuid);
            continue;
        }
        for (const auto &elemGuid : elemGuids) {
            // Видимость и принадлежность рабочей области не зависят от
            // блокировки элемента, поэтому проверяются и для заблокированных.
            if (!ACAPI_Element_Filter (elemGuid,
                                       APIFilt_OnVisLayer | APIFilt_IsVisibleByRenovation |
                                           APIFilt_IsInStructureDisplay | APIFilt_InMyWorkspace |
                                           APIFilt_HasAccessRight))
                continue;
            error = ACAPI_Element_GetPropertyValue (elemGuid, definition.guid, propertyflag);
            if (error != NoError) {
                msg_rep ("GetElementByPropertyDescription", "ACAPI_Element_GetPropertyValue", error, elemGuid);
                continue;
            }
    #ifndef ServerMainVers_2400
            if (!propertyflag.isEvaluated)
                continue;
            if (propertyflag.isDefault)
                continue;
            if (propertyflag.value.singleVariant.variant.uniStringValue.IsEmpty ())
                continue;
            if (UniStringToLower (propertyflag.value.singleVariant.variant.uniStringValue) == lowerValue) {
                candidates.Push (elemGuid);
    #else
            if (propertyflag.status != API_Property_HasValue)
                continue;
            if (propertyflag.isDefault)
                continue;
            if (propertyflag.value.singleVariant.variant.uniStringValue.IsEmpty ())
                continue;
            if (UniStringToLower (propertyflag.value.singleVariant.variant.uniStringValue).IsEqual (lowerValue)) {
                candidates.Push (elemGuid);
    #endif
            }
        }
    }

    // Кандидаты возвращаются БЕЗ разблокировки и без отсечения
    // APIFilt_IsEditable: разблокировка меняет модель и требует открытой
    // undo-транзакции, а она открывается позже - в изменяющей части запуска.
    // Отбор по редактируемости делает вызывающий, уже внутри транзакции.
    for (const API_Guid &elemGuid : candidates) {
        elements.Push (elemGuid);
    }
    return error;
#endif // AC_22
}

namespace GDLHelpers {
    bool ParamToMemo (API_ElementMemo &memo, ParamDict &param) {
        if (memo.params == nullptr)
            return false;
        const GSSize nParams = BMGetHandleSize ((GSHandle)memo.params) / sizeof (API_AddParType);
        GS::UniString rawname;
        for (GSIndex ii = 0; ii < nParams; ++ii) {
            API_AddParType &actParam = (*memo.params)[ii];
            rawname = GDLNAMEPREFIX;
            rawname += GS::UniString (actParam.name);
            rawname.SetToLowerCase ();
            rawname += BRACEEND;

            const Param *pp = param.GetPtr (rawname);
            if (pp == nullptr)
                continue;
            if (actParam.typeMod == API_ParSimple) {
                switch (actParam.typeID) {
                case APIParT_LineTyp:
                case APIParT_Profile:
                case APIParT_BuildingMaterial:
                case APIParT_FillPat:
                case APIParT_Mater:
                case APIParT_Boolean:
                case APIParT_Integer:
                case APIParT_PenCol:
                case APIParT_Length:
                case APIParT_RealNum:
                case APIParT_ColRGB:
                case APIParT_Intens:
                case APIParT_Angle:
                    actParam.value.real = pp->num;
                    break;
                case APIParT_CString:
                    GS::ucscpy (
                        actParam.value.uStr,
                        pp->str.ToUStr (0, GS::Min (pp->str.GetLength (), (USize)(API_UAddParStrLen - 1))).Get ());
                    break;
                default:
                    break;
                }
            } else {
                double **newArrHdl = nullptr;
                double **origArrHdl = nullptr;
                switch (actParam.typeID) {
                case APIParT_LineTyp:
                case APIParT_Profile:
                case APIParT_BuildingMaterial:
                case APIParT_FillPat:
                case APIParT_Mater:
                case APIParT_Boolean:
                case APIParT_Integer:
                case APIParT_PenCol:
                case APIParT_Length:
                case APIParT_RealNum:
                case APIParT_ColRGB:
                case APIParT_Intens:
                case APIParT_Angle:
                    if (actParam.dim1 != pp->dim1 || actParam.dim2 != pp->dim2) {
                        actParam.dim1 = pp->dim1;
                        actParam.dim2 = pp->dim2;
                    }
                    if (pp->arr_num.GetSize () < (USize)actParam.dim1 * actParam.dim2)
                        break;
                    origArrHdl = (double **)actParam.value.array;
                    newArrHdl = (double **)BMAllocateHandle (
                        actParam.dim1 * actParam.dim2 * sizeof (double), ALLOCATE_CLEAR, 0);
                    if (newArrHdl == nullptr)
                        break;
                    for (Int32 k = 0; k < actParam.dim1; k++)
                        for (Int32 j = 0; j < actParam.dim2; j++)
                            (*newArrHdl)[k * actParam.dim2 + j] = pp->arr_num[k * actParam.dim2 + j];
                    BMKillHandle ((GSHandle *)&origArrHdl);
                    actParam.value.array = (GSHandle)newArrHdl;
                    break;
                case APIParT_CString:
                    break;
                default:
                    break;
                }
            }
            param.Delete (rawname);
            if (param.IsEmpty ()) {
                return true;
            }
        }
        return param.IsEmpty ();
    }
} // namespace GDLHelpers
