#include "../Network/MatchRules.h"
#include "../Modern/DiagnosticPolicy.h"
#include "SinglePlayer.h"
#include "CampaignMissionPaths.h"
#include "CataclysmShips.h"
#include "CataclysmCampaign.h"
#include "../Modern/CataclysmScriptBridge.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "AIPlayer.h"
#include "AIResourceMan.h"
#include "AIShip.h"
#include "AITrack.h"
#include "AIVar.h"
#include "Alliance.h"
#include "Animatic.h"
#include "Attributes.h"
//#include "bink.h"
#include "Collision.h"
#include "CommandDefs.h"
#include "CommandWrap.h"
#include "Damage.h"
#include "DDDFrigate.h"
#include "Dock.h"
#include "FEFlow.h"
#include "FastMath.h"
#include "File.h"
#include "font.h"
#include "GravWellGenerator.h"
#include "Globals.h"
#include "HorseRace.h"
#include "ModernMissionBackdrop.h"
#include "RemasteredBackdrop.h"
#include "HS.h"
#include "InfoOverlay.h"
#include "LaunchMgr.h"
#include "LevelLoad.h"
#include "LinkedList.h"
#include "mainrgn.h"
#include "Memory.h"
#include "Mothership.h"
#include "mouse.h"
#include "NIS.h"
#include "Objectives.h"
#include "ObjTypes.h"
#include "Options.h"
#include "Physics.h"
#include "Ping.h"
#include "Randy.h"
#include "ResearchGUI.h"
#include "ResearchShip.h"
#include "SaveGame.h"
#include "Select.h"
#include "Sensors.h"
#include "SoundEvent.h"
#include "SoundEventDefs.h"
#include "StatScript.h"
#include "StringSupport.h"
#include "TaskBar.h"
#include "TradeMgr.h"
#include "Tutor.h"
#include "Tweak.h"
#include "Universe.h"
#include "UnivUpdate.h"
#include "utility.h"

#include "Mission01.h"
#include "Mission02.h"
#include "Mission03.h"
#include "Mission04.h"
#include "Mission05.h"
#include "Mission05_OEM.h"
#include "Mission06.h"
#include "Mission07.h"
#include "Mission08.h"
#include "Mission09.h"
#include "Mission10.h"
#include "Mission11.h"
#include "Mission12.h"
#include "Mission13.h"
#include "Mission14.h"
#include "Mission15.h"
#include "Mission16.h"
#include "Tutorial1.h"

#ifdef _MSC_VER
    #define strcasecmp _stricmp
#else
    #include <strings.h>
#endif


#define ShipCanMakeHyperspace(ship) (ShipCanHyperspace(ship) && ((ship)->specialFlags & SPECIAL_SinglePlayerWithinHyperSpaceRange))
#define WARP_FILENAME "Warp.script"

//stores the current mission filename
char CurrentLevelName[256] = "";

udword singlePlayerCurrentMissionIndex = 0;

static bool32 spMapEditorBoot = FALSE;
static MissionEnum spMapEditorMission = MISSION_ENUM_NOT_INITIALISED;

void spMapEditorBootConfigure(bool32 enabled, MissionEnum mission)
{
    spMapEditorBoot = enabled ? TRUE : FALSE;
    spMapEditorMission = enabled ? mission : MISSION_ENUM_NOT_INITIALISED;
}

bool32 spMapEditorBootActive(void)
{
    return spMapEditorBoot;
}

MissionEnum missionSequence[] = {
#if defined(HW_GAME_HOMEWORLD)
    MISSION_1_KHARAK_SYSTEM,                // *REQUIRED* - creates initial fleet
    MISSION_2_OUTSKIRTS_OF_KHARAK_SYSTEM,
    MISSION_3_RETURN_TO_KHARAK,
    MISSION_4_GREAT_WASTELANDS_TRADERS,
    MISSION_5_GREAT_WASTELANDS_REVENGE,
    MISSION_6_DIAMOND_SHOALS,
    MISSION_7_THE_GARDENS_OF_KADESH,
    MISSION_8_THE_CATHEDRAL_OF_KADESH,
    MISSION_9_SEA_OF_LOST_SOULS,
    MISSION_10_SUPER_NOVA_STATION,
    MISSION_11_TENHAUSER_GATE,
    MISSION_12_GALACTIC_CORE,
    MISSION_13_THE_KAROS_GRAVEYARD,
    MISSION_14_BRIDGE_OF_SIGHS,
    MISSION_15_CHAPEL_PERILOUS,
    MISSION_16_HIIGARA,
#elif defined(HW_GAME_RAIDER_RETREAT)
    MISSION_1_KHARAK_SYSTEM,
    MISSION_2_OUTSKIRTS_OF_KHARAK_SYSTEM,
    MISSION_3_RETURN_TO_KHARAK,
    MISSION_4_GREAT_WASTELANDS_TRADERS,
    MISSION_5B_TURANIC_RAIDER_PLANETOID,
#elif defined(HW_GAME_DEMO)
    MISSION_1_KHARAK_SYSTEM,
    MISSION_2_OUTSKIRTS_OF_KHARAK_SYSTEM,
#endif
};

#define NUMBER_MISSIONS_IN_SEQUENCE   (sizeof(missionSequence) / sizeof(MissionEnum))

// you'd think you could change that 19 to <= 16 but the NIS stuff overloads this
// in an array declaration that includes end markers and so is larger than 16
#define NUMBER_SINGLEPLAYER_MISSIONS  20

#define NUMBER_SINGLEPLAYER_NIS       12

// state of kas debug overlays
#if SP_DEBUGLEVEL2
extern sdword mrKASDebugDrawStates;
extern sdword mrKASDebugDrawTimers;
extern sdword mrKASDebugDrawVars;
extern sdword mrKASDebugDrawVolumes;
extern sdword mrKASSkipFactor;
#endif

extern fonthandle selGroupFont0;

bool32 hyperspaceAtEndOfSinglePlayerNIS = FALSE;
bool32 hyperspaceOverride               = FALSE;
bool32 singlePlayerGameLoadNewLevelFlag = FALSE;
bool32 singlePlayerHyperspacingInto     = FALSE;
bool32 spHoldHyperspaceWindow           = FALSE;
bool32 spBinkPlay                       = FALSE;
bool32 triggerNIS                       = FALSE;
bool32 spCollectResourcesAtEndOfMission = FALSE;

real32 spFleetModifier = 0.0f;
real32 spFleetStr      = 0.0f;

real32 BaseFleetStrengthForLevel    [NUMBER_SINGLEPLAYER_MISSIONS+1];
real32 AdvancedFleetStrengthForLevel[NUMBER_SINGLEPLAYER_MISSIONS+1];

sdword SINGLEPLAYER_DEBUGLEVEL  =   0;
sdword SINGLEPLAYER_STARTINGRUS = 200;
sdword warpLevel                =   0;


fibfileheader *spHyperspaceRollCallHandle = NULL;
regionhandle   spHyperspaceRollCallScreen = NULL;

char spMissionsDir [SP_MISSION_PATH_CAPACITY] = "";
char spMissionsFile[SP_MISSION_PATH_CAPACITY] = "";

SinglePlayerGameInfo singlePlayerGameInfo;

bool32 HYPERSPACE_MOTHERSHIP_ALWAYS_ARRIVES_FIRST = TRUE;

real32 HS_CLIPT_NEG_FINISH                      =      0.9f;
real32 HS_CLIPT_NEG_SCALAR                      =      0.33f;
real32 HS_CLIPT_NEG_THRESH                      =     -0.4f;
real32 HS_CLIPT_POS_SCALAR                      =      0.5f;
real32 HS_CLIPT_POS_START                       =      1.0f;
real32 HS_CLIPT_POS_THRESH                      =      0.5f;
real32 HYPERSPACEGATE_HEALTH                    =  20000.0f;
real32 HYPERSPACEGATE_HEIGHT                    =   1000.0f;
real32 HYPERSPACEGATE_WAYPOINTDIST              =    800.0f;
real32 HYPERSPACEGATE_WIDTH                     =   1000.0f;
real32 HYPERSPACE_ACCELERATE_TIME               =      3.0f;
real32 HYPERSPACE_ACCELERATION                  =   1000.0f;
real32 HYPERSPACE_BASE_ARRIVETIME               =      2.0f;
real32 HYPERSPACE_BASE_MOTHERSHIPARRIVETIME     =      1.0f;
real32 HYPERSPACE_BASE_WAITTIME                 =      3.0f;
real32 HYPERSPACE_DECELERATE_DIST               =      0.0f;
real32 HYPERSPACE_DECELERATE_INITIAL_VEL        =      0.0f; 
real32 HYPERSPACE_DECELERATE_TIME               =      3.0f;
real32 HYPERSPACE_DECELERATION                  =  10000.0f;
real32 HYPERSPACE_FARCLIPPLANE                  = 100000.0f;
real32 HYPERSPACE_FARCLIPPLANESQR               =      0.0f;
real32 HYPERSPACE_FUNNEL_WIDTH                  =   5000.0f;
real32 HYPERSPACE_FUNNEL_WIDTH_TO_BACK_FACTOR   =      0.5f;
real32 HYPERSPACE_HEADINGACCURACY               =      0.98f;
real32 HYPERSPACE_MAXWAITTIME_DISTANCE          =      1.0f;
real32 HYPERSPACE_MINWAITTIME_DISTANCE          =     -1.0f;
real32 HYPERSPACE_RANDOM_WAITTIME               =      0.2f;
real32 HYPERSPACE_RANGE                         = (3000.0f * 3000.0f);
real32 HYPERSPACE_SLICE_RATE                    =      0.075f;
real32 HYPERSPACE_TRAVELDIST_PER_RU_SPENT       =  10000.0f;
real32 HYPERSPACE_WAITTIME_PER_DISTANCE         =      0.0005f;
real32 HYPERSPACE_WAIT_FOR_MOTHERSHIPFOCUS_TIME =      5.0f;
real32 HYPERSPACE_WHIPTOWARDSDIST               =      0.0f;
real32 HYPERSPACE_WHIP_VELOCITY                 =  50000.0f;
real32 HYPERSPACE_WHITEOUTTIME                  =      0.2f;
real32 SINGLEPLAYER_BOBBIGGESTRADIUS_LEVEL6     =  40000.0f;
real32 SINGLEPLAYER_MISSION14_SPHERE_OVERRIDE   =  50000.0f;
real32 SUBMESSAGE_SAFETY_TIMEOUT                =     15.0f;
real32 spHyperspaceDelay                        =      0.0f;


static sdword WarpToLevelEnabled(void);
static udword convertMissionToSequenceIndex(MissionEnum mission);

static MissionEnum spGetAdjacentMission(sbyte direction);

static void singlePlayerKasMissionStart(MissionEnum missionnum);
static void singlePlayerNISNamesGet(char **nisname, char **scriptname, bool32 *centreMothership, sdword nisNumber);
static void singlePlayerStartNis(char *nis, char *script, bool32 centre, hvector *positionAndAngle);

static void spAbortHyperspaceCB(char *string, featom *atom);
static void spGoNowHyperspaceCB(char *string, featom *atom);

static void spShipsDockedDrawCB   (featom *atom, regionhandle region);
static void spShipsRemainingDrawCB(featom *atom, regionhandle region);

static void SetBaseFleetStrCB       (char *directory, char *field, void *dataToFillIn);
static void SetOnMissionCompleteInfo(char *directory, char *field, void *dataToFillIn);
static void SetWarpFleetCB          (char *directory, char *field, void *dataToFillIn);
static void WarpFleetStrengthCB     (char *directory, char *field, void *dataToFillIn);
static void WarpFleetRUStrengthCB   (char *directory, char *field, void *dataToFillIn);
static void WarpPreLoadCB           (char *directory, char *field, void *dataToFillIn);

static void FindShipsOfShipTypeOfPlayer(GrowSelection *growselect,ShipType shiptype,Player *player);

scriptEntry SinglePlayerTweaks[] =
{
    makeEntry( HS_CLIPT_NEG_FINISH,                         scriptSetReal32CB    ),
    makeEntry( HS_CLIPT_NEG_SCALAR,                         scriptSetReal32CB    ),
    makeEntry( HS_CLIPT_NEG_THRESH,                         scriptSetReal32CB    ),
    makeEntry( HS_CLIPT_POS_SCALAR,                         scriptSetReal32CB    ),
    makeEntry( HS_CLIPT_POS_START,                          scriptSetReal32CB    ),
    makeEntry( HS_CLIPT_POS_THRESH,                         scriptSetReal32CB    ),
    makeEntry( HYPERSPACEGATE_HEALTH,                       scriptSetReal32CB    ),
    makeEntry( HYPERSPACEGATE_HEIGHT,                       scriptSetReal32CB    ),
    makeEntry( HYPERSPACEGATE_WAYPOINTDIST,                 scriptSetReal32CB    ),
    makeEntry( HYPERSPACEGATE_WIDTH ,                       scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_ACCELERATE_TIME,                  scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_ACCELERATION,                     scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_BASE_ARRIVETIME,                  scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_BASE_MOTHERSHIPARRIVETIME,        scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_BASE_WAITTIME,                    scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_DECELERATE_TIME,                  scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_DECELERATION,                     scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_FARCLIPPLANE,                     scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_HEADINGACCURACY,                  scriptSetCosAngCB    ),
    makeEntry( HYPERSPACE_MAXWAITTIME_DISTANCE,             scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_MINWAITTIME_DISTANCE,             scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_MOTHERSHIP_ALWAYS_ARRIVES_FIRST,  scriptSetBool        ),
    makeEntry( HYPERSPACE_RANDOM_WAITTIME,                  scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_RANGE,                            scriptSetReal32SqrCB ),
    makeEntry( HYPERSPACE_SLICE_RATE,                       scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_TRAVELDIST_PER_RU_SPENT,          scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_WAITTIME_PER_DISTANCE,            scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_WAIT_FOR_MOTHERSHIPFOCUS_TIME,    scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_WHIP_VELOCITY,                    scriptSetReal32CB    ),
    makeEntry( HYPERSPACE_WHITEOUTTIME,                     scriptSetReal32CB    ),
    makeEntry( SINGLEPLAYER_BOBBIGGESTRADIUS_LEVEL6,        scriptSetReal32CB    ),
    makeEntry( SINGLEPLAYER_DEBUGLEVEL,                     scriptSetSdwordCB    ),
    makeEntry( SINGLEPLAYER_MISSION14_SPHERE_OVERRIDE,      scriptSetReal32CB    ),
    makeEntry( SINGLEPLAYER_STARTINGRUS,                    scriptSetSdwordCB    ),
    makeEntry( SUBMESSAGE_SAFETY_TIMEOUT,                   scriptSetReal32CB    ),

    { "BaseFleetStrengthForLevel", SetBaseFleetStrCB, NULL },
    
    END_SCRIPT_ENTRY
};

scriptEntry WarpScriptTable[] =
{
    { "WarpStartRU", scriptSetSdwordCB, &universe.players[0].resourceUnits },
    { "WarpFleet",   SetWarpFleetCB,    NULL                               },
    
    END_SCRIPT_ENTRY
};

scriptEntry WarpCalcFleetStrengthTable[] =
{
    { "WarpStartRU", WarpFleetRUStrengthCB, NULL },
    { "WarpFleet",   WarpFleetStrengthCB,   NULL },
    
    END_SCRIPT_ENTRY
};

scriptEntry WarpPreLoadTable[] =
{
    { "WarpFleet", WarpPreLoadCB, NULL },
    
    END_SCRIPT_ENTRY
};

scriptEntry SinglePlayerScriptTable[] =
{
    { "onMissionComplete",     SetOnMissionCompleteInfo, &singlePlayerGameInfo                   },
    { "onMissionLoad",         scriptSetSdwordCB,        &singlePlayerGameInfo.onLoadPlayNIS     },
    { "MissionStartEnemyRUs",  scriptSetSdwordCB,        &universe.players[1].resourceUnits      },
    { "MissionStartEnemyRace", scriptSetShipRaceCB,      &universe.players[1].race               },
    { "Asteroid0sCanMove",     scriptSetBool,            &singlePlayerGameInfo.asteroid0sCanMove },
    
    END_SCRIPT_ENTRY
};

fecallback spHyperspaceCallback[] =
{
    { spAbortHyperspaceCB, "AbortHyperspace" },
    { spGoNowHyperspaceCB, "GoNowHyperspace" },
    
    { NULL,                NULL              },
};

fedrawcallback spHyperspaceDrawCallback[] =
{
    { spShipsRemainingDrawCB, "ShipsRemainingDraw" },
    { spShipsDockedDrawCB,    "ShipsDockedDraw"    },
    
    { NULL,                   NULL                 },
};


udword convertMissionToSequenceIndex(MissionEnum mission)
{
    udword index = 0;
    /* Cataclysm has its own campaign identity; it is not an extra HW1 level. */
    if (hwIsCataclysmMission(mission)) return (udword)(hwCataclysmMissionNumber(mission) - 1);
    
    for (index = 0; index < NUMBER_MISSIONS_IN_SEQUENCE; index++)
    {
        if (mission == missionSequence[index])
        {
            return index;
        }
    }
    
    // getting here is seriously bad and I don't see how to recover from it
    // other than to lie about the index which will probably crash things anyway
    // so let's die at the point of failure not somewhere else down the line
    dbgFatalf(DBG_Loc, "unknown MissionEnum enum: %u", mission);
    
    return 0;  // this will never be called but keeps the compiler quiet
}

void spResetMissionSequenceToBeginning(void)
{
    singlePlayerCurrentMissionIndex = 0;
    
    spSetCurrentMission(missionSequence[singlePlayerCurrentMissionIndex]);
}

void spSetCurrentMission(MissionEnum mission)
{
    singlePlayerGameInfo.currentMission = mission;
    
    singlePlayerCurrentMissionIndex
        = convertMissionToSequenceIndex(mission);
}

MissionEnum spGetPreviousMission(void)
{
    return spGetAdjacentMission(-1);
}

MissionEnum spGetCurrentMission(void)
{
    return singlePlayerGameInfo.currentMission;
}

bool32 spMission6SkipAvailable(void)
{
    return gameIsRunning && singlePlayerGame &&
        spGetCurrentMission() == MISSION_6_DIAMOND_SHOALS &&
        singlePlayerGameInfo.hyperspaceState == NO_HYPERSPACE &&
        !aivarValueGet(aivarFind("M06AsteroidSkipUsed")) &&
        !aivarValueGet(aivarFind("PlayerHasClearedField"));
}

bool32 spSkipMission6Asteroids(void)
{
    Node *node;
    AIVar *used, *cleared;
    sdword removed = 0;
    if (!spMission6SkipAvailable() || nisIsRunning || universePause) return FALSE;
    used = aivarFind("M06AsteroidSkipUsed");
    if (!used) used = aivarCreate("M06AsteroidSkipUsed");
    aivarValueSet(used, TRUE); /* Saved KAS state prevents repeated RU grants. */

    for (node = universe.ResourceVolumeList.head; node; node = node->next)
    {
        ResourceVolume *volume = (ResourceVolume *)listGetStructOfNode(node);
        if (volume->resourceObjType == OBJ_AsteroidType) volume->number = 0;
    }
    for (node = universe.ResourceList.head; node; node = node->next)
    {
        Resource *resource = (Resource *)listGetStructOfNode(node);
        if (resource->objtype != OBJ_AsteroidType) continue;
        /* Normal deferred deletion cleans selections, harvest orders and
           targets. Zero value prevents BreakAsteroidUp creating new fragments,
           including asteroids already queued for deletion this frame. */
        resource->resourcevalue = 0;
        if (!bitTest(resource->flags, SOF_Dead))
        {
            AddResourceToDeleteResourceList(resource);
            ++removed;
        }
    }
    /* Asteroid0 decoration lives outside ResourceList; "entirely" includes
       those tiny rocks too. The same deletion routine handles its minor list. */
    for (node = universe.MinorSpaceObjList.head; node; node = node->next)
    {
        Resource *resource = (Resource *)listGetStructOfNode(node);
        if (resource->objtype != OBJ_AsteroidType) continue;
        resource->resourcevalue = 0;
        if (!bitTest(resource->flags, SOF_Dead))
        {
            AddResourceToDeleteResourceList(resource);
            ++removed;
        }
    }
    universe.players[0].resourceUnits += 5000; /* Exact grant, no harvest multiplier. */
    cleared = aivarFind("PlayerHasClearedField");
    if (!cleared) cleared = aivarCreate("PlayerHasClearedField");
    aivarValueSet(cleared, TRUE);
    /* Mission06 WATCH sees the same completion flag as its asteroid timer.
       It owns the cleared-field speech, Bentusi NIS/trade and hyperspace
       unlock. Never force mission completion or create a second trader team. */
    HW_DIAG_FPRINTF(stderr, "[Mission6Skip] Queued %d asteroids for removal, granted 5000 RU; normal Bentusi sequence enabled.\n", removed);
    return TRUE;
}

MissionEnum spGetNextMission(void)
{
    return spGetAdjacentMission(+1);
}

MissionEnum spGetAdjacentMission(sbyte direction)
{
    if (hwIsCataclysmMission(spGetCurrentMission()))
        return hwCataclysmAdjacentMission(spGetCurrentMission(), direction);
    sdword adjacentMissionIndex
        = convertMissionToSequenceIndex(spGetCurrentMission())
        + (direction < 0 ? -1 : +1);
    
    if (adjacentMissionIndex < 0
    ||  adjacentMissionIndex >= NUMBER_MISSIONS_IN_SEQUENCE)
    {
        return MISSION_ENUM_NOT_INITIALISED;
    }
    
    return missionSequence[adjacentMissionIndex];
}


void GetMissionsDirAndFile(MissionEnum mission)
{
#ifdef HW_GAME_RAIDER_RETREAT
    const int raiderRetreat = 1;
#else
    const int raiderRetreat = 0;
#endif
    if (!hwCampaignMissionPaths(mission, raiderRetreat,
        spMissionsDir, sizeof(spMissionsDir), spMissionsFile, sizeof(spMissionsFile)))
    {
        dbgFatalf(DBG_Loc,"Campaign mission path exceeds its buffer");
    }
}

bool32 GetPointOfName(hvector *point,char *name)
{
    hvector *vectptr = kasVectorPtr(name);

    if (vectptr != NULL)
    {
        *point = *vectptr;
        return TRUE;
    }
    else
    {
        point->x = 0.0f;   point->y = 0.0f;   point->z = 0.0f;   point->w = 0.0f;
        return FALSE;
    }
}

bool32 GetStartPointPlayer(hvector *startpoint)
{
    return GetPointOfName(startpoint,"StartPointPlayer");
}

