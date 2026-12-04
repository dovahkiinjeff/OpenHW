/* The arena uses the main scene and camera. This panel only edits its roster. */
typedef struct WeaponSandboxCatalogEntry
{
    ShipType type;
    ShipRace race;
} WeaponSandboxCatalogEntry;

enum { WSB_MaxCatalog = TOTAL_NUM_SHIPS * NUM_RACES, WSB_MaxSelection = 128 };

static struct
{
    regionhandle region;
    WeaponSandboxCatalogEntry catalog[WSB_MaxCatalog];
    sdword catalogCount, asset, scroll, downX, downY;
    unsigned team;
    bool32 roster, placing, editing, collapsed, exitRequested;
    udword selected[WSB_MaxSelection], shooter, target;
    sdword selectedCount;
    char query[40], status[128];
} wsb;

typedef struct WeaponSandboxLayout
{
    rectangle panel, toggle, tabs[2], search, list, teams[WEAPON_SANDBOX_TEAMS];
    rectangle rowAction[3], runAction[2], viewAction[2], status;
    sdword rowHeight, rows;
} WeaponSandboxLayout;

static rectangle wsbCell(rectangle row, sdword index, sdword count)
{
    const sdword width = row.x1 - row.x0;
    return muiRect(row.x0 + width * index / count, row.y0,
                   row.x0 + width * (index + 1) / count - uiScaleSize(4), row.y1);
}

static WeaponSandboxLayout wsbLayout(void)
{
    WeaponSandboxLayout layout;
    sdword left = uiScaleSize(12), top = uiScaleSize(52);
    sdword width = min(uiScaleSize(382), MAIN_WindowWidth - 2 * left);
    sdword bottom = min(top + uiScaleSize(680), MAIN_WindowHeight - uiScaleSize(118));
    sdword x = left + uiScaleSize(10), right = left + width - uiScaleSize(8);
    const sdword h = uiScaleSize(30), gap = uiScaleSize(4);
    rectangle tabs = muiRect(x, top + uiScaleSize(37), right, top + uiScaleSize(37) + h);
    layout.panel = muiRect(left, top, left + width, bottom);
    layout.toggle = muiRect(right - uiScaleSize(62), top + gap, right - gap, top + h);
    if (wsb.collapsed) layout.panel.y1 = top + uiScaleSize(37);
    layout.tabs[0] = wsbCell(tabs, 0, 2);
    layout.tabs[1] = wsbCell(tabs, 1, 2);
    layout.search = muiRect(x, tabs.y1 + gap, right - gap, tabs.y1 + gap + h);
    layout.rowHeight = h;
    layout.list = muiRect(x, layout.search.y1 + gap, right - gap, bottom - 5 * h - gap);
    layout.rows = max(0, (layout.list.y1 - layout.list.y0) / layout.rowHeight);
    rectangle row = muiRect(x, bottom - 5 * h, right, bottom - 4 * h - gap);
    for (sdword i = 0; i < WEAPON_SANDBOX_TEAMS; ++i) layout.teams[i] = wsbCell(row, i, WEAPON_SANDBOX_TEAMS);
    row.y0 += h; row.y1 += h;
    for (sdword i = 0; i < 3; ++i) layout.rowAction[i] = wsbCell(row, i, 3);
    row.y0 += h; row.y1 += h;
    for (sdword i = 0; i < 2; ++i) layout.runAction[i] = wsbCell(row, i, 2);
    row.y0 += h; row.y1 += h;
    for (sdword i = 0; i < 2; ++i) layout.viewAction[i] = wsbCell(row, i, 2);
    layout.status = muiRect(x, bottom - h + gap, right - gap, bottom);
    return layout;
}

static bool32 wsbMatches(const WeaponSandboxCatalogEntry *entry)
{
    char text[160];
    snprintf(text, sizeof(text), "%s %s.shp %s", ShipTypeToNiceStr(entry->type),
             ShipTypeToStr(entry->type), ShipRaceToStr(entry->race));
    for (char *c = text; *c; ++c) *c = (char)tolower((unsigned char)*c);
    return strstr(text, wsb.query) != NULL;
}

typedef struct WeaponSandboxRows
{
    sdword count;
    udword value[WSB_MaxCatalog];
} WeaponSandboxRows;

