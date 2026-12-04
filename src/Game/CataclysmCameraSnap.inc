/* Owned 0042e140/0042e180 and the snap branch of 0042d510. The byte at
   CameraCommand+0x69 is a one-shot pose snap, NOT Camera.ignoreZoom (+0x68).
   Keep it out of the host's saved Camera/CameraCommand ABI. */
void cataCampaignCameraRequestSnap(real32 distance)
{
    sdword bits;memcpy(&bits,&distance,sizeof(bits));
    if(distance!=0)savedSet("CataCameraSnapDistance",bits);
    savedSet("CataCameraSnapPending",1);
}
bool32 cataCampaignCameraConsumeSnap(CameraCommand *command)
{
    AIVar *pending,*distanceVar;sdword bits;real32 distance;Camera *desired;
    if(command!=&universe.mainCameraCommand || !singlePlayerGame ||
       !hwIsCataclysmMission(spGetCurrentMission()))return FALSE;
    pending=aivarFind("CataCameraSnapPending");
    if(!pending || !aivarValueGet(pending) || !command->currentCameraStack)return FALSE;
    aivarValueSet(pending,0);desired=&command->currentCameraStack->remembercam;
    distanceVar=aivarFind("CataCameraSnapDistance");bits=distanceVar?aivarValueGet(distanceVar):0;
    memcpy(&distance,&bits,sizeof(distance));
    command->actualcamera.lookatpoint=desired->lookatpoint;
    command->actualcamera.angle=desired->angle;command->actualcamera.declination=desired->declination;
    if(distance>0){desired->distance=distance;command->zoomInCloseAsPossible=FALSE;aivarValueSet(distanceVar,0);}
    return TRUE;
}

void cataCampaignCameraSetChase(bool32 enabled)
{
    AIVar *chase = aivarFind("CataCameraChase");
    if (!enabled && chase && aivarValueGet(chase))
        vecSet(universe.mainCameraCommand.actualcamera.upvector, 0.0f, 0.0f, 1.0f);
    savedSet("CataCameraChase", enabled);
}

typedef enum CataCleeSanShot {
    CataCleeSanShotNone,
    CataCleeSanShotAttack,
    CataCleeSanShotConversion
} CataCleeSanShot;

static sdword cataCameraValue(const char *name)
{
    AIVar *var = aivarFind((char *)name);
    return var ? aivarValueGet(var) : 0;
}

static sdword cataCameraTime(void)
{
    return (sdword)(universe.totaltimeelapsed * 1000.0f);
}

void cataCampaignCameraBeginCleeSanAttack(const Ship *source, const Ship *target, sdword convertsAt)
{
    const sdword impactUntil = cataCameraTime() + 1000;
    savedSet("CataCleeSanCameraSource", source->shipID.shipNumber + 1);
    savedSet("CataCleeSanCameraTarget", target->shipID.shipNumber + 1);
    savedSet("CataCleeSanAttackUntil", impactUntil);
    /* The owned infection starts the hull discharges one second after impact. */
    savedSet("CataCleeSanRevealUntil", convertsAt + 3000);
}

void cataCampaignCameraShowCleeSanConversion(const Ship *target)
{
    const sdword now = cataCameraTime();
    savedSet("CataCleeSanCameraTarget", target->shipID.shipNumber + 1);
    savedSet("CataCleeSanRevealUntil", now + 3000);
}

static CataCleeSanShot cataCleeSanShotPhase(void)
{
    const sdword now = cataCameraTime();
    if (now < cataCameraValue("CataCleeSanAttackUntil"))
        return CataCleeSanShotAttack;
    if (now < cataCameraValue("CataCleeSanRevealUntil"))
        return CataCleeSanShotConversion;
    return CataCleeSanShotNone;
}

static Ship *cataCleeSanCameraActor(const char *name)
{
    const sdword stored = cataCameraValue(name);
    ShipID id;
    Ship *ship;
    if (stored <= 0) return NULL;
    id.shipNumber = (uword)(stored - 1);
    ship = ShipIDtoShip(id, FALSE);
    return ship && !(ship->flags & (SOF_Dead | SOF_Hide | SOF_Hyperspace)) ? ship : NULL;
}

bool32 cataCampaignCameraApplyCleeSanShot(CameraCommand *command)
{
    CataCleeSanShot phase;
    Ship *target, *source;
    Camera *camera;
    vector axis;
    real32 radius, halfFov;
    if (command != &universe.mainCameraCommand || !singlePlayerGame ||
        spGetCurrentMission() != MISSION_CATA_4_TEL_SECTOR)
        return FALSE;
    phase = cataCleeSanShotPhase();
    if (phase == CataCleeSanShotNone) return FALSE;
    target = cataCleeSanCameraActor("CataCleeSanCameraTarget");
    if (!target || (target->shiptype != CataEcclesiam && target->shiptype != CataEcclesiamInfected))
        return FALSE;
    source = cataCleeSanCameraActor("CataCleeSanCameraSource");
    if (phase == CataCleeSanShotAttack && (!source || source->shiptype != CataGeneticsModule))
        return FALSE;

    /* Briefly frame the beam from the side, then hold on the Clee-San for
       the entire visible infection and through the hull swap. */
    camera = &command->actualcamera;
    camera->lookatpoint = target->posinfo.position;
    radius = target->staticinfo->staticheader.staticCollInfo.collspheresize;
    if (source)
    {
        vecSub(axis, target->posinfo.position, source->posinfo.position);
        if (axis.x != 0.0f || axis.y != 0.0f)
            camera->angle = (real32)atan2(axis.y, axis.x) + PI / 2.0f;
        if (phase == CataCleeSanShotAttack)
        {
            vecScalarMultiply(axis, axis, 0.5f);
            vecSubFrom(camera->lookatpoint, axis);
            radius = max(radius, source->staticinfo->staticheader.staticCollInfo.collspheresize) +
                     (real32)sqrt(vecMagnitudeSquared(axis));
        }
    }
    halfFov = DEG_TO_RAD(min(max(camera->fieldofview, 30.0f), 90.0f) * 0.35f);
    camera->distance = max(radius / (real32)sin(halfFov), 300.0f);
    camera->declination = DEG_TO_RAD(-15.0f);
    vecSet(camera->upvector, 0.0f, 0.0f, 1.0f);
    camera->oldlookatpoint = camera->lookatpoint;
    cameraSetEyePosition(camera);
    return TRUE;
}

/* Retail 0049ad60 and 0042c2e0: chase is active only for a single ship.
   Keep the flag in campaign state so the regular pilot camera remains separate. */
Ship *cataCampaignCameraChaseShip(const CameraCommand *command)
{
    AIVar *chase;
    const FocusCommand *focus;
    if (command != &universe.mainCameraCommand || !singlePlayerGame ||
        spGetCurrentMission() != MISSION_CATA_4_TEL_SECTOR || !command->currentCameraStack)
        return NULL;
    chase = aivarFind("CataCameraChase");
    if (!chase || !aivarValueGet(chase)) return NULL;
    if (cataCleeSanShotPhase() != CataCleeSanShotNone) return NULL;
    focus = &command->currentCameraStack->focus;
    if (focus->numShips != 1 || focus->ShipPtr[0]->objtype != OBJ_ShipType)
        return NULL;
    return focus->ShipPtr[0];
}
