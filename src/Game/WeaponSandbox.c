#include "WeaponSandbox.h"

#include "BTG.h"
#include "CameraCommand.h"
#include "CataclysmLinking.h"
#include "CataclysmShips.h"
#include "CommandLayer.h"
#include "CommandWrap.h"
#include "FEFlow.h"
#include "Globals.h"
#include "HorseRace.h"
#include "LevelLoad.h"
#include "MultiplayerGame.h"
#include "Select.h"
#include "SinglePlayer.h"
#include "SoundEvent.h"
#include "Tactics.h"
#include "Teams.h"
#include "TitanInterfaceC.h"
#include "Universe.h"
#include "UnivUpdate.h"
#include "mainrgn.h"
#include "utility.h"
#include "../Modern/CataclysmData.h"

#include <stdio.h>
#include <string.h>

static bool32 sandboxActive;
static bool32 sandboxCataclysm;
static sdword sandboxPending;
static CaptainGameInfo sandboxPreviousGame;
static char sandboxStatus[256];

bool32 weaponSandboxActive(void) { return sandboxActive; }
bool32 weaponSandboxCataclysm(void) { return sandboxActive && sandboxCataclysm; }
const char *weaponSandboxStatus(void) { return sandboxStatus; }

void weaponSandboxRequest(bool32 cataclysm)
{
    if (gameIsRunning || multiPlayerGame) return;
    sandboxStatus[0] = '\0';
    sandboxPending = cataclysm ? 2 : 1;
}

bool32 weaponSandboxPump(void)
{
    if (sandboxActive && modernUIWeaponSandboxExitRequested())
    {
        utyGameQuitToMain(NULL, NULL);
        return TRUE;
    }
    const sdword requested = sandboxPending;
    if (!requested) return FALSE;
    sandboxPending = 0;
    if (gameIsRunning || multiPlayerGame) return FALSE;
    if (requested == 2 && !hwCataDataOpenConfigured(sandboxStatus, sizeof(sandboxStatus)))
        return FALSE;

    feAllScreensDelete();
    gameEnd();
    sandboxPreviousGame = tpGameCreated;
    memset(&tpGameCreated, 0, sizeof(tpGameCreated));
    tpGameCreated.numPlayers = WEAPON_SANDBOX_TEAMS;
    tpGameCreated.flag = MG_HarvestinEnabled;
    sandboxActive = TRUE;
    sandboxCataclysm = requested == 2;
    numPlayers = WEAPON_SANDBOX_TEAMS;
    curPlayer = 0;

    horseRaceInit();
    gameStart(NULL);
    horseRaceShutdown();
    if (hrAbortLoadingGame)
    {
        utyGameQuitToMain(NULL, NULL);
        return TRUE;
    }

    soundEventStopMusic(0.0f);
    universePause = TRUE;
    modernUIWeaponSandboxOpen();
    return TRUE;
}

void weaponSandboxShutdown(void)
{
    if (!sandboxActive) return;
    modernUIWeaponSandboxClose();
    sandboxActive = sandboxCataclysm = FALSE;
    tpGameCreated = sandboxPreviousGame;
    soundEventSelectGameBanks();
}

static void sandboxPreloadShip(ShipRace race, ShipType type, bool8 *schemes)
{
    SetInfoNeededForShipAndRelatedStaticInfo(type, race, TRUE);
    SetTeamColorForShipAndRelatedStaticInfo(type, race, schemes);
}

void weaponSandboxPreload(void)
{
    bool8 schemes[MAX_MULTIPLAYER_PLAYERS] = {TRUE, TRUE, TRUE, TRUE};
    universeFlagNothingNeeded();
    teReset();
    universeDefaultTeamColors();
    for (ShipRace race = R1; race < NUM_RACES; ++race)
    {
        for (ShipType type = FirstShipTypeOfRace[race]; type <= LastShipTypeOfRace[race]; ++type)
            sandboxPreloadShip(race, type, schemes);
    }
    if (sandboxCataclysm)
    {
        for (ShipType type = CATA_FIRST_SHIP; type <= CATA_LAST_SHIP; ++type)
            sandboxPreloadShip(R1, type, schemes);
        for (ShipType type = CATA_BEAST_FIRST; type <= CATA_BEAST_LAST; ++type)
            sandboxPreloadShip(R1, type, schemes);
    }
}

void weaponSandboxStartWorld(void)
{
    universe.backgroundColor = colRGB(8, 12, 19);
    btgLoad("BTG\\default.btg");
    universeSwitchToPlayer(0);
    mrCamera = &universe.mainCameraCommand.actualcamera;
    mrCamera->distance = 3600.0f;
    cameraSetEyePosition(mrCamera);
    soundEventSelectGameBanks();
}

udword weaponSandboxShipId(const Ship *ship)
{
    return ship ? (udword)ship->shipID.shipNumber + 1u : 0;
}

