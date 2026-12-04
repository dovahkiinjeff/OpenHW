/* Typed imports from the owned recovery. These helpers deliberately preserve
   the Cata distinctions from similarly named HW1 APIs: order attributes are
   combined across all ships, and attackers are not filtered by proximity. */
/* Original 004998c0 -> 00417260. Cata's numeric move 22 is
   FANCYGETSHIPS; the host enum uses 25. Never compare retail enum integers. */
static bool32 cataScriptTeamIdle(AITeam *team)
{
    return team && (!team->curMove || team->curMove->type==MOVE_DONE ||
        team->curMove->type==MOVE_GETSHIPS || team->curMove->type==MOVE_FANCYGETSHIPS);
}
/* 00492d60: preserve the actual object type/attribute tests, rather than the
   reconstructed "cloaked ships" label. This is a generic object selection. */
static sdword cataScriptFindMarkedAsteroids(GrowSelection *result)
{
    Node *node;if(!result)return 0;growSelectReset(result);
    for(node=universe.SpaceObjList.head;node;node=node->next){SpaceObj *object=listGetStructOfNode(node);
        if((object->objtype==OBJ_AsteroidType && (object->attributes&0x200u)) ||
           (object->objtype==OBJ_ShipType && cataDisguiseIsAsteroid((Ship*)object)))
            growSelectAddShip(result,(Ship*)object);}
    return result->selection->numShips;
}

/* Both original mine queries return a labelled generic object selection. */
static sdword cataScriptFindMines(GrowSelection *result, Volume *volume,
                                const vector *origin, sdword radius)
{
    Node *node;
    real32 radiusSquared = (real32)radius * (real32)radius;
    if (!result || !result->selection || (!volume && !origin))
        return 0;
    growSelectReset(result);
    for (node = universe.MissileList.head; node; node = node->next)
    {
        Missile *missile = listGetStructOfNode(node);
        if (missile->missileType != MISSILE_Mine)
            continue;
        if (volume)
        {
            if (!volPointInside(volume, &missile->posinfo.position))
                continue;
        }
        else
        {
            vector offset;
            vecSub(offset, missile->posinfo.position, *origin);
            if (vecMagnitudeSquared(offset) > radiusSquared)
                continue;
        }
        growSelectAddShip(result, (Ship *)missile);
    }
    return result->selection->numShips;
}
/* Original 00493400 queries the first ship's inside/docked flag. The host's
   bit 3 means CircularGuard; its existing hide-without-hyperspace test is the
   matching inside-hangar representation used by kasfShipsSelectNotDocked. */
static bool32 cataScriptFirstShipDocked(GrowSelection *ships)
{
    Ship *ship;if(!ships || !ships->selection->numShips)return FALSE;
    ship=ships->selection->ShipPtr[0];return (ship->flags&(SOF_Hide|SOF_Hyperspace))==SOF_Hide;
}

/* Older builds auto-launched the Clee-San after docking. Resume the pending
   retail handoff with its original dock-and-stay order. */
static void cataScriptResumeCleeSanDock(AITeam *team, GrowSelection *hosts)
{
    Ship *ship, *host;
    CommandToDo *command;
    if (!team || strcmp(team->kasStateName, "C00000000_043872F5") != 0 ||
        !team->shipList.selection || team->shipList.selection->numShips != 1 ||
        !hosts || !hosts->selection || hosts->selection->numShips == 0)
        return;

    ship = team->shipList.selection->ShipPtr[0];
    host = hosts->selection->ShipPtr[0];
    if (ship->shiptype != CataEcclesiam || host->shiptype != CataMothership ||
        ship->playerowner != host->playerowner ||
        (ship->flags & (SOF_Dead | SOF_Hide | SOF_Hyperspace | SOF_Disabled)) ||
        (host->flags & (SOF_Dead | SOF_Hide | SOF_Hyperspace | SOF_Disabled)))
        return;

    command = ship->command;
    if (command && command->ordertype.order == COMMAND_DOCK && ship->dockvars.dockship == host)
    {
        ship->specialFlags |= SPECIAL_STAY_TILL_EXPLICITLAUNCH;
        return;
    }
    if (!command || command->ordertype.order == COMMAND_MILITARY_PARADE)
        kasfShipsDockStay(&team->shipList, hosts);
}

static sdword cataScriptOrderAttributes(GrowSelection *ships)
{
    sdword i,attributes=0;
    if(ships)for(i=0;i<ships->selection->numShips;i++){
        Ship *ship=ships->selection->ShipPtr[i];
        if(ship->command)attributes|=ship->command->ordertype.attributes;
    }
    return attributes;
}
/* Original 00498630 / 00494450. Output may alias the input selection: retain
   a copy before clearing it, as the original callers use separate stores. */
