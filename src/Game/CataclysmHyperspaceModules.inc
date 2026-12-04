static bool32 spCanQueueScriptedHyperspace(const Ship *ship, bool32 arriving)
{
    /* Older saves may already contain an independently queued module. */
    return !cataShipIsAttachedComponent(ship) ||
        (arriving && bitTest(ship->flags, SOF_Hyperspace));
}

/* Carry installed modules with their host through the existing save and
   mission-loading path. They return to their native HOD mounts on arrival. */
static void spStowCataclysmModules(Ship *host)
{
    Node *node, *next;

    if (host->shiptype != CataMothership)
        return;

    for (node = universe.ShipList.head; node != NULL; node = next)
    {
        Ship *module = listGetStructOfNode(node);
        next = node->next;
        if (cataShipComponentHost(module) != host || bitTest(module->flags, SOF_Dead))
            continue;

        dockEnsureShipsInside(host);
        RemoveShipFromCommand(module);
        univRemoveShipFromOutside(module);
        dockPutShipInside(module, host);
    }
}

static void spRestoreCataclysmModules(Ship *host)
{
    Node *node, *next;

    if (host->shiptype != CataMothership || host->shipsInsideMe == NULL)
        return;

    for (node = host->shipsInsideMe->insideList.head; node != NULL; node = next)
    {
        Ship *module = ((InsideShip *)listGetStructOfNode(node))->ship;
        next = node->next;
        if (cataShipComponentHost(module) != host)
            continue;

        dockRemoveShipFromInside(module, host);
        PutShipOutsideAt(module, &host->posinfo.position, &host->posinfo.velocity, 0.0f);
    }
}

/* 0053f680 retains only command, upper engines and engineering after
   separation. 0051abb0 also removes the carried hangar on Mission 4 entry. */
static void spJettisonCataclysmLowerDeck(Ship *host)
{
    Node *node, *next;
    if (!host || host->shiptype != CataMothership || !host->shipsInsideMe)
        return;

    for (node = host->shipsInsideMe->insideList.head; node; node = next)
    {
        Ship *part = ((InsideShip *)listGetStructOfNode(node))->ship;
        next = node->next;
        if (cataShipComponentHost(part) != host)
            continue;

        switch (part->shiptype)
        {
        case CataMothershipEnginesLower:
        case CataMothershipLowerSpine:
        case CataMothershipOreCanArmour:
        case CataMothershipDockingBay:
            dockRemoveShipFromInside(part, host);
            part->howDidIDie = DEATH_Left_Behind_At_Hyperspace;
            univDeleteWipeInsideShipOutOfExistence(part);
            break;
        default:
            break;
        }
    }
}
