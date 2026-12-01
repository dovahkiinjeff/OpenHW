/* Original Cata selection event is 0, not HW1's 78. Hotkey row is 77.
   Kuun-Lan is selection row 0, ship variable 18, not HW1's row 198:
   owned Cataclysm row 198 is the opening "war for Hiigara" narration.
   Source: 00522560 and the owned SectSentence/SectPhrase/SectSpeech banks. */
#include "CataclysmSoundIdentity.inc"
static unsigned cataSelectionRandom(void){return ranRandom(RANDOM_SOUND_BOTH_THREADS);}
static sdword cataCommandSpeech(void *object,sdword event,sdword variable,sdword player)
{
    Ship *ship=NULL;CataSpeechPhrase phrase;char error[256];
    sdword row,actor=SPEECH_ACTOR_PILOT,channel=0;unsigned i;
    bool32 selection=FALSE,shipVariable=FALSE;
    switch(event){
    case COMM_Selection:case COMM_F_MoShip_Selected:row=0;selection=TRUE;shipVariable=TRUE;break;
    case COMM_AssGrp_Select:row=77;selection=TRUE;break;
    /* Retail clWrapDock (00452d60). Dock uses the issuing ship as the
       phrase variable. Retire is acknowledged by Fleet Command. */
    case COMM_Strike_Dock:row=3;shipVariable=TRUE;break;
    case COMM_Cap_Retire:case COMM_Strike_Retired:row=0x6a;actor=SPEECH_ACTOR_FLEET_COMMAND;channel=1;break;
    /* Retail construction hold response from 00454940. */
    case COMM_F_Const_Pause:case COMM_F_Const_CancelBatch:row=0x37;actor=SPEECH_ACTOR_FLEET_COMMAND;channel=1;break;
    default:return SOUND_ERR;
    }
    if(!enableSpeech||soundpaused||nisIsRunning || (selection&&!bCommandsOn))return SOUND_ERR;
    if(object){
        if(((SpaceObj *)object)->objtype!=OBJ_ShipType)return SOUND_ERR;
        ship=(Ship *)object;
        if(!ship->playerowner || ship->playerowner!=universe.curPlayerPtr ||
           !ship->staticinfo || (ship->flags&(SOF_Dead|SOF_Disabled|SOF_Hide)))return SOUND_ERR;
    }else if(player!=SOUND_EVENT_DEFAULT && player!=universe.curPlayerIndex)return SOUND_ERR;
    if(!ship && event==COMM_F_MoShip_Selected && universe.curPlayerPtr)
        ship=universe.curPlayerPtr->PlayerMothership;
    if((selection||shipVariable) && (!ship || ship->playerowner!=universe.curPlayerPtr || !ship->staticinfo ||
       (ship->flags&(SOF_Dead|SOF_Disabled|SOF_Hide))))return SOUND_ERR;
    variable=shipVariable?cataSoundShipObject(ship):0;
    if(variable<0 || (channel==1 && cataSpeechPlaying))return SOUND_ERR;
    if(!(actorFlagsEnabled&actor))return SOUND_ERR;
    if(selection && (soundstreamnumqueued(streamhandle[channel])>0 || !soundstreamover(streamhandle[channel])))return SOUND_ERR;
    // A retail row without a clip is silent; never substitute another ship,
    // a HW1 sentence, or RM voice/audio assets.
    if(!hwCataSpeechPhraseRandom((unsigned)row,variable,cataSelectionRandom,&phrase,error,sizeof(error)))return SOUND_ERR;
    cataVoiceOpen(phrase.checksum);
    for(i=0;i<phrase.count;i++){
        if(soundstreamqueuePatch(streamhandle[channel],cataVoiceFile,phrase.offsets[i],SOUND_FLAGS_QUEUESTREAM,
            (sword)((real32)SOUND_VOL_MAX*volSpeech),SOUND_PAN_CENTER,SOUND_MONO,(sword)phrase.bitrate,
            NULL,NULL,NULL,NULL,0,0.0f,0.0f,0,event,i+1<phrase.count)<0)return SOUND_ERR;
    }
    lastshiptospeak=ship?ship:universe.curPlayerPtr?universe.curPlayerPtr->PlayerMothership:NULL;
    return SOUND_OK;
}