void SetBaseFleetStrCB(char *directory,char *field,void *dataToFillIn)
{
    sdword level;
    real32 basestrength;
    real32 advancedstrength;

    RemoveCommasFromString(field);

    sscanf(field,"%d %f %f",&level,&basestrength,&advancedstrength);

    dbgAssertOrIgnore(level <= NUMBER_SINGLEPLAYER_MISSIONS);

    BaseFleetStrengthForLevel[level] = basestrength;
    AdvancedFleetStrengthForLevel[level] = advancedstrength;
}

real32 GetStrengthOfShip(Ship *ship)
{
    // for now, just return RU cost of ship:
    if (ship->shiptype == Mothership)
    {
        return 0.0f;
    }
    return (real32)ship->staticinfo->buildCost;
}

real32 GetStrengthOfShipStatic(ShipStaticInfo *shipstatic)
{
    // for now, just return RU cost of ship:
    if (shipstatic->shiptype == Mothership)
    {
        return 0.0f;
    }
    return (real32)shipstatic->buildCost;
}

real32 GetStrengthOfRUs(sdword RUs)
{
    return (real32)RUs;
}

/*-----------------------------------------------------------------------------
    Name        : GetFleetStrengthHyperspace
    Description : Returns fleet strength of ships in hyperspace of player
    Inputs      :
    Outputs     :
    Return      : Returns fleet strength of ships in hyperspace of player
----------------------------------------------------------------------------*/
void GetFleetStrengthHyperspace(Player *player)
{
    // find total strength of fleet in hyperspace
    Node *node = singlePlayerGameInfo.ShipsInHyperspace.head;
    InsideShip *insideShip;
    Ship *ship;

    spFleetStr = 0.0f;
    while (node != NULL)
    {
        insideShip = (InsideShip *)listGetStructOfNode(node);
        ship = insideShip->ship;
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if (ship->playerowner == player)
        {
            spFleetStr += GetStrengthOfShip(ship);
            // also check ships inside it:

            if ((ship->shipsInsideMe != NULL) && (ship->shiptype != DDDFrigate))
            {
                // check ships inside too
                Node *insidenode = ship->shipsInsideMe->insideList.head;
                InsideShip *insideship2;

                while (insidenode != NULL)
                {
                    insideship2 = (InsideShip *)listGetStructOfNode(insidenode);
                    dbgAssertOrIgnore(insideship2->ship->objtype == OBJ_ShipType);

                    spFleetStr += GetStrengthOfShip(insideship2->ship);

                    insidenode = insidenode->next;
                }
            }
        }

        node = node->next;
    }

    spFleetStr += GetStrengthOfRUs(player->resourceUnits);
}


/*-----------------------------------------------------------------------------
    Name        : GetFleetStrengthInUniverseOfPlayer
    Description : Returns fleet strength of ships of player in universe
    Inputs      :
    Outputs     :
    Return      : Returns fleet strength of ships of player in universe
----------------------------------------------------------------------------*/
void GetFleetStrengthInUniverseOfPlayer(Player *player)
{
    Node *objnode = universe.ShipList.head;
    Ship *ship;

    spFleetStr = 0.0f;
    while (objnode != NULL)
    {
        ship = (Ship *)listGetStructOfNode(objnode);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if (ship->playerowner == player)
        {
            spFleetStr += GetStrengthOfShip(ship);

            // also check ships inside it:

            if ((ship->shipsInsideMe != NULL) && (ship->shiptype != DDDFrigate))
            {
                // check ships inside too
                Node *insidenode = ship->shipsInsideMe->insideList.head;
                InsideShip *insideship2;

                while (insidenode != NULL)
                {
                    insideship2 = (InsideShip *)listGetStructOfNode(insidenode);
                    dbgAssertOrIgnore(insideship2->ship->objtype == OBJ_ShipType);

                    spFleetStr += GetStrengthOfShip(insideship2->ship);

                    insidenode = insidenode->next;
                }
            }
        }

        objnode = objnode->next;
    }

    spFleetStr += GetStrengthOfRUs(player->resourceUnits);
}

void GetFleetStrengthWarpScript(Player *player)
{
    spFleetStr = 0.0f;
    scriptSet(NULL,WARP_FILENAME,WarpCalcFleetStrengthTable);
}

void singlePlayerPreLoadCheck(void)
{
    cataPreloadMissionShipColors();
    cataBeastPreloadMission();
    if(spGetCurrentMission()==MISSION_CATA_1_HIIGARA){cataMission1PreloadFleet();return;}
    if(spGetCurrentMission()==MISSION_CATA_2_OUTSKIRTS){
        SetInfoNeededForShipAndRelatedStaticInfo(CataMessagePod,R1,TRUE);
        return;
    }
    if (warpLevel && !spMapEditorBoot)
    {
        scriptSet(NULL,WARP_FILENAME,WarpPreLoadTable);
    }
    /* Editor boot preloads the complete static catalogue in levelPreInit(), so
       it deliberately does not depend on a developer-only Warp.script file. */
}

/*-----------------------------------------------------------------------------
    Name        :
    Description :
    Inputs      :
    Outputs     :
    Return      :
----------------------------------------------------------------------------*/
typedef void (*GetStrengthOfFleet)(Player *player);

void SetFleetModifier(sdword level,GetStrengthOfFleet getStrengthOfFleetFunc)
{
    real32 comparestrength,comparestrength2;

    comparestrength = BaseFleetStrengthForLevel[level];
    comparestrength2 = AdvancedFleetStrengthForLevel[level];

    if ((comparestrength == 0.0f) || (comparestrength2 <= comparestrength))
    {
        spFleetModifier = 0.0f;
        return;
    }

    getStrengthOfFleetFunc(&universe.players[0]);

    // set spFleetModifier to 0 to 1 based on spFleetStr commpared to comparestrength and comparestrength2

    if (spFleetStr <= comparestrength)
    {
        spFleetModifier = 0.0f;
        return;
    }
    else if (spFleetStr >= comparestrength2)
    {
        spFleetModifier = 1.0f;
        return;
    }
    else
    {
        spFleetModifier = (spFleetStr - comparestrength) / (comparestrength2 - comparestrength);
        if (spFleetModifier > 1.0f)
        {
            spFleetModifier = 1.0f;
        }
        else if (spFleetModifier < 0.0f)
        {
            spFleetModifier = 0.0f;
        }
    }
}

// this function doesn't need to be a function, its only called in one place
// and it changes the state variable of the case statement its called from, very confusing
// and its only 4 lines - 07/02/99 SA
//void spHyperspaceCommence()
//{
    //FocusCommand focusone;

//    singlePlayerGameInfo.hyperspaceState = HYPERSPACE_SHIPSLEAVING;
//    singlePlayerGameInfo.hyperspaceSubState = FOCUSING_ON_MOTHERSHIP;
//    dbgAssertOrIgnore(universe.curPlayerPtr->PlayerMothership != NULL);
//    focusone.numShips = 1;
//    focusone.ShipPtr[0] = universe.curPlayerPtr->PlayerMothership;
//    ccFocus(&universe.mainCameraCommand,&focusone);
//    singlePlayerGameInfo.hyperspaceTimeStamp = universe.totaltimeelapsed; // + HYPERSPACE_WAIT_FOR_MOTHERSHIPFOCUS_TIME;

//    speechEventFleet(STAT_F_Hyper_TakingOff, 0, universe.curPlayerIndex);
//}

void TellShipsToAbortDockForHyperspace(void)
{
    SelectCommand *selectAll;

    selectAll = selectAllCurrentPlayersNonHyperspacingShips();
    clHalt(&universe.mainCommandLayer,selectAll);
    memFree(selectAll);
}

void spAbortHyperspaceCB(char *string, featom *atom)
{
    if (singlePlayerGameInfo.hyperspaceState == HYPERSPACE_WAITINGROLLCALL)
    {
        // Let's abort hyperspace
        speechEventFleet(COMM_F_Hyper_Abort, 0, universe.curPlayerIndex);

        // give player refund on RU's
//        universe.curPlayerPtr->resourceUnits += singlePlayerGameInfo.RUNeededForNextHyperSpaceJump;
        clAutoLaunch(singlePlayerGameInfo.oldAutoLaunch,universe.curPlayerIndex);
        singlePlayerGameInfo.hyperspaceState = NO_HYPERSPACE;

        TellShipsToAbortDockForHyperspace();

        feScreenDelete(spHyperspaceRollCallScreen);
        spHyperspaceRollCallScreen = NULL;
    }
}

void spGoNowHyperspaceCB(char *string, featom *atom)
{
    HW_DIAG_FPRINTF(stderr, "[Mission7Hyperspace] Quick Dock clicked: mission=%d state=%d time=%.2f\n",
            singlePlayerGameInfo.currentMission, singlePlayerGameInfo.hyperspaceState,
            universe.totaltimeelapsed);
    if (singlePlayerGameInfo.hyperspaceState == HYPERSPACE_WAITINGROLLCALL)
    {
        SelectCommand *selectAll;
        CommandToDo *militaryGroup;
        sdword i;
        Ship *ship;
        Ship *mothership = universe.curPlayerPtr->PlayerMothership;

        dbgAssertOrIgnore(mothership);

        selectAll = selectAllCurrentPlayersNonHyperspacingShips();
        clDock(&universe.mainCommandLayer,selectAll,DOCK_PERMANENTLY|DOCK_INSTANTANEOUSLY,NULL);
        memFree(selectAll);

        selectAll = selectAllCurrentPlayersHyperspacingShips();
        if(mothership->shiptype == Mothership && mothership->shiprace == R1)
        {
            mothershipCleanDoorForHSInstant(universe.curPlayerPtr->PlayerMothership);
        }
        for (i=0;i<selectAll->numShips;i++)
        {
            ship = selectAll->ShipPtr[i];
            if (ship != mothership)
            {
                SelectCommand selectone;
//                if (!(ship->specialFlags & SPECIAL_SinglePlayerWithinHyperSpaceRange))
//                {
//putinparade:
                    selectone.ShipPtr[0] = ship;
                    selectone.numShips = 1;
                    RemoveShipsFromDoingStuff(&universe.mainCommandLayer,&selectone);
                    aitrackForceSteadyShip(ship);
                    GroupShipIntoMilitaryParade(&universe.mainCommandLayer,ship,mothership);
                    bitSet(ship->specialFlags,SPECIAL_SinglePlayerWithinHyperSpaceRange|SPECIAL_SinglePlayerInParade);
/*                }
                else
                {
                    if (!(ship->specialFlags & SPECIAL_SinglePlayerInParade))
                    {
                        goto putinparade;
                    }
                }
*/
            }
            if (ship->shiptype == DDDFrigate)
            {
                DDDFrigateDockAllDronesInstantly(ship);
            }
        }
        memFree(selectAll);
        militaryGroup = GetMilitaryGroupAroundShip(&universe.mainCommandLayer,universe.curPlayerPtr->PlayerMothership);
        if (militaryGroup) setMilitaryParade(militaryGroup);

        HW_DIAG_FPRINTF(stderr, "[Mission7Hyperspace] Quick Dock completed; awaiting roll call/orientation.\n");

        feScreenDelete(spHyperspaceRollCallScreen);
        spHyperspaceRollCallScreen = NULL;
    }
}

void spShipsRemainingDrawCB(featom *atom, regionhandle region)
{
    fonthandle fhSave;
    char numstr[10];

    sprintf(numstr,"%d",singlePlayerGameInfo.rollcallShipsRemaining);

    fhSave = fontCurrentGet();                              //save the current font
    fontMakeCurrent(selGroupFont2);             //select the appropriate font
    fontPrintCentreCentreRectangle(&region->rect,colWhite,numstr);
    fontMakeCurrent(fhSave);
}

void spShipsDockedDrawCB(featom *atom, regionhandle region)
{
    fonthandle fhSave;
    char numstr[10];

    sprintf(numstr,"%d",singlePlayerGameInfo.rollcallShipsDocked);

    fhSave = fontCurrentGet();                  //save the current font
    fontMakeCurrent(selGroupFont2);             //select the appropriate font
    fontPrintCentreCentreRectangle(&region->rect,colWhite,numstr);
    fontMakeCurrent(fhSave);
}

static void spRetryStrandedRollCallShips(void)
{
    static real32 nextRetry;
    SelectCommand *ships;sdword i;real32 now=universe.totaltimeelapsed;
    if(now<nextRetry && now+2.0f>=nextRetry)return;
    nextRetry=now+2.0f;
    ships=selectAllCurrentPlayersNonHyperspacingShips();
    for(i=0;i<ships->numShips;i++) {
        Ship *ship=ships->ShipPtr[i];CommandToDo *command=getShipAndItsCommand(&universe.mainCommandLayer,ship);
        if(!command || command->ordertype.order==COMMAND_NULL) {
            SelectCommand one;one.numShips=1;one.ShipPtr[0]=ship;
            clDock(&universe.mainCommandLayer,&one,DOCK_PERMANENTLY,NULL);
        }
    }
    memFree(ships);
}

void CalculateRollCall(void)
{
    Node *objnode = universe.ShipList.head;
    Ship *ship;

    singlePlayerGameInfo.rollcallShipsDocked = 0;
    singlePlayerGameInfo.rollcallShipsRemaining = 0;

    while (objnode != NULL)
    {
        ship = (Ship *)listGetStructOfNode(objnode);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if ((!cataShipSkipFleetOrders(ship) && allianceIsShipAlly(ship,universe.curPlayerPtr)) && (ship->shiptype != CryoTray) && (ship->shiptype != Probe) && !(ship->flags & SOF_Disabled))
        {
            if (ship->shipsInsideMe)
            {
                if (ship->shiptype != DDDFrigate)
                {
                    singlePlayerGameInfo.rollcallShipsDocked += ship->shipsInsideMe->insideList.num;
                }
            }

            if (!ShipCanHyperspace(ship))
            {
                singlePlayerGameInfo.rollcallShipsRemaining++;
            }
            else if (ship != universe.curPlayerPtr->PlayerMothership)  // captured motherships must also get in range
            {
                // is ship in range?
                if (ship->specialFlags & SPECIAL_SinglePlayerWithinHyperSpaceRange)
                {
                    singlePlayerGameInfo.rollcallShipsDocked++;
                }
                else
                {
                    singlePlayerGameInfo.rollcallShipsRemaining++;
                }
            }

        }
        objnode = objnode->next;
    }


}

void TellShipsToDockForHyperspace(void)
{
    Node *objnode;
    Ship *ship;
    SelectCommand *selectAll;

    /* Release hangar UI references before capture cleanup changes its list. */
    lmCloseIfOpen();
    selectAll = selectAllCurrentPlayersNonHyperspacingShips();
    //cancel all the launch orders so we can then tell all ships to dock permanently.
    clCancelAllLaunchOrdersFromPlayer(universe.curPlayerPtr);
    if (clDock(&universe.mainCommandLayer,selectAll,DOCK_PERMANENTLY,NULL) > 0)
    {
        // moved this here cause I don't want it said if no ships are docking
        speechEventFleet(STAT_F_Hyper_Autodock, 0, universe.curPlayerIndex);
    }
    memFree(selectAll);

    objnode = universe.ShipList.head;
    while (objnode != NULL)
    {
        ship = (Ship *)listGetStructOfNode(objnode);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if ((!cataShipSkipFleetOrders(ship) && allianceIsShipAlly(ship,universe.curPlayerPtr)) && !(ship->flags & SOF_Disabled))
        {
            if (ship->shiptype == DDDFrigate)
            {
                DDDFrigateMakeReadyForHyperspace(ship);
            }
            if(ship->shiptype == ResearchShip)
            {
                ResearchShipMakeReadyForHyperspace(ship);
            }
        }

        objnode = objnode->next;
    }
}

bool32 AreNotInParadeConstraint(Ship *ship)
{
    if (ship->specialFlags & SPECIAL_SinglePlayerInParade)
    {
        return FALSE;
    }
    else
    {
        return TRUE;
    }
}
void MakeShipsNotIncludeLaunchingShips(SelectCommand *selection)
{
    sdword i;
    CommandToDo *shipcommand;
    for(i=0;i<selection->numShips;)
    {
        if(ShipCanHyperspace(selection->ShipPtr[i]))
        {
            //ship can hyperspace
            shipcommand = getShipAndItsCommand(&universe.mainCommandLayer,selection->ShipPtr[i]);
            if(shipcommand != NULL)
            {
                if(shipcommand->ordertype.order == COMMAND_LAUNCH_SHIP)
                {
                    //launching ship can hyperspace...lets not cancel its
                    //orders
                    selection->numShips--;
                    selection->ShipPtr[i] = selection->ShipPtr[selection->numShips];
                    continue;
                }
            }
        }
        i++;
    }

}
void TellHyperspacingShipsToReady(void)
{
    SelectCommand *selectAll;
    sdword i;
    Ship *ship;

    selectAll = selectAllCurrentPlayersHyperspacingShips();
    for (i=0;i<selectAll->numShips;i++)
    {
        ship = selectAll->ShipPtr[i];
        if (ship == universe.curPlayerPtr->PlayerMothership)
        {
            bitSet(ship->specialFlags,SPECIAL_SinglePlayerWithinHyperSpaceRange);
        }
        else
        {
            if (shipInMilitaryParade(ship))
            {
                bitSet(ship->specialFlags,SPECIAL_SinglePlayerWithinHyperSpaceRange|SPECIAL_SinglePlayerInParade);
            }
            else
            {
                bitClear(ship->specialFlags,SPECIAL_SinglePlayerWithinHyperSpaceRange);
            }
        }
    }

    //MakeShipsOnlyFollowConstraints(selectAll,AreNotInParadeConstraint);
    MakeShipsNotIncludeLaunchingShips(selectAll);
    RemoveShipsFromDoingStuff(&universe.mainCommandLayer,selectAll);
    clSetMilitaryParade(&universe.mainCommandLayer,selectAll);
    memFree(selectAll);
}

sdword HyperspaceRollCallBegin(regionhandle region, sdword ID, udword event, udword data)
{
    if (!spHyperspaceRollCallHandle)
    {
        feCallbackAddMultiple(spHyperspaceCallback);      //add in the callbacks
        feDrawCallbackAddMultiple(spHyperspaceDrawCallback);
#ifdef _WIN32
        spHyperspaceRollCallHandle = feScreensLoad("FEMan\\Hyperspace_Roll_Call.fib");   //load in the screen
#else
        spHyperspaceRollCallHandle = feScreensLoad("FEMan/Hyperspace_Roll_Call.fib");   //load in the screen
#endif
    }

    CalculateRollCall();
    spHyperspaceRollCallScreen = feScreenStart(region, "HyperspaceRollCall");

    return 0;
}

ShipSinglePlayerGameInfo *spNewShipSinglePlayerGameInfo(void)
{
    ShipSinglePlayerGameInfo *newone = memAlloc(sizeof(ShipSinglePlayerGameInfo),"shipsingleGame",0);
    memset(newone,0,sizeof(*newone));
    newone->shipHyperspaceState = SHIPHYPERSPACE_NONE;
    newone->midlevelHyperspaceIn = FALSE;
    newone->midlevelHyperspaceOut = FALSE;
    newone->staticHyperspaceGate = FALSE;
    return newone;
}

void CalculateHyperspaceTimeForShip(Ship *ship,Ship *mothership)
{
    ShipSinglePlayerGameInfo *shipSinglePlayerGameInfo = ship->shipSinglePlayerGameInfo;
    vector mothershipheading;
    vector mothershipright;
    vector mothershipup;
    vector mothershipposition;
    vector mothershipToShip;

    if (mothership != NULL)
    {
        matGetVectFromMatrixCol3(mothershipheading,mothership->rotinfo.coordsys);
        matGetVectFromMatrixCol2(mothershipright,mothership->rotinfo.coordsys);
        matGetVectFromMatrixCol1(mothershipup,mothership->rotinfo.coordsys);
        mothershipposition = mothership->posinfo.position;
    }

    if ((mothership != NULL) && (ship != mothership))
    {
        vecSub(mothershipToShip,ship->posinfo.position,mothershipposition);
        shipSinglePlayerGameInfo->forbehind = vecDotProduct(mothershipheading,mothershipToShip);
        shipSinglePlayerGameInfo->rightleft = vecDotProduct(mothershipright,mothershipToShip);
        shipSinglePlayerGameInfo->updown = vecDotProduct(mothershipup,mothershipToShip);
    }
    else
    {
        shipSinglePlayerGameInfo->forbehind = 0.0f;
        shipSinglePlayerGameInfo->rightleft = 0.0f;
        shipSinglePlayerGameInfo->updown = 0.0f;
    }

    shipSinglePlayerGameInfo->shipHyperspaceState = SHIPHYPERSPACE_WAITING;
    shipSinglePlayerGameInfo->hsState = HS_INACTIVE;
    shipSinglePlayerGameInfo->hsFlags = 0;

    if ((mothership == NULL) || (ship == mothership))
    {
        shipSinglePlayerGameInfo->timeToDelayHyperspace = 0.0f;
    }
    else
    {
        shipSinglePlayerGameInfo->timeToDelayHyperspace =
            HYPERSPACE_BASE_WAITTIME + frandom(HYPERSPACE_RANDOM_WAITTIME);
    }
    shipSinglePlayerGameInfo->timeToHyperspace = universe.totaltimeelapsed + shipSinglePlayerGameInfo->timeToDelayHyperspace;

    bitSet(ship->specialFlags,SPECIAL_Hyperspacing);
    shipHasJustDisappeared(ship);
}

void CalculateHyperspaceTimesForShips(void)
{
    Node *objnode;
    Ship *ship;
    Ship *mothership = universe.curPlayerPtr->PlayerMothership;

    dbgAssertOrIgnore(mothership != NULL);

    objnode = universe.ShipList.head;
    while (objnode != NULL)
    {
        ship = (Ship *)listGetStructOfNode(objnode);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if ((!cataShipSkipFleetOrders(ship) && allianceIsShipAlly(ship,universe.curPlayerPtr)) && !(ship->flags & SOF_Disabled))
        {
            if (ShipCanMakeHyperspace(ship))
            {
                CalculateHyperspaceTimeForShip(ship,mothership);
            }
        }

        objnode = objnode->next;
    }
}

static void PutShipOutsideAt(Ship *ship,vector *createat,vector *createvelocity,real32 angle);
#include "CataclysmHyperspaceModules.inc"

