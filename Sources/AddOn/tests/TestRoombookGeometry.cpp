#include "ACAPinc.h"

#include "tests/ConnectedElementsCacheChecks.hpp"
#include "tests/FloorCoreChecks.hpp"
#include "tests/RoomAnalyticChecks.hpp"
#include "tests/TestFunc.hpp"

#if defined(TESTING)

    // Roombook::RoomSurface и тесты объявлены только для Archicad >= 25
    // (Roombook.hpp: тело под #else веткой #ifndef ServerMainVers_2400,
    // регистрация тестов в TestFunc.cpp — под ServerMainVers_2500).
    #if defined(ServerMainVers_2500)

        #include <cmath>
        #include <limits>
        #include <vector>

        #include "CommonFunction.hpp"
        #include "OnExit.hpp"
        #include "Propertycache.hpp"
        #include "roombook/Roombook.hpp"
        #include "tests/TestKit.hpp"

        #ifdef ServerMainVers_2700
            #define SMSTF_TEST_INDEX(i) ACAPI_CreateAttributeIndex (i)
        #else
            #define SMSTF_TEST_INDEX(i) (i)
        #endif

namespace TestFunc {

    void TestRoomFinishPreparationFailure () {
        using namespace Roombook;
        const API_Guid zones[] = {APIGuidFromString ("00000000-0000-0000-0000-000000003760"),
                                  APIGuidFromString ("00000000-0000-0000-0000-000000003761")};
        const API_Guid existing = APIGuidFromString ("00000000-0000-0000-0000-000000003762");
        for (UInt32 role = 0; role < 3; ++role) {
            for (UInt32 drawing = 0; drawing < 2; ++drawing) {
                RoomProcessingContext context;
                ReadParamsForRoomBook requests;
                requests.roomParams.Clear ();
                ReadParam request;
                request.rawnames.Push ("{@property:guard/draw_floor}");
                requests.roomParams.Add ("create_floor_elements", request);
                for (const auto &zone : zones) {
                    OtdRoom room;
                    room.zone_guid = zone;
                    room.height = 3;
                    room.has_floor = role == 0;
                    room.has_ceil = role == 1;
                    // Пустой контур даёт полный отказ проекции, а не локальный пропуск грани.
                    OtdWall oldWall;
                    oldWall.draw.base_type = API_SlabID;
                    if (role != 2)
                        room.otdwall.Push (oldWall);
                    OtdSlab oldSlab;
                    oldSlab.draw.otd_guid = existing;
                    room.otdslab.Push (oldSlab);
                    context.roomsinfo.Add (zone, room);
                    ParamValue value;
                    value.rawName = request.rawnames[0];
                    value.isValid = true;
                    value.val.boolValue = drawing != 0;
                    ParamDictValue values;
                    values.Add (value.rawName, value);
                    context.paramToRead.Add (zone, values);
                    UnicGuid guids;
                    guids.Add (existing, true);
                    UnicGuidByTypeOtd byType;
                    byType.Add (Floor, guids);
                    UnicGuidByBase byBase;
                    byBase.Add (zone, byType);
                    context.exsistot_byzone.Add (zone, byBase);
                }
                GS::UniString name;
                GS::Int32 phase = 0;
                ParamDictCompositeElement composites;
                const bool ok = OtdRooms_ProcessFinishes (context, requests, composites, true, name, phase);
                DBtest (ok == (role == 2),
                        "376 full preparation failure stops before writing, independently of drawing");
                UInt32 cleared = 0;
                for (const auto &zone : zones) {
                    const auto &room = context.roomsinfo.Get (zone);
                    if (room.otdwall.IsEmpty () && room.otdslab.IsEmpty ())
                        ++cleared;
                    DBtest (context.exsistot_byzone.Get (zone).Get (zone).Get (Floor).ContainsKey (existing),
                            "376 preparation failure does not consume existing GUIDs");
                }
                DBtest (cleared == (role == 2 ? 2u : 1u),
                        "376 real surface preparation ran; full failure does not continue to following room");
                DBtest (phase == (role == 2 ? 2 : 1), "376 failure and healthy empty batch phase boundaries");
                DBtest (context.deletelist.IsEmpty (), "376 preparation does not enqueue deletion");
            }
        }
    }

    void TestBaseFinishFlagWithoutComposite () {
        using namespace Roombook;
        const API_Guid base = APIGuidFromString ("00000000-0000-0000-0000-000000003770");
        const GS::UniString switchName = "{@property:guard/base_enabled}";
        ParamValue compositeParam;
        compositeParam.rawName = "{@material:guard}";
        for (UInt32 route = 0; route < 6; ++route) {
            for (UInt32 state = 0; state < 4; ++state) {
                for (UInt32 flipped = 0; flipped < 2; ++flipped) {
                    ParamDictValue values;
                    if (state != 0) {
                        ParamValue flag;
                        flag.rawName = "{@flag:rawname_element_onoff}";
                        flag.val.uniStringValue = switchName;
                        values.Add (flag.rawName, flag);
                        ParamValue value;
                        value.rawName = switchName;
                        value.isValid = state != 1;
                        value.val.boolValue = state == 2;
                        values.Add (value.rawName, value);
                    }
                    if (route != 0)
                        values.Add (compositeParam.rawName, compositeParam);
                    ParamDictElement read;
                    read.Add (base, values);
                    ParamComposite composite;
                    composite.composite_type = API_CompositeStructure;
                    if (route >= 4) {
                        ParamValueComposite layer;
                        layer.fillThick = .02;
                        layer.structype = APICWallComp_Finish;
                        layer.val = "l[1:source]";
                        composite.composite.Push (layer);
                    }
                    ParamDictComposite map;
                    if (route >= 3)
                        map.Add (compositeParam.rawName, composite);
                    ParamDictCompositeElement composites;
                    if (route >= 2)
                        composites.Add (base, map);
                    GS::Array<ParamValueComposite> layers;
                    GS::UniString favorite = "unchanged";
                    const bool allowed = state != 3;
                    const bool ok = Param_SetToBase (base,
                                                     flipped != 0,
                                                     layers,
                                                     read,
                                                     composites,
                                                     compositeParam,
                                                     favorite,
                                                     nullptr,
                                                     route == 5 ? &composite : nullptr);
                    DBtest (ok == allowed,
                            "377 base switch precedes every missing-composition fallback and local composition");
                    DBtest (layers.GetSize () == (allowed && route >= 4 ? 1u : 0u),
                            "377 forbidden base emits no material rows; allowed composition is preserved");
                    if (!layers.IsEmpty ())
                        DBtest (layers[0].val == "source", "377 allowed base material row remains unchanged");
                    if (!allowed || route < 4)
                        DBtest (favorite == "unchanged", "377 early return preserves favorite");
                    DBtest (read.Get (base).GetSize () == values.GetSize (), "377 source parameters unchanged");
                }
            }
        }
        ParamDictElement absent;
        ParamDictCompositeElement noComposites;
        GS::Array<ParamValueComposite> layers;
        GS::UniString favorite;
        DBtest (Param_SetToBase (base, false, layers, absent, noComposites, compositeParam, favorite),
                "377 absent base parameters preserve permissive fallback");
    }

    void TestRevealFlagWithoutGdl () {
        using namespace Roombook;
        const API_Guid opening = APIGuidFromString ("00000000-0000-0000-0000-000000002820");
        const char *names[] = {"{@gdl:gs_frame_thk}", "{@gdl:gs_wido_sill}", "{@property:guard/reveal_enabled}"};
        const char *roles[] = {"frame", "sill", "reveal_onoff"};
        for (UInt32 frame = 0; frame < 3; ++frame) {
            for (UInt32 sill = 0; sill < 3; ++sill) {
                for (UInt32 flag = 0; flag < 4; ++flag) {
                    for (UInt32 side = 0; side < 2; ++side) {
                        ReadParams requests;
                        ParamDictValue values;
                        const UInt32 states[] = {frame, sill, flag};
                        for (UInt32 i = 0; i < 3; ++i) {
                            ReadParam request;
                            request.rawnames.Push (names[i]);
                            requests.Add (roles[i], request);
                            if (states[i] == 0)
                                continue;
                            ParamValue value;
                            value.rawName = names[i];
                            value.isValid = states[i] != 1;
                            value.val.doubleValue = i == 0 ? .1 : .05;
                            value.val.boolValue = flag == 2;
                            values.Add (value.rawName, value);
                        }
                        ParamDictElement read;
                        read.Add (opening, values);
                        OtdWall wall;
                        wall.base_th = .6;
                        OtdOpening op;
                        op.base_guid = opening;
                        op.width = 1.2;
                        op.height = 2.1;
                        op.reveal_from_sill = side != 0;
                        Param_SetToWindows (op, read, requests, wall);
                        DBtest (op.create_reveal == (flag != 3),
                                "282 explicit reveal switch is independent of missing or invalid frame/sill");
                        const bool complete = frame == 2 && sill == 2;
                        const double expected = complete ? (side != 0 ? .05 : .45) : .6;
                        DBtest (std::fabs (op.base_reveal_width - expected) < 1.e-9,
                                "282 moving reveal switch preserves complete and fallback depth");
                        DBtest (std::fabs (op.base_frame_width - (complete ? .1 : 0)) < 1.e-9,
                                "282 moving reveal switch preserves frame depth");
                        DBtest (op.width == 1.2 && op.height == 2.1 && !op.has_reveal,
                                "282 parameter read does not alter opening geometry or claim built reveals");
                        DBtest (read.Get (opening).GetSize () == values.GetSize (), "282 source parameters unchanged");
                    }
                }
            }
        }
    }

    void TestZoneFloorThickness () {
        using namespace Roombook;

        struct Case {
            const char *name;
            double base;
            double thickness;
            double sourceHeight;
            double bottom;
            double height;
            double top;
        };

        const Case cases[] = {
            {"zero", 0, 0, 3.6, 0, 3.6, 3.6},
            {"positive", 0, 0.1, 3.6, 0.1, 3.6, 3.7},
            {"negative", 0, -0.1, 3.6, -0.1, 3.6, 3.5},
            {"story and offset", 107.25, 0.15, 3.6, 107.4, 3.6, 111},
            {"negative base", -3.25, -0.15, 3.6, -3.4, 3.6, 0.2},
            {"positive rounding", 0.0004, 0.0004, 3.6004, 0.001, 3.6, 3.601},
            {"negative rounding", -0.0004, -0.0004, 3.6004, -0.001, 3.6, 3.599},
        };
        const auto close = [] (double a, double b) { return std::fabs (a - b) < 1.e-8; };
        for (const auto &test : cases) {
            const auto check = [&] (bool ok, const char *name) {
                DBtest (ok, "zone floor thickness " + GS::UniString (test.name) + " " + GS::UniString (name));
            };
            API_ZoneType zone = {};
            zone.roomHeight = test.sourceHeight;
            zone.roomFlThick = test.thickness;
            OtdRoom room;
            room.zBottom = 999;
            room.height = 999;
            room.floorInd = 7;
            OtdRoom_SetVerticalRange (zone, test.base, room);
            check (close (room.zBottom, test.bottom), "bottom");
            check (close (room.height, test.height), "height");
            check (close (room.zBottom + room.height, test.top), "top");
            OtdRoom_SetVerticalRange (zone, test.base, room);
            check (close (room.zBottom, test.bottom) && close (room.height, test.height), "repeat");
            check (room.floorInd == 7 && zone.roomHeight == test.sourceHeight && zone.roomFlThick == test.thickness,
                   "source and story unchanged");
        }
        API_ZoneType zone = {};
        zone.roomHeight = 3.6;
        OtdRoom room;
        zone.roomFlThick = 0.1;
        OtdRoom_SetVerticalRange (zone, 0, room);
        zone.roomFlThick = -0.1;
        OtdRoom_SetVerticalRange (zone, 0, room);
        DBtest (close (room.zBottom, -0.1), "zone floor thickness changed input replaces previous offset");
        zone.roomFlThick = 0;
        OtdRoom_SetVerticalRange (zone, 0, room);
        DBtest (close (room.zBottom, 0) && close (room.height, 3.6), "zone floor thickness reset to zero");
    }

    void TestSkirtingCalculationFlags () {
        using namespace Roombook;
        const auto check = [] (bool ok, const char *name) {
            DBtest (ok, "skirting calculation " + GS::UniString (name));
        };
        const auto close = [] (double a, double b) { return std::fabs (a - b) < 1.e-8; };
        const auto length = [] (const GS::Array<OtdBeam> &beams) {
            double sum = 0;
            for (const auto &beam : beams)
                sum += beam.geom.Length ();
            return sum;
        };
        const auto fixture = [] () {
            OtdRoom room;
            room.tip_floor_skirting = "floor";
            room.tip_ceil_cornice = "ceiling";
            OtdWall wall;
            wall.draw.type = Wall_Main;
            wall.geom.seg.begC = {0, 0, 0};
            wall.geom.seg.endC = {10, 0, 0};
            wall.geom.height = 3;
            OtdOpening door;
            door.objLoc = 3;
            door.width = 2;
            door.zBottom = 0;
            door.height = 2;
            wall.openings.Push (door);
            room.otdwall.Push (wall);
            OtdSlab floor;
            floor.draw.type = Floor;
            floor.draw.favorite.type = API_SlabID;
            floor.surface_geometry = true;
            floor.poly = Geometry::Polygon2D::Create (GS::Array<Point2D>{{-1, -1}, {11, -1}, {11, 1}, {-1, 1}}, 0)[0];
            OtdSlab ceiling = floor;
            ceiling.draw.type = Ceil;
            ceiling.zBottom = 2.8;
            room.otdslab.Push (floor);
            room.otdslab.Push (ceiling);
            return room;
        };
        for (TypeOtd role : {Wall_Main, Column}) {
            for (unsigned mask = 0; mask < 128; ++mask) {
                OtdRoom room = fixture ();
                room.otdwall[0].draw.type = role;
                room.create_floor_elements = (mask & 1) != 0;
                room.create_ceil_elements = (mask & 2) != 0;
                room.create_wall_elements = (mask & 4) != 0;
                room.create_column_elements = (mask & 8) != 0;
                room.create_floor_skirting = (mask & 16) != 0;
                room.create_ceil_cornice = (mask & 32) != 0;
                room.create_reveal_elements = (mask & 64) != 0;
                check (SkirtingSegments_Build (room, room.otdslab), "direct build");
                check (close (length (room.otdbeam_floor), 8) && close (length (room.otdbeam_ceil), 10),
                       "direct lengths independent of all creation flags");
                check (FloorSkirtingSegments_Build (room) && close (length (room.otdbeam_floor), 8),
                       "floor helper independent of wall and column creation");
                for (unsigned run = 0; run < 2; ++run) {
                    room.otdslab[0].length_skirting = 123;
                    room.otdslab[1].length_skirting = 456;
                    check (OtdBeam_ProcessFinishesForTest (room), "full preparation");
                    check (close (room.otdslab[0].length_skirting, 8) && close (room.otdslab[1].length_skirting, 10),
                           "per-slab quantities replaced independently of construction");
                    check (close (length (room.otdbeam_floor), 8) && close (length (room.otdbeam_ceil), 10),
                           "prepared arrays match quantities");
                }
                check (room.create_floor_elements == ((mask & 1) != 0) &&
                           room.create_ceil_elements == ((mask & 2) != 0) &&
                           room.create_wall_elements == ((mask & 4) != 0) &&
                           room.create_column_elements == ((mask & 8) != 0) &&
                           room.create_floor_skirting == ((mask & 16) != 0) &&
                           room.create_ceil_cornice == ((mask & 32) != 0) &&
                           room.create_reveal_elements == ((mask & 64) != 0),
                       "preparation preserves writer flags");
                check (close (room.otdslab[0].zBottom, 0) && close (room.otdslab[1].zBottom, 2.8) &&
                           room.otdwall[0].openings.GetSize () == 1,
                       "source elevations and opening preserved");
            }
        }
        for (unsigned mode = 0; mode < 5; ++mode) {
            OtdRoom room = fixture ();
            if (mode == 0)
                room.has_floor = false;
            if (mode == 1)
                room.has_ceil = false;
            if (mode == 2)
                room.tip_floor_skirting.Clear ();
            if (mode == 3)
                room.tip_ceil_cornice.Clear ();
            if (mode == 4) {
                room.tip_floor_skirting.Clear ();
                room.tip_ceil_cornice.Clear ();
            }
            const double floor = mode == 0 || mode == 2 || mode == 4 ? 0 : 8;
            const double ceiling = mode == 1 || mode == 3 || mode == 4 ? 0 : 10;
            check (OtdBeam_ProcessFinishesForTest (room) && close (room.otdslab[0].length_skirting, floor) &&
                       close (room.otdslab[1].length_skirting, ceiling),
                   "presence and type remain independent calculation gates");
        }
    }

    void TestFloorEdgeStripSegments () {
        using namespace Roombook;
        const auto check = [] (bool ok, const char *name) { DBtest (ok, "floor edge strip " + GS::UniString (name)); };
        const auto close = [] (double a, double b) { return std::fabs (a - b) < 1.e-8; };
        const auto rect = [] (double x, double y, double w, double h) {
            return Geometry::Polygon2D::Create (GS::Array<Point2D>{{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}},
                                                0)[0];
        };
        const auto slab = [&] (double x, double y, double w, double h) {
            OtdSlab s;
            s.poly = rect (x, y, w, h);
            s.draw.type = Floor;
            s.draw.base_type = API_SlabID;
            s.draw.base_guid = APIGuidFromString ("00000000-0000-0000-0000-000000000358");
            s.draw.favorite.type = API_SlabID;
            s.draw.favorite.name = "floor surface favorite";
            s.draw.material.smaterial = "floor surface must not leak";
            s.floorInd = 4;
            s.zBottom = 7;
            s.length_skirting = 123.25;
            return s;
        };
        const auto fixture = [&] () {
            OtdRoom r;
            r.otdslab.Push (slab (0, 0, 4, 3));
            OtdBeam skirting;
            skirting.geom.length = 42;
            r.otdbeam_floor.Push (skirting);
            return r;
        };
        MatarialToFavorite favorite;
        favorite.name = "smstf floor edge strip";
        favorite.type = API_BeamID;
        favorite.thickness = .123;
        MatarialToFavoriteDict dict;
        dict.Add ("smstf floor edge strip", favorite);
        GS::Array<OtdBeam> strips;
        const auto total = [&] () {
            double length = 0;
            for (const auto &b : strips)
                length += b.geom.Length ();
            return length;
        };
        const auto edge = [&] (double x0, double y0, double z0, double x1, double y1, double z1, Int32 owner) {
            UInt32 found = 0;
            for (const auto &b : strips) {
                const auto &a = b.geom.seg.begC;
                const auto &c = b.geom.seg.endC;
                if (b.slabIndex == owner && close (a.x, x0) && close (a.y, y0) && close (a.z, z0) && close (c.x, x1) &&
                    close (c.y, y1) && close (c.z, z1))
                    ++found;
            }
            return found == 1;
        };
        auto room = fixture ();
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 4 && close (total (), 14),
               "rectangle perimeter, wall-free and empty skirting tip");
        check (edge (0, 0, 7, 4, 0, 7, 0) && edge (4, 0, 7, 4, 3, 7, 0) && edge (4, 3, 7, 0, 3, 7, 0) &&
                   edge (0, 3, 7, 0, 0, 7, 0),
               "oriented rectangle endpoints");
        bool metadata = strips.GetSize () == 4;
        for (const auto &b : strips)
            metadata = metadata && b.slabIndex == 0 && b.wallIndex == -1 && b.geom.floorInd == 4 && b.geom.width == 0 &&
                       b.geom.height == 0 && b.draw.type == Floor && b.draw.draw_type == API_BeamID &&
                       b.draw.favorite.type == API_BeamID && b.draw.favorite.name == favorite.name &&
                       b.draw.favorite.thickness == favorite.thickness &&
                       b.draw.base_guid == room.otdslab[0].draw.base_guid && b.draw.base_type == API_SlabID &&
                       b.draw.otd_guid == APINULLGuid && b.draw.material.smaterial.IsEmpty ();
        check (metadata, "favorite section, Floor classification and ownership, no surface override");
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 4, "repeat replaces output");
        check (room.otdslab.GetSize () == 1 && close (room.otdslab[0].poly.CalcArea (), 12) &&
                   room.otdslab[0].length_skirting == 123.25 && room.otdbeam_floor.GetSize () == 1 &&
                   room.otdbeam_floor[0].geom.length == 42 && room.otdslab[0].zBottom == 7 &&
                   room.otdslab[0].draw.favorite.name == "floor surface favorite",
               "input areas, skirting quantities and favorite unchanged");
        for (Int32 flag = 0; flag < 3; ++flag) {
            room = fixture ();
            if (flag == 0)
                room.isValid = false;
            if (flag == 1)
                room.has_floor = false;
            if (flag == 2)
                room.create_floor_elements = false;
            strips.Push (OtdBeam{});
            check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.IsEmpty (),
                   "disabled room clears output successfully");
        }
        room = fixture ();
        MatarialToFavoriteDict missing;
        missing.Add ("smstf floor", favorite);
        missing.Add ("smstf floor skirting", favorite);
        missing.Add ("SMSTF floor edge strip", favorite);
        check (FloorEdgeStripSegments_Build (room, missing, strips) && strips.IsEmpty (),
               "missing exact key has no fallback");
        for (const API_ElemTypeID wrong : {API_ObjectID, API_WallID, API_SlabID, API_ZombieElemID}) {
            auto badFavorite = favorite;
            badFavorite.type = wrong;
            MatarialToFavoriteDict wrongDict;
            wrongDict.Add ("smstf floor edge strip", badFavorite);
            check (FloorEdgeStripSegments_Build (room, wrongDict, strips) && strips.IsEmpty (),
                   "non-beam favorite skipped");
        }
        for (const GS::UniString &wrongName : {GS::UniString (""), GS::UniString ("smstf floor")}) {
            auto badFavorite = favorite;
            badFavorite.name = wrongName;
            MatarialToFavoriteDict wrongDict;
            wrongDict.Add ("smstf floor edge strip", badFavorite);
            check (FloorEdgeStripSegments_Build (room, wrongDict, strips) && strips.IsEmpty (),
                   "malformed dictionary record cannot select a different favorite");
        }
        room = fixture ();
        room.otdslab[0].draw.type = Ceil;
        room.otdslab.Push (slab (0, 0, 4, 3));
        room.otdslab[1].isValid = false;
        room.otdslab.Push (slab (0, 0, 4, 3));
        room.otdslab[2].poly = Geometry::Polygon2D ();
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.IsEmpty (),
               "ceilings, invalid and empty slabs ignored");
        room = fixture ();
        room.otdslab[0].poly = room.otdslab[0].poly.Substract (rect (1, 1, 2, 1))[0];
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 8 && close (total (), 20),
               "hole contributes its own perimeter");
        check (edge (1, 1, 7, 1, 2, 7, 0) && edge (1, 2, 7, 3, 2, 7, 0) && edge (3, 2, 7, 3, 1, 7, 0) &&
                   edge (3, 1, 7, 1, 1, 7, 0),
               "hole orientation retained");
        for (double arcAngle : {.4, 5.e-4}) {
            room = fixture ();
            PolyArcRec arc = {};
            arc.begIndex = 0;
            arc.endIndex = 1;
            arc.arcAngle = arcAngle;
            room.otdslab[0].poly = Geometry::Polygon2D::Create (GS::Array<Point2D>{{0, 0}, {4, 0}, {4, 3}, {0, 3}},
                                                                GS::Array<PolyArcRec>{arc},
                                                                GS::Array<UIndex>{3},
                                                                Geometry::PolyCreateFlags_IdxRefInContourEndFromZero |
                                                                    Geometry::PolyCreateFlags_IdxRefInArcFromZero)[0];
            check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 3 &&
                       close (total (), 10) && !edge (0, 0, 7, 4, 0, 7, 0),
                   "arc skipped, never a chord, including a shallow arc");
        }
        room = fixture ();
        room.otdslab[0] = slab (0, 0, 5.e-5, 3);
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 2 && close (total (), 6),
               "short XY edges omitted at the standard writer threshold");
        for (Int32 reverse = 0; reverse < 2; ++reverse) {
            room = fixture ();
            const auto other = slab (4, 0, 2, 3);
            if (reverse == 0)
                room.otdslab.Push (other);
            else {
                room.otdslab.Clear ();
                room.otdslab.Push (other);
                room.otdslab.Push (slab (0, 0, 4, 3));
            }
            check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 6 && close (total (), 18),
                   "full opposite seam removed independent of piece order");
        }
        room = fixture ();
        room.otdslab.Push (slab (4, 1, 2, 1));
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 8 && close (total (), 18),
               "partial opposite seam trims both owners");
        check (edge (4, 0, 7, 4, 1, 7, 0) && edge (4, 2, 7, 4, 3, 7, 0) && edge (4, 1, 7, 6, 1, 7, 1),
               "partial seam endpoints and source owners");
        room = fixture ();
        room.otdslab.Push (room.otdslab[0]);
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 4 && close (total (), 14),
               "duplicate same-directed perimeter kept once");
        bool firstOwner = true;
        for (const auto &b : strips)
            firstOwner = firstOwner && b.slabIndex == 0;
        check (firstOwner, "duplicate retains first owner");
        room = fixture ();
        room.otdslab.Push (slab (4, 0, 2, 3));
        room.otdslab[1].zBottom = 8;
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 8 && close (total (), 24),
               "different Z perimeters do not cancel");
        room = fixture ();
        room.otdslab[0].plane_origin = {2, 1};
        room.otdslab[0].slope_x = .5;
        room.otdslab[0].slope_y = -.25;
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 4 &&
                   edge (0, 0, 6.25, 4, 0, 8.25, 0) && edge (4, 3, 7.5, 0, 3, 5.5, 0),
               "sloped endpoints use plane origin and absolute datum");
        check (close (total (), 2 * std::sqrt (20.0) + 2 * std::sqrt (9.5625)),
               "sloped 3D lengths independently calculated");
        room = fixture ();
        room.otdslab.Push (slab (2, 0, 4, 3));
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 8 && close (total (), 24),
               "partial same-directed overlap kept once, not polygon union");
        check (edge (0, 0, 7, 4, 0, 7, 0) && edge (4, 0, 7, 6, 0, 7, 1) && edge (6, 3, 7, 4, 3, 7, 1),
               "partial duplicate keeps first owner and later remainder orientation");
        room = fixture ();
        room.otdslab[0].slope_x = .5;
        room.otdslab.Push (slab (4, 0, 2, 3));
        room.otdslab[1].slope_x = .5;
        room.otdslab[1].plane_origin = {4, 0};
        room.otdslab[1].zBottom = 9;
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 6 &&
                   close (total (), 2 * std::sqrt (20.0) + 2 * std::sqrt (5.0) + 6),
               "same 3D plane with different origins suppresses sloped seam");
        room = fixture ();
        room.otdslab[0].draw.favorite.type = API_ObjectID;
        check (FloorEdgeStripSegments_Build (room, dict, strips) && edge (0, 0, 7.02, 4, 0, 7.02, 0),
               "existing object floor elevation policy is reused");
        for (const double bad : {std::numeric_limits<double>::quiet_NaN (), std::numeric_limits<double>::infinity ()}) {
            for (Int32 field = 0; field < 5; ++field) {
                room = fixture ();
                auto invalid = slab (10, 0, 4, 3);
                if (field == 0)
                    invalid.zBottom = bad;
                if (field == 1)
                    invalid.slope_x = bad;
                if (field == 2)
                    invalid.slope_y = bad;
                if (field == 3)
                    invalid.plane_origin.x = bad;
                if (field == 4)
                    invalid.plane_origin.y = bad;
                room.otdslab.Push (invalid);
                strips.Push (OtdBeam{});
                check (!FloorEdgeStripSegments_Build (room, dict, strips) && strips.IsEmpty (),
                       "nonfinite later slab refuses atomically and clears prior output");
            }
        }

        const API_Guid zoneOwner = APIGuidFromString ("00000000-0000-0000-0000-000000003580");
        const API_Guid oldStrip = APIGuidFromString ("00000000-0000-0000-0000-000000003581");
        const API_Guid consumedStrip = APIGuidFromString ("00000000-0000-0000-0000-000000003582");
        const API_Guid realBase = APIGuidFromString ("00000000-0000-0000-0000-000000003583");
        room = fixture ();
        room.otdslab[0].draw.base_type = API_ZoneID;
        room.otdslab[0].draw.base_guid = zoneOwner;
        check (FloorEdgeStripSegments_Build (room, dict, strips) && strips.GetSize () == 4 &&
                   strips[0].draw.base_type == API_ZoneID && strips[0].draw.base_guid == zoneOwner,
               "nominal floor keeps actual Zone ownership in prepared strips");

        UnicGuid candidates;
        UnicGuidByBase indexed;
        bool hasBase = false;
        Otd_RestoreZoneFloorStripParents (zoneOwner, candidates, indexed, hasBase);
        check (indexed.IsEmpty () && !hasBase, "empty recovery preserves absent-base state");
        candidates.Add (oldStrip, true);
        candidates.Add (consumedStrip, false);
        Otd_RestoreZoneFloorStripParents (APINULLGuid, candidates, indexed, hasBase);
        check (indexed.IsEmpty () && !hasBase, "null zone never becomes a recovered base");
        Otd_RestoreZoneFloorStripParents (zoneOwner, candidates, indexed, hasBase);
        const auto availability = [&] (const API_Guid &parent, TypeOtd type, const API_Guid &guid) -> const bool * {
            const auto *types = indexed.GetPtr (parent);
            const auto *pool = types == nullptr ? nullptr : types->GetPtr (type);
            return pool == nullptr ? nullptr : pool->GetPtr (guid);
        };
        check (hasBase && availability (zoneOwner, Floor_Skirting, oldStrip) != nullptr &&
                   *availability (zoneOwner, Floor_Skirting, oldStrip),
               "missing legacy strip enters zone-based reuse pool");
        check (availability (zoneOwner, Floor_Skirting, consumedStrip) != nullptr &&
                   !*availability (zoneOwner, Floor_Skirting, consumedStrip),
               "unavailable candidate remains unavailable");
        Otd_RestoreZoneFloorStripParents (zoneOwner, candidates, indexed, hasBase);
        check (indexed.Get (zoneOwner).Get (Floor_Skirting).GetSize () == 2 &&
                   !*availability (zoneOwner, Floor_Skirting, consumedStrip),
               "repeat recovery does not duplicate or resurrect candidates");

        indexed.Clear ();
        UnicGuid unbound;
        unbound.Add (oldStrip, false);
        UnicGuidByTypeOtd unknown;
        unknown.Add (Floor_Skirting, unbound);
        unknown.Add (Wall_Main, unbound);
        unknown.Add (Ceil_Cornice, unbound);
        indexed.Add (APINULLGuid, unknown);
        candidates.Set (oldStrip, true);
        hasBase = false;
        Otd_RestoreZoneFloorStripParents (zoneOwner, candidates, indexed, hasBase);
        check (hasBase && availability (zoneOwner, Floor_Skirting, oldStrip) != nullptr &&
                   !*availability (zoneOwner, Floor_Skirting, oldStrip) &&
                   availability (APINULLGuid, Floor_Skirting, oldStrip) == nullptr,
               "null-base strip migrates without losing unavailable state");
        check (availability (APINULLGuid, Wall_Main, oldStrip) != nullptr &&
                   availability (APINULLGuid, Ceil_Cornice, oldStrip) != nullptr,
               "recovery leaves unrelated wall and cornice pools untouched");
        indexed.Clear ();
        UnicGuidByTypeOtd valid;
        valid.Add (Floor_Skirting, unbound);
        indexed.Add (realBase, valid);
        indexed.Add (APINULLGuid, unknown);
        hasBase = true;
        Otd_RestoreZoneFloorStripParents (zoneOwner, candidates, indexed, hasBase);
        check (availability (realBase, Floor_Skirting, oldStrip) != nullptr &&
                   !*availability (realBase, Floor_Skirting, oldStrip) &&
                   availability (zoneOwner, Floor_Skirting, oldStrip) == nullptr,
               "existing real base and its availability always win");
        check (availability (APINULLGuid, Floor_Skirting, oldStrip) == nullptr,
               "duplicate null entry cannot reach stale deletion");
        candidates.Clear ();
        Otd_RestoreZoneFloorStripParents (zoneOwner, candidates, indexed, hasBase);
        check (hasBase, "empty recovery does not reset an existing base flag");

        // Дедупликация кромочных лент разных зон до отрисовки.
        const auto stripBeam = [] (double x0, double y0, double x1, double y1, double z) {
            OtdBeam b;
            b.geom.seg.begC = {x0, y0, z};
            b.geom.seg.endC = {x1, y1, z};
            return b;
        };
        const auto zoneA = APIGuidFromString ("00000000-0000-0000-0000-00000000359A");
        const auto zoneB = APIGuidFromString ("00000000-0000-0000-0000-00000000359B");
        const auto coverageLength = [] (const GS::Array<OtdBeam> &beams) {
            double length = 0;
            for (const auto &b : beams)
                length += b.geom.Length ();
            return length;
        };
        const auto coverageOverlap = [] (const GS::Array<OtdBeam> &beams) {
            // Коллинеарные ленты вдоль x: суммарная длина двукратного покрытия.
            double overlap = 0;
            for (UIndex i = 0; i < beams.GetSize (); ++i)
                for (UIndex j = i + 1; j < beams.GetSize (); ++j) {
                    const double lo1 = std::min (beams[i].geom.seg.begC.x, beams[i].geom.seg.endC.x);
                    const double hi1 = std::max (beams[i].geom.seg.begC.x, beams[i].geom.seg.endC.x);
                    const double lo2 = std::min (beams[j].geom.seg.begC.x, beams[j].geom.seg.endC.x);
                    const double hi2 = std::max (beams[j].geom.seg.begC.x, beams[j].geom.seg.endC.x);
                    overlap += std::max (0., std::min (hi1, hi2) - std::max (lo1, lo2));
                }
            return overlap;
        };
        const auto dedupFixture = [&] () {
            OtdRooms rooms;
            rooms.Add (zoneA, OtdRoom{});
            rooms.Add (zoneB, OtdRoom{});
            return rooms;
        };
        OtdRooms rooms = dedupFixture ();
        OtdRoom *roomA = rooms.GetPtr (zoneA);
        OtdRoom *roomB = rooms.GetPtr (zoneB);
        // Одинаковые встречные ленты на общем шве (дверь, стык полов): остаётся одна.
        roomA->otdbeam_floor_edge_strip.Push (stripBeam (0, 0, 4, 0, 7));
        roomB->otdbeam_floor_edge_strip.Push (stripBeam (4, 0, 0, 0, 7));
        FloorEdgeStrips_Deduplicate (rooms);
        GS::Array<OtdBeam> all = roomA->otdbeam_floor_edge_strip;
        for (const auto &b : roomB->otdbeam_floor_edge_strip)
            all.Push (b);
        check (all.GetSize () == 1 && close (coverageLength (all), 4) && close (coverageOverlap (all), 0),
               "duplicate strips on a shared seam keep a single owner");
        // Короткая лента целиком внутри длинной: покрытие сохраняется без дублей.
        rooms = dedupFixture ();
        roomA = rooms.GetPtr (zoneA);
        roomB = rooms.GetPtr (zoneB);
        roomA->otdbeam_floor_edge_strip.Push (stripBeam (0, 0, 10, 0, 7));
        roomB->otdbeam_floor_edge_strip.Push (stripBeam (3, 0, 5, 0, 7));
        FloorEdgeStrips_Deduplicate (rooms);
        all = roomA->otdbeam_floor_edge_strip;
        for (const auto &b : roomB->otdbeam_floor_edge_strip)
            all.Push (b);
        check (close (coverageLength (all), 10) && close (coverageOverlap (all), 0),
               "contained strip leaves full single coverage");
        // Частичное перекрытие: поздняя лента подрезается, покрытие остаётся сплошным.
        rooms = dedupFixture ();
        roomA = rooms.GetPtr (zoneA);
        roomB = rooms.GetPtr (zoneB);
        roomA->otdbeam_floor_edge_strip.Push (stripBeam (0, 0, 10, 0, 7));
        roomB->otdbeam_floor_edge_strip.Push (stripBeam (8, 0, 14, 0, 7));
        FloorEdgeStrips_Deduplicate (rooms);
        all = roomA->otdbeam_floor_edge_strip;
        for (const auto &b : roomB->otdbeam_floor_edge_strip)
            all.Push (b);
        check (all.GetSize () == 2 && close (coverageLength (all), 14) && close (coverageOverlap (all), 0),
               "partial overlap is trimmed without gaps or duplicates");
        // Разные отметки пола: ленты на одной вертикали не дубль.
        rooms = dedupFixture ();
        roomA = rooms.GetPtr (zoneA);
        roomB = rooms.GetPtr (zoneB);
        roomA->otdbeam_floor_edge_strip.Push (stripBeam (0, 0, 4, 0, 7));
        roomB->otdbeam_floor_edge_strip.Push (stripBeam (4, 0, 0, 0, 7.1));
        FloorEdgeStrips_Deduplicate (rooms);
        check (roomA->otdbeam_floor_edge_strip.GetSize () + roomB->otdbeam_floor_edge_strip.GetSize () == 2,
               "strips at different elevations are kept");
        // Перпендикулярные ленты не на одной прямой.
        rooms = dedupFixture ();
        roomA = rooms.GetPtr (zoneA);
        roomB = rooms.GetPtr (zoneB);
        roomA->otdbeam_floor_edge_strip.Push (stripBeam (0, 0, 4, 0, 7));
        roomB->otdbeam_floor_edge_strip.Push (stripBeam (2, -2, 2, 2, 7));
        FloorEdgeStrips_Deduplicate (rooms);
        check (roomA->otdbeam_floor_edge_strip.GetSize () + roomB->otdbeam_floor_edge_strip.GetSize () == 2,
               "crossing strips on different lines are kept");
        // Внутризонные швы дедупликация не трогает — их разбирает сборщик по встречным рёбрам.
        rooms.Clear ();
        rooms.Add (zoneA, OtdRoom{});
        roomA = rooms.GetPtr (zoneA);
        roomA->otdbeam_floor_edge_strip.Push (stripBeam (0, 0, 4, 0, 7));
        roomA->otdbeam_floor_edge_strip.Push (stripBeam (4, 0, 0, 0, 7));
        FloorEdgeStrips_Deduplicate (rooms);
        check (roomA->otdbeam_floor_edge_strip.GetSize () == 2, "intra-zone seams stay untouched");
    }

    void TestFloorTopSurfaceExtensions () {
        using namespace Roombook;
        const auto check = [] (bool ok, const char *label) {
            DBtest (ok, "floor top surface " + GS::UniString (label));
        };
        const auto roomAt = [] (double reference, double above) {
            OtdRoom room;
            OtdSlab floor;
            floor.poly = Geometry::Polygon2D::Create (GS::Array<Point2D>{{0, 0}, {4, 0}, {4, 3}, {0, 3}}, 0)[0];
            floor.draw.type = Floor;
            floor.draw.base_type = API_SlabID;
            floor.draw.favorite.type = API_SlabID;
            floor.draw.favorite.name = "floor top fixture";
            floor.draw.favorite.thickness = .1;
            floor.draw.favorite.slab_above = above;
            floor.draw.favorite.slab_reference_valid = true;
            floor.zBottom = reference;
            room.otdslab.Push (floor);
            OtdWall wall;
            wall.geom.seg.begC = {0, 0, 0};
            wall.geom.seg.endC = {4, 0, 0};
            wall.geom.height = 3;
            wall.draw.type = Wall_Main;
            wall.draw.base_type = API_WallID;
            wall.draw.base_guid = APIGuidFromString ("{11111111-2222-3333-4444-555555555555}");
            wall.floor_core_offset_valid = true;
            wall.floor_core_offset = .1;
            room.otdwall.Push (wall);
            return room;
        };
        const auto areaIs = [] (const OtdRoom &room, double expected) {
            return room.otdslab.GetSize () == 1 && std::fabs (room.otdslab[0].poly.CalcArea () - expected) < 1e-8;
        };
        OtdOpening opening;
        opening.base_guid = APIGuidFromString ("{AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE}");
        opening.objLoc = 2;
        opening.width = 1;
        opening.height = 2;
        opening.base_reveal_width = .2;
        opening.base_frame_width = .1;
        API_SlabType settings = {};
        settings.modelElemStructureType = API_CompositeStructure;
        settings.thickness = .1;
        GS::Array<API_CWallComponent> layers;
        for (const double thickness : {.02, .06, .02}) {
            API_CWallComponent layer = {};
            layer.fillThick = thickness;
            layer.flagBits = thickness == .06 ? APICWallComp_Core : APICWallComp_Finish;
            layers.Push (layer);
        }
        const API_SlabReferencePlaneLocationID planes[] = {
            APISlabRefPlane_Top, APISlabRefPlane_CoreTop, APISlabRefPlane_CoreBottom, APISlabRefPlane_Bottom};
        const double offsets[] = {0, .02, .08, .1};
        for (Int32 plane = 0; plane < 4; ++plane) {
            settings.referencePlaneLocation = planes[plane];
            double above = 0, below = 0;
            check (Slab_GetReferenceOffsets (settings, layers, above, below) &&
                       std::fabs (above - offsets[plane]) < 1e-12,
                   "full composition resolves actual selected reference plane");
            // Top/CoreTop/CoreBottom/Bottom: один внешний верх при разных отметках привязки.
            for (const bool window : {false, true}) {
                auto room = roomAt (.05 - above, above);
                auto op = opening;
                op.is_window = window;
                op.zBottom = .05;
                const double expected = window ? 12.2 : 12.25;
                check (FloorContour_ExtendToOpening (room, room.otdwall[0], op) && areaIs (room, expected),
                       "opening intersects physical top even above zone datum");
                check (FloorContour_ExtendToOpening (room, room.otdwall[0], op) && areaIs (room, expected) &&
                           room.otdslab[0].zBottom == .05 - above,
                       "opening repeat keeps reference datum and contour");
                room = roomAt (.05 - above, above);
                op.zBottom = .051;
                check (FloorContour_ExtendToOpening (room, room.otdwall[0], op) && areaIs (room, 12),
                       "opening above physical top does not extend floor");
                room = roomAt (.05 - above, above);
                op.zBottom = -1;
                op.height = 1.05;
                check (FloorContour_ExtendToOpening (room, room.otdwall[0], op) && areaIs (room, 12),
                       "opening ending at physical top does not extend floor");
            }
            auto room = roomAt (.05 - above, above);
            check (FloorContours_ExtendToCore (room) && areaIs (room, 12.4),
                   "wall contact uses physical top, not lower reference plane");
            check (FloorContours_ExtendToCore (room) && areaIs (room, 12.4) && room.otdslab[0].zBottom == .05 - above,
                   "core repeat keeps reference datum and contour");
            room = roomAt (.05 - above, above);
            room.otdwall[0].openings.Push (opening);
            check (FloorContours_ExtendToCore (room) && areaIs (room, 12.3), "core skips opening at physical top");
            room = roomAt (.05 - above, above);
            room.otdwall[0].geom.height = .04;
            check (FloorContours_ExtendToCore (room) && areaIs (room, 12),
                   "wall ending below physical top is not a contact");
        }
        auto below = roomAt (-.15, .1);
        check (FloorContour_ExtendToOpening (below, below.otdwall[0], opening) && areaIs (below, 12) &&
                   FloorContours_ExtendToCore (below) && areaIs (below, 12),
               "physical top below wall and sill keeps contour");
        for (const bool core : {false, true}) {
            auto invalid = roomAt (-.05, .1);
            invalid.otdslab[0].draw.favorite.slab_reference_valid = false;
            const bool ok = core ? FloorContours_ExtendToCore (invalid)
                                 : FloorContour_ExtendToOpening (invalid, invalid.otdwall[0], opening);
            check (!ok && areaIs (invalid, 12), "unread reference offset keeps original contour and reports failure");
        }
        auto object = roomAt (.05, .1);
        object.otdslab[0].draw.favorite.type = API_ObjectID;
        auto raised = opening;
        raised.zBottom = .05;
        check (FloorContour_ExtendToOpening (object, object.otdwall[0], raised) && areaIs (object, 12),
               "GDL object keeps legacy zone-height gate");
    }

    void TestSlabReferenceElevation () {
        using namespace Roombook;
        const auto check = [] (bool passed, const char *name) {
            DBtest (passed, "slab reference elevation " + GS::UniString (name));
        };
        const auto close = [] (double actual, double expected) { return std::fabs (actual - expected) < 1e-12; };
        API_SlabType settings = {};
        settings.modelElemStructureType = API_CompositeStructure;
        settings.thickness = 0.37;
        settings.offsetFromTop = 1000;
        GS::Array<API_CWallComponent> layers;
        const double skinThicknesses[] = {0.02, 0.03, 0.12, 0.15, 0.05};
        for (Int32 i = 0; i < 5; ++i) {
            API_CWallComponent layer = {};
            layer.fillThick = skinThicknesses[i];
            layer.flagBits = i == 2 || i == 3 ? APICWallComp_Core : (i == 1 ? 0 : APICWallComp_Finish);
            layers.Push (layer);
        }
        const API_SlabReferencePlaneLocationID references[] = {
            APISlabRefPlane_Top, APISlabRefPlane_CoreTop, APISlabRefPlane_CoreBottom, APISlabRefPlane_Bottom};
        const double expectedAbove[] = {0, 0.05, 0.32, 0.37};
        const double expectedBelow[] = {0.37, 0.32, 0.05, 0};
        for (Int32 i = 0; i < 4; ++i) {
            settings.referencePlaneLocation = references[i];
            double above = -1, below = -1;
            check (Slab_GetReferenceOffsets (settings, layers, above, below) && close (above, expectedAbove[i]) &&
                       close (below, expectedBelow[i]),
                   "complete asymmetric composition uses selected plane and both core layers");
            check (settings.referencePlaneLocation == references[i] && settings.offsetFromTop == 1000,
                   "reference resolver does not write input or use output-only offset");
        }
        settings.modelElemStructureType = API_BasicStructure;
        for (const auto reference : references) {
            settings.referencePlaneLocation = reference;
            double above = 9, below = 9;
            const bool ok = Slab_GetReferenceOffsets (settings, {}, above, below);
            const bool supported = reference == APISlabRefPlane_Top || reference == APISlabRefPlane_Bottom;
            check (ok == supported && (supported ? close (above, reference == APISlabRefPlane_Top ? 0 : 0.37) &&
                                                       close (below, reference == APISlabRefPlane_Top ? 0.37 : 0)
                                                 : above == 0 && below == 0),
                   "Basic supports only Top/Bottom and refuses core without fallback");
        }
        settings.modelElemStructureType = API_CompositeStructure;
        GS::Array<API_CWallComponent> noCore = layers;
        for (auto &layer : noCore)
            layer.flagBits = 0;
        for (const auto reference : references) {
            settings.referencePlaneLocation = reference;
            double above = 9, below = 9;
            const bool ok = Slab_GetReferenceOffsets (settings, noCore, above, below);
            const bool supported = reference == APISlabRefPlane_Top || reference == APISlabRefPlane_Bottom;
            check (ok == supported && (supported || (above == 0 && below == 0)),
                   "no-core composition keeps external references without inventing a core");
        }
        for (Int32 coreAt = 0; coreAt < 2; ++coreAt) {
            GS::Array<API_CWallComponent> edgeCore;
            for (Int32 i = 0; i < 2; ++i) {
                API_CWallComponent layer = {};
                layer.fillThick = i == coreAt ? 0.20 : 0.17;
                layer.flagBits = i == coreAt ? APICWallComp_Core : APICWallComp_Finish;
                edgeCore.Push (layer);
            }
            settings.referencePlaneLocation = coreAt == 0 ? APISlabRefPlane_CoreTop : APISlabRefPlane_CoreBottom;
            double above = 9, below = 9;
            check (Slab_GetReferenceOffsets (settings, edgeCore, above, below) &&
                       close (above, coreAt == 0 ? 0 : 0.37) && close (below, coreAt == 0 ? 0.37 : 0),
                   "core at exterior boundary has zero outward distance");
        }
        settings.referencePlaneLocation = APISlabRefPlane_Top;
        for (const double invalidThickness :
             {0.0, -0.01, std::numeric_limits<double>::quiet_NaN (), std::numeric_limits<double>::infinity ()}) {
            settings.thickness = invalidThickness;
            double above = 9, below = 9;
            check (!Slab_GetReferenceOffsets (settings, layers, above, below) && above == 0 && below == 0,
                   "invalid total thickness clears both offsets");
        }
        settings.thickness = 0.37;
        for (Int32 badCase = 0; badCase < 5; ++badCase) {
            auto invalidLayers = layers;
            if (badCase == 0)
                invalidLayers.Clear ();
            else if (badCase == 1)
                invalidLayers[0].fillThick = 0;
            else if (badCase == 2)
                invalidLayers[0].fillThick = std::numeric_limits<double>::quiet_NaN ();
            else if (badCase == 3)
                invalidLayers[0].fillThick = -0.01;
            else
                invalidLayers[0].fillThick = 0.10;
            double above = 9, below = 9;
            check (!Slab_GetReferenceOffsets (settings, invalidLayers, above, below) && above == 0 && below == 0,
                   "missing/invalid/inconsistent full composition refuses without partial output");
        }
        settings.referencePlaneLocation = static_cast<API_SlabReferencePlaneLocationID> (999);
        double invalidAbove = 9, invalidBelow = 9;
        check (!Slab_GetReferenceOffsets (settings, layers, invalidAbove, invalidBelow) && invalidAbove == 0 &&
                   invalidBelow == 0,
               "unknown reference refuses explicitly");
        for (const TypeOtd role : {Floor, Ceil}) {
            for (const API_ElemTypeID base : {API_SlabID, API_ZoneID, API_MeshID}) {
                OtdSlab face;
                face.zBottom = 108.25;
                face.draw.type = role;
                face.draw.base_type = base;
                face.draw.favorite.type = API_SlabID;
                face.draw.favorite.name = "reference favorite";
                face.draw.favorite.thickness = 0.37;
                if (base == API_MeshID) {
                    face.draw.draw_type = API_RoofID;
                    face.slope_x = 0.75;
                    face.slope_y = -0.25;
                }
                double elevation = -1;
                check (OtdSlab_GetSkirtingElevation (face, elevation) && close (elevation, 108.25),
                       "Slab/Roof stays on selected calculation plane");
                face.draw.favorite.thickness = 1.2;
                check (OtdSlab_GetSkirtingElevation (face, elevation) && close (elevation, 108.25) &&
                           close (face.zBottom, 108.25),
                       "full thickness does not shift datum or mutate source");
            }
        }
        for (const TypeOtd role : {Floor, Ceil}) {
            for (const API_ElemTypeID base : {API_SlabID, API_ZoneID}) {
                OtdSlab object;
                object.zBottom = 108.25;
                object.draw.type = role;
                object.draw.base_type = base;
                object.draw.favorite.type = API_ObjectID;
                double elevation = 0;
                const double expected = role == Ceil ? 108.23 : (base == API_ZoneID ? 108.25 : 108.27);
                check (OtdSlab_GetSkirtingElevation (object, elevation) && close (elevation, expected),
                       "GDL object keeps legacy elevation contract");
            }
        }
        const double badValues[] = {std::numeric_limits<double>::quiet_NaN (),
                                    std::numeric_limits<double>::infinity ()};
        for (const double bad : badValues) {
            for (Int32 coordinate = 0; coordinate < 3; ++coordinate) {
                OtdSlab invalid;
                invalid.draw.favorite.type = API_SlabID;
                if (coordinate == 0)
                    invalid.zBottom = bad;
                else if (coordinate == 1)
                    invalid.slope_x = bad;
                else
                    invalid.slope_y = bad;
                double elevation = 100;
                check (!OtdSlab_GetSkirtingElevation (invalid, elevation) && elevation == 0,
                       "invalid datum/slope refuses and clears output");
            }
        }
    }

    void TestRoomSurfaceTransform () {
        const auto check = [&] (bool passed, const char *name) {
            DBtest (passed, "surface transform " + GS::UniString (name));
        };
        const auto close = [] (double actual, double expected) { return std::abs (actual - expected) < 1e-12; };
        const auto makeSurface = [] () {
            Roombook::RoomSurface surface;
            surface.normalLocal = {-1, 0, 1};
            const API_Coord3D points[2][4] = {{{0, 0, 0}, {2, 0, 2}, {2, 2, 2}, {0, 2, 0}},
                                              {{0.5, 0.5, 0.5}, {0.5, 1.5, 0.5}, {1.5, 1.5, 1.5}, {1.5, 0.5, 1.5}}};
            for (Int32 loop = 0; loop < 2; ++loop) {
                Roombook::RoomSurfaceContour contour;
                contour.hole = loop != 0;
                for (const API_Coord3D &point : points[loop]) {
                    Roombook::RoomSurfaceVertex vertex;
                    vertex.local = point;
                    contour.vertices.Push (vertex);
                }
                surface.contours.Push (contour);
            }
            return surface;
        };
        const API_Tranmat matrices[] = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}},
                                        {{2, 1, 0, 10, 0, 3, 0, -4, 0, 0, 4, 7}},
                                        {{0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0}},
                                        {{-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}}};
        const double unit = 1 / std::sqrt (2.0);
        const API_Coord3D expectedNormals[] = {
            {-unit, 0, unit}, {-6.0 / 7, 2.0 / 7, 3.0 / 7}, {0, -unit, unit}, {unit, 0, unit}};
        const char *names[] = {"identity", "scale/shear/translation", "rotation", "reflection"};
        for (Int32 i = 0; i < 4; ++i) {
            Roombook::RoomSurface surface = makeSurface ();
            check (Roombook::RoomSurface_Transform (matrices[i], surface), names[i]);
            check (surface.contours.GetSize () == 2 && !surface.contours[0].hole && surface.contours[1].hole &&
                       surface.contours[0].vertices.GetSize () == 4 && surface.contours[1].vertices.GetSize () == 4,
                   "contours and hole preserved");
            check (close (surface.normalWorld.x, expectedNormals[i].x) &&
                       close (surface.normalWorld.y, expectedNormals[i].y) &&
                       close (surface.normalWorld.z, expectedNormals[i].z),
                   "oriented inverse-transpose normal");
            bool onPlane = true;
            bool localPreserved = true;
            const Roombook::RoomSurface original = makeSurface ();
            for (UInt32 loop = 0; loop < surface.contours.GetSize (); ++loop) {
                for (UInt32 v = 0; v < surface.contours[loop].vertices.GetSize (); ++v) {
                    const Roombook::RoomSurfaceVertex &vertex = surface.contours[loop].vertices[v];
                    onPlane = onPlane &&
                              close (surface.normalWorld.x * vertex.world.x + surface.normalWorld.y * vertex.world.y +
                                         surface.normalWorld.z * vertex.world.z + surface.planeOffset,
                                     0);
                    const API_Coord3D &local = original.contours[loop].vertices[v].local;
                    localPreserved = localPreserved && vertex.local.x == local.x && vertex.local.y == local.y &&
                                     vertex.local.z == local.z;
                }
            }
            check (onPlane, "outer and hole on world plane");
            check (localPreserved, "local vertices unchanged");
            if (i == 1) {
                const API_Coord3D &world = surface.contours[0].vertices[1].world;
                check (close (world.x, 14) && close (world.y, -4) && close (world.z, 15) &&
                           close (surface.planeOffset, 47.0 / 7),
                       "affine world point and plane offset");
            }
        }
        API_Tranmat invalid = matrices[0];
        invalid.tmx[0] = 0;
        Roombook::RoomSurface surface = makeSurface ();
        check (!Roombook::RoomSurface_Transform (invalid, surface), "singular matrix rejected");
        invalid = matrices[0];
        invalid.tmx[3] = std::numeric_limits<double>::infinity ();
        surface = makeSurface ();
        check (!Roombook::RoomSurface_Transform (invalid, surface), "nonfinite matrix rejected");
        surface = makeSurface ();
        surface.normalLocal = {};
        check (!Roombook::RoomSurface_Transform (matrices[0], surface), "zero normal rejected");
        surface = makeSurface ();
        surface.contours[0].vertices[0].local.x = std::numeric_limits<double>::quiet_NaN ();
        check (!Roombook::RoomSurface_Transform (matrices[0], surface), "nonfinite vertex rejected");
        surface = makeSurface ();
        surface.contours.Clear ();
        check (!Roombook::RoomSurface_Transform (matrices[0], surface), "empty contours rejected");
        surface = makeSurface ();
        surface.contours[0].hole = true;
        check (!Roombook::RoomSurface_Transform (matrices[0], surface), "missing outer contour rejected");
        surface = makeSurface ();
        surface.contours[1].vertices.Clear ();
        check (!Roombook::RoomSurface_Transform (matrices[0], surface), "invalid hole rejected");
    }

    void TestRoomSurfacePartition () {
        using namespace Roombook;
        const auto check = [&] (bool passed, const char *name) {
            DBtest (passed, "surface partition " + GS::UniString (name));
        };

        CheckRoomAnalyticGeometry (check);
        CheckConnectedElementsCache (check);
        // CEILING_WALL_SECTION_CHECKS_BEGIN
        {
            const auto rect = [] (double x0, double y0, double x1, double y1) {
                return Geometry::Polygon2D::Create (GS::Array<Point2D>{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, 0)[0];
            };
            const auto one = [] (const Geometry::Polygon2D &poly) {
                Geometry::MultiPolygon2D result;
                result.Push (poly);
                return result;
            };
            const auto coverage = [] (const OtdRoom &room, double z) {
                Geometry::MultiPolygon2D result;
                for (const auto &slab : room.otdslab)
                    if (slab.draw.type == Ceil && std::fabs (slab.zBottom - z) < 1.e-8)
                        result.Push (slab.poly);
                result.Unify ();
                return result;
            };
            const auto equal = [] (const Geometry::MultiPolygon2D &a, const Geometry::MultiPolygon2D &b) {
                return Geometry::MultiPolygon2D::Substract (a, b).CalcArea () < 1.e-6 &&
                       Geometry::MultiPolygon2D::Substract (b, a).CalcArea () < 1.e-6;
            };
            const auto fixture = [&] () {
                OtdRoom room;
                room.isValid = true;
                room.has_ceil = true;
                OtdSlab floor;
                floor.poly = rect (0, 0, 8, 6);
                floor.draw.type = Floor;
                room.otdslab.Push (floor);
                OtdSlab ceiling = floor;
                ceiling.zBottom = 3;
                ceiling.draw.type = Ceil;
                ceiling.draw.base_type = API_ZoneID;
                ceiling.draw.base_guid = APIGuidFromString ("00000000-0000-0000-0000-000000003540");
                ceiling.draw.otd_guid = APIGuidFromString ("00000000-0000-0000-0000-000000003541");
                room.otdslab.Push (ceiling);
                return room;
            };
            CeilingWallSource source;
            SetElemTypeID (source.element.header, API_WallID);
            source.element.wall.type = APIWtyp_Normal;
            source.element.wall.profileType = APISect_Normal;
            source.element.wall.modelElemStructureType = API_BasicStructure;
            source.element.wall.begC = {4, 0};
            source.element.wall.endC = {4, 6};
            source.element.wall.thickness = .4;
            source.element.wall.offsetFromOutside = .2;
            source.element.wall.height = 4;
            auto expected = one (rect (0, 0, 3.8, 6));
            expected.Push (rect (4.2, 0, 8, 6));
            OtdRoom room = fixture ();
            check (CeilingContours_SubtractWalls (room, {source}), "ceiling interior wall section succeeds");
            check (room.otdslab.GetSize () == 3 && equal (coverage (room, 3), expected),
                   "ceiling splits at both full-thickness faces without boundary wall records");
            USize linked = 0;
            bool inherited = true;
            for (const auto &slab : room.otdslab)
                if (slab.draw.type == Ceil) {
                    linked += slab.draw.otd_guid != APINULLGuid ? 1 : 0;
                    inherited = inherited && slab.draw.base_guid == fixture ().otdslab[1].draw.base_guid;
                }
            check (linked == 1 && inherited, "ceiling split preserves owner and consumes existing GUID once");
            check (room.otdwall.IsEmpty () && room.otdslab[0].draw.type == Floor &&
                       equal (one (room.otdslab[0].poly), one (rect (0, 0, 8, 6))) && room.otdslab[0].zBottom == 0,
                   "ceiling cut does not add wall finishes or alter floor");
            check (CeilingContours_SubtractWalls (room, {source, source}) && room.otdslab.GetSize () == 3 &&
                       equal (coverage (room, 3), expected),
                   "ceiling repeated and duplicate wall subtraction is idempotent");
            source.element.wall.flipped = true;
            room = fixture ();
            check (CeilingContours_SubtractWalls (room, {source}) && equal (coverage (room, 3), expected),
                   "ceiling flipped centered section keeps both faces");
            source.element.wall.flipped = false;
            source.element.wall.offsetFromOutside = 0;
            expected = one (rect (0, 0, 4, 6));
            expected.Push (rect (4.4, 0, 8, 6));
            room = fixture ();
            check (CeilingContours_SubtractWalls (room, {source}) && equal (coverage (room, 3), expected),
                   "ceiling reference line is not assumed to be centered");
            source.element.wall.offsetFromOutside = .2;
            OtdOpening opening;
            opening.objLoc = 3;
            opening.width = 2;
            opening.zBottom = 2;
            opening.height = 2;
            source.openings.Push (opening);
            room = fixture ();
            check (CeilingContours_SubtractWalls (room, {source}) && room.otdslab.GetSize () == 2 &&
                       std::fabs (coverage (room, 3).CalcArea () - 46.4) < 1.e-6,
                   "ceiling passes through opening intersecting its plane");
            expected = one (rect (0, 0, 3.8, 6));
            expected.Push (rect (4.2, 0, 8, 6));
            expected.Push (rect (3.8, 2, 4.2, 4));
            check (equal (coverage (room, 3), expected), "ceiling opening keeps exact finite passage");
            for (const double lower : {3.5, 0.0}) {
                source.openings[0].zBottom = lower;
                room = fixture ();
                check (CeilingContours_SubtractWalls (room, {source}) && room.otdslab.GetSize () == 3 &&
                           std::fabs (coverage (room, 3).CalcArea () - 45.6) < 1.e-6,
                       "ceiling ignores opening above or below its plane");
            }
            source.openings.Clear ();
            for (const double base : {-2.0, 3.5}) {
                source.wallBase = base;
                if (base < 0)
                    source.element.wall.height = 4;
                room = fixture ();
                check (CeilingContours_SubtractWalls (room, {source}) && room.otdslab.GetSize () == 2 &&
                           equal (coverage (room, 3), one (rect (0, 0, 8, 6))),
                       "ceiling ignores wall completely below or above its plane");
            }
            source.wallBase = 0;
            source.element.wall.begC = {0, 3};
            source.element.wall.endC = {8, 3};
            expected = one (rect (0, 0, 8, 2.8));
            expected.Push (rect (0, 3.2, 8, 6));
            room = fixture ();
            check (CeilingContours_SubtractWalls (room, {source}) && equal (coverage (room, 3), expected),
                   "ceiling rotated wall retains full physical thickness");
            source.element.wall.begC = {4, 2};
            source.element.wall.endC = {4, 4};
            room = fixture ();
            check (CeilingContours_SubtractWalls (room, {source}) && room.otdslab.GetSize () == 2 &&
                       room.otdslab[1].poly.GetContourNum () == 2 &&
                       std::fabs (coverage (room, 3).CalcArea () - 47.2) < 1.e-6,
                   "ceiling short interior wall produces hole instead of artificial split");
            source.element.wall.begC = {4, 0};
            source.element.wall.endC = {4, 6};
            source.element.wall.thickness = 8;
            source.element.wall.offsetFromOutside = 4;
            room = fixture ();
            check (CeilingContours_SubtractWalls (room, {source}) && room.otdslab.GetSize () == 1 &&
                       room.otdslab[0].draw.type == Floor,
                   "ceiling fully covered by wall disappears without touching floor");
            source.element.wall.modelElemStructureType = API_ProfileStructure;
            source.profile.Push (rect (-.3, 0, .1, 2));
            source.profile.Push (rect (-.6, 2, .2, 4));
            room = fixture ();
            auto lowerCeiling = room.otdslab[1];
            lowerCeiling.zBottom = 1;
            lowerCeiling.draw.otd_guid = APINULLGuid;
            room.otdslab.Push (lowerCeiling);
            check (CeilingContours_SubtractWalls (room, {source}) &&
                       std::fabs (coverage (room, 1).CalcArea () - 45.6) < 1.e-6 &&
                       std::fabs (coverage (room, 3).CalcArea () - 43.2) < 1.e-6,
                   "ceiling profile is cut independently at each final slab elevation");
            source.element.wall.angle = .5;
            room = fixture ();
            check (!CeilingContours_SubtractWalls (room, {source}) && room.otdslab.GetSize () == 2 &&
                       equal (coverage (room, 3), one (rect (0, 0, 8, 6))),
                   "ceiling unsupported arc is not replaced by straight chord and refusal is atomic");
            source.element.wall.angle = 0;
            source.element.wall.modelElemStructureType = API_CompositeStructure;
            source.element.wall.thickness = .4;
            source.element.wall.offsetFromOutside = 0;
            source.element.wall.flipped = true;
            source.profile.Clear ();
            room = fixture ();
            expected = one (rect (0, 0, 3.6, 6));
            expected.Push (rect (4, 0, 8, 6));
            check (CeilingContours_SubtractWalls (room, {source}) && equal (coverage (room, 3), expected),
                   "ceiling flipped offset composite subtracts complete structure, not finish layers");
            source.element.wall.flipped = false;
            source.element.wall.offsetFromOutside = .2;
            CeilingWallSource cross = source;
            cross.element.wall.begC = {0, 3};
            cross.element.wall.endC = {8, 3};
            room = fixture ();
            expected = one (rect (0, 0, 3.8, 2.8));
            expected.Push (rect (4.2, 0, 8, 2.8));
            expected.Push (rect (0, 3.2, 3.8, 6));
            expected.Push (rect (4.2, 3.2, 8, 6));
            check (CeilingContours_SubtractWalls (room, {source, cross}) && room.otdslab.GetSize () == 5 &&
                       equal (coverage (room, 3), expected),
                   "ceiling X crossing unifies overlapping masks without double subtraction");
            cross.element.wall.begC = {4, 3};
            room = fixture ();
            expected = one (rect (0, 0, 3.8, 6));
            expected.Push (rect (4.2, 0, 8, 2.8));
            expected.Push (rect (4.2, 3.2, 8, 6));
            check (CeilingContours_SubtractWalls (room, {source, cross}) && room.otdslab.GetSize () == 4 &&
                       equal (coverage (room, 3), expected),
                   "ceiling T crossing keeps every connected remainder");
            room = fixture ();
            room.otdslab[1].poly = room.otdslab[1].poly.Substract (rect (1, 1, 2, 2))[0];
            expected = rect (0, 0, 3.8, 6).Substract (rect (1, 1, 2, 2));
            expected.Push (rect (4.2, 0, 8, 6));
            check (CeilingContours_SubtractWalls (room, {source}) && equal (coverage (room, 3), expected),
                   "ceiling subtraction preserves pre-existing zone hole");
            source.wallBase = 10;
            room = fixture ();
            room.otdslab[1].zBottom = 13;
            expected = one (rect (0, 0, 3.8, 6));
            expected.Push (rect (4.2, 0, 8, 6));
            check (CeilingContours_SubtractWalls (room, {source}) && equal (coverage (room, 13), expected),
                   "ceiling section uses absolute home-story elevation");
            source.wallBase = 0;
            source.element.wall.height = 3;
            room = fixture ();
            check (CeilingContours_SubtractWalls (room, {source}) && room.otdslab.GetSize () == 2 &&
                       equal (coverage (room, 3), one (rect (0, 0, 8, 6))),
                   "ceiling at wall top is not cut by a wall entirely below it");
            source.element.wall.height = 4;
            source.element.wall.profileType = APISect_Slanted;
            room = fixture ();
            check (!CeilingContours_SubtractWalls (room, {source}) && room.otdslab.GetSize () == 2,
                   "ceiling unsupported slant refuses without nominal vertical approximation");
            source.element.wall.profileType = APISect_Normal;
            room = fixture ();
            room.otdslab[1].slope_x = .1;
            check (CeilingContours_SubtractWalls (room, {source}) && room.otdslab.GetSize () == 2 &&
                       equal (coverage (room, 3), one (rect (0, 0, 8, 6))) && room.otdslab[1].slope_x == .1,
                   "ceiling horizontal subtraction does not alter inclined finishes");
            room = fixture ();
            source.element.wall.thickness = -1;
            check (!CeilingContours_SubtractWalls (room, {source}) && room.otdslab.GetSize () == 2,
                   "ceiling invalid wall section fails atomically");
        }
        // CEILING_WALL_SECTION_CHECKS_END
        {
            const API_Guid goodGuid = APIGuidFromString ("00000000-0000-0000-0000-000000000336");
            const API_Guid badGuid = APIGuidFromString ("00000000-0000-0000-0000-000000000337");
            const auto polygons = Geometry::Polygon2D::Create (GS::Array<Point2D>{{0, 0}, {4, 0}, {4, 3}, {0, 3}}, 0);
            OtdRoom good;
            good.zone_guid = goodGuid;
            good.poly.poly = polygons[0];
            good.zBottom = 10;
            good.height = 3;
            // complete по умолчанию false: синтетический снимок без ошибок остаётся допустимым.
            OtdRoom bad = good;
            bad.zone_guid = badGuid;
            bad.surfaceCandidates.errors.Push ({"candidate source geometry regression", APIERR_BADPARS});
            RoomSurfaceSource poison;
            poison.baseGuid = badGuid;
            poison.baseType = API_SlabID;
            bad.surfaceCandidates.sources.Push (poison);

            RoomProcessingContext reference;
            reference.roomsinfo.Add (goodGuid, good);
            GS::Array<API_Guid> referenceZones = {goodGuid};
            check (RoomProcessingContext_PreparePartitions (reference, referenceZones),
                   "error-free default candidate remains admitted");
            const auto &expected = reference.roomsinfo.Get (goodGuid).surfacePartition;
            check (expected.complete && expected.errors.IsEmpty () && expected.pieces.IsEmpty (),
                   "no-source rectangular room has complete empty partition");

            RoomProcessingContext mixed;
            mixed.roomsinfo.Add (badGuid, bad);
            mixed.roomsinfo.Add (goodGuid, good);
            GS::Array<API_Guid> mixedZones = {badGuid, goodGuid};
            check (RoomProcessingContext_PreparePartitions (mixed, mixedZones),
                   "candidate error rejects only affected zone before poison source read");
            check (!mixed.roomsinfo.ContainsKey (badGuid) && mixed.roomsinfo.ContainsKey (goodGuid) &&
                       mixedZones.GetSize () == 1 && mixedZones[0] == goodGuid,
                   "rejected zone absent from room writer and old-finish collection inputs");
            const auto &actual = mixed.roomsinfo.Get (goodGuid);
            check (actual.surfacePartition.complete == expected.complete && actual.surfacePartition.errors.IsEmpty () &&
                       actual.surfacePartition.pieces.IsEmpty () && actual.zone_guid == goodGuid &&
                       actual.zBottom == good.zBottom && actual.height == good.height &&
                       std::abs (actual.poly.poly.CalcArea () - good.poly.poly.CalcArea ()) < 1e-9,
                   "independent good room partition and zone geometry unchanged");

            RoomProcessingContext rejected;
            rejected.roomsinfo.Add (badGuid, bad);
            GS::Array<API_Guid> rejectedZones = {badGuid};
            check (!RoomProcessingContext_PreparePartitions (rejected, rejectedZones) &&
                       rejected.roomsinfo.IsEmpty () && rejectedZones.IsEmpty (),
                   "all candidate-error zones stop before writer with no cleanup targets");
        }
        {
            API_Element element = {};
            SetElemTypeID (element, API_WallID);
            element.header.guid = APIGuidFromString ("00000000-0000-0000-0000-000000000272");
            element.wall.type = APIWtyp_Normal;
            element.wall.profileType = APISect_Normal;
            element.wall.begC = {0, 0};
            element.wall.endC = {4, 0};
            element.wall.height = 3;
            element.wall.thickness = .3;
            element.wall.offsetFromOutside = .1;
            GS::Array<OtdWall> bases;
            RoomSurfaceSource prepared;
            check (OtdWall_BuildPreparedSource (element, 10, {}, bases, prepared) && bases.GetSize () == 4 &&
                       prepared.origin == RoomSurfaceOrigin::PreparedAnalytic &&
                       prepared.snapshot.bodies[0].surfaces.GetSize () == 6,
                   "production ordinary wall preparation");
            bool ownIndices = true;
            for (const auto &face : prepared.snapshot.bodies[0].surfaces)
                ownIndices = ownIndices && face.bodyIndex == 0 && face.polygonIndex == 0 &&
                             face.origin == RoomSurfaceOrigin::PreparedAnalytic && face.analyticFaceId > 0;
            check (ownIndices, "analytic provenance has no invented native indices");
            OtdOpening opening;
            opening.base_guid = APIGuidFromString ("00000000-0000-0000-0000-000000000273");
            opening.objLoc = 2;
            opening.width = 2;
            opening.height = 1;
            opening.lower = 1;
            bases.Clear ();
            check (OtdWall_BuildPreparedSource (element, 10, {opening}, bases, prepared) &&
                       bases[0].openings.GetSize () == 1 && bases[0].openings[0].base_guid == opening.base_guid &&
                       bases[1].openings[0].base_guid == opening.base_guid,
                   "opening GUID retained on both prepared sides");
            // Memo-контур касается только внутренней стороны стены, без торцов и внешней стороны.
            const auto wallFootprint =
                Geometry::Polygon2D::Create (GS::Array<Point2D>{{0, .1}, {4, .1}, {4, 3}, {0, 3}}, 0);
            const API_Guid wallZoneGuid = APIGuidFromString ("00000000-0000-0000-0000-000000000274");
            const auto partition = RoomSurfaces_Partition (wallZoneGuid, wallFootprint[0], 10, 13, {prepared});
            double matchedArea = 0;
            for (const auto &piece : partition.pieces) {
                if (piece.status == RoomSurfacePieceStatus::Matched)
                    matchedArea += piece.area;
            }
            check (partition.complete && std::abs (matchedArea - 10) < 1e-6,
                   "memo zone clips finite prepared wall minus opening");
            GS::Array<RoomSurfacePiece> grouped;
            GS::Array<OtdWall> finishes;
            bool adapted = SurfaceWallPieces_Group (partition.pieces, 0, grouped);
            for (const auto &piece : grouped)
                if (piece.status == RoomSurfacePieceStatus::Matched)
                    adapted = SurfaceWalls_Build (piece, 0, finishes) && adapted;
            bool realOpening = false;
            for (auto &finish : finishes) {
                adapted = SurfaceOpenings_Link (finish, bases) && adapted;
                for (const auto &op : finish.openings)
                    realOpening = realOpening || op.base_guid == opening.base_guid;
            }
            check (adapted && realOpening, "prepared wall reaches writer adapter with real opening ID");

            const auto checkCut = [&] (const GS::Array<OtdOpening> &cuts, double expected, const char *name) {
                GS::Array<OtdWall> cutBases;
                RoomSurfaceSource cutSource;
                bool ok = OtdWall_BuildPreparedSource (element, 10, cuts, cutBases, cutSource);
                const auto cutPartition = RoomSurfaces_Partition (wallZoneGuid, wallFootprint[0], 10, 13, {cutSource});
                double area = 0;
                for (const auto &piece : cutPartition.pieces)
                    if (piece.status == RoomSurfacePieceStatus::Matched)
                        area += piece.area;
                check (ok && cutPartition.complete && std::abs (area - expected) < 1e-6, name);
            };
            OtdOpening boundary = opening;
            boundary.lower = 0;
            boundary.height = 2;
            checkCut ({boundary}, 8, "production boundary opening");
            OtdOpening completeCut = opening;
            completeCut.width = 4;
            completeCut.height = 3;
            completeCut.lower = 0;
            checkCut ({completeCut}, 0, "production full opening cut");
            OtdOpening overlap = opening;
            overlap.base_guid = APIGuidFromString ("00000000-0000-0000-0000-000000000276");
            overlap.objLoc = 3;
            overlap.lower = .5;
            overlap.height = 2;
            checkCut ({opening, overlap}, 7, "production overlapping opening union");
            OtdWall overlapCut;
            overlapCut.surface_geometry = true;
            overlapCut.draw.base_guid = element.header.guid;
            overlapCut.geom.seg.begC = {0, .1, 10};
            overlapCut.geom.seg.endC = {4, .1, 10};
            overlapCut.geom.height = 3;
            OtdOpening combined;
            combined.objLoc = 2.5;
            combined.width = 3;
            combined.zBottom = 11;
            combined.height = 1;
            overlapCut.openings.Push (combined);
            GS::Array<OtdWall> overlapBases;
            RoomSurfaceSource overlapSource;
            check (OtdWall_BuildPreparedSource (element, 10, {opening, overlap}, overlapBases, overlapSource) &&
                       SurfaceOpenings_Link (overlapCut, overlapBases, true),
                   "overlap links without choosing fake owner");
            bool bothIds = false;
            for (const auto &cut : overlapCut.openings)
                bothIds =
                    bothIds || (cut.base_guid == APINULLGuid && cut.source_opening_guids.Contains (opening.base_guid) &&
                                cut.source_opening_guids.Contains (overlap.base_guid));
            check (bothIds, "overlap cell retains both real opening IDs");
            std::swap (element.wall.begC, element.wall.endC);
            bases.Clear ();
            check (OtdWall_BuildPreparedSource (element, 10, {}, bases, prepared) &&
                       std::abs (bases[0].geom.seg.begC.y + .1) < 1e-12,
                   "production reversed axis side");
            std::swap (element.wall.begC, element.wall.endC);
            element.wall.flipped = true;
            bases.Clear ();
            check (OtdWall_BuildPreparedSource (element, 10, {opening}, bases, prepared) &&
                       std::abs (bases[0].geom.seg.begC.y + .1) < 1e-12,
                   "production flipped wall side");
            element.wall.relativeTopStory = 1;
            bases.Clear ();
            check (OtdWall_BuildPreparedSource (element, 10, {opening}, bases, prepared) && bases.GetSize () == 4 &&
                       std::abs (bases[0].geom.height - element.wall.height) < 1e-12,
                   "top-linked wall retains resolved API height without native fallback");
            element.wall.relativeTopStory = 0;
            element.wall.modelElemStructureType = API_ProfileStructure;
            bases.Clear ();
            check (!OtdWall_BuildPreparedSource (element, 10, {}, bases, prepared) && bases.IsEmpty () &&
                       !prepared.snapshot.IsComplete (),
                   "profile explicitly requests cached native fallback");

            element = {};
            SetElemTypeID (element, API_SlabID);
            element.header.guid = APIGuidFromString ("00000000-0000-0000-0000-000000000275");
            element.slab.thickness = .3;
            element.slab.offsetFromTop = .2;
            const GS::Array<Point2D> coords = {{0, 0}, {4, 0}, {4, 3}, {0, 3}, {1, 1}, {1, 2}, {2, 2}, {2, 1}};
            GS::Array<PolyArcRec> arcs;
            const GS::Array<UIndex> ends = {3, 7};
            const auto polygons =
                Geometry::Polygon2D::Create (coords, arcs, ends, Geometry::PolyCreateFlags_IdxRefInContourEndFromZero);
            GS::Array<OtdSlab> slabBases;
            check (polygons.GetSize () == 1 &&
                       OtdSlab_BuildPreparedSource (element, 10, polygons[0], slabBases, prepared) &&
                       slabBases.GetSize () == 1 && std::abs (slabBases[0].zBottom - 9.9) < 1e-12 &&
                       std::abs (slabBases[0].reference_z - 10) < 1e-12 &&
                       std::abs (slabBases[0].poly.CalcArea () - 11) < 1e-6,
                   "production slab reference levels and original hole");
            bool hole = false;
            for (const auto &face : prepared.snapshot.bodies[0].surfaces)
                hole = hole || (face.normalWorld.z != 0 && face.contours.GetSize () == 2 && face.contours[1].hole);
            check (hole, "slab hole survives analytic contact surfaces");

            RoomSurface floorFace;
            floorFace.bodyIndex = floorFace.polygonIndex = 1;
            floorFace.normalWorld = {0, 0, -1};
            floorFace.planeOffset = 10;
            RoomSurfaceContour floorContour;
            for (const auto &point :
                 {API_Coord3D{-1, -1, 10}, API_Coord3D{5, -1, 10}, API_Coord3D{5, 4, 10}, API_Coord3D{-1, 4, 10}}) {
                RoomSurfaceVertex vertex;
                vertex.world = point;
                floorContour.vertices.Push (vertex);
            }
            floorFace.contours.Push (floorContour);
            RoomSurfaceSnapshot floorSnapshot;
            floorSnapshot.guid = wallZoneGuid;
            floorSnapshot.status = RoomSurfaceStatus::Extracted;
            RoomSurfaceBody floorBody;
            floorBody.surfaces.Push (floorFace);
            floorSnapshot.bodies.Push (floorBody);
            OtdSlab nominal;
            nominal.zBottom = 10;
            nominal.draw.material.smaterial = "material";
            GS::Array<OtdSlab> projectedBases;
            double rejected = 0;
            check (OtdSlab_BuildProjectedFinishes (floorSnapshot,
                                                   {prepared},
                                                   {element.header.guid},
                                                   Floor,
                                                   0,
                                                   projectedBases,
                                                   rejected,
                                                   &nominal,
                                                   true,
                                                   nullptr,
                                                   &slabBases) &&
                       projectedBases.GetSize () == 1 && std::abs (projectedBases[0].poly.CalcArea () - 11) < 1e-6 &&
                       std::abs (projectedBases[0].zBottom - 10.2) < 1e-12 &&
                       projectedBases[0].draw.material.smaterial == nominal.draw.material.smaterial,
                   "active prepared slab route preserves hole elevation material and by_slab");
            // Два полностью перекрывающихся основания: приоритет должен зависеть от отметки, не порядка GUID.
            const auto full = Geometry::Polygon2D::Create (GS::Array<Point2D>{{-1, -1}, {5, -1}, {5, 4}, {-1, 4}}, 0);
            if (!full.IsEmpty ()) {
                for (const auto type : {Floor, Ceil}) {
                    GS::Array<OtdSlab> bases;
                    GS::Array<RoomSurfaceSource> sources;
                    GS::Array<API_Guid> roles;
                    for (int i = 0; i < 2; ++i) {
                        API_Element candidate = element;
                        candidate.header.guid = APIGuidFromString (i == 0 ? "00000000-0000-0000-0000-000000000276"
                                                                          : "00000000-0000-0000-0000-000000000277");
                        candidate.slab.offsetFromTop = 0;
                        candidate.slab.thickness = type == Floor ? .5545 : .3;
                        RoomSurfaceSource source;
                        const double top = type == Floor ? (i == 0 ? 0 : -.4) : (i == 0 ? 3.6 : 3.8);
                        check (OtdSlab_BuildPreparedSource (candidate, top, full[0], bases, source),
                               "ordering regression prepared candidate");
                        sources.Push (source);
                        roles.Push (candidate.header.guid);
                    }
                    auto footprint = floorSnapshot;
                    footprint.bodies[0].surfaces[0].normalWorld.z = type == Floor ? -1 : 1;
                    const double originalBoundary = type == Floor ? 0 : 3;
                    for (bool reverse : {false, true}) {
                        const GS::Array<API_Guid> ordered = reverse ? GS::Array<API_Guid>{roles[1], roles[0]} : roles;
                        GS::Array<OtdSlab> finishes;
                        double rejectedArea = 0;
                        check (OtdSlab_BuildProjectedFinishes (footprint,
                                                               sources,
                                                               ordered,
                                                               type,
                                                               0,
                                                               finishes,
                                                               rejectedArea,
                                                               &nominal,
                                                               true,
                                                               nullptr,
                                                               &bases,
                                                               &originalBoundary) &&
                                   finishes.GetSize () == 1 && finishes[0].draw.base_guid == roles[0] &&
                                   std::abs (finishes[0].poly.CalcArea () - 30) < 1e-6 &&
                                   std::abs (finishes[0].zBottom - (type == Floor ? 0 : 3.3)) < 1e-6,
                               type == Floor ? "highest floor wins in both candidate orders"
                                             : "lowest admitted ceiling wins in both candidate orders");
                    }
                }
            }
            GS::Array<Point2D> curvedCoords = {{0, 0}, {4, 0}, {4, 3}, {0, 3}};
            PolyArcRec arc;
            arc.begIndex = 0;
            arc.endIndex = 1;
            arc.arcAngle = .4;
            arcs.Push (arc);
            const auto curved = Geometry::Polygon2D::Create (curvedCoords,
                                                             arcs,
                                                             GS::Array<UIndex>{3},
                                                             Geometry::PolyCreateFlags_IdxRefInContourEndFromZero |
                                                                 Geometry::PolyCreateFlags_IdxRefInArcFromZero);
            slabBases.Clear ();
            check (curved.GetSize () == 1 && OtdSlab_BuildPreparedSource (element, 10, curved[0], slabBases, prepared),
                   "curved slab analytic preparation");
            if (!slabBases.IsEmpty ()) {
                GS::Array<Point2D> copied;
                GS::Array<PolyArcRec> copiedArcs;
                GS::Array<UIndex> copiedEnds;
                GS::Array<Geometry::Polygon2D::ConstContourIterator> reversed;
                slabBases[0].poly.CopyPolygonData (
                    copied, copiedArcs, copiedEnds, reversed, Geometry::PolyCreateFlags_IdxRefInContourEndFromZero);
                check (!copiedArcs.IsEmpty (), "immutable slab base retains arcs for projection and writer");
            }
        }
        {
            API_Element column = {};
            SetElemTypeID (column.header, API_ColumnID);
            column.header.guid = APIGuidFromString ("00000000-0000-0000-0000-000000000051");
            column.column.nSegments = 1;
            column.column.nCuts = 2;
            column.column.nSchemes = 1;
            column.column.coreAnchor = 4;
            column.column.origoPos = {8, 9};
            column.column.bottomOffset = 1;
            column.column.height = 3;
            API_ColumnSegmentType segment = {};
            SetElemTypeID (segment.head, API_ColumnSegmentID);
            segment.head.guid = APIGuidFromString ("00000000-0000-0000-0000-000000000052");
            segment.owner = column.header.guid;
            segment.assemblySegmentData.modelElemStructureType = API_BasicStructure;
            segment.assemblySegmentData.isHomogeneous = true;
            segment.assemblySegmentData.nominalWidth = 2;
            segment.assemblySegmentData.nominalHeight = 4;
            RoomSurfaceSource prepared;
            const auto build = [&] (const API_Element &e, const API_ColumnSegmentType &s) {
                return OtdColumn_BuildPreparedSource (e, s, 10, prepared);
            };
            check (build (column, segment) && prepared.origin == RoomSurfaceOrigin::PreparedAnalytic &&
                       prepared.baseGuid == column.header.guid && prepared.geometryGuid == segment.head.guid &&
                       prepared.snapshot.guid == segment.head.guid && prepared.snapshot.IsComplete () &&
                       prepared.snapshot.bodies.GetSize () == 1 && prepared.snapshot.bodies[0].surfaces.GetSize () == 6,
                   "single rectangular column has six analytic faces and real segment provenance");
            if (!prepared.snapshot.bodies.IsEmpty ()) {
                Int32 expectedId = 0;
                for (const auto &face : prepared.snapshot.bodies[0].surfaces) {
                    bool valid = face.origin == RoomSurfaceOrigin::PreparedAnalytic && face.bodyIndex == 0 &&
                                 face.polygonIndex == 0 && face.analyticFaceId == ++expectedId &&
                                 face.contours.GetSize () == 1 && face.contours[0].vertices.GetSize () == 4;
                    for (const auto &vertex : face.contours[0].vertices) {
                        const auto &p = vertex.world;
                        valid = valid && p.x >= 7 && p.x <= 9 && p.y >= 7 && p.y <= 11 && p.z >= 11 && p.z <= 14 &&
                                std::fabs (face.normalWorld.x * p.x + face.normalWorld.y * p.y +
                                           face.normalWorld.z * p.z + face.planeOffset) <= 1e-6;
                    }
                    valid = valid && face.normalWorld.x * 8 + face.normalWorld.y * 9 + face.normalWorld.z * 12.5 +
                                             face.planeOffset <
                                         0;
                    check (valid, "analytic column face has outward normal and independent world bounds");
                }
            }
            const double left[] = {0, -1, -2, 0, -1, -2, 0, -1, -2};
            const double bottom[] = {-4, -4, -4, -2, -2, -2, 0, 0, 0};
            for (Int32 anchor = 0; anchor < 9; ++anchor) {
                for (Int32 turn = 0; turn < 2; ++turn) {
                    auto placed = column;
                    placed.column.origoPos = {0, 0};
                    placed.column.coreAnchor = static_cast<short> (anchor);
                    placed.column.axisRotationAngle = turn * std::acos (-1.0) / 2;
                    const bool built = build (placed, segment);
                    double xmin = 1e9, xmax = -1e9, ymin = 1e9, ymax = -1e9;
                    for (const auto &body : prepared.snapshot.bodies)
                        for (const auto &face : body.surfaces)
                            for (const auto &contour : face.contours)
                                for (const auto &vertex : contour.vertices) {
                                    xmin = std::min (xmin, vertex.world.x);
                                    xmax = std::max (xmax, vertex.world.x);
                                    ymin = std::min (ymin, vertex.world.y);
                                    ymax = std::max (ymax, vertex.world.y);
                                }
                    const double x0 = turn == 0 ? left[anchor] : -bottom[anchor] - 4;
                    const double y0 = turn == 0 ? bottom[anchor] : left[anchor];
                    check (built && std::fabs (xmin - x0) < 1e-6 &&
                               std::fabs (xmax - x0 - (turn == 0 ? 2 : 4)) < 1e-6 && std::fabs (ymin - y0) < 1e-6 &&
                               std::fabs (ymax - y0 - (turn == 0 ? 4 : 2)) < 1e-6,
                           "column SDK anchor grid and quarter-turn preserve finite placement");
                }
            }
            auto veneer = segment;
            veneer.venThick = .1;
            check (build (column, veneer) &&
                       std::fabs (prepared.snapshot.bodies[0].surfaces[0].contours[0].vertices[0].world.x - 6.9) < 1e-6,
                   "column veneer expands nominal core as in v1.77");
            auto linked = column;
            linked.column.relativeTopStory = 1;
            check (build (linked, segment), "linked column uses instance height without a new admission rejection");
            for (Int32 variant = 0; variant < 10; ++variant) {
                auto bad = column;
                auto badSegment = segment;
                switch (variant) {
                case 0:
                    bad.column.nSegments = 2;
                    break;
                case 1:
                    bad.column.isSlanted = true;
                    break;
                case 2:
                    bad.column.height = 0;
                    break;
                case 3:
                    bad.column.coreAnchor = 9;
                    break;
                case 4:
                    badSegment.assemblySegmentData.nominalWidth = 0;
                    break;
                case 5:
                    badSegment.assemblySegmentData.circleBased = true;
                    break;
                case 6:
                    badSegment.assemblySegmentData.modelElemStructureType = API_ProfileStructure;
                    break;
                case 7:
                    badSegment.assemblySegmentData.isHomogeneous = false;
                    break;
                case 8:
                    badSegment.venThick = -.01;
                    break;
                case 9:
                    badSegment.owner = APINULLGuid;
                    break;
                }
                check (!build (bad, badSegment) && !prepared.snapshot.IsComplete () &&
                           prepared.snapshot.bodies.IsEmpty (),
                       "unsupported single column rejects without publishing partial analytic geometry");
            }
        }
        const API_Guid zoneGuid = APIGuidFromString ("00000000-0000-0000-0000-000000000001");
        // Проверки построителя балки: параметры и нативные габариты сняты независимо.
        // Вертикальные срезы ниже синтетические, а не прочитанные из нативного memo.
        {
            API_Element beam = {};
            SetElemTypeID (beam.header, API_BeamID);
            beam.header.guid = APIGuidFromString ("00000000-0000-0000-0000-000000000061");
            beam.beam.nSegments = 1;
            beam.beam.nCuts = 2;
            beam.beam.nSchemes = 1;
            beam.beam.anchorPoint = 4;
            beam.beam.endC = {4, 0};
            API_BeamSegmentType beamSegment = {};
            SetElemTypeID (beamSegment.head, API_BeamSegmentID);
            beamSegment.head.guid = APIGuidFromString ("00000000-0000-0000-0000-000000000062");
            beamSegment.owner = beam.header.guid;
            beamSegment.assemblySegmentData.modelElemStructureType = API_BasicStructure;
            beamSegment.assemblySegmentData.isHomogeneous = true;
            beamSegment.assemblySegmentData.nominalWidth = .4;
            beamSegment.assemblySegmentData.nominalHeight = .8;
            API_ElementMemo beamMemo = {};
            beamMemo.assemblySegmentCuts = reinterpret_cast<API_AssemblySegmentCutData *> (
                BMAllocatePtr (2 * sizeof (API_AssemblySegmentCutData), ALLOCATE_CLEAR, 0));
            check (beamMemo.assemblySegmentCuts != nullptr, "beam fixture owns SDK-allocated cut pointer");
            if (beamMemo.assemblySegmentCuts != nullptr) {
                beamMemo.assemblySegmentCuts[0].cutType = APIAssemblySegmentCut_Vertical;
                beamMemo.assemblySegmentCuts[1].cutType = APIAssemblySegmentCut_Vertical;
                RoomSurfaceSource beamSource;
                const auto buildBeam =
                    [&] (const API_Element &e, const API_BeamSegmentType &s, const API_ElementMemo &m, double story) {
                        return OtdBeam_BuildPreparedSource (e, s, m, story, beamSource);
                    };
                const auto boundsEqual = [&] (const double *expected) {
                    double bounds[] = {1e100, 1e100, 1e100, -1e100, -1e100, -1e100};
                    for (const auto &body : beamSource.snapshot.bodies)
                        for (const auto &face : body.surfaces)
                            for (const auto &contour : face.contours)
                                for (const auto &vertex : contour.vertices) {
                                    const double xyz[] = {vertex.world.x, vertex.world.y, vertex.world.z};
                                    for (Int32 k = 0; k < 3; ++k) {
                                        bounds[k] = std::min (bounds[k], xyz[k]);
                                        bounds[k + 3] = std::max (bounds[k + 3], xyz[k]);
                                    }
                                }
                    for (Int32 k = 0; k < 6; ++k)
                        if (!std::isfinite (bounds[k]) || std::fabs (bounds[k] - expected[k]) > 1e-8)
                            return false;
                    return true;
                };

                struct NativeBeamBounds {
                    double x0, y0, x1, y1;
                    short anchor;
                    double offset, angle;
                    double bounds[6];
                };

                // Одиннадцать результатов API.Get3DBoundingBoxes скопированы без изменений, единицы — метры.
                const NativeBeamBounds native[] = {
                    {0.53177316656599116,
                     -7.8257431327330682,
                     4.5317731665659915,
                     -7.8257431327330682,
                     4,
                     0.0000000000000000,
                     0.0000000000000000,
                     {0.531773167, -8.025743133, -0.4, 4.531773167, -7.625743133, 0.4}},
                    {0.53177316656599116,
                     -10.135144209491571,
                     4.5317731665659915,
                     -10.135144209491571,
                     0,
                     0.0000000000000000,
                     0.0000000000000000,
                     {0.531773167, -10.535144209, -0.8, 4.531773167, -10.135144209, 0}},
                    {0.53177316656599083,
                     -12.198394581852247,
                     4.5317731665659915,
                     -12.198394581852247,
                     0,
                     0.14999999999999999,
                     0.0000000000000000,
                     {0.531773167, -12.448394582, -0.8, 4.531773167, -12.048394582, 0}},
                    {0.53177316656599050,
                     -13.796520999804436,
                     4.5317731665659906,
                     -13.796520999804436,
                     0,
                     0.14999999999999999,
                     0.52359877559829882,
                     {0.531773167, -14.392931161, -0.692820323, 4.531773167, -13.646521, 0.2}},
                    {7.6715509134357260,
                     -7.8257431327330682,
                     11.671550913435727,
                     -7.8257431327330682,
                     1,
                     0.0000000000000000,
                     0.0000000000000000,
                     {7.671550913, -8.025743133, -0.8, 11.671550913, -7.625743133, 0}},
                    {14.145442652825379,
                     -7.8257431327330682,
                     18.145442652825380,
                     -7.8257431327330682,
                     2,
                     0.0000000000000000,
                     0.0000000000000000,
                     {14.145442653, -7.825743133, -0.8, 18.145442653, -7.425743133, 0}},
                    {20.323385055557225,
                     -7.8257431327330682,
                     24.323385055557225,
                     -7.8257431327330682,
                     3,
                     0.0000000000000000,
                     0.0000000000000000,
                     {20.323385056, -8.225743133, -0.4, 24.323385056, -7.825743133, 0.4}},
                    {7.6715509134357260,
                     -9.9528789899610981,
                     11.671550913435727,
                     -9.9528789899610981,
                     5,
                     0.0000000000000000,
                     0.0000000000000000,
                     {7.671550913, -9.95287899, -0.4, 11.671550913, -9.55287899, 0.4}},
                    {14.145442652825379,
                     -9.9528789899610981,
                     18.145442652825380,
                     -9.9528789899610981,
                     7,
                     0.0000000000000000,
                     0.0000000000000000,
                     {14.145442653, -10.15287899, 0, 18.145442653, -9.75287899, 0.8}},
                    {20.323385055557225,
                     -9.9528789899610981,
                     24.323385055557225,
                     -9.9528789899610981,
                     6,
                     0.0000000000000000,
                     0.0000000000000000,
                     {20.323385056, -10.35287899, 0, 24.323385056, -9.95287899, 0.8}},
                    {7.6715509134357260,
                     -12.190995848435806,
                     11.671550913435727,
                     -12.190995848435806,
                     8,
                     0.0000000000000000,
                     0.0000000000000000,
                     {7.671550913, -12.190995848, 0, 11.671550913, -11.790995848, 0.8}},
                };
                for (const auto &fixture : native) {
                    auto placed = beam;
                    placed.beam.begC = {fixture.x0, fixture.y0};
                    placed.beam.endC = {fixture.x1, fixture.y1};
                    placed.beam.anchorPoint = fixture.anchor;
                    placed.beam.offset = fixture.offset;
                    placed.beam.profileAngle = fixture.angle;
                    const bool built = buildBeam (placed, beamSegment, beamMemo, 0);
                    check (built && boundsEqual (fixture.bounds), "beam replays independent native AABB");
                    bool valid = built && beamSource.baseGuid == beam.header.guid &&
                                 beamSource.baseType == API_BeamID &&
                                 beamSource.geometryGuid == beamSegment.head.guid &&
                                 beamSource.origin == RoomSurfaceOrigin::PreparedAnalytic &&
                                 beamSource.snapshot.guid == beamSegment.head.guid &&
                                 beamSource.snapshot.IsComplete () && beamSource.snapshot.bodies.GetSize () == 1;
                    const API_Coord3D center = {(fixture.bounds[0] + fixture.bounds[3]) / 2,
                                                (fixture.bounds[1] + fixture.bounds[4]) / 2,
                                                (fixture.bounds[2] + fixture.bounds[5]) / 2};
                    Int32 id = 0;
                    for (const auto &body : beamSource.snapshot.bodies) {
                        valid = valid && body.surfaces.GetSize () == 6;
                        for (const auto &face : body.surfaces) {
                            const auto &n = face.normalWorld;
                            valid = valid && face.origin == RoomSurfaceOrigin::PreparedAnalytic &&
                                    face.analyticFaceId == ++id && face.bodyIndex == 0 && face.polygonIndex == 0 &&
                                    face.contours.GetSize () == 1 && face.contours[0].vertices.GetSize () == 4 &&
                                    std::isfinite (face.planeOffset) && n.x == face.normalLocal.x &&
                                    n.y == face.normalLocal.y && n.z == face.normalLocal.z &&
                                    std::fabs (n.x * n.x + n.y * n.y + n.z * n.z - 1) < 1e-8 &&
                                    n.x * center.x + n.y * center.y + n.z * center.z + face.planeOffset < -1e-6;
                            if (face.contours.GetSize () == 1 && face.contours[0].vertices.GetSize () == 4) {
                                const auto &v = face.contours[0].vertices;
                                const API_Coord3D a = {v[1].world.x - v[0].world.x,
                                                       v[1].world.y - v[0].world.y,
                                                       v[1].world.z - v[0].world.z};
                                const API_Coord3D b = {v[2].world.x - v[1].world.x,
                                                       v[2].world.y - v[1].world.y,
                                                       v[2].world.z - v[1].world.z};
                                valid = valid && (a.y * b.z - a.z * b.y) * n.x + (a.z * b.x - a.x * b.z) * n.y +
                                                         (a.x * b.y - a.y * b.x) * n.z >
                                                     0;
                            }
                            for (const auto &contour : face.contours)
                                for (const auto &vertex : contour.vertices) {
                                    const auto &p = vertex.world;
                                    valid = valid && std::isfinite (p.x) && std::isfinite (p.y) &&
                                            std::isfinite (p.z) &&
                                            std::fabs (n.x * p.x + n.y * p.y + n.z * p.z + face.planeOffset) < 1e-8 &&
                                            p.x == vertex.local.x && p.y == vertex.local.y && p.z == vertex.local.z;
                                }
                        }
                    }
                    check (valid && id == 6, "beam six complete outward analytic faces retain provenance and planes");
                }
                // Синтетические проверки математики, не нативная приёмка других форм и направлений.
                const double synthetic[][6] = {{0, -.2, 11.6, 4, .2, 12.4},
                                               {-.2, 0, 11.6, .2, 4, 12.4},
                                               {0, -.2, 11.6, 4, .2, 12.4},
                                               {-.2, 0, 11.6, .2, 4, 12.4}};
                for (Int32 direction = 0; direction < 4; ++direction) {
                    auto placed = beam;
                    placed.beam.level = 2;
                    if (direction == 1)
                        placed.beam.endC = {0, 4};
                    if (direction == 2) {
                        placed.beam.begC = {4, 0};
                        placed.beam.endC = {0, 0};
                    }
                    if (direction == 3) {
                        placed.beam.begC = {0, 4};
                        placed.beam.endC = {0, 0};
                    }
                    check (buildBeam (placed, beamSegment, beamMemo, 10) && boundsEqual (synthetic[direction]),
                           "synthetic beam axis direction and home-story elevation");
                }
                auto diagonal = beam;
                diagonal.beam.endC = {3, 4};
                diagonal.beam.offset = .15;
                const double diagonalBounds[] = {-.28, -.03, -.4, 3.04, 4.21, .4};
                check (buildBeam (diagonal, beamSegment, beamMemo, 0) && boundsEqual (diagonalBounds),
                       "synthetic diagonal uses normalized axis and transverse offset");
                auto flipped = beam;
                flipped.beam.isFlipped = true;
                const double basicBounds[] = {0, -.2, -.4, 4, .2, .4};
                check (buildBeam (flipped, beamSegment, beamMemo, 0) && boundsEqual (basicBounds),
                       "SDK isFlipped does not mirror BASIC section");
                const double nan = std::numeric_limits<double>::quiet_NaN ();
                const double inf = std::numeric_limits<double>::infinity ();
                for (Int32 variant = 0; variant < 32; ++variant) {
                    auto bad = beam;
                    auto badSegment = beamSegment;
                    auto badMemo = beamMemo;
                    double story = 0;
                    switch (variant) {
                    case 0:
                        bad.header.guid = APINULLGuid;
                        break;
                    case 1:
                        SetElemTypeID (bad.header, API_ColumnID);
                        break;
                    case 2:
                        badSegment.head.guid = APINULLGuid;
                        break;
                    case 3:
                        SetElemTypeID (badSegment.head, API_ColumnSegmentID);
                        break;
                    case 4:
                        badSegment.owner = APINULLGuid;
                        break;
                    case 5:
                        bad.beam.nSegments = 2;
                        break;
                    case 6:
                        badSegment.assemblySegmentData.modelElemStructureType = API_ProfileStructure;
                        break;
                    case 7:
                        badSegment.assemblySegmentData.circleBased = true;
                        break;
                    case 8:
                        badSegment.assemblySegmentData.isHomogeneous = false;
                        break;
                    case 9:
                        badSegment.assemblySegmentData.profileType = APICSect_Poly;
                        break;
                    case 10:
                        bad.beam.beamShape = API_HorizontallyCurvedBeam;
                        break;
                    case 11:
                        bad.beam.beamShape = API_VerticallyCurvedBeam;
                        break;
                    case 12:
                        bad.beam.isSlanted = true;
                        break;
                    case 13:
                        bad.beam.curveAngle = .1;
                        break;
                    case 14:
                        bad.beam.verticalCurveHeight = .1;
                        break;
                    case 15:
                        bad.beam.slantAngle = .1;
                        break;
                    case 16:
                        bad.beam.anchorPoint = -1;
                        break;
                    case 17:
                        bad.beam.anchorPoint = 9;
                        break;
                    case 18:
                        badSegment.assemblySegmentData.nominalWidth = 0;
                        break;
                    case 19:
                        badSegment.assemblySegmentData.nominalHeight = -1;
                        break;
                    case 20:
                        badSegment.assemblySegmentData.nominalWidth = nan;
                        break;
                    case 21:
                        bad.beam.endC = bad.beam.begC;
                        break;
                    case 22:
                        bad.beam.endC.x = inf;
                        break;
                    case 23:
                        bad.beam.begC.y = nan;
                        break;
                    case 24:
                        bad.beam.level = nan;
                        break;
                    case 25:
                        bad.beam.offset = inf;
                        break;
                    case 26:
                        bad.beam.profileAngle = nan;
                        break;
                    case 27:
                        story = inf;
                        break;
                    case 28:
                        story = 1e308;
                        bad.beam.level = 1e308;
                        break;
                    case 29:
                        bad.beam.begC.x = -1e308;
                        bad.beam.endC.x = 1e308;
                        break;
                    case 30:
                        bad.beam.begC.y = bad.beam.endC.y = 1e100;
                        break;
                    case 31:
                        bad.beam.nCuts = 1;
                        break;
                    }
                    check (buildBeam (beam, beamSegment, beamMemo, 0), "beam guard starts with populated output");
                    check (!buildBeam (bad, badSegment, badMemo, story) && beamSource.baseGuid == APINULLGuid &&
                               beamSource.geometryGuid == APINULLGuid && !beamSource.snapshot.IsComplete () &&
                               beamSource.snapshot.bodies.IsEmpty (),
                           "invalid beam atomically resets output");
                }
                for (Int32 end = 0; end < 2; ++end) {
                    for (const auto cut : {APIAssemblySegmentCut_Horizontal, APIAssemblySegmentCut_Custom}) {
                        beamMemo.assemblySegmentCuts[end].cutType = cut;
                        for (const double angle : {0.0, nan, inf, -inf}) {
                            beamMemo.assemblySegmentCuts[end].customAngle = angle;
                            check (!buildBeam (beam, beamSegment, beamMemo, 0) && beamSource.snapshot.bodies.IsEmpty (),
                                   "non-vertical end cut cannot silently become square");
                        }
                    }
                    beamMemo.assemblySegmentCuts[end].cutType = APIAssemblySegmentCut_Vertical;
                    // SDK25 использует customAngle только для Custom, не для Vertical.
                    for (const double angle : {0.37, nan, inf, -inf}) {
                        beamMemo.assemblySegmentCuts[end].customAngle = angle;
                        check (buildBeam (beam, beamSegment, beamMemo, 0) && boundsEqual (basicBounds),
                               "vertical end cut ignores inactive customAngle");
                    }
                    beamMemo.assemblySegmentCuts[end].customAngle = 0;
                }
                auto missingCuts = beamMemo;
                missingCuts.assemblySegmentCuts = nullptr;
                check (!buildBeam (beam, beamSegment, missingCuts, 0), "unread end cuts rejected");
                auto shortCuts = beamMemo;
                shortCuts.assemblySegmentCuts = reinterpret_cast<API_AssemblySegmentCutData *> (
                    BMAllocatePtr (sizeof (API_AssemblySegmentCutData), ALLOCATE_CLEAR, 0));
                check (shortCuts.assemblySegmentCuts != nullptr && !buildBeam (beam, beamSegment, shortCuts, 0),
                       "short SDK cut allocation rejected before indexing");
                BMpFree (reinterpret_cast<GSPtr> (shortCuts.assemblySegmentCuts));
                beamMemo.beamHoles =
                    reinterpret_cast<API_Beam_Hole **> (BMAllocateHandle (sizeof (API_Beam_Hole), ALLOCATE_CLEAR, 0));
                check (beamMemo.beamHoles != nullptr && !buildBeam (beam, beamSegment, beamMemo, 0) &&
                           beamSource.snapshot.bodies.IsEmpty (),
                       "nonempty hole handle rejects uncut prism");
                BMhFree (reinterpret_cast<GSHandle> (beamMemo.beamHoles));
                beamMemo.beamHoles = nullptr;
                check (buildBeam (beam, beamSegment, beamMemo, 0), "caller memo remains reusable after guards");
                BMpFree (reinterpret_cast<GSPtr> (beamMemo.assemblySegmentCuts));
                beamMemo.assemblySegmentCuts = nullptr;
                check (boundsEqual (basicBounds) && beamSource.snapshot.IsComplete (),
                       "prepared beam owns vertices after caller frees memo");
            }
            BMpFree (reinterpret_cast<GSPtr> (beamMemo.assemblySegmentCuts));
        }
        // Конец проверок построителя балки.

        const API_Guid baseA = APIGuidFromString ("00000000-0000-0000-0000-000000000002");
        const API_Guid baseB = APIGuidFromString ("00000000-0000-0000-0000-000000000003");
        const API_Guid segment = APIGuidFromString ("00000000-0000-0000-0000-000000000004");
        const auto rectangle = [] (double x0, double x1, double y0, double y1, double normal) {
            RoomSurface surface;
            surface.bodyIndex = 1;
            surface.polygonIndex = 1;
            surface.normalLocal = {0, 0, normal};
            surface.normalWorld = surface.normalLocal;
            RoomSurfaceContour contour;
            for (const API_Coord3D &p :
                 {API_Coord3D{x0, y0, 0}, API_Coord3D{x1, y0, 0}, API_Coord3D{x1, y1, 0}, API_Coord3D{x0, y1, 0}}) {
                RoomSurfaceVertex vertex;
                vertex.local = p;
                vertex.world = p;
                contour.vertices.Push (vertex);
            }
            surface.contours.Push (contour);
            return surface;
        };
        const auto snapshot = [] (API_Guid guid, const RoomSurface &surface) {
            RoomSurfaceSnapshot result;
            result.guid = guid;
            result.status = RoomSurfaceStatus::Extracted;
            RoomSurfaceBody body;
            body.index = 1;
            body.surfaces.Push (surface);
            result.bodies.Push (body);
            return result;
        };
        const auto source = [&] (API_Guid guid, const RoomSurface &surface, API_ElemTypeID type = API_WallID) {
            RoomSurfaceSource result;
            result.baseGuid = guid;
            result.baseType = type;
            result.geometryGuid = guid;
            result.snapshot = snapshot (guid, surface);
            return result;
        };
        const auto area = [] (const RoomSurfacePartition &partition, RoomSurfacePieceStatus status) {
            double result = 0;
            for (const auto &piece : partition.pieces)
                if (piece.status == status)
                    result += piece.area;
            return result;
        };
        const auto closeArea = [] (double a, double b) { return std::fabs (a - b) <= 1e-6; };
        {
            const auto memo = Geometry::Polygon2D::Create (GS::Array<Point2D>{{0, 0}, {4, 0}, {4, 3}, {0, 3}},
                                                           GS::Array<PolyArcRec>{},
                                                           GS::Array<UIndex>{3},
                                                           Geometry::PolyCreateFlags_IdxRefInContourEndFromZero);
            const auto vertical = [&] (double x0, double x1, double y, double z0, double z1) {
                auto face = rectangle (x0, x1, z0, z1, 1);
                face.normalWorld = face.normalLocal = {0, -1, 0};
                face.planeOffset = y;
                for (auto &vertex : face.contours[0].vertices) {
                    vertex.world = {vertex.world.x, y, vertex.world.y};
                    vertex.local = vertex.world;
                }
                return face;
            };
            auto column = source (baseA, vertical (-1, 5, 1, -1, 4), API_ColumnID);
            auto contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {column});
            check (contact.complete && contact.pieces.GetSize () == 1 &&
                       closeArea (area (contact, RoomSurfacePieceStatus::Matched), 12),
                   "memo partition clips an internal column in XY and Z without a zone body");
            if (!contact.pieces.IsEmpty ()) {
                const auto &piece = contact.pieces[0];
                check (piece.baseGuid == baseA && piece.baseType == API_ColumnID && piece.sources.GetSize () == 1 &&
                           piece.sources[0].geometryGuid == baseA && closeArea (piece.normal.y, 1) &&
                           closeArea (piece.planeOffset, -1),
                       "memo contact keeps source provenance and room-to-base normal, not invented zone IDs");
            }
            auto duplicate = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {column, column});
            check (duplicate.complete && duplicate.pieces.GetSize () == 1 &&
                       duplicate.pieces[0].sources.GetSize () == 1,
                   "memo duplicate key does not duplicate a contact");
            auto conflicting = column;
            conflicting.snapshot.bodies[0].surfaces[0] = vertical (0, 1, 1, 0, 3);
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {column, conflicting});
            check (!contact.complete && !contact.errors.IsEmpty () && contact.pieces.IsEmpty (),
                   "memo conflicting key is rejected as a whole");
            column = source (baseA, vertical (0, 3, 1, 0, 3), API_ColumnID);
            auto wall = source (baseB, vertical (1, 4, 1, 0, 3));
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {column, wall});
            const auto reverseContact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {wall, column});
            check (contact.complete && reverseContact.complete &&
                       closeArea (area (contact, RoomSurfacePieceStatus::Ambiguous), 6) &&
                       closeArea (area (contact, RoomSurfacePieceStatus::Matched), 6) &&
                       closeArea (area (reverseContact, RoomSurfacePieceStatus::Ambiguous), 6),
                   "memo overlay keeps ordinary-wall ambiguity before writer filtering in either order");
            const auto leftColumn = source (baseA, vertical (0, 1, 1, 0, 3), API_ColumnID);
            auto rightFace = vertical (3, 4, 1, 0, 3);
            rightFace.normalWorld = rightFace.normalLocal = {0, 1, 0};
            rightFace.planeOffset = -1;
            const auto rightColumn = source (baseB, rightFace, API_ColumnID);
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {leftColumn, rightColumn});
            bool ownNormals = contact.complete && contact.pieces.GetSize () == 2;
            for (const auto &piece : contact.pieces)
                ownNormals = ownNormals && piece.status == RoomSurfacePieceStatus::Matched &&
                             closeArea (piece.normal.y, piece.baseGuid == baseA ? 1 : -1) &&
                             closeArea (piece.planeOffset, piece.baseGuid == baseA ? -1 : 1);
            check (ownNormals, "disjoint coplanar contacts use their own owner normal, not the seed normal");
            const auto outsideSeed = source (baseA, vertical (-3, -2, 1, 0, 3), API_ColumnID);
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {outsideSeed, rightColumn});
            check (contact.complete && contact.pieces.GetSize () == 1 && contact.pieces[0].baseGuid == baseB &&
                       closeArea (contact.pieces[0].normal.y, -1),
                   "an empty seed clip does not set another owner contact normal");
            auto reverseOwnerFace = leftColumn;
            reverseOwnerFace.geometryGuid = reverseOwnerFace.snapshot.guid = baseB;
            reverseOwnerFace.snapshot.bodies[0].surfaces[0].normalWorld = {0, 1, 0};
            reverseOwnerFace.snapshot.bodies[0].surfaces[0].normalLocal = {0, 1, 0};
            reverseOwnerFace.snapshot.bodies[0].surfaces[0].planeOffset = -1;
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {leftColumn, reverseOwnerFace, rightColumn});
            check (!contact.complete && !contact.errors.IsEmpty () && contact.pieces.GetSize () == 1 &&
                       contact.pieces[0].baseGuid == baseB && closeArea (contact.pieces[0].normal.y, -1),
                   "opposite normals of one owner reject only the conflicting contact");
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {leftColumn, rightColumn, reverseOwnerFace});
            check (!contact.complete && contact.pieces.GetSize () == 1 &&
                       closeArea (area (contact, RoomSurfacePieceStatus::Matched), 3),
                   "owner normal conflicts are independent of source order");
            auto internalCap = source (baseA, rectangle (0, 4, 0, 3, 1), API_ColumnID);
            for (auto &vertex : internalCap.snapshot.bodies[0].surfaces[0].contours[0].vertices)
                vertex.world.z = vertex.local.z = 1.5;
            internalCap.snapshot.bodies[0].surfaces[0].planeOffset = -1.5;
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {internalCap});
            check (contact.complete && contact.pieces.IsEmpty (), "internal horizontal column cap remains unfinished");
            auto boundaryCap = source (baseA, rectangle (0, 4, 0, 3, 1), API_ColumnID);
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {boundaryCap});
            check (contact.complete && contact.pieces.GetSize () == 1 && contact.pieces[0].normal.z == -1 &&
                       closeArea (contact.pieces[0].area, 12),
                   "column cap at zone bottom keeps floor contact orientation");
            const auto holedMemo = Geometry::Polygon2D::Create (
                GS::Array<Point2D>{{0, 0}, {4, 0}, {4, 3}, {0, 3}, {1, .5}, {1, 2.5}, {3, 2.5}, {3, .5}},
                GS::Array<PolyArcRec>{},
                GS::Array<UIndex>{3, 7},
                Geometry::PolyCreateFlags_IdxRefInContourEndFromZero);
            column = source (baseA, vertical (0, 4, 1, 0, 3), API_ColumnID);
            contact = RoomSurfaces_Partition (zoneGuid, holedMemo[0], 0, 3, {column});
            check (contact.complete && contact.pieces.GetSize () == 2 &&
                       closeArea (area (contact, RoomSurfacePieceStatus::Matched), 6),
                   "memo hole creates separate finite contacts rather than a bounding rectangle");
            auto slope = vertical (0, 3, 0, -1, 4);
            const double normalLength = std::sqrt (1.25);
            slope.normalWorld = slope.normalLocal = {1 / normalLength, 0, -.5 / normalLength};
            slope.planeOffset = -.5 / normalLength;
            for (auto &vertex : slope.contours[0].vertices) {
                const double y = vertex.world.x, z = vertex.world.z;
                vertex.world = {.5 + .5 * z, y, z};
                vertex.local = vertex.world;
            }
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {source (baseA, slope, API_ColumnID)});
            check (contact.complete && closeArea (area (contact, RoomSurfacePieceStatus::Matched), 9 * normalLength),
                   "inclined column face is clipped in its true plane and by zone Z");
            auto invalid = column;
            invalid.snapshot.status = RoomSurfaceStatus::ReadError;
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {invalid, wall});
            check (!contact.complete && !contact.errors.IsEmpty () &&
                       closeArea (area (contact, RoomSurfacePieceStatus::Matched), 9),
                   "bad memo source does not suppress an independent good source");
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 0, 3, {});
            check (contact.complete && contact.errors.IsEmpty () && contact.pieces.IsEmpty (),
                   "valid empty memo contacts are complete without unmatched zone-shell pieces");
            contact = RoomSurfaces_Partition (zoneGuid, memo[0], 3, 0, {column});
            check (!contact.complete && !contact.errors.IsEmpty () && contact.pieces.IsEmpty (),
                   "memo partition rejects reversed zone elevations");
        }
        const auto zone = Geometry::Polygon2D::Create (GS::Array<Point2D>{{0, 0}, {4, 0}, {4, 3}, {0, 3}}, 0)[0];
        GS::Array<RoomSurfaceSource> sources;
        auto result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && result.pieces.IsEmpty (), "no candidates create no memo contacts");
        sources.Push (source (baseA, rectangle (0, 2, 0, 3, -1)));
        sources.Push (source (baseB, rectangle (2, 4, 0, 3, -1), API_BeamID));
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && result.pieces.GetSize () == 2 &&
                   closeArea (area (result, RoomSurfacePieceStatus::Matched), 12) &&
                   closeArea (area (result, RoomSurfacePieceStatus::Ambiguous), 0),
               "adjacent wall and beam split the face");
        bool beamFound = false;
        for (const auto &piece : result.pieces)
            beamFound =
                beamFound || (piece.baseGuid == baseB && piece.baseType == API_BeamID && closeArea (piece.area, 6));
        check (beamFound, "beam ownership survives partition");
        GS::Array<RoomSurfaceSource> reversed;
        reversed.Push (sources[1]);
        reversed.Push (sources[0]);
        const auto reordered = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, reversed);
        bool same = reordered.complete && result.pieces.GetSize () == reordered.pieces.GetSize ();
        for (UIndex i = 0; same && i < result.pieces.GetSize (); ++i)
            same = result.pieces[i].baseGuid == reordered.pieces[i].baseGuid &&
                   closeArea (result.pieces[i].area, reordered.pieces[i].area);
        check (same, "candidate order does not change ownership or area");
        sources[0] = source (baseA, rectangle (0, 3, 0, 3, -1));
        sources[1] = source (baseB, rectangle (1, 4, 0, 3, -1));
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && closeArea (area (result, RoomSurfacePieceStatus::Ambiguous), 6) &&
                   closeArea (area (result, RoomSurfacePieceStatus::Matched), 6),
               "overlapping bases remain explicitly ambiguous");
        bool noChosenOwner = true;
        for (const auto &piece : result.pieces)
            if (piece.status == RoomSurfacePieceStatus::Ambiguous)
                noChosenOwner = noChosenOwner && piece.baseGuid == APINULLGuid && piece.sources.GetSize () == 2;
        check (noChosenOwner, "ambiguous contact never chooses the first base");
        sources.Clear ();
        sources.Push (source (baseA, rectangle (0, 1, 0, 3, -1)));
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && closeArea (area (result, RoomSurfacePieceStatus::Matched), 3),
               "partial contact emits only its finite area");
        sources[0] = source (baseA, rectangle (6, 7, 0, 3, -1));
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && result.pieces.IsEmpty (), "coplanar distant face is not a contact");
        sources[0] = source (baseA, rectangle (4, 5, 0, 3, -1));
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && result.pieces.IsEmpty (), "edge-only contact has no area");
        sources[0] = source (baseA, rectangle (0, 4, 0, 3, 1));
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && closeArea (area (result, RoomSurfacePieceStatus::Matched), 12),
               "coplanar same-normal face inside the room covers the finish");
        auto distant = rectangle (0, 4, 0, 3, -1);
        for (auto &vertex : distant.contours[0].vertices) {
            vertex.world.z = 2e-4;
            vertex.local.z = 2e-4;
        }
        distant.planeOffset = 2e-4;
        sources[0] = source (baseA, distant);
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && result.pieces.IsEmpty (), "plane distance beyond tolerance is not accepted");
        sources[0] = source (baseA, rectangle (0, 4, 0, 3, -1));
        sources.Push (sources[0]);
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && result.pieces.GetSize () == 1 && result.pieces[0].sources.GetSize () == 1 &&
                   closeArea (area (result, RoomSurfacePieceStatus::Matched), 12),
               "duplicate source does not duplicate its claim");
        sources.Clear ();
        sources.Push (source (baseA, rectangle (0, 2, 0, 3, -1), API_ColumnID));
        auto second = source (baseA, rectangle (2, 4, 0, 3, -1), API_ColumnID);
        second.geometryGuid = segment;
        second.snapshot.guid = segment;
        sources.Push (second);
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        bool segmentsRetained = false;
        for (const auto &piece : result.pieces)
            for (const auto &face : piece.sources)
                segmentsRetained = segmentsRetained || face.geometryGuid == segment;
        check (result.complete && result.pieces.GetSize () == 2 &&
                   closeArea (area (result, RoomSurfacePieceStatus::Matched), 12) && segmentsRetained,
               "segments retain parent ownership and geometry identity");
        auto holedFace = rectangle (0, 4, 0, 4, 1);
        auto hole = rectangle (1, 3, 1, 3, 1).contours[0];
        hole.hole = true;
        holedFace.contours.Push (hole);
        sources.Clear ();
        sources.Push (source (baseA, rectangle (0, 4, 0, 4, -1), API_SlabID));
        result = RoomSurfaces_Partition (
            zoneGuid,
            Geometry::Polygon2D::Create (
                GS::Array<Point2D>{{0, 0}, {4, 0}, {4, 4}, {0, 4}, {1, 1}, {1, 3}, {3, 3}, {3, 1}},
                GS::Array<PolyArcRec>{},
                GS::Array<UIndex>{3, 7},
                Geometry::PolyCreateFlags_IdxRefInContourEndFromZero)[0],
            0,
            3,
            sources);
        check (result.complete && result.pieces.GetSize () == 1 && result.pieces[0].contours.GetSize () == 2 &&
                   result.pieces[0].contours[1].hole && closeArea (area (result, RoomSurfacePieceStatus::Matched), 12),
               "zone hole is preserved in matched contour");
        auto holedSource = holedFace;
        holedSource.normalLocal = {0, 0, -1};
        holedSource.normalWorld = holedSource.normalLocal;
        sources[0] = source (baseA, holedSource);
        result = RoomSurfaces_Partition (
            zoneGuid,
            Geometry::Polygon2D::Create (GS::Array<Point2D>{{0, 0}, {4, 0}, {4, 4}, {0, 4}}, 0)[0],
            0,
            3,
            sources);
        check (result.complete && closeArea (area (result, RoomSurfacePieceStatus::Matched), 12),
               "source hole is not filled");
        auto triangular = rectangle (0, 4, 0, 3, -1);
        triangular.contours[0].vertices.Delete (2);
        sources[0] = source (baseA, triangular);
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && closeArea (area (result, RoomSurfacePieceStatus::Matched), 6),
               "finite triangular contact is clipped, not its bounds");
        auto collinear = rectangle (0, 4, 0, 3, -1);
        RoomSurfaceVertex mid;
        mid.local = {2, 0, 0};
        mid.world = mid.local;
        collinear.contours[0].vertices.Insert (1, mid);
        sources[0] = source (baseA, collinear);
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && closeArea (area (result, RoomSurfacePieceStatus::Matched), 12),
               "collinear extra vertex does not invalidate contact");
        const API_Tranmat shear = {{1, 0, 0, 10, 0, 1, 0, -3, 1, 0, 1, 7}};
        auto slantedSource = rectangle (0, 4, 0, 3, -1);
        check (RoomSurface_Transform (shear, slantedSource), "slanted fixture transformed by the shared reader helper");
        sources[0] = source (baseA, slantedSource);
        result = RoomSurfaces_Partition (
            zoneGuid,
            Geometry::Polygon2D::Create (GS::Array<Point2D>{{10, -3}, {14, -3}, {14, 0}, {10, 0}}, 0)[0],
            7,
            11,
            sources);
        check (result.complete && closeArea (area (result, RoomSurfacePieceStatus::Matched), 12 * std::sqrt (2.0)),
               "inclined translated plane is matched in world space");
        // AC25: stored-нормаль SDK-грани может отклоняться от фактической плоскости вершин (~0.18°);
        // планарная грань тогда не проходит копланарность и даёт PartitionInvalidSourcePlane.
        // Newell-нормаль из вершин такую грань принимает.
        auto skewed = rectangle (0, 4, 0, 3, -1);
        const double tilt = 1.0e-4; // На дальнем углу отклонение больше допуска плоскости.
        const double skewLength = std::sqrt (1.0 + tilt * tilt);
        skewed.normalWorld = {tilt / skewLength, 0, -1.0 / skewLength};
        skewed.normalLocal = skewed.normalWorld;
        sources[0] = source (baseA, skewed);
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && result.pieces.GetSize () == 1 &&
                   closeArea (area (result, RoomSurfacePieceStatus::Matched), 12),
               "skewed stored normal of a planar face is accepted");
        auto nearPlane = rectangle (0, 4, 0, 3, -1);
        nearPlane.contours[0].vertices[2].world.z = 2.0e-5;
        nearPlane.contours[0].vertices[2].local.z = 2.0e-5;
        sources[0] = source (baseA, nearPlane);
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && result.errors.IsEmpty () &&
                   closeArea (area (result, RoomSurfacePieceStatus::Matched), 12),
               "twenty micron source-plane noise is accepted within 0.1 mm");
        // По-настоящему неплоская грань остаётся ошибкой: подъём вершины за допуск не принимается.
        auto warped = rectangle (0, 4, 0, 3, -1);
        warped.contours[0].vertices[2].world.z = 1.0e-3;
        warped.contours[0].vertices[2].local.z = 1.0e-3;
        sources[0] = source (baseA, warped);
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        bool invalidPlane = false;
        for (const auto &error : result.errors)
            invalidPlane = invalidPlane || error.stage == GS::UniString ("PartitionInvalidSourcePlane");
        check (!result.complete && invalidPlane, "warped face still fails the source-plane check");
        // Малая плоская грань основания не должна останавливать разбиение всей зоны.
        auto tiny = rectangle (20.740000000001132, 20.740500000001131, 2.6792999999999947, 2.6799999999999962, -1);
        for (auto &vertex : tiny.contours[0].vertices) {
            vertex.world = {vertex.world.x, 15.519300000000007, vertex.world.y};
            vertex.local = vertex.world;
        }
        tiny.normalWorld = {0, -1, 0};
        tiny.normalLocal = tiny.normalWorld;
        tiny.planeOffset = 15.519300000000007;
        sources[0] = source (baseA, tiny);
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (result.complete && result.errors.IsEmpty () && result.pieces.IsEmpty (),
               "tiny planar source does not abort unrelated zone partition");
        sources[0].snapshot.status = RoomSurfaceStatus::ReadError;
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (!result.complete && !result.errors.IsEmpty (), "incomplete source cannot produce a complete partition");
        sources.Clear ();
        sources.Push (source (baseA, rectangle (0, 4, 0, 3, -1)));
        auto conflicting = sources[0];
        conflicting.snapshot.bodies[0].surfaces[0].contours[0].vertices[0].world.x = 0.25;
        sources.Push (conflicting);
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (!result.complete && !result.errors.IsEmpty (), "conflicting snapshots with the same face key rejected");
        sources.Clear ();
        sources.Push (source (baseA, rectangle (0, 4, 0, 3, -1)));
        sources[0].snapshot.bodies[0].surfaces[0].normalWorld = {};
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (!result.complete && !result.errors.IsEmpty (), "invalid source normal cannot silently become unmatched");
        sources[0] = source (baseA, rectangle (0, 4, 0, 3, -1));
        sources[0].snapshot.bodies[0].surfaces[0].contours[0].vertices[0].world.x =
            std::numeric_limits<double>::quiet_NaN ();
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, sources);
        check (!result.complete && !result.errors.IsEmpty (), "nonfinite source vertex rejected");
        // Локальные ошибки сохраняют диагностику, но не отбрасывают независимый пригодный контакт.
        const auto goodSource = source (baseB, rectangle (0, 4, 0, 3, -1));
        auto badSource = source (baseA, warped);
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, {badSource, goodSource});
        check (!result.complete && !result.errors.IsEmpty () &&
                   closeArea (area (result, RoomSurfacePieceStatus::Matched), 12),
               "invalid source plane retains independent finish contact");
        badSource.snapshot.status = RoomSurfaceStatus::ReadError;
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, {badSource, goodSource});
        check (!result.complete && !result.errors.IsEmpty () &&
                   closeArea (area (result, RoomSurfacePieceStatus::Matched), 12),
               "incomplete source retains independent finish contact");
        auto degenerate = rectangle (0, 4, 0, 3, -1);
        degenerate.contours[0].vertices.DeleteLast ();
        degenerate.contours[0].vertices.DeleteLast ();
        result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, {source (baseA, degenerate), goodSource});
        check (!result.complete && !result.errors.IsEmpty () &&
                   closeArea (area (result, RoomSurfacePieceStatus::Matched), 12),
               "failed source projection retains independent finish contact");
        auto conflictA = source (baseA, rectangle (0, 4, 0, 3, -1));
        auto conflictB = source (baseA, rectangle (0, 2, 0, 3, -1));
        for (bool reverse : {false, true}) {
            const GS::Array<RoomSurfaceSource> conflictingSources =
                reverse ? GS::Array<RoomSurfaceSource>{conflictB, conflictA, conflictB, goodSource}
                        : GS::Array<RoomSurfaceSource>{conflictA, conflictB, conflictA, goodSource};
            result = RoomSurfaces_Partition (zoneGuid, zone, 0, 3, conflictingSources);
            bool onlyGoodOwner = !result.pieces.IsEmpty ();
            for (const auto &piece : result.pieces)
                onlyGoodOwner = onlyGoodOwner && piece.baseGuid == baseB;
            check (!result.complete && !result.errors.IsEmpty () && onlyGoodOwner &&
                       closeArea (area (result, RoomSurfacePieceStatus::Matched), 12),
                   "entire conflicting face group skipped independent of order");
        }
        // Отделка балки: низ и бока на участке beamPart, обрезка по t и по вертикали комнаты.
        const auto beamFace = [] (double nx, double ny, double nz, const API_Coord3D *points, Int32 count) {
            RoomSurface surface;
            surface.normalWorld = {nx, ny, nz};
            RoomSurfaceContour contour;
            for (Int32 i = 0; i < count; ++i) {
                RoomSurfaceVertex vertex;
                vertex.world = points[i];
                contour.vertices.Push (vertex);
            }
            surface.contours.Push (contour);
            return surface;
        };
        RoomSurfaceSource beamSource;
        beamSource.baseGuid = baseA;
        beamSource.baseType = API_BeamID;
        beamSource.geometryGuid = segment;
        beamSource.snapshot = snapshot (segment, {});
        beamSource.snapshot.status = RoomSurfaceStatus::Extracted;
        {
            RoomSurfaceBody &body = beamSource.snapshot.bodies[0];
            const double zb = 2.0, zt = 2.62, w = 0.15;
            const API_Coord3D bottom[4] = {{0, -w, zb}, {10, -w, zb}, {10, w, zb}, {0, w, zb}};
            const API_Coord3D left[4] = {{0, -w, zb}, {10, -w, zb}, {10, -w, zt}, {0, -w, zt}};
            const API_Coord3D right[4] = {{10, w, zb}, {0, w, zb}, {0, w, zt}, {10, w, zt}};
            const API_Coord3D top[4] = {{0, w, zt}, {10, w, zt}, {10, -w, zt}, {0, -w, zt}};
            const API_Coord3D begEnd[4] = {{0, -w, zb}, {0, -w, zt}, {0, w, zt}, {0, w, zb}};
            body.surfaces.Push (beamFace (0, 0, -1, bottom, 4));
            body.surfaces.Push (beamFace (0, -1, 0, left, 4));
            body.surfaces.Push (beamFace (0, 1, 0, right, 4));
            body.surfaces.Push (beamFace (0, 0, 1, top, 4));
            body.surfaces.Push (beamFace (-1, 0, 0, begEnd, 4));
        }
        const API_Coord beamBeg{0, 0}, beamEnd{10, 0};
        RoomSurfaceBeamPartitions beamResult;
        const auto beamArea = [&] (const RoomSurfaceBeamFinish &finish, RoomSurfaceBeamFace face) {
            double sum = 0;
            for (const auto &piece : finish.pieces)
                if (piece.face == face)
                    sum += piece.area;
            return sum;
        };
        const auto memoPolygons = Geometry::Polygon2D::Create (GS::Array<Point2D>{{0, -1}, {9, -1}, {9, 1}, {0, 1}},
                                                               GS::Array<PolyArcRec>{},
                                                               GS::Array<UIndex>{3},
                                                               Geometry::PolyCreateFlags_IdxRefInContourEndFromZero);
        const auto &memoZone = memoPolygons[0];
        auto sectionSource = beamSource;
        for (auto &face : sectionSource.snapshot.bodies[0].surfaces) {
            if (face.contours.IsEmpty () || face.contours[0].vertices.IsEmpty ())
                continue;
            const auto &p = face.contours[0].vertices[0].world;
            face.planeOffset = -(face.normalWorld.x * p.x + face.normalWorld.y * p.y + face.normalWorld.z * p.z);
        }
        RoomSurfaceBeamPartitions sectionResult;
        const auto sectionFinish =
            RoomBeamFinish_Build (sectionSource, beamBeg, beamEnd, 0, 80, 0, 3, sectionResult, &memoZone);
        check (sectionResult.errors.IsEmpty () &&
                   closeArea (beamArea (sectionFinish, RoomSurfaceBeamFace::Bottom), 9 * 0.3) &&
                   closeArea (beamArea (sectionFinish, RoomSurfaceBeamFace::LeftSide), 9 * 0.62) &&
                   closeArea (beamArea (sectionFinish, RoomSurfaceBeamFace::RightSide), 9 * 0.62) &&
                   closeArea (beamArea (sectionFinish, RoomSurfaceBeamFace::Top), 9 * 0.3),
               "memo contour clips beam faces without a zone body");
        // Нулевая проекция оси не исключает контакт конечной грани с memo-контуром.
        for (double extent : {0.0, 5e-7}) {
            RoomSurfaceBeamPartitions emptyPartResult;
            const auto emptyPart = RoomBeamFinish_Build (
                sectionSource, beamBeg, beamEnd, 50, 50 + extent, 0, 3, emptyPartResult, &memoZone);
            check (emptyPartResult.errors.IsEmpty () &&
                       closeArea (beamArea (emptyPart, RoomSurfaceBeamFace::Bottom), 9 * 0.3) &&
                       closeArea (beamArea (emptyPart, RoomSurfaceBeamFace::Top), 9 * 0.3) &&
                       closeArea (beamArea (emptyPart, RoomSurfaceBeamFace::LeftSide), 9 * 0.62) &&
                       closeArea (beamArea (emptyPart, RoomSurfaceBeamFace::RightSide), 9 * 0.62),
                   "degenerate beam relation retains finite zone contacts");
            check (emptyPart.tBeg == 50 && emptyPart.tEnd == 50 + extent,
                   "degenerate beam result retains raw SDK bounds");
        }
        for (double shift : {9.0, 30.0}) {
            auto distantBeam = sectionSource;
            for (auto &face : distantBeam.snapshot.bodies[0].surfaces) {
                for (auto &contour : face.contours)
                    for (auto &vertex : contour.vertices)
                        vertex.world.x += shift;
                if (face.contours.IsEmpty () || face.contours[0].vertices.IsEmpty ())
                    continue;
                const auto &p = face.contours[0].vertices[0].world;
                face.planeOffset = -(face.normalWorld.x * p.x + face.normalWorld.y * p.y + face.normalWorld.z * p.z);
            }
            RoomSurfaceBeamPartitions noContactResult;
            const auto noContact =
                RoomBeamFinish_Build (distantBeam, beamBeg, beamEnd, 50, 50, 0, 3, noContactResult, &memoZone);
            check (noContactResult.errors.IsEmpty () && noContact.pieces.IsEmpty (),
                   "degenerate beam relation with edge-only or distant contact is not a geometry error");
        }
        {
            auto nearFloorBeam = sectionSource;
            const double nearFloor = 6.968931393069866e-8;
            for (auto &face : nearFloorBeam.snapshot.bodies[0].surfaces) {
                for (auto &contour : face.contours)
                    for (auto &vertex : contour.vertices)
                        vertex.world.z += nearFloor - 2.62;
                if (face.contours.IsEmpty () || face.contours[0].vertices.IsEmpty ())
                    continue;
                const auto &p = face.contours[0].vertices[0].world;
                face.planeOffset = -(face.normalWorld.x * p.x + face.normalWorld.y * p.y + face.normalWorld.z * p.z);
            }
            RoomSurfaceBeamPartitions nearFloorResult;
            const auto nearFloorFinish =
                RoomBeamFinish_Build (nearFloorBeam, beamBeg, beamEnd, 50, 50, 0, 3, nearFloorResult, &memoZone);
            check (nearFloorResult.errors.IsEmpty () && nearFloorFinish.pieces.GetSize () == 1 &&
                       closeArea (beamArea (nearFloorFinish, RoomSurfaceBeamFace::Top), 9 * 0.3),
                   "near-floor beam retains its finite top without fabricated vertical strips");
        }
        for (const auto &bounds : {API_Coord{50, 49},
                                   API_Coord{std::numeric_limits<double>::quiet_NaN (), 50},
                                   API_Coord{0, std::numeric_limits<double>::infinity ()}}) {
            RoomSurfaceBeamPartitions invalidPartResult;
            const auto invalidPart = RoomBeamFinish_Build (
                sectionSource, beamBeg, beamEnd, bounds.x, bounds.y, 0, 3, invalidPartResult, &memoZone);
            check (!invalidPartResult.errors.IsEmpty () && invalidPart.pieces.IsEmpty (),
                   "invalid beam relation cannot enter memo contour clipping");
        }
        {
            Geometry::Polygon2D emptyZone;
            RoomSurfaceBeamPartitions incompleteResult;
            const auto incompleteFinish =
                RoomBeamFinish_Build (sectionSource, beamBeg, beamEnd, 50, 50, 0, 3, incompleteResult, &emptyZone);
            check (!incompleteResult.errors.IsEmpty () && incompleteFinish.pieces.IsEmpty (),
                   "degenerate beam relation cannot use an empty memo contour");
            RoomSurfaceBeamPartitions flatRoomResult;
            const auto flatRoomFinish =
                RoomBeamFinish_Build (sectionSource, beamBeg, beamEnd, 50, 50, 1, 1, flatRoomResult, &memoZone);
            check (!flatRoomResult.errors.IsEmpty () && flatRoomFinish.pieces.IsEmpty (),
                   "degenerate vertical room range remains an error");
        }
        {
            const auto holes = Geometry::Polygon2D::Create (
                GS::Array<Point2D>{{0, -1}, {9, -1}, {9, 1}, {0, 1}, {4, -0.5}, {5, -0.5}, {5, 0.5}, {4, 0.5}},
                GS::Array<PolyArcRec>{},
                GS::Array<UIndex>{3, 7},
                Geometry::PolyCreateFlags_IdxRefInContourEndFromZero);
            RoomSurfaceBeamPartitions holeResult;
            const auto holeFinish =
                RoomBeamFinish_Build (sectionSource, beamBeg, beamEnd, 50, 50, 0, 3, holeResult, &holes[0]);
            check (holeResult.errors.IsEmpty () && holeFinish.pieces.GetSize () == 8 &&
                       closeArea (beamArea (holeFinish, RoomSurfaceBeamFace::Bottom), 8 * 0.3) &&
                       closeArea (beamArea (holeFinish, RoomSurfaceBeamFace::Top), 8 * 0.3) &&
                       closeArea (beamArea (holeFinish, RoomSurfaceBeamFace::LeftSide), 8 * 0.62) &&
                       closeArea (beamArea (holeFinish, RoomSurfaceBeamFace::RightSide), 8 * 0.62),
                   "memo hole splits horizontal and vertical beam contacts");
            RoomSurfaceBeamPartitions ownResult;
            const auto ownFinish =
                RoomBeamFinish_Build (sectionSource, beamBeg, beamEnd, 10, 30, 0, 3, ownResult, &holes[0]);
            check (ownResult.errors.IsEmpty () && ownFinish.pieces.GetSize () == 4 &&
                       closeArea (beamArea (ownFinish, RoomSurfaceBeamFace::Bottom), 4 * 0.3) &&
                       closeArea (beamArea (ownFinish, RoomSurfaceBeamFace::LeftSide), 4 * 0.62),
                   "beam relation selects its connected memo contact without duplicating the other part");
        }
        auto beam = RoomBeamFinish_Build (beamSource, beamBeg, beamEnd, 0, 100, 0, 3, beamResult);
        check (beam.pieces.GetSize () == 4 && closeArea (beamArea (beam, RoomSurfaceBeamFace::Bottom), 10 * 0.3) &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::Top), 10 * 0.3) &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::LeftSide), 10 * 0.62) &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::RightSide), 10 * 0.62),
               "full beam part yields bottom, top and both sides");
        beam = RoomBeamFinish_Build (beamSource, beamBeg, beamEnd, 25, 75, 0, 3, beamResult);
        check (beam.pieces.GetSize () == 4 && closeArea (beamArea (beam, RoomSurfaceBeamFace::Bottom), 5 * 0.3) &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::Top), 5 * 0.3) &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::LeftSide), 5 * 0.62),
               "tBeg/tEnd clip bottom, top and sides");
        beam = RoomBeamFinish_Build (beamSource, beamBeg, beamEnd, 0, 100, 0, 2.31, beamResult);
        check (beam.pieces.GetSize () == 3 && closeArea (beamArea (beam, RoomSurfaceBeamFace::LeftSide), 10 * 0.31) &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::Bottom), 3),
               "zTop clip keeps the bottom intact");
        beam = RoomBeamFinish_Build (beamSource, beamBeg, beamEnd, 0, 100, 2.31, 3, beamResult);
        check (beam.pieces.GetSize () == 3 && closeArea (beamArea (beam, RoomSurfaceBeamFace::LeftSide), 10 * 0.31) &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::Top), 10 * 0.3),
               "zBottom above the beam drops its bottom face");
        beam = RoomBeamFinish_Build (beamSource, beamBeg, beamEnd, 50, 50, 0, 3, beamResult);
        check (beam.pieces.IsEmpty () && !beamResult.errors.IsEmpty (), "empty t-range is an explicit error");
        beam = RoomBeamFinish_Build (beamSource, beamBeg, beamEnd, 25, 75, 0, 3, beamResult);
        bool validVertices = true;
        for (const auto &piece : beam.pieces) {
            if (piece.vertices.GetSize () != 4) {
                validVertices = false;
                continue;
            }
            const auto &a = piece.vertices[0];
            const auto &b = piece.vertices[1];
            const auto &c = piece.vertices[3];
            const API_Coord3D u{b.x - a.x, b.y - a.y, b.z - a.z};
            const API_Coord3D v{c.x - a.x, c.y - a.y, c.z - a.z};
            const API_Coord3D cross{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
            const double area = std::sqrt (cross.x * cross.x + cross.y * cross.y + cross.z * cross.z);
            validVertices = validVertices && area > 1e-6 && closeArea (area, piece.area);
            for (const auto &vertex : piece.vertices)
                validVertices = validVertices && vertex.x >= 2.5 - 1e-6 && vertex.x <= 7.5 + 1e-6;
        }
        check (validVertices && beam.pieces.GetSize () == 4,
               "beam vertices have the reported nonzero area and t bounds");
        check (closeArea (beam.tBeg, 25) && closeArea (beam.tEnd, 75), "beam result preserves raw SDK part bounds");
        for (auto &surface : beamSource.snapshot.bodies[0].surfaces)
            for (auto &contour : surface.contours)
                for (auto &vertex : contour.vertices)
                    vertex.world.x = 2 + vertex.world.x * 0.6;
        beam = RoomBeamFinish_Build (beamSource, beamBeg, beamEnd, 0, 100, 0, 3, beamResult);
        check (beam.pieces.GetSize () == 4 && closeArea (beamArea (beam, RoomSurfaceBeamFace::Bottom), 6 * 0.3) &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::Top), 6 * 0.3) &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::LeftSide), 6 * 0.62),
               "segment face bounds clip bottom, top and sides within the parent beam");
        beamSource.snapshot.bodies[0].surfaces.Clear ();
        // Снимок второй реальной балки AC25 сохранён до перезапуска без записи PLN.
        const API_Coord3D observedBeamFace0[4] = {{8.843547364, -3.715530072, 3.856828094},
                                                  {8.843547364, 13.316251845, 3.856828094},
                                                  {8.543543538, 13.316251845, 3.856828094},
                                                  {8.543543538, -3.715530072, 3.856828094}};
        beamSource.snapshot.bodies[0].surfaces.Push (beamFace (0, 0, 1, observedBeamFace0, 4));
        const API_Coord3D observedBeamFace1[4] = {{8.843547364, -3.715530072, 3.038523477},
                                                  {8.843547364, 13.316251845, 3.038523477},
                                                  {8.843547364, 13.316251845, 3.856828094},
                                                  {8.843547364, -3.715530072, 3.856828094}};
        beamSource.snapshot.bodies[0].surfaces.Push (beamFace (1, 0, 0, observedBeamFace1, 4));
        const API_Coord3D observedBeamFace2[4] = {{8.543543538, 13.316251845, 3.856828094},
                                                  {8.843547364, 13.316251845, 3.856828094},
                                                  {8.843547364, 13.316251845, 3.038523477},
                                                  {8.543543538, 13.316251845, 3.038523477}};
        beamSource.snapshot.bodies[0].surfaces.Push (beamFace (0, 1, 0, observedBeamFace2, 4));
        const API_Coord3D observedBeamFace3[4] = {{8.543543538, -3.715530072, 3.856828094},
                                                  {8.543543538, 13.316251845, 3.856828094},
                                                  {8.543543538, 13.316251845, 3.038523477},
                                                  {8.543543538, -3.715530072, 3.038523477}};
        beamSource.snapshot.bodies[0].surfaces.Push (beamFace (-1, 0, 0, observedBeamFace3, 4));
        const API_Coord3D observedBeamFace4[4] = {{8.843547364, -3.715530072, 3.038523477},
                                                  {8.843547364, -3.715530072, 3.856828094},
                                                  {8.543543538, -3.715530072, 3.856828094},
                                                  {8.543543538, -3.715530072, 3.038523477}};
        beamSource.snapshot.bodies[0].surfaces.Push (beamFace (0, -1, 0, observedBeamFace4, 4));
        const API_Coord3D observedBeamFace5[4] = {{8.543543538, -3.715530072, 3.038523477},
                                                  {8.543543538, 13.316251845, 3.038523477},
                                                  {8.843547364, 13.316251845, 3.038523477},
                                                  {8.843547364, -3.715530072, 3.038523477}};
        beamSource.snapshot.bodies[0].surfaces.Push (beamFace (0, 0, -1, observedBeamFace5, 4));
        beam = RoomBeamFinish_Build (beamSource,
                                     {8.6935454508593946, -3.7155300720242539},
                                     {8.6935454508593946, 13.316251844666528},
                                     7.9217305889226557,
                                     281.60809357750338,
                                     0,
                                     3.62,
                                     beamResult);
        const double observedLength = 12.818740678679376 - (-3.250415462896977);
        check (beam.pieces.GetSize () == 3 &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::Bottom),
                              observedLength * (8.843547364 - 8.543543538)) &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::LeftSide), observedLength * (3.62 - 3.038523477)) &&
                   closeArea (beamArea (beam, RoomSurfaceBeamFace::RightSide), observedLength * (3.62 - 3.038523477)),
               "captured AC25 beam snapshot yields bottom and both sides within zone height");
        bool observedBounds = true;
        for (const auto &piece : beam.pieces)
            for (const auto &vertex : piece.vertices)
                observedBounds = observedBounds && vertex.y >= -3.250415462896977 - 1e-6 &&
                                 vertex.y <= 12.818740678679376 + 1e-6 && vertex.z <= 3.62 + 1e-6;
        check (observedBounds && beam.pieces.GetSize () == 3,
               "raw AC25 beam projections reproduce measured zone boundaries");
        RoomSurfacePiece contact;
        contact.status = RoomSurfacePieceStatus::Matched;
        contact.baseGuid = baseA;
        contact.baseType = API_ColumnID;
        contact.normal = {0, 1, 0};
        contact.area = 12;
        RoomSurfacePieceContour contactContour;
        contactContour.vertices = {{0, 0, 0}, {4, 0, 0}, {4, 0, 3}, {0, 0, 3}};
        contact.contours.Push (contactContour);
        OtdWall surfaceWall;
        check (SurfaceWall_Build (contact, 0, surfaceWall) && surfaceWall.draw.type == Column &&
                   surfaceWall.draw.base_guid == baseA && surfaceWall.surface_geometry &&
                   closeArea (OtdWall_GetArea (surfaceWall), 12),
               "surface adapter vertical column area and provenance");
        check (surfaceWall.geom.seg.endC.x < surfaceWall.geom.seg.begC.x && surfaceWall.openings.IsEmpty (),
               "Inside baseline points left-side thickness inward and has no double openings");
        contact.area = 12 + 2e-6;
        check (SurfaceWall_Build (contact, 0, surfaceWall),
               "surface adapter accepts area noise within unchanged point tolerance");
        contact.area = 12.01;
        check (!SurfaceWall_Build (contact, 0, surfaceWall), "surface adapter rejects meaningful area mismatch");
        contact.contours[0].vertices[2].y = 1.5;
        contact.contours[0].vertices[3].y = 1.5;
        contact.normal = {0, 1 / std::sqrt (1.25), -0.5 / std::sqrt (1.25)};
        contact.area = 12 * std::sqrt (1.25);
        check (SurfaceWall_Build (contact, 0, surfaceWall) && closeArea (surfaceWall.rise_y, 0.5) &&
                   closeArea (OtdWall_GetArea (surfaceWall), contact.area),
               "surface adapter slanted true area");
        GS::Array<OtdWall> bands;
        TypeOtd bandType = Wall_Main;
        OtdMaterial emptyMaterial;
        check (OtdWall_Delim_One (surfaceWall,
                                  bands,
                                  1,
                                  1,
                                  bandType,
                                  emptyMaterial,
                                  emptyMaterial,
                                  emptyMaterial,
                                  emptyMaterial,
                                  emptyMaterial,
                                  emptyMaterial,
                                  emptyMaterial,
                                  emptyMaterial) &&
                   bands.GetSize () == 1 && closeArea (bands[0].geom.seg.begC.y, 0.5) &&
                   closeArea (OtdWall_GetArea (bands[0]), 4 * std::sqrt (1.25)),
               "slanted height band stays on source plane");
        contact.contours[0].vertices[2].y = -1.5;
        contact.contours[0].vertices[3].y = -1.5;
        contact.normal.z = -contact.normal.z;
        check (SurfaceWall_Build (contact, 0, surfaceWall) && closeArea (surfaceWall.rise_y, -0.5) &&
                   surfaceWall.slant_angle < 90 * DEGRAD,
               "surface adapter opposite lean sign");
        contact.contours[0].vertices[2].x = 3;
        check (!SurfaceWall_Build (contact, 0, surfaceWall),
               "surface adapter rejects nonparallelogram instead of bounds");
        RoomSurfacePiece notched;
        notched.status = RoomSurfacePieceStatus::Matched;
        notched.baseGuid = baseA;
        notched.baseType = API_ColumnID;
        notched.normal = {0, 1, 0};
        notched.area = 11;
        RoomSurfacePieceContour notchedContour;
        notchedContour.vertices = {
            {0, 0, 0}, {4, 0, 0}, {4, 0, 3}, {2.5, 0, 3}, {2.5, 0, 2}, {1.5, 0, 2}, {1.5, 0, 3}, {0, 0, 3}};
        notched.contours.Push (notchedContour);
        GS::Array<OtdWall> notchedWalls;
        const auto wallArea = [] (const GS::Array<OtdWall> &walls) {
            double area = 0;
            for (const auto &wall : walls)
                area += OtdWall_GetArea (wall);
            return area;
        };
        check (SurfaceWalls_Build (notched, 0, notchedWalls) && notchedWalls.GetSize () == 1 &&
                   closeArea (wallArea (notchedWalls), 11),
               "notched contact uses one wall with net area");
        check (notchedWalls.GetSize () == 1 && notchedWalls[0].draw.base_guid == baseA &&
                   notchedWalls[0].openings.GetSize () == 1 && closeArea (notchedWalls[0].openings[0].objLoc, 2) &&
                   closeArea (notchedWalls[0].openings[0].width, 1) &&
                   closeArea (notchedWalls[0].openings[0].lower, 2) &&
                   closeArea (notchedWalls[0].openings[0].height, 1) &&
                   notchedWalls[0].openings[0].base_guid == APINULLGuid && !notchedWalls[0].openings[0].has_reveal,
               "edge notch preserves one base and synthetic opening coordinates");
        notched.contours[0].vertices = {{0, 0, 0}, {4, 0, 0}, {4, 0, 3}, {0, 0, 3}};
        notchedContour.hole = true;
        notchedContour.vertices = {{1.5, 0, 1}, {2.5, 0, 1}, {2.5, 0, 2}, {1.5, 0, 2}};
        notched.contours.Push (notchedContour);
        notchedWalls.Clear ();
        check (SurfaceWalls_Build (notched, 0, notchedWalls) && notchedWalls.GetSize () == 1 &&
                   closeArea (wallArea (notchedWalls), 11),
               "wall contact hole is cut from a single envelope");
        check (notchedWalls.GetSize () == 1 && notchedWalls[0].openings.GetSize () == 1 &&
                   closeArea (notchedWalls[0].openings[0].lower, 1),
               "interior opening has a relative sill before height trim");
        OtdWall sourceOpeningWall = notchedWalls[0];
        sourceOpeningWall.surface_geometry = false;
        sourceOpeningWall.geom.seg.begC = {0, 0};
        sourceOpeningWall.geom.seg.endC = {4, 0};
        sourceOpeningWall.openings[0].base_guid = segment;
        OtdWall linkedWall = notchedWalls[0];
        check (SurfaceOpenings_Link (linkedWall, {sourceOpeningWall}) && linkedWall.openings.GetSize () == 1 &&
                   linkedWall.openings[0].base_guid == segment && linkedWall.openings[0].surface_geometry &&
                   !linkedWall.openings[0].has_reveal && closeArea (OtdWall_GetArea (linkedWall), 11),
               "surface opening retains the real opening guid without duplicate reveals");
        auto foreignOpeningWall = sourceOpeningWall;
        foreignOpeningWall.draw.base_guid = baseB;
        linkedWall = notchedWalls[0];
        check (SurfaceOpenings_Link (linkedWall, {foreignOpeningWall}) &&
                   linkedWall.openings[0].base_guid == APINULLGuid,
               "geometric cutout is not linked to an opening of another base");
        auto overlappingOpeningWall = sourceOpeningWall;
        overlappingOpeningWall.openings[0].base_guid = baseB;
        linkedWall = notchedWalls[0];
        check (!SurfaceOpenings_Link (linkedWall, {sourceOpeningWall, overlappingOpeningWall}) &&
                   linkedWall.openings.GetSize () == 1 && linkedWall.openings[0].base_guid == APINULLGuid &&
                   closeArea (OtdWall_GetArea (linkedWall), 11),
               "ambiguous real opening ownership leaves cutouts unchanged");
        linkedWall = notchedWalls[0];
        check (SurfaceOpenings_Link (linkedWall, {sourceOpeningWall, sourceOpeningWall}) &&
                   linkedWall.openings.GetSize () == 1 && linkedWall.openings[0].base_guid == segment,
               "duplicate legacy records do not duplicate a real opening");
        sourceOpeningWall.openings[0].width = 0.5;
        linkedWall = notchedWalls[0];
        bool mixedLinked = SurfaceOpenings_Link (linkedWall, {sourceOpeningWall});
        double realCutoutArea = 0, geometricCutoutArea = 0;
        for (const auto &opening : linkedWall.openings) {
            if (opening.base_guid == segment)
                realCutoutArea += opening.width * opening.height;
            else if (opening.base_guid == APINULLGuid)
                geometricCutoutArea += opening.width * opening.height;
        }
        check (mixedLinked && linkedWall.openings.GetSize () == 3 && closeArea (realCutoutArea, 0.5) &&
                   closeArea (geometricCutoutArea, 0.5) && closeArea (OtdWall_GetArea (linkedWall), 11),
               "mixed notch splits only openings to preserve real provenance and coverage");
        sourceOpeningWall.geom.seg.begC = {4, 0};
        sourceOpeningWall.geom.seg.endC = {0, 0};
        sourceOpeningWall.openings[0].width = 0.6;
        sourceOpeningWall.openings[0].objLoc = 1.8;
        linkedWall = notchedWalls[0];
        check (SurfaceOpenings_Link (linkedWall, {sourceOpeningWall}) && linkedWall.openings.GetSize () == 2 &&
                   linkedWall.openings[0].base_guid == segment && closeArea (linkedWall.openings[0].objLoc, 1.8) &&
                   closeArea (linkedWall.openings[0].width, 0.6) && closeArea (OtdWall_GetArea (linkedWall), 11),
               "reversed legacy axis preserves the real opening center and guid");
        GS::Array<OtdWall> holedBands;
        check (notchedWalls.GetSize () == 1 &&
                   OtdWall_Delim_One (notchedWalls[0],
                                      holedBands,
                                      0.5,
                                      1.5,
                                      bandType,
                                      emptyMaterial,
                                      emptyMaterial,
                                      emptyMaterial,
                                      emptyMaterial,
                                      emptyMaterial,
                                      emptyMaterial,
                                      emptyMaterial,
                                      emptyMaterial) &&
                   holedBands.GetSize () == 1 && holedBands[0].openings.GetSize () == 1 &&
                   closeArea (holedBands[0].openings[0].lower, 0) &&
                   closeArea (holedBands[0].openings[0].height, 0.5) &&
                   closeArea (OtdWall_GetArea (holedBands[0]), 1.5),
               "height band clips opening and preserves net area");
        OtdWall emptyBand = notchedWalls[0];
        emptyBand.openings[0].width = 4;
        holedBands.Clear ();
        check (!OtdWall_Delim_One (emptyBand,
                                   holedBands,
                                   0.5,
                                   1.5,
                                   bandType,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial) &&
                   holedBands.IsEmpty (),
               "fully cut height band does not create an empty wall");
        holedBands.Clear ();
        check (!OtdWall_Delim_One (notchedWalls[0],
                                   holedBands,
                                   0.5,
                                   2 - min_dim / 2,
                                   bandType,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial,
                                   emptyMaterial) &&
                   holedBands.IsEmpty (),
               "subthreshold clipped hole rejects band instead of filling void");
        RoomSurfacePiece multiple = notched;
        auto secondHole = notchedContour;
        for (auto &vertex : secondHole.vertices)
            vertex.x -= 1.25;
        multiple.contours.Push (secondHole);
        multiple.area = 10;
        GS::Array<OtdWall> multipleWalls;
        check (SurfaceWalls_Build (multiple, 0, multipleWalls) && multipleWalls.GetSize () == 1 &&
                   multipleWalls[0].openings.GetSize () == 2 && closeArea (wallArea (multipleWalls), 10),
               "two holes preserve one wall and subtract both areas");
        for (auto &contour : multiple.contours)
            for (auto &vertex : contour.vertices)
                vertex.x = -vertex.x;
        multipleWalls.Clear ();
        check (SurfaceWalls_Build (multiple, 0, multipleWalls) && multipleWalls.GetSize () == 1 &&
                   multipleWalls[0].openings.GetSize () == 2 && closeArea (multipleWalls[0].openings[0].objLoc, 0.75) &&
                   closeArea (multipleWalls[0].openings[1].objLoc, 2) && closeArea (wallArea (multipleWalls), 10),
               "mirrored contour uses final wall direction for openings");
        RoomSurfacePiece tinyHole = notched;
        for (auto &vertex : tinyHole.contours[1].vertices)
            vertex.x = vertex.x > 2 ? 1.5 + min_dim / 2 : 1.5;
        tinyHole.area = 12 - min_dim / 2;
        GS::Array<OtdWall> rejectedWalls;
        check (!SurfaceWalls_Build (tinyHole, 0, rejectedWalls) && rejectedWalls.IsEmpty (),
               "unrepresentable small cutout does not fill the void");
        for (auto &contour : notched.contours)
            for (auto &vertex : contour.vertices)
                vertex.y = 0.5 * vertex.z;
        notched.normal = {0, 1 / std::sqrt (1.25), -0.5 / std::sqrt (1.25)};
        notched.area = 11 * std::sqrt (1.25);
        notchedWalls.Clear ();
        check (SurfaceWalls_Build (notched, 0, notchedWalls) && notchedWalls.GetSize () == 1 &&
                   closeArea (wallArea (notchedWalls), notched.area) && closeArea (notchedWalls[0].rise_y, 0.5),
               "slanted holed contact preserves true area and source plane");
        notched.contours[0].vertices[2].x = 3;
        const USize previousWalls = notchedWalls.GetSize ();
        check (!SurfaceWalls_Build (notched, 0, notchedWalls) && notchedWalls.GetSize () == previousWalls,
               "unsupported diagonal contour leaves output unchanged");
        const auto rectanglePiece = [&] (double left, double right, double bottom, double top) {
            RoomSurfacePiece piece;
            piece.status = RoomSurfacePieceStatus::Matched;
            piece.baseGuid = baseA;
            piece.baseType = API_WallID;

            piece.normal = {0, 1, 0};
            piece.area = (right - left) * (top - bottom);
            RoomSurfacePieceContour contour;
            contour.vertices = {{left, 0, bottom}, {right, 0, bottom}, {right, 0, top}, {left, 0, top}};
            piece.contours.Push (contour);
            RoomSurfaceSourceFace face;
            face.baseGuid = baseA;
            face.baseType = API_WallID;
            face.geometryGuid = baseA;
            face.bodyIndex = 1;
            face.polygonIndex = 4;
            piece.sources.Push (face);
            return piece;
        };
        const auto sameWalls = [&] (const GS::Array<OtdWall> &a, const GS::Array<OtdWall> &b) {
            if (a.GetSize () != b.GetSize ())
                return false;
            std::vector<bool> used (b.GetSize (), false);
            for (const auto &wall : a) {
                bool found = false;
                for (UIndex i = 0; i < b.GetSize (); ++i) {
                    const auto &other = b[i];
                    if (!used[i] && wall.draw.base_guid == other.draw.base_guid &&
                        std::hypot (wall.geom.seg.begC.x - other.geom.seg.begC.x,
                                    wall.geom.seg.begC.y - other.geom.seg.begC.y) < 1e-6 &&
                        std::hypot (wall.geom.seg.endC.x - other.geom.seg.endC.x,
                                    wall.geom.seg.endC.y - other.geom.seg.endC.y) < 1e-6 &&
                        std::fabs (OtdLinearSegment_GetZBottom (wall.geom) - OtdLinearSegment_GetZBottom (other.geom)) <
                            1e-6 &&
                        std::fabs (wall.geom.height - other.geom.height) < 1e-6 &&
                        std::fabs (wall.slant_angle - other.slant_angle) < 1e-6) {
                        if (wall.openings.GetSize () != other.openings.GetSize ())
                            continue;
                        bool sameOpenings = true;
                        for (UIndex opening = 0; opening < wall.openings.GetSize (); ++opening) {
                            const auto &first = wall.openings[opening], &second = other.openings[opening];
                            sameOpenings = sameOpenings && std::fabs (first.objLoc - second.objLoc) < 1e-6 &&
                                           std::fabs (first.width - second.width) < 1e-6 &&
                                           std::fabs (first.zBottom - second.zBottom) < 1e-6 &&
                                           std::fabs (first.height - second.height) < 1e-6;
                        }
                        if (!sameOpenings)
                            continue;
                        used[i] = true;
                        found = true;
                        break;
                    }
                }
                if (!found)
                    return false;
            }
            return true;
        };
        const auto groupWalls = [&] (const GS::Array<RoomSurfacePiece> &pieces, GS::Array<OtdWall> &walls) {
            GS::Array<RoomSurfacePiece> grouped;
            if (!SurfaceWallPieces_Group (pieces, 0, grouped))
                return false;
            for (const auto &piece : grouped)
                if (!SurfaceWalls_Build (piece, 0, walls))
                    return false;
            return true;
        };
        GS::Array<RoomSurfacePiece> split = {rectanglePiece (0, 4, 0, 2),
                                             rectanglePiece (0, 1, 2, 3),
                                             rectanglePiece (2, 4, 2, 3),
                                             rectanglePiece (4, 5, 1, 3)};
        auto unitedPiece = rectanglePiece (0, 5, 0, 3);
        unitedPiece.area = 13;
        unitedPiece.contours[0].vertices = {{0, 0, 0},
                                            {4, 0, 0},
                                            {4, 0, 1},
                                            {5, 0, 1},
                                            {5, 0, 3},
                                            {2, 0, 3},
                                            {2, 0, 2},
                                            {1, 0, 2},
                                            {1, 0, 3},
                                            {0, 0, 3}};
        GS::Array<OtdWall> separateWalls, canonicalWalls, outlineWalls;
        for (const auto &piece : split)
            SurfaceWalls_Build (piece, 0, separateWalls);
        check (groupWalls ({unitedPiece}, outlineWalls) && !sameWalls (separateWalls, outlineWalls),
               "regression reproduces per-piece seam sensitivity");
        check (groupWalls (split, canonicalWalls) && sameWalls (canonicalWalls, outlineWalls) &&
                   closeArea (wallArea (canonicalWalls), 13),
               "same source union makes split and outline native partitions equal");
        GS::Array<RoomSurfacePiece> reorderedPieces;
        for (UIndex i = split.GetSize (); i > 0; --i) {
            auto piece = split[i - 1];
            auto &vertices = piece.contours[0].vertices;
            const auto firstPoint = vertices[0];
            for (UIndex vertex = 1; vertex < vertices.GetSize (); ++vertex)
                vertices[vertex - 1] = vertices[vertex];
            vertices[vertices.GetSize () - 1] = firstPoint;
            reorderedPieces.Push (piece);
        }
        GS::Array<OtdWall> reorderedWalls;
        check (groupWalls (reorderedPieces, reorderedWalls) && sameWalls (canonicalWalls, reorderedWalls),
               "group union ignores piece order and contour start");
        split.Push (split[0]);
        GS::Array<OtdWall> duplicateWalls;
        check (groupWalls (split, duplicateWalls) && sameWalls (canonicalWalls, duplicateWalls),
               "overlapping duplicate contacts use union rather than parity");
        split = {rectanglePiece (0, 4, 0, 1),
                 rectanglePiece (0, 4, 1, 2),
                 rectanglePiece (0, 1, 2, 3),
                 rectanglePiece (2, 4, 2, 3),
                 rectanglePiece (4, 5, 1, 2),
                 rectanglePiece (4, 5, 2, 3)};
        GS::Array<OtdWall> subdividedWalls;
        check (groupWalls (split, subdividedWalls) && sameWalls (canonicalWalls, subdividedWalls),
               "internal additional splits do not survive canonical union");
        auto diagonalTail = rectanglePiece (4, 4.5, 1, 3);
        diagonalTail.area = 0.75;
        diagonalTail.contours[0].vertices = {{4, 0, 1}, {4.5, 0, 2}, {4.5, 0, 3}, {4, 0, 3}};
        GS::Array<RoomSurfacePiece> unsupportedGrouped;
        GS::Array<OtdWall> unsupportedWalls;
        const bool wholeContact =
            SurfaceWallPieces_Group ({rectanglePiece (0, 4, 0, 3), diagonalTail}, 0, unsupportedGrouped);
        check (wholeContact && unsupportedGrouped.GetSize () == 1 && closeArea (unsupportedGrouped[0].area, 12.75) &&
                   !SurfaceWalls_Build (unsupportedGrouped[0], 0, unsupportedWalls) && unsupportedWalls.IsEmpty (),
               "same source diagonal tail is not dropped before representation check");
        GS::Array<RoomSurfacePiece> repeatedUnsupported;
        check (wholeContact && SurfaceWallPieces_Group (unsupportedGrouped, 0, repeatedUnsupported) &&
                   repeatedUnsupported.GetSize () == 1 &&
                   !SurfaceWalls_Build (repeatedUnsupported[0], 0, unsupportedWalls) && unsupportedWalls.IsEmpty (),
               "unsupported whole contour has the same outcome as its fragmented input");
        GS::Array<RoomSurfacePiece> pair = {rectanglePiece (0, 1, 0, 3), rectanglePiece (1, 2, 0, 3)};
        pair[1].planeOffset = -1.1e-7;
        for (auto &vertex : pair[1].contours[0].vertices)
            vertex.y = 1.1e-7;
        GS::Array<RoomSurfacePiece> nearGrouped;
        check (SurfaceWallPieces_Group (pair, 0, nearGrouped) && nearGrouped.GetSize () == 1 &&
                   closeArea (nearGrouped[0].area, 6),
               "coplanar point noise uses unchanged distance tolerance");
        bool boundaries = true;
        for (Int32 change = 0; change < 6; ++change) {
            pair = {rectanglePiece (0, 1, 0, 3), rectanglePiece (1, 2, 0, 3)};
            if (change == 0)
                pair[1].baseGuid = baseB;
            if (change == 1)
                pair[1].sources[0].geometryGuid = baseB;
            if (change == 2)
                pair[1].sources[0].bodyIndex = 2;
            if (change == 3)
                pair[1].sources[0].polygonIndex = 5;
            if (change == 4) {
        #ifdef ServerMainVers_2700
                pair[1].sources[0].modelMaterialIndex = ACAPI_CreateAttributeIndex (7);
        #else
                pair[1].sources[0].modelMaterialIndex = 7;
        #endif
            }
            if (change == 5)
                pair[1].normal.y = -1;
            GS::Array<RoomSurfacePiece> separate;
            boundaries = boundaries && SurfaceWallPieces_Group (pair, 0, separate) && separate.GetSize () == 2;
        }
        check (boundaries, "group union preserves full source and orientation boundaries");
        pair = {rectanglePiece (0, 4, 0, 3), rectanglePiece (5, 6, 0, 1)};
        RoomSurfacePieceContour groupHole;
        groupHole.hole = true;
        groupHole.vertices = {{1, 0, 1}, {2, 0, 1}, {2, 0, 2}, {1, 0, 2}};
        pair[0].contours.Push (groupHole);
        pair[0].area = 11;
        GS::Array<RoomSurfacePiece> holeGrouped;
        GS::Array<OtdWall> holeWalls;
        bool hasHole = false;
        if (SurfaceWallPieces_Group (pair, 0, holeGrouped))
            for (const auto &piece : holeGrouped)
                hasHole = hasHole || piece.contours.GetSize () == 2;
        check (hasHole && holeGrouped.GetSize () == 2 && groupWalls (pair, holeWalls) &&
                   closeArea (wallArea (holeWalls), 12),
               "group union preserves holes and disconnected components");
        contact.normal = {0, 0, 1};
        contact.area = 15;
        contact.baseType = API_BeamID;
        contact.contours.Clear ();
        contactContour.vertices = {{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0}};
        contact.contours.Push (contactContour);
        contactContour.hole = true;
        contactContour.vertices = {{1, 1, 0}, {2, 1, 0}, {2, 2, 0}, {1, 2, 0}};
        contact.contours.Push (contactContour);
        GS::Array<OtdSlab> surfaceSlabs;
        check (SurfaceSlabs_Build (contact, 0, surfaceSlabs) && surfaceSlabs.GetSize () == 1 &&
                   surfaceSlabs[0].draw.type == Ceil && closeArea (surfaceSlabs[0].poly.CalcArea (), 15) &&
                   surfaceSlabs[0].draw.base_type == API_BeamID,
               "horizontal adapter preserves ceiling hole and beam parent");
        check (!SurfaceWall_Build (contact, 0, surfaceWall), "holed horizontal surface is not a wall");
        // API_WallPart: направление, углы, сторона, sentinel-границы и сохранение разрывов.
        {
            const auto wallPart = [&] (double a, double b, Int32 edge = 1) {
                API_WallPart part = {};
                part.guid = baseA;
                part.roomEdge = edge;
                part.tBeg = a;
                part.tEnd = b;
                return part;
            };
            const auto contactWall = [&] (double a, double b) {
                OtdWall wall;
                wall.draw.base_guid = baseA;
                wall.draw.base_type = API_WallID;
                wall.surface_geometry = true;
                wall.geom.seg.begC = {a, 0};
                wall.geom.seg.endC = {b, 0};
                wall.geom.length = std::fabs (b - a);
                wall.geom.height = 3;
                return wall;
            };
            const GS::Array<Sector> edges = {{{0, 0}, {4, 0}}, {{4, 1}, {0, 1}}};
            const auto clamp = [&] (const OtdWall &wall,
                                    const GS::Array<API_WallPart> &parts,
                                    const GS::Array<OtdWall> &peers = GS::Array<OtdWall> ()) {
                return SurfaceWall_ClampToParts (wall, {0, 0}, {4, 0}, parts, edges, 0, peers);
            };
            auto wall = contactWall (4, 0);
            auto result = clamp (wall, {wallPart (1, 3)});
            check (result.GetSize () == 1 && closeArea (result[0].geom.seg.begC.x, 3) &&
                       closeArea (result[0].geom.seg.endC.x, 1) && closeArea (result[0].geom.length, 2),
                   "wallPart preserves reversed surface direction");
            OtdOpening opening;
            opening.objLoc = 1.5;
            opening.width = 2;
            opening.height = 1;
            opening.zBottom = .5;
            wall.openings.Push (opening);
            result = clamp (wall, {wallPart (1, 3)});
            check (result.GetSize () == 1 && result[0].openings.GetSize () == 1 &&
                       closeArea (result[0].openings[0].objLoc, .75) && closeArea (result[0].openings[0].width, 1.5),
                   "wallPart clips opening in final direction");
            result = clamp (wall, {wallPart (0, 1), wallPart (3, 4)});
            check (result.GetSize () == 2 && closeArea (result[0].geom.length, 1) &&
                       closeArea (result[1].geom.length, 1),
                   "wallPart keeps disconnected intervals");
            result = clamp (wall, {wallPart (0, 3), wallPart (2, 4), wallPart (0, 3)});
            check (result.GetSize () == 1 && closeArea (result[0].geom.length, 4),
                   "wallPart merges overlapping and duplicate intervals");
            result = clamp (wall, {wallPart (0, 0)});
            check (result.GetSize () == 1 && closeArea (result[0].geom.length, 4),
                   "wallPart preserves legacy zero bounds");
            result = clamp (wall, {});
            check (result.GetSize () == 1 && closeArea (result[0].geom.seg.begC.x, 4) &&
                       result[0].openings.GetSize () == 1,
                   "wallPart absent keeps wall and openings");
            result = clamp (wall, {wallPart (0, 4, 2)});
            check (result.IsEmpty (), "wallPart opposite room edge cannot trim this side");
            result = clamp (wall, {wallPart (0, 4, 2), wallPart (1, 3)});
            check (result.GetSize () == 1 && closeArea (result[0].geom.length, 2),
                   "wallPart chooses matching roomEdge rather than guid alone");
            check (clamp (wall, {wallPart (0, 4, 0)}).IsEmpty () && clamp (wall, {wallPart (0, 4, 3)}).IsEmpty (),
                   "wallPart invalid edge index rejects without partial output");
            check (clamp (wall, {wallPart (5, 6)}).IsEmpty (), "wallPart nonoverlapping finite edge rejects");
            wall = contactWall (3.8, .2);
            result = clamp (wall, {wallPart (0, 4)});
            check (result.GetSize () == 1 && closeArea (result[0].geom.seg.begC.x, 4) &&
                       closeArea (result[0].geom.seg.endC.x, 0),
                   "wallPart extends short outer contact to both room corners");
            auto left = contactWall (1.5, .2), right = contactWall (3.8, 2.5);
            const GS::Array<OtdWall> peers = {left, right};
            result = clamp (left, {wallPart (0, 4)}, peers);
            check (result.GetSize () == 1 && closeArea (result[0].geom.seg.begC.x, 1.5) &&
                       closeArea (result[0].geom.seg.endC.x, 0),
                   "wallPart left contact preserves inner gap");
            result = clamp (right, {wallPart (0, 4)}, peers);
            check (result.GetSize () == 1 && closeArea (result[0].geom.seg.begC.x, 4) &&
                       closeArea (result[0].geom.seg.endC.x, 2.5),
                   "wallPart right contact preserves inner gap");
            opening.objLoc = .5;
            opening.width = 1;
            wall.openings.Push (opening);
            result = clamp (wall, {wallPart (0, 4)});
            check (result.GetSize () == 1 && result[0].openings.GetSize () == 1 &&
                       closeArea (result[0].openings[0].objLoc, .6) && closeArea (result[0].openings[0].width, 1.2),
                   "wallPart extension keeps edge notch open");
            wall = contactWall (0, 4);
            result = clamp (wall, {wallPart (1, 3)});
            check (result.GetSize () == 1 && closeArea (result[0].geom.seg.begC.x, 1) &&
                       closeArea (result[0].geom.seg.endC.x, 3),
                   "wallPart preserves forward surface direction");
            wall.rise_y = .5;
            OtdLinearSegment_SetZBottom (wall.geom, 1);
            wall.geom.seg.begC.y = wall.geom.seg.endC.y = .5;
            result = clamp (wall, {wallPart (1, 3)});
            check (result.GetSize () == 1 && closeArea (result[0].geom.seg.begC.y, .5) &&
                       closeArea (result[0].rise_y, .5) && closeArea (OtdLinearSegment_GetZBottom (result[0].geom), 1),
                   "wallPart translates room edge to slanted contact elevation");
            wall = contactWall (3.8, .2);
            const auto vertical = SurfaceWall_ClampToParts (wall, {4, 0}, {0, 0}, {wallPart (.5, 2)}, edges, 0, {});
            check (vertical.GetSize () == 1 && closeArea (vertical[0].geom.seg.begC.x, 3.5) &&
                       closeArea (vertical[0].geom.seg.endC.x, 2),
                   "wallPart measures distances from reversed base start");
            wall.geom.seg.begC = {4, 2.8};
            wall.geom.seg.endC = {4, .2};
            const GS::Array<Sector> cornerEdges = {{{4, 0}, {4, 3}}};
            result = SurfaceWall_ClampToParts (wall, {4, 0}, {4, 3}, {wallPart (0, 3)}, cornerEdges, 0, {});
            check (result.GetSize () == 1 && closeArea (result[0].geom.seg.begC.x, 4) &&
                       closeArea (result[0].geom.seg.endC.x, 4) && closeArea (result[0].geom.seg.endC.y, 0) &&
                       closeArea (result[0].geom.seg.begC.y, 3),
                   "wallPart perpendicular wall reaches shared room corner");
            auto foreign = wallPart (1, 3);
            foreign.guid = baseB;
            wall = contactWall (4, 0);
            result = clamp (wall, {foreign});
            check (result.GetSize () == 1 && closeArea (result[0].geom.length, 4),
                   "wallPart foreign guid does not change wall");
            auto invalid = wallPart (0, 4);
            invalid.tBeg = std::numeric_limits<double>::quiet_NaN ();
            check (clamp (wall, {wallPart (1, 3), invalid}).IsEmpty (),
                   "wallPart nonfinite bounds reject without partial output");
            check (clamp (wall, {wallPart (1, 1 + min_dim / 2)}).IsEmpty (), "wallPart subthreshold fragment rejects");
            // Регрессия профильного смещения: начало.
            for (bool reversed : {false, true}) {
                for (bool rotated : {false, true}) {
                    auto shifted = contactWall (reversed ? 3.8 : .2, reversed ? .2 : 3.8);
                    shifted.geom.seg.begC.y = shifted.geom.seg.endC.y = .131;
                    auto profileEdges = edges;
                    API_Coord baseBeg = {0, 0}, baseEnd = {4, 0};
                    if (rotated) {
                        const auto rotate = [] (auto &point) {
                            const double x = point.x;
                            point.x = -point.y;
                            point.y = x;
                        };
                        rotate (shifted.geom.seg.begC);
                        rotate (shifted.geom.seg.endC);
                        rotate (baseBeg);
                        rotate (baseEnd);
                        for (auto &edge : profileEdges) {
                            rotate (edge.c1);
                            rotate (edge.c2);
                        }
                    }
                    const auto profileClamp = [&] (const GS::Array<API_WallPart> &parts, bool profile) {
                        return SurfaceWall_ClampToParts (
                            shifted, baseBeg, baseEnd, parts, profileEdges, 0, {}, profile);
                    };
                    auto offset = profileClamp ({wallPart (1, 3)}, true);
                    check (offset.GetSize () == 1 && closeArea (offset[0].geom.length, 2) &&
                               closeArea (rotated ? offset[0].geom.seg.begC.x : offset[0].geom.seg.begC.y,
                                          rotated ? -.131 : .131),
                           "profile wallPart keeps actual shifted contact plane and finite interval");
                    check (profileClamp ({wallPart (1, 3)}, false).IsEmpty (),
                           "non-profile wallPart retains transverse gate");
                    for (bool reverseParts : {false, true}) {
                        const GS::Array<API_WallPart> ambiguous =
                            reverseParts ? GS::Array<API_WallPart>{wallPart (1, 3, 2), wallPart (1, 3)}
                                         : GS::Array<API_WallPart>{wallPart (1, 3), wallPart (1, 3, 2)};
                        check (profileClamp (ambiguous, true).IsEmpty (),
                               "profile wallPart ambiguous shifted carriers fail closed independent of order");
                    }
                    auto disjoint = profileClamp ({wallPart (0, 1.5), wallPart (2.5, 4), wallPart (0, 1.5)}, true);
                    check (disjoint.GetSize () == 2 && closeArea (disjoint[0].geom.length, 1.5) &&
                               closeArea (disjoint[1].geom.length, 1.5),
                           "profile wallPart one carrier preserves gaps and merges duplicates");
                }
            }
            wall = contactWall (.2, 3.8);
            wall.geom.seg.begC.y = wall.geom.seg.endC.y = .131;
            const GS::Array<Sector> strictEdges = {{{0, .131}, {4, .131}}, edges[0], edges[1]};
            for (bool reverseParts : {false, true}) {
                const GS::Array<API_WallPart> parts =
                    reverseParts
                        ? GS::Array<API_WallPart>{wallPart (.5, 3.5, 3), wallPart (1, 3), wallPart (.5, 3.5, 2)}
                        : GS::Array<API_WallPart>{wallPart (.5, 3.5, 2), wallPart (1, 3), wallPart (.5, 3.5, 3)};
                const auto strict = SurfaceWall_ClampToParts (wall, {0, 0}, {4, 0}, parts, strictEdges, 0, {}, true);
                check (strict.GetSize () == 1 && closeArea (strict[0].geom.length, 2),
                       "profile wallPart strict carrier takes priority over shifted candidates");
            }
            auto shiftedLeft = wall, shiftedRight = wall;
            shiftedLeft.geom.seg.endC.x = 1.5;
            shiftedRight.geom.seg.begC.x = 2.5;
            const auto shiftedGap = SurfaceWall_ClampToParts (
                shiftedLeft, {0, 0}, {4, 0}, {wallPart (0, 4)}, edges, 0, {shiftedLeft, shiftedRight}, true);
            check (shiftedGap.GetSize () == 1 && closeArea (shiftedGap[0].geom.seg.begC.x, 0) &&
                       closeArea (shiftedGap[0].geom.seg.endC.x, 1.5),
                   "profile wallPart extends outer end without closing peer gap");
            opening.objLoc = .5;
            opening.width = 1;
            wall.openings.Push (opening);
            const auto shiftedOpening =
                SurfaceWall_ClampToParts (wall, {0, 0}, {4, 0}, {wallPart (0, 0)}, edges, 0, {}, true);
            check (shiftedOpening.GetSize () == 1 && shiftedOpening[0].openings.GetSize () == 1 &&
                       closeArea (shiftedOpening[0].openings[0].width, 1.2),
                   "profile wallPart sentinel extension preserves edge notch");
            // Регрессия профильного смещения: конец.
        }
        // Регрессия раннего фильтра стеновых граней: начало.
        {
            const auto smallFace = [] (double height) {
                RoomSurface face;
                face.normalWorld = {0, 1, 0};
                RoomSurfaceContour contour;
                for (const API_Coord3D point : {API_Coord3D{0, 0, 0},
                                                API_Coord3D{1, 0, 0},
                                                API_Coord3D{1, 0, height},
                                                API_Coord3D{0, 0, height}}) {
                    RoomSurfaceVertex vertex;
                    vertex.world = point;
                    vertex.local = {point.x, point.y, 1};
                    contour.vertices.Push (vertex);
                }
                face.contours.Push (contour);
                return face;
            };
            check (RoomSurface_IsBelowMinimumWallHeight (API_WallID, smallFace (.004)),
                   "raw wall face below five millimeters is filtered in world coordinates");
            check (!RoomSurface_IsBelowMinimumWallHeight (API_WallID, smallFace (.005)) &&
                       !RoomSurface_IsBelowMinimumWallHeight (API_WallID, smallFace (.006)),
                   "raw wall face equal or above five millimeters survives");
            auto small = smallFace (.004);
            for (API_ElemTypeID type : {API_ZoneID, API_MeshID, API_ColumnID})
                check (!RoomSurface_IsBelowMinimumWallHeight (type, small), "raw non-wall face is not filtered");
            small.normalWorld = {0, 0, 1};
            check (!RoomSurface_IsBelowMinimumWallHeight (API_WallID, small), "raw horizontal wall face survives");
            small = smallFace (.004);
            small.origin = RoomSurfaceOrigin::PreparedAnalytic;
            check (!RoomSurface_IsBelowMinimumWallHeight (API_WallID, small),
                   "analytic wall is not raw face filter input");
            small = smallFace (.004);
            small.contours[0].vertices[0].world.z = std::numeric_limits<double>::quiet_NaN ();
            check (!RoomSurface_IsBelowMinimumWallHeight (API_WallID, small),
                   "invalid raw wall face is not an intentional skip");
            check (!RoomSurface_IsBelowMinimumWallHeight (API_WallID, RoomSurface ()) &&
                       !RoomSurface_IsBelowMinimumWallHeight (API_WallID, smallFace (0)),
                   "empty or zero-height raw wall face is not an intentional skip");
        }
        // Регрессия раннего фильтра стеновых граней: конец.
        const auto atLevel = [] (RoomSurface face, double z) {
            face.planeOffset = -face.normalWorld.z * z;
            for (auto &contour : face.contours)
                for (auto &point : contour.vertices)
                    point.world.z = point.local.z = z;
            return face;
        };
        const auto slabArea = [] (const GS::Array<OtdSlab> &slabs) {
            double sum = 0;
            for (const auto &slab : slabs)
                sum += slab.poly.CalcArea ();
            return sum;
        };
        // Регрессия высотного отбора перекрытий: начало.
        {
            const auto nominalPolygon = [&] (double z, double width = 4) {
                RoomSurfacePiece piece;
                piece.status = RoomSurfacePieceStatus::Matched;
                piece.baseGuid = zoneGuid;
                piece.baseType = API_ZoneID;
                piece.normal = {0, 0, -1};
                piece.planeOffset = z;
                piece.area = width * 3;
                RoomSurfacePieceContour contour;
                const auto face = atLevel (rectangle (0, width, 0, 3, -1), z);
                for (const auto &vertex : face.contours[0].vertices)
                    contour.vertices.Push (vertex.world);
                piece.contours.Push (contour);
                GS::Array<OtdSlab> result;
                check (SurfaceSlabs_Build (piece, 0, result) && result.GetSize () == 1,
                       "nominal zone candidate has its own finite polygon");
                return result.IsEmpty () ? OtdSlab () : result[0];
            };

            // Регрессия 102: границы пола задаёт полигон зоны, а не проекция её 3D-тела.
            for (bool analytic : {false, true}) {
                for (bool onlyOnSlab : {false, true}) {
                    for (int footprintCase = 0; footprintCase < 4; ++footprintCase) {
                        auto own = nominalPolygon (0);
                        auto zoneInput = snapshot (zoneGuid, atLevel (rectangle (0, 4, 0, 3, -1), 0));
                        if (footprintCase == 0)
                            zoneInput = snapshot (zoneGuid, atLevel (rectangle (0, 4.25, 0, 3, -1), 0));
                        else if (footprintCase == 1)
                            zoneInput = snapshot (zoneGuid, atLevel (rectangle (.25, 3.75, 0, 3, -1), 0));
                        else if (footprintCase == 2) {
                            zoneInput = snapshot (zoneGuid, atLevel (rectangle (0, 1.5, 0, 3, -1), 0));
                            auto right = atLevel (rectangle (2.5, 4, 0, 3, -1), 0);
                            right.polygonIndex = 2;
                            zoneInput.bodies[0].surfaces.Push (right);
                        } else {
                            const GS::Array<Point2D> vertices = {{1, 1}, {2, 1}, {2, 2}, {1, 2}};
                            const auto hole = Geometry::Polygon2D::Create (vertices, 0);
                            own.poly = own.poly.Substract (hole[0])[0];
                        }
                        auto upper = source (baseA, atLevel (rectangle (0, 4, 0, 3, 1), 0), API_SlabID);
                        auto lower = source (baseB, atLevel (rectangle (0, 4.5, 0, 3, 1), -.3), API_SlabID);
                        GS::Array<OtdSlab> prepared;
                        if (analytic) {
                            upper.origin = lower.origin = RoomSurfaceOrigin::PreparedAnalytic;
                            auto upperSlab = nominalPolygon (-.2);
                            upperSlab.height = .2;
                            upperSlab.draw.base_guid = baseA;
                            upperSlab.draw.base_type = API_SlabID;
                            auto lowerSlab = nominalPolygon (-.5, 4.5);
                            lowerSlab.height = .2;
                            lowerSlab.draw.base_guid = baseB;
                            lowerSlab.draw.base_type = API_SlabID;
                            prepared = {upperSlab, lowerSlab};
                        }
                        GS::Array<OtdSlab> output;
                        double rejectedArea = 0;
                        check (OtdSlab_BuildProjectedFinishes (zoneInput,
                                                               {upper, lower},
                                                               {baseA, baseB},
                                                               Floor,
                                                               0,
                                                               output,
                                                               rejectedArea,
                                                               &own,
                                                               onlyOnSlab,
                                                               nullptr,
                                                               analytic ? &prepared : nullptr,
                                                               nullptr,
                                                               &own.poly),
                               "own zone contour admits native and prepared floor candidates");
                        check (output.GetSize () == 1 && output[0].draw.base_guid == baseA &&
                                   closeArea (output[0].zBottom, 0) && closeArea (rejectedArea, 0),
                               "own zone contour yields one upper slab, no lower outside strip");
                        Geometry::MultiPolygon2D expected, actual;
                        expected.Push (own.poly);
                        for (const auto &floor : output)
                            actual.Push (floor.poly);
                        actual.Unify ();
                        check (Geometry::MultiPolygon2D::Substract (expected, actual).CalcArea () <= AreaTolerance &&
                                   Geometry::MultiPolygon2D::Substract (actual, expected).CalcArea () <=
                                       AreaTolerance &&
                                   actual.GetSize () == 1 && actual[0].GetContourNum () == own.poly.GetContourNum (),
                               "one floor preserves the complete own zone contour and its holes");
                        const auto meshGuid = APIGuidFromString ("791EA763-F1E8-4D6D-A9CE-9DA450C0E666");
                        MeshFloorSource mesh;
                        mesh.surface = source (meshGuid, atLevel (rectangle (0, 4.25, 0, 3, 1), -.2), API_MeshID);
                        mesh.hasBottom = false;
                        for (bool withProvenance : {false, true}) {
                            MixedFloorGeometry mixed;
                            MixedFloorProvenance provenance;
                            const bool built = withProvenance
                                                   ? OtdSlab_BuildFiniteMixedGeometryWithProvenance (zoneInput,
                                                                                                     {upper, lower},
                                                                                                     {baseA, baseB},
                                                                                                     0,
                                                                                                     own,
                                                                                                     onlyOnSlab,
                                                                                                     prepared,
                                                                                                     0,
                                                                                                     {mesh},
                                                                                                     mixed,
                                                                                                     provenance,
                                                                                                     &own.poly)
                                                   : OtdSlab_BuildFiniteMixedGeometry (zoneInput,
                                                                                       {upper, lower},
                                                                                       {baseA, baseB},
                                                                                       0,
                                                                                       own,
                                                                                       onlyOnSlab,
                                                                                       prepared,
                                                                                       0,
                                                                                       {mesh},
                                                                                       mixed,
                                                                                       &own.poly);
                            check (built && mixed.floors.GetSize () == 1 && mixed.floors[0].draw.base_guid == baseA &&
                                       closeArea (mixed.floors[0].zBottom, 0) && closeArea (mixed.rejectedArea, 0) &&
                                       mixed.floors[0].poly.GetContourNum () == own.poly.GetContourNum () &&
                                       own.poly.Substract (mixed.floors[0].poly).CalcArea () <= AreaTolerance &&
                                       mixed.floors[0].poly.Substract (own.poly).CalcArea () <= AreaTolerance,
                                   "both mixed routes retain one complete floor in the explicit zone contour");
                        }
                    }
                }
            }
            {
                auto own = nominalPolygon (0);
                auto zoneInput = snapshot (zoneGuid, atLevel (rectangle (0, 4, 0, 3, -1), 0));
                auto upper = source (baseA, atLevel (rectangle (0, 2, 0, 3, 1), 0), API_SlabID);
                auto right = atLevel (rectangle (2, 4, 0, 3, 1), 0);
                right.polygonIndex = 2;
                upper.snapshot.bodies[0].surfaces.Push (right);
                GS::Array<OtdSlab> output;
                double rejectedArea = 0;
                check (OtdSlab_BuildProjectedFinishes (
                           zoneInput, {upper}, {baseA}, Floor, 0, output, rejectedArea, &own, true) &&
                           output.GetSize () == 1 && closeArea (slabArea (output), 12) &&
                           output[0].draw.base_guid == baseA && closeArea (output[0].zBottom, 0),
                       "adjacent coplanar faces of one slab create one floor");
                auto meshInput = source (baseB, atLevel (rectangle (0, 2, 0, 3, 1), -.2), API_MeshID);
                MeshFloorSource mesh;
                mesh.surface = meshInput;
                mesh.hasBottom = false;
                for (bool withProvenance : {false, true}) {
                    MixedFloorGeometry mixed;
                    MixedFloorProvenance provenance;
                    const bool ok =
                        withProvenance
                            ? OtdSlab_BuildFiniteMixedGeometryWithProvenance (
                                  zoneInput, {upper}, {baseA}, 0, own, true, {}, 0, {mesh}, mixed, provenance)
                            : OtdSlab_BuildFiniteMixedGeometry (
                                  zoneInput, {upper}, {baseA}, 0, own, true, {}, 0, {mesh}, mixed);
                    check (ok && mixed.floors.GetSize () == 1 && closeArea (slabArea (mixed.floors), 12) &&
                               mixed.floors[0].draw.base_guid == baseA && closeArea (mixed.floors[0].zBottom, 0),
                           "losing admissible mesh leaves no artificial seam in one slab floor");
                }
                // Слияние Slab-частей сдвигает индекс сохранившейся Mesh-грани.
                auto below = upper;
                for (auto &face : below.snapshot.bodies[0].surfaces)
                    face = atLevel (face, -.1);
                mesh.surface = source (baseB, atLevel (rectangle (0, 1, 0, 3, 1), -.2), API_MeshID);
                auto middle = atLevel (rectangle (2, 3, 0, 3, 1), -.2);
                middle.polygonIndex = 2;
                auto raised = atLevel (rectangle (3, 4, 0, 3, 1), -.05);
                raised.polygonIndex = 3;
                mesh.surface.snapshot.bodies[0].surfaces.Push (middle);
                mesh.surface.snapshot.bodies[0].surfaces.Push (raised);
                MixedFloorGeometry mixed;
                mixed.floors.Push (own);
                MixedFloorProvenance provenance;
                check (OtdSlab_BuildFiniteMixedGeometryWithProvenance (
                           zoneInput, {below}, {baseA}, 0, own, true, {}, 0, {mesh}, mixed, provenance, &own.poly) &&
                           mixed.floors.GetSize () == 3 && mixed.floors[0].draw.base_guid == zoneGuid &&
                           closeArea (mixed.floors[0].poly.CalcArea (), 12) &&
                           mixed.floors[1].draw.base_guid == baseA && closeArea (mixed.floors[1].poly.CalcArea (), 9) &&
                           mixed.floors[2].draw.base_guid == baseB && closeArea (mixed.floors[2].poly.CalcArea (), 3),
                       "slab rejoin preserves visible mesh face and existing result prefix");
                bool mapped = provenance.mesh.contributions.GetSize () == 1;
                for (const auto &contribution : provenance.mesh.contributions)
                    mapped = mapped && contribution.floorIndex == 2 &&
                             contribution.supportIndex < provenance.mesh.supports.GetSize () &&
                             provenance.mesh.supports[contribution.supportIndex].ownerGuid == baseB &&
                             closeArea (contribution.domain.CalcArea (), 3);
                check (mapped, "mesh contribution indices follow slab rejoin and prefix offset");

                auto separated = source (baseA, atLevel (rectangle (0, 1, 0, 3, 1), 0), API_SlabID);
                right = atLevel (rectangle (3, 4, 0, 3, 1), 0);
                right.polygonIndex = 2;
                separated.snapshot.bodies[0].surfaces.Push (right);
                output.Clear ();
                check (OtdSlab_BuildProjectedFinishes (
                           zoneInput, {separated}, {baseA}, Floor, 0, output, rejectedArea, &own, true) &&
                           output.GetSize () == 2 && closeArea (slabArea (output), 6),
                       "slab rejoin never fills a gap between disconnected components");
            }

            struct AdmissionCase {
                double bottom, top;
                bool floor, ceiling;
            };

            const AdmissionCase cases[] = {{-100, .1, true, false},
                                           {-1, 0, true, false},
                                           {0, .2, true, false},
                                           {-.8, -.5, true, false},
                                           {-.8, -.5001, false, false},
                                           {.0001, .2, false, false},
                                           {2.9, 100, false, true},
                                           {2.8, 3, false, true},
                                           {3, 3.2, false, true},
                                           {3.5, 3.8, false, true},
                                           {3.5001, 3.8, false, false},
                                           {2.8, 2.9999, false, false},
                                           {-100, 100, true, true}};
            for (bool analytic : {false, true}) {
                for (const auto &item : cases) {
                    auto candidate = source (baseA, atLevel (rectangle (0, 4, 0, 3, 1), item.top), API_SlabID);
                    auto bottomFace = atLevel (rectangle (0, 4, 0, 3, -1), item.bottom);
                    bottomFace.polygonIndex = 2;
                    candidate.snapshot.bodies[0].surfaces.Push (bottomFace);
                    candidate.origin = analytic ? RoomSurfaceOrigin::PreparedAnalytic : RoomSurfaceOrigin::Native3D;
                    GS::Array<OtdSlab> prepared;
                    if (analytic) {
                        RoomSurfacePiece piece;
                        piece.status = RoomSurfacePieceStatus::Matched;
                        piece.baseGuid = baseA;
                        piece.baseType = API_SlabID;
                        piece.normal = {0, 0, -1};
                        piece.planeOffset = item.bottom;
                        piece.area = 12;
                        RoomSurfacePieceContour contour;
                        for (const auto &vertex : bottomFace.contours[0].vertices)
                            contour.vertices.Push (vertex.world);
                        piece.contours.Push (contour);
                        check (SurfaceSlabs_Build (piece, 0, prepared) && prepared.GetSize () == 1,
                               "height admission prepared fixture has SDK polygon");
                        if (prepared.IsEmpty ())
                            continue;
                        prepared[0].height = item.top - item.bottom;
                    }
                    for (TypeOtd type : {Floor, Ceil}) {
                        auto zoneInput = snapshot (zoneGuid, atLevel (rectangle (0, 4, 0, 3, -1), 0));
                        zoneInput.bodies[0].surfaces.Push (atLevel (rectangle (0, 4, 0, 3, 1), 3));
                        const bool admitted = type == Floor ? item.floor : item.ceiling;
                        for (bool onlyOnSlab : {false, true}) {
                            GS::Array<OtdSlab> output;
                            double rejectedArea = 0;
                            OtdSlab nominalInput = nominalPolygon (type == Floor ? -.1 : 3.1);
                            const bool ok = OtdSlab_BuildProjectedFinishes (zoneInput,
                                                                            {candidate},
                                                                            {baseA},
                                                                            type,
                                                                            0,
                                                                            output,
                                                                            rejectedArea,
                                                                            &nominalInput,
                                                                            onlyOnSlab,
                                                                            nullptr,
                                                                            analytic ? &prepared : nullptr);
                            const USize expected = admitted || !onlyOnSlab ? 1 : 0;
                            check (ok && output.GetSize () == expected && closeArea (rejectedArea, 0),
                                   "supplied slab role cannot bypass original zone height admission");
                            if (expected && output.GetSize () == expected) {
                                // Номинальная граница конкурирует по отметке наравне с плитами.
                                const bool nominalWins =
                                    !onlyOnSlab && (type == Floor ? item.top < -.1 : item.bottom > 3.1);
                                const API_Guid owner = admitted && !nominalWins ? baseA : zoneGuid;
                                check (output[0].draw.base_guid == owner && closeArea (output[0].poly.CalcArea (), 12),
                                       "height rejection preserves nominal residual and admitted ownership");
                            }
                        }
                    }
                }
            }
            for (TypeOtd type : {Floor, Ceil}) {
                const double originalBoundary = type == Floor ? 0 : 3;
                const double snapshotBoundary = type == Floor ? .2 : 2.8;
                auto zoneInput =
                    snapshot (zoneGuid, atLevel (rectangle (0, 4, 0, 3, type == Floor ? -1 : 1), snapshotBoundary));
                auto candidate =
                    source (baseA,
                            atLevel (rectangle (0, 4, 0, 3, type == Floor ? 1 : -1), type == Floor ? -.4 : 3.4),
                            API_SlabID);
                GS::Array<OtdSlab> output;
                double rejectedArea = 0;
                check (OtdSlab_BuildProjectedFinishes (zoneInput,
                                                       {candidate},
                                                       {baseA},
                                                       type,
                                                       0,
                                                       output,
                                                       rejectedArea,
                                                       nullptr,
                                                       true,
                                                       nullptr,
                                                       nullptr,
                                                       &originalBoundary) &&
                           output.GetSize () == 1 && output[0].draw.base_guid == baseA,
                       "original zone level overrides trimmed snapshot for slab admission");
                auto nominalInput = nominalPolygon (type == Floor ? 0 : 2.5);
                for (bool onlyOnSlab : {false, true}) {
                    output.Clear ();
                    check (OtdSlab_BuildProjectedFinishes (zoneInput,
                                                           {candidate},
                                                           {baseA},
                                                           type,
                                                           0,
                                                           output,
                                                           rejectedArea,
                                                           &nominalInput,
                                                           onlyOnSlab,
                                                           nullptr,
                                                           nullptr,
                                                           &originalBoundary) &&
                               output.GetSize () == 1 && output[0].draw.base_guid == (onlyOnSlab ? baseA : zoneGuid) &&
                               closeArea (output[0].zBottom,
                                          onlyOnSlab ? (type == Floor ? -.4 : 3.4) : nominalInput.zBottom),
                           "own zone polygon wins sorted priority unless only on slabs is enabled");
                }
                nominalInput = nominalPolygon (type == Floor ? 0 : 2.5, 3);
                output.Clear ();
                rejectedArea = 0;
                check (OtdSlab_BuildProjectedFinishes (zoneInput,
                                                       {candidate},
                                                       {baseA},
                                                       type,
                                                       0,
                                                       output,
                                                       rejectedArea,
                                                       &nominalInput,
                                                       false,
                                                       nullptr,
                                                       nullptr,
                                                       &originalBoundary) &&
                           output.GetSize () == 2 && output[0].draw.base_guid == zoneGuid &&
                           output[1].draw.base_guid == baseA && closeArea (output[0].poly.CalcArea (), 9) &&
                           closeArea (output[1].poly.CalcArea (), 3) && closeArea (rejectedArea, 0),
                       "nominal wins only inside its own finite polygon and leaves uncovered support");
                for (bool preparedRoute : {false, true}) {
                    for (bool onlyOnSlab : {false, true}) {
                        for (double slabWidth : {2., 4.}) {
                            for (double nominalWidth : {2., 4.}) {
                                nominalInput = nominalPolygon (originalBoundary, nominalWidth);
                                candidate = source (
                                    baseA,
                                    atLevel (rectangle (0, slabWidth, 0, 3, type == Floor ? 1 : -1), originalBoundary),
                                    API_SlabID);
                                auto preparedSlab = nominalPolygon (originalBoundary, slabWidth);
                                preparedSlab.draw.base_guid = baseA;
                                preparedSlab.draw.base_type = API_SlabID;
                                preparedSlab.height = .2;
                                preparedSlab.zBottom = originalBoundary - (type == Floor ? .2 : 0);
                                GS::Array<OtdSlab> preparedInputs = {preparedSlab};
                                if (preparedRoute)
                                    candidate.origin = RoomSurfaceOrigin::PreparedAnalytic;
                                GS::Array<OtdWall> steps;
                                output.Clear ();
                                rejectedArea = 0;
                                const bool built =
                                    OtdSlab_BuildProjectedFinishes (zoneInput,
                                                                    {candidate},
                                                                    {baseA},
                                                                    type,
                                                                    0,
                                                                    output,
                                                                    rejectedArea,
                                                                    &nominalInput,
                                                                    onlyOnSlab,
                                                                    &steps,
                                                                    preparedRoute ? &preparedInputs : nullptr,
                                                                    &originalBoundary);
                                const double nominalArea = onlyOnSlab ? 0 : std::max (0., nominalWidth - slabWidth) * 3;
                                check (built && output.GetSize () == (nominalArea > 0 ? 2 : 1) &&
                                           output[0].draw.base_guid == baseA &&
                                           output[0].draw.base_type == API_SlabID &&
                                           closeArea (output[0].zBottom, originalBoundary) &&
                                           closeArea (output[0].poly.CalcArea (), slabWidth * 3) &&
                                           closeArea (rejectedArea, 0) && steps.IsEmpty (),
                                       "equal elevation keeps real slab coverage and ownership before nominal");
                                if (nominalArea > 0)
                                    check (output.GetSize () == 2 && output[1].draw.base_guid == zoneGuid &&
                                               closeArea (output[1].poly.CalcArea (), nominalArea),
                                           "equal elevation leaves nominal only outside real slab coverage");
                            }
                        }
                    }
                }
            }
        }
        // Регрессия высотного отбора перекрытий: конец.
        // Кандидаты для проверки приоритета и покрытия находятся в полуметровом диапазоне допуска.
        auto floorZone = snapshot (zoneGuid, atLevel (rectangle (0, 4, 0, 3, -1), 0));
        auto lower = source (baseA, atLevel (rectangle (0, 4, 0, 3, 1), -0.2), API_SlabID);
        auto slabBottomFace = atLevel (rectangle (0, 4, 0, 3, -1), -0.5);
        slabBottomFace.polygonIndex = 2;
        lower.snapshot.bodies[0].surfaces.Push (slabBottomFace);
        GS::Array<RoomSurfaceSource> slabSources = {lower};
        GS::Array<API_Guid> roles = {baseA};
        GS::Array<OtdSlab> projected;
        double rejected = 0;
        check (OtdSlab_BuildProjectedFinishes (floorZone, slabSources, roles, Floor, 0, projected, rejected) &&
                   projected.GetSize () == 1 && closeArea (slabArea (projected), 12) &&
                   closeArea (projected[0].zBottom, -0.2) && projected[0].draw.base_guid == baseA &&
                   projected[0].draw.type == Floor && projected[0].surface_geometry && rejected == 0,
               "discovered floor across gap uses actual upper slab face and original guid");
        auto ceilingZone = snapshot (zoneGuid, atLevel (rectangle (0, 4, 0, 3, 1), 3));
        slabSources = {source (baseB, atLevel (rectangle (0, 4, 0, 3, -1), 3.4), API_SlabID)};
        auto slabTopFace = atLevel (rectangle (0, 4, 0, 3, 1), 3.8);
        slabTopFace.polygonIndex = 2;
        slabSources[0].snapshot.bodies[0].surfaces.Push (slabTopFace);
        roles = {baseB};
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (ceilingZone, slabSources, roles, Ceil, 0, projected, rejected) &&
                   projected.GetSize () == 1 && closeArea (projected[0].zBottom, 3.4) &&
                   projected[0].draw.base_guid == baseB && projected[0].draw.type == Ceil,
               "discovered ceiling across gap uses actual lower slab face");
        OtdSlab nominalCeiling;
        nominalCeiling.poly = projected[0].poly;
        nominalCeiling.zBottom = 2.8;
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (
                   ceilingZone, slabSources, roles, Ceil, 0, projected, rejected, &nominalCeiling, false) &&
                   projected.GetSize () == 1 && closeArea (projected[0].zBottom, 2.8) &&
                   closeArea (slabArea (projected), 12),
               "ceiling above zone height falls back to nominal zone ceiling candidate");
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (
                   ceilingZone, slabSources, roles, Ceil, 0, projected, rejected, &nominalCeiling, true) &&
                   projected.GetSize () == 1 && closeArea (projected[0].zBottom, 3.4) &&
                   projected[0].draw.base_guid == baseB,
               "ceil_by_slab ignores nominal zone ceiling candidate");
        roles = {baseA};
        projected.Clear ();
        check (!OtdSlab_BuildProjectedFinishes (ceilingZone, slabSources, roles, Ceil, 0, projected, rejected) &&
                   projected.IsEmpty (),
               "missing role snapshot fails atomically");
        slabSources = {source (baseA, atLevel (rectangle (0, 2, 0, 3, 1), -0.2), API_SlabID),
                       source (baseB, atLevel (rectangle (2, 4, 0, 3, 1), -0.4), API_SlabID)};
        roles = {baseA, baseB, baseA};
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (floorZone, slabSources, roles, Floor, 0, projected, rejected) &&
                   projected.GetSize () == 2 && closeArea (slabArea (projected), 12) && rejected == 0,
               "adjacent different slab levels split room coverage without duplicate roles");
        GS::Array<OtdSlab> reversedSlabs;
        GS::Array<RoomSurfaceSource> reverseSources = {slabSources[1], slabSources[0]};
        double reverseRejected = 0;
        bool stable = OtdSlab_BuildProjectedFinishes (
                          floorZone, reverseSources, roles, Floor, 0, reversedSlabs, reverseRejected) &&
                      reversedSlabs.GetSize () == projected.GetSize ();
        for (UIndex i = 0; stable && i < projected.GetSize (); ++i)
            stable = projected[i].draw.base_guid == reversedSlabs[i].draw.base_guid &&
                     closeArea (projected[i].zBottom, reversedSlabs[i].zBottom) &&
                     closeArea (projected[i].poly.CalcArea (), reversedSlabs[i].poly.CalcArea ());
        check (stable, "projected ownership is independent of candidate order");
        slabSources[1] = source (baseB, atLevel (rectangle (1, 4, 0, 3, 1), -0.4), API_SlabID);
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (floorZone, slabSources, roles, Floor, 0, projected, rejected) &&
                   closeArea (slabArea (projected), 12) && closeArea (rejected, 0) && projected.GetSize () == 2 &&
                   projected[0].draw.base_guid == baseA && closeArea (projected[0].poly.CalcArea (), 6),
               "unequal floor elevations use descending priority then remaining coverage");
        const auto fullUpper = source (baseA, atLevel (rectangle (0, 4, 0, 3, 1), -0.2), API_SlabID);
        const auto fullLower = source (baseB, atLevel (rectangle (0, 4, 0, 3, 1), -0.4), API_SlabID);
        for (bool reverseSourceOrder : {false, true}) {
            for (bool reverseRoleOrder : {false, true}) {
                const GS::Array<RoomSurfaceSource> fullSources =
                    reverseSourceOrder ? GS::Array<RoomSurfaceSource>{fullLower, fullUpper}
                                       : GS::Array<RoomSurfaceSource>{fullUpper, fullLower};
                const GS::Array<API_Guid> fullRoles =
                    reverseRoleOrder ? GS::Array<API_Guid>{baseB, baseA} : GS::Array<API_Guid>{baseA, baseB};
                GS::Array<OtdSlab> fullProjected;
                double fullRejected = 0;
                check (OtdSlab_BuildProjectedFinishes (
                           floorZone, fullSources, fullRoles, Floor, 0, fullProjected, fullRejected) &&
                           fullProjected.GetSize () == 1 && fullProjected[0].draw.base_guid == baseA &&
                           fullProjected[0].draw.type == Floor && closeArea (fullProjected[0].zBottom, -0.2) &&
                           closeArea (fullProjected[0].poly.CalcArea (), 12) && closeArea (fullRejected, 0),
                       "complete upper floor covers strict lower floor in either source and role order");
            }
        }
        auto holed = atLevel (rectangle (0, 4, 0, 3, 1), -0.2);
        holed.contours.Push (atLevel (rectangle (1, 2, 1, 2, 1), -0.2).contours[0]);
        holed.contours[1].hole = true;
        slabSources = {source (baseA, holed, API_SlabID)};
        roles = {baseA};
        projected.Clear ();
        rejected = 0;
        check (OtdSlab_BuildProjectedFinishes (floorZone, slabSources, roles, Floor, 0, projected, rejected) &&
                   closeArea (slabArea (projected), 11) && rejected == 0,
               "projected slab opening remains empty without zone fallback");
        floorZone.bodies.Push (floorZone.bodies[0]);
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (floorZone, slabSources, roles, Floor, 0, projected, rejected) &&
                   closeArea (slabArea (projected), 11),
               "duplicate room bodies do not duplicate slab finishes");
        auto conflictingFace = atLevel (rectangle (0, 4, 0, 3, 1), -0.6);
        conflictingFace.polygonIndex = 2;
        slabSources[0].snapshot.bodies[0].surfaces.Push (conflictingFace);
        projected.Clear ();
        rejected = 0;
        check (OtdSlab_BuildProjectedFinishes (floorZone, slabSources, roles, Floor, 0, projected, rejected) &&
                   closeArea (slabArea (projected), 11) && closeArea (rejected, 0) && projected.GetSize () == 1 &&
                   closeArea (projected[0].zBottom, -0.2),
               "same slab levels retain higher face and exclude its holes from lower coverage");
        slabSources = {source (baseA, atLevel (rectangle (5, 6, 0, 3, 1), -0.2), API_SlabID)};
        projected.Clear ();
        rejected = 0;
        check (OtdSlab_BuildProjectedFinishes (floorZone, slabSources, roles, Floor, 0, projected, rejected) &&
                   projected.IsEmpty () && rejected == 0,
               "discovered slab outside room projection creates no finish and no fallback");
        OtdSlab nominal;
        nominal.zBottom = 0;
        nominal.poly = nominalCeiling.poly;
        GS::Array<OtdWall> steps;
        slabSources.Clear ();
        roles.Clear ();
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (
                   floorZone, slabSources, roles, Floor, 2, projected, rejected, &nominal, false, &steps) &&
                   projected.GetSize () == 1 && closeArea (slabArea (projected), 12) &&
                   projected[0].draw.base_guid == APINULLGuid && projected[0].floorInd == 2 &&
                   projected[0].zBottom == 0 && projected[0].surface_geometry && steps.IsEmpty (),
               "zero-source floor uses nominal residual when by-slab is disabled");
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (
                   floorZone, slabSources, roles, Floor, 0, projected, rejected, &nominal, true, &steps) &&
                   projected.IsEmpty (),
               "zero-source floor by-slab suppresses residual");
        nominalCeiling.zBottom = 3.1;
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (
                   ceilingZone, slabSources, roles, Ceil, 0, projected, rejected, &nominalCeiling, false, &steps) &&
                   projected.GetSize () == 1 && closeArea (projected[0].zBottom, 3.1) && projected[0].draw.type == Ceil,
               "zero-source ceiling residual uses supplied main-plus-down nominal plane");
        slabSources = {source (baseA, atLevel (rectangle (0, 2, 0, 3, -1), 3.2), API_SlabID),
                       source (baseB, atLevel (rectangle (1, 4, 0, 3, -1), 3.4), API_SlabID)};
        roles = {baseA, baseB};
        projected.Clear ();
        rejected = 0;
        check (OtdSlab_BuildProjectedFinishes (ceilingZone, slabSources, roles, Ceil, 0, projected, rejected) &&
                   projected.GetSize () == 2 && closeArea (slabArea (projected), 12) &&
                   projected[0].draw.base_guid == baseA && closeArea (projected[0].zBottom, 3.2) &&
                   closeArea (projected[0].poly.CalcArea (), 6) && projected[1].draw.base_guid == baseB &&
                   closeArea (projected[1].zBottom, 3.4) && closeArea (projected[1].poly.CalcArea (), 6) &&
                   rejected == 0,
               "ceiling uses ascending lower-face priority then remaining coverage");
        slabSources[0] = source (baseA, atLevel (rectangle (0, 2, 0, 3, -1), 3.4), API_SlabID);
        // Номинальный потолок идёт после перекрытий, чтобы проверить неоднозначность их покрытия.
        nominalCeiling.zBottom = 3.6;
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (
                   ceilingZone, slabSources, roles, Ceil, 0, projected, rejected, &nominalCeiling, false, &steps) &&
                   closeArea (slabArea (projected), 9) && closeArea (rejected, 3),
               "equal-level owner overlap is excluded, never converted to nominal fallback");
        slabSources = {source (baseA, atLevel (rectangle (0, 2, 0, 3, 1), 0.2), API_SlabID)};
        slabSources[0].snapshot.bodies[0].surfaces.Push (atLevel (rectangle (0, 2, 0, 3, -1), -0.1));
        roles = {baseA};
        nominal.zBottom = 0;
        projected.Clear ();
        steps.Clear ();
        rejected = 0;
        check (OtdSlab_BuildProjectedFinishes (
                   floorZone, slabSources, roles, Floor, 0, projected, rejected, &nominal, false, &steps) &&
                   projected.GetSize () == 2 && closeArea (slabArea (projected), 12) &&
                   projected[1].draw.base_guid == APINULLGuid && closeArea (projected[1].zBottom, 0) &&
                   steps.GetSize () == 1 && closeArea (steps[0].geom.height, 0.2) &&
                   closeArea (OtdLinearSegment_GetZBottom (steps[0].geom), 0) && steps[0].draw.base_guid == baseA &&
                   steps[0].draw.type == Floor && steps[0].surface_geometry,
               "partial floor keeps source plus nominal remainder and only internal step edge");
        projected.Clear ();
        steps.Clear ();
        check (OtdSlab_BuildProjectedFinishes (
                   floorZone, slabSources, roles, Floor, 0, projected, rejected, &nominal, true, &steps) &&
                   projected.GetSize () == 1 && closeArea (slabArea (projected), 6),
               "partial floor by-slab flag suppresses nominal remainder only");
        nominal.zBottom = -0.2;
        projected.Clear ();
        steps.Clear ();
        check (OtdSlab_BuildProjectedFinishes (
                   floorZone, slabSources, roles, Floor, 0, projected, rejected, &nominal, false, &steps) &&
                   steps.IsEmpty (),
               "no side finish if nominal floor lies outside source body");
        nominal.zBottom = 0.196;
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (
                   floorZone, slabSources, roles, Floor, 0, projected, rejected, &nominal, false, &steps) &&
                   steps.IsEmpty (),
               "step below legacy five millimeter height threshold is rejected");
        slabSources = {source (baseA, holed, API_SlabID)};
        nominal.zBottom = -0.3;
        projected.Clear ();
        check (OtdSlab_BuildProjectedFinishes (
                   floorZone, slabSources, roles, Floor, 0, projected, rejected, &nominal, false, &steps) &&
                   projected.GetSize () == 1 && closeArea (slabArea (projected), 11),
               "source holes are not backfilled even when nominal residual is enabled");
        slabSources = {source (baseA, atLevel (rectangle (0, 2, 0, 3, -1), 3.2), API_SlabID)};
        slabSources[0].snapshot.bodies[0].surfaces.Push (atLevel (rectangle (0, 2, 0, 3, 1), 3.6));
        nominalCeiling.zBottom = 3.4;
        projected.Clear ();
        steps.Clear ();
        check (OtdSlab_BuildProjectedFinishes (
                   ceilingZone, slabSources, roles, Ceil, 0, projected, rejected, &nominalCeiling, false, &steps) &&
                   projected.GetSize () == 2 && steps.GetSize () == 1 && steps[0].draw.type == Ceil &&
                   closeArea (steps[0].geom.height, 0.2) &&
                   closeArea (OtdLinearSegment_GetZBottom (steps[0].geom), 3.2),
               "ceiling internal step spans source lower face to nominal plane");
        // Проверяем принятые после правил стеновые участки, не исходные прямоугольники перепадов.
        OtdWall side;
        side.draw.base_guid = baseA;
        side.draw.base_type = API_SlabID;
        side.surface_geometry = true;
        side.geom.seg.begC = {0, 0};
        side.geom.seg.endC = {4, 0};
        side.geom.height = 3;
        side.draw.type = Wall_Main;
        side.draw.material.smaterial = u8"Контакт";
        side.draw.favorite.name = u8"Стеновое избранное";
        side.draw.favorite.type = API_WallID;
        OtdWall step = side;
        step.slab_step = true;
        step.draw.type = Floor;
        step.draw.material.smaterial = u8"Перепад";
        const auto acceptedRoom = [&] (const OtdWall &contact, const OtdWall &acceptedStep) {
            OtdRoom room;
            room.create_wall_elements = true;
            room.otdwall = {contact, acceptedStep};
            return room;
        };
        const auto contactArea = [&] (const OtdRoom &room) {
            double area = 0;
            for (const auto &w : room.otdwall)
                if (!w.slab_step)
                    area += OtdWall_GetArea (w);
            return area;
        };
        auto accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && accepted.otdwall.GetSize () == 1 &&
                   accepted.otdwall[0].slab_step && closeArea (contactArea (accepted), 0),
               u8"принятое полное покрытие перепада убирает только дубль контакта независимо от материала");
        step.geom.seg.endC = {2, 0};
        step.geom.height = 1;
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 10) &&
                   accepted.otdwall[0].draw.material.smaterial == side.draw.material.smaterial &&
                   accepted.otdwall[0].draw.favorite.name == side.draw.favorite.name &&
                   accepted.otdwall[0].draw.type == Wall_Main,
               u8"частичное конечное покрытие сохраняет остаток и уже принятые правила контакта");
        step.isValid = false;
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 12),
               u8"отвергнутая правилами боковина не стирает контакт");
        step.isValid = true;
        step.slab_step_writer_eligible = false;
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 12),
               u8"непредставимое избранное боковины не стирает контакт");
        step.slab_step_writer_eligible = true;
        step.draw.base_guid = baseB;
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 12),
               u8"другое основание не вычитается");
        step.draw.base_guid = baseA;
        step.geom.seg.begC.y = step.geom.seg.endC.y = 1;
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 12),
               u8"параллельная другая плоскость не вычитается");
        step.geom.seg.begC.y = step.geom.seg.endC.y = 0;
        step.draw.type = Wall_Up;
        accepted = acceptedRoom (side, step);
        accepted.create_wall_elements = false;
        accepted.create_reveal_elements = true;
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 12),
               u8"отключённый writer боковины после смены типа не стирает контакт");
        step.draw.type = Ceil;
        step.geom.seg.begC = {1, 0, 1};
        step.geom.seg.endC = {3, 0, 1};
        step.geom.height = 1;
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 10) &&
                   accepted.otdwall[0].openings.GetSize () == 1,
               u8"внутреннее конечное покрытие потолочной боковины становится точным отверстием");
        OtdOpening acceptedHole;
        acceptedHole.width = 1;
        acceptedHole.height = 1;
        acceptedHole.objLoc = 2;
        acceptedHole.zBottom = 1;
        acceptedHole.lower = 1;
        acceptedHole.surface_geometry = true;
        side.openings = {acceptedHole};
        step.geom.seg.begC = {0, 0, 0};
        step.geom.seg.endC = {1, 0, 0};
        step.geom.height = 3;
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 8) &&
                   accepted.otdwall[0].openings.GetSize () == 1,
               u8"исходное отверстие контакта сохраняется при частичном вычитании");
        side.openings.Clear ();
        step = side;
        step.slab_step = true;
        step.openings = {acceptedHole};
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 1),
               u8"отверстие принятой боковины не считается покрытием");
        step.openings.Clear ();
        step.geom.seg.endC = {0.00005, 0};
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 12),
               u8"конечная боковина ниже порога writer не стирает контакт");
        step.geom.seg.begC = {0.00005, 0, 0};
        step.geom.seg.endC = {4, 0, 0};
        step.geom.height = 3;
        accepted = acceptedRoom (side, step);
        check (!SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 12),
               u8"непредставимый тонкий остаток сохраняется целиком и явно отвергается");
        step = side;
        step.slab_step = true;
        step.geom.seg.begC = {6, 0};
        step.geom.seg.endC = {8, 0};
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 12),
               u8"конечное непересекающееся покрытие в той же плоскости не вычитается");
        step.geom.seg.begC = {3, 0};
        step.geom.seg.endC = {1, 0};
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) && closeArea (contactArea (accepted), 6),
               u8"обратное направление линии не меняет конечное покрытие боковины");
        side.rise_y = 0.5;
        side.slant_angle = std::atan2 (1.0, 0.5);
        step = side;
        step.slab_step = true;
        step.geom.height = 1;
        accepted = acceptedRoom (side, step);
        check (SlabContacts_DeduplicateAccepted (accepted) &&
                   closeArea (contactArea (accepted), 8 * std::sqrt (1.25)) &&
                   closeArea (accepted.otdwall[0].rise_y, 0.5) && closeArea (accepted.otdwall[0].geom.seg.begC.y, 0.5),
               u8"наклонный остаток остаётся в исходной плоскости и сохраняет подъём");
        // Отделка ступеней сохраняет классификацию пола/потолка; её индексируют до удаления устаревших элементов.
        check (Otd_IsNativeTypeForFinish (Floor, API_WallID) && Otd_IsNativeTypeForFinish (Ceil, API_WallID),
               "floor and ceiling native stepwalls enter existing finish index");
        check (Otd_IsNativeTypeForFinish (Floor, API_SlabID) && Otd_IsNativeTypeForFinish (Floor, API_ObjectID) &&
                   Otd_IsNativeTypeForFinish (Ceil, API_SlabID) && Otd_IsNativeTypeForFinish (Ceil, API_ObjectID),
               "floor and ceiling legacy native types remain accepted");
        check (!Otd_IsNativeTypeForFinish (Floor, API_BeamID) && !Otd_IsNativeTypeForFinish (Ceil, API_ColumnID) &&
                   !Otd_IsNativeTypeForFinish (Wall_Main, API_SlabID) &&
                   Otd_IsNativeTypeForFinish (Reveal_Main, API_BeamID),
               "unrelated native type guards remain unchanged");
        GS::HashTable<API_Guid, TypeOtd> existingStepwalls;
        UnicGuidByGuid stepwallParents;
        UnicGuid stepwallChildren;
        const API_Guid stepwallGuids[] = {APIGuidFromString ("F08C2CD0-7232-4416-8D64-2DCE440E90DE"),
                                          APIGuidFromString ("A3C9FE16-DDD9-4CA4-A00E-F4559D82C0AF"),
                                          APIGuidFromString ("92ED1CC0-57FC-437A-8EE0-A61A6B8193A0"),
                                          APIGuidFromString ("5E3ED48F-75CB-4146-A4F3-D76874F23728")};
        for (Int32 i = 0; i < 4; ++i) {
            const TypeOtd type = i < 2 ? Ceil : Floor;
            if (Otd_IsNativeTypeForFinish (type, API_WallID))
                existingStepwalls.Add (stepwallGuids[i], type);
            stepwallChildren.Add (stepwallGuids[i], true);
        }
        stepwallParents.Add (baseA, stepwallChildren);
        bool hasStepwallBase = false;
        const UnicGuidByBase indexedStepwalls = Otd_BuildByParent (existingStepwalls, stepwallParents, hasStepwallBase);
        const UnicGuidByTypeOtd *stepwallTypes = indexedStepwalls.GetPtr (baseA);
        const UnicGuid *floorStepwalls = stepwallTypes == nullptr ? nullptr : stepwallTypes->GetPtr (Floor);
        const UnicGuid *ceilingStepwalls = stepwallTypes == nullptr ? nullptr : stepwallTypes->GetPtr (Ceil);
        check (hasStepwallBase && floorStepwalls != nullptr && ceilingStepwalls != nullptr &&
                   floorStepwalls->GetSize () == 2 && ceilingStepwalls->GetSize () == 2 &&
                   ceilingStepwalls->ContainsKey (stepwallGuids[0]) &&
                   ceilingStepwalls->ContainsKey (stepwallGuids[1]) && floorStepwalls->ContainsKey (stepwallGuids[2]) &&
                   floorStepwalls->ContainsKey (stepwallGuids[3]),
               "all four classified stepwalls survive parent indexing for obsolete deletion");
        {
            const auto makeCleanupPolygon = [] (const GS::Array<Point2D> &coords,
                                                const GS::Array<UIndex> &ends,
                                                const GS::Array<PolyArcRec> &arcs) {
                return Geometry::Polygon2D::Create (Geometry::PolyFlags_IsSameDirEdgeLegal,
                                                    coords,
                                                    arcs,
                                                    ends,
                                                    Geometry::PolyCreateFlags_IdxRefInContourEndFromZero |
                                                        Geometry::PolyCreateFlags_IdxRefInArcFromZero)[0];
            };
            Geometry::Polygon2D empty;
            check (PolygonVertices_RemoveCollinear (empty) == 0 && empty.IsEmpty (), "polygon cleanup empty input");
            auto polygon = makeCleanupPolygon ({{2, 0}, {3, 0}, {4, 0}, {4, 3}, {0, 3}, {0, 0}, {1, 0}}, {6}, {});
            check (polygon.GetVertexNum () == 7 && PolygonVertices_RemoveCollinear (polygon) == 3 &&
                       polygon.GetVertexNum () == 4 && closeArea (polygon.CalcArea (), 12),
                   "polygon cleanup collinear chain and closed seam");
            check (PolygonVertices_RemoveCollinear (polygon) == 0 && polygon.GetVertexNum () == 4,
                   "polygon cleanup rectangle and repeated call unchanged");
            auto holed = makeCleanupPolygon (
                {{0, 0}, {4, 0}, {4, 3}, {0, 3}, {1, 1}, {1, 1.5}, {1, 2}, {2, 2}, {2, 1}}, {3, 8}, {});
            check (PolygonVertices_RemoveCollinear (holed) == 1 && holed.GetContourNum () == 2 &&
                       holed.GetVertexNum () == 8 && closeArea (holed.CalcArea (), 11),
                   "polygon cleanup preserves hole and orientation");
            PolyArcRec arc;
            arc.begIndex = 3;
            arc.endIndex = 4;
            arc.arcAngle = .5;
            auto curved = makeCleanupPolygon ({{0, 0}, {2, 0}, {4, 0}, {4, 3}, {0, 3}}, {4}, {arc});
            const double curvedArea = curved.CalcArea ();
            check (PolygonVertices_RemoveCollinear (curved) == 1 && curved.GetVertexNum () == 4 &&
                       closeArea (curved.CalcArea (), curvedArea),
                   "polygon cleanup preserves curved coverage");
        }
        TestFunc::FloorCoreChecks (check);
        ParamValue coreParam;
        coreParam.rawName = "{@material:floor_core_test}";
        ParamDictElement coreRead;
        ParamDictValue coreBase;
        coreBase.Add (coreParam.rawName, coreParam);
        coreRead.Add (baseA, coreBase);
        ParamComposite coreComposite;
        // Штатная читалка заполняет слои, не выставляя общий флаг isValid.
        coreComposite.isValid = false;
        coreComposite.composite_type = API_CompositeStructure;
        ParamValueComposite coreLayer;
        coreLayer.fillThick = .02;
        coreLayer.structype = APICWallComp_Finish;
        coreLayer.val = "l[1:paint]";
        coreComposite.composite.Push (coreLayer);
        coreLayer.fillThick = .03;
        coreLayer.structype = 0;
        coreLayer.val = "ignored";
        coreComposite.composite.Push (coreLayer);
        coreLayer.fillThick = .25;
        coreLayer.structype = APICWallComp_Core;
        coreComposite.composite.Push (coreLayer);
        coreLayer.fillThick = .04;
        coreLayer.structype = APICWallComp_Finish;
        coreLayer.val = "l[1:tile]";
        coreComposite.composite.Push (coreLayer);
        ParamDictComposite coreMap;
        coreMap.Add (coreParam.rawName, coreComposite);
        ParamDictCompositeElement coreComposites;
        coreComposites.Add (baseA, coreMap);
        GS::Array<ParamValueComposite> coreFiltered;
        GS::UniString coreFavorite;
        OtdWall coreSource;
        coreSource.draw.base_type = API_WallID;
        check (Param_SetToBase (
                   baseA, false, coreFiltered, coreRead, coreComposites, coreParam, coreFavorite, &coreSource) &&
                   coreSource.floor_core_offset_valid && closeArea (coreSource.floor_core_offset, .05) &&
                   coreFiltered.GetSize () == 1 && closeArea (coreFiltered[0].fillThick, .02),
               "cached full composition depth independent of layer filtering");
        coreFiltered.Clear ();
        check (Param_SetToBase (
                   baseA, true, coreFiltered, coreRead, coreComposites, coreParam, coreFavorite, &coreSource) &&
                   coreSource.floor_core_offset_valid && closeArea (coreSource.floor_core_offset, .04) &&
                   coreFiltered.GetSize () == 1,
               "cached flipped composition depth read before filtering");
        {
            const GS::UniString flagName = "{@flag:rawname_floor_layer_onoff}";
            const GS::UniString propertyName = "{@property:floor-test/allow}";
            auto layers = coreComposite;
            for (UIndex i = 0; i < layers.composite.GetSize (); ++i) {
        #ifdef ServerMainVers_2700
                layers.composite[i].inx = ACAPI_CreateAttributeIndex (i + 1);
        #else
                layers.composite[i].inx = static_cast<API_AttributeIndex> (i + 1);
        #endif
            }

            struct FloorPropertyCase {
                int firstNo;
                int secondNo;
                bool flipped;
                bool valid;
                bool boolean;
                double expected;
                bool coreAtSurface = false;
            };

            const FloorPropertyCase cases[] = {{-1, -1, false, true, true, .05},
                                               {0, -1, false, true, true, 0},
                                               {1, -1, false, true, true, .02},
                                               {2, -1, false, true, true, .05},
                                               {3, -1, false, true, true, .05},
                                               {0, 3, false, true, true, 0},
                                               {0, 3, true, true, true, 0},
                                               {1, -1, true, true, true, .04},
                                               {1, -1, false, false, true, .05},
                                               {1, -1, false, true, false, .05},
                                               {3, -1, false, true, true, 0, true},
                                               {1, -1, true, true, true, 0, true}};
            for (const auto &test : cases) {
                ParamDictValue values;
                ParamValue flag;
                flag.rawName = flagName;
                flag.val.uniStringValue = propertyName;
                values.Add (flagName, flag);
                values.Add (coreParam.rawName, coreParam);
                for (UIndex i = 0; i < layers.composite.GetSize (); ++i) {
                    ParamValue value;
                    value.rawName = propertyName;
                    value.rawName.ReplaceAll (BRACEEND, CharENTER + GS::UniString::Printf ("%d", i + 1) + BRACEEND);
                    value.isValid = test.valid;
                    value.val.type = test.boolean ? API_PropertyBooleanValueType : API_PropertyStringValueType;
                    value.val.boolValue = static_cast<int> (i) != test.firstNo && static_cast<int> (i) != test.secondNo;
                    value.val.uniStringValue = u8"Нет";
                    values.Add (value.rawName, value);
                }
                ParamDictElement requests;
                requests.Add (baseA, values);
                ParamDictComposite compositeMap;
                auto testLayers = layers;
                if (test.coreAtSurface)
                    testLayers.composite[test.flipped ? testLayers.composite.GetSize () - 1 : 0].structype =
                        APICWallComp_Core;
                compositeMap.Add (coreParam.rawName, testLayers);
                ParamDictCompositeElement compositions;
                compositions.Add (baseA, compositeMap);
                GS::Array<ParamValueComposite> filtered;
                OtdWall wall;
                wall.draw.base_type = API_WallID;
                GS::UniString favorite;
                check (Param_SetToBase (
                           baseA, test.flipped, filtered, requests, compositions, coreParam, favorite, &wall) &&
                           wall.floor_core_offset_valid && closeArea (wall.floor_core_offset, test.expected),
                       "353 floor stops at first Boolean No or first core from room");
                check (filtered.GetSize () == 1 && closeArea (filtered[0].fillThick, test.flipped ? .04 : .02),
                       "353 floor property does not change wall finish layers");
            }

            // Нет ядра и запретов: середина полной толщины (решение владельца, #353).
            {
                auto noCore = layers;
                noCore.composite[2].structype = 0;
                ParamDictComposite noCoreMap;
                noCoreMap.Add (coreParam.rawName, noCore);
                ParamDictCompositeElement noCoreCompositions;
                noCoreCompositions.Add (baseA, noCoreMap);
                ParamDictValue allEnabled;
                ParamValue noCoreFlag;
                noCoreFlag.rawName = flagName;
                noCoreFlag.val.uniStringValue = propertyName;
                allEnabled.Add (flagName, noCoreFlag);
                allEnabled.Add (coreParam.rawName, coreParam);
                for (UIndex i = 0; i < noCore.composite.GetSize (); ++i) {
                    ParamValue value;
                    value.rawName = propertyName;
                    value.rawName.ReplaceAll (BRACEEND, CharENTER + GS::UniString::Printf ("%d", i + 1) + BRACEEND);
                    value.isValid = true;
                    value.val.type = API_PropertyBooleanValueType;
                    value.val.boolValue = true;
                    allEnabled.Add (value.rawName, value);
                }
                ParamDictElement noCoreRequests;
                noCoreRequests.Add (baseA, allEnabled);
                GS::Array<ParamValueComposite> noCoreFiltered;
                OtdWall noCoreWall;
                noCoreWall.draw.base_type = API_WallID;
                GS::UniString noCoreFavorite;
                check (Param_SetToBase (baseA,
                                        false,
                                        noCoreFiltered,
                                        noCoreRequests,
                                        noCoreCompositions,
                                        coreParam,
                                        noCoreFavorite,
                                        &noCoreWall) &&
                           noCoreWall.floor_core_offset_valid && closeArea (noCoreWall.floor_core_offset, .17),
                       "353 no-core all enabled floor stops at middle of full thickness");
            }
        }
        const auto corePolygon = [] (bool hole) {
            GS::Array<Point2D> coords;
            for (const Point2D &p : {Point2D{0, 0}, Point2D{4, 0}, Point2D{4, 3}, Point2D{0, 3}})
                coords.Push (p);
            GS::Array<UIndex> ends;
            ends.Push (3);
            if (hole) {
                for (const Point2D &p : {Point2D{1, 1}, Point2D{1, 2}, Point2D{2, 2}, Point2D{2, 1}})
                    coords.Push (p);
                ends.Push (7);
            }
            GS::Array<PolyArcRec> arcs;
            return Geometry::Polygon2D::Create (
                coords, arcs, ends, Geometry::PolyCreateFlags_IdxRefInContourEndFromZero)[0];
        };
        const auto coreRoom = [&] (bool hole) {
            OtdRoom room;
            OtdSlab floor;
            floor.poly = corePolygon (hole);
            floor.draw.type = Floor;
            floor.draw.base_guid = baseB;
            floor.floorInd = 7;
            floor.draw.favorite.name = "preserved";
            floor.draw.otd_guid = segment;
            room.otdslab.Push (floor);
            floor.draw.type = Ceil;
            room.otdslab.Push (floor);
            OtdWall wall;
            wall.geom.seg.begC = {0, 0, 0};
            wall.geom.seg.endC = {4, 0, 0};
            wall.geom.height = 3;
            wall.draw.type = Wall_Main;
            wall.draw.base_guid = baseA;
            wall.draw.base_type = API_WallID;
            wall.surface_geometry = true;
            wall.floor_core_offset_valid = true;
            wall.floor_core_offset = .1;
            room.otdwall.Push (wall);
            return room;
        };
        OtdOpening floorOpening;
        floorOpening.base_guid = baseA;
        floorOpening.objLoc = 2;
        floorOpening.width = 1;
        floorOpening.height = 2;
        floorOpening.base_reveal_width = .5;
        const auto openingPolygon = [] (const GS::Array<Point2D> &points) {
            return Geometry::Polygon2D::Create (points, 0)[0];
        };
        const auto sameCoverage = [] (const Geometry::Polygon2D &a, const Geometry::Polygon2D &b) {
            Geometry::MultiPolygon2D first, second;
            first.Push (a);
            second.Push (b);
            return Geometry::MultiPolygon2D::Substract (first, second).CalcArea () <= 1.e-6 &&
                   Geometry::MultiPolygon2D::Substract (second, first).CalcArea () <= 1.e-6;
        };
        const auto expectedEntrance =
            openingPolygon ({{0, 0}, {1.5, 0}, {1.5, -.5}, {2.5, -.5}, {2.5, 0}, {4, 0}, {4, 3}, {0, 3}});
        for (bool roomReveals : {false, true})
            for (bool openingReveals : {false, true}) {
                auto room = coreRoom (false);
                room.create_reveal_elements = roomReveals;
                floorOpening.create_reveal = openingReveals;
                const auto wall = room.otdwall[0];
                check (FloorContour_ExtendToOpening (room, wall, floorOpening) && room.otdslab.GetSize () == 2 &&
                           sameCoverage (room.otdslab[0].poly, expectedEntrance) &&
                           sameCoverage (room.otdslab[1].poly, corePolygon (false)),
                       "floor opening exact coverage independent of both reveal flags, ceiling unchanged");
                check (room.otdslab[0].draw.base_guid == baseB && room.otdslab[0].draw.otd_guid == segment &&
                           room.otdslab[0].draw.favorite.name == "preserved" && room.otdslab[0].floorInd == 7 &&
                           closeArea (room.otdslab[0].zBottom, 0),
                       "floor opening preserves slab ownership favorite story and elevation");
                check (FloorContour_ExtendToOpening (room, wall, floorOpening) &&
                           sameCoverage (room.otdslab[0].poly, expectedEntrance),
                       "floor opening repeated extension does not grow beyond reveal depth");
            }
        {
            auto room = coreRoom (false);
            auto op = floorOpening;
            op.zBottom = -.2;
            check (FloorContour_ExtendToOpening (room, room.otdwall[0], op) &&
                       sameCoverage (room.otdslab[0].poly, expectedEntrance),
                   "floor opening below zone bottom is included");
            for (int invalid = 0; invalid < 7; ++invalid) {
                room = coreRoom (false);
                op = floorOpening;
                if (invalid == 0)
                    op.zBottom = .1;
                if (invalid == 1)
                    op.base_guid = APINULLGuid;
                if (invalid == 2)
                    op.base_reveal_width = 0;
                if (invalid == 3)
                    op.width = 0;
                if (invalid == 4)
                    op.height = 0;
                if (invalid == 5)
                    op.base_reveal_width = std::numeric_limits<double>::quiet_NaN ();
                if (invalid == 6)
                    op.zBottom = -op.height;
                check (FloorContour_ExtendToOpening (room, room.otdwall[0], op) &&
                           sameCoverage (room.otdslab[0].poly, corePolygon (false)),
                       "floor opening invalid above-zone or closed-at-floor input leaves original intact");
            }
        }
        {
            auto room = coreRoom (true);
            check (FloorContour_ExtendToOpening (room, room.otdwall[0], floorOpening) &&
                       room.otdslab[0].poly.GetContourNum () == 2 && closeArea (room.otdslab[0].poly.CalcArea (), 11.5),
                   "floor opening preserves unrelated hole");
            room = coreRoom (false);
            room.otdslab.Push (room.otdslab[0]);
            const auto distant = openingPolygon ({{10, 0}, {14, 0}, {14, 3}, {10, 3}});
            room.otdslab[0].poly = distant;
            check (FloorContour_ExtendToOpening (room, room.otdwall[0], floorOpening) &&
                       sameCoverage (room.otdslab[0].poly, distant) &&
                       sameCoverage (room.otdslab[2].poly, expectedEntrance) && room.otdslab.GetSize () == 3,
                   "floor opening extends contacting slab rather than first slab");
            room = coreRoom (false);
            room.otdslab.Push (room.otdslab[0]);
            room.otdslab[0].poly = openingPolygon ({{0, 0}, {2, 0}, {2, 3}, {0, 3}});
            room.otdslab[2].poly = openingPolygon ({{2, 0}, {4, 0}, {4, 3}, {2, 3}});
            check (FloorContour_ExtendToOpening (room, room.otdwall[0], floorOpening) &&
                       sameCoverage (room.otdslab[0].poly,
                                     openingPolygon ({{0, 0}, {1.5, 0}, {1.5, -.5}, {2, -.5}, {2, 3}, {0, 3}})) &&
                       sameCoverage (room.otdslab[2].poly,
                                     openingPolygon ({{2, -.5}, {2.5, -.5}, {2.5, 0}, {4, 0}, {4, 3}, {2, 3}})) &&
                       room.otdslab.GetSize () == 3,
                   "floor opening split slabs extend only their own finite spans without new slab");
            room = coreRoom (false);
            room.otdslab[0].zBottom = -1;
            check (FloorContour_ExtendToOpening (room, room.otdwall[0], floorOpening) &&
                       sameCoverage (room.otdslab[0].poly, corePolygon (false)),
                   "floor opening does not extend floor below opening bottom");
        }
        for (const Point2D &dir : {Point2D{0, 1}, Point2D{.6, .8}, Point2D{-.6, -.8}}) {
            auto room = coreRoom (false);
            const auto transform = [&] (const GS::Array<Point2D> &coords) {
                GS::Array<Point2D> rotated;
                for (const auto &p : coords)
                    rotated.Push ({10 + dir.x * p.x - dir.y * p.y, 20 + dir.y * p.x + dir.x * p.y});
                return openingPolygon (rotated);
            };
            room.otdslab[0].poly = transform ({{0, 0}, {4, 0}, {4, 3}, {0, 3}});
            room.otdwall[0].geom.seg.begC = {10, 20};
            room.otdwall[0].geom.seg.endC = {10 + dir.x * 4, 20 + dir.y * 4};
            check (FloorContour_ExtendToOpening (room, room.otdwall[0], floorOpening) &&
                       sameCoverage (
                           room.otdslab[0].poly,
                           transform ({{0, 0}, {1.5, 0}, {1.5, -.5}, {2.5, -.5}, {2.5, 0}, {4, 0}, {4, 3}, {0, 3}})),
                   "floor opening rotated reversed and oblique wall uses outward reveal direction");
        }
        for (const Point2D &dir : {Point2D{1, 0}, Point2D{0, 1}, Point2D{.6, .8}, Point2D{-.6, -.8}}) {
            const auto transform = [&] (const GS::Array<Point2D> &coords) {
                GS::Array<Point2D> rotated;
                for (const auto &p : coords)
                    rotated.Push ({10 + dir.x * p.x - dir.y * p.y, 20 + dir.y * p.x + dir.x * p.y});
                return openingPolygon (rotated);
            };
            auto first = coreRoom (false);
            auto second = coreRoom (false);
            first.otdslab[0].poly = transform ({{0, 0}, {4, 0}, {4, 3}, {0, 3}});
            second.otdslab[0].poly = transform ({{0, -.26}, {0, -3.26}, {4, -3.26}, {4, -.26}});
            auto firstWall = first.otdwall[0];
            auto secondWall = second.otdwall[0];
            firstWall.geom.seg.begC = {10, 20, 0};
            firstWall.geom.seg.endC = {10 + dir.x * 4, 20 + dir.y * 4, 0};
            secondWall.geom.seg.begC = {10 + dir.x * 4 + dir.y * .26, 20 + dir.y * 4 - dir.x * .26, 0};
            secondWall.geom.seg.endC = {10 + dir.y * .26, 20 - dir.x * .26, 0};
            auto firstOpening = floorOpening;
            auto secondOpening = floorOpening;
            firstOpening.base_reveal_width = .12;
            secondOpening.base_reveal_width = .04;
            firstOpening.base_frame_width = secondOpening.base_frame_width = .1;
            const auto firstExpected =
                transform ({{0, 0}, {1.5, 0}, {1.5, -.17}, {2.5, -.17}, {2.5, 0}, {4, 0}, {4, 3}, {0, 3}});
            const auto secondExpected = transform (
                {{0, -.26}, {0, -3.26}, {4, -3.26}, {4, -.26}, {2.5, -.26}, {2.5, -.17}, {1.5, -.17}, {1.5, -.26}});
            check (FloorContour_ExtendToOpening (first, firstWall, firstOpening) &&
                       FloorContour_ExtendToOpening (second, secondWall, secondOpening) &&
                       sameCoverage (first.otdslab[0].poly, firstExpected) &&
                       sameCoverage (second.otdslab[0].poly, secondExpected),
                   "adjacent floors meet at asymmetric frame midpoint without gap or overlap");
            check (FloorContour_ExtendToOpening (first, firstWall, firstOpening) &&
                       FloorContour_ExtendToOpening (second, secondWall, secondOpening) &&
                       sameCoverage (first.otdslab[0].poly, firstExpected) &&
                       sameCoverage (second.otdslab[0].poly, secondExpected) && firstOpening.base_reveal_width == .12 &&
                       secondOpening.base_reveal_width == .04,
                   "frame midpoint repeat preserves floors and independent reveal depths");
        }
        {
            auto room = coreRoom (false);
            auto op = floorOpening;
            op.base_reveal_width = 0;
            op.base_frame_width = .1;
            check (
                FloorContour_ExtendToOpening (room, room.otdwall[0], op) &&
                    sameCoverage (room.otdslab[0].poly,
                                  openingPolygon (
                                      {{0, 0}, {1.5, 0}, {1.5, -.05}, {2.5, -.05}, {2.5, 0}, {4, 0}, {4, 3}, {0, 3}})),
                "flush frame extends floor by half frame even without reveal depth");
        }
        {
            // Окно в уровне пола доходит только до грани коробки; дверь — по-прежнему до её середины.
            auto room = coreRoom (false);
            auto window = floorOpening;
            window.base_reveal_width = .2;
            window.base_frame_width = .1;
            window.is_window = true;
            check (FloorContour_ExtendToOpening (room, room.otdwall[0], window) &&
                       sameCoverage (room.otdslab[0].poly,
                                     openingPolygon (
                                         {{0, 0}, {1.5, 0}, {1.5, -.2}, {2.5, -.2}, {2.5, 0}, {4, 0}, {4, 3}, {0, 3}})),
                   "window at floor level stops at the frame face without half frame");
            room = coreRoom (false);
            auto door = window;
            door.is_window = false;
            check (
                FloorContour_ExtendToOpening (room, room.otdwall[0], door) &&
                    sameCoverage (room.otdslab[0].poly,
                                  openingPolygon (
                                      {{0, 0}, {1.5, 0}, {1.5, -.25}, {2.5, -.25}, {2.5, 0}, {4, 0}, {4, 3}, {0, 3}})),
                "door at floor level keeps reaching the frame midpoint");
            room = coreRoom (false);
            auto raised = window;
            raised.zBottom = .5;
            check (FloorContour_ExtendToOpening (room, room.otdwall[0], raised) &&
                       sameCoverage (room.otdslab[0].poly, corePolygon (false)),
                   "window above floor level leaves the floor untouched");
            room = coreRoom (false);
            auto flush = window;
            flush.base_reveal_width = 0;
            check (FloorContour_ExtendToOpening (room, room.otdwall[0], flush) &&
                       sameCoverage (room.otdslab[0].poly, corePolygon (false)),
                   "flush window at floor level does not pass the wall face");
        }
        auto core = coreRoom (false);
        {
            GS::Array<Point2D> coords = {{0, 0}, {2, 0}, {4, 0}, {4, 3}, {0, 3}};
            GS::Array<PolyArcRec> arcs;
            GS::Array<UIndex> ends = {4};
            core.otdslab[1].poly =
                Geometry::Polygon2D::Create (Geometry::PolyFlags_IsSameDirEdgeLegal,
                                             coords,
                                             arcs,
                                             ends,
                                             Geometry::PolyCreateFlags_IdxRefInContourEndFromZero)[0];
            check (core.otdslab[1].poly.GetVertexNum () == 5 && FloorContours_ExtendToCore (core) &&
                       core.otdslab[1].poly.GetVertexNum () == 4 && closeArea (core.otdslab[1].poly.CalcArea (), 12) &&
                       core.otdslab[1].draw.base_guid == baseB && core.otdslab[1].draw.otd_guid == segment &&
                       core.otdslab[1].floorInd == 7 && core.otdslab[1].draw.favorite.name == "preserved",
                   "polygon cleanup ceiling removes redundant vertex without floor extension or link changes");
            check (FloorContours_ExtendToCore (core) && core.otdslab[1].poly.GetVertexNum () == 4 &&
                       closeArea (core.otdslab[1].poly.CalcArea (), 12),
                   "polygon cleanup ceiling repeated call unchanged");
        }
        core = coreRoom (false);
        check (FloorContours_ExtendToCore (core) && closeArea (core.otdslab[0].poly.CalcArea (), 12.4),
               "SDK finite floor union moves outward");
        check (closeArea (core.otdslab[1].poly.CalcArea (), 12) && core.otdwall[0].geom.seg.begC.x == 0 &&
                   core.otdwall[0].geom.seg.begC.y == 0 && core.otdwall[0].geom.seg.endC.x == 4 &&
                   core.otdwall[0].geom.seg.endC.y == 0 && core.otdwall[0].geom.height == 3,
               "SDK ceiling and wall geometry unchanged");
        check (core.otdslab[0].draw.base_guid == baseB && core.otdslab[0].draw.otd_guid == segment &&
                   core.otdslab[0].floorInd == 7 && core.otdslab[0].draw.favorite.name == "preserved",
               "SDK floor ownership favorite and existing link retained");
        check (FloorContours_ExtendToCore (core) && closeArea (core.otdslab[0].poly.CalcArea (), 12.4),
               "SDK repeated correction is stable");
        core = coreRoom (false);
        core.otdwall[0].geom.seg.begC.x = 1;
        core.otdwall[0].geom.seg.endC.x = 3;
        check (FloorContours_ExtendToCore (core) && closeArea (core.otdslab[0].poly.CalcArea (), 12.2),
               "SDK unmatched finite edge portions retained");
        core = coreRoom (false);
        auto cornerWall = core.otdwall[0];
        cornerWall.geom.seg.begC = {4, 0};
        cornerWall.geom.seg.endC = {4, 3};
        cornerWall.draw.base_guid = segment;
        cornerWall.floor_core_offset = .2;
        core.otdwall.Push (cornerWall);
        check (FloorContours_ExtendToCore (core) && closeArea (core.otdslab[0].poly.CalcArea (), 13.02),
               "SDK unequal adjacent depths preserve exact corner");
        core = coreRoom (true);
        core.otdwall[0].geom.seg.begC = {1, 1};
        core.otdwall[0].geom.seg.endC = {1, 2};
        check (FloorContours_ExtendToCore (core) && closeArea (core.otdslab[0].poly.CalcArea (), 11.1) &&
                   core.otdslab[0].poly.GetContourNum () == 2,
               "SDK hole extends only matched side and remains a hole");
        core = coreRoom (false);
        OtdLinearSegment_SetZBottom (core.otdwall[0].geom, .5);
        check (FloorContours_ExtendToCore (core) && closeArea (core.otdslab[0].poly.CalcArea (), 12),
               "SDK wall above floor excluded");
        core = coreRoom (false);
        core.otdwall[0].floor_core_offset_valid = false;
        check (FloorContours_ExtendToCore (core) && closeArea (core.otdslab[0].poly.CalcArea (), 12),
               "SDK undefined offset unchanged");
        core = coreRoom (false);
        auto coreConflict = core.otdwall[0];
        coreConflict.draw.base_guid = segment;
        core.otdwall.Push (coreConflict);
        check (FloorContours_ExtendToCore (core) && closeArea (core.otdslab[0].poly.CalcArea (), 12),
               "SDK ambiguous base contact unchanged");
        core = coreRoom (false);
        OtdOpening door;
        door.objLoc = 2;
        door.width = 1;
        door.height = 2;
        core.otdwall[0].openings.Push (door);
        check (FloorContours_ExtendToCore (core) && closeArea (core.otdslab[0].poly.CalcArea (), 12.3),
               "SDK opening on floor excludes only its finite span");
        GS::Array<OtdWall> coreBands;
        OtdMaterial coreMaterial;
        coreMaterial.smaterial = "test";
        TypeOtd coreType = Wall_Main;
        check (OtdWall_Delim_One (core.otdwall[0],
                                  coreBands,
                                  1,
                                  0,
                                  coreType,
                                  coreMaterial,
                                  coreMaterial,
                                  coreMaterial,
                                  coreMaterial,
                                  coreMaterial,
                                  coreMaterial,
                                  coreMaterial,
                                  coreMaterial) &&
                   coreBands.GetSize () == 1 && coreBands[0].floor_core_offset_valid &&
                   closeArea (coreBands[0].floor_core_offset, .1),
               "height split carries independent offset");

        // Сечение профильной стены берётся по низу зоны, не по отметке покрытия.
        {
            const auto rectangle = [] (double x0, double y0, double x1, double y1) {
                GS::Array<Point2D> points = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
                return Geometry::Polygon2D::Create (points, 0)[0];
            };
            const auto one = [] (const Geometry::Polygon2D &polygon) {
                Geometry::MultiPolygon2D result;
                result.Push (polygon);
                return result;
            };
            const auto equalCoverage = [] (const Geometry::MultiPolygon2D &a, const Geometry::MultiPolygon2D &b) {
                return Geometry::MultiPolygon2D::Substract (a, b).CalcArea () < 1.e-6 &&
                       Geometry::MultiPolygon2D::Substract (b, a).CalcArea () < 1.e-6;
            };
            API_WallType wall = {};
            wall.type = APIWtyp_Normal;
            wall.begC = {0, 0};
            wall.endC = {4, 0};
            wall.flipped = true;
            wall.offset = 123;
            wall.offsetFromOutside = 456;
            Geometry::MultiPolygon2D profile, exclusion;
            profile.Push (rectangle (-.3, -.5, -.1, .5));
            profile.Push (rectangle (.1, -.5, .2, .5));
            check (ProfileWall_BuildFloorExclusion (profile, wall, 7, 7.2, {}, exclusion),
                   "profile section with nonzero story and origin");
            auto expected = one (rectangle (0, -.3, 4, -.1));
            expected.Push (rectangle (0, .1, 4, .2));
            check (equalCoverage (exclusion, expected),
                   "profile disconnected intervals preserved without double offset");
            wall.flipped = false;
            check (ProfileWall_BuildFloorExclusion (profile, wall, 7, 7.2, {}, exclusion),
                   "profile instance section without second reflection");
            check (equalCoverage (exclusion, expected), "profile unflipped preserves signed instance coordinates");
            wall.flipped = true;
            wall.begC = {2, 3};
            wall.endC = {2, 7};
            check (ProfileWall_BuildFloorExclusion (profile, wall, 7, 7.2, {}, exclusion),
                   "profile rotated and translated section");
            expected = one (rectangle (2.1, 3, 2.3, 7));
            expected.Push (rectangle (1.8, 3, 1.9, 7));
            check (equalCoverage (exclusion, expected), "profile rotation uses finite wall axis");

            // Интервалы memo на низе зоны и внешние грани независимых 3D-сечений четырёх стен102.
            // Полное совпадение с 3D не требуется: внешние грани могут отстоять от профиля на20мм.
            {
                struct NativeProfileSection {
                    API_Coord beg, end;
                    bool flipped;
                    double offset, left, right;
                    double nativeX0, nativeY0, nativeX1, nativeY1;
                };

                const NativeProfileSection sections[] = {
                    {{6.81, 12.15}, {6.81, 8.10002747}, true, 0, -.175, .075, 6.615, 8.10002747, 6.905, 12.15},
                    {{6.81, 8.10002747},
                     {12.15, 8.10002747},
                     false,
                     0,
                     -.075,
                     .175,
                     6.81,
                     8.00502747,
                     12.15,
                     8.29502747},
                    {{9.7, 12.25004886},
                     {9.7, 8.10002747},
                     true,
                     0,
                     -.175,
                     .075,
                     9.505,
                     8.10002747,
                     9.795,
                     12.25004886},
                    {{12, 12}, {0, 12}, false, -.4, -.545, -.15, 0, 12.13, 12, 12.545}};
                Geometry::MultiPolygon2D total;
                for (const auto &section : sections) {
                    API_WallType instance = {};
                    instance.type = APIWtyp_Normal;
                    instance.begC = section.beg;
                    instance.endC = section.end;
                    instance.flipped = section.flipped;
                    instance.offset = section.offset;
                    const auto instanceProfile = one (rectangle (section.left, -.5, section.right, .5));
                    Geometry::MultiPolygon2D actual;
                    check (ProfileWall_BuildFloorExclusion (instanceProfile, instance, -.05, 0, {}, actual),
                           "native profile section builds");
                    const auto nativeEnvelope =
                        one (rectangle (section.nativeX0, section.nativeY0, section.nativeX1, section.nativeY1));
                    check (!actual.IsEmpty () &&
                               Geometry::MultiPolygon2D::Substract (actual, nativeEnvelope).CalcArea () < 1.e-6,
                           "profile section stays inside independently observed native band");
                    total.Append (actual);
                    const auto beforeToggle = actual;
                    instance.flipped = !instance.flipped;
                    check (ProfileWall_BuildFloorExclusion (instanceProfile, instance, -.05, 0, {}, actual) &&
                               equalCoverage (actual, beforeToggle),
                           "unchanged instance profile is not reflected by wall metadata");
                }
                total.Unify ();
                OtdRoom nativeRoom;
                OtdSlab nativeFloor;
                nativeFloor.isValid = true;
                nativeFloor.draw.type = Floor;
                nativeFloor.draw.base_type = API_SlabID;
                nativeFloor.poly =
                    rectangle (6.909999918201156, 8.300027473076815, 9.499999999657394, 12.114400000000007);
                const auto original = one (nativeFloor.poly);
                nativeRoom.otdslab.Push (nativeFloor);
                check (FloorContours_SubtractProfileWalls (nativeRoom, total) && nativeRoom.otdslab.GetSize () == 1,
                       "room102 native contour remains one floor after profile subtraction");
                Geometry::MultiPolygon2D remaining;
                for (const auto &part : nativeRoom.otdslab)
                    remaining.Push (part.poly);
                check (equalCoverage (remaining, original), "room102 profile subtraction preserves full coverage");
            }
            wall.begC = {0, 0};
            wall.endC = {4, 0};
            profile = one (rectangle (-.3, -.5, .2, .5));
            OtdOpening opening;
            opening.objLoc = 2;
            opening.width = 1;
            opening.zBottom = 7.1;
            opening.height = 2;
            check (ProfileWall_BuildFloorExclusion (profile, wall, 7, 7.2, {opening}, exclusion),
                   "profile preserves opening on zone bottom");
            expected = one (rectangle (0, -.3, 1.5, .2));
            expected.Push (rectangle (2.5, -.3, 4, .2));
            check (equalCoverage (exclusion, expected), "profile door passage not subtracted");
            opening.zBottom = 7.3;
            check (ProfileWall_BuildFloorExclusion (profile, wall, 7, 7.2, {opening}, exclusion) &&
                       equalCoverage (exclusion, one (rectangle (0, -.3, 4, .2))),
                   "profile window above cut does not preserve wall strip");
            opening.zBottom = 5.2;
            check (ProfileWall_BuildFloorExclusion (profile, wall, 7, 7.2, {opening}, exclusion) &&
                       equalCoverage (exclusion, one (rectangle (0, -.3, 4, .2))),
                   "profile opening top is not an open passage");
            check (ProfileWall_BuildFloorExclusion (profile, wall, 7, 8, {}, exclusion) && exclusion.IsEmpty (),
                   "profile cut above geometry is empty");
            wall.angle = .1;
            check (!ProfileWall_BuildFloorExclusion (profile, wall, 7, 7.2, {}, exclusion) && exclusion.IsEmpty (),
                   "profile curved wall refused explicitly");
            wall.angle = 0;
            check (!ProfileWall_BuildFloorExclusion (
                       profile, wall, 7, std::numeric_limits<double>::quiet_NaN (), {}, exclusion),
                   "profile invalid elevation refused");

            OtdRoom room;
            OtdSlab floor;
            floor.draw.type = Floor;
            floor.draw.base_guid = baseB;
            floor.draw.favorite.name = "profile-floor";
            floor.draw.otd_guid = baseB;
            floor.floorInd = 7;
            floor.zBottom = 6.8;
            floor.poly = rectangle (0, 0, 4, 3);
            room.otdslab.Push (floor);
            floor.draw.type = Ceil;
            room.otdslab.Push (floor);
            exclusion = one (rectangle (1, -1, 2, 4));
            check (FloorContours_SubtractProfileWalls (room, exclusion) && room.otdslab.GetSize () == 3,
                   "profile subtraction keeps both disconnected floor parts and ceiling");
            expected = one (rectangle (0, 0, 1, 3));
            expected.Push (rectangle (2, 0, 4, 3));
            Geometry::MultiPolygon2D actual;
            for (const auto &part : room.otdslab)
                if (part.draw.type == Floor) {
                    actual.Push (part.poly);
                    check (part.draw.base_guid == baseB && part.draw.favorite.name == "profile-floor" &&
                               part.floorInd == 7 && part.zBottom == 6.8,
                           "profile subtraction preserves floor metadata");
                }
            check (equalCoverage (actual, expected), "profile subtraction exact disconnected coverage");
            check (room.otdslab.GetSize () > 1 && room.otdslab[0].draw.otd_guid == baseB &&
                       room.otdslab[1].draw.otd_guid == APINULLGuid,
                   "profile split reuses existing floor only once");
            check (room.otdslab.GetSize () > 2 && equalCoverage (one (room.otdslab[2].poly), one (floor.poly)),
                   "profile subtraction ceiling unchanged");
            check (FloorContours_SubtractProfileWalls (room, exclusion) && room.otdslab.GetSize () == 3,
                   "profile subtraction repeat is stable");
            room.otdslab.Clear ();
            floor.draw.type = Floor;
            floor.slope_x = .1;
            room.otdslab.Push (floor);
            check (FloorContours_SubtractProfileWalls (room, exclusion) && room.otdslab.GetSize () == 1 &&
                       equalCoverage (one (room.otdslab[0].poly), one (floor.poly)),
                   "profile subtraction leaves sloped floor unchanged");
        }
    }

    void TestRoomProfileSections () {
        using namespace Roombook;
        const auto check = [] (bool ok, const char *name) { DBtest (ok, "profile sections " + GS::UniString (name)); };
        const auto closeEnough = [] (double a, double b) { return std::fabs (a - b) < 1.e-7; };
        const auto rect = [] (double x0, double z0, double x1, double z1) {
            return Geometry::Polygon2D::Create (GS::Array<Point2D>{{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}}, 0);
        };
        const auto component = [&] (double a, double b, double low, double high, int material, short role) {
            ProfileWallComponent c;
            c.polygons = rect (a, low, b, high);
            c.material.inx = SMSTF_TEST_INDEX (material);
            c.material.structype = role;
            return c;
        };
        const auto find = [&] (const ProfileWallSections &s, double x, double low) -> const ProfileWallSection * {
            for (const auto &v : s.vertical)
                if (closeEnough (v.x, x) && closeEnough (v.zBottom, low))
                    return &v;
            return nullptr;
        };
        GS::Array<ProfileWallComponent> layers{component (-.3, -.2, 0, 3, 11, APICWallComp_Finish),
                                               component (-.2, 0, 0, 3, 22, APICWallComp_Core),
                                               component (0, .1, 0, 3, 33, APICWallComp_Finish)};
        ProfileWallSections s;
        check (ProfileWall_BuildSections (layers, 0, 3, s), "three layers accepted");
        check (s.vertical.GetSize () == 2, "only two exterior vertical sides; no seams or horizontal faces");
        const auto *left = find (s, -.3, 0), *right = find (s, .1, 0);
        check (left && !left->positiveSide && left->composition.composite.GetSize () == 2 &&
                   left->composition.composite[0].inx == SMSTF_TEST_INDEX (11) &&
                   left->composition.composite[1].inx == SMSTF_TEST_INDEX (22) &&
                   closeEnough (left->composition.composite[0].fillThick, .1) &&
                   closeEnough (left->composition.composite[1].fillThick, .2),
               "negative side room-to-first-core inclusive exactly once");
        check (right && right->positiveSide && right->composition.composite.GetSize () == 2 &&
                   right->composition.composite[0].inx == SMSTF_TEST_INDEX (33) &&
                   right->composition.composite[1].inx == SMSTF_TEST_INDEX (22) &&
                   closeEnough (right->composition.composite[1].rfromstart, .1),
               "positive side reverse ordering exactly once");
        check (s.floorIntervals.GetSize () == 1 && closeEnough (s.floorIntervals[0].c1.x, -.3) &&
                   closeEnough (s.floorIntervals[0].c2.x, .1),
               "signed full width at exact lower boundary");
        auto noCore = layers;
        for (auto &c : noCore)
            c.material.structype = APICWallComp_Finish;
        check (ProfileWall_BuildSections (noCore, 0, 3, s) && s.vertical.GetSize () == 2 &&
                   s.vertical[0].composition.composite.GetSize () == 3 &&
                   s.vertical[1].composition.composite.GetSize () == 3,
               "no core retains complete contiguous stack");
        auto duplicates = noCore;
        for (auto &c : duplicates)
            c.material.inx = SMSTF_TEST_INDEX (11);
        check (ProfileWall_BuildSections (duplicates, 0, 3, s) && s.vertical[0].composition.composite.GetSize () == 3,
               "duplicate material components not deduplicated");
        auto allCore = layers;
        for (auto &c : allCore)
            c.material.structype = APICWallComp_Core;
        check (ProfileWall_BuildSections (allCore, 0, 3, s) && s.vertical[0].composition.composite.GetSize () == 1 &&
                   s.vertical[1].composition.composite.GetSize () == 1,
               "first exterior core stops immediately");
        GS::Array<ProfileWallComponent> disjoint{component (-.5, -.3, 0, 3, 11, 0),
                                                 component (.2, .4, 0, 3, 22, APICWallComp_Core)};
        check (ProfileWall_BuildSections (disjoint, 0, 3, s) && s.floorIntervals.GetSize () == 2 &&
                   s.vertical.GetSize () == 4,
               "disconnected floor intervals and gap-facing vertical sides retained");
        check (s.floorIntervals.GetSize () == 2 && closeEnough (s.floorIntervals[0].c1.x, -.5) &&
                   closeEnough (s.floorIntervals[0].c2.x, -.3) && closeEnough (s.floorIntervals[1].c1.x, .2) &&
                   closeEnough (s.floorIntervals[1].c2.x, .4),
               "signed disjoint interval coordinates exact");
        for (const auto &v : s.vertical)
            check (v.composition.composite.GetSize () == 1, "composition never jumps gap to remote core");
        GS::Array<ProfileWallComponent> stepped{component (-.3, 0, 0, 1, 11, 0),
                                                component (-.2, 0, 1, 3, 33, 0),
                                                component (0, .2, 0, 3, 22, APICWallComp_Core)};
        check (ProfileWall_BuildSections (stepped, .5, 2, s) && s.vertical.GetSize () == 4,
               "stepped bands split at every vertex height");
        left = find (s, -.3, .5);
        right = find (s, -.2, 1);
        check (left && right && closeEnough (left->height, .5) && closeEnough (right->height, 1) &&
                   left->composition.composite[0].inx == SMSTF_TEST_INDEX (11) &&
                   right->composition.composite[0].inx == SMSTF_TEST_INDEX (33),
               "band-local material and thickness retained");

        ProfileWallComponent slope;
        slope.polygons = Geometry::Polygon2D::Create (GS::Array<Point2D>{{0, 0}, {.2, 0}, {.4, 3}, {0, 3}}, 0);
        slope.material.inx = SMSTF_TEST_INDEX (44);
        check (ProfileWall_BuildSections ({slope}, 0, 3, s) && s.vertical.GetSize () == 1 &&
                   closeEnough (s.vertical[0].x, 0) && closeEnough (s.vertical[0].height, 3) &&
                   closeEnough (s.vertical[0].composition.composite[0].fillThick, .3),
               "vertical contour survives varying depth; band midpoint is not exact depth field");
        check (!s.vertical.IsEmpty () && s.vertical[0].composition.composite[0].fillThick_min < 0,
               "varying depth midpoint is not published as proven minimum");
        check (ProfileWall_BuildSections (layers, 0, 3, s) && s.vertical.GetSize () == 2 &&
                   closeEnough (s.vertical[0].composition.composite[0].fillThick_min, .1),
               "constant straight layer retains proven minimum thickness");
        ProfileWallComponent thinContact;
        thinContact.polygons =
            Geometry::Polygon2D::Create (GS::Array<Point2D>{{-.40000000364900123, .003999998651829317},
                                                            {-.40000000364900123, -5.179214446204838e-9},
                                                            {-.09999999758092148, -5.179214446204838e-9},
                                                            {-.09999999758092148, .003999998651829317},
                                                            {-.14999999484213206, .003999998651829317}},
                                         0);
        thinContact.material.inx = SMSTF_TEST_INDEX (77);
        thinContact.material.structype = APICWallComp_Core;
        check (ProfileWall_BuildSections (
                   {thinContact, component (-.5700000000000088, -.55, -.43, -.42, 88, APICWallComp_Core)},
                   0,
                   .003999998651829317,
                   s) &&
                   s.vertical.GetSize () == 2 && find (s, -.09999999758092148, 0) &&
                   find (s, -.09999999758092148, 0)->composition.composite[0].inx == SMSTF_TEST_INDEX (77),
               "exact raw straight contact survives independent SDK section endpoint drift");
        ProfileWallComponent triangle;
        triangle.polygons = Geometry::Polygon2D::Create (GS::Array<Point2D>{{-.2, 0}, {.2, 0}, {0, 3}}, 0);
        check (ProfileWall_BuildSections ({triangle}, 0, 3, s) && s.vertical.IsEmpty (),
               "no sloping or horizontal output without vertical face");
        const double nan = std::numeric_limits<double>::quiet_NaN ();
        for (int invalid = 0; invalid < 4; ++invalid) {
            s.vertical.Push (ProfileWallSection{});
            s.floorIntervals.Push (Sector{{0, 0}, {1, 0}});
            auto bad = layers;
            double bottom = 0, top = 3;
            if (invalid == 0)
                bad.Clear ();
            if (invalid == 1)
                bad[0].polygons.Clear ();
            if (invalid == 2)
                bottom = nan;
            if (invalid == 3)
                top = 0;

            check (!ProfileWall_BuildSections (bad, bottom, top, s) && s.vertical.IsEmpty () &&
                       s.floorIntervals.IsEmpty (),
                   "malformed empty NaN or inverted input clears all outputs");
        }
        GS::Array<ProfileWallComponent> crossing{component (0, 1, 0, 1, 22, APICWallComp_Core)};
        ProfileWallComponent crossingLayer;
        crossingLayer.polygons =
            Geometry::Polygon2D::Create (GS::Array<Point2D>{{.95, 0}, {1.05, 0}, {2.05, 1}, {1.95, 1}}, 0);
        crossing.Push (crossingLayer);
        check (ProfileWall_BuildSections (crossing, 0, 1, s) && find (s, 1, .05) != nullptr,
               "short exposed vertical edge after crossing is discovered from union contour");
        for (double overlap : {9.e-8, .05}) {
            auto overlapping = layers;
            overlapping[0].polygons = rect (-.3, 0, -.2 + overlap, 3);
            overlapping[2].polygons = rect (-overlap, 0, .1, 3);
            check (ProfileWall_BuildSections (overlapping, 0, 3, s) && s.vertical.GetSize () == 2,
                   "small and large hatch overlaps do not reject or expose internal seams");
            left = find (s, -.3, 0);
            right = find (s, .1, 0);
            check (left && right && left->composition.composite.GetSize () == 2 &&
                       right->composition.composite.GetSize () == 2 &&
                       left->composition.composite[0].inx == SMSTF_TEST_INDEX (11) &&
                       right->composition.composite[0].inx == SMSTF_TEST_INDEX (33) &&
                       left->composition.composite[1].inx == SMSTF_TEST_INDEX (22) &&
                       right->composition.composite[1].inx == SMSTF_TEST_INDEX (22) &&
                       closeEnough (left->composition.composite[0].fillThick, .1 + overlap),
                   "overlaps retain original directed components full thickness and first core");
        }
        GS::Array<ProfileWallComponent> nested{component (-1, 1, 0, 3, 11, APICWallComp_Finish),
                                               component (-.4, .4, 0, 3, 22, APICWallComp_Core),
                                               component (-.2, .2, 0, 3, 33, APICWallComp_Finish)};
        check (ProfileWall_BuildSections (nested, 0, 3, s) && s.vertical.GetSize () == 2 &&
                   s.vertical[0].composition.composite.GetSize () == 2 &&
                   s.vertical[1].composition.composite.GetSize () == 2 &&
                   s.vertical[0].composition.composite[1].inx == SMSTF_TEST_INDEX (22) &&
                   s.vertical[1].composition.composite[1].inx == SMSTF_TEST_INDEX (22),
               "nested core reached in both directions without losing component provenance");
        ProfileWallComponent ledge;
        ledge.polygons = Geometry::Polygon2D::Create (
            GS::Array<Point2D>{{0, 0}, {1, 0}, {1, .1}, {.5, .1}, {.5, .2}, {1, .2}, {1, 3}, {0, 3}}, 0);
        check (ProfileWall_BuildSections ({ledge}, 0, 3, s) && s.vertical.GetSize () == 6 && find (s, .5, .1) &&
                   closeEnough (find (s, .5, .1)->height, .1),
               "stepped vertical planes include short non-midheight ledge");
        check (ProfileWall_BuildSections ({ledge}, .15, 2, s) && s.floorIntervals.GetSize () == 1 &&
                   closeEnough (s.floorIntervals[0].c2.x, .5),
               "floor cut exactly at original zone bottom independently of vertical bands");
        ProfileWallComponent holed;
        holed.polygons = Geometry::Polygon2D::Create (
            GS::Array<Point2D>{{-2, 0}, {2, 0}, {2, 3}, {-2, 3}, {-1, 1}, {-1, 2}, {1, 2}, {1, 1}},
            GS::Array<PolyArcRec>{},
            GS::Array<UIndex>{3, 7},
            Geometry::PolyCreateFlags_IdxRefInContourEndFromZero);
        check (ProfileWall_BuildSections ({holed}, 1.5, 2.5, s) && s.floorIntervals.GetSize () == 2 &&
                   closeEnough (s.floorIntervals[0].c2.x, -1) && closeEnough (s.floorIntervals[1].c1.x, 1) &&
                   find (s, -1, 1.5) && find (s, -1, 1.5)->positiveSide && find (s, 1, 1.5) &&
                   !find (s, 1, 1.5)->positiveSide,
               "hole-facing sides point into void and signed floor intervals never fill hole");
        auto reversed = component (-.3, .1, 0, 3, 77, APICWallComp_Core);
        reversed.polygons = Geometry::Polygon2D::Create (GS::Array<Point2D>{{-.3, 3}, {.1, 3}, {.1, 0}, {-.3, 0}}, 0);
        check (ProfileWall_BuildSections ({reversed}, 0, 3, s) && s.vertical.GetSize () == 2 && find (s, -.3, 0) &&
                   !find (s, -.3, 0)->positiveSide && find (s, .1, 0) && find (s, .1, 0)->positiveSide,
               "reversed input contour preserves outward directions");
        PolyArcRec arc;
        arc.begIndex = 2;
        arc.endIndex = 3;
        arc.arcAngle = .5;
        ProfileWallComponent curved;
        curved.polygons = Geometry::Polygon2D::Create (GS::Array<Point2D>{{0, 0}, {1, 0}, {1, 3}, {0, 3}},
                                                       GS::Array<PolyArcRec>{arc},
                                                       GS::Array<UIndex>{3},
                                                       Geometry::PolyCreateFlags_IdxRefInContourEndFromZero |
                                                           Geometry::PolyCreateFlags_IdxRefInArcFromZero);
        check (ProfileWall_BuildSections ({curved}, 0, 3, s) && s.vertical.GetSize () == 2 && find (s, 0, 0) &&
                   find (s, 1, 0),
               "curved top preserves straight vertical sides of same component");
        auto unrelated = layers;
        unrelated[0].polygons.Append (curved.polygons);
        check (ProfileWall_BuildSections (unrelated, 0, 3, s) && find (s, -.3, 0),
               "arc elsewhere in selected component never rejects unrelated vertical face");
        API_Element e = {};
        SetElemTypeID (e, API_WallID);
        e.header.guid = APIGuidFromString ("00000000-0000-0000-0000-000000000334");
        e.wall.type = APIWtyp_Normal;
        e.wall.modelElemStructureType = API_ProfileStructure;
        e.wall.begC = {0, 0};
        e.wall.endC = {10, 0};
        OtdRoom room;
        room.zBottom = 10.5;
        room.height = 2;
        room.floorInd = 7;
        room.poly.poly = rect (2, .1, 6, 2)[0];
        GS::Array<OtdWall> walls;
        Geometry::MultiPolygon2D floor;
        check (ProfileWall_BuildFinishes (e, 10, room, {}, layers, walls, floor) && walls.GetSize () == 1,
               "finite room-clipped positive side only");
        if (!walls.IsEmpty ()) {
            const auto &w = walls[0];
            check (closeEnough (w.geom.seg.begC.x, 2) && closeEnough (w.geom.seg.endC.x, 6) &&
                       closeEnough (w.geom.seg.begC.y, .1) && closeEnough (w.geom.seg.endC.y, .1),
                   "finite contact endpoints and left-facing orientation");
            check (closeEnough (w.geom.seg.begC.z, 10.5) && closeEnough (w.geom.seg.endC.z, 10.5) &&
                       closeEnough (w.geom.height, 2) && w.geom.floorInd == 7,
                   "wall base plus local height uses absolute world Z and room story");
            check (w.surface_geometry && w.profile_composite.isValid && w.profile_composite.fromGuid == e.header.guid &&
                       w.profile_composite.composite.GetSize () == 2 &&
                       w.profile_composite.composite[0].inx == SMSTF_TEST_INDEX (33) &&
                       closeEnough (w.profile_composite.composite[1].fillThick, .2) && !w.floor_core_offset_valid,
                   "owned full core depth behind room boundary; no floor-core-offset shortcut");
        }
        check (closeEnough (floor.CalcArea (), 4), "floor exclusion uses exact entire signed wall section");
        for (bool flipped : {false, true}) {
            e.wall.flipped = flipped;
            check (ProfileWall_BuildFinishes (e, 10, room, {}, layers, walls, floor) && walls.GetSize () == 1 &&
                       closeEnough (walls[0].geom.seg.begC.y, .1),
                   "flipped flag never reflects signed instance twice");
        }
        room.poly.poly = rect (2, -2, 6, -.3)[0];
        check (ProfileWall_BuildFinishes (e, 10, room, {}, layers, walls, floor) && walls.GetSize () == 1 &&
                   closeEnough (walls[0].geom.seg.begC.x, 6) && closeEnough (walls[0].geom.seg.endC.x, 2) &&
                   walls[0].profile_composite.composite[0].inx == SMSTF_TEST_INDEX (11),
               "negative signed side reverses segment to keep room left");
        e.wall.begC = {3, 4};
        e.wall.endC = {3, 14};
        room.poly.poly = rect (1, 6, 2.9, 10)[0];
        check (ProfileWall_BuildFinishes (e, 10, room, {}, layers, walls, floor) && walls.GetSize () == 1 &&
                   closeEnough (walls[0].geom.seg.begC.x, 2.9) && closeEnough (walls[0].geom.seg.begC.y, 6) &&
                   closeEnough (walls[0].geom.seg.endC.y, 10),
               "rotated translated axis maps signed X to left normal");
        e.wall.begC = {0, 0};
        e.wall.endC = {10, 0};
        room.poly.poly = rect (2, .1, 6, 2)[0];
        OtdOpening opening;
        opening.objLoc = 4;
        opening.width = 2;
        opening.lower = 1;
        opening.height = 1;
        check (ProfileWall_BuildFinishes (e, 10, room, {opening}, layers, walls, floor), "window preparation");
        double area = 0;
        for (const auto &w : walls)
            area += std::hypot (w.geom.seg.endC.x - w.geom.seg.begC.x, w.geom.seg.endC.y - w.geom.seg.begC.y) *
                    w.geom.height;
        check (closeEnough (area, 6) && closeEnough (floor.CalcArea (), 4),
               "window subtracts actual vertical void but leaves floor exclusion intact");
        opening.lower = 0;
        opening.height = 2;
        check (ProfileWall_BuildFinishes (e, 10, room, {opening}, layers, walls, floor),
               "floor-open doorway preparation");
        area = 0;
        for (const auto &w : walls)
            area += std::hypot (w.geom.seg.endC.x - w.geom.seg.begC.x, w.geom.seg.endC.y - w.geom.seg.begC.y) *
                    w.geom.height;
        check (closeEnough (area, 5) && closeEnough (floor.CalcArea (), 3.2),
               "door cuts clipped vertical void and leaves floor passage open");
        {
            // Уступ профиля лежит вне планового контура зоны, но зона проецируется на его грань.
            GS::Array<ProfileWallComponent> ledge{component (.13, .23, 0, 3, 11, APICWallComp_Finish),
                                                  component (.23, .43, 0, 3, 22, APICWallComp_Core)};
            e.wall.begC = {0, 0};
            e.wall.endC = {10, 0};
            e.wall.flipped = false;
            room.poly.poly = rect (2, -2, 6, .1)[0];
            check (ProfileWall_BuildFinishes (e, 10, room, {}, ledge, walls, floor) && walls.GetSize () == 1,
                   "zone-facing ledge outside room polygon still builds on wall-to-zone projection");
            if (walls.GetSize () == 1) {
                const auto &w = walls[0];
                const double ax = std::min (w.geom.seg.begC.x, w.geom.seg.endC.x);
                const double bx = std::max (w.geom.seg.begC.x, w.geom.seg.endC.x);
                check (closeEnough (ax, 2) && closeEnough (bx, 6) && closeEnough (w.geom.seg.begC.y, .13) &&
                           closeEnough (w.geom.seg.endC.y, .13),
                       "ledge interval is wall projection on zone, not full wall length");
                check (w.profile_composite.composite.GetSize () == 2 &&
                           w.profile_composite.composite[0].inx == SMSTF_TEST_INDEX (11) &&
                           closeEnough (w.profile_composite.composite[0].fillThick, .1),
                       "ledge keeps directed composition from its own face");
            }
        }
        for (bool positive : {false, true}) {
            for (double offset : {-0.03, 0.0, 0.03}) {
                // Верхний выступ не должен вытеснять нижнюю грань той же стороны профиля.
                const double lowFace = positive ? .4 : .1;
                const double highFace = positive ? .43 : .07;
                GS::Array<ProfileWallComponent> stepped{
                    component (.1, .4, 0, 1.5, 22, APICWallComp_Core),
                    component (positive ? .1 : .07, positive ? .43 : .4, 1.5, 3, 33, APICWallComp_Core)};
                OtdRoom steppedRoom;
                steppedRoom.zBottom = 10.5;
                steppedRoom.height = 2;
                steppedRoom.floorInd = 7;
                steppedRoom.poly.poly =
                    positive ? rect (2, lowFace + offset, 6, 2)[0] : rect (2, -2, 6, lowFace - offset)[0];
                GS::Array<OtdWall> steppedWalls;
                GS::Array<ProfileWallOwnerSection> steppedOwners;
                Geometry::MultiPolygon2D steppedFloor;
                auto steppedWall = e;
                steppedWall.wall.begC = {0, 0};
                steppedWall.wall.endC = {10, 0};
                steppedWall.wall.flipped = false;
                const bool built = ProfileWall_BuildFinishes (
                    steppedWall, 10, steppedRoom, {}, stepped, steppedWalls, steppedFloor, &steppedOwners);
                check (built && steppedWalls.GetSize () == 2 && steppedOwners.GetSize () == 2,
                       "stepped profile retains lower and upper zone-side faces for +/-30/0 offsets");
                bool lower = false;
                bool upper = false;
                for (const auto &w : steppedWalls) {
                    const bool common = closeEnough (std::min (w.geom.seg.begC.x, w.geom.seg.endC.x), 2) &&
                                        closeEnough (std::max (w.geom.seg.begC.x, w.geom.seg.endC.x), 6) &&
                                        closeEnough (w.geom.height, 1) && w.profile_composite.composite.GetSize () == 1;
                    lower = lower ||
                            (common && closeEnough (w.geom.seg.begC.z, 10.5) &&
                             closeEnough (w.geom.seg.begC.y, lowFace) && closeEnough (w.geom.seg.endC.y, lowFace) &&
                             w.profile_composite.composite[0].inx == SMSTF_TEST_INDEX (22));
                    upper = upper ||
                            (common && closeEnough (w.geom.seg.begC.z, 11.5) &&
                             closeEnough (w.geom.seg.begC.y, highFace) && closeEnough (w.geom.seg.endC.y, highFace) &&
                             w.profile_composite.composite[0].inx == SMSTF_TEST_INDEX (33));
                }
                check (lower && upper, "stepped profile keeps both heights coordinates and own materials");
            }
        }
        {
            // Дальние вершины зоны не удлиняют контакт с её конкретным ребром.
            auto contactWall = e;
            contactWall.header.guid.time_low = 334;
            contactWall.wall.begC = {0, 0};
            contactWall.wall.endC = {10, 0};
            contactWall.wall.flipped = false;
            GS::Array<ProfileWallComponent> stepped{component (.1, .4, 0, 1.5, 22, APICWallComp_Core),
                                                    component (.1, .43, 1.5, 3, 33, APICWallComp_Core)};
            OtdRoom contactRoom;
            contactRoom.zBottom = 10.5;
            contactRoom.height = 2;
            contactRoom.poly.poly = Geometry::Polygon2D::Create (
                GS::Array<Point2D>{{2, .4}, {6, .4}, {6, 1}, {10, 1}, {10, 3}, {0, 3}, {0, 1}, {2, 1}}, 0)[0];
            contactRoom.edges.Push (Sector{{2, .4}, {6, .4}});
            API_WallPart part = {};
            part.guid = contactWall.header.guid;
            part.roomEdge = 1;
            part.tBeg = 0;
            part.tEnd = 0;
            contactRoom.wallPart.Push (part);
            GS::Array<OtdWall> contactWalls;
            GS::Array<ProfileWallOwnerSection> contactOwners;
            Geometry::MultiPolygon2D contactFloor;
            const auto checkContact = [&] (USize count) {
                check (ProfileWall_BuildFinishes (
                           contactWall, 10, contactRoom, {}, stepped, contactWalls, contactFloor, &contactOwners) &&
                           contactWalls.GetSize () == count && contactOwners.GetSize () == count,
                       "profile contact keeps stepped faces and matching raw owners");
                double wallLength = 0;
                double ownerLength = 0;
                for (const auto &w : contactWalls) {
                    const double a = std::min (w.geom.seg.begC.x, w.geom.seg.endC.x);
                    const double b = std::max (w.geom.seg.begC.x, w.geom.seg.endC.x);
                    check (a >= 2 - DistanceTolerance && b <= 6 + DistanceTolerance &&
                               (count == 2 || b <= 3 + DistanceTolerance || a >= 5 - DistanceTolerance),
                           "profile axes stop at associated room edge and retain contact gaps");
                    wallLength += b - a;
                }
                for (const auto &owner : contactOwners)
                    ownerLength += std::fabs (owner.face.c2.x - owner.face.c1.x);
                check (closeEnough (wallLength, count == 2 ? 8 : 4) && closeEnough (ownerLength, wallLength),
                       "profile contact has exact length not whole wall or whole zone projection");
            };
            checkContact (2);
            contactRoom.wallPart[0].tBeg = 2;
            contactRoom.wallPart[0].tEnd = 3;
            part.tBeg = 5;
            part.tEnd = 6;
            contactRoom.wallPart.Push (part);
            checkContact (4);

            // Контакт ограничиваем до проёмов: даже полностью вырезанный участок сохраняет владельца.
            for (bool positive : {false, true}) {
                for (int direction = 0; direction < 4; ++direction) {
                    const double ux = direction == 0 ? 1 : direction == 2 ? -1 : 0;
                    const double uy = direction == 1 ? 1 : direction == 3 ? -1 : 0;
                    const auto world = [&] (double x, double y) -> Point2D {
                        return {20 + ux * x - uy * y, 30 + uy * x + ux * y};
                    };
                    const auto sourceAlong = [&] (double x, double y) { return (x - 20) * ux + (y - 30) * uy; };
                    const auto sourceAcross = [&] (double x, double y) { return -(x - 20) * uy + (y - 30) * ux; };
                    const double lowFace = positive ? .4 : .1;
                    const double highFace = positive ? .43 : .07;
                    auto directedWall = contactWall;
                    const auto begin = world (0, 0), end = world (10, 0);
                    directedWall.wall.begC = {begin.x, begin.y};
                    directedWall.wall.endC = {end.x, end.y};
                    auto directedRoom = contactRoom;
                    GS::Array<Point2D> points;
                    for (const Point2D &p : GS::Array<Point2D>{{2, lowFace},
                                                               {6, lowFace},
                                                               {6, positive ? 1.0 : -1.0},
                                                               {10, positive ? 1.0 : -1.0},
                                                               {10, positive ? 3.0 : -3.0},
                                                               {0, positive ? 3.0 : -3.0},
                                                               {0, positive ? 1.0 : -1.0},
                                                               {2, positive ? 1.0 : -1.0}})
                        points.Push (world (p.x, p.y));
                    directedRoom.poly.poly = Geometry::Polygon2D::Create (points, 0)[0];
                    directedRoom.edges[0] = {world (2, lowFace), world (6, lowFace)};
                    GS::Array<ProfileWallComponent> directedComponents{
                        component (.1, .4, 0, 1.5, 22, APICWallComp_Core),
                        component (positive ? .1 : .07, positive ? .43 : .4, 1.5, 3, 33, APICWallComp_Core)};
                    for (int cut = 0; cut < 3; ++cut) {
                        GS::Array<OtdOpening> sourceOpenings;
                        if (cut != 0) {
                            OtdOpening op;
                            op.objLoc = 2.5;
                            op.width = cut == 1 ? 1 : .5;
                            op.lower = .5;
                            op.height = 2;
                            sourceOpenings.Push (op);
                        }
                        const bool built = ProfileWall_BuildFinishes (directedWall,
                                                                      10,
                                                                      directedRoom,
                                                                      sourceOpenings,
                                                                      directedComponents,
                                                                      contactWalls,
                                                                      contactFloor,
                                                                      &contactOwners);
                        check (built &&
                                   contactWalls.GetSize () == (cut == 0   ? 4
                                                               : cut == 1 ? 2
                                                                          : 6) &&
                                   contactOwners.GetSize () == 4,
                               "finite contacts retain pre-opening owners on both sides and four axis directions");
                        bool ownersValid = contactOwners.GetSize () == 4;
                        bool wallsValid = !contactWalls.IsEmpty ();
                        double ownerLength = 0, finishLength = 0;
                        int lowerOwners = 0, upperOwners = 0, lowerWalls = 0, upperWalls = 0;
                        for (const auto &owner : contactOwners) {
                            const double a = sourceAlong (owner.face.c1.x, owner.face.c1.y);
                            const double b = sourceAlong (owner.face.c2.x, owner.face.c2.y);
                            const double first = std::min (a, b), last = std::max (a, b);
                            const bool lower = closeEnough (owner.zBottom, 10.5);
                            const double face = lower ? lowFace : highFace;
                            ownersValid = ownersValid && owner.baseGuid == directedWall.header.guid &&
                                          ((closeEnough (first, 2) && closeEnough (last, 3)) ||
                                           (closeEnough (first, 5) && closeEnough (last, 6))) &&
                                          closeEnough (sourceAcross (owner.face.c1.x, owner.face.c1.y), face) &&
                                          closeEnough (sourceAcross (owner.face.c2.x, owner.face.c2.y), face) &&
                                          (positive ? b > a : a > b) && closeEnough (owner.height, 1) &&
                                          closeEnough (owner.zBottom, lower ? 10.5 : 11.5) &&
                                          owner.composition.fromGuid == directedWall.header.guid &&
                                          owner.composition.composite.GetSize () == 1 &&
                                          owner.composition.composite[0].inx == SMSTF_TEST_INDEX (lower ? 22 : 33);
                            ownerLength += last - first;
                            (lower ? lowerOwners : upperOwners)++;
                        }
                        for (const auto &w : contactWalls) {
                            const double a = sourceAlong (w.geom.seg.begC.x, w.geom.seg.begC.y);
                            const double b = sourceAlong (w.geom.seg.endC.x, w.geom.seg.endC.y);
                            const double first = std::min (a, b), last = std::max (a, b);
                            const bool lower = closeEnough (w.geom.seg.begC.z, 10.5);
                            const double face = lower ? lowFace : highFace;
                            const bool interval = (closeEnough (first, 5) && closeEnough (last, 6)) ||
                                                  (cut == 0 && closeEnough (first, 2) && closeEnough (last, 3)) ||
                                                  (cut == 2 && ((closeEnough (first, 2) && closeEnough (last, 2.25)) ||
                                                                (closeEnough (first, 2.75) && closeEnough (last, 3))));
                            wallsValid = wallsValid && interval && (positive ? b > a : a > b) &&
                                         closeEnough (sourceAcross (w.geom.seg.begC.x, w.geom.seg.begC.y), face) &&
                                         closeEnough (sourceAcross (w.geom.seg.endC.x, w.geom.seg.endC.y), face) &&
                                         closeEnough (w.geom.height, 1) &&
                                         closeEnough (w.geom.seg.begC.z, lower ? 10.5 : 11.5) &&
                                         w.draw.base_guid == directedWall.header.guid &&
                                         w.draw.base_type == API_WallID &&
                                         w.profile_composite.fromGuid == directedWall.header.guid &&
                                         w.profile_composite.composite.GetSize () == 1 &&
                                         w.profile_composite.composite[0].inx == SMSTF_TEST_INDEX (lower ? 22 : 33) &&
                                         closeEnough (w.base_th, lower ? .3 : 0);
                            finishLength += last - first;
                            (lower ? lowerWalls : upperWalls)++;
                        }
                        check (ownersValid && lowerOwners == 2 && upperOwners == 2 && closeEnough (ownerLength, 4),
                               "raw owners keep finite endpoints heights materials provenance and orientation");
                        const int perHeight = cut == 0 ? 2 : cut == 1 ? 1 : 3;
                        check (wallsValid && lowerWalls == perHeight && upperWalls == perHeight &&
                                   closeEnough (finishLength,
                                                cut == 0   ? 4
                                                : cut == 1 ? 2
                                                           : 3),
                               "opening subtraction preserves finite gaps and cannot restore a full-width cut");
                    }
                }
            }
        }
        for (double offsetA : {-0.03, 0.0, 0.03}) {
            for (double offsetB : {-0.03, 0.0, 0.03}) {
                // Положительное смещение — грань профиля на этом расстоянии вне контура зоны.
                GS::Array<ProfileWallComponent> cornerLayers{component (.1, .2, 0, 3, 11, APICWallComp_Finish),
                                                             component (.2, .4, 0, 3, 22, APICWallComp_Core)};
                const double face = .4;
                auto wallA = e;
                wallA.wall.begC = {0, 0};
                wallA.wall.endC = {10, 0};
                wallA.wall.flipped = false;
                auto wallB = e;
                wallB.wall.begC = {0, 10};
                wallB.wall.endC = {0, 0};
                wallB.wall.flipped = false;
                OtdRoom corner;
                corner.zBottom = 10.5;
                corner.height = 2;
                corner.floorInd = 7;
                corner.poly.poly = rect (face + offsetB, face + offsetA, 6, 6)[0];
                GS::Array<OtdWall> wallsA;
                GS::Array<OtdWall> wallsB;
                Geometry::MultiPolygon2D cornerFloor;
                const bool built =
                    ProfileWall_BuildFinishes (wallA, 10, corner, {}, cornerLayers, wallsA, cornerFloor) &&
                    wallsA.GetSize () == 1 &&
                    ProfileWall_BuildFinishes (wallB, 10, corner, {}, cornerLayers, wallsB, cornerFloor) &&
                    wallsB.GetSize () == 1;
                check (built, "corner junction builds one finish per wall for every +/-30/0 offset");
                if (built) {
                    const auto &wa = wallsA[0];
                    const auto &wb = wallsB[0];
                    const double ax = std::min (wa.geom.seg.begC.x, wa.geom.seg.endC.x);
                    const double bx = std::max (wa.geom.seg.begC.x, wa.geom.seg.endC.x);
                    const double ay = std::min (wb.geom.seg.begC.y, wb.geom.seg.endC.y);
                    const double by = std::max (wb.geom.seg.begC.y, wb.geom.seg.endC.y);
                    check (closeEnough (ax, face + offsetB) && closeEnough (bx, 6) &&
                               closeEnough (wa.geom.seg.begC.y, face) && closeEnough (wa.geom.seg.endC.y, face) &&
                               closeEnough (ay, face + offsetA) && closeEnough (by, 6) &&
                               closeEnough (wb.geom.seg.begC.x, face) && closeEnough (wb.geom.seg.endC.x, face),
                           "corner finishes use each wall projection on shared zone");
                }
            }
        }
        for (int invalid = 0; invalid < 5; ++invalid) {
            walls.Push (OtdWall{});
            floor = rect (0, 0, 1, 1);
            auto bad = e;
            auto badRoom = room;
            auto badOpening = opening;
            if (invalid == 0)
                bad.wall.endC = bad.wall.begC;
            if (invalid == 1)
                bad.wall.angle = .1;
            if (invalid == 2)
                badRoom.height = nan;
            if (invalid == 3)
                badOpening.width = nan;
            if (invalid == 4)
                badRoom.poly.poly.Clear ();
            check (!ProfileWall_BuildFinishes (bad, 10, badRoom, {badOpening}, layers, walls, floor) &&
                       walls.IsEmpty () && floor.IsEmpty (),
                   "builder atomic errors clear prepopulated walls and floor outputs");
        }

        // #334: проверяем конечный пол после расширения И вычитания, не scalar-offset стены.
        {
            using MP = Geometry::MultiPolygon2D;
            const auto same = [&] (const MP &a, const MP &b) {
                return MP::Substract (a, b).CalcArea () < 1.e-7 && MP::Substract (b, a).CalcArea () < 1.e-7;
            };
            for (int axis = 0; axis < 6; ++axis)
                for (bool positive : {false, true}) {
                    const double ux = axis == 4 ? .6 : (axis == 5 ? -.6 : (axis == 0 ? 1 : (axis == 1 ? -1 : 0)));
                    const double uy = axis == 4 ? .8 : (axis == 5 ? -.8 : (axis == 2 ? 1 : (axis == 3 ? -1 : 0)));
                    const auto at = [&] (double t, double x) -> Point2D {
                        return {7 + ux * t - uy * x, 9 + uy * t + ux * x};
                    };
                    const auto worldRect = [&] (double t0, double x0, double t1, double x1) {
                        return Geometry::Polygon2D::Create (
                            GS::Array<Point2D>{at (t0, x0), at (t1, x0), at (t1, x1), at (t0, x1)}, 0);
                    };
                    for (int shape = 0; shape < 9; ++shape)
                        for (double boundaryOffset : {-.03, 0.0, .03}) {
                            ProfileFloorSource src;
                            src.element = e;
                            src.element.header.guid.time_low = 334;
                            src.element.wall.begC = {7, 9};
                            src.element.wall.flipped = axis % 2 != 0;
                            const auto end = at (10, 0);
                            src.element.wall.endC = {end.x, end.y};
                            src.wallBase = 10;
                            src.components = layers;
                            // Точные координаты ядра не равны сумме ширин при наложениях.
                            if (shape == 1) {
                                src.components[0].polygons = rect (-.3, 0, -.15, 3);
                                src.components[2].polygons = rect (-.05, 0, .1, 3);
                            }
                            if (shape == 2) { // Нет ядра: середина полной толщины сечения.
                                src.components[1].material.structype = APICWallComp_Finish;
                            }
                            if (shape == 3) { // Ядро непосредственно на грани: допустимый нулевой заступ.
                                src.components[positive ? 2 : 0].material.structype = APICWallComp_Core;
                            }
                            if (shape == 4) { // Ступень профиля выше низа зоны не меняет плановый заступ.
                                src.components[0].polygons = rect (-.3, 0, -.2, 1);
                                src.components[0].polygons.Append (rect (-.3, 1, -.1, 3));
                                src.components[1].polygons = rect (-.2, 0, 0, 1);
                                src.components[1].polygons.Append (rect (-.1, 1, -.05, 3));
                                src.components[2].polygons = rect (0, 0, .1, 1);
                                src.components[2].polygons.Append (rect (-.05, 1, .1, 3));
                            }
                            if (shape == 5) { // Пустота до ядра: первая отделка доступна, ядро за пустотой нет.
                                src.components[1].polygons = rect (-.15, 0, -.05, 3);
                            }
                            if (shape == 6) { // Наклонный внутренний стык: не midpoint и не min/max по высоте.
                                src.components[0].polygons = Geometry::Polygon2D::Create (
                                    GS::Array<Point2D>{{-.3, 0}, {-.2, 0}, {-.1, 3}, {-.3, 3}}, 0);
                                src.components[1].polygons = Geometry::Polygon2D::Create (
                                    GS::Array<Point2D>{{-.2, 0}, {0, 0}, {-.05, 3}, {-.1, 3}}, 0);
                                src.components[2].polygons = Geometry::Polygon2D::Create (
                                    GS::Array<Point2D>{{0, 0}, {.1, 0}, {.1, 3}, {-.05, 3}}, 0);
                            }
                            if (shape == 7) // Ни ядра, ни Finish: глубина не определена.
                                for (auto &c : src.components)
                                    c.material.structype = 0;
                            if (shape == 8) { // Ядро за пустотой, перед ним только не-Finish.
                                src.components[positive ? 2 : 0].material.structype = 0;
                                src.components[1].polygons = rect (-.15, 0, -.05, 3);
                            }
                            const double face = positive ? .1 : -.3;
                            const double boundary = face + (positive ? boundaryOffset : -boundaryOffset);
                            OtdRoom r;
                            r.zBottom = 10.25;
                            r.height = 2.5;
                            r.poly.poly = worldRect (2, positive ? boundary : -2, 6, positive ? 2 : boundary)[0];
                            API_WallPart part = {};
                            part.guid = src.element.header.guid;
                            part.roomEdge = 1;
                            part.tBeg = 2;
                            part.tEnd = 6;
                            r.wallPart.Push (part);
                            r.edges.Push (Sector{at (2, boundary), at (6, boundary)});
                            r.profileFloorSources.Push (src);
                            GS::Array<OtdWall> beforeWalls;
                            MP ignored;
                            GS::Array<ProfileWallOwnerSection> owners;
                            check (ProfileWall_BuildFinishes (
                                       src.element, src.wallBase, r, {}, src.components, beforeWalls, ignored, &owners),
                                   "floor fixture wall preparation");
                            r.otdwall = beforeWalls;
                            MP expected[2];
                            for (int level = 0; level < 2; ++level) {
                                OtdSlab f;
                                f.draw.type = Floor;
                                f.draw.base_type = API_SlabID;
                                f.draw.base_guid.time_low = 400 + level;
                                f.draw.otd_guid.time_low = 500 + level;
                                f.draw.favorite.name = "floor-depth";
                                f.floorInd = 7;
                                f.zBottom = level == 0 ? 10.5 : 12;
                                f.height = .2; // Верх и низ покрытия намеренно отличаются от низа зоны.
                                f.poly = r.poly.poly;
                                r.otdslab.Push (f);
                                double target = positive ? 0 : -.2;
                                if (shape == 2) // Нет ядра: середина полной толщины сечения, с обеих сторон -.1.
                                    target = -.1;
                                if (shape == 3)
                                    target = face;
                                if (shape == 7) // Ни ядра, ни запрета: середина полной толщины сечения.
                                    target = -.1;
                                if (shape == 8) // Ядро за разрывом остаётся жёсткой границей для середины.
                                    target = positive ? -.05 : -.15;
                                if (shape == 6)
                                    target = positive ? -.25 / 60 : -.2 + .25 / 30;
                                expected[level] = worldRect (2, positive ? target : -2, 6, positive ? 2 : target);
                            }
                            check (FloorContours_ExtendToCore (r),
                                   "existing extension stage before profile correction");
                            check (FloorContours_SubtractProfileWalls (r, {}), "per-floor coupled correction succeeds");
                            check (r.otdslab.GetSize () == 2, "two distinct floor elevations retained");
                            for (int level = 0; level < 2 && level < static_cast<int> (r.otdslab.GetSize ()); ++level) {
                                MP actual;
                                actual.Push (r.otdslab[level].poly);
                                check (same (actual, expected[level]),
                                       "exact signed first reachable core or middle coverage");
                                check (r.otdslab[level].draw.otd_guid.time_low == 500 + level &&
                                           r.otdslab[level].draw.base_guid.time_low == 400 + level &&
                                           r.otdslab[level].draw.favorite.name == "floor-depth" &&
                                           r.otdslab[level].floorInd == 7,
                                       "floor depth preserves GUID and metadata");
                            }
                            check (FloorContours_SubtractProfileWalls (r, {}), "floor correction repeat succeeds");
                            for (int level = 0; level < 2 && level < static_cast<int> (r.otdslab.GetSize ()); ++level) {
                                MP actual;
                                actual.Push (r.otdslab[level].poly);
                                check (same (actual, expected[level]),
                                       "floor correction repeat preserves exact coverage");
                            }
                            check (r.otdwall.GetSize () == beforeWalls.GetSize (),
                                   "floor correction never changes wall inventory");
                            for (UIndex i = 0; i < beforeWalls.GetSize () && i < r.otdwall.GetSize (); ++i)
                                check (r.otdwall[i].geom.seg.begC.x == beforeWalls[i].geom.seg.begC.x &&
                                           r.otdwall[i].geom.seg.begC.y == beforeWalls[i].geom.seg.begC.y &&
                                           r.otdwall[i].geom.seg.endC.x == beforeWalls[i].geom.seg.endC.x &&
                                           r.otdwall[i].geom.seg.endC.y == beforeWalls[i].geom.seg.endC.y,
                                       "accepted wall axes are read-only");
                        }
                }
        }

        {
            using MP = Geometry::MultiPolygon2D;
            const auto same = [&] (const MP &a, const MP &b) {
                return MP::Substract (a, b).CalcArea () < 1.e-7 && MP::Substract (b, a).CalcArea () < 1.e-7;
            };
            ProfileFloorSource src;
            src.element = e;
            src.element.header.guid.time_low = 334;
            src.element.wall.begC = {0, 0};
            src.element.wall.endC = {10, 0};
            src.wallBase = 10;
            src.components = layers;
            const auto fixture = [&] () {
                OtdRoom r;
                r.zBottom = 10.25;
                r.height = 2.5;
                r.poly.poly = rect (2, .1, 6, 2)[0];
                API_WallPart part = {};
                part.guid = src.element.header.guid;
                part.roomEdge = 1;
                part.tBeg = 2;
                part.tEnd = 6;
                r.wallPart.Push (part);
                r.edges.Push (Sector{{2, .1}, {6, .1}});
                r.profileFloorSources.Push (src);
                OtdSlab f;
                f.draw.type = Floor;
                f.draw.base_type = API_SlabID;
                f.draw.base_guid.time_low = 400;
                f.draw.otd_guid.time_low = 500;
                f.draw.favorite.name = "floor-depth";
                f.floorInd = 7;
                f.zBottom = 10.5;
                f.height = .8;
                f.poly = r.poly.poly;
                r.otdslab.Push (f);
                return r;
            };
            for (int kind = 0; kind < 20; ++kind) {
                auto r = fixture ();
                MP expected = rect (2, 0, 6, 2);
                if (kind == 0) { // Только два конечных контакта, не их оболочка.
                    r.edges[0] = {{2, .1}, {3, .1}};
                    r.edges.Push (Sector{{5, .1}, {6, .1}});
                    auto part = r.wallPart[0];
                    part.roomEdge = 2;
                    r.wallPart.Push (part);
                    expected = rect (2, .1, 6, 2);
                    expected.Append (rect (2, 0, 3, .1));
                    expected.Append (rect (5, 0, 6, .1));
                    expected.Unify ();
                }
                if (kind == 1 || kind == 2 || kind == 3 || kind == 8) {
                    OtdOpening op;
                    op.objLoc = 4;
                    op.width = kind == 3 ? 10 : 2;
                    op.lower = kind == 1 || kind == 8 ? 1 : 0;
                    if (kind == 8)
                        r.otdslab[0].zBottom = 11.5;
                    op.height = 2;
                    r.profileFloorSources[0].openings.Push (op);
                    if (kind == 2 || kind == 3 || kind == 8) {
                        // Уже применённое отдельным F1 расширение не должно быть вырезано заново.
                        MP input;
                        input.Push (r.otdslab[0].poly);
                        input.Append (rect (kind == 3 ? 2 : 3, -.3, kind == 3 ? 6 : 5, .1));
                        input.Unify ();
                        r.otdslab[0].poly = input[0];
                        expected = rect (2, 0, 6, 2);
                        expected.Append (rect (kind == 3 ? 2 : 3, -.3, kind == 3 ? 6 : 5, .1));
                        expected.Unify ();
                    }
                    if (kind == 3) {
                        GS::Array<OtdWall> donors;
                        GS::Array<ProfileWallOwnerSection> raw;
                        MP oldMask;
                        check (ProfileWall_BuildFinishes (
                                   src.element, src.wallBase, r, {op}, src.components, donors, oldMask, &raw) &&
                                   !raw.IsEmpty (),
                               "full-width floor opening retains raw source without floor-level donors");
                        bool floorDonor = false;
                        for (const auto &w : donors)
                            floorDonor =
                                floorDonor || (w.geom.seg.begC.z <= 10.5 && w.geom.seg.begC.z + w.geom.height > 10.5);
                        check (!floorDonor, "full opening has no surviving donor at actual floor plane");
                    }
                }
                if (kind == 4) { // Исключение другой стены нельзя отменять первой разрешённой полосой.
                    auto neighbor = src;
                    neighbor.element.header.guid.time_low = 999;
                    neighbor.components = {component (.02, .06, 0, 3, 99, APICWallComp_Core)};
                    r.profileFloorSources.Push (neighbor); // Не связан с ребром, значит только препятствие.
                    expected = MP::Substract (expected, rect (0, .02, 10, .06));
                }
                if (kind == 5) { // Реальная дырка в полу не заполняется.
                    MP p = MP::Substract (rect (2, .1, 6, 2), rect (3, .6, 4, 1.2));
                    r.otdslab[0].poly = p[0];
                    expected = MP::Substract (expected, rect (3, .6, 4, 1.2));
                }
                if (kind == 6) { // Нет подтверждённого конечного контакта: ничего не угадываем.
                    r.wallPart.Clear ();
                    expected = rect (2, .1, 6, 2);
                }
                if (kind == 7) { // Уже существующий пол заходит до середины ядра: вычитание всё ещё обязательно.
                    r.otdslab[0].poly = rect (2, -.1, 6, 2)[0];
                }
                if (kind == 9) { // Внутренний контур уже расширенного пола лежит прямо под отделочным слоем.
                    const auto hole = rect (3, .02, 4, .08);
                    r.otdslab[0].poly = MP::Substract (rect (2, -.1, 6, 2), hole)[0];
                    expected = MP::Substract (expected, hole);
                }
                if (kind == 10 || kind == 11) { // Та же U-зона до и после поворота и переноса.
                    const double angle = kind == 10 ? 0 : .37;
                    const double ux = std::cos (angle), uy = std::sin (angle);
                    const auto at = [&] (double t, double x) -> Point2D {
                        return {(kind == 10 ? 0 : 31) + ux * t - uy * x, (kind == 10 ? 0 : -17) + uy * t + ux * x};
                    };
                    const auto worldRect = [&] (double t0, double x0, double t1, double x1) {
                        return Geometry::Polygon2D::Create (
                            GS::Array<Point2D>{at (t0, x0), at (t1, x0), at (t1, x1), at (t0, x1)}, 0);
                    };
                    const auto contour = Geometry::Polygon2D::Create (GS::Array<Point2D>{at (2, .1),
                                                                                         at (10, .1),
                                                                                         at (10, -.3),
                                                                                         at (2, -.3),
                                                                                         at (2, -2),
                                                                                         at (12, -2),
                                                                                         at (12, 2),
                                                                                         at (2, 2)},
                                                                      0);
                    r.poly.poly = contour[0];
                    r.otdslab[0].poly = contour[0];
                    r.wallPart[0].tEnd = 10;
                    r.edges[0] = {at (2, .1), at (10, .1)};
                    auto part = r.wallPart[0];
                    part.roomEdge = 2;
                    r.wallPart.Push (part);
                    r.edges.Push (Sector{at (10, -.3), at (2, -.3)});
                    auto &prepared = r.profileFloorSources[0];
                    const auto beg = at (0, 0), end = at (10, 0);
                    prepared.element.wall.begC = {beg.x, beg.y};
                    prepared.element.wall.endC = {end.x, end.y};
                    expected = contour;
                    expected.Append (worldRect (2, 0, 10, .1));
                    expected.Append (worldRect (2, -.3, 10, -.2));
                    expected.Unify ();
                    GS::Array<OtdWall> donors;
                    GS::Array<ProfileWallOwnerSection> raw;
                    MP oldMask;
                    check (
                        ProfileWall_BuildFinishes (
                            prepared.element, prepared.wallBase, r, {}, prepared.components, donors, oldMask, &raw) &&
                            donors.GetSize () == 2 && raw.GetSize () == 2,
                        "U-zone retains both profile wall sides before floor correction");
                }
                if (kind == 12) { // Нижний выступ ядра перекрывает отделку только ниже низа зоны.
                    r.poly.poly = rect (2, -.1144, 6, 2)[0];
                    r.edges[0] = {{2, -.1144}, {6, -.1144}};
                    r.zBottom = 10.05;
                    auto &f = r.otdslab[0];
                    f.zBottom = 10;
                    f.height = .3;
                    f.poly = r.poly.poly;
                    r.profileFloorSources[0].components = {component (-.4, -.1, -.000001, .004, 1, APICWallComp_Core),
                                                           component (-.4, -.15, .004, 3, 2, APICWallComp_Core),
                                                           component (-.15, -.13, .005, 3, 3, APICWallComp_Finish)};
                    expected = rect (2, -.15, 6, 2);
                }
                if (kind >= 13 && kind < 16) {
                    // Запрет у поверхности, на ядре и за ядром; за первое ядро пол не проходит.
                    const UIndex stopped = static_cast<UIndex> (15 - kind);
                    r.profileFloorSources[0].components[stopped].floor_layer_onoff = false;
                    const double targets[] = {.1, 0, 0};
                    expected = rect (2, targets[kind - 13], 6, 2);
                }
                if (kind >= 16) {
                    const bool negative = kind != 18;
                    auto &components = r.profileFloorSources[0].components;
                    components[negative ? 2 : 0].floor_layer_onoff = false;
                    if (kind == 17)
                        components[0].floor_layer_onoff = false;
                    if (kind == 18 || kind == 19)
                        components[negative ? 0 : 2].material.structype = APICWallComp_Core;
                    if (negative) {
                        r.poly.poly = rect (2, -2, 6, -.3)[0];
                        r.otdslab[0].poly = r.poly.poly;
                        r.edges[0] = {{6, -.3}, {2, -.3}};
                        expected = rect (2, -2, 6, kind == 16 ? -.2 : -.3);
                    } else {
                        expected = rect (2, .1, 6, 2);
                    }
                }
                check (FloorContours_ExtendToCore (r), "existing extension before finite/opening/neighbor correction");
                check (FloorContours_SubtractProfileWalls (r, {}), "finite/opening/neighbor floor correction succeeds");
                MP actual;
                int reused = 0;
                for (const auto &f : r.otdslab) {
                    actual.Push (f.poly);
                    reused += f.draw.otd_guid.time_low == 500 ? 1 : 0;
                    check (f.draw.base_guid.time_low == 400 && f.draw.favorite.name == "floor-depth" && f.floorInd == 7,
                           "split floor preserves base, Favorite and story");
                }
                check (same (actual, expected),
                       "finite contacts openings neighbor obstruction and holes exact coverage");
                check (reused == 1, "one old GUID is reused once even when neighbor splits floor");
                if (kind == 4 && r.otdslab.GetSize () == 2) {
                    // Повторное чтение может дать GUID нижнему из раздельных компонентов.
                    for (auto &f : r.otdslab)
                        f.draw.otd_guid = f.poly.GetBoundBox ().yMax < .03 ? src.element.header.guid : APINULLGuid;
                    for (auto &f : r.otdslab)
                        if (f.draw.otd_guid != APINULLGuid)
                            f.draw.otd_guid.time_low = 500;
                }
                const auto firstCount = r.otdslab.GetSize ();
                check (FloorContours_SubtractProfileWalls (r, {}), "finite/opening/neighbor repeat succeeds");
                int repeatReused = 0;
                for (const auto &f : r.otdslab)
                    repeatReused += f.draw.otd_guid.time_low == 500 ? 1 : 0;
                check (repeatReused == 1 && r.otdslab.GetSize () == firstCount,
                       "repeat split preserves one existing GUID and part count");
                actual.Clear ();
                for (const auto &f : r.otdslab)
                    actual.Push (f.poly);
                check (same (actual, expected), "finite/opening/neighbor repeat coverage");
            }
            for (int excluded = 0; excluded < 4; ++excluded) {
                auto r = fixture ();
                if (excluded == 0)
                    r.otdslab[0].draw.type = Ceil;
                if (excluded == 1)
                    r.otdslab[0].draw.base_type = API_MeshID;
                if (excluded == 2)
                    r.otdslab[0].slope_x = .1;
                if (excluded == 3)
                    r.otdslab[0].slope_y = -.1;
                const auto before = r.otdslab[0];
                check (FloorContours_SubtractProfileWalls (r, rect (2, 0, 6, 1)), "excluded floor correction succeeds");
                MP actual;
                if (!r.otdslab.IsEmpty ())
                    actual.Push (r.otdslab[0].poly);
                MP original;
                original.Push (before.poly);
                check (r.otdslab.GetSize () == 1 && same (actual, original) &&
                           r.otdslab[0].draw.otd_guid == before.draw.otd_guid,
                       "Ceil Mesh slope-x slope-y remain unchanged");
            }
            auto ordinary = fixture ();
            ordinary.profileFloorSources.Clear ();
            check (FloorContours_SubtractProfileWalls (ordinary, {}) && ordinary.otdslab.GetSize () == 1 &&
                       closeEnough (ordinary.otdslab[0].poly.CalcArea (), 7.6),
                   "ordinary no-profile floor route unchanged");
            auto fallback = fixture ();
            const auto obstruction = rect (3, -1, 4, 3);
            check (FloorContours_SubtractProfileWalls (fallback, obstruction), "legacy full exclusion is retained");
            MP actual;
            for (const auto &f : fallback.otdslab)
                actual.Push (f.poly);
            check (same (actual, MP::Substract (rect (2, 0, 6, 2), obstruction)),
                   "profile exemption cannot erase legacy or unsupported wall obstruction");
        }
    }

    void TestRoomProfileOpeningOwners () {
        using namespace Roombook;
        const auto check = [] (bool ok, const char *name) { DBtest (ok, "profile owners " + GS::UniString (name)); };
        API_Guid base = {};
        base.time_low = 334;
        API_Guid openingGuid = {};
        openingGuid.time_low = 335;
        OtdWall owner;
        owner.draw.base_guid = base;
        owner.geom.seg.begC = {0, 0, 0};
        owner.geom.seg.endC = {4, 0, 0};
        owner.geom.height = 3;
        owner.base_th = .43;
        owner.base_flipped = true;
        OtdOpening opening;
        opening.base_guid = openingGuid;
        opening.objLoc = 2;
        opening.width = 4;
        opening.zBottom = 0;
        opening.height = 2;
        opening.reveal_from_sill = true;
        opening.base_reveal_width = .12;
        opening.base_frame_width = .08;
        owner.openings.Push (opening);
        ProfileWallOwnerSection low;
        low.baseGuid = base;
        low.face = {{0, 0}, {4, 0}};
        low.zBottom = 0;
        low.height = 1;
        low.composition.isValid = true;
        low.composition.fromGuid = base;
        low.composition.composite_type = API_ProfileStructure;
        ParamValueComposite layer;
        layer.inx = SMSTF_TEST_INDEX (11);
        layer.fillThick = .02;
        layer.structype = APICWallComp_Finish;
        low.composition.composite.Push (layer);
        auto high = low;
        high.zBottom = 1;
        high.height = 2;
        high.composition.composite[0].inx = SMSTF_TEST_INDEX (22);
        GS::Array<OtdWall> bands;
        check (ProfileWall_BuildOwnerBands (owner, {high, low}, bands), "height-varying full-width owner accepted");
        check (bands.GetSize () == 2, "two material bands");
        if (bands.GetSize () == 2) {
            check (bands[0].profile_composite.composite[0].inx == SMSTF_TEST_INDEX (11) &&
                       bands[1].profile_composite.composite[0].inx == SMSTF_TEST_INDEX (22),
                   "height-local material order independent of input");
            check (bands[0].profile_owner_band && bands[1].profile_owner_band,
                   "material bands are reveal work, not independent opening owners");
            for (const auto &band : bands) {
                check (band.geom.seg.begC.x == 0 && band.geom.seg.endC.x == 4 && band.geom.height == 3 &&
                           band.base_th == .43 && band.base_flipped && !band.surface_geometry,
                       "original geometry and thickness retained");
                check (band.openings.GetSize () == 1 && band.openings[0].base_guid == openingGuid &&
                           band.openings[0].objLoc == 2 && band.openings[0].width == 4 &&
                           band.openings[0].height == 2 && band.openings[0].reveal_from_sill &&
                           band.openings[0].base_reveal_width == .12 && band.openings[0].base_frame_width == .08,
                       "opening metadata retained without clipping");
            }
        }
        auto opposite = low;
        opposite.face = {{4, 0}, {0, 0}};
        opposite.composition.composite[0].inx = SMSTF_TEST_INDEX (99);
        check (ProfileWall_BuildOwnerBands (owner, {opposite, high, low}, bands) && bands.GetSize () == 2 &&
                   bands[0].profile_composite.composite[0].inx == SMSTF_TEST_INDEX (11),
               "opposite side never supplies composition");
        auto wrongPlane = low;
        wrongPlane.face = {{0, .1}, {4, .1}};
        check (!ProfileWall_BuildOwnerBands (owner, {wrongPlane, high}, bands) && bands.IsEmpty (),
               "parallel stepped plane cannot fill missing band");
        auto shortLow = low;
        shortLow.face.c2.x = 1;
        check (!ProfileWall_BuildOwnerBands (owner, {shortLow, high}, bands) && bands.IsEmpty (),
               "finite longitudinal gap rejected atomically");
        auto remainder = low;
        remainder.face.c1.x = 1;
        check (ProfileWall_BuildOwnerBands (owner, {shortLow, remainder, high}, bands) && bands.GetSize () == 2,
               "adjacent equivalent intervals cover owner");
        remainder.composition.composite[0].inx = SMSTF_TEST_INDEX (33);
        check (!ProfileWall_BuildOwnerBands (owner, {shortLow, remainder, high}, bands) && bands.IsEmpty (),
               "different compositions across opening width are explicit unsupported");
        check (ProfileWall_BuildOwnerBands (owner, {low, high}, bands), "fresh repeat succeeds");
        GS::Array<OtdWall> repeated;
        check (ProfileWall_BuildOwnerBands (owner, {high, low}, repeated) && repeated.GetSize () == bands.GetSize () &&
                   repeated[0].profile_composite.composite[0].inx == bands[0].profile_composite.composite[0].inx &&
                   repeated[1].profile_composite.composite[0].inx == bands[1].profile_composite.composite[0].inx,
               "repeat preserves ordered materials not only count");
        check (owner.openings.GetSize () == 1 && !owner.profile_composite.isValid && owner.base_composite.IsEmpty (),
               "original owner immutable");
    }

    void TestRoomProfileMaterialRequests () {
        using namespace Roombook;
        const auto check = [] (bool ok, const char *name) { DBtest (ok, "profile requests " + GS::UniString (name)); };
        auto &cache = PROPERTYCACHE ();
        const ParamDictValue saved = cache.property;
        const bool savedFull = cache.isPropertyDefinitionRead_full;
        const bool savedOK = cache.isPropertyDefinition_OK;
        const GS::OnExit restore ([&] () {
            cache.property = saved;
            cache.isPropertyDefinitionRead_full = savedFull;
            cache.isPropertyDefinition_OK = savedOK;
        });
        cache.property.Clear ();
        cache.isPropertyDefinitionRead_full = true;
        cache.isPropertyDefinition_OK = true;
        const auto flag = [&] (const char *name, const char *description) {
            ParamValue value;
            value.rawName = name;
            value.definition.description = description;
            value.fromPropertyDefinition = true;
            cache.property.Put (value.rawName, value);
        };
        flag ("{@property:profile_enabled}", "some_stuff_element_onoff");
        flag ("{@property:profile_hasfinish}", "some_stuff_element_has_finish");
        const GS::UniString floorPropertyName = "{@property:custom-group/allow-floor}";
        ParamValue floorProperty;
        floorProperty.rawName = floorPropertyName;
        floorProperty.definition.description = "some_stuff_layer_floor_onoff";
        floorProperty.definition.collectionType = API_PropertySingleCollectionType;
        floorProperty.definition.valueType = API_PropertyBooleanValueType;
        floorProperty.fromPropertyDefinition = true;
        cache.property.Put (floorPropertyName, floorProperty);
        const API_Guid direct = APIGuidFromString ("00000000-0000-0000-0000-000000000334");
        const API_Guid ordinary = APIGuidFromString ("00000000-0000-0000-0000-000000000335");
        const API_Guid firstRoom = APIGuidFromString ("00000000-0000-0000-0000-000000000336");
        const API_Guid secondRoom = APIGuidFromString ("00000000-0000-0000-0000-000000000337");
        for (int scenario = 0; scenario < 4; ++scenario) {
            RoomProcessingContext context;
            ReadParamsForRoomBook readParams;
            context.guidselementToRead.Put (API_WallID, GS::Array<API_Guid>{direct, ordinary});
            context.guidselementToRead.Put (API_ColumnID, GS::Array<API_Guid>{secondRoom});
            OtdRoom room;
            RoomSurfaceSource source;
            source.baseType = API_WallID;
            source.baseGuid = direct;
            room.surfaceCandidates.sources.Push (source);
            // В том числе успешно подготовленный профиль без вертикальных контактов.
            if (scenario != 2)
                room.directProfileWalls.Put (direct, true);
            context.roomsinfo.Put (firstRoom, room);
            if (scenario == 1) {
                room.directProfileWalls.Clear ();
                context.roomsinfo.Put (secondRoom, room);
            }
            if (scenario == 3) {
                ParamValue other;
                other.rawName = "{@material:independent_request}";
                other.fromMaterial = true;
                ParamDictValue existing;
                existing.Put (other.rawName, other);
                context.paramToRead.Put (direct, existing);
            }
            RoomProcessingContext_ReadElementParameters (context, readParams);
            const auto *params = context.paramToRead.GetPtr (direct);
            check (params != nullptr, "direct GUID retains element parameter dictionary");
            if (params == nullptr)
                continue;
            const bool localOnly = scenario == 0 || scenario == 3;
            check (params->ContainsKey (context.param_composite.rawName) != localOnly,
                   "only exclusively prepared profiles omit global layers request");
            check (params->ContainsKey ("{@flag:rawname_element_onoff}") &&
                       params->ContainsKey ("{@property:profile_enabled}") &&
                       params->ContainsKey ("{@flag:rawname_hasfin_elem}") &&
                       params->ContainsKey ("{@property:profile_hasfinish}"),
                   "both element flags and their referenced properties survive");
            check (context.paramToRead.Get (ordinary).ContainsKey (context.param_composite.rawName) &&
                       context.paramToRead.Get (secondRoom).ContainsKey (context.param_composite.rawName),
                   "ordinary walls and columns retain global material requests");
            check (context.paramDict_favorite.ContainsKey (context.param_composite.rawName) &&
                       !context.param_composite.val.uniStringValue.IsEmpty (),
                   "favorite dictionary and local template retain full base request");
            const auto &ordinaryParams = context.paramToRead.Get (ordinary);
            const auto *floorRequest = ordinaryParams.GetPtr (floorPropertyName);
            const auto *floorFlag = ordinaryParams.GetPtr ("{@flag:rawname_floor_layer_onoff}");
            check (floorRequest != nullptr && floorRequest->fromAttribDefinition &&
                       !floorRequest->fromPropertyDefinition && !floorRequest->isValid && floorFlag != nullptr &&
                       floorFlag->val.uniStringValue == floorPropertyName,
                   "353 arbitrary property group uses typed building-material read request");
            check (params->ContainsKey ("{@flag:rawname_floor_layer_onoff}") != localOnly,
                   "353 direct profile keeps independent floor property reader");
            if (scenario == 3)
                check (params->ContainsKey ("{@material:independent_request}"),
                       "independent preexisting material consumer is not erased");
        }
        for (int invalid = 0; invalid < 2; ++invalid) {
            floorProperty.definition.valueType =
                invalid == 0 ? API_PropertyStringValueType : API_PropertyBooleanValueType;
            floorProperty.definition.collectionType =
                invalid == 0 ? API_PropertySingleCollectionType : API_PropertyListCollectionType;
            cache.property.Put (floorPropertyName, floorProperty);
            RoomProcessingContext context;
            ReadParamsForRoomBook readParams;
            context.guidselementToRead.Put (API_WallID, GS::Array<API_Guid>{ordinary});
            RoomProcessingContext_ReadElementParameters (context, readParams);
            check (!context.paramToRead.Get (ordinary).ContainsKey ("{@flag:rawname_floor_layer_onoff}"),
                   "353 wrong value type or list property does not enable floor override");
        }
    }

    void TestFinalFinishMaterial () {
        using namespace Roombook;
        const GS::UniString names[] = {"Zone paint", "Zone paint@smstf wall", "fin_ignore", IGNORENAME, ""};
        const auto index = [] (short value) {
        #ifdef ServerMainVers_2700
            return ACAPI_CreateAttributeIndex (value);
        #else
            return value;
        #endif
        };
        for (int disabledLayer = -1; disabledLayer < 2; ++disabledLayer) {
            for (bool flipped : {false, true}) {
                ParamComposite input;
                for (int i = 0; i < 2; ++i) {
                    ParamValueComposite layer;
                    layer.inx = index (15 + i);
                    layer.structype = APICWallComp_Finish;
                    layer.fillThick = 0.02;
                    layer.pos = "Original position";
                    layer.length = 123;
                    layer.val =
                        GS::UniString ("l[1:Physical layer]f[smstf wall]") + (i == disabledLayer ? "h[0]" : "h[1]");
                    input.composite.Push (layer);
                }
                GS::Array<ParamValueComposite> output;
                GS::UniString favorite;
                Param_SetComposite (input, flipped, output, favorite, true);
                DBtest (output.GetSize () == 2, "375 parser keeps both physical layers");
                UInt32 disabledCount = 0;
                for (const auto &layer : output) {
                    if (layer.structype == -1)
                        ++disabledCount;
                    DBtest (layer.val == "Physical layer" && layer.pos == "Original position" && layer.length == 123 &&
                                layer.fillThick == 0.02,
                            "375 parser preserves physical description without reading a surface");
                }
                DBtest (disabledCount == (disabledLayer < 0 ? 0U : 1U),
                        "375 parser carries a finish prohibition from either selected layer");
            }
        }
        for (int state = 0; state < 5; ++state) {
            for (bool baseDisabled : {false, true}) {
                for (int route = 0; route < 7; ++route) {
                    for (const GS::UniString &name : names) {
                        for (int repeat = 0; repeat < 2; ++repeat) {
                            const bool hasLayers = state == 1 || state == 2 || state == 4;
                            const bool disabled = state == 2 || state == 4;
                            ParamValueComposite base;
                            base.inx = index (21);
                            base.structype = baseDisabled ? -1 : APICWallComp_Finish;
                            base.val = "Base layer";
                            base.pos = "Base surface";
                            base.length = 55;
                            base.fillThick = 0.1;
                            MatarialToFavorite favorite;
                            favorite.is_composite_read = true;
                            if (hasLayers) {
                                ParamValueComposite layer;
                                layer.inx = index (15);
                                layer.structype = state == 4 ? -1 : APICWallComp_Finish;
                                layer.val = "Favorite layer";
                                layer.fillThick = 0.02;
                                favorite.composite.Push (layer);
                                layer.inx = index (16);
                                layer.structype = state == 2 ? -1 : APICWallComp_Finish;
                                layer.val = "Last favorite layer";
                                layer.pos = "Favorite surface";
                                layer.length = 77;
                                favorite.composite.Push (layer);
                            }
                            MatarialToFavoriteDict favorites;
                            if (state != 0) {
                                const auto add = [&] (const GS::UniString &key, API_ElemTypeID type) {
                                    favorite.name = key;
                                    favorite.type = type;
                                    favorites.Add (key, favorite);
                                };
                                add (favorite_wall, API_WallID);
                                add (favorite_reveal_side, API_WallID);
                                add (favorite_reveal_up, API_BeamID);
                                add (favorite_floor, API_SlabID);
                                add (favorite_ceil, API_SlabID);
                            }
                            OtdRoom room;
                            if (route < 3) {
                                OtdWall wall;
                                wall.base_composite.Push (base);
                                wall.draw.type = route == 0 ? Wall_Main : Reveal_Main;
                                wall.draw.draw_type = route == 2 ? API_BeamID : API_WallID;
                                OtdMaterial settings[8];
                                for (int i = 0; i < 8; ++i) {
                                    settings[i].material = 33;
                                    settings[i].smaterial = name;
                                    settings[i].rawname = GS::UniString::Printf ("raw%d", i);
                                }
                                OtdWall_SetMaterialByType (wall,
                                                           settings[0],
                                                           settings[1],
                                                           settings[2],
                                                           settings[3],
                                                           settings[4],
                                                           settings[5],
                                                           settings[6],
                                                           settings[7]);
                                DBtest (wall.base_composite.GetSize () == 1,
                                        "375 zone finish deferred until favorite selection");
                                room.otdwall.Push (wall);
                            } else {
                                OtdSlab slab;
                                slab.base_composite.Push (base);
                                slab.draw.type = route == 4 || route == 6 ? Ceil : Floor;
                                slab.draw.base_type = route >= 5 ? API_MeshID : API_SlabID;
                                slab.draw.draw_type = API_SlabID;
                                slab.surface_geometry = true;
                                slab.draw.material.material = 33;
                                slab.draw.material.smaterial = name;
                                room.otdslab.Push (slab);
                            }
                            OtdMaterials_ProcessForTest (room, favorites);
                            const auto &layers =
                                route < 3 ? room.otdwall[0].base_composite : room.otdslab[0].base_composite;
                            const auto &material =
                                route < 3 ? room.otdwall[0].draw.material : room.otdslab[0].draw.material;
                            const bool finishDisabled = disabled || baseDisabled;
                            const short expectedIndex = finishDisabled ? 0 : 33;
                            const GS::UniString expectedName = finishDisabled ? EMPTYSTRING : name;
                            const bool ignored = finishDisabled || expectedName.Contains ("fin_ignore") ||
                                                 expectedName.Contains (IGNORENAME);
                            const GS::UniString expectedRow =
                                expectedName == "Zone paint@smstf wall" ? GS::UniString ("Zone paint") : expectedName;
                            DBtest (material.material == expectedIndex && material.smaterial == expectedName,
                                    "375 final writer surface follows base and favorite policy");
                            UInt32 finishRows = 0, zoneRows = 0, baseRows = 0, favoriteRows = 0, surfaceRows = 0;
                            for (const auto &layer : layers) {
                                if (layer.inx == index (33) || layer.inx == index (55) || layer.inx == index (77))
                                    ++surfaceRows;
                                if (!ignored && layer.structype == -1 && layer.inx == index (expectedIndex) &&
                                    layer.val == expectedRow)
                                    ++finishRows;
                                if (layer.val == "Zone paint")
                                    ++zoneRows;
                                if (layer.inx == index (21)) {
                                    ++baseRows;
                                    DBtest (layer.val == base.val && layer.fillThick == base.fillThick,
                                            "375 original base layer unchanged");
                                }
                                if (layer.inx == index (15) || layer.inx == index (16))
                                    ++favoriteRows;
                            }
                            DBtest (finishRows == (ignored ? 0U : 1U), "375 final quantity finish exactly once");
                            DBtest (surfaceRows == (ignored ? 0U : 1U),
                                    "375 forbidden finish cannot be replaced with a building-material surface");
                            DBtest (zoneRows == (!ignored && expectedRow == "Zone paint" ? 1U : 0U),
                                    "375 suppressed zone paint absent from quantity rows");
                            DBtest (baseRows == 1, "375 base layer retained");
                            DBtest (favoriteRows == (hasLayers && (route < 3 || route >= 5) ? 2U : 0U),
                                    "375 existing favorite layer inclusion preserved");
                            for (const auto &entry : favorites) {
        #ifdef ServerMainVers_2800
                                const auto &cached = entry.value;
        #else
                                const auto &cached = *entry.value;
        #endif
                                DBtest (cached.composite.GetSize () == (hasLayers ? 2U : 0U),
                                        "375 cached favorite composition not extended");
                            }
                        }
                    }
                }
            }
        }
    }

    void TestRoomProfileMaterialRoles () {
        using namespace Roombook;
        auto &cache = PROPERTYCACHE ();
        const ParamDictValue saved = cache.property;
        const bool savedFull = cache.isPropertyDefinitionRead_full;
        const bool savedOK = cache.isPropertyDefinition_OK;
        const GS::OnExit restore ([&] () {
            cache.property = saved;
            cache.isPropertyDefinitionRead_full = savedFull;
            cache.isPropertyDefinition_OK = savedOK;
        });
        cache.property.Clear ();
        cache.isPropertyDefinitionRead_full = true;
        cache.isPropertyDefinition_OK = true;
        ParamComposite raw;
        raw.isValid = true;
        raw.composite_type = API_ProfileStructure;
        const short roles[] = {APICWallComp_Finish, 0, APICWallComp_Core, APICWallComp_Finish};
        const Int32 labels[] = {LayerFinishStringID, LayerOtherStringID, LayerCoreStringID, LayerFinishStringID};
        for (UIndex i = 0; i < 4; ++i) {
            ParamValueComposite layer;
            layer.structype = roles[i];
            layer.num = i;
            layer.val = "raw";
            raw.composite.Push (layer);
        }
        ParamValue request;
        request.rawName = "{@material:layers}";
        request.val.uniStringValue = "{@material:structype}{@property:nosyncname}";
        ParamComposite resolved;
        const bool ok = ProfileWall_ResolveLocalMaterialForTest (raw, request, resolved);
        DBtest (ok, "profile roles resolve without material properties");
        DBtest (ok && resolved.composite.GetSize () == 4, "profile roles retain repeated material layers");
        if (ok && resolved.composite.GetSize () == 4) {
            for (UIndex i = 0; i < 4; ++i) {
                const GS::UniString expected =
                    RSGetIndString (ID_ADDON_STRINGS + isEng (), labels[i], ACAPI_GetOwnResModule ());
                DBtest (!expected.IsEmpty () && resolved.composite[i].val == expected,
                        "profile role follows section layer, not material index");
                DBtest (raw.composite[i].val == "raw" && raw.composite[i].structype == roles[i],
                        "profile role resolution preserves raw layers");
            }
        }
        request.val.uniStringValue = "literal{@property:nosyncname}";
        DBtest (ProfileWall_ResolveLocalMaterialForTest (raw, request, resolved) &&
                    resolved.composite[0].val == "literal",
                "profile literal remains independent of role request");
    }

} // namespace TestFunc

    #endif
#endif
