/* Startup-only importer. The persisted index layout stays compatible with V1. */
static uint16_t importNumber(const char *name)
{
    size_t n=strlen(name); unsigned value;
    if(n<9U || name[0]!='S' || name[4]!='_' || name[1]<'0' || name[1]>'9' ||
       name[2]<'0' || name[2]>'9' || name[3]<'0' || name[3]>'9' || !isSoundFile(name)) return 0U;
    value=(unsigned)(name[1]-'0')*100U+(unsigned)(name[2]-'0')*10U+(unsigned)(name[3]-'0');
    return value>=1U && value<=73U?(uint16_t)value:0U;
}
static uint32_t importLe32(const uint8_t *p)
{ return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static uint16_t importLe16(const uint8_t *p) { return (uint16_t)(p[0]|p[1]<<8); }
static uint8_t importRead(FIL *file,void *data,UINT size)
{
    UINT read=0; FRESULT result=f_read(file,data,size,&read);
    diagnostic.fatResult=(uint32_t)result; diagnostic.bytesRead=read;
    return result==FR_OK && read==size;
}
static uint8_t checkWav(FIL *file,uint32_t size)
{
    uint8_t riff[12],chunk[8],format[16],haveFormat=0U; unsigned i;
    if(!importRead(file,riff,12U)) return 0U;
    memcpy(diagnostic.wavHead,riff,12U);
    if(memcmp(riff,"RIFF",4U) || memcmp(riff+8,"WAVE",4U) || importLe32(riff+4)>size-8U) return 0U;
    for(i=0U;i<32U;i++) {
        uint32_t length,next,position,rate;
        if(f_tell(file)>size || size-f_tell(file)<8U || !importRead(file,chunk,8U)) return 0U;
        position=(uint32_t)f_tell(file); length=importLe32(chunk+4);
        if(length>size-position || (length&1U)>size-position-length) return 0U;
        next=position+length+(length&1U);
        if(!memcmp(chunk,"fmt ",4U)) {
            if(length<16U || !importRead(file,format,16U)) return 0U;
            rate=importLe32(format+4);
            if(importLe16(format)!=1U || importLe16(format+2)!=1U || importLe16(format+12)!=2U ||
               importLe16(format+14)!=16U || (rate!=11025U && rate!=22050U && rate!=44100U) ||
               importLe32(format+8)!=rate*2U) return 0U;
            haveFormat=1U;
        } else if(!memcmp(chunk,"data",4U)) return haveFormat && length>=2U && !(length&1U);
        if(f_lseek(file,next)!=FR_OK) return 0U;
    }
    return 0U;
}
static uint8_t scanCard(void)
{
    DIR directory; FILINFO info; FIL file; FRESULT result;
    uint8_t seen[74]={0}; char path[AUDIO_NAME_BYTES+4U];
    memset(entries,0,sizeof(entries)); memset(&header,0,sizeof(header)); memset(&diagnostic,0,sizeof(diagnostic));
    header.total=STORE_DATA_ADDRESS; diagnostic.total=header.total;
    result=f_opendir(&directory,"0:/");
    if(result!=FR_OK) { diagnostic.reason=AUDIO_SCAN_ROOT; diagnostic.fatResult=(uint32_t)result; return 1U; }
    for(;;) {
        uint16_t number; audioStoreService();
        result=f_readdir(&directory,&info);
        if(result!=FR_OK) { diagnostic.reason=AUDIO_SCAN_DIRECTORY; break; }
        if(!info.fname[0]) {
            if(header.count!=73U) diagnostic.reason=header.count?AUDIO_SCAN_INCOMPLETE:AUDIO_SCAN_EMPTY;
            break;
        }
        diagnostic.rootEntries++;
        if(!(info.fattrib&AM_DIR)) diagnostic.rootFiles++;
        strncpy(diagnostic.lastEntryName,info.fname,AUDIO_NAME_BYTES-1U);
        diagnostic.lastEntryName[AUDIO_NAME_BYTES-1U]=0;
        diagnostic.lastEntrySize=(uint32_t)info.fsize; diagnostic.lastEntryAttributes=info.fattrib;
        number=importNumber(info.fname);
        if((info.fattrib&AM_DIR) || !number) continue;
        diagnostic.nameBytes=(uint32_t)strlen(info.fname); diagnostic.fileSize=(uint32_t)info.fsize;
        strncpy(diagnostic.fileName,info.fname,AUDIO_NAME_BYTES-1U); diagnostic.fileName[AUDIO_NAME_BYTES-1U]=0;
        if(diagnostic.nameBytes>=AUDIO_NAME_BYTES) { diagnostic.reason=AUDIO_SCAN_NAME; break; }
        if(seen[number]) { diagnostic.reason=AUDIO_SCAN_DUPLICATE; break; }
        if(info.fsize<12U) { diagnostic.reason=AUDIO_SCAN_FORMAT; break; }
        if(info.fsize>W25_CAPACITY-header.total) { diagnostic.reason=AUDIO_SCAN_CAPACITY; break; }
        memcpy(path,"0:/",3U); strcpy(path+3,info.fname);
        result=f_open(&file,path,FA_READ);
        if(result!=FR_OK) { diagnostic.reason=AUDIO_SCAN_OPEN; break; }
        if(!checkWav(&file,(uint32_t)info.fsize)) { (void)f_close(&file); diagnostic.reason=AUDIO_SCAN_FORMAT; break; }
        (void)f_close(&file); seen[number]=1U;
        strcpy(entries[header.count].name,info.fname);
        entries[header.count].address=header.total; entries[header.count].size=(uint32_t)info.fsize;
        header.total+=(uint32_t)info.fsize; header.count++;
        diagnostic.count=header.count; diagnostic.total=header.total;
    }
    diagnostic.fatResult=(uint32_t)result; (void)f_closedir(&directory);
    return diagnostic.reason==AUDIO_SCAN_OK?0U:1U;
}
const AudioStoreDiagnostic *audioStoreDiagnostic(void) { return &diagnostic; }
static uint8_t importCard(void)
{
    FIL file; char path[AUDIO_NAME_BYTES+4U]; uint8_t buffer[STORE_COPY_BYTES];
    uint32_t i,address,position,chunk,crc,eraseBytes=(header.total+W25_SECTOR_SIZE-1U)&~(W25_SECTOR_SIZE-1U);
    reportProgress("ERASE",0U,eraseBytes,0);
    for(address=0U;address<eraseBytes;address+=W25_SECTOR_SIZE) {
        audioStoreService(); if(w25Erase(address)) return 4U;
        if((address+W25_SECTOR_SIZE)%65536U==0U || address+W25_SECTOR_SIZE==eraseBytes)
            reportProgress("ERASE",address+W25_SECTOR_SIZE,eraseBytes,0);
    }
    for(i=0U;i<header.count;i++) {
        reportProgress("COPY",0U,entries[i].size,entries[i].name);
        memcpy(path,"0:/",3U); strcpy(path+3,entries[i].name);
        if(f_open(&file,path,FA_READ)!=FR_OK) return 5U;
        if(f_size(&file)!=entries[i].size) { (void)f_close(&file); return 5U; }
        crc=0xFFFFFFFFUL;
        for(position=0U;position<entries[i].size;position+=chunk) {
            audioStoreService(); chunk=entries[i].size-position; if(chunk>sizeof(buffer)) chunk=sizeof(buffer);
            if(!importRead(&file,buffer,(UINT)chunk)) { (void)f_close(&file); return 5U; }
            if(w25Write(entries[i].address+position,buffer,chunk)) { (void)f_close(&file); return 4U; }
            crc=updateCrc(crc,buffer,chunk);
            if((position+chunk)%65536U<chunk || position+chunk==entries[i].size)
                reportProgress("COPY",position+chunk,entries[i].size,entries[i].name);
        }
        entries[i].crc=crc^0xFFFFFFFFUL; (void)f_close(&file);
    }
    reportProgress("COMMIT",0U,1U,0);
    header.magic=STORE_MAGIC; header.version=STORE_VERSION;
    header.indexCrc=updateCrc(0xFFFFFFFFUL,entries,header.count*sizeof(entries[0]))^0xFFFFFFFFUL;
    header.headerCrc=updateCrc(0xFFFFFFFFUL,&header,20U)^0xFFFFFFFFUL;
    if(w25Write(STORE_INDEX_ADDRESS,entries,header.count*sizeof(entries[0])) ||
       w25Write(0U,&header,sizeof(header)) || loadStore()) return 4U;
    reportProgress("COMMIT",1U,1U,0); reportProgress("IMPORT_DONE",header.count,header.count,0);
    return 0U;
}