void AddShipToHyperspace(Ship *ship)
{
    InsideShip *insideShip;

    insideShip = memAlloc(sizeof(InsideShip),"InsideHyper",0);
    insideShip->ship = ship;
    listAddNode(&singlePlayerGameInfo.ShipsInHyperspace,&insideShip->node,insideShip);
    bitSet(ship->flags,SOF_Hyperspace);

    if(singlePlayerGame)
    {
        // ships in hyperspace are instantly healed/refueled:
        //ONLY in single player game!
        ship->health = ship->staticinfo->maxhealth;
        ship->fuel = ship->staticinfo->maxfuel;
    }

    // and any ships inside as well:
    if (ship->shipsInsideMe != NULL)
    {
        // check ships inside too
        Node *insidenode = ship->shipsInsideMe->insideList.head;
        InsideShip *insideship2;
        Ship *iship;

        while (insidenode != NULL)
        {
            insideship2 = (InsideShip *)listGetStructOfNode(insidenode);
            iship = insideship2->ship;
            dbgAssertOrIgnore(iship->objtype == OBJ_ShipType);

            iship->health = iship->staticinfo->maxhealth;
            iship->fuel = iship->staticinfo->maxfuel;

            insidenode = insidenode->next;
        }
    }
    spStowCataclysmModules(ship);
}

bool32 NoneDoing(udword state)
{
    Node* objnode;
    Ship* ship;

    objnode = universe.ShipList.head;
    while (objnode != NULL)
    {
        ship = (Ship*)listGetStructOfNode(objnode);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if ((!cataShipSkipFleetOrders(ship) && allianceIsShipAlly(ship,universe.curPlayerPtr)) &&
            ShipCanMakeHyperspace(ship) && !(ship->flags & SOF_Disabled))
        {
            if (ship->shipSinglePlayerGameInfo->hsState == state)
            {
                return FALSE;
            }
        }

        objnode = objnode->next;
    }

    return TRUE;
}

bool32 AllDoingExceptMe(udword state, Ship* me)
{
    Node* objnode;
    Ship* ship;

    objnode = universe.ShipList.head;
    while (objnode != NULL)
    {
        ship = (Ship*)listGetStructOfNode(objnode);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if ((!cataShipSkipFleetOrders(ship) && allianceIsShipAlly(ship,universe.curPlayerPtr)) &&
            ShipCanMakeHyperspace(ship) && !(ship->flags & SOF_Disabled))
        {
            if (ship != me)
            {
                if (ship->shipSinglePlayerGameInfo->hsState != state)
                {
                    return FALSE;
                }
            }
        }

        objnode = objnode->next;
    }

    return TRUE;
}

bool32 NoneDoingHS(udword state)
{
    InsideShip* insideship;
    Node* objnode;
    Ship* ship;

    objnode = singlePlayerGameInfo.ShipsInHyperspace.head;
    while (objnode != NULL)
    {
        insideship = (InsideShip*)listGetStructOfNode(objnode);
        ship = insideship->ship;
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if ((!cataShipSkipFleetOrders(ship) && allianceIsShipAlly(ship,universe.curPlayerPtr)) &&
            ShipCanMakeHyperspace(ship))
        {
            if (ship->shipSinglePlayerGameInfo->hsState == state)
            {
                return FALSE;
            }
        }

        objnode = objnode->next;
    }

    return TRUE;
}

void InstantlyHyperspaceOut(Ship *ship,Ship *mothership)
{
    CalculateHyperspaceTimeForShip(ship,mothership);

    //disappear ...
    ship->shipSinglePlayerGameInfo->shipHyperspaceState = SHIPHYPERSPACE_GONE;
    if ((ship->flags & SOF_Hyperspace) == 0)        // extra safety for hyperspacing ships already hyperspacing
    {
        univRemoveShipFromOutside(ship);
        // ... into the hyperspace ether
        AddShipToHyperspace(ship);
    }
}

bool32 UpdateHyperspacingShip(Ship *ship,bool32 midLevel)
{
    bool32 hyperspacedout = FALSE;
    ShipSinglePlayerGameInfo *shipSinglePlayerGameInfo = ship->shipSinglePlayerGameInfo;
    static sdword hsSFXHandle = -1;

    ship->autostabilizeship = FALSE;        // ship is doing something, don't want to autostabilize
    ship->shipidle = FALSE;

    shipSinglePlayerGameInfo->midlevelHyperspaceOut = midLevel;

    dbgAssertOrIgnore(shipSinglePlayerGameInfo);

    if ((singlePlayerGameInfo.hyperspaceFails) && (!midLevel))
    {
        // do effect state machine for hyperspace fizzling here
        switch (shipSinglePlayerGameInfo->hsState)
        {
            case HS_INACTIVE:
                if (universe.totaltimeelapsed >= shipSinglePlayerGameInfo->timeToHyperspace)
                {
                    shipSinglePlayerGameInfo->shipHyperspaceState = SHIPHYPERSPACE_ACCELERATINGAWAY;
                    shipSinglePlayerGameInfo->timeToHyperspace = universe.totaltimeelapsed + HYPERSPACE_ACCELERATE_TIME;
                    clRemoveShipFromSelection((SelectAnyCommand *)&selSelected,ship);
                    clRemoveShipFromSelection((SelectAnyCommand *)&selSelecting,ship);
//                    hyperspacedout = TRUE;
//                    shipSinglePlayerGameInfo->hsState = HS_FINISHED;
                    hsStart(ship, HYPERSPACE_SLICE_RATE, TRUE, hsShouldDisplayEffect(ship));
                    if (ship == universe.curPlayerPtr->PlayerMothership)
                    {
                        hsSFXHandle = soundEvent(ship, Ship_SinglePlayerHyperspace);
                    }
                }
                break;
            case HS_SLICING_INTO:
                if ( midLevel || (NoneDoing(HS_POPUP_INTO) && NoneDoing(HS_INACTIVE)) )
                {
                    shipSinglePlayerGameInfo->hsState = HS_COLLAPSE_INTO;
                }
                break;
            case HS_COLLAPSE_INTO:
                if (hsSFXHandle != SOUND_NOTINITED)
                {
                    if (ship == universe.curPlayerPtr->PlayerMothership)
                    {
                        soundEventStopSound(hsSFXHandle, 1);
                        hsSFXHandle = SOUND_NOTINITED;
                    }
                }
                hsUpdate(ship);
                break;
            case HS_FINISHED:
                hyperspacedout = TRUE;
                break;
            default:
                hsUpdate(ship);
                break;
        }
    }
    else
    switch (shipSinglePlayerGameInfo->hsState)
    {
    case HS_INACTIVE:
        if (universe.totaltimeelapsed >= shipSinglePlayerGameInfo->timeToHyperspace)
        {
            shipSinglePlayerGameInfo->shipHyperspaceState = SHIPHYPERSPACE_ACCELERATINGAWAY;
            shipSinglePlayerGameInfo->timeToHyperspace = universe.totaltimeelapsed + HYPERSPACE_ACCELERATE_TIME;
            clRemoveShipFromSelection((SelectAnyCommand *)&selSelected,ship);
            clRemoveShipFromSelection((SelectAnyCommand *)&selSelecting,ship);
            hsStart(ship, HYPERSPACE_SLICE_RATE, TRUE, hsShouldDisplayEffect(ship));
            if (!singlePlayerGame || (singlePlayerGame && (ship->playerowner != universe.curPlayerPtr)))
            {
                soundEvent(ship, Ship_Hyperdrive);
            }
        }
        break;
    case HS_SLICING_INTO:
        if ( midLevel || (NoneDoing(HS_POPUP_INTO) && NoneDoing(HS_INACTIVE)) )
        {
            hsUpdate(ship);
        }
        break;
    case HS_COLLAPSE_INTO:
        if (ship->soundevent.hyperspaceHandle != SOUND_NOTINITED)
        {
            soundEventStopSound(ship->soundevent.hyperspaceHandle, 1);
            ship->soundevent.hyperspaceHandle = SOUND_NOTINITED;
        }
        if ( (!midLevel) && (ship == universe.curPlayerPtr->PlayerMothership))
        {
            if (mrWhiteOut || AllDoingExceptMe(HS_FINISHED, ship))
            {
                mrWhiteOut = TRUE;
                mrWhiteOutT = 1.0f - shipSinglePlayerGameInfo->clipt;
                hsUpdate(ship);
            }
        }
        else
        {
            hsUpdate(ship);
        }
        break;
    case HS_FINISHED:
        //disappear ...
        shipSinglePlayerGameInfo->shipHyperspaceState = SHIPHYPERSPACE_GONE;
        if ((ship->flags & SOF_Hyperspace) == 0)        // extra safety for hyperspacing ships already hyperspacing
        {
            univRemoveShipFromOutside(ship);

            if ((!midLevel) && (ship->playerowner != universe.curPlayerPtr))
            {
                ship->howDidIDie = DEATH_Left_Behind_At_Hyperspace;
                univDeleteWipeInsideShipOutOfExistence(ship);   // kill non player ships that went along for the ride
            }
            else
            {
                // ... into the hyperspace ether
                AddShipToHyperspace(ship);
            }
        }
        hyperspacedout = TRUE;
        break;
    default:
        hsUpdate(ship);
    }

    return hyperspacedout;
}

bool32 UpdateHyperspacingShips(void)
{
    Node *objnode;
    Ship *ship;
    bool32 shipsAllHyperspacedAway = TRUE;
    bool32 result;

    objnode = universe.ShipList.head;
    while (objnode != NULL)
    {
        ship = (Ship *)listGetStructOfNode(objnode);
        objnode = objnode->next;
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        /* The host's departure removes its modules from this list as well. */
        if (ship->shiptype == CataMothership)
        {
            while (objnode && cataShipComponentHost(listGetStructOfNode(objnode)) == ship)
                objnode = objnode->next;
        }

        if ((!cataShipSkipFleetOrders(ship) && allianceIsShipAlly(ship,universe.curPlayerPtr)) && !(ship->flags & SOF_Disabled))
        {
            if (ShipCanMakeHyperspace(ship))
            {
                result = UpdateHyperspacingShip(ship,FALSE);
                if (singlePlayerGameInfo.hyperspaceFails)
                {
                    if (!result)
                    {
                        shipsAllHyperspacedAway = FALSE;
                    }
                }
                else
                {
                    shipsAllHyperspacedAway = FALSE;
                }
            }
        }
    }

    return shipsAllHyperspacedAway;
}

// Roll call owns the fleet's orders, including ships still docking. Damage and
// enemy AI remain active; the guard ends automatically on failure or cancellation.
bool32 singlePlayerHyperspaceSuppressesAutoCombat(Ship *ship)
{
    sdword state = singlePlayerGameInfo.hyperspaceState;
    return singlePlayerGame && ship != NULL &&
           ship->playerowner == universe.curPlayerPtr &&
           (state == HYPERSPACE_WAITINGROLLCALL ||
            state == HYPERSPACE_WAITINGFORFLEETCOMMAND ||
            state == HYPERSPACE_SHIPSLEAVING);
}

// Parade slots can face sideways/backwards. Once in jump range, only the
// hyperspace controller may steer, or the parade undoes its heading each frame.
bool32 singlePlayerHyperspaceOwnsSteering(Ship *ship)
{
    sdword state = singlePlayerGameInfo.hyperspaceState;
    return singlePlayerGame &&
           (state == HYPERSPACE_WAITINGROLLCALL ||
            state == HYPERSPACE_WAITINGFORFLEETCOMMAND ||
            (state == HYPERSPACE_SHIPSLEAVING &&
             singlePlayerGameInfo.hyperspaceSubState == FOCUSING_ON_MOTHERSHIP)) &&
           allianceIsShipAlly(ship, universe.curPlayerPtr) &&
           !(ship->flags & SOF_Disabled) && ShipCanMakeHyperspace(ship);
}

bool32 OrientHyperspacingShips(void)
{
    Node *objnode;
    Ship *ship;
    vector mothershipheading;
    bool32 shipsoriented = TRUE;
    Ship *mothership = universe.curPlayerPtr->PlayerMothership;
    udword shipsNotInHyperspaceRange = 0;

    dbgAssertOrIgnore(mothership != NULL);

    matGetVectFromMatrixCol3(mothershipheading,mothership->rotinfo.coordsys);

    objnode = universe.ShipList.head;
    while (objnode != NULL)
    {
        ship = (Ship *)listGetStructOfNode(objnode);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if ((!cataShipSkipFleetOrders(ship) && allianceIsShipAlly(ship,universe.curPlayerPtr)) && !(ship->flags & SOF_Disabled))
        {
            if (ShipCanHyperspace(ship))
            {
                ship->autostabilizeship = FALSE;        // ship is doing something, don't want to autostabilize
                ship->shipidle = FALSE;

                if (ship != mothership)
                {
                    if (ship->specialFlags & SPECIAL_SinglePlayerWithinHyperSpaceRange)
                    {
                        //if (!(ship->specialFlags & SPECIAL_SinglePlayerInParade))
                        {
                            sdword shipready=FALSE;
                            shipready = aitrackHeadingWithBank(ship,&mothershipheading,HYPERSPACE_HEADINGACCURACY,ship->staticinfo->sinbank);
                            if(!shipready)
                            {
                                singlePlayerGameInfo.rollcallShipsRemaining++;  //add to count because we really aren't ready
                                shipsNotInHyperspaceRange++;
                            }
                            shipsoriented &= shipready;

                            //don't track zero velocity
                            //if in parade...which is everyone...lets check though

                            //aitrackSteadyShipDriftOnly(ship);
                        }
                    }
                    else
                    {
                        shipsNotInHyperspaceRange++;
                        if (aiuFindDistanceSquared(ship->posinfo.position,mothership->posinfo.position) < HYPERSPACE_RANGE)
                        {
                            CommandToDo *shipcommand = getShipAndItsCommand(&universe.mainCommandLayer,ship);
                            if(shipcommand !=NULL)
                            {
                                if(shipcommand->ordertype.order == COMMAND_LAUNCH_SHIP)
                                {
                                    goto notreadyhscrud;
                                }
                            }
                            bitSet(ship->specialFlags,SPECIAL_SinglePlayerWithinHyperSpaceRange);
notreadyhscrud:;
                        }
                        else
                        {
                            aishipFlyToShipAvoidingObjs(ship,mothership,AISHIP_PointInDirectionFlying|AISHIP_FirstPointInDirectionFlying|
                                                                        AISHIP_DontFlyToObscuredPoints|AISHIP_ReturnImmedIfPointObscured,0.0f);
                        }
                    }
                }
            }
        }

        objnode = objnode->next;
    }

    return shipsoriented;
}

static void PutShipOutsideAt(Ship *ship,vector *createat,vector *createvelocity,real32 angle)
{
    sdword i;
    Ship *host = cataShipComponentHost(ship);

    if (host)
        cataShipUpdateComponentPose(ship, host);

    collAddSpaceObjToCollBlobs((SpaceObj *)ship);
    listAddNode(&universe.SpaceObjList,&(ship->objlink),ship);
    listAddNode(&universe.ShipList,&(ship->shiplink),ship);
    listAddNode(&universe.ImpactableList,&(ship->impactablelink),ship);
    bitClear(ship->flags, SOF_Hide);
    if (host)
    {
        if (cataShipEmbeddedInNativeHull(ship))
            bitSet(ship->flags, SOF_Hide);
    }
    else
    {
        ship->posinfo.position = *createat;
        ship->posinfo.velocity = *createvelocity;
        ship->rotinfo.coordsys = defaultshipmatrix;
    }

    univAddObjToRenderList((SpaceObj *)ship);

    if (!host)
        univRotateObjYaw((SpaceObjRot *)ship,angle);

    for (i = 0; i < MAX_NUM_TRAILS; i++)
    {
        if (ship->trail[i])
        {
            trailZeroLength(ship->trail[i]);
        }
    }
}

void CalculateArrivingTimesForShips(void)
{
    InsideShip *insideShip;
    Ship *ship;
    Node *node = singlePlayerGameInfo.ShipsInHyperspace.head;
    struct ShipSinglePlayerGameInfo *shipSinglePlayerGameInfo;

    dbgAssertOrIgnore(node != NULL);
    while (node != NULL)
    {
        insideShip = (InsideShip *)listGetStructOfNode(node);
        ship = insideShip->ship;
        shipSinglePlayerGameInfo = ship->shipSinglePlayerGameInfo;
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if ((ship->shiptype == Mothership || ship->shiptype == CataMothership) &&
            HYPERSPACE_MOTHERSHIP_ALWAYS_ARRIVES_FIRST)
        {
            shipSinglePlayerGameInfo->timeToDelayHyperspace = universe.totaltimeelapsed + HYPERSPACE_BASE_MOTHERSHIPARRIVETIME;
        }
        else
        {
            shipSinglePlayerGameInfo->timeToDelayHyperspace = universe.totaltimeelapsed + HYPERSPACE_BASE_ARRIVETIME + shipSinglePlayerGameInfo->timeToDelayHyperspace;
        }

        node = node->next;
    }
}

bool32 UpdateArrivingShip(Ship *ship,hvector *topoint,bool32 midLevel)
{
    ShipSinglePlayerGameInfo *shipSinglePlayerGameInfo = ship->shipSinglePlayerGameInfo;
    bool32 thisShipArrived = FALSE;

    dbgAssertOrIgnore(shipSinglePlayerGameInfo);

    ship->autostabilizeship = FALSE;        // ship is doing something, don't want to autostabilize
    ship->shipidle = FALSE;

    switch (shipSinglePlayerGameInfo->shipHyperspaceState)
    {
        case SHIPHYPERSPACE_GONE:
            {
                real32 forbehind;
                real32 rightleft;
                real32 updown;
                vector tempvec;
                vector createposition;
                vector createvelocity;
                real32 angle;
                matrix rotzmat;

                // calculate position based on forbehind, rightleft
                forbehind = shipSinglePlayerGameInfo->forbehind;
                rightleft = shipSinglePlayerGameInfo->rightleft;
                updown = shipSinglePlayerGameInfo->updown;

                vecSet(tempvec,forbehind,-rightleft,updown);
                vecSet(createvelocity,0.0f,0.0f,0.0f);

                angle = DEG_TO_RAD(topoint->w);

                matMakeRotAboutZ(&rotzmat,(real32)cos(angle),(real32)sin(angle));
                matMultiplyMatByVec(&createposition,&rotzmat,&tempvec);

                vecAddTo(createposition,*topoint);

                PutShipOutsideAt(ship,&createposition,&createvelocity,angle);
                bitClear(ship->flags,SOF_Hyperspace);
                if (!midLevel && hwIsCataclysmMission(spGetCurrentMission()))
                {
                    vecZeroVector(ship->posinfo.force);
                    vecZeroVector(ship->rotinfo.torque);
                    aitrackForceSteadyShip(ship);
                }
                spRestoreCataclysmModules(ship);

                shipSinglePlayerGameInfo->shipHyperspaceState = SHIPHYPERSPACE_DECELERATE;
                {
                    if (midLevel)
                    {
                        shipSinglePlayerGameInfo->timeToHyperspace = 0.0f;
                    }
                    else
                    {
                        real32 waittime;
                        if (ship == universe.curPlayerPtr->PlayerMothership)
                        {
                            waittime = 2.0f * HYPERSPACE_BASE_WAITTIME;
                        }
                        else
                        {
                            waittime = 3.0f * HYPERSPACE_BASE_WAITTIME + frandom(HYPERSPACE_RANDOM_WAITTIME);
                        }
                        shipSinglePlayerGameInfo->timeToHyperspace = universe.totaltimeelapsed + waittime;
                    }
                }

                if ((ship == universe.curPlayerPtr->PlayerMothership) && (!midLevel))
                {
                    //FocusCommand focusone;
                    //TransitionType trans;

                    //focusone.numShips = 1;
                    //focusone.ShipPtr[0] = ship;
                    //trans = universe.mainCameraCommand.transition;
                    //universe.mainCameraCommand.transition = CAMERA_SET;

                    //dbgAssertOrIgnore(spSavedCameraYet);
                    //ccFocus(&universe.mainCameraCommand, &focusone);
                    //universe.mainCameraCommand.currentCameraStack->remembercam = spSavedCamera;

                    //universe.mainCameraCommand.transition = trans;
                    ccFocusOnPlayersMothership(&universe.mainCameraCommand,0);
                }
            }
            if (!midLevel)
            {
                break;
            }
            // if midLevel, deliberately fall through

        case SHIPHYPERSPACE_DECELERATE:
            if (universe.totaltimeelapsed > shipSinglePlayerGameInfo->timeToHyperspace)
            {
                vecZeroVector(ship->posinfo.velocity);
                shipSinglePlayerGameInfo->shipHyperspaceState = SHIPHYPERSPACE_DONE;
                shipSinglePlayerGameInfo->timeToHyperspace = universe.totaltimeelapsed + HYPERSPACE_DECELERATE_TIME;
                hsStart(ship, HYPERSPACE_SLICE_RATE, FALSE, hsShouldDisplayEffect(ship));
                if (!singlePlayerGame || (singlePlayerGame && (ship->playerowner != universe.curPlayerPtr)))
                {
                    soundEvent(ship, Ship_HyperdriveOff);
                }
            }
            break;

        case SHIPHYPERSPACE_DONE:
            mrWhiteOutT -= 3.0f * HYPERSPACE_SLICE_RATE;
            if (mrWhiteOutT < 0.0f)
            {
                mrWhiteOut = FALSE;
            }
            switch (shipSinglePlayerGameInfo->hsState)
            {
                case HS_SLICING_OUTOF:
                    if ( midLevel || (NoneDoingHS(HS_POPUP_OUTOF) && NoneDoingHS(HS_FINISHED)) )
                    {
                        if(!singlePlayerGame)
                        {
                            CommandToDo *command = getShipAndItsCommand(&universe.mainCommandLayer,ship);
                            if(command != NULL)
                            {
                                if(command->ordertype.order == COMMAND_MP_HYPERSPACING)
                                {
                                    //if its a capital ship (docked ships won't have this command)
                                    if(universe.totaltimeelapsed - command->hyperSpaceingTime < TW_HYPERSPACE_TELEGRAPH_WAIT_TIME)
                                    {
                                        //ship hasn't waited long enough for incomming hs...
                                        //so don't
                                        goto noupdateonincomminghs;
                                    }
                                }
                            }
                        }
                        hsUpdate(ship);
    noupdateonincomminghs:;
                    }
                    break;
                    
                case HS_COLLAPSE_OUTOF:
                    if (ship->soundevent.hyperspaceHandle != SOUND_NOTINITED)
                    {
                        soundEventStopSound(ship->soundevent.hyperspaceHandle, 1);
                        ship->soundevent.hyperspaceHandle = SOUND_NOTINITED;
                    }
                    if ((!midLevel) && (ship == universe.curPlayerPtr->PlayerMothership))
                    {
                        if (AllDoingExceptMe(HS_INACTIVE, ship))
                        {
                            hsUpdate(ship);
                        }
                    }
                    else
                    {
                        if(!singlePlayerGame)
                        {
                            if(gravwellIsShipStuckForHyperspaceing(ship))
                            {
                                //ship is stuck here because of a gravwell gen somewhere
                                goto noupdateHSMP;
                            }
                        }
                        hsUpdate(ship);
    noupdateHSMP:;
                    }
                    break;
                    
                case HS_INACTIVE:
                    if (universe.totaltimeelapsed > shipSinglePlayerGameInfo->timeToHyperspace)
                    {
                        thisShipArrived = TRUE;
                    }
                    break;
                    
                default:
                    hsUpdate(ship);
                    break;
            }

        default:
            break;
    }

    if (thisShipArrived)
    {
        bitClear(ship->specialFlags,SPECIAL_Hyperspacing);
    }

    return thisShipArrived;
}

