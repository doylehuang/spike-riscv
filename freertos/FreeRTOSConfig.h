#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include "drivers/platform.h"

/* =========================================================================
 * Spike RV64 CLINT Timer & Kernel Core Configuration
 * ========================================================================= */
#define configMTIME_BASE_ADDRESS                ( CLINT_BASE + 0xBFF8UL )
#define configMTIMECMP_BASE_ADDRESS             ( CLINT_BASE + 0x4000UL )

#define configUSE_PREEMPTION                    1
#define configUSE_TIME_SLICING                  1
#define configUSE_IDLE_HOOK                     1
#define configUSE_TICK_HOOK                     0
#define configCPU_CLOCK_HZ                      ( CLINT_FREQ_HZ )  /* 10 MHz CLINT timebase */
#define configTICK_RATE_HZ                      ( ( TickType_t ) 1000 )
#define configMAX_PRIORITIES                    ( 8 )
#define configMINIMAL_STACK_SIZE                ( ( unsigned short ) 256 )
#define configTOTAL_HEAP_SIZE                   ( ( size_t ) ( 128 * 1024 ) )
#define configMAX_TASK_NAME_LEN                 ( 20 )
#define configUSE_16_BIT_TICKS                  0
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TASK_NOTIFICATIONS            1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES   2

/* =========================================================================
 * Synchronization Primitives & Software Timers
 * ========================================================================= */
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configQUEUE_REGISTRY_SIZE               8
#define configUSE_QUEUE_SETS                    0
#define configUSE_APPLICATION_TASK_TAG          0

#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               ( configMAX_PRIORITIES - 1 )
#define configTIMER_QUEUE_LENGTH                16
#define configTIMER_TASK_STACK_DEPTH            ( 512 )

/* =========================================================================
 * Memory Allocation, Safety Hooks & Diagnostics
 * ========================================================================= */
#define configSUPPORT_STATIC_ALLOCATION         0
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_MALLOC_FAILED_HOOK            1
#define configUSE_TRACE_FACILITY                1
#define configUSE_STATS_FORMATTING_FUNCTIONS    0
#define configGENERATE_RUN_TIME_STATS           0

/* =========================================================================
 * Optional API Function Inclusions
 * ========================================================================= */
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_xResumeFromISR                  1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTaskGetIdleTaskHandle          1
#define INCLUDE_eTaskGetState                   1
#define INCLUDE_xEventGroupSetBitFromISR        1
#define INCLUDE_xTimerPendFunctionCall          1
#define INCLUDE_xTaskAbortDelay                 1
#define INCLUDE_xTaskGetHandle                  1
#define INCLUDE_xTaskResumeFromISR              1

/* =========================================================================
 * Assert Handler
 * ========================================================================= */
extern void freertos_assert_failed( const char * file, int line );
#define configASSERT( x )                       \
    do                                          \
    {                                           \
        if( ( x ) == 0 )                        \
        {                                       \
            freertos_assert_failed( __FILE__, __LINE__ ); \
        }                                       \
    } while( 0 )

#endif /* FREERTOS_CONFIG_H */
