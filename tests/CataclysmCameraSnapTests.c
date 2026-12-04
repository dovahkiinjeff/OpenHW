#include "Universe.h"
#include "CataclysmCampaign.h"
#include "SinglePlayer.h"
#include "AIVar.h"
#include "FastMath.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
Universe universe;bool32 singlePlayerGame=TRUE;static MissionEnum mission=MISSION_CATA_2_OUTSKIRTS;
static AIVar vars[12];static int count,checks;
static Ship *cameraActors[3];
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);exit(1);}}while(0)
AIVar *aivarFind(char *key){int i;for(i=0;i<count;i++)if(!strcmp(vars[i].label,key))return &vars[i];return NULL;}
AIVar *aivarCreate(char *key){AIVar *v=&vars[count++];memset(v,0,sizeof(*v));snprintf(v->label,sizeof(v->label),"%s",key);return v;}
sdword aivarValueGet(AIVar *v){return v->value;}void aivarValueSet(AIVar *v,sdword value){v->value=value;}
static void savedSet(const char *key,sdword value){AIVar *v=aivarFind((char*)key);if(!v)v=aivarCreate((char*)key);aivarValueSet(v,value);}
MissionEnum spGetCurrentMission(void){return mission;}
Ship *ShipIDtoShip(ShipID id,bool32 inside){(void)inside;return id.shipNumber<3?cameraActors[id.shipNumber]:NULL;}
void cameraSetEyePosition(Camera *camera)
{
    camera->eyeposition.x=camera->lookatpoint.x+camera->distance*(real32)(cos(camera->angle)*cos(camera->declination));
    camera->eyeposition.y=camera->lookatpoint.y+camera->distance*(real32)(sin(camera->angle)*cos(camera->declination));
    camera->eyeposition.z=camera->lookatpoint.z-camera->distance*(real32)sin(camera->declination);
}
#include "../src/Game/CataclysmCameraSnap.inc"
int main(void)
{
    CameraCommand *camera=&universe.mainCameraCommand,other={0};CameraStackEntry entry={0};
    Ship cleeSan={0},genetics={0},converted={0};
    ShipStaticInfo researchHull={0},geneticsHull={0};
    camera->currentCameraStack=&entry;camera->zoomInCloseAsPossible=TRUE;
    entry.remembercam.lookatpoint.x=70;entry.remembercam.angle=1.25f;entry.remembercam.declination=.5f;entry.remembercam.distance=100;
    CHECK(!cataCampaignCameraConsumeSnap(camera));cataCampaignCameraRequestSnap(650);
    CHECK(!cataCampaignCameraConsumeSnap(&other));CHECK(cataCampaignCameraConsumeSnap(camera));
    CHECK(camera->actualcamera.lookatpoint.x==70&&camera->actualcamera.angle==1.25f&&camera->actualcamera.declination==.5f);
    CHECK(entry.remembercam.distance==650&&!camera->zoomInCloseAsPossible);
    CHECK(!camera->actualcamera.ignoreZoom);CHECK(!cataCampaignCameraConsumeSnap(camera));
    cataCampaignCameraRequestSnap(0);camera->zoomInCloseAsPossible=TRUE;
    CHECK(cataCampaignCameraConsumeSnap(camera)&&camera->zoomInCloseAsPossible&&entry.remembercam.distance==650);
    cataCampaignCameraRequestSnap(2472);mission=MISSION_1_KHARAK_SYSTEM;
    CHECK(!cataCampaignCameraConsumeSnap(camera));mission=MISSION_CATA_2_OUTSKIRTS;
    singlePlayerGame=FALSE;CHECK(!cataCampaignCameraConsumeSnap(camera));singlePlayerGame=TRUE;
    {AIVar saved[sizeof(vars)/sizeof(vars[0])];memcpy(saved,vars,sizeof(vars));memset(vars,0,sizeof(vars));memcpy(vars,saved,sizeof(vars));}
    CHECK(cataCampaignCameraConsumeSnap(camera)&&entry.remembercam.distance==2472);

    mission=MISSION_CATA_4_TEL_SECTOR;
    CHECK(!cataCampaignCameraChaseShip(camera));
    cataCampaignCameraSetChase(TRUE);
    CHECK(!cataCampaignCameraChaseShip(camera));
    cleeSan.objtype=OBJ_ShipType;
    entry.focus.numShips=1;
    entry.focus.ShipPtr[0]=&cleeSan;
    CHECK(cataCampaignCameraChaseShip(camera)==&cleeSan);
    CHECK(!cataCampaignCameraChaseShip(&other));
    entry.focus.numShips=2;
    CHECK(!cataCampaignCameraChaseShip(camera));
    entry.focus.numShips=1;
    mission=MISSION_1_KHARAK_SYSTEM;
    CHECK(!cataCampaignCameraChaseShip(camera));
    mission=MISSION_CATA_4_TEL_SECTOR;
    vecSet(camera->actualcamera.upvector,0.0f,1.0f,0.0f);
    cataCampaignCameraSetChase(FALSE);
    CHECK(!cataCampaignCameraChaseShip(camera));
    CHECK(camera->actualcamera.upvector.y==0.0f&&camera->actualcamera.upvector.z==1.0f);

    genetics.shiptype=CataGeneticsModule;genetics.staticinfo=&geneticsHull;
    geneticsHull.staticheader.staticCollInfo.collspheresize=900;
    cleeSan.shiptype=CataEcclesiam;cleeSan.staticinfo=&researchHull;
    cleeSan.shipID.shipNumber=1;cleeSan.posinfo.position.x=4000;
    researchHull.staticheader.staticCollInfo.collspheresize=250;
    converted=cleeSan;converted.shiptype=CataEcclesiamInfected;converted.shipID.shipNumber=2;
    cameraActors[0]=&genetics;cameraActors[1]=&cleeSan;cameraActors[2]=&converted;
    camera->actualcamera.fieldofview=90;
    universe.totaltimeelapsed=100;
    cataCampaignCameraSetChase(TRUE);
    cataCampaignCameraBeginCleeSanAttack(&genetics,&cleeSan,120000);
    CHECK(!cataCampaignCameraChaseShip(camera));
    CHECK(!cataCampaignCameraApplyCleeSanShot(&other));
    CHECK(cataCampaignCameraApplyCleeSanShot(camera));
    CHECK(camera->actualcamera.lookatpoint.x==2000 && camera->actualcamera.distance>2900);
    CHECK(fabs(camera->actualcamera.eyeposition.x-2000)<0.01);
    universe.totaltimeelapsed=101;
    CHECK(cataCampaignCameraApplyCleeSanShot(camera));
    CHECK(camera->actualcamera.lookatpoint.x==4000);
    universe.totaltimeelapsed=119.5f;
    CHECK(cataCampaignCameraApplyCleeSanShot(camera));
    CHECK(camera->actualcamera.lookatpoint.x==4000 && camera->actualcamera.distance<1000);
    universe.totaltimeelapsed=120;
    cameraActors[1]=NULL;
    cataCampaignCameraShowCleeSanConversion(&converted);
    CHECK(cataCampaignCameraApplyCleeSanShot(camera));
    CHECK(camera->actualcamera.lookatpoint.x==4000);
    universe.totaltimeelapsed=123;
    CHECK(!cataCampaignCameraApplyCleeSanShot(camera));
    printf("PASS: %d Cataclysm camera checks\n",checks);return 0;
}
