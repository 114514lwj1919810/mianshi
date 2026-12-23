#include "host_app_internal.h"

/**
  * @brief  执行一次主机循环任务
  * @param  无
  * @retval 无
  */
void task_proc(void)
{
    /* 各任务均为短时轮询任务，通信任务内部按时间片调度 */
	key_proc();
    lcd_proc();
    comm_proc();
    led_proc();

    
    /* 适当让出CPU时间，并限制主循环执行频率 */
    Delay_ms(TASK_IDLE_DELAY_MS);
}