bool32 UpdateArrivingShips(void)
{
    InsideShip *insideShip;
    Ship *ship;
    Node *node = singlePlayerGameInfo.ShipsInHyperspace.head;
    bool32 allShipsArrived = TRUE;
    hvector startpoint;

    GetStartPointPlayer(&startpoint);

    dbgAssertOrIgnore(node != NULL);
    while (node != NULL)
    {
        insideShip = (InsideShip *)listGetStructOfNode(node);
        ship = insideShip->ship;
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if ((!cataShipSkipFleetOrders(ship) && allianceIsShipAlly(ship,universe.curPlayerPtr)))
        {
            allShipsArrived &= UpdateArrivingShip(ship,&startpoint,FALSE);
        }

        node = node->next;
    }

    return allShipsArrived;
}

static void spRestoreCataclysmArrivalParade(void)
{
    Ship *host = universe.curPlayerPtr->PlayerMothership;
    Node *node;
    sdword escorts = 0;

    if (!host || host->shiptype != CataMothership) return;

    /* Retail 005191a0 brings the carried Clee-San outside before the
       Mission 4 scripts take control of it. Leave ordinary passengers docked. */
    if (spGetCurrentMission() == MISSION_CATA_4_TEL_SECTOR && host->shipsInsideMe)
    {
        Node *next;
        for (node = host->shipsInsideMe->insideList.head; node; node = next)
        {
            Ship *ship = ((InsideShip *)listGetStructOfNode(node))->ship;
            next = node->next;
            if (ship->shiptype != CataEcclesiam || (ship->flags & SOF_Dead))
                continue;
            dockRemoveShipFromInside(ship, host);
            bitClear(ship->specialFlags, SPECIAL_STAY_TILL_EXPLICITLAUNCH);
            PutShipOutsideAt(ship, &host->posinfo.position, &host->posinfo.velocity, 0.0f);
            ship->health = ship->staticinfo->maxhealth;
            GroupShipIntoMilitaryParade(&universe.mainCommandLayer, ship, host);
            ++escorts;
        }
    }

    /* The level reset releases the departure parade's command lists. The
       carried fleet is still available until CleanupHyperspacingShips. */
    for (node = singlePlayerGameInfo.ShipsInHyperspace.head; node; node = node->next)
    {
        Ship *ship = ((InsideShip *)listGetStructOfNode(node))->ship;
        if (ship->playerowner != host->playerowner || cataShipSkipFleetOrders(ship) ||
            (ship->flags & (SOF_Dead | SOF_Hide | SOF_Hyperspace | SOF_Disabled)))
            continue;

        bitClear(ship->specialFlags, SPECIAL_SinglePlayerWithinHyperSpaceRange | SPECIAL_SinglePlayerInParade);
        aitrackForceSteadyShip(ship);
        ship->autostabilizeship = TRUE;
        if (ship != host && !getShipAndItsCommand(&universe.mainCommandLayer, ship))
        {
            GroupShipIntoMilitaryParade(&universe.mainCommandLayer, ship, host);
            ++escorts;
        }
    }
    HW_DIAG_FPRINTF(stderr, "[CataclysmArrival] Restored parade for %d ships around Kuun-Lan.\n", escorts);
}

void GetShipsClampedToInHS(Ship *clampedto,GrowSelection *clampedships)
{
    InsideShip *insideShip;
    Ship *ship;
    Node *node = singlePlayerGameInfo.ShipsInHyperspace.head;

//    dbgAssertOrIgnore(node != NULL);
    while (node != NULL)
    {
        insideShip = (InsideShip *)listGetStructOfNode(node);
        ship = insideShip->ship;
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if (ship->clampInfo)
        {
            if ((ship->clampInfo->host == (SpaceObjRotImpTarg *)clampedto)
                && ship->shipSinglePlayerGameInfo->midlevelHyperspaceIn != TRUE)
            {
                //add ship to the ships to hs in
                growSelectAddShip(clampedships,ship);
            }
        }
        node = node->next;
    }
}

void spHyperspaceSelectionIn(SelectCommand *selection,hvector *destination)
{
    ShipSinglePlayerGameInfo *ssinfo;
    sdword i;
    sdword numShips = selection->numShips;
    GrowSelection clampedShips;

    if (numShips < 1)
    {
        return;
    }

    for (i=0;i<numShips;i++)
    {
        Ship *ship = selection->ShipPtr[i];
        if (!spCanQueueScriptedHyperspace(ship, TRUE))
            continue;

        growSelectInit(&clampedShips);
        GetShipsClampedToInHS(ship,&clampedShips);
        if (clampedShips.selection->numShips > 0)
        {
            spHyperspaceSelectionIn(clampedShips.selection,destination);
        }
        growSelectClose(&clampedShips);

        ssinfo = ship->shipSinglePlayerGameInfo;
        ssinfo->midlevelHyperspaceIn = TRUE;
        ssinfo->staticHyperspaceGate = FALSE;
        ssinfo->midlevelHyperspaceTo = *destination;
        ssinfo->timeToHyperspace += spHyperspaceDelay;
    }
}

void spHyperspaceSelectionInStatic(SelectCommand *selection,hvector *destination)
{
    ShipSinglePlayerGameInfo *ssinfo;
    sdword i;
    sdword numShips = selection->numShips;

    if (numShips < 1)
    {
        return;
    }

    for (i=0;i<numShips;i++)
    {
        Ship *ship = selection->ShipPtr[i];
        if (!spCanQueueScriptedHyperspace(ship, TRUE))
            continue;

        ssinfo = ship->shipSinglePlayerGameInfo;
        ssinfo->midlevelHyperspaceIn = TRUE;
        ssinfo->staticHyperspaceGate = TRUE;
        ssinfo->midlevelHyperspaceTo = *destination;
    }
}

void GetShipsClampedTo(Ship *clampedto,GrowSelection *clampedships)
{
    Node *objnode = universe.ShipList.head;
    Ship *ship;

    while (objnode != NULL)
    {
        ship = (Ship *)listGetStructOfNode(objnode);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if (ship->clampInfo && !cataShipIsAttachedComponent(ship))
        {
            if ((ship->clampInfo->host == (SpaceObjRotImpTarg *)clampedto) && (!ShipInSelection(singlePlayerGameInfo.ShipsToHyperspace.selection,ship)))
            {
                growSelectAddShip(clampedships,ship);
            }
        }

        objnode = objnode->next;
    }
}

bool32 ShipAlreadyHyperspaceOut(Ship *ship)
{
    if ((ship->flags & SOF_Hyperspace) ||
        (singlePlayerGameInfo.ShipsToHyperspace.selection != NULL &&
         ShipInSelection(singlePlayerGameInfo.ShipsToHyperspace.selection,ship)))
    {
        return TRUE;
    }

    return FALSE;
}

void spHyperspaceSelectionOut(SelectCommand *selection)
{
    Ship *ship;
    Ship *defactoMothership;
    sdword i;
    sdword numShips = selection->numShips;
    GrowSelection clampedShips;

    if (numShips < 1)
    {
        return;
    }

    defactoMothership = selection->ShipPtr[0];
    for (i=0;i<numShips;i++)
    {
        ship = selection->ShipPtr[i];
        if (!spCanQueueScriptedHyperspace(ship, FALSE))
            continue;

        if (!ShipAlreadyHyperspaceOut(ship))
        {
            if (ship->attributes & ATTRIBUTES_StartInHS)
            {
                InstantlyHyperspaceOut(ship,defactoMothership);
                bitClear(ship->attributes, ATTRIBUTES_StartInHS);
            }
            else
            {
                CalculateHyperspaceTimeForShip(ship,defactoMothership);
                ship->shipSinglePlayerGameInfo->timeToHyperspace += spHyperspaceDelay;
                if(ship->clampInfo != NULL)
                {
                    //ship is clamped to another ship...
                    if(ship->clampInfo->host->objtype == OBJ_ShipType)
                    {
                        if( ((Ship *)ship->clampInfo->host)->specialFlags & SPECIAL_Hyperspacing)
                        {
                            //host has been told to hyperspace
                            //so lets set the clamped ships hyperspace time, to the same time as its hose
                            ship->shipSinglePlayerGameInfo->timeToHyperspace =
                                ((Ship *)ship->clampInfo->host)->shipSinglePlayerGameInfo->timeToHyperspace;
                        }
                    }
                }
                growSelectAddShip(&singlePlayerGameInfo.ShipsToHyperspace,ship);
            }
            growSelectInit(&clampedShips);
            GetShipsClampedTo(ship,&clampedShips);
            if (clampedShips.selection->numShips > 0)
            {
                spHyperspaceSelectionOut(clampedShips.selection);
            }
            growSelectClose(&clampedShips);
        }
#ifdef HW_BUILD_FOR_DEBUGGING
        else
        {
            char warningmsg[200];
            sprintf(warningmsg,"Hyperspaced %s tried to hyperspace",ShipTypeToStr(ship->shiptype));
            clCommandMessage(warningmsg);
        }
#endif
    }
}

void spHyperspaceSelectionOutStatic(SelectCommand *selection)
{
    Ship *ship;
    Ship *defactoMothership;
    sdword i;
    sdword numShips = selection->numShips;
    GrowSelection clampedShips;

    if (numShips < 1)
    {
        return;
    }

    defactoMothership = selection->ShipPtr[0];
    for (i=0;i<numShips;i++)
    {
        ship = selection->ShipPtr[i];
        if (!spCanQueueScriptedHyperspace(ship, FALSE))
            continue;

        if (!ShipAlreadyHyperspaceOut(ship))
        {
            growSelectInit(&clampedShips);
            GetShipsClampedTo(ship,&clampedShips);
            if (clampedShips.selection->numShips > 0)
            {
                spHyperspaceSelectionOutStatic(clampedShips.selection);
            }
            growSelectClose(&clampedShips);
            if (ship->attributes & ATTRIBUTES_StartInHS)
            {
                InstantlyHyperspaceOut(ship,defactoMothership);
            }
            else
            {
                ShipSinglePlayerGameInfo* ssinfo = ship->shipSinglePlayerGameInfo;
                if (ssinfo != NULL)
                {
                    ssinfo->staticHyperspaceGate = TRUE;
                }
                CalculateHyperspaceTimeForShip(ship,defactoMothership);
                growSelectAddShip(&singlePlayerGameInfo.ShipsToHyperspace,ship);
            }
        }
#ifdef HW_BUILD_FOR_DEBUGGING
        else
        {
            char warningmsg[200];
            sprintf(warningmsg,"Hyperspaced %s tried to hyperspace",ShipTypeToStr(ship->shiptype));
            clCommandMessage(warningmsg);
        }
#endif
    }
}

static MissionEnum spRequestedCampaign=MISSION_ENUM_NOT_INITIALISED;
void spRequestNewCampaign(MissionEnum mission){spRequestedCampaign=mission;}
bool32 spCataclysmCampaignRequested(void){return spRequestedCampaign==MISSION_CATA_1_HIIGARA;}
void singlePlayerInit(void)
{
    if (singlePlayerGame)
    {
        if(spRequestedCampaign==MISSION_CATA_1_HIIGARA){
            warpLevel=0;spSetCurrentMission(spRequestedCampaign);
            spRequestedCampaign=MISSION_ENUM_NOT_INITIALISED;
        }
        else if (spMapEditorBoot && spMapEditorMission != MISSION_ENUM_NOT_INITIALISED)
        {
            /* Reuse the existing developer warp boot path for editor loads.
               Later campaign missions expect a carried-over player mothership/fleet;
               a cold levelInit() would otherwise leave KAS without that baseline. */
            warpLevel = (spMapEditorMission > MISSION_1_KHARAK_SYSTEM) ? (sdword)spMapEditorMission : 0;
            spSetCurrentMission(spMapEditorMission);
        }
        else
        {
            warpLevel = WarpToLevelEnabled();

            if (warpLevel)
            {
                singlePlayerGameInfo.currentMission = warpLevel;
            }
            else
            {
                singlePlayerGameInfo.currentMission = missionSequence[singlePlayerCurrentMissionIndex];
            }
        }
    }

    singlePlayerGameInfo.hyperspaceState = NO_HYPERSPACE;
    singlePlayerGameInfo.resourceUnitsCollected = 0;
    singlePlayerGameInfo.giveComputerFleetControl = FALSE;
    singlePlayerGameInfo.asteroid0sCanMove = FALSE;
    singlePlayerGameInfo.hyperspaceFails = FALSE;
    singlePlayerGameLoadNewLevelFlag = FALSE;

    singlePlayerGameInfo.playerCanHyperspace = FALSE;
    smUpdateHyperspaceStatus(FALSE);

    listInit(&singlePlayerGameInfo.ShipsInHyperspace);
    growSelectInit(&singlePlayerGameInfo.ShipsToHyperspace);

    if (singlePlayerGame)
    {
        objectiveStartup();
        kasInit();
    }

    HYPERSPACE_FARCLIPPLANESQR = HYPERSPACE_FARCLIPPLANE * HYPERSPACE_FARCLIPPLANE;

    HYPERSPACE_DECELERATE_DIST = 0.5f * HYPERSPACE_DECELERATION * HYPERSPACE_DECELERATE_TIME*HYPERSPACE_DECELERATE_TIME;
    HYPERSPACE_DECELERATE_INITIAL_VEL = HYPERSPACE_DECELERATION * HYPERSPACE_DECELERATE_TIME;
    dbgAssertOrIgnore(HYPERSPACE_DECELERATE_DIST < HYPERSPACE_FARCLIPPLANE);
    HYPERSPACE_WHIPTOWARDSDIST = HYPERSPACE_FARCLIPPLANE - HYPERSPACE_DECELERATE_DIST;
    dbgAssertOrIgnore(HYPERSPACE_DECELERATE_INITIAL_VEL < HYPERSPACE_WHIP_VELOCITY);
}

static udword spLockoutFlags = 0;

void spMainScreen(void)
{
    if (smSensorsActive)
    {
        smSensorsCloseForGood();
    }
    cmCloseIfOpen();
    rmCloseIfOpen();
    lmCloseIfOpen();
    feAllMenusDelete();                                     //make sure no menus stay up during NIS
    tbForceTaskbar(FALSE);                                  //make sure taskbar is down during NIS
}

void spLockout(udword flags)
{
    spLockoutFlags = flags;
//comment out the rest of this function to use NIS debugging keys
#if NIS_PRINT_INFO
    if (nisNoLockout)
    {
        return;
    }
#endif
    if (flags & SPLOCKOUT_DESELECT)
    {
        selSelectNone();
    }

    smSensorsDisable = TRUE;
    tbDisable = TRUE;
    if (flags & SPLOCKOUT_MR)
    {
        mrDisable();
    }
    if (flags & SPLOCKOUT_MOUSE)
    {
        mouseDisable();
    }
}

void spMainScreenAndLockout(udword flags)
{
    spMainScreen();
    spLockout(flags);
}

void spUnlockout(void)
{
    if (!cataCampaignLockoutPreserved())
    {
        spUnlockoutFromScript();
    }
}

void spUnlockoutFromScript(void)
{
//comment out the rest of this function to use NIS debugging keys
    smSensorsDisable = FALSE;
    tbDisable = FALSE;
    if (spLockoutFlags & SPLOCKOUT_DESELECT)
    {
        bitClear(spLockoutFlags,SPLOCKOUT_DESELECT);
    }
    if (spLockoutFlags & SPLOCKOUT_MR)
    {
        mrEnable();
        bitClear(spLockoutFlags,SPLOCKOUT_MR);
    }
    if (spLockoutFlags & SPLOCKOUT_MOUSE)
    {
        mouseEnable();
        bitClear(spLockoutFlags,SPLOCKOUT_MOUSE);
    }
}

void spHyperspaceButtonPushed(void)
{
    dbgAssertOrIgnore(singlePlayerGame);

    if (!singlePlayerGameInfo.playerCanHyperspace && !hyperspaceOverride)
    {
        return;
    }

    if (singlePlayerGameInfo.hyperspaceState == NO_HYPERSPACE &&
        hwIsCataclysmMission(spGetCurrentMission()) &&
        !cataCampaignCanLoadMission(spGetNextMission()))
    {
        char message[MAX_MESSAGE_LENGTH];
        int destination = hwCataclysmMissionNumber(spGetNextMission());
        hyperspaceOverride = FALSE;
        if (destination)
            snprintf(message, sizeof(message), "Cataclysm Mission %d is unavailable in this build.", destination);
        else
            snprintf(message, sizeof(message), "The next Cataclysm mission is unavailable.");
        clCommandMessage(message);
        return;
    }

    hyperspaceOverride = FALSE;

    singlePlayerGameInfo.playerCanHyperspace = FALSE;
    smUpdateHyperspaceStatus(FALSE);

    if (singlePlayerGameInfo.hyperspaceState != NO_HYPERSPACE)
    {
        return;
    }

    if (universe.curPlayerPtr->PlayerMothership == NULL)
    {
        return;
    }

    if (universePause)
    {
        universePause = FALSE;      // unpause game
    }

    ccFocusOnMyMothership(&universe.mainCameraCommand);

    singlePlayerGameInfo.hyperspaceState = HYPERSPACE_WAITINGROLLCALL;
    singlePlayerGameInfo.oldAutoLaunch = universe.curPlayerPtr->autoLaunch;     // restore autolaunch flag after hyperspace
    clAutoLaunch(FALSE,universe.curPlayerIndex);
    TellShipsToDockForHyperspace();
    TellHyperspacingShipsToReady();
    spMainScreenAndLockout(SPLOCKOUT_MR);

    HyperspaceRollCallBegin(ghMainRegion,0,0,0);

    if (spCollectResourcesAtEndOfMission) {
        SelectCommand *playerFleet = selectAllPlayersShips(universe.curPlayerPtr);

        // player must have a resource collector available
        if (ShiptypeInSelection(playerFleet, ResourceCollector)) {
            SelectCommand *shipsRemaining = shipLinkedListAsSelectCommand(&universe.ShipList, "remaining ships");

            MakeShipsNotIncludeTheseShips(shipsRemaining, playerFleet);          // = enemy ships remaining
            MakeShipsOnlyFollowConstraints(shipsRemaining, aiuIsShipDangerous);  // = offensive enemy ships remaining

            // player must have eliminated all offensive enemy vessels to harvest automatically safely
            if (shipsRemaining->numShips == 0) {
                sdword resourcesLeft = NumberOfEasilyAccesibleRUs(NULL);

                if (resourcesLeft > 0) {
                    char *resources_collected_strings[] = {
                        "Resources collected",
                        "Ressources collectï¿½es",
                        "Ressourcen gesammelt",
                        "Los recursos recaudados",
                        "Le risorse raccolte",
                    };

                    universe.curPlayerPtr->resourceUnits += resourcesLeft;

                    kasfLocationCard(5000, resources_collected_strings[strCurLanguage]);
                }
            }

            memFree(shipsRemaining);
        }

        memFree(playerFleet);
    }
}

void spTaskBarHyperspaceCB(struct taskbutton *button, ubyte *userData)
{
    spHyperspaceButtonPushed();
}

void singlePlayerPostInit(bool32 loadingSaveGame)
{
    if (!loadingSaveGame)
    {
        if (spGetCurrentMission() == MISSION_1_KHARAK_SYSTEM)
        {
            // doing this using relative missions probably doesn't make much
            // sense but I'm doing it anyway for consistency
            animAviPlay(spGetPreviousMission(), spGetCurrentMission());
        }
    }
    //hyperspacetbbutton = tbButtonCreate("Hyperspace",spTaskBarHyperspaceCB,(ubyte *)0x00,0);
    //tbButtonListRefresh();
}

void singlePlayerClose(void)
{
    //dbgAssertOrIgnore(hyperspacetbbutton);
    //tbButtonDelete(hyperspacetbbutton);
    tbButtonListRefresh();

    kasClose();

    if (spHyperspaceRollCallHandle)
    {
        feScreensDelete(spHyperspaceRollCallHandle);
        spHyperspaceRollCallHandle = NULL;
    }
    smSensorWeirdness = FALSE;
    // turns on Fleet command again, if it's been turned off
    soundEventSetActorFlag(SPEECH_ACTOR_FLEET_COMMAND, TRUE);
#if SP_DEBUGLEVEL2
    mrKASDebugDrawStates = FALSE;
    mrKASDebugDrawTimers = FALSE;
    mrKASDebugDrawVars = FALSE;
    mrKASDebugDrawVolumes = FALSE;
    mrKASSkipFactor = 0;
#endif
}

void singlePlayerSetMissionAttributes(char *directory,char *filename)
{
    singlePlayerGameInfo.onCompleteHyperspace = TRUE;     // default to TRUE
    singlePlayerGameInfo.onLoadPlayNIS = 0;
    singlePlayerGameInfo.onCompletePlayNIS = 0;
    singlePlayerGameInfo.resourceUnitsCollected = 0;
    if (universe.players[0].race == R1)
    {
        universe.players[1].race = R2;              // default to enemy race
    }
    else
    {
        universe.players[1].race = R1;              // default to enemy race
    }
    scriptSet(directory,filename,SinglePlayerScriptTable);

    //reset nebulae
    nebReset();
}