static sdword cataScriptFindAttackers(GrowSelection *targets,GrowSelection *result)
{
    Node *node;GrowSelection copy;sdword i;
    if(!result)return 0;
    growSelectInit(&copy);
    if(targets)for(i=0;i<targets->selection->numShips;i++)
        growSelectAddShip(&copy,targets->selection->ShipPtr[i]);
    growSelectReset(result);
    if(copy.selection->numShips)for(node=universe.mainCommandLayer.todolist.head;node;node=node->next){
        CommandToDo *command=(CommandToDo *)listGetStructOfNode(node);
        if((command->ordertype.order==COMMAND_ATTACK ||
            (command->ordertype.attributes&(COMMAND_MASK_PASSIVE_ATTACKING|COMMAND_MASK_ATTACKING_AND_MOVING))) &&
            command->attack && AnyOfTheseShipsAreInSelection(copy.selection,(SelectCommand *)command->attack)){
            for(i=0;i<command->selection->numShips;i++)
                growSelectAddShipNoDuplication(result,command->selection->ShipPtr[i]);
        }
    }
    growSelectClose(&copy);return result->selection->numShips;
}
static void cataScriptVariableDestroy(uint32_t id)
{
    char key[32];
    cataScriptVariableKey(cataKasScope,id,key,sizeof(key));
    if(aivarFind(key))aivarDestroy(aivarFind(key));
}
static void cataScriptTimerDestroy(uint32_t id)
{
    char key[32];cataScriptScopedKey(cataKasScope,id,key,sizeof(key));timTimerDestroy(key);
}
static void cataScriptSelectionCopy(GrowSelection *copy,GrowSelection *source)
{
    sdword i;growSelectInit(copy);
    if(source)for(i=0;i<source->selection->numShips;i++)growSelectAddShip(copy,source->selection->ShipPtr[i]);
}
/* 004950d0 follows the command's protect list, including guards that are
   passively attacking while they escort their assigned ship. */
static sdword cataScriptSelectEscorts(GrowSelection *result, GrowSelection *actors,
                                       GrowSelection *targets)
{
    GrowSelection found;
    sdword i;
    if (!result)
        return 0;

    growSelectInit(&found);
    if (actors && targets && targets->selection->numShips)
        for (i = 0; i < actors->selection->numShips; ++i)
        {
            Ship *actor = actors->selection->ShipPtr[i];
            CommandToDo *command = actor->command;
            if (command && command->protect &&
                AnyOfTheseShipsAreInSelection(targets->selection, (SelectCommand *)command->protect))
                growSelectAddShip(&found, actor);
        }

    growSelectReset(result);
    for (i = 0; i < found.selection->numShips; ++i)
        growSelectAddShip(result, found.selection->ShipPtr[i]);
    growSelectClose(&found);
    return result->selection->numShips;
}

/* 00498ae0/00498b00 consumes the marker as each converted hull is selected.
   The script uses this operation to populate the infected raid teams. */
static sdword cataScriptSelectConverted(GrowSelection *result, GrowSelection *source)
{
    GrowSelection input;
    sdword i;
    if (!result)
        return 0;
    cataScriptSelectionCopy(&input, source);
    growSelectReset(result);
    for (i = 0; i < input.selection->numShips; ++i)
    {
        Ship *ship = input.selection->ShipPtr[i];
        if (!bitTest(ship->specialFlags2, SPECIAL_2_CataRecentlyConverted))
            continue;
        bitClear(ship->specialFlags2, SPECIAL_2_CataRecentlyConverted);
        growSelectAddShip(result, ship);
    }
    growSelectClose(&input);
    return result->selection->numShips;
}

/* 004954d0 -> predicate 004954f0, arg1=0. This filters ownership and
   original script-control status, not salvage hull classes. Original hull
   9 is the Hive Frigate's Swarmer; never compare with host ShipType 9. */
static sdword cataScriptSelectPlayerCombatShips(GrowSelection *result,GrowSelection *source)
{
    GrowSelection input;sdword i;if(!result)return 0;
    cataScriptSelectionCopy(&input,source);growSelectReset(result);
    for(i=0;i<input.selection->numShips;i++){
        Ship *ship=input.selection->ShipPtr[i];
        if(ship->playerowner->playerIndex==0 &&
           !(ship->specialFlags2&SPECIAL_2_CataScriptControlled) && cataShipOriginalID(ship)!=9)
            growSelectAddShip(result,ship);
    }
    growSelectClose(&input);return result->selection->numShips;
}
/* Original 00495410/00495430: intersection with a supplied selection. */
static sdword cataScriptSelectMembers(GrowSelection *result,GrowSelection *source,GrowSelection *members)
{
    GrowSelection input,match;sdword i,j;
    if(!result)return 0;
    cataScriptSelectionCopy(&input,source);cataScriptSelectionCopy(&match,members);growSelectReset(result);
    for(i=0;i<input.selection->numShips;i++)for(j=0;j<match.selection->numShips;j++)
        if(input.selection->ShipPtr[i]==match.selection->ShipPtr[j]){
            growSelectAddShip(result,input.selection->ShipPtr[i]);break;
        }
    growSelectClose(&input);growSelectClose(&match);return result->selection->numShips;
}
/* Original 0049ad80 traverses shipsInsideMe. The reconstructed name
   "linked ships" does not mean Kuun-Lan subsystem attachments. */
