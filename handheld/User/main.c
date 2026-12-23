#include "host_app.h"

/**
  * @brief  程序入口
  * @param  无
  * @retval 无
  */
int main(void)
{
    /* 初始化主机端硬件、无线通信和界面状态 */
    HostApp_Init();

    /* 主循环，循环体内的任务会一直轮询执行 */
    while (1) {
        HostApp_RunOnce();
    }
}