void spCompleteStartingResourceFleetFor(Player *player)
{
    Ship *host=player->PlayerMothership;
    ShipType types[2]={ResourceCollector,ResourceController};
    sdword minimum[2]={3,2},i,n;
    if (hwIsCataclysmMission(spGetCurrentMission()) || !hwMatchPlayerOption(OH_STARTING_RESOURCE_FLEET,opStartingResourceFleet,player->playerIndex) || spMapEditorBootActive() || !host) return;
    /* shiptotals includes ships carried inside factories. This is invoked only
       by fresh mission creation/arrival, never by savegame loading. */
    for (i=0;i<2;++i) {
        ShipStaticInfo *info=GetShipStaticInfoSafe(types[i],player->race);
        if (!info || !bitTest(info->staticheader.infoFlags,IF_InfoLoaded)) continue;
        for (n=player->shiptotals[types[i]];n<minimum[i];++n) {
            Ship *ship=univAddShip(types[i],player->race,&host->posinfo.position,player,0);
            CommandToDo *parade;
            gameStatsAddShip(ship,0);
            unitCapCreateShip(ship,player);
            GroupShipIntoMilitaryParade(&universe.mainCommandLayer,ship,host);
            /* New ships must start at their actual parade berth, rather than
               flying out from the mothership's center. Do not reposition the
               existing fleet or disturb active player orders. */
            parade=GetMilitaryGroupAroundShip(&universe.mainCommandLayer,host);
            setMilitaryParadeShip(parade,ship);
            vecSet(ship->posinfo.velocity,0.0f,0.0f,0.0f);
            vecSet(ship->rotinfo.rotspeed,0.0f,0.0f,0.0f);
        }
    }
}

void singlePlayerLevelLoaded(void)
{
    HorseRaceLoadingTask("Applying persistent fleet formations");
    /* Reload the authored template before assigning newly created berths. */
    paradeCampaignLoaded();
    /* During a campaign jump the carried mothership is still at its previous
       coordinates and is not outside yet. Complete the optional fleet after
       arrival instead; otherwise additions visibly drift and then snap. */
    if (!singlePlayerHyperspacingInto &&
        singlePlayerGameInfo.hyperspaceState == NO_HYPERSPACE)
        spCompleteStartingResourceFleetFor(&universe.players[0]);
    // need to fix up the mission sequence index to match the currentMission
    singlePlayerCurrentMissionIndex
        = convertMissionToSequenceIndex(spGetCurrentMission());
    
    if (spGetCurrentMission() == MISSION_10_SUPER_NOVA_STATION)
    {
        Node *objnode;
        Ship *ship;

        objnode = universe.ShipList.head;
        while (objnode != NULL)
        {
            ship = (Ship *)listGetStructOfNode(objnode);
            objnode = objnode->next;
            dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

            if ((ship->playerowner->playerIndex == 1) && (ship->shiptype == Carrier))
            {
                bitSet(ship->specialFlags2,SPECIAL_2_DontPlowThroughEnemyShips);
            }
        }
    }
}

void CleanupDamageEffects(void)
{
    InsideShip* insideShip;
    Ship* ship;
    Node* node = singlePlayerGameInfo.ShipsInHyperspace.head;

    while (node != NULL)
    {
        insideShip = (InsideShip*)listGetStructOfNode(node);
        ship = insideShip->ship;
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);
        node = node->next;

        dmgForgetEffects(ship);
    }
}

void CleanupHyperspacingShip(Ship *ship)
{
    dbgAssertOrIgnore(ship->shipSinglePlayerGameInfo);
    ship->shipSinglePlayerGameInfo->shipHyperspaceState = SHIPHYPERSPACE_NONE;
}

void CleanupHyperspacingShipsThatDidntHyperspace(void)
{
    Node *objnode;
    Ship *ship;

    objnode = universe.ShipList.head;
    while (objnode != NULL)
    {
        ship = (Ship *)listGetStructOfNode(objnode);
        objnode = objnode->next;
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if ((!cataShipSkipFleetOrders(ship) && allianceIsShipAlly(ship,universe.curPlayerPtr)) && !(ship->flags & SOF_Disabled))
        {
            if (ShipCanMakeHyperspace(ship))
            {
                CleanupHyperspacingShip(ship);
            }
        }
    }
}

void CleanupHyperspacingShips(bool32 FreeShips,bool32 cleanupAllPlayersShips)
{
    InsideShip *insideShip;
    Ship *ship;
    Node *node = singlePlayerGameInfo.ShipsInHyperspace.head;
    Node *deletenode;

    while (node != NULL)
    {
        insideShip = (InsideShip *)listGetStructOfNode(node);
        ship = insideShip->ship;
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);
        deletenode = node;
        node = node->next;

        if (cleanupAllPlayersShips || (!cataShipSkipFleetOrders(ship) && allianceIsShipAlly(ship,universe.curPlayerPtr)))
        {
            listDeleteNode(deletenode);     // put before so univFreeShipContents doesn't try to delete this twice
            if ((FreeShips) && (ship->shipSinglePlayerGameInfo->shipHyperspaceState == SHIPHYPERSPACE_GONE))
            {
                univFreeShipContents(ship);
                memFree(ship);
            }
            else
            {
                CleanupHyperspacingShip(ship);
            }
        }
    }

    if (singlePlayerGameInfo.hyperspaceFails)
    {
        CleanupHyperspacingShipsThatDidntHyperspace();
    }
}

void singlePlayerShipDied(Ship *ship)
{
    growSelectRemoveShip(&singlePlayerGameInfo.ShipsToHyperspace,ship);

    if (singlePlayerGameInfo.ShipsInHyperspace.num)
    {
        InsideShip *insideShip;
        Ship *checkship;
        Node *node = singlePlayerGameInfo.ShipsInHyperspace.head;

        while (node != NULL)
        {
            insideShip = (InsideShip *)listGetStructOfNode(node);
            checkship = insideShip->ship;
            dbgAssertOrIgnore(checkship->objtype == OBJ_ShipType);

            if (checkship == ship)
            {
                listDeleteNode(node);
                break;
            }

            node = node->next;
        }
    }
}

void singlePlayerGameCleanup(void)
{
    cataCampaignClearCheckpoint();
    if (!singlePlayerGame)
    {
        CleanupHyperspacingShips(TRUE,TRUE);
        return;
    }

    // delete all objectives
    objectiveShutdown();

    // remove ship lists, paths, volumes, etc.
    if (singlePlayerGameLoadNewLevelFlag && hwIsCataclysmMission(spGetCurrentMission()))
        kasLabelledEntitiesResetForHandoff(cataCampaignKeepHandoffVariable);
    else
        kasLabelledEntitiesDestroy();

    pingAllPingsDelete();

    if (singlePlayerGameLoadNewLevelFlag)
    {
        return;
    }

    spUnlockout();

    CleanupHyperspacingShips(TRUE,TRUE);

    if (singlePlayerGameInfo.hyperspaceState != NO_HYPERSPACE)
    {
        if (spHyperspaceRollCallScreen != NULL)
        {
            feScreenDelete(spHyperspaceRollCallScreen);
            spHyperspaceRollCallScreen = NULL;
        }

        ccClearModeFlag(&universe.mainCameraCommand,
            CCMODE_LOCK_OUT_USER_INPUT |
            CCMODE_FOCUS_CHANGES_LOOKATPOINT_ONLY |
            CCMODE_FOCUS_CHANGES_NOTHING);

        mrWhiteOut = FALSE;
        mrWhiteOutT = 0.0f;
    }
}

void UpdateMidLevelHyperspacingShips(void)
{
    bool32 addedShipToHyperspace = FALSE;
    sdword i;

    // update any mid-level hyperspacing away ships
    for (i=0;i<singlePlayerGameInfo.ShipsToHyperspace.selection->numShips; )
    {
        Ship *ship = singlePlayerGameInfo.ShipsToHyperspace.selection->ShipPtr[i];
        if ((cataShipIsAttachedComponent(ship) && !ship->shiplink.belongto) ||
            UpdateHyperspacingShip(ship,TRUE))
        {
            addedShipToHyperspace = TRUE;
            growSelectRemoveShipIndex(&singlePlayerGameInfo.ShipsToHyperspace,i);   // deliberate don't increment i
        }
        else
        {
            i++;
        }
    }

    // update any mid-level hyperspacing in ships
    {
        Node *node = singlePlayerGameInfo.ShipsInHyperspace.head;
        Node *nextnode;
        InsideShip *insideShip;
        Ship *ship;

        while (node != NULL)
        {
            insideShip = (InsideShip *)listGetStructOfNode(node);
            ship = insideShip->ship;
            dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);
            nextnode = node->next;

            if ((ship->attributes & ATTRIBUTES_DeleteAfterHSOut) && (ship->flags & SOF_Hyperspace))
            {
                ship->howDidIDie = DEATH_Left_Behind_At_Hyperspace;
                univDeleteWipeInsideShipOutOfExistence(ship);   // will wipe out of ShipsInHyperspace list
            }
            else if (ship->shipSinglePlayerGameInfo->midlevelHyperspaceIn)
            {
                if (UpdateArrivingShip(ship,&ship->shipSinglePlayerGameInfo->midlevelHyperspaceTo,TRUE))
                {
                    ship->shipSinglePlayerGameInfo->midlevelHyperspaceIn = FALSE;
                    CleanupHyperspacingShip(ship);
                    cataCampaignShipArrived(ship);
                    listDeleteNode(node);
                }
            }

            node = nextnode;
        }
    }
}

// Mission 7's Events FSM can leave Engage when an objective briefing is replayed.
// Deliver the mandatory failed-jump transition independently of that state and
// of Tutor's small, transient UI-message queue. AIVars already persist in saves;
// do not change the mission function table or any serialized structure layout.
bool32 singlePlayerMissionEventsUpdate(struct AITeam *team)
{
    AIVar *pending;
    AIVar *handled;
    Objective *hyperspace;
    Objective *defend;

    if (!singlePlayerGame ||
        singlePlayerGameInfo.currentMission != MISSION_7_THE_GARDENS_OF_KADESH ||
        strcmp(team->kasFSMName, "Events") != 0)
    {
        return FALSE;
    }

    pending = aivarFind("M07HyperspaceFailurePending");
    handled = aivarFind("M07HyperspaceFailureHandled");

    // Recover old saves made after the failed jump but before its briefing.
    // ContinueProtecting removes Hyperspace and recreates DefendFleet incomplete;
    // the later successful-exit states must never replay this first failure.
    hyperspace = objectiveFind("Hyperspace");
    defend = objectiveFind("DefendFleet");
    if (!pending && !handled && hyperspace && defend && defend->status &&
        singlePlayerGameInfo.hyperspaceState == NO_HYPERSPACE &&
        singlePlayerGameInfo.hyperspaceSubState == LOCKED_FOCUS_FOR_HOP &&
        singlePlayerGameInfo.hyperspaceTimeStamp > 0.0f &&
        !singlePlayerGameInfo.hyperspaceFails &&
        !singlePlayerGameInfo.playerCanHyperspace &&
        (strcmp(team->kasStateName, "Engage") == 0 ||
         strcmp(team->kasStateName, "NullState") == 0))
    {
        pending = aivarCreate("M07HyperspaceFailurePending");
        aivarValueSet(pending, TRUE);
    }

    if (!pending || !aivarValueGet(pending))
    {
        return FALSE;
    }
    if (!handled || !aivarValueGet(handled))
    {
        if (!handled)
        {
            handled = aivarCreate("M07HyperspaceFailureHandled");
        }
        aivarValueSet(handled, TRUE);
        kasJump("HyperdriveFail", Init_Mission07_Events_HyperdriveFail,
                Watch_Mission07_Events_HyperdriveFail);
        return TRUE;
    }
    if (strcmp(team->kasStateName, "ContinueProtecting") == 0)
    {
        aivarValueSet(pending, FALSE);
    }
    // While the failure dialogue plays, don't let objective-click briefings
    // replace it. The normal state watcher still runs and resumes the mission.
    return TRUE;
}

static void singlePlayerPlayQueuedNislet(AIVar *request)
{
    sdword number;
    char *nis, *script;
    hvector startpoint;

    if (!request || singlePlayerCataclysmPrologue())
        return;

    number = aivarValueGet(request);
    if (number != 0 && singlePlayerNISletNamesGet(&nis, &script, number))
    {
        GetStartPointPlayer(&startpoint);
        singlePlayerStartNis(nis, script, FALSE, &startpoint);
    }
    aivarDestroy(request);
}

static void spStartCataclysmSeparation(void)
{
    hvector startpoint;
    char *nis, *script;
    bool32 centre;

    GetStartPointPlayer(&startpoint);
    singlePlayerNISNamesGet(&nis, &script, &centre, 2);
    singlePlayerStartNis(nis, script, centre, &startpoint);
    nisEnterCataclysmSeparation();
}

void singlePlayerReplayCheckpointIntro(const char *filename)
{
    const char *name = filename;
    const char *separator;

    if (spGetCurrentMission() != MISSION_CATA_4_TEL_SECTOR || !filename ||
        singlePlayerGameInfo.hyperspaceState != NO_HYPERSPACE)
        return;
    while ((separator = strpbrk(name, "\\/")) != NULL)
        name = separator + 1;
    /* KAS writes this exact start checkpoint. Manual saves should resume
       directly, even if their saved restart point refers to the checkpoint. */
    if (strcasecmp(name, "04 - Deep Space (Tel Sector)"))
        return;

    animAviPlay(MISSION_CATA_3_ECCLESIAM, MISSION_CATA_4_TEL_SECTOR);
    spStartCataclysmSeparation();
}

void singlePlayerPrepareMissionIntro(void)
{
    if (spGetCurrentMission() == MISSION_CATA_1_HIIGARA)
    {
        char *nis, *script;
        bool32 centre;
        hvector origin = {0.0f, 0.0f, 0.0f, 0.0f};
        if (aivarFindAnyFSM("PlayNislet") &&
            fileExists("Cataclysm\\nis\\n01.nis", 0) &&
            fileExists("Cataclysm\\nis\\n01.script", 0) &&
            fileExists("Cataclysm\\BTG\\NIS01.btg", 0))
        {
            singlePlayerNISNamesGet(&nis, &script, &centre, 1);
            singlePlayerStartNis(nis, script, centre, &origin);
            nisEnterCataclysmPrologue();
            return;
        }
        singlePlayerPlayQueuedNislet(aivarFindAnyFSM("PlayNislet"));
    }
}

void singlePlayerGameUpdate(void)
{
    AIVar *tgui;
    AIVar *nisVariable = aivarFindAnyFSM("PlayNis");
    AIVar *nisletVariable = aivarFindAnyFSM("PlayNislet");
    sdword value;
    static real32 hyperspaceStartTime;
    static sdword mission7LoggedState = -1;
    static real32 mission7NextLogTime = 0.0f;

    if (singlePlayerGameInfo.currentMission == MISSION_7_THE_GARDENS_OF_KADESH ||
        singlePlayerGameInfo.hyperspaceState != NO_HYPERSPACE)
    {
        if (mission7LoggedState != singlePlayerGameInfo.hyperspaceState ||
            universe.totaltimeelapsed >= mission7NextLogTime)
        {
            AIPlayer *missionAI = universe.players[1].aiPlayer;
            Node *node;
            sdword i;
            sdword reported = 0;
            HW_DIAG_FPRINTF(stderr, "[Mission7Hyperspace] time=%.2f state=%d substate=%d docked=%d remaining=%d fails=%d allowed=%d pending=%d handled=%d\n",
                   universe.totaltimeelapsed, singlePlayerGameInfo.hyperspaceState,
                   singlePlayerGameInfo.hyperspaceSubState,
                   singlePlayerGameInfo.rollcallShipsDocked,
                   singlePlayerGameInfo.rollcallShipsRemaining,
                   singlePlayerGameInfo.hyperspaceFails,
                   singlePlayerGameInfo.playerCanHyperspace,
                   aivarValueGet(aivarFind("M07HyperspaceFailurePending")),
                   aivarValueGet(aivarFind("M07HyperspaceFailureHandled")));
            if (missionAI)
            {
                for (i = 0; i < missionAI->teamsUsed; i++)
                {
                    AITeam *team = missionAI->teams[i];
                    if (strcmp(team->kasFSMName, "Events") == 0)
                        HW_DIAG_FPRINTF(stderr, "[Mission7Hyperspace] Events state=%s tutorial=%d\n",
                                team->kasStateName, tutorial);
                }
            }
            if (singlePlayerGameInfo.hyperspaceState != NO_HYPERSPACE)
            {
                HW_DIAG_FPRINTF(stderr, "[Hyperspace] mission=%d state=%d substate=%d remaining=%d\n",
                        singlePlayerGameInfo.currentMission, singlePlayerGameInfo.hyperspaceState,
                        singlePlayerGameInfo.hyperspaceSubState, singlePlayerGameInfo.rollcallShipsRemaining);
                for (node = universe.ShipList.head; node && reported < 32; node = node->next)
                {
                    Ship *ship = listGetStructOfNode(node);
                    ShipSinglePlayerGameInfo *info = ship->shipSinglePlayerGameInfo;
                    if (!allianceIsShipAlly(ship, universe.curPlayerPtr))
                        continue;
                    HW_DIAG_FPRINTF(stderr, "[Mission7HyperspaceShip] id=%u type=%s flags=%08x special=%08x canJump=%d phase=%d window=%u clip=%.3f delta=%.5f\n",
                            ship->shipID.shipNumber, ShipTypeToStr(ship->shiptype),
                            ship->flags, ship->specialFlags, ShipCanMakeHyperspace(ship) != 0,
                            info ? info->shipHyperspaceState : -1,
                            info ? info->hsState : 0,
                            info ? info->clipt : 0.0f, info ? info->cliptDelta : 0.0f);
                    reported++;
                }
                // The first 32 entries can miss a large fleet's lone blocker.
                for (node = universe.ShipList.head; node; node = node->next)
                {
                    Ship *ship = listGetStructOfNode(node);
                    Ship *mother = universe.curPlayerPtr->PlayerMothership;
                    vector heading, target, up;
                    CommandToDo *command;
                    if (!mother || ship == mother || !allianceIsShipAlly(ship, universe.curPlayerPtr) ||
                        (ship->flags & SOF_Disabled) || ship->shiptype == CryoTray || ship->shiptype == Probe)
                        continue;
                    matGetVectFromMatrixCol3(heading, ship->rotinfo.coordsys);
                    matGetVectFromMatrixCol3(target, mother->rotinfo.coordsys);
                    matGetVectFromMatrixCol1(up, ship->rotinfo.coordsys);
                    if (ShipCanMakeHyperspace(ship) && vecDotProduct(heading, target) >= HYPERSPACE_HEADINGACCURACY &&
                        (up.z >= HYPERSPACE_HEADINGACCURACY || ship->dontrotateever))
                        continue;
                    command = getShipAndItsCommand(&universe.mainCommandLayer, ship);
                    HW_DIAG_FPRINTF(stderr, "[HyperspaceBlocker] id=%u type=%s race=%d capital=%d special=%08x heading=%.5f up=%.5f order=%d\n",
                            ship->shipID.shipNumber, ShipTypeToStr(ship->shiptype), ship->shiprace,
                            ShipCanHyperspace(ship) != 0, ship->specialFlags,
                            vecDotProduct(heading, target), up.z, command ? command->ordertype.order : -1);
                }
            }
            mission7LoggedState = singlePlayerGameInfo.hyperspaceState;
            mission7NextLogTime = universe.totaltimeelapsed + 10.0f;
        }
    }
    else
    {
        mission7LoggedState = -1;
        mission7NextLogTime = 0.0f;
    }

    //play an nis when the time is right
    if (nisVariable)
    {
        value = aivarValueGet(nisVariable);
        if (value != 0)
        {
            hvector startpoint;
            char *nis, *script;
            bool32 centre;

            GetStartPointPlayer(&startpoint);
            singlePlayerNISNamesGet(&nis, &script, &centre, value);
            singlePlayerStartNis(nis, script, centre, &startpoint);
        }
        aivarDestroy(nisVariable);
    }

    singlePlayerPlayQueuedNislet(nisletVariable);

    //pause or unpause the NIS task.  This has to be called from within a task,
    //not the loading code, in case the player alt-tabs during loading.
    //Can you think of a better spot for it?
    nisTaskPauseOrResume();

    UpdateMidLevelHyperspacingShips();

    paradeCampaignUpdate();

    if (universe.curPlayerPtr->PlayerMothership == NULL)
    {
        if (singlePlayerGameInfo.hyperspaceState == HYPERSPACE_WAITINGROLLCALL)
        {
            spAbortHyperspaceCB(NULL,NULL);
        }
        return;
    }


    tgui = aivarFind("Traders.PopUpGUI");
    if (tgui)
    {
        if (tgui->value)
        {
            tgui->value = 0;
            tmTradeBegin(ghMainRegion, 0, 0, 0);
        }
    }

    switch (singlePlayerGameInfo.hyperspaceState)
    {
        case HYPERSPACE_WAITINGROLLCALL:
            spRetryStrandedRollCallShips();
            CalculateRollCall();
            OrientHyperspacingShips();
            if (singlePlayerGameInfo.rollcallShipsRemaining == 0)
            {
                if (spHyperspaceRollCallScreen != NULL)
                {
                    feScreenDelete(spHyperspaceRollCallScreen);
                    spHyperspaceRollCallScreen = NULL;
                }

                //spHyperspaceCommence();   // moved code from this function to here
//              singlePlayerGameInfo.hyperspaceState = HYPERSPACE_SHIPSLEAVING;
                singlePlayerGameInfo.hyperspaceState = HYPERSPACE_WAITINGFORFLEETCOMMAND;
                singlePlayerGameInfo.hyperspaceSubState = FOCUSING_ON_MOTHERSHIP;
                singlePlayerGameInfo.hyperspaceTimeStamp = universe.totaltimeelapsed; // + HYPERSPACE_WAIT_FOR_MOTHERSHIPFOCUS_TIME;
                speechEventFleet(STAT_F_Hyper_TakingOff, 0, universe.curPlayerIndex);
                // this isn't the nicest way to do this, but it works.  I'd rather write a callback for this
                hyperspaceStartTime = universe.totaltimeelapsed + SPEECH_HYPERSPACE_DELAY;
//                soundEventStopTrack(SongNumber, SPEECH_HYPERSPACE_DELAY + 1.5f);
            }
            break;

        case HYPERSPACE_WAITINGFORFLEETCOMMAND:
            // this isn't the nicest way to do this, but it works.  I'd rather write a callback for this
            if (universe.totaltimeelapsed >= hyperspaceStartTime)
            {
                singlePlayerGameInfo.hyperspaceState = HYPERSPACE_SHIPSLEAVING;
            }
            break;

        case HYPERSPACE_SHIPSLEAVING:
            if (singlePlayerGameInfo.hyperspaceSubState == FOCUSING_ON_MOTHERSHIP)
            {
                bool32 shipsoriented = OrientHyperspacingShips();
                if ((universe.totaltimeelapsed >= singlePlayerGameInfo.hyperspaceTimeStamp) && (shipsoriented))
                {
                    CalculateHyperspaceTimesForShips();
                    singlePlayerGameInfo.hyperspaceSubState = LOCKED_FOCUS_FOR_HOP;
                    tutGameMessage("Game_BeginHyperspace");
//                    ccSetModeFlag(&universe.mainCameraCommand, CCMODE_FOCUS_CHANGES_NOTHING);
//                    spSavedCameraYet = FALSE;
                    if (!singlePlayerGameInfo.hyperspaceFails)
                    {
                        soundEvent(universe.curPlayerPtr->PlayerMothership, Ship_SinglePlayerHyperspace);
                        soundEventStopTrack(musicEventCurrentTrack(), 1.5f);
                    }
                }

            }
            else if (singlePlayerGameInfo.hyperspaceSubState == LOCKED_FOCUS_FOR_HOP)
            {
                if (UpdateHyperspacingShips())
                {
                    if (singlePlayerGameInfo.hyperspaceFails)
                    {
                        singlePlayerGameInfo.hyperspaceState = HYPERSPACE_FAILED;
                        goto hyperspacefailed;
                    }

                    // all ships have hyperspaced out.
                    spBinkPlay = TRUE;
                    singlePlayerGameInfo.hyperspaceState = HYPERSPACE_WHITEOUT;
                    singlePlayerGameInfo.hyperspaceTimeStamp = universe.totaltimeelapsed + HYPERSPACE_WHITEOUTTIME;

                    speechEventStopAll(0.5f);

                    // screen should fade out
                    mrWhiteOut = TRUE;
                    mrWhiteOutT = 1.0f;

                    // save camera
                    //if (!spSavedCameraYet)
                    //{
                    //    Ship* mo = universe.curPlayerPtr->PlayerMothership;
//                        spSavedCamera = universe.mainCameraCommand.currentCameraStack->remembercam;
  //                      vecSubFrom(spSavedCamera.eyeposition, mo->posinfo.position);
    //                    vecSubFrom(spSavedCamera.lookatpoint, mo->posinfo.position);
                        //spSavedCameraYet = TRUE;
                    //}
                }
            }
            break;

        case HYPERSPACE_WHITEOUT:
            if (universe.totaltimeelapsed >= singlePlayerGameInfo.hyperspaceTimeStamp)
            {
                if (hwIsCataclysmMission(spGetCurrentMission()) &&
                    !cataCampaignCanLoadMission(spGetNextMission()))
                {
                    spBinkPlay = FALSE;
                    mrWhiteOut = FALSE;
                    singlePlayerMissionCompleteCB();
                    break;
                }
                // playback level transition animatic
                if (spBinkPlay)
                {
#if defined(HW_GAME_RAIDER_RETREAT)
                    //no animatic between Missions 4 and 5 and thereafter
                    if (spGetCurrentMission() < MISSION_4_GREAT_WASTELANDS_TRADERS)
#endif
                    {
                        animAviPlay(spGetCurrentMission(), spGetNextMission());
                    }
                    
// was: HW_COMPUTER_GAMING_WORLD_DEMO but the standard demo
// had a short single player campaign surely? If not get rid of this
#ifdef HW_GAME_DEMO
                    if (spGetCurrentMission() == MISSION_2_OUTSKIRTS_OF_KHARAK_SYSTEM)
                    {
                        universe.quittime = universe.totaltimeelapsed;
                        utyPlugScreens = TRUE;
                    }
#elif defined(HW_GAME_RAIDER_RETREAT)
                    if (spGetCurrentMission() == MISSION_5B_TURANIC_RAIDER_PLANETOID)
                    {
                        universe.quittime = universe.totaltimeelapsed;
                        utyPlugScreens = TRUE;
                    }
#else
                    if (spGetCurrentMission() == MISSION_16_HIIGARA)
                    {
                        universe.quittime = universe.totaltimeelapsed;
                        utyCreditsSequence = TRUE;
                    }
#endif
                    spBinkPlay = FALSE;
                    mrWhiteOut = FALSE;
                }
                else
                {

                    // clear damage effects from ships
                    CleanupDamageEffects();

                    // rebuild level now
                    singlePlayerGameLoadNewLevelFlag = TRUE;
                    singlePlayerHyperspacingInto = TRUE;
//                    singlePlayerGameInfo.hyperspaceState = HYPERSPACE_SHIPSARRIVING;
                    singlePlayerGameInfo.hyperspaceState = HYPERSPACE_LOADDONE;
                }
            }
            break;

        case HYPERSPACE_LOADDONE:
            singlePlayerGameInfo.hyperspaceState = HYPERSPACE_SHIPSARRIVING;
            if (spGetCurrentMission() == MISSION_CATA_4_TEL_SECTOR)
                spStartCataclysmSeparation();
            else
                soundEvent(universe.curPlayerPtr->PlayerMothership, Ship_SinglePlayerHyperspace);
            break;

        case HYPERSPACE_SHIPSARRIVING:
            if (singlePlayerCataclysmSeparationNis())
                break;
            if (UpdateArrivingShips())
            {
                // all ships have arrived and are in starting position
                singlePlayerHyperspacingInto = FALSE;
                singlePlayerGameInfo.hyperspaceState = NO_HYPERSPACE;
                if (hwIsCataclysmMission(spGetCurrentMission()))
                    spRestoreCataclysmArrivalParade();
                CleanupHyperspacingShips(FALSE,FALSE);

                spCompleteStartingResourceFleetFor(&universe.players[0]);

                //ccClearModeFlag(&universe.mainCameraCommand,CCMODE_LOCK_OUT_USER_INPUT);

//                ccFocusOnFleetSmooth(&universe.mainCameraCommand);
                spUnlockout();

                clMissionStartLaunch(universe.curPlayerPtr,
                    singlePlayerGameInfo.oldAutoLaunch, opMissionStartLaunch);

                if (singlePlayerGameInfo.onLoadPlayNIS <= 0)
                {
                    soundEventPlayMusic(SongNumber);
                }

                if (hwIsCataclysmMission(spGetCurrentMission()))
                    /* Cataclysm registered its callbacks during the level load. */
                    cataCampaignShipArrived(universe.players[0].PlayerMothership);
                else
                    singlePlayerKasMissionStart(spGetCurrentMission());

                aiplayerGameStart(universe.players[1].aiPlayer);

                if (singlePlayerGameInfo.onLoadPlayNIS > 0)
                {
                    hvector startpoint;
                    char *nis, *script;
                    bool32 centre;

                    GetStartPointPlayer(&startpoint);
                    singlePlayerNISNamesGet(&nis, &script, &centre, singlePlayerGameInfo.onLoadPlayNIS);
                    singlePlayerStartNis(nis, script, centre, &startpoint);
                }
            }
            break;
hyperspacefailed:
        case HYPERSPACE_FAILED:
            {
                // all ships have arrived and are in starting position
                singlePlayerGameInfo.hyperspaceState = NO_HYPERSPACE;
                CleanupHyperspacingShips(FALSE,FALSE);

                spUnlockout();

                //launch all necessary ships first
                LaunchAllInternalShipsOfPlayerThatMustBeLaunched(universe.curPlayerPtr);

                clAutoLaunch(singlePlayerGameInfo.oldAutoLaunch,universe.curPlayerIndex);

                tutGameMessage("Game_HyperspaceFailed");
                if (singlePlayerGameInfo.currentMission == MISSION_7_THE_GARDENS_OF_KADESH)
                {
                    AIVar *pending = aivarFind("M07HyperspaceFailurePending");
                    if (!pending)
                    {
                        pending = aivarCreate("M07HyperspaceFailurePending");
                    }
                    aivarValueSet(pending, TRUE);
                }
                singlePlayerGameInfo.hyperspaceFails = FALSE;
            }
            break;
            
        default:
            break;
    }
}

