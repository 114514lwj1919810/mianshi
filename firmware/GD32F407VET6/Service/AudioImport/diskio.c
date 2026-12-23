#include "ff.h"
#include "diskio.h"
#include "boot_sd.h"
#include "audio_store.h"
static DSTATUS status=STA_NOINIT;
DSTATUS disk_initialize(BYTE drive)
{
    if(drive) return STA_NOINIT;
    status=boot_sd_init()==BOOT_SD_OK?0U:STA_NOINIT;
    return status;
}
DSTATUS disk_status(BYTE drive) { return drive?STA_NOINIT:status; }
DRESULT disk_read(BYTE drive,BYTE *buffer,LBA_t sector,UINT count)
{
    if(drive || !buffer || !count) return RES_PARERR;
    if(status) return RES_NOTRDY;
    while(count--) {
        audioStoreService();
        if(boot_sd_read_sector((uint32_t)sector++,buffer)!=BOOT_SD_OK) return RES_ERROR;
        buffer+=512U;
    }
    return RES_OK;
}
DRESULT disk_ioctl(BYTE drive,BYTE command,void *buffer)
{
    if(drive) return RES_PARERR;
    if(status) return RES_NOTRDY;
    if(command==CTRL_SYNC) return RES_OK;
    if(!buffer) return RES_PARERR;
    if(command==GET_SECTOR_SIZE) { *(WORD*)buffer=512U; return RES_OK; }
    if(command==GET_BLOCK_SIZE) { *(DWORD*)buffer=1U; return RES_OK; }
    return RES_PARERR;
}
