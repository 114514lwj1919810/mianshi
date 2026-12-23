/* Pull only whitelisted signed-package files over the game UART. */
#include <stdio.h>
static int uart_source;
static const char *const uart_names[]={"UPDATE.SEC","DEVICES.SEC","APP_A.ENC","APP_B.ENC"};

static void uart_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOB);
    rcu_periph_clock_enable(RCU_USART2);
    gpio_af_set(GPIOB,GPIO_AF_7,GPIO_PIN_10|GPIO_PIN_11);
    gpio_mode_set(GPIOB,GPIO_MODE_AF,GPIO_PUPD_PULLUP,GPIO_PIN_10|GPIO_PIN_11);
    gpio_output_options_set(GPIOB,GPIO_OTYPE_PP,GPIO_OSPEED_50MHZ,GPIO_PIN_10);
    usart_deinit(USART2); usart_baudrate_set(USART2,115200U);
    usart_word_length_set(USART2,USART_WL_8BIT); usart_stop_bit_set(USART2,USART_STB_1BIT);
    usart_parity_config(USART2,USART_PM_NONE);
    usart_receive_config(USART2,USART_RECEIVE_ENABLE);
    usart_transmit_config(USART2,USART_TRANSMIT_ENABLE); usart_enable(USART2);
}
static void uart_text(const char *p)
{
    uint32_t start;
    while(*p) {
        start=boot_now();
        while(!usart_flag_get(USART2,USART_FLAG_TBE)) if(boot_now()-start>=20U) return;
        usart_data_transmit(USART2,(uint8_t)*p++);
    }
}
static int uart_byte(uint32_t start,uint32_t timeout)
{
    do {
        if(usart_flag_get(USART2,USART_FLAG_RBNE)) return (uint8_t)usart_data_receive(USART2);
        boot_watchdog_refresh();
    } while(boot_now()-start<timeout);
    return -1;
}
static int uart_wait(uint32_t ms)
{
    static const char command[]="\nIAP_BOOT\n";
    unsigned match=0U;
    uint32_t start=boot_now();
    while(boot_now()-start<ms) {
        int c=uart_byte(start,ms);
        if(c<0) break;
        if(c=='\r') continue;
        if(c==command[match]) {
            if(++match==sizeof(command)-1U) return 1;
        } else match=c=='\n'?1U:0U;
    }
    return 0;
}
static uint32_t uart_le32(const uint8_t *b)
{ return (uint32_t)b[0]|((uint32_t)b[1]<<8)|((uint32_t)b[2]<<16)|((uint32_t)b[3]<<24); }
static void uart_drain(void)
{
    uint32_t start=boot_now(),last=start;
    do {
        if(usart_flag_get(USART2,USART_FLAG_RBNE) ||
           usart_flag_get(USART2,USART_FLAG_ORERR) ||
           usart_flag_get(USART2,USART_FLAG_FERR) ||
           usart_flag_get(USART2,USART_FLAG_NERR)) {
            (void)usart_data_receive(USART2);
            last=boot_now();
        }
        boot_watchdog_refresh();
    } while(boot_now()-last<12U && boot_now()-start<80U);
}
static int uart_pull(unsigned id,uint32_t offset,uint32_t n,uint8_t *out)
{
    char line[48]; uint8_t h[11]; unsigned i,attempt;
    for(attempt=0;attempt<6;attempt++) {
        uint32_t start; int c;
        if(attempt) uart_drain();
        snprintf(line,sizeof(line),"IU:%u:%lu:%lu\r\n",id,(unsigned long)offset,(unsigned long)n);
        uart_text(line);
        start=boot_now();
        do { c=uart_byte(start,600U); } while(c>=0 && c!=0xa6 && boot_now()-start<600U);
        if(c!=0xa6) continue;
        for(i=0;i<sizeof(h);i++) { c=uart_byte(start,750U); if(c<0) break; h[i]=(uint8_t)c; }
        if(i!=sizeof(h) || h[0]!=id || uart_le32(h+1)!=offset ||
           ((uint32_t)h[5]|((uint32_t)h[6]<<8))!=n) continue;
        for(i=0;i<n;i++) { c=uart_byte(start,750U); if(c<0) break; out[i]=(uint8_t)c; }
        if(i==n && Boot_Crc(out,n)==uart_le32(h+7)) return 1;
    }
    snprintf(line,sizeof(line),"UART_READ_FAIL:%u:%lu:%lu\r\n",id,(unsigned long)offset,(unsigned long)n);
    boot_log(line);
    uart_text(line);
    return 0;
}
static boot_fat32_status_t source_open(const char *dir,const char *name,boot_fat32_file_t *f)
{
    unsigned i; uint8_t size[4];
    if(!uart_source) return boot_fat32_open_path(dir,name,f);
    for(i=0;i<4;i++) if(!strcmp(uart_names[i],name)) {
        if(!uart_pull(i,0xffffffffU,sizeof(size),size)) break;
        memset(f,0,sizeof(*f)); f->size=uart_le32(size); f->first_cluster=i;
        return f->size && f->size<=BOOT_APP_SIZE?BOOT_FAT32_OK:BOOT_FAT32_ERR_READ;
    }
    return BOOT_FAT32_ERR_NOT_FOUND;
}
static boot_fat32_status_t source_read(boot_fat32_file_t *f,uint8_t *p,uint32_t n,uint32_t *count)
{
    if(!uart_source) return boot_fat32_read(f,p,n,count);
    if(n>f->size-f->position) n=f->size-f->position;
    *count=0U;
    while(*count<n) {
        uint32_t chunk=n-*count;
        if(chunk>256U) chunk=256U;
        if(!uart_pull(f->first_cluster,f->position,chunk,p+*count)) return BOOT_FAT32_ERR_READ;
        f->position+=chunk;
        *count+=chunk;
    }
    return BOOT_FAT32_OK;
}