static sdword cataScriptSelectInside(GrowSelection *result,GrowSelection *source)
{
    GrowSelection input;sdword i;Node *node;
    if(!result)return 0;cataScriptSelectionCopy(&input,source);growSelectReset(result);
    for(i=0;i<input.selection->numShips;i++){
        Ship *host=input.selection->ShipPtr[i];
        if(!host->shipsInsideMe)continue;
        for(node=host->shipsInsideMe->insideList.head;node;node=node->next)
            growSelectAddShipNoDuplication(result,((InsideShip*)listGetStructOfNode(node))->ship);
    }
    growSelectClose(&input);return result->selection->numShips;
}
/* 00495180/004951d0 selects actors physically attached to the first target;
   original iterator 004fc650 accepts the five salvager hull identities. */
static sdword cataScriptSelectSalvagers(GrowSelection *result,GrowSelection *source,GrowSelection *targets)
{
    GrowSelection input;Ship *target;sdword i;if(!result)return 0;
    target=targets && targets->selection->numShips?targets->selection->ShipPtr[0]:NULL;
    cataScriptSelectionCopy(&input,source);growSelectReset(result);
    if(target)for(i=0;i<input.selection->numShips;i++){
        Ship *ship=input.selection->ShipPtr[i];
        if((ship->shiptype==CataWorker || ship->shiptype==SalCapCorvette || ship->shiptype==P1StandardCorvette) &&
           ship->clampInfo && ship->clampInfo->host==(SpaceObjRotImpTarg*)target)growSelectAddShip(result,ship);
    }
    growSelectClose(&input);return result->selection->numShips;
}
/* Retail 00499c70 derives the race from the requested ship identity.
   OpenHW shares standard ship IDs across Kushan and Taiidan, whose original
   names retain the k/t prefix. Slipgates use R1 storage even for P1 launches. */
static ShipRace cataScriptReinforcementRace(ShipType type,const char *name,ShipRace hostRace)
{
    if(type>STD_LAST_SHIP)return GetValidRaceForShipType(type);
    if(name[0]=='k' || name[0]=='K')return R1;
    if(name[0]=='t' || name[0]=='T')return R2;
    return hostRace;
}

/* 004995e0 -> 0052a060 tests bit 14 of original ship static flags.
   0053b8c0 sets that bit for dSlipgateSmall/Medium/Large (112..114).
   The recovered SSTATF_BeastShip name is incorrect. */
static sdword cataScriptSelectGates(Volume *volume,GrowSelection *result)
{
    Node *node;if(!result)return 0;growSelectReset(result);if(!volume)return 0;
    for(node=universe.ShipList.head;node;node=node->next){Ship *ship=listGetStructOfNode(node);
        if(ship->shiptype==CataSlipgateLarge && !(ship->flags&(SOF_Dead|SOF_Hide|SOF_Hyperspace)) &&
           volPointInside(volume,&ship->posinfo.position))growSelectAddShip(result,ship);}
    return result->selection->numShips;
}
/* Original 0049a790 returns targets of passive-attack commands containing
   the input actors, unlike the inverse attacker query above. */
static sdword cataScriptOrderTargets(GrowSelection *actors,GrowSelection *result)
{
    GrowSelection input,found;Node *node;sdword i;
    if(!result)return 0;cataScriptSelectionCopy(&input,actors);growSelectInit(&found);
    if(input.selection->numShips)for(node=universe.mainCommandLayer.todolist.head;node;node=node->next){
        CommandToDo *command=(CommandToDo*)listGetStructOfNode(node);
        if(!(command->ordertype.attributes&COMMAND_MASK_PASSIVE_ATTACKING) || !command->attack ||
           !AnyOfTheseShipsAreInSelection(input.selection,command->selection))continue;
        for(i=0;i<command->attack->numTargets;i++)
            growSelectAddShipNoDuplication(&found,(Ship*)command->attack->TargetPtr[i]);
    }
    growSelectReset(result);
    for(i=0;i<found.selection->numShips;i++)growSelectAddShip(result,found.selection->ShipPtr[i]);
    growSelectClose(&found);growSelectClose(&input);return result->selection->numShips;
}