static void SetOnMissionCompleteInfo(char *directory,char *field,void *dataToFillIn)
{
    char str[30];
    SinglePlayerGameInfo *info = (SinglePlayerGameInfo *)dataToFillIn;

    RemoveCommasFromString(field);

    sscanf(field,"%d %s",&info->onCompletePlayNIS,str);

    if (strcmp(str,"NOHYPERSPACE") == 0)
    {
        info->onCompleteHyperspace = FALSE;
    }
    else
    {
        info->onCompleteHyperspace = TRUE;
    }
}

void DeleteAllRemainingShips(void)
{
    Ship *ship;
    Node *node = universe.ShipList.head;

    while (node != NULL)
    {
        ship = listGetStructOfNode(node);
        ship->howDidIDie = DEATH_Left_Behind_At_Hyperspace;
        univReallyDeleteThisShipRightNow(ship);

        node = universe.ShipList.head;  // walk the list like this because univReallyDeleteThisShipRightNow is always
                                        // modifying the list of ships as it deletes stuff
    }
}

void DeleteAnyMidLevelHyperspacingShips(void)
{
    Node *node = singlePlayerGameInfo.ShipsInHyperspace.head;
    Node *nextnode;
    InsideShip *insideShip;
    Ship *ship;

    while (node != NULL)
    {
        insideShip = (InsideShip *)listGetStructOfNode(node);
        ship = insideShip->ship;
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);
        nextnode = node->next;

        if (ship->shipSinglePlayerGameInfo->midlevelHyperspaceOut)
        {
            ship->howDidIDie = DEATH_Left_Behind_At_Hyperspace;
            univDeleteWipeInsideShipOutOfExistence(ship);   // will wipe out of ShipsInHyperspace list
        }

        node = nextnode;
    }
}

static void spRestoreCarriedShipIDs(LinkedList *fleet)
{
    Node *node;
    for (node = fleet->head; node; node = node->next)
    {
        Ship *ship = ((InsideShip *)listGetStructOfNode(node))->ship;
        IDToPtrTableAdd(&ShipIDToPtr, ship->shipID.shipNumber, (SpaceObj *)ship);
        if (ship->shipsInsideMe) spRestoreCarriedShipIDs(&ship->shipsInsideMe->insideList);
    }
}

void singlePlayerLoadNewLevel(void)
{
    real32 savephystime = universe.phystimeelapsed;
    real32 savetottime= universe.totaltimeelapsed;
    Ship *mothership = universe.players[0].PlayerMothership;
    const bool32 cataJump = hwIsCataclysmMission(spGetCurrentMission());
    const MissionEnum cataDestination = cataJump ? spGetNextMission() : MISSION_ENUM_NOT_INITIALISED;
    const uword nextShipId = universe.shipNumber;

    if (cataJump && !cataCampaignCanLoadMission(cataDestination))
    {
        singlePlayerGameLoadNewLevelFlag = FALSE;
        singlePlayerMissionCompleteCB();
        return;
    }

    if (cataDestination == MISSION_CATA_4_TEL_SECTOR)
        spJettisonCataclysmLowerDeck(mothership);

    DeleteAllRemainingShips();
    DeleteAnyMidLevelHyperspacingShips();

    rmResetStaticInfo();
    universeReset();
    univupdateReset();
    if (cataJump)
    {
        universe.shipNumber = nextShipId;
        spRestoreCarriedShipIDs(&singlePlayerGameInfo.ShipsInHyperspace);
        spSetCurrentMission(cataDestination);
        cataCampaignResearchStatics(&universe.players[0]);
    }

    universe.phystimeelapsed = savephystime;
    universe.totaltimeelapsed = savetottime;
    universe.players[0].PlayerMothership = mothership;

    // restart computer AI player
    dbgAssertOrIgnore(universe.players[1].aiPlayer == NULL);
    universe.players[1].aiPlayer = aiCurrentAIPlayer = aiplayerInit(&universe.players[1],AI_ADVANCED);
    aiCurrentAIPlayer->primaryEnemyPlayer = &universe.players[0];

    // remove sensor weirdness if it's on
    kasfSensorsWeirdness(FALSE);

    if (!cataJump)
    {
#ifdef HW_BUILD_FOR_DEBUGGING
        if (SINGLEPLAYER_DEBUGLEVEL)
        {
            singlePlayerGameInfo.currentMission = SINGLEPLAYER_DEBUGLEVEL;
            SINGLEPLAYER_DEBUGLEVEL = 0;
        }
        else
#endif
        {
            singlePlayerGameInfo.currentMission = missionSequence[++singlePlayerCurrentMissionIndex];
        }
    }

    singlePlayerGameInfo.giveComputerFleetControl = FALSE;      // reset any computer control
    singlePlayerGameInfo.asteroid0sCanMove = FALSE;

    GetMissionsDirAndFile(spGetCurrentMission()); //what mission file to load?
//... start of crazy starting code from utility.c
    //reset the enemy player's race to the 'opposite' (R1/R2 race)
    universe.players[1].race = (universe.players[0].race == R1) ? R2 : R1;
    //!!! should we reset the other things like RU's and OnMissionLoad stuff?
    horseRaceInit();
    HorseRaceLoadingPhaseBegin(HR_LOAD_PREPARE, "Scanning next mission and carried fleet");
    HorseRaceLoadingRefresh();
    levelPreInit(spMissionsDir,spMissionsFile);                 //see what ships need to be loaded and what ships we can toss
    if (!hrAbortLoadingGame)
        HorseRaceLoadingPhaseComplete(HR_LOAD_PREPARE);

    // pause sound engine
    soundEventPause(TRUE);
    //load in all the ships, register all the textures
    universeStaticInit();

    if (hrAbortLoadingGame)
    {
        goto abortload;
    }

    HorseRaceLoadingPhaseBegin(HR_LOAD_WORLD, "Creating next mission and positioning the fleet");
    HorseRaceLoadingRefresh();

    trailsRecolorize();
    mistrailsRecolorize();

    if (cataJump) spFleetModifier = 0.0f;
    else SetFleetModifier(spGetCurrentMission(), GetFleetStrengthHyperspace);
    levelStartNext(spMissionsDir,spMissionsFile);
    clPresetShipsToPosition(&universe.mainCommandLayer);
    singlePlayerLevelLoaded();
    if (!hrAbortLoadingGame)
        HorseRaceLoadingPhaseComplete(HR_LOAD_WORLD);

    HorseRaceLoadingPhaseBegin(HR_LOAD_EFFECTS, "Resetting effects for the next mission");
    HorseRaceLoadingRefresh();
    etgReloadReset();
    if (!hrAbortLoadingGame)
        HorseRaceLoadingPhaseComplete(HR_LOAD_EFFECTS);

    trRegistryRefresh();                                    //refresh registry - load in all textures
    //if (hrAbortLoadingGame) goto abortload;
    if (!hrAbortLoadingGame)
    {
        HorseRaceLoadingPhaseBegin(HR_LOAD_FINALIZE, "Completing the mission loading handoff");
        HorseRaceLoadingRefresh();
        HorseRaceLoadingTask("Preparing mission sky and lighting");
        HorseRaceLoadingRefreshNow();
        modernMissionBackdropPrepare();
        HorseRaceLoadingTask("Loading Remastered background scene");
        HorseRaceLoadingRefreshNow();
        remasteredBackdropPrepare();
    }

abortload:
    //start the sound engine playing again
    soundEventPause(FALSE);

    if (!hrAbortLoadingGame)
        HorseRaceWarmupScene();
    if (!hrAbortLoadingGame)
        HorseRaceLoadingPhaseComplete(HR_LOAD_FINALIZE);

    horseRaceShutdown();
    //... end of crazy starting code from utility.c

    if (!hrAbortLoadingGame)
    {
        //ccSetModeFlag(&universe.mainCameraCommand,CCMODE_LOCK_OUT_USER_INPUT);

        univUpdateRenderList();

        if (cataDestination != MISSION_CATA_4_TEL_SECTOR)
            CalculateArrivingTimesForShips();
        if (cataJump) singlePlayerKasMissionStart(spGetCurrentMission());
    }

    bobInitProperties();

    singlePlayerGameLoadNewLevelFlag = FALSE;
}

Ship *FindPlayersMothership(Player *player)
{
    Node *objnode;
    Ship *ship;

    objnode = universe.ShipList.head;
    while (objnode != NULL)
    {
        ship = (Ship *)listGetStructOfNode(objnode);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if (ship->playerowner == player)
        {
            if (ship->shiptype == Mothership || ship->shiptype == CataMothership)
            {
                return ship;
            }
        }

        objnode = objnode->next;
    }

    return NULL;
}

SelectCommand *GetAllPlayersShipsExceptMothership(Player *player)
{
    Node *objnode;
    Ship *ship;
    SelectCommand *selection;
    sdword numShips = 0;

    selection = memAlloc(sizeofSelectCommand(universe.ShipList.num),"ToDoSelection",0);

    objnode = universe.ShipList.head;
    while (objnode != NULL)
    {
        ship = (Ship *)listGetStructOfNode(objnode);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if (ship->playerowner == player)
        {
            if (ship->shiptype != Mothership && ship->shiptype != CataMothership && !cataShipSkipFleetOrders(ship))
            {
                selection->ShipPtr[numShips++] = ship;
            }
        }

        objnode = objnode->next;
    }

    selection->numShips = numShips;

    return selection;
}

// temporary hack, primarily for the NIS stuff which has some weird
// array index offsetting based on mission number
udword spOldMissionNumber(MissionEnum missionEnum)
{
    if (hwIsCataclysmMission(missionEnum)) return hwCataclysmMissionNumber(missionEnum);
    udword oldMissionValue = (udword) missionEnum;

    if (missionEnum == MISSION_5B_TURANIC_RAIDER_PLANETOID)
    {
        oldMissionValue = (udword) MISSION_5_GREAT_WASTELANDS_REVENGE;  
    }
    
    return oldMissionValue;
}

void singlePlayerKasMissionStart(MissionEnum mission)
{
    if(mission==MISSION_CATA_1_HIIGARA){
        cataCampaignInitialize();
        kasMissionStart("cata_mission01",cataMission01Init,cataMission01Watch);
        return;
    }
    if (mission == MISSION_CATA_2_OUTSKIRTS)
    {
        cataCampaignInitializeArrival();
        kasMissionStart("cata_mission02", cataMission02Init, cataMission02Watch);
        return;
    }
#if defined(HW_ENABLE_CATA_ORIGINAL_CALLBACKS)
    if (mission == MISSION_CATA_3_ECCLESIAM && cataMission03Ready())
    {
        cataCampaignInitializeArrival();
        kasMissionStart("cata_mission03", cataMission03Init, cataMission03Watch);
        return;
    }
    if (mission == MISSION_CATA_4_TEL_SECTOR && cataMission04Ready())
    {
        cataCampaignInitializeArrival();
        kasMissionStart("cata_mission04", cataMission04Init, cataMission04Watch);
        return;
    }
#endif
    switch (mission)
    {
        case MISSION_1_KHARAK_SYSTEM:              kasMissionStart("mission01",     Init_Mission01,     Watch_Mission01);      break;
        case MISSION_2_OUTSKIRTS_OF_KHARAK_SYSTEM: kasMissionStart("mission02",     Init_Mission02,     Watch_Mission02);      break;
        case MISSION_3_RETURN_TO_KHARAK:           kasMissionStart("mission03",     Init_Mission03,     Watch_Mission03);      break;
        case MISSION_4_GREAT_WASTELANDS_TRADERS:   kasMissionStart("mission04",     Init_Mission04,     Watch_Mission04);      break;
        case MISSION_5B_TURANIC_RAIDER_PLANETOID:  kasMissionStart("mission05_OEM", Init_Mission05_OEM, Watch_Mission05_OEM);  break;
        case MISSION_5_GREAT_WASTELANDS_REVENGE:   kasMissionStart("mission05",     Init_Mission05,     Watch_Mission05);      break;
        case MISSION_6_DIAMOND_SHOALS:             kasMissionStart("mission06",     Init_Mission06,     Watch_Mission06);      break;
        case MISSION_7_THE_GARDENS_OF_KADESH:      kasMissionStart("mission07",     Init_Mission07,     Watch_Mission07);      break;
        case MISSION_8_THE_CATHEDRAL_OF_KADESH:    kasMissionStart("mission08",     Init_Mission08,     Watch_Mission08);      break;
        case MISSION_9_SEA_OF_LOST_SOULS:          kasMissionStart("mission09",     Init_Mission09,     Watch_Mission09);      break;
        case MISSION_10_SUPER_NOVA_STATION:        kasMissionStart("mission10",     Init_Mission10,     Watch_Mission10);      break;
        case MISSION_11_TENHAUSER_GATE:            kasMissionStart("mission11",     Init_Mission11,     Watch_Mission11);      break;
        case MISSION_12_GALACTIC_CORE:             kasMissionStart("mission12",     Init_Mission12,     Watch_Mission12);      break;
        case MISSION_13_THE_KAROS_GRAVEYARD:       kasMissionStart("mission13",     Init_Mission13,     Watch_Mission13);      break;
        case MISSION_14_BRIDGE_OF_SIGHS:           kasMissionStart("mission14",     Init_Mission14,     Watch_Mission14);      break;
        case MISSION_15_CHAPEL_PERILOUS:           kasMissionStart("mission15",     Init_Mission15,     Watch_Mission15);      break;
        case MISSION_16_HIIGARA:                   kasMissionStart("mission16",     Init_Mission16,     Watch_Mission16);      break;

        default:
            dbgFatalf(DBG_Loc, "Unsupported MissionEnum enum: %d", mission);
            break;
    }
}

void *WatchFunctionAddress(MissionEnum mission)
{
    if(mission==MISSION_CATA_1_HIIGARA)return &cataMission01Watch;
    if (mission == MISSION_CATA_2_OUTSKIRTS) return &cataMission02Watch;
#if defined(HW_ENABLE_CATA_ORIGINAL_CALLBACKS)
    if (mission == MISSION_CATA_3_ECCLESIAM) return &cataMission03Watch;
    if (mission == MISSION_CATA_4_TEL_SECTOR && cataMission04Ready()) return &cataMission04Watch;
#endif
    switch (mission)
    {
        case MISSION_1_KHARAK_SYSTEM:              return &Watch_Mission01;
        case MISSION_2_OUTSKIRTS_OF_KHARAK_SYSTEM: return &Watch_Mission02;
        case MISSION_3_RETURN_TO_KHARAK:           return &Watch_Mission03;
        case MISSION_4_GREAT_WASTELANDS_TRADERS:   return &Watch_Mission04;
        case MISSION_5B_TURANIC_RAIDER_PLANETOID:  return &Watch_Mission05_OEM;
        case MISSION_5_GREAT_WASTELANDS_REVENGE:   return &Watch_Mission05;
        case MISSION_6_DIAMOND_SHOALS:             return &Watch_Mission06;
        case MISSION_7_THE_GARDENS_OF_KADESH:      return &Watch_Mission07;
        case MISSION_8_THE_CATHEDRAL_OF_KADESH:    return &Watch_Mission08;
        case MISSION_9_SEA_OF_LOST_SOULS:          return &Watch_Mission09;
        case MISSION_10_SUPER_NOVA_STATION:        return &Watch_Mission10;
        case MISSION_11_TENHAUSER_GATE:            return &Watch_Mission11;
        case MISSION_12_GALACTIC_CORE:             return &Watch_Mission12;
        case MISSION_13_THE_KAROS_GRAVEYARD:       return &Watch_Mission13;
        case MISSION_14_BRIDGE_OF_SIGHS:           return &Watch_Mission14;
        case MISSION_15_CHAPEL_PERILOUS:           return &Watch_Mission15;
        case MISSION_16_HIIGARA:                   return &Watch_Mission16;
        case MISSION_TUTORIAL:                     return &Watch_Tutorial1;
        
        default:
            break;
    }

    return NULL;
}

