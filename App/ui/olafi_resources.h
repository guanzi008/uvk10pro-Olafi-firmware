/* Olafi resources use the first unused K10 multiboot slot.
 * The K10 preset refuses multiboot and keeps the factory NOR area intact. */
#pragma once

#define OLAFI_RES_BASE 0x102000u
#define OLAFI_RES_END  0x123000u
#define OLAFI_RES_MAGIC 0x31464c4fu /* OLF1 */
#define OLAFI_RES_READY 0x31594452u /* RDY1 */
#define OLAFI_RES_HEADER_SIZE 16u
#define OLAFI_MDC_ID_ADDR 0x00a178u