Ship *weaponSandboxFind(udword id)
{
    ShipID shipId;
    if (!sandboxActive || !id) return NULL;
    shipId.shipNumber = (uword)(id - 1u);
    Ship *ship = ShipIDtoShip(shipId, FALSE);
    return ship && !(ship->flags & (SOF_Dead | SOF_Hide)) ? ship : NULL;
}

Ship *weaponSandboxPlace(ShipRace race, ShipType type, unsigned team, vector *position)
{
    if (!sandboxActive || team >= WEAPON_SANDBOX_TEAMS) return NULL;
    const ShipStaticInfo *info = GetShipStaticInfoSafe(type, race);
    if (!info) return NULL;

    for (Node *node = universe.ShipList.head; node; node = node->next)
    {
        const Ship *other = listGetStructOfNode(node);
        if (!(other->flags & (SOF_Dead | SOF_Hide)))
        {
            vector offset;
            const real32 clearance = info->staticheader.staticCollInfo.collspheresize +
                                     other->staticinfo->staticheader.staticCollInfo.collspheresize;
            vecSub(offset, *position, other->posinfo.position);
            if (vecMagnitudeSquared(offset) < clearance * clearance) return NULL;
        }
    }

    Player *owner = &universe.players[team];
    Ship *ship = univAddShip(type, race, position, owner, 0);
    if (!ship) return NULL;
    ship->colorScheme = (ubyte)team;
    ship->tacticstype = Evasive;
    if (ship->gunInfo)
    {
        for (sdword i = 0; i < ship->gunInfo->numGuns; ++i)
        {
            Gun *gun = &ship->gunInfo->guns[i];
            gun->lasttimefired = universe.totaltimeelapsed - gun->gunstatic->firetime;
        }
    }
    bitSet(ship->specialFlags2, SPECIAL_2_CataBeastAutoFireDisabled);
    gameStatsAddShip(ship, (sdword)team);
    unitCapCreateShip(ship, owner);
    universe.collUpdateAllBlobs = TRUE;
    univUpdateRenderList();
    return ship;
}

bool32 weaponSandboxSetTeam(Ship *ship, unsigned team)
{
    if (!sandboxActive || !ship || team >= WEAPON_SANDBOX_TEAMS ||
        (ship->flags & (SOF_Dead | SOF_Hide)) ||
        (ship->specialFlags2 & SPECIAL_2_CataInfectionActive)) return FALSE;
    Player *previous = ship->playerowner;
    Player *owner = &universe.players[team];
    if (previous == owner) return TRUE;

    SelectCommand selection = {0};
    selection.numShips = 1;
    selection.ShipPtr[0] = ship;
    RemoveShipsFromDoingStuff(&universe.mainCommandLayer, &selection);
    RemoveShipFromBeingTargeted(&universe.mainCommandLayer, ship, REMOVE_PROTECT | REMOVE_DISAPPEARED);
    clRemoveShipFromSelection((SelectCommand *)&selSelected, ship);
    univRemoveShipFromHotkeyGroup(ship, FALSE);
    unitCapDeleteShip(ship, previous);
    if (previous->PlayerMothership == ship) previous->PlayerMothership = NULL;
    ship->playerowner = owner;
    ship->colorScheme = (ubyte)team;
    unitCapCreateShip(ship, owner);
    universe.collUpdateAllBlobs = TRUE;
    return TRUE;
}

bool32 weaponSandboxEngage(Ship *source, Ship *target)
{
    SelectCommand selection = {0};
    AttackCommand attack = {0};
    if (!sandboxActive || !source || !target || source == target ||
        source->playerowner == target->playerowner || (source->flags & SOF_Disabled))
        return FALSE;

    selection.numShips = 1;
    selection.ShipPtr[0] = source;
    attack.numTargets = 1;
    attack.TargetPtr[0] = (SpaceObjRotImpTarg *)target;
    universePause = FALSE;
    if (sandboxCataclysm && source->gunInfo)
    {
        for (sdword i = 0; i < source->gunInfo->numGuns; ++i)
        {
            if (source->gunInfo->guns[i].gunstatic->cataWeaponClass == CATA_INFECTION_WEAPON_CLASS)
            {
                clWrapSpecial(&universe.mainCommandLayer, &selection, (SpecialCommand *)&attack);
                return TRUE;
            }
        }
    }
    clWrapAttack(&universe.mainCommandLayer, &selection, &attack);
    return TRUE;
}

void weaponSandboxFrame(const Ship *ship)
{
    MaxSelection focus = {0};
    if (!sandboxActive) return;
    if (ship) focus.ShipPtr[focus.numShips++] = (Ship *)ship;
    else
    {
        for (Node *node = universe.ShipList.head; node && focus.numShips < COMMAND_MAX_SHIPS; node = node->next)
        {
            Ship *member = listGetStructOfNode(node);
            if (!(member->flags & (SOF_Dead | SOF_Hide))) focus.ShipPtr[focus.numShips++] = member;
        }
    }
    if (focus.numShips) ccFocusClose(&universe.mainCameraCommand, (FocusCommand *)&focus);
}