/* Get the proper FSM function list for the given mission index. */
const void **FunctionListAddress(MissionEnum mission)
{
    if(mission==MISSION_CATA_1_HIIGARA)return cataMission01FunctionTable();
    if (mission == MISSION_CATA_2_OUTSKIRTS) return cataMission02FunctionTable();
#if defined(HW_ENABLE_CATA_ORIGINAL_CALLBACKS)
    if (mission == MISSION_CATA_3_ECCLESIAM) return cataMission03FunctionTable();
    if (mission == MISSION_CATA_4_TEL_SECTOR && cataMission04Ready()) return cataMission04FunctionTable();
#endif
    switch (mission)
    {
        case MISSION_1_KHARAK_SYSTEM:              return Mission01_FunctionPointers;
        case MISSION_2_OUTSKIRTS_OF_KHARAK_SYSTEM: return Mission02_FunctionPointers;
        case MISSION_3_RETURN_TO_KHARAK:           return Mission03_FunctionPointers;
        case MISSION_4_GREAT_WASTELANDS_TRADERS:   return Mission04_FunctionPointers;
        case MISSION_5B_TURANIC_RAIDER_PLANETOID:  return Mission05_OEM_FunctionPointers;
        case MISSION_5_GREAT_WASTELANDS_REVENGE:   return Mission05_FunctionPointers;
        case MISSION_6_DIAMOND_SHOALS:             return Mission06_FunctionPointers;
        case MISSION_7_THE_GARDENS_OF_KADESH:      return Mission07_FunctionPointers;
        case MISSION_8_THE_CATHEDRAL_OF_KADESH:    return Mission08_FunctionPointers;
        case MISSION_9_SEA_OF_LOST_SOULS:          return Mission09_FunctionPointers;
        case MISSION_10_SUPER_NOVA_STATION:        return Mission10_FunctionPointers;
        case MISSION_11_TENHAUSER_GATE:            return Mission11_FunctionPointers;
        case MISSION_12_GALACTIC_CORE:             return Mission12_FunctionPointers;
        case MISSION_13_THE_KAROS_GRAVEYARD:       return Mission13_FunctionPointers;
        case MISSION_14_BRIDGE_OF_SIGHS:           return Mission14_FunctionPointers;
        case MISSION_15_CHAPEL_PERILOUS:           return Mission15_FunctionPointers;
        case MISSION_16_HIIGARA:                   return Mission16_FunctionPointers;
        case MISSION_TUTORIAL:                     return Tutorial1_FunctionPointers;
        
        default:
            break;
    }

    return NULL;
}

/* Get the size of an FSM function list for the given mission index. */
udword FunctionListSize(MissionEnum mission)
{
    if(hwIsCataclysmMission(mission)){
        udword count=0;const void **functions=FunctionListAddress(mission);
        while (functions && functions[count]) ++count;
        return count;
    }
    switch (mission)
    {
        case MISSION_1_KHARAK_SYSTEM:              return Mission01_FunctionPointerCount;
        case MISSION_2_OUTSKIRTS_OF_KHARAK_SYSTEM: return Mission02_FunctionPointerCount;
        case MISSION_3_RETURN_TO_KHARAK:           return Mission03_FunctionPointerCount;
        case MISSION_4_GREAT_WASTELANDS_TRADERS:   return Mission04_FunctionPointerCount;
        case MISSION_5B_TURANIC_RAIDER_PLANETOID:  return Mission05_OEM_FunctionPointerCount;
        case MISSION_5_GREAT_WASTELANDS_REVENGE:   return Mission05_FunctionPointerCount;
        case MISSION_6_DIAMOND_SHOALS:             return Mission06_FunctionPointerCount;
        case MISSION_7_THE_GARDENS_OF_KADESH:      return Mission07_FunctionPointerCount;
        case MISSION_8_THE_CATHEDRAL_OF_KADESH:    return Mission08_FunctionPointerCount;
        case MISSION_9_SEA_OF_LOST_SOULS:          return Mission09_FunctionPointerCount;
        case MISSION_10_SUPER_NOVA_STATION:        return Mission10_FunctionPointerCount;
        case MISSION_11_TENHAUSER_GATE:            return Mission11_FunctionPointerCount;
        case MISSION_12_GALACTIC_CORE:             return Mission12_FunctionPointerCount;
        case MISSION_13_THE_KAROS_GRAVEYARD:       return Mission13_FunctionPointerCount;
        case MISSION_14_BRIDGE_OF_SIGHS:           return Mission14_FunctionPointerCount;
        case MISSION_15_CHAPEL_PERILOUS:           return Mission15_FunctionPointerCount;
        case MISSION_16_HIIGARA:                   return Mission16_FunctionPointerCount;
        case MISSION_TUTORIAL:                     return Tutorial1_FunctionPointerCount;
        
        default:
            break;
    }

    return 0;
}

MissionEnum WatchFunctionToMissionEnum(KASWatchFunction watchFunction)
{
    MissionEnum mission = MISSION_ENUM_NOT_INITIALISED;

    if (!watchFunction)
        return MISSION_ENUM_NOT_INITIALISED;

    for (mission = MISSION_1_KHARAK_SYSTEM; mission < MISSION_ENUM_COUNT; ++mission)
    {
        if (watchFunction == WatchFunctionAddress(mission))
        {
            return mission;
        }
    }
    return MISSION_ENUM_NOT_INITIALISED;
}

KASWatchFunction MissionEnumToWatchFunction(MissionEnum mission)
{
    dbgAssertOrIgnore(mission >= MISSION_ENUM_NOT_INITIALISED);
    dbgAssertOrIgnore(mission < MISSION_ENUM_COUNT);
    
    return WatchFunctionAddress(mission);
}

const void** MissionEnumToFunctionList(MissionEnum mission)
{
    dbgAssertOrIgnore(mission >= MISSION_ENUM_NOT_INITIALISED);
    dbgAssertOrIgnore(mission < MISSION_ENUM_COUNT);
    
    return FunctionListAddress(mission);
}

//Note: single player order has been changed.  The Previous mission 3
//      where the player meets the traders and fights the Turanic raiders
//      has been moved to mission 4.  Previous mission 4 (capture the
//      enemy ship, see the destruction of your homeworld) now happens
//      in mission 3 with a new background (you fly back to your homeworld).
//      This explains the weird ordering of the NISs
//Note2:In addition, the previous mission 15 (mining base) has been moved
//      to Mission 14, with the Headshot asteroid level (old mission 14)
//      is now Mission 15.  The only change this effects is the nislet names

#ifdef _WIN32
    #define NIS_PATH "nis\\"
#else
    #define NIS_PATH "nis/"
#endif

char *singlePlayerNISName = NULL;

sdword singlePlayerNisNumber    = -1;
sdword singlePlayerNisletNumber = -1;

char *nisR1Names[NUMBER_SINGLEPLAYER_NIS][2] =
{
    { NIS_PATH"n01r1.nis",  NIS_PATH"n01r1.script"    },
#if defined (HW_GAME_DEMO)
    { NIS_PATH"n02.nis",    NIS_PATH"n02-demo.script" },
#else
    { NIS_PATH"n02.nis",    NIS_PATH"n02.script"      },
#endif
    { NIS_PATH"n04.nis",    NIS_PATH"n04.script"      },
    { NIS_PATH"n03r1.nis",  NIS_PATH"n03r1.script"    },
    { NIS_PATH"n05r1.nis",  NIS_PATH"n05r1.script"    },
    { NIS_PATH"n06.nis",    NIS_PATH"n06.script"      },
    { NIS_PATH"n07.nis",    NIS_PATH"n07.script"      },
    { NIS_PATH"n08r1a.nis", NIS_PATH"n08r1a.script"   },
    { NIS_PATH"n09.nis",    NIS_PATH"n09.script"      },
    { NIS_PATH"n10r1.nis",  NIS_PATH"n10r1.script"    },
    { NIS_PATH"n11r1.nis",  NIS_PATH"n11r1.script"    },
    { NIS_PATH"n12r1.nis",  NIS_PATH"n12r1.script"    },
};

//See note above regarding the weird NIS ordering
char *nisR2Names[NUMBER_SINGLEPLAYER_NIS][2] =
{
    { NIS_PATH"n01r2.nis",  NIS_PATH"n01r2.script"  },
    { NIS_PATH"n02.nis",    NIS_PATH"n02.script"    },
    { NIS_PATH"n04.nis",    NIS_PATH"n04.script"    },
    { NIS_PATH"n03r2.nis",  NIS_PATH"n03r2.script"  },
    { NIS_PATH"n05r2.nis",  NIS_PATH"n05r2.script"  },
    { NIS_PATH"n06.nis",    NIS_PATH"n06.script"    },
    { NIS_PATH"n07.nis",    NIS_PATH"n07.script"    },
    { NIS_PATH"n08r2a.nis", NIS_PATH"n08r2a.script" },
    { NIS_PATH"n09.nis",    NIS_PATH"n09.script"    },
    { NIS_PATH"n10r2.nis",  NIS_PATH"n10r2.script"  },
    { NIS_PATH"n11r2.nis",  NIS_PATH"n11r2.script"  },
    { NIS_PATH"n12r2.nis",  NIS_PATH"n12r2.script"  },
};

#define NISLETS_PER_LEVEL       3

typedef struct
{
    char *name[NISLETS_PER_LEVEL];
    bool8 raceSpecific[NISLETS_PER_LEVEL];
}
nisletnames;

//see note above nisR1Names regarding nis\m03 being in mission 4
//in addition, Missions 14 and 15 were swapped
nisletnames nisletNames[NUMBER_SINGLEPLAYER_MISSIONS] =
{
    { { NULL,           NULL,           NULL           }, { FALSE, FALSE, FALSE } },
    { { NIS_PATH"m02a", NULL,           NULL           }, { FALSE, FALSE, FALSE } },
    { { NULL,           NULL,           NULL           }, { FALSE, FALSE, FALSE } },
    { { NIS_PATH"m03",  NULL,           NULL           }, { FALSE, FALSE, FALSE } },
    { { NULL,           NULL,           NULL           }, { FALSE, FALSE, FALSE } },
    { { NIS_PATH"m06a", NULL,           NULL           }, { FALSE, FALSE, FALSE } },
    { { NIS_PATH"m07a", NULL,           NULL           }, { FALSE, FALSE, FALSE } },
    { { NIS_PATH"m08a", NULL,           NULL           }, { FALSE, FALSE, FALSE } },
    { { NIS_PATH"m09a", NIS_PATH"m09b", NIS_PATH"m06a" }, { FALSE, FALSE, FALSE } },
    { { NIS_PATH"m10a", NULL,           NULL           }, { FALSE, FALSE, FALSE } },
    { { NIS_PATH"m11a", NULL,           NULL           }, { FALSE, FALSE, FALSE } },
    { { NIS_PATH"m12a", NIS_PATH"m12b", NULL           }, { FALSE, TRUE,  FALSE } },
    { { NIS_PATH"m13a", NULL,           NIS_PATH"m13c" }, { FALSE, FALSE, TRUE  } },
    { { NIS_PATH"m15a", NIS_PATH"m15b", NULL           }, { FALSE, FALSE, FALSE } },
    { { NIS_PATH"m14a", NULL,           NULL           }, { TRUE,  FALSE, FALSE } },
    { { NIS_PATH"m16a", NIS_PATH"m16a", NIS_PATH"m16a" }, { FALSE, FALSE, TRUE  } },
    
    { { NULL,           NULL,           NULL           }, { FALSE, FALSE, FALSE } },
};

bool8 nisPlayRelativeToMothership[NUMBER_SINGLEPLAYER_NIS] =
{
    FALSE,
    TRUE,
    TRUE,
    
    TRUE,
    TRUE,
    TRUE,
    
    TRUE,
    TRUE,
    TRUE,
    
    TRUE,
    TRUE,
    TRUE
};

void singlePlayerNisStoppedCB(void)
{
    bool32 savefirstlevel = FALSE;
    AIVar *var;
    char bufferstr[30];

    switch (singlePlayerCataclysmPrologue() ? -1 : singlePlayerNisNumber)
    {
        case 1:
        {
            GrowSelection growselect;

            universe.curPlayerPtr->PlayerMothership = FindPlayersMothership(universe.curPlayerPtr);
            dbgAssertOrIgnore(universe.curPlayerPtr->PlayerMothership != NULL);

            growSelectInit(&growselect);
            FindShipsOfShipTypeOfPlayer(&growselect,LightInterceptor,universe.curPlayerPtr);
            if (growselect.selection->numShips > 0)
            {
                clFormation(&universe.mainCommandLayer,growselect.selection,CUSTOM_FORMATION);
            }
            growSelectClose(&growselect);

            savefirstlevel = TRUE;
        }
        break;
    }

    if (singlePlayerCataclysmSeparationNis())
        soundEventCataclysmSpeechSkip();
    soundEventPlayMusic(SongNumber);

    //set the KAS global variable when an NIS has stopped
    if (singlePlayerNisletNumber != -1)
    {                                                       //if it's an nislet
        sprintf(bufferstr,"Nislet%dComplete",singlePlayerNisletNumber);
        var = aivarCreate(bufferstr);
        aivarValueSet(var, TRUE);
    }
    else
    {
        dbgAssertOrIgnore(hwIsCataclysmMission(spGetCurrentMission()) || toupper(singlePlayerNISName[0]) == 'N');
        sprintf(bufferstr,"Nis%dComplete",singlePlayerNisNumber);
        var = aivarFind(bufferstr);
        if (var == NULL) var = aivarCreate(bufferstr);
        aivarValueSet(var, TRUE);
    }

    if (singlePlayerCataclysmSeparationNis() &&
        singlePlayerGameInfo.hyperspaceState == HYPERSPACE_SHIPSARRIVING)
    {
        CalculateArrivingTimesForShips();
        soundEvent(universe.curPlayerPtr->PlayerMothership, Ship_SinglePlayerHyperspace);
    }
    else
        spUnlockout();

    if (hyperspaceAtEndOfSinglePlayerNIS)
    {
        hyperspaceAtEndOfSinglePlayerNIS = FALSE;
        spHyperspaceButtonPushed();
    }

    if (savefirstlevel)         // this should be at end of function
    {
        kasfSaveLevel(1, strGetString(strSaveSinglePlayerLevel1));
    }
    singlePlayerNISName = NULL;
    singlePlayerNisletNumber = -1;
    singlePlayerNisNumber = -1;
}

bool32 singlePlayerCataclysmPrologue(void)
{
    return spGetCurrentMission() == MISSION_CATA_1_HIIGARA && singlePlayerNisNumber == 1;
}

bool32 singlePlayerCataclysmSeparationNis(void)
{
    return spGetCurrentMission() == MISSION_CATA_4_TEL_SECTOR && singlePlayerNisNumber == 2;
}

bool32 singlePlayerCataclysmOpeningBattle(void)
{
    return spGetCurrentMission() == MISSION_CATA_1_HIIGARA && singlePlayerNisletNumber == 1;
}

/*-----------------------------------------------------------------------------
    Name        : singlePlayerNISNamesGet
    Description : Figure out the name of the nis and script file for a given
                    nis number.
    Inputs      : nisNumber - number of NIS to run
    Outputs     : nisname - name of nis file
                  scriptname - name of nis script file
                  centreMothership - TRUE if the NIS is to be centred about player's mothership
    Return      : void
----------------------------------------------------------------------------*/
void singlePlayerNISNamesGet(char **nisname, char **scriptname, bool32 *centreMothership, sdword nisNumber)
{
    if(hwIsCataclysmMission(spGetCurrentMission()))
    {
        static char cataNis[64],cataScript[64];
        singlePlayerNisNumber=nisNumber;
        snprintf(cataNis,sizeof(cataNis),"Cataclysm\\nis\\n%02d.nis",nisNumber);
        snprintf(cataScript,sizeof(cataScript),"Cataclysm\\nis\\n%02d.script",nisNumber);
        *nisname=cataNis;*scriptname=cataScript;singlePlayerNISName=cataNis;
        *centreMothership=FALSE;return;
    }
    singlePlayerNisNumber = nisNumber;
    nisNumber--;
    dbgAssertOrIgnore(nisNumber >= 0);
    dbgAssertOrIgnore(nisNumber < NUMBER_SINGLEPLAYER_NIS);

    if (universe.players[0].race == R1)
    {
        *nisname = nisR1Names[nisNumber][0];
        *scriptname = nisR1Names[nisNumber][1];
    }
    else
    {
        *nisname = nisR2Names[nisNumber][0];
        *scriptname = nisR2Names[nisNumber][1];
    }
    singlePlayerNISName = *nisname;
    *centreMothership = (bool32)nisPlayRelativeToMothership[nisNumber];
}

/*-----------------------------------------------------------------------------
    Name        : singlePlayerNISletNamesGet
    Description : Figure out the name of the nis and script file for a given
                    nis number.
    Inputs      : nisletNumber - number of NISlet to run
    Outputs     : nisname - name of nis file
                  scriptname - name of nis script file
    Return      : TRUE if the NIS can be played properly
----------------------------------------------------------------------------*/
bool32 singlePlayerNISletNamesGet(char **nisname, char **scriptname, sdword nisletNumber)
{
    sdword missionNumber, insertNumber;
    static char nisFileName[16];
    static char nisScriptName[16];

    if(hwIsCataclysmMission(spGetCurrentMission()))
    {
        static char cataNis[64],cataScript[64];
        if(nisletNumber<1 || nisletNumber>99)return FALSE;
        snprintf(cataNis,sizeof(cataNis),"Cataclysm\\nis\\nislet%02d.nis",nisletNumber);
        snprintf(cataScript,sizeof(cataScript),"Cataclysm\\nis\\nislet%02d.script",nisletNumber);
        if(!fileExists(cataNis,0) || !fileExists(cataScript,0))return FALSE;
        singlePlayerNisletNumber=nisletNumber;singlePlayerNISName=cataNis;
        *nisname=cataNis;*scriptname=cataScript;return TRUE;
    }

    singlePlayerNisletNumber = nisletNumber;

    missionNumber = nisletNumber / 10;
    insertNumber = nisletNumber % 10;
    missionNumber--;
    dbgAssertOrIgnore(missionNumber >= 0);
    dbgAssertOrIgnore(missionNumber < NUMBER_SINGLEPLAYER_MISSIONS);
    dbgAssertOrIgnore(insertNumber >= 0);
    dbgAssertOrIgnore(insertNumber < NISLETS_PER_LEVEL);
#if NIS_PRINT_INFO
    if (nisletNames[missionNumber].name[insertNumber] == NULL)
    {
        dbgMessagef("Mission %d insert (%c) is not defined", missionNumber + 1, insertNumber + 'A');
        return(FALSE);
    }
#endif
    strcpy(nisFileName, nisletNames[missionNumber].name[insertNumber]);

    if (nisletNames[missionNumber].raceSpecific[insertNumber])
    {
        if (universe.curPlayerPtr->race == R1)
        {
            strcat(nisFileName, "r1");
        }
        else
        {
            strcat(nisFileName, "r2");
        }
    }
    strcpy(nisScriptName, nisFileName);
    strcat(nisFileName, ".nis");
    strcat(nisScriptName, ".script");
#if NIS_PRINT_INFO
    if (!fileExists(nisFileName, 0) || !fileExists(nisScriptName, 0))
    {
        dbgMessagef("'%s' and/or '%s' do not exist.", nisFileName, nisScriptName);
        return(0);
    }
#endif
    *nisname = nisFileName;
    *scriptname = nisScriptName;
    singlePlayerNISName = *nisname;
    return(TRUE);
}

/*-----------------------------------------------------------------------------
    Name        : singlePlayerStartNis
    Description : Start a single player NIS or NISlet
    Inputs      : nisname - name of NIS file
                  scriptname - name of NIS script file
                  centreMothership - TRUE if this NIS plays relative to the
                    player's mothership (does not apply to NISlets).
                  positionAndHeading - ?
    Outputs     :
    Return      : void
----------------------------------------------------------------------------*/
void singlePlayerStartNis(char *nisname, char *scriptname, bool32 centreMothership, hvector *positionAndAngle)
{
    matrix thisIdentityMatrix;
    vector position;
    real32 angle;
    matrix rotz;
    matrix nisMatrix;
    vector motherVector;
    matrix motherMatrix;
    vector tempvec;
    Ship *nisCentreShip = NULL;
    bool32 centreShipFound = FALSE;
    GrowSelection *nisSelection;
    ShipRace raceOfCentreShip = R1;
    ShipType typeOfCentreShip = ShipType_Uninitialized;
    sdword instanceOfCentreShip = -1;
    AIVar *nisVar;
    Node *node;
    Derelict *derelict;

    vecGrabVecFromHVec(position,*positionAndAngle);
    angle = DEG_TO_RAD(positionAndAngle->w);

    spMainScreenAndLockout(SPLOCKOUT_EVERYTHING);

    thisNisDoneCB = singlePlayerNisStoppedCB;
    thisNisHeader = nisLoad(nisname, scriptname);

    //see if we should centre NIS around a ship
    nisSelection = kasGetGrowSelectionPtrIfExists("NisCentreShip");
    if ((nisSelection) && (nisSelection->selection->numShips > 0))
    {
        nisCentreShip = nisSelection->selection->ShipPtr[0];
        kasGrowSelectionClear(nisSelection);
        typeOfCentreShip = nisCentreShip->shiptype;
    }

    //see if we should centre NIS around a derelict
    nisVar = aivarFind("NisCentreDerelict");
    if (nisVar != NULL)
    {
        raceOfCentreShip = NSR_Derelict;
        typeOfCentreShip = aivarValueGet(nisVar);
        nisCentreShip = NULL;
        //find a derelict of the specified type
        for (node = universe.DerelictList.head; node != NULL; node = node->next)
        {
            derelict = (Derelict *)listGetStructOfNode(node);
            if (derelict->derelicttype == typeOfCentreShip)
            {                                               //if this is the derelict we're looking for
                nisCentreShip = (Ship *)derelict;
                break;
            }
        }
    }
    //see if a ship instance was specified
    nisVar = aivarFind("NisCentreInstance");
    if (nisVar != NULL)
    {
        instanceOfCentreShip = aivarValueGet(nisVar);
    }

    if (nisCentreShip)
    {
        vector heading;
        vector normal = {1.0, 0.0, 0.0};
        real32 cross;

        centreShipFound = nisShipStartPosition(&motherVector, &motherMatrix, thisNisHeader, raceOfCentreShip, typeOfCentreShip, instanceOfCentreShip);
        position = nisCentreShip->posinfo.position;
        //to get the ships rotation abouts Z, get it's heading on the XY plane,
        //cross it with a 'normal' (zero degree) vector and check sign of Y to determine what to do with cross product
        matGetVectFromMatrixCol3(heading, nisCentreShip->rotinfo.coordsys);
        heading.z = 0;
        vecNormalize(&heading);
        cross = vecDotProduct(heading, normal);
        if (heading.y < 0.0f)
        {
            angle = TWOPI - (real32)acos((double)cross);
        }
        else
        {
            angle = (real32)acos((double)cross);
        }

    }
    else
    {
        if (centreMothership)
        {
            centreShipFound = nisShipStartPosition(&motherVector, &motherMatrix, thisNisHeader, (ShipRace)-1, Mothership, -1);
            dbgAssertOrIgnore(universe.curPlayerPtr->PlayerMothership != NULL);
            nisCentreShip = universe.curPlayerPtr->PlayerMothership;
        }
    }

    if (centreShipFound)
    {
        // we found the mothership or other centre ship, so let's play the NIS relative to it:

//        matMultiplyMatByMat(&thisIdentityMatrix,&motherMatrix,&IdentityMatrix);
//        matTranspose(&thisIdentityMatrix);
        matCopyAndTranspose(&motherMatrix, &thisIdentityMatrix);
        matMultiplyMatByMat(&nisMatrix,&nisCentreShip->rotinfo.coordsys,&thisIdentityMatrix);

        matMultiplyMatByVec(&tempvec,&nisMatrix,&motherVector);
        vecSubFrom(position,tempvec);
    }
    else
    {                                                       //play about 0,0,0
        thisIdentityMatrix = IdentityMatrix;
        matMakeRotAboutZ(&rotz,(real32)cos(angle),(real32)sin(angle));
        matMultiplyMatByMat(&nisMatrix,&thisIdentityMatrix,&rotz);
    }

    thisNisPlaying = nisStart(thisNisHeader, &position, &nisMatrix);
    nisTaskResume();
}


