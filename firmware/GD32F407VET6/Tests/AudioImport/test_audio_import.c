#define _CRT_SECURE_NO_WARNINGS
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "AudioImport/ff.h"
#include "AudioImport/diskio.h"
#include "w25q128.h"
#include "fixtures.h"
static unsigned char flash[W25_CAPACITY];
static FILE *card;
static unsigned mounts,reads,erases,writes,services,imports,reuses;
static int fail_read,fail_write,fail_commit,fail_copy_read;
static W25Diagnostic flash_diagnostic;
DSTATUS disk_status(BYTE drive) { return drive || !card?STA_NOINIT:0; }
DSTATUS disk_initialize(BYTE drive) { mounts++; return disk_status(drive); }
DRESULT disk_read(BYTE drive,BYTE *data,LBA_t sector,UINT count)
{
    reads++;
    if(drive || !card || fail_read || fseek(card,(long)sector*512L,SEEK_SET) || fread(data,512,count,card)!=count) return RES_ERROR;
    return RES_OK;
}
DRESULT disk_ioctl(BYTE drive,BYTE command,void *buffer) { (void)drive; (void)command; (void)buffer; return RES_PARERR; }
uint8_t w25Init(void) { return 0; }
const W25Diagnostic *w25Diagnostic(void) { return &flash_diagnostic; }
uint8_t w25Read(uint32_t address,void *data,uint32_t size)
{ assert(address<=W25_CAPACITY && size<=W25_CAPACITY-address); memcpy(data,flash+address,size); return 0; }
uint8_t w25Erase(uint32_t address)
{ assert(!(address%4096U) && address<W25_CAPACITY); erases++; memset(flash+address,255,4096); return 0; }
uint8_t w25Write(uint32_t address,const void *data,uint32_t size)
{
    const uint8_t *p=data; unsigned i; writes++;
    assert(address<=W25_CAPACITY && size<=W25_CAPACITY-address);
    if(fail_write) return 1;
    if(!address && fail_commit) { memcpy(flash,p,4U); return 1; }
    for(i=0;i<size;i++) { assert((flash[address+i]&p[i])==p[i]); flash[address+i]&=p[i]; }
    return 0;
}
#include "audio_store.c"
static void Service(void) { services++; }
static void Progress(const char *stage,uint32_t done,uint32_t total,const char *name)
{
    (void)done; (void)total; (void)name;
    if(!strcmp(stage,"IMPORT_DONE")) imports++;
    if(!strcmp(stage,"REUSE_LIBRARY")) reuses++;
    if(!strcmp(stage,"COPY") && fail_copy_read) fail_read=1;
}
static void Card(const char *path)
{ if(card) fclose(card); card=path?fopen(path,"rb"):NULL; if(path) assert(card); fail_read=0; }
static void VerifyFiles(void)
{
    unsigned id; uint8_t data[1024];
    for(id=1;id<=73;id++) {
        AudioFile f; uint32_t crc=0xffffffffU; unsigned index;
        assert(audioFileOpenTrack((uint8_t)id,NULL,&f)==0 && f.size==expected_size[id-1]);
        for(index=0;index<header.count;index++) if(entries[index].address==f.address) break;
        assert(index<header.count && !strcmp(entries[index].name,expected_name[id-1]));
        while(f.position<f.size) {
            uint32_t length=f.size-f.position; if(length>sizeof(data)) length=sizeof(data);
            assert(!audioFileRead(&f,data,length)); crc=updateCrc(crc,data,length);
        }
        assert((crc^0xffffffffU)==expected_crc[id-1]);
    }
}
int main(void)
{
    unsigned before_erases,before_writes,before_mounts,before_reads,i;
    const char *bad[]={"missing.img","duplicate.img","format.img","capacity.img"};
    unsigned reason[]={AUDIO_SCAN_INCOMPLETE,AUDIO_SCAN_DUPLICATE,AUDIO_SCAN_FORMAT,AUDIO_SCAN_CAPACITY};
    memset(flash,255,sizeof(flash)); flash[W25_CAPACITY-1U]=0x5a;
    audioStoreSetService(Service); audioStoreSetProgress(Progress);
    assert(audioStoreInit()==2 && erases==0 && writes==0);
    for(i=0;i<4;i++) {
        Card(bad[i]); assert(audioStoreInit()==3 && diagnostic.reason==reason[i]); assert(!erases && !writes);
    }
    puts("PASS real FatFs preflight: missing/duplicate/unsupported WAV/capacity reject before any erase");
    Card("good.img"); assert(audioStoreInit()==0 && header.count==73 && imports==1); VerifyFiles();
    assert(services>erases && audioStoreStatus()->libraryValid);
    puts("PASS 73 real Chinese VFAT names, mono PCM checks, complete import and every file CRC/byte count");
    before_erases=erases; before_writes=writes; before_mounts=mounts; before_reads=reads;
    Card(NULL); assert(audioStoreInit()==0 && reuses==1);
    Card("format.img"); assert(audioStoreInit()==0 && reuses==2);
    assert(erases==before_erases && writes==before_writes && mounts==before_mounts && reads==before_reads);
    puts("PASS valid library reuse with/without card: zero TF reads, zero erases, zero writes");
    flash[20]^=1; Card(NULL); assert(audioStoreInit()==2 && erases==before_erases);
    Card("good.img"); fail_write=1; assert(audioStoreInit()==4 && !audioStoreStatus()->libraryValid); fail_write=0;
    Card(NULL); assert(audioStoreInit()==2);
    Card("good.img"); assert(audioStoreInit()==0); VerifyFiles();
    flash[20]^=1; fail_commit=1; assert(audioStoreInit()==4); fail_commit=0;
    Card(NULL); assert(audioStoreInit()==2);
    Card("good.img"); assert(audioStoreInit()==0); VerifyFiles();
    puts("PASS flash/header-commit interruption leaves invalid library; complete card reboots recover all 73 files");
    flash[20]^=1; fail_copy_read=1; before_reads=imports;
    assert(audioStoreInit()==5 && imports==before_reads && !audioStoreStatus()->libraryValid);
    fail_copy_read=0; Card(NULL); assert(audioStoreInit()==2);
    Card("good.img"); assert(audioStoreInit()==0); VerifyFiles();
    assert(flash[W25_CAPACITY-1U]==0x5a);
    puts("PASS TF read failure never commits; retry recovers, unrelated NOR tail remains intact");
    /* A V1 index created before UTF-8 support must remain usable. */
    strcpy(entries[0].name,"S001_\xB1\xB3\xBE\xB0.wav");
    memcpy(flash+STORE_INDEX_ADDRESS,entries,header.count*sizeof(entries[0]));
    header.indexCrc=updateCrc(0xffffffffU,entries,header.count*sizeof(entries[0]))^0xffffffffU;
    header.headerCrc=updateCrc(0xffffffffU,&header,20)^0xffffffffU; memcpy(flash,&header,sizeof(header));
    Card(NULL); before_mounts=mounts; assert(audioStoreInit()==0 && mounts==before_mounts);
    { AudioFile f; assert(audioFileOpenTrack(1,NULL,&f)==0); }
    Card(NULL); puts("PASS compatible V1 index reuse without forced reimport");
    return 0;
}