static void wsbRows(WeaponSandboxRows *rows, sdword visible)
{
    rows->count = 0;
    if (wsb.roster)
    {
        for (Node *node = universe.ShipList.head; node && rows->count < WSB_MaxCatalog; node = node->next)
        {
            Ship *ship = listGetStructOfNode(node);
            if (!(ship->flags & (SOF_Dead | SOF_Hide)))
                rows->value[rows->count++] = weaponSandboxShipId(ship);
        }
    }
    else
    {
        for (sdword i = 0; i < wsb.catalogCount; ++i)
            if (wsbMatches(&wsb.catalog[i])) rows->value[rows->count++] = (udword)i;
        if (wsb.asset < 0 || !wsbMatches(&wsb.catalog[wsb.asset]))
            wsb.asset = rows->count ? (sdword)rows->value[0] : -1;
    }
    wsb.scroll = muiClamp(wsb.scroll, 0, max(0, rows->count - visible));
}

static Ship *wsbPrimary(void)
{
    return wsb.selectedCount ? weaponSandboxFind(wsb.selected[wsb.selectedCount - 1]) : NULL;
}

static bool32 wsbSelected(udword id)
{
    for (sdword i = 0; i < wsb.selectedCount; ++i)
        if (wsb.selected[i] == id) return TRUE;
    return FALSE;
}

static void wsbSelect(udword id, bool32 extend)
{
    if (!extend) wsb.selectedCount = 0;
    for (sdword i = 0; i < wsb.selectedCount; ++i)
    {
        if (wsb.selected[i] == id)
        {
            memmove(&wsb.selected[i], &wsb.selected[i + 1],
                    (size_t)(--wsb.selectedCount - i) * sizeof(wsb.selected[0]));
            return;
        }
    }
    if (wsb.selectedCount < WSB_MaxSelection)
        wsb.selected[wsb.selectedCount++] = id;
}

static void wsbButton(const rectangle *rect, const char *text, bool32 active)
{
    muiDrawButtonRect(rect, text, active, muiPointIn(rect, mouseCursorX(), mouseCursorY()));
}

