#include "Universe.h"
#include "ConsMgr.h"
#include "CataclysmCampaign.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define ITEM_CLASS 0
#define ITEM_SHIP 1
#include "../src/Game/CataclysmBuildList.inc"
static int checks;
#define CHECK(x) do {++checks;if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);exit(1);}}while(0)
int hwCataResearchDuration(const char *name){
    if(!strcmp(name,"TECH_LINK") || !strcmp(name,"TECH_AFTERBURNER"))return 175;
    if(!strcmp(name,"TECH_REPAIR") || !strcmp(name,"TECH_SALVAGE"))return 30;
    if(!strcmp(name,"TECH_DRIVE_FIGHTER"))return 45;
    if(!strcmp(name,"TECH_MIMIC"))return 200;
    if(!strcmp(name,"TECH_MICRO_SHIP"))return 100;
    if(!strcmp(name,"TECH_RESEARCH_CLEESAN_ATTACK"))return 240;
    if(!strcmp(name,"TECH_ARMOUR2"))return 100;
    if(!strcmp(name,"TECH_MISSILE") || !strcmp(name,"TECH_ARMOUR3"))return 150;
    CHECK(0);return 0;
}
void cataScriptFault(const char *message){fprintf(stderr,"%s\n",message);exit(1);}

#include "../src/Game/CataclysmResearchIdentity.inc"
#include "../src/Game/CataclysmResearchStatics.inc"
int main(void)
{
    Player player={0};int i,acvs=0;ShipClass heading=CLASS_Fighter;
    const udword acvTech = TechToBit(CATA_FIGHTER_DRIVE_TECH) | TechToBit(CATA_LINK_TECH);
    cataCampaignResearchStatics(&player);
    CHECK(player.researchinfo.techstat!=NULL);
    CHECK(player.researchinfo.techstat->TimeToComplete[CATA_LINK_TECH]==175);
    CHECK(player.researchinfo.techstat->TimeToComplete[CATA_REPAIR_TECH]==30);
    CHECK(player.researchinfo.techstat->TimeToComplete[CATA_SALVAGE_TECH]==30);
    CHECK(player.researchinfo.techstat->TimeToComplete[CATA_MISSILE_TECH]==150);
    CHECK(player.researchinfo.techstat->TimeToComplete[CATA_INFECTION_ORGANISM_TECH]==240);
    CHECK(player.researchinfo.techstat->TechNeededToResearch[CATA_MISSILE_TECH]==0);
    CHECK(cataCampaignTechSlot("TECH_REPAIR")==CATA_REPAIR_TECH);
    CHECK(cataCampaignTechSlot("TECH_SALVAGE")==CATA_SALVAGE_TECH);
    CHECK(cataCampaignTechSlot("TECH_MISSILE")==CATA_MISSILE_TECH);
    CHECK(cataCampaignTechSlot("TECH_ARMOUR2")==CATA_ARMOUR2_TECH);
    CHECK(player.researchinfo.techstat->TimeToComplete[CATA_ARMOUR2_TECH]==100);
    CHECK(player.researchinfo.techstat->TimeToComplete[CATA_ARMOUR3_TECH]==150);
    CHECK(player.researchinfo.techstat->TechNeededToResearch[CATA_ARMOUR3_TECH]==TechToBit(CATA_ARMOUR2_TECH));
    CHECK(!strcmp(cataCampaignTechTitle(CATA_MISSILE_TECH),"Missile Launcher"));
    CHECK(cataCampaignTechSlot("unknown")==-1);
    CHECK(!strcmp(cataCampaignTechName(CATA_LINK_TECH),"TECH_LINK"));
    CHECK(!strcmp(cataCampaignTechTitle(CATA_REPAIR_TECH),"Repair technology"));
    for(i=0;cmShipsAvailableSomtaaw[i].nJobs!=-1;i++){
        if(cmShipsAvailableSomtaaw[i].itemtype==ITEM_CLASS)heading=(ShipClass)cmShipsAvailableSomtaaw[i].type;
        else if(cmShipsAvailableSomtaaw[i].type==CataACV){++acvs;CHECK(heading==CLASS_Corvette);}
    }
    CHECK(acvs==1);
    CHECK(player.researchinfo.techstat->TechNeededToBuildShip[CataACV]==acvTech);
    CHECK((player.researchinfo.techstat->TechNeededToBuildShip[CataACV]&player.researchinfo.HasTechnology)!=player.researchinfo.techstat->TechNeededToBuildShip[CataACV]);
    player.researchinfo.HasTechnology|=acvTech;
    CHECK((player.researchinfo.techstat->TechNeededToBuildShip[CataACV]&player.researchinfo.HasTechnology)==player.researchinfo.techstat->TechNeededToBuildShip[CataACV]);
    /* Reinitializing statics on a saved profile retains the acquired bit. */
    cataCampaignResearchStatics(&player);CHECK(player.researchinfo.HasTechnology&TechToBit(CATA_LINK_TECH));
    CHECK(player.researchinfo.techstat->TechNeededToBuildShip[CataAcolyte]==TechToBit(CATA_FIGHTER_DRIVE_TECH));
    printf("PASS: %d ACV build and research checks\n",checks);return 0;
}