void RotatePlayersFleetAbout(Player *player,vector about,real32 deg)
{
    Node *objnode;
    Ship *ship;
    vector position;
    vector rotatedposition;
    matrix rotzmat;
    real32 rot = DEG_TO_RAD(deg);

    objnode = universe.ShipList.head;
    while (objnode != NULL)
    {
        ship = (Ship *)listGetStructOfNode(objnode);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if (ship->playerowner == player)
        {
            vecSub(position,ship->posinfo.position,about);

            matMakeRotAboutZ(&rotzmat,(real32)cos(rot),(real32)sin(rot));

            matMultiplyMatByVec(&rotatedposition,&rotzmat,&position);
            vecAdd(ship->posinfo.position,about,rotatedposition);

            univRotateObjYaw((SpaceObjRot *)ship,rot);
        }

        objnode = objnode->next;
    }
}

/*-----------------------------------------------------------------------------
    Name        : FindShipsOfShipTypeOfPlayer
    Description : finds ships of shiptype and owned by player, puts them in growselect
    Inputs      : growselect, shiptype, player
    Outputs     :
    Return      :
----------------------------------------------------------------------------*/
void FindShipsOfShipTypeOfPlayer(GrowSelection *growselect,ShipType shiptype,Player *player)
{
    Node *node;
    Ship *ship;

    for (node = universe.ShipList.head; node != NULL; node = node->next)
    {
        ship = (Ship *)listGetStructOfNode(node);
        dbgAssertOrIgnore(ship->objtype == OBJ_ShipType);

        if ((ship->playerowner == player) && (ship->shiptype == shiptype))
        {
            growSelectAddShip(growselect,ship);
        }
    }
}


#define MAXLINENEED 100

sdword WarpToLevelEnabled(void)
{
    filehandle fh;
    char line[MAXLINENEED];
    char tempbuf[30];
    sdword status;
    sdword warpLevel;

    if (fileExists(WARP_FILENAME,0))
    {
        fh = fileOpen(WARP_FILENAME,FF_TextMode);

        status = fileLineRead(fh,line,MAXLINENEED);

        fileClose(fh);

        if (status == FR_EndOfFile)
        {
            return 0;
        }

        if (sscanf(line,"%s %d",tempbuf,&warpLevel) == 2)
        {
            if (strcasecmp("WarpTo",tempbuf) == 0)
            {
                if (warpLevel > 1)
                {
                    return warpLevel;
                }
            }
            else
            {
                return 0;
            }
        }
    }

    return 0;
}

void WarpFleetStrengthCB(char *directory,char *field,void *dataToFillIn)
{
    ShipType shiptype;
    ShipRace shiprace;
    char shiptypestr[50];
    sdword num = 0;
    ShipStaticInfo *shipstatic;

    RemoveCommasFromString(field);

    sscanf(field,"%s %d",shiptypestr,&num);

    shiptype = StrToShipType(shiptypestr);
    if (!(shiptype < TOTAL_NUM_SHIPS))
    {
        dbgFatalf(DBG_Loc,"Bad shiptype in %s",field);
    }

    if (num <= 0)
    {
        return;
    }

    if (shiptype > STD_LAST_SHIP)
    {
        shiprace = GetValidRaceForShipType(shiptype);
    }
    else
    {
        shiptype = GetAppropriateShipTypeForRace(shiptype,universe.players[0].race);
        dbgAssertOrIgnore(shiptype != -1);
        shiprace = universe.players[0].race;
    }

    shipstatic = GetShipStaticInfo(shiptype,shiprace);
    dbgAssertOrIgnore(bitTest(shipstatic->staticheader.infoFlags, IF_InfoLoaded));

    spFleetStr += (GetStrengthOfShipStatic(shipstatic)*num);
}

void WarpPreLoadCB(char *directory,char *field,void *dataToFillIn)
{
    ShipType shiptype;
    ShipRace shiprace;
    char shiptypestr[50];
    sdword num = 0;

    RemoveCommasFromString(field);

    sscanf(field,"%s %d",shiptypestr,&num);

    shiptype = StrToShipType(shiptypestr);
    if (!(shiptype < TOTAL_NUM_SHIPS))
    {
        dbgFatalf(DBG_Loc,"Bad shiptype in %s",field);
    }

    if (num <= 0)
    {
        return;
    }

    if (shiptype > STD_LAST_SHIP)
    {
        shiprace = GetValidRaceForShipType(shiptype);
    }
    else
    {
        shiptype = GetAppropriateShipTypeForRace(shiptype,universe.players[0].race);
        dbgAssertOrIgnore(shiptype != -1);
        shiprace = universe.players[0].race;
    }

    SetInfoNeededForShipAndRelatedStaticInfo(shiptype,shiprace,TRUE);
}

void WarpFleetRUStrengthCB(char *directory,char *field,void *dataToFillIn)
{
    sdword num = 0;

    sscanf(field,"%d",&num);
    spFleetStr += GetStrengthOfRUs(num);
}

void SetWarpFleetCB(char *directory,char *field,void *dataToFillIn)
{
    Ship *ship;
    ShipType shiptype;
    ShipRace shiprace;
    char shiptypestr[50];
    sdword num = 0;
    sdword i;
    vector zeroVector = { 0.0f, 0.0f, 0.0f };
    Player *player = &universe.players[0];

    RemoveCommasFromString(field);

    sscanf(field,"%s %d",shiptypestr,&num);

    shiptype = StrToShipType(shiptypestr);
    if (!(shiptype < TOTAL_NUM_SHIPS))
    {
        dbgFatalf(DBG_Loc,"Bad shiptype in %s",field);
    }

    if (num <= 0)
    {
        return;
    }

    if (shiptype > STD_LAST_SHIP)
    {
        shiprace = GetValidRaceForShipType(shiptype);
    }
    else
    {
        shiptype = GetAppropriateShipTypeForRace(shiptype,universe.players[0].race);
        dbgAssertOrIgnore(shiptype != -1);
        shiprace = universe.players[0].race;
    }

    dbgAssertOrIgnore(universe.players[0].PlayerMothership);

    for (i=0;i<num;i++)
    {
        ship = univAddShip(shiptype,shiprace,&zeroVector,&universe.players[0],0);
        gameStatsAddShip(ship,0);
        // Update ship totals for player
        unitCapCreateShip(ship,player);

        // Update research manager ship status
        if (shiptype==ResearchShip)
        {
            if ( (player==universe.curPlayerPtr) ||
                 (player->aiPlayer!=NULL) )
            {
                rmActivateFreeLab(player);
            }
        }

        GroupShipIntoMilitaryParade(&universe.mainCommandLayer,ship,universe.players[0].PlayerMothership);
    }
}

void WarpInFleet(hvector *startPoint)
{
    // Create Mothership
    Ship *ship;
    Player *player = &universe.players[0];

    ship = univAddShip(Mothership,universe.players[0].race,(vector *)startPoint,&universe.players[0],0);
    gameStatsAddShip(ship,0);
    univRotateObjYaw((SpaceObjRot *)ship,DEG_TO_RAD(startPoint->w));

    // Update ship totals for player
    unitCapCreateShip(ship,player);

    universe.players[0].PlayerMothership = ship;

    // Now add rest of fleet in parade formation.  The map editor only needs a
    // stable player mothership anchor; do not require the developer Warp.script.
    if (!spMapEditorBoot)
    {
        scriptSet(NULL,WARP_FILENAME,WarpScriptTable);
    }

    clPresetShipsToPosition(&universe.mainCommandLayer);
}

/*-----------------------------------------------------------------------------
    Name        : singleHackResearchWarp
    Description : A function that hard codes the research a player is has already
                  had based on the settings daly told me they would be in each level
                  ugly stuff... replace with an elegant solution later
    Inputs      :
    Outputs     : Allows the player to research certain topics
    Return      : void
----------------------------------------------------------------------------*/
void singleHackResearchWarp(void)
{
    switch (warpLevel)
    {
        // no breaks and reverse mission order so that you inherit
        // technology gains from previous levels
        // FIXME: this doesn't play nicely with the mission sequence
        // if that is altered
        case MISSION_16_HIIGARA:
        case MISSION_15_CHAPEL_PERILOUS:
            PlayerAcquiredTechnology("HeavyGuns");
        
        case MISSION_14_BRIDGE_OF_SIGHS:
            AllowPlayerToResearch("HeavyGuns");
            PlayerAcquiredTechnology("CloakDefenseFighter");
        
        case MISSION_13_THE_KAROS_GRAVEYARD:
            PlayerAcquiredTechnology("MissileWeapons");
            AllowPlayerToResearch("CloakDefenseFighter");
        
        case MISSION_12_GALACTIC_CORE:
            PlayerAcquiredTechnology("GravityWellGeneratorTech");
        
        case MISSION_11_TENHAUSER_GATE:
            AllowPlayerToResearch("GravityWellGeneratorTech");
            PlayerAcquiredTechnology("ProximityDetector");
            PlayerAcquiredTechnology("RepairTech");
        
        case MISSION_10_SUPER_NOVA_STATION:
            AllowPlayerToResearch("RepairTech");
            AllowPlayerToResearch("MissileWeapons");
        
        case MISSION_9_SEA_OF_LOST_SOULS:
            PlayerAcquiredTechnology("DDDFDFGFTech");
            PlayerAcquiredTechnology("TargetingSystems");
        
        case MISSION_8_THE_CATHEDRAL_OF_KADESH:
            AllowPlayerToResearch("TargetingSystems");
        
        case MISSION_7_THE_GARDENS_OF_KADESH:
            AllowPlayerToResearch("DDDFDFGFTech");
            PlayerAcquiredTechnology("MassDrive1Mt");
            PlayerAcquiredTechnology("FireControl");
            
        case MISSION_6_DIAMOND_SHOALS:
            PlayerAcquiredTechnology("PlasmaWeapons");
            AllowPlayerToResearch("MassDrive1Mt");
            AllowPlayerToResearch("FireControl");
            
        case MISSION_5_GREAT_WASTELANDS_REVENGE:
        case MISSION_5B_TURANIC_RAIDER_PLANETOID:
            AllowPlayerToResearch("PlasmaWeapons");
            PlayerAcquiredTechnology("Chassis3");
            PlayerAcquiredTechnology("IonWeapons");
            
        case MISSION_4_GREAT_WASTELANDS_TRADERS:
            PlayerAcquiredTechnology("MassDrive100Kt");
            AllowPlayerToResearch("Chassis3");
            
        case MISSION_3_RETURN_TO_KHARAK:
            PlayerAcquiredTechnology("Chassis2");
            PlayerAcquiredTechnology("MediumGuns");
            
        case MISSION_2_OUTSKIRTS_OF_KHARAK_SYSTEM:
            PlayerAcquiredTechnology("Chassis1");
            PlayerAcquiredTechnology("MassDrive10Kt");
            
        case MISSION_1_KHARAK_SYSTEM:
            PlayerAcquiredTechnology("MassDrive1Kt");
            AllowPlayerToResearch("Chassis1");
    }
}


void singlePlayerStartGame(void)
{
    hvector startPoint;
    char *nis, *script;
    bool32 centre;

    /* Campaign encounters depend on discovery; a new campaign starts with fog. */
    opRestoreFogOfWar = 1;

    universe.players[1].resourceUnits = 0;

    if (warpLevel)
    {
        dbgAssertOrIgnore(spGetCurrentMission() == warpLevel);

        universeSwitchToPlayer(0);

        GetMissionsDirAndFile(spGetCurrentMission());

        if (spMapEditorBoot)
        {
            /* A deterministic neutral fleet modifier is preferable for authoring:
               load the mission's lower/base authored population unchanged. */
            spFleetModifier = 0.0f;
        }
        else
        {
            SetFleetModifier(spGetCurrentMission(), GetFleetStrengthWarpScript);
        }
        levelStartNext(spMissionsDir,spMissionsFile);

        GetStartPointPlayer(&startPoint);
        WarpInFleet(&startPoint);

        singlePlayerLevelLoaded();

        singleHackResearchWarp();

        ccFocusOnPlayersMothership(&universe.mainCameraCommand,0);

        soundEventPlayMusic(SongNumber);

        singlePlayerKasMissionStart(spGetCurrentMission());

        if (spMapEditorBoot)
        {
            universePause = TRUE;
            return;
        }

        if (singlePlayerGameInfo.onLoadPlayNIS > 0)
        {
            hvector startpoint;

            GetStartPointPlayer(&startpoint);
            singlePlayerNISNamesGet(&nis, &script, &centre, singlePlayerGameInfo.onLoadPlayNIS);
            singlePlayerStartNis(nis, script, centre, &startpoint);
        }

        return;
    }

    tmTechInit();
    spFleetModifier = 0.0f;
    GetMissionsDirAndFile(spGetCurrentMission());
    levelInit(spMissionsDir,spMissionsFile);
    if(spGetCurrentMission()==MISSION_CATA_1_HIIGARA)
    {
        GetStartPointPlayer(&startPoint);
        cataMission1CreateFleet(&startPoint);
        singlePlayerLevelLoaded();
        ccFocusOnPlayersMothership(&universe.mainCameraCommand,0);
        singlePlayerKasMissionStart(spGetCurrentMission());
        return; /* The recovered initializer queues the intro NISlet. */
    }
    singlePlayerLevelLoaded();
    singlePlayerKasMissionStart(spGetCurrentMission());
    if (spMapEditorBoot)
    {
        universePause = TRUE;
        return;
    }
    GetStartPointPlayer(&startPoint);
    
    singlePlayerNISNamesGet(&nis, &script, &centre, spOldMissionNumber(spGetCurrentMission()));
    singlePlayerStartNis(nis, script, centre, &startPoint);
}

void singlePlayerNextLevel(void)
{
    hvector startnisAt = { 0.0f, 0.0f, 0.0f, 0.0f };
    char *nis, *script;
    bool32 centre;

    if (spGetCurrentMission() == MISSION_16_HIIGARA)
    {
        singlePlayerMissionCompleteCB();
        return;
    }

    if (singlePlayerGameInfo.onCompletePlayNIS > 0)
    {
        singlePlayerNISNamesGet(&nis, &script, &centre, singlePlayerGameInfo.onCompletePlayNIS);
        singlePlayerStartNis(nis, script, centre, &startnisAt);
        if (singlePlayerGameInfo.onCompleteHyperspace)
        {
            hyperspaceAtEndOfSinglePlayerNIS = TRUE;
        }
        else
        {
            dbgFatal(DBG_Loc,"\nNot hyperspacing at end of level not supported yet");
        }
        return;
    }

    if (singlePlayerGameInfo.onCompleteHyperspace)
    {
        if (hyperspaceOverride)
        {
            spHyperspaceButtonPushed();
        }
    }
}

void singlePlayerMissionCompleteCB(void)
{
    selSelected.numShips = 0;
    ioUpdateShipTotals();
    mrRenderMainScreen = FALSE;
    universe.quittime = universe.totaltimeelapsed;
    // this will prevent the shiplist from being displayed!
    utyCreditsSequence = !hwIsCataclysmMission(spGetCurrentMission());
}

void singlePlayerMissionFailedCB(void)
{
    univKillPlayer(0,PLAYERKILLED_LOSTMISSION);
    CheckPlayerWin();
}

#if SP_DEBUGKEYS
void singlePlayerCheckDebugKeys(sdword ID)
{
#if SP_DEBUGLEVEL2
    sdword state;
#endif

    switch (ID)                 // general stuff
    {
        case RKEY:
            {
                sdword total;
                sdword numHarvestables;
                sdword numAsteroid0s;
                char totalstr[50];
                univGetResourceStatistics(&total,&numHarvestables,&numAsteroid0s);
                sprintf(totalstr,"RV=%d #R=%d #A0=%d",total,numHarvestables,numAsteroid0s);
                clCommandMessage(totalstr);
            }
            return;
    }

    if (singlePlayerGame)       // singlePlayerGame specific stuff
    switch (ID)
    {
        case CKEY:
            hyperspaceOverride = TRUE;
            singlePlayerNextLevel();
            break;

        case FKEY:
            singlePlayerMissionFailedCB();
            break;

        case EKEY:
            {
                char totalstr[50];
                GetFleetStrengthInUniverseOfPlayer(&universe.players[0]);
                sprintf(totalstr,"Fleet Str = %f",spFleetStr);
                clCommandMessage(totalstr);
            }
            break;
        case DKEY:
            kasTakeADump();
            break;

#if SP_DEBUGLEVEL2
        // debug overlays
        case SKEY: // states
            mrKASDebugDrawStates ^= TRUE;
            break;
        case TKEY: // timers
            mrKASDebugDrawTimers ^= TRUE;
            break;
        case VKEY: // vars
            mrKASDebugDrawVars ^= TRUE;
            break;
        case ZKEY: // volumes
            mrKASDebugDrawVolumes ^= TRUE;
            break;
        case AKEY: // all
            state = !(mrKASDebugDrawStates && mrKASDebugDrawTimers && mrKASDebugDrawVars && mrKASDebugDrawVolumes);
            mrKASDebugDrawStates = state;
            mrKASDebugDrawTimers = state;
            mrKASDebugDrawVars = state;
            mrKASDebugDrawVolumes = state;
            break;
        case PAGEDOWNKEY:
            mrKASSkipFactor++;
            break;
#endif //SP_DEBUGLEVEL2
    }
}
#endif //SP_DEBUGKEYS

/*-----------------------------------------------------------------------------
    Name        : spNISletTestAttempt
    Description : Attempt to test an nislet for the current level
    Inputs      : index - number of NISlet for the current level (0..2)
    Outputs     :
    Return      : void
----------------------------------------------------------------------------*/
#if SP_NISLET_TEST
void spNISletTestAttempt(sdword index)
{
    hvector startpoint;
    char *nis, *script;

    if (index < 0 || index >= NUMBER_SINGLEPLAYER_MISSIONS)
    {
        dbgMessage("index < 0 || index >= NUMBER_SINGLEPLAYER_MISSIONS");
        return;
    }
    if (nisletNames[singlePlayerCurrentMissionIndex].name[index] == NULL)
    {
        dbgMessagef("nisletNames[%d].name[%d] == NULL", singlePlayerCurrentMissionIndex, index);
        return;
    }
    GetStartPointPlayer(&startpoint);

    singlePlayerNISletNamesGet(&nis, &script,
        (spOldMissionNumber(spGetCurrentMission()) * 10) + index);

    if (!fileExists(nis, 0))
    {
        dbgMessagef("'%s' not found.", nis);
        return;
    }
    if (!fileExists(script, 0))
    {
        dbgMessagef("'%s' not found.", script);
        return;
    }
    singlePlayerStartNis(nis, script, FALSE, &startpoint);
}
#endif

/*-----------------------------------------------------------------------------
    Name        : spFindCameraAttitude
    Description : Find the level's default camera poistion, if any.
    Inputs      :
    Outputs     : position - position for the camera's eye point
    Return      : TRUE if the camera position could be computed, FALSE otherwise
----------------------------------------------------------------------------*/
bool32 spFindCameraAttitude(vector *position)
{
    hvector *hPosition = kasVectorPtrIfExists(SP_CAMERA_POINT_NAME);

    if (hPosition == NULL)
    {
        return(FALSE);
    }
    position->x = hPosition->x;
    position->y = hPosition->y;
    position->z = hPosition->z;
    return(TRUE);
}

/*=============================================================================
    Save Game Stuff
=============================================================================*/

void SaveSinglePlayerGame(void)
{
    dbgAssertOrIgnore(singlePlayerGameLoadNewLevelFlag == FALSE);

    SaveStructureOfSize(&singlePlayerGameInfo,sizeof(SinglePlayerGameInfo));

    SaveLinkedListOfInsideShips(&singlePlayerGameInfo.ShipsInHyperspace);
    SaveGrowSelection(&singlePlayerGameInfo.ShipsToHyperspace);
}

void LoadSinglePlayerGame(void)
{
    singlePlayerGameLoadNewLevelFlag = FALSE;

    LoadStructureOfSizeToAddress(&singlePlayerGameInfo,sizeof(SinglePlayerGameInfo));

    LoadLinkedListOfInsideShips(&singlePlayerGameInfo.ShipsInHyperspace);
    FixLinkedListOfInsideShips(&singlePlayerGameInfo.ShipsInHyperspace);

    LoadGrowSelectionAndFix(&singlePlayerGameInfo.ShipsToHyperspace);
}