static void wsbDraw(regionhandle region)
{
    WeaponSandboxLayout layout = wsbLayout();
    WeaponSandboxRows rows;
    char text[160];
    region->rect = layout.panel;
    if (!gameIsRunning || !mrRenderMainScreen || smSensorsActive) return;

    muiFill(&layout.panel, colRGBA(12, 21, 29, 243));
    primRectOutline2(&layout.panel, 1, muiLineSoft);
    muiText(layout.search.x0, layout.panel.y0 + uiScaleSize(9), muiPaper, "WEAPON SANDBOX", muiHeadingFont);
    wsbButton(&layout.toggle, wsb.collapsed ? "SHOW" : "HIDE", FALSE);
    if (wsb.collapsed) return;
    wsbRows(&rows, layout.rows);
    wsbButton(&layout.tabs[0], "SHIP CATALOG", !wsb.roster);
    wsbButton(&layout.tabs[1], "ARENA ROSTER", wsb.roster);

    if (wsb.roster)
    {
        const Ship *source = weaponSandboxFind(wsb.shooter), *target = weaponSandboxFind(wsb.target);
        if (source && target)
        {
            vector separation;
            vecSub(separation, source->posinfo.position, target->posinfo.position);
            snprintf(text, sizeof(text), "#%u to #%u  /  %.0f units", wsb.shooter, wsb.target,
                     sqrtf(vecMagnitudeSquared(separation)));
        }
        else snprintf(text, sizeof(text), "%d ships  /  choose a shooter and target", rows.count);
        muiTextLeftAdaptiveFull(&layout.search, muiMuted, text, muiBodyFont, muiCompactFont, muiTinyFont, 0);
    }
    else wsbButton(&layout.search, wsb.query[0] ? wsb.query : "FIND A SHIP", wsb.editing);

    for (sdword i = 0; i < layout.rows && i + wsb.scroll < rows.count; ++i)
    {
        udword value = rows.value[i + wsb.scroll];
        sdword y = layout.list.y0 + i * layout.rowHeight;
        rectangle row = muiRect(layout.list.x0, y, layout.list.x1, y + layout.rowHeight - uiScaleSize(2));
        bool32 selected;
        if (wsb.roster)
        {
            Ship *ship = weaponSandboxFind(value);
            if (!ship) continue;
            selected = wsbSelected(value);
            snprintf(text, sizeof(text), "#%u  %s  /  T%u%s%s", value, ShipTypeToNiceStr(ship->shiptype),
                     ship->playerowner->playerIndex + 1, value == wsb.shooter ? "  Shooter" : "",
                     value == wsb.target ? "  Target" : "");
        }
        else
        {
            const WeaponSandboxCatalogEntry *asset = &wsb.catalog[value];
            selected = (sdword)value == wsb.asset;
            snprintf(text, sizeof(text), "%s  /  %s", ShipTypeToNiceStr(asset->type),
                     IS_CATA_SHIP(asset->type) || IS_CATA_BEAST_SHIP(asset->type) ?
                         ShipTypeToStr(asset->type) : ShipRaceToStr(asset->race));
        }
        muiFill(&row, selected ? muiSignalSoft : muiSurfaceRaised);
        row.x0 += uiScaleSize(6);
        muiTextLeftAdaptiveFull(&row, selected ? muiPaper : muiMuted, text, muiBodyFont, muiCompactFont, muiTinyFont, 0);
    }

    Ship *selected = wsbPrimary();
    for (sdword i = 0; i < WEAPON_SANDBOX_TEAMS; ++i)
    {
        snprintf(text, sizeof(text), "TEAM %d", i + 1);
        wsbButton(&layout.teams[i], text, wsb.roster && selected ?
            selected->playerowner->playerIndex == i : wsb.team == (unsigned)i);
    }
    wsbButton(&layout.rowAction[0], wsb.roster ? "SET SHOOTER" : wsb.placing ? "CANCEL" : "PLACE SHIP", wsb.placing);
    if (wsb.roster) wsbButton(&layout.rowAction[1], "SET TARGET", FALSE);
    wsbButton(&layout.rowAction[2], wsb.roster ? "REMOVE" : "FRAME ALL", FALSE);
    wsbButton(&layout.runAction[0], "ENGAGE", FALSE);
    wsbButton(&layout.runAction[1], universePause ? "RESUME" : "PAUSE", universePause);
    wsbButton(&layout.viewAction[0], wsb.roster ? "FRAME SELECTION" : "VIEW ROSTER", FALSE);
    wsbButton(&layout.viewAction[1], "EXIT ARENA", FALSE);
    muiTextLeftAdaptiveFull(&layout.status, muiSignal, wsb.status, muiBodyFont, muiCompactFont, muiTinyFont, 0);
}

static void wsbSetEditing(bool32 editing)
{
    wsb.editing = editing;
    for (regionhandle key = wsb.region->child; key; key = key->next)
        regFilterSet(key, editing ? RPE_KeyDown : 0);
}

static void wsbShowRoster(bool32 roster)
{
    wsb.roster = roster;
    wsbSetEditing(FALSE);
    wsb.placing = FALSE;
    wsb.scroll = 0;
    wsb.status[0] = '\0';
}

static void wsbStatus(const char *text)
{
    snprintf(wsb.status, sizeof(wsb.status), "%s", text);
}

