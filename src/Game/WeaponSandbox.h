#ifndef OPENHW_WEAPON_SANDBOX_H
#define OPENHW_WEAPON_SANDBOX_H

#include "SpaceObj.h"

enum { WEAPON_SANDBOX_TEAMS = 4 };

bool32 weaponSandboxActive(void);
bool32 weaponSandboxCataclysm(void);
void weaponSandboxRequest(bool32 cataclysm);
bool32 weaponSandboxPump(void);
void weaponSandboxShutdown(void);
const char *weaponSandboxStatus(void);
void weaponSandboxPreload(void);
void weaponSandboxStartWorld(void);
Ship *weaponSandboxFind(udword id);
udword weaponSandboxShipId(const Ship *ship);
Ship *weaponSandboxPlace(ShipRace race, ShipType type, unsigned team, vector *position);
bool32 weaponSandboxSetTeam(Ship *ship, unsigned team);
bool32 weaponSandboxEngage(Ship *source, Ship *target);
void weaponSandboxFrame(const Ship *ship);

void modernUIWeaponSandboxOpen(void);
void modernUIWeaponSandboxClose(void);
bool32 modernUIWeaponSandboxPlace(udword event);
bool32 modernUIWeaponSandboxExitRequested(void);

#endif
