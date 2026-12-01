#ifndef CATACLYSM_DISGUISE_H
#define CATACLYSM_DISGUISE_H

#include "ShipSelect.h"

struct Player;

enum
{
    CATA_DISGUISE_MY_SHIPS = 0,
    CATA_DISGUISE_ENEMY_SHIPS = 1,
    CATA_DISGUISE_ASTEROIDS = 8,
    CATA_DISGUISE_GROUP_CAPACITY = 84
};

typedef struct
{
    sdword group, index, type;
    ShipRace race;
} CataDisguiseMenuChoice;

extern CustShipHeader CataMimicHeader;
extern CustShipHeader CataMCVHeader;

void cataDisguiseRegister(sdword group, const char *name);
void cataDisguiseSetGroupLimit(sdword group, sdword limit);
void cataDisguiseApply(GrowSelection *ships, const char *name, sdword color);
void cataDisguiseRemove(GrowSelection *ships);
sdword cataDisguiseMenuChoices(const SelectCommand *ships, sdword group,
                             CataDisguiseMenuChoice choices[CATA_DISGUISE_GROUP_CAPACITY]);
const char *cataDisguiseMenuChoiceName(const CataDisguiseMenuChoice *choice);
void cataDisguiseMenuApply(const SelectCommand *ships, const CataDisguiseMenuChoice *choice);
bool32 cataDisguiseMenuCanReveal(const SelectCommand *ships);
void cataDisguiseMenuReveal(const SelectCommand *ships);
void cataDisguiseForget(Ship *ship);
lodinfo *cataDisguiseVisual(const Ship *ship, sdword *color, real32 *morph, real32 *radius);
bool32 cataDisguiseIsAsteroid(const Ship *ship);
bool32 cataDisguiseConcealsFrom(const Ship *ship, const struct Player *observer);
bool32 cataDisguiseConcealsRaider(const Ship *ship, const struct Player *observer);

#endif