static udword wsbProcess(regionhandle region, smemsize id, udword event, udword data)
{
    (void)region; (void)data;
    if (!gameIsRunning || !mrRenderMainScreen || smSensorsActive) return 0;
    if (event == RPE_KeyDown)
    {
        if (!wsb.editing) return 0;
        size_t length = strlen(wsb.query);
        char c = 0;
        if (id == RETURNKEY || id == ESCKEY) wsbSetEditing(FALSE);
        else if (id == BACKSPACEKEY && length) wsb.query[length - 1] = '\0';
        else if (id >= AKEY && id <= ZKEY) c = (char)('a' + id - AKEY);
        else if (id >= SDL_SCANCODE_1 && id <= SDL_SCANCODE_9) c = (char)('1' + id - SDL_SCANCODE_1);
        else if (id == ZEROKEY) c = '0';
        else if (id == SPACEKEY) c = ' ';
        else if (id == MINUSKEY) c = '-';
        if (c && length + 1 < sizeof(wsb.query))
        {
            wsb.query[length] = c;
            wsb.query[length + 1] = '\0';
        }
        wsb.scroll = 0;
        return RPR_Redraw;
    }

    const sdword x = mouseCursorX(), y = mouseCursorY();
    WeaponSandboxLayout layout = wsbLayout();
    if (event == RPE_WheelDown || event == RPE_WheelUp)
    {
        if (muiPointIn(&layout.list, x, y)) wsb.scroll += event == RPE_WheelDown ? 3 : -3;
        return RPR_Redraw;
    }
    if (event != RPE_ReleaseLeft) return RPR_Redraw;

    if (muiPointIn(&layout.toggle, x, y))
    {
        wsb.collapsed = !wsb.collapsed;
        wsb.placing = FALSE;
        wsbSetEditing(FALSE);
    }
    else if (wsb.collapsed) return RPR_Redraw;
    else if (muiPointIn(&layout.tabs[0], x, y)) wsbShowRoster(FALSE);
    else if (muiPointIn(&layout.tabs[1], x, y)) wsbShowRoster(TRUE);
    else if (muiPointIn(&layout.search, x, y) && !wsb.roster) wsbSetEditing(!wsb.editing);
    else
    {
        wsbSetEditing(FALSE);
        if (muiPointIn(&layout.list, x, y))
        {
            WeaponSandboxRows rows;
            wsbRows(&rows, layout.rows);
            sdword index = wsb.scroll + (y - layout.list.y0) / layout.rowHeight;
            if (index < rows.count)
            {
                if (wsb.roster) wsbSelect(rows.value[index], keyIsHit(SHIFTKEY) || keyIsHit(RSHIFTKEY));
                else wsb.asset = (sdword)rows.value[index];
            }
            return RPR_Redraw;
        }
        for (unsigned team = 0; team < WEAPON_SANDBOX_TEAMS; ++team)
        {
            if (!muiPointIn(&layout.teams[team], x, y)) continue;
            if (!wsb.roster) wsb.team = team;
            else
            {
                sdword changed = 0;
                for (sdword i = 0; i < wsb.selectedCount; ++i)
                    changed += weaponSandboxSetTeam(weaponSandboxFind(wsb.selected[i]), team) != FALSE;
                snprintf(wsb.status, sizeof(wsb.status), "%d selected ships assigned to Team %u", changed, team + 1);
            }
            return RPR_Redraw;
        }
        Ship *selected = wsbPrimary();
        if (muiPointIn(&layout.rowAction[0], x, y))
        {
            if (wsb.roster) wsb.shooter = weaponSandboxShipId(selected);
            else if (wsb.asset >= 0)
            {
                wsb.placing = !wsb.placing;
                wsbStatus(wsb.placing ? "Click in space to place ships" : "Placement cancelled");
            }
        }
        else if (muiPointIn(&layout.rowAction[1], x, y))
        {
            if (wsb.roster) wsb.target = weaponSandboxShipId(selected);
        }
        else if (muiPointIn(&layout.rowAction[2], x, y))
        {
            if (wsb.roster && selected)
            {
                for (sdword i = 0; i < wsb.selectedCount; ++i)
                {
                    Ship *ship = weaponSandboxFind(wsb.selected[i]);
                    if (ship) univReallyRemoveShipForTransformation(ship);
                }
                wsb.selectedCount = 0;
                wsbStatus("Selected ships removed");
            }
            else if (!wsb.roster) weaponSandboxFrame(NULL);
        }
        else if (muiPointIn(&layout.runAction[0], x, y))
        {
            if (weaponSandboxEngage(weaponSandboxFind(wsb.shooter), weaponSandboxFind(wsb.target)))
                wsbStatus("Engaging target");
            else wsbStatus("Choose a shooter and target on different teams");
        }
        else if (muiPointIn(&layout.runAction[1], x, y)) universePause = !universePause;
        else if (muiPointIn(&layout.viewAction[0], x, y))
        {
            if (wsb.roster) weaponSandboxFrame(selected);
            else wsbShowRoster(TRUE);
        }
        else if (muiPointIn(&layout.viewAction[1], x, y)) wsb.exitRequested = TRUE;
    }
    return RPR_Redraw;
}

void modernUIWeaponSandboxOpen(void)
{
    WeaponSandboxLayout layout = wsbLayout();
    for (ShipRace race = R1; race < NUM_RACES; ++race)
    {
        for (ShipType type = FirstShipTypeOfRace[race]; type <= LastShipTypeOfRace[race]; ++type)
            if (GetShipStaticInfoSafe(type, race))
                wsb.catalog[wsb.catalogCount++] = (WeaponSandboxCatalogEntry){type, race};
    }
    if (weaponSandboxCataclysm())
    {
        for (ShipType type = CATA_FIRST_SHIP; type <= CATA_BEAST_LAST; ++type)
        {
            if ((IS_CATA_SHIP(type) || IS_CATA_BEAST_SHIP(type)) && GetShipStaticInfoSafe(type, R1))
                wsb.catalog[wsb.catalogCount++] = (WeaponSandboxCatalogEntry){type, R1};
        }
    }
    wsb.asset = wsb.catalogCount ? 0 : -1;
    wsbStatus("Choose a ship to place");
    wsb.region = regChildAlloc(ghMainRegion, 0, layout.panel.x0, layout.panel.y0,
        layout.panel.x1 - layout.panel.x0, layout.panel.y1 - layout.panel.y0, 0,
        RPE_LeftClick | RPE_WheelUp | RPE_WheelDown | RPE_DrawEveryFrame);
    regDrawFunctionSet(wsb.region, wsbDraw);
    regFunctionSet(wsb.region, wsbProcess);
    for (sdword key = AKEY; key <= ZKEY; ++key) regKeyChildAlloc(wsb.region, key, RPE_KeyDown, wsbProcess, 1, key);
    for (sdword key = SDL_SCANCODE_1; key <= SDL_SCANCODE_0; ++key)
        regKeyChildAlloc(wsb.region, key, RPE_KeyDown, wsbProcess, 1, key);
    const sdword keys[] = {RETURNKEY, ESCKEY, BACKSPACEKEY, SPACEKEY, MINUSKEY};
    for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
        regKeyChildAlloc(wsb.region, keys[i], RPE_KeyDown, wsbProcess, 1, keys[i]);
    wsbSetEditing(FALSE);
}

void modernUIWeaponSandboxClose(void)
{
    if (wsb.region) regRegionDelete(wsb.region);
    memset(&wsb, 0, sizeof(wsb));
}

bool32 modernUIWeaponSandboxExitRequested(void) { return wsb.exitRequested; }

bool32 modernUIWeaponSandboxPlace(udword event)
{
    if (!mrCamera || !wsb.region || smSensorsActive) return FALSE;
    if (event == RPE_PressLeft)
    {
        wsbSetEditing(FALSE);
        wsb.downX = mouseCursorX();
        wsb.downY = mouseCursorY();
        return wsb.placing;
    }
    if (event != RPE_ReleaseLeft) return FALSE;
    if (!wsb.placing)
    {
        if (wsb.roster && !wsb.collapsed && abs(mouseCursorX() - wsb.downX) < 5 &&
            abs(mouseCursorY() - wsb.downY) < 5)
        {
            SpaceObj *objects[WSB_MaxCatalog];
            sdword count = 0;
            for (Node *node = universe.ShipList.head; node && count < WSB_MaxCatalog; node = node->next)
            {
                Ship *ship = listGetStructOfNode(node);
                if (!(ship->flags & (SOF_Dead | SOF_Hide))) objects[count++] = (SpaceObj *)ship;
            }
            SpaceObj *picked = selClickFromArray(objects, count, mouseCursorX(), mouseCursorY());
            if (picked) wsbSelect(weaponSandboxShipId((Ship *)picked), keyIsHit(SHIFTKEY) || keyIsHit(RSHIFTKEY));
        }
        return FALSE;
    }

    vector ray, normal, position;
    cameraRayCast(&ray, mrCamera, mouseCursorX(), mouseCursorY(), MAIN_WindowWidth, MAIN_WindowHeight);
    vecSub(normal, mrCamera->lookatpoint, mrCamera->eyeposition);
    const real32 facing = vecDotProduct(ray, normal);
    if (facing <= 1.0f || wsb.asset < 0) return TRUE;
    vecScalarMultiply(position, ray, vecMagnitudeSquared(normal) / facing);
    vecAddTo(position, mrCamera->eyeposition);
    const WeaponSandboxCatalogEntry *entry = &wsb.catalog[wsb.asset];
    Ship *ship = weaponSandboxPlace(entry->race, entry->type, wsb.team, &position);
    if (ship)
    {
        wsbSelect(weaponSandboxShipId(ship), FALSE);
        snprintf(wsb.status, sizeof(wsb.status), "%s placed on Team %u", ShipTypeToNiceStr(entry->type), wsb.team + 1);
    }
    else wsbStatus("Could not place this ship here");
    return TRUE;
}
