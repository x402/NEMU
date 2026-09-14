/***************************************************************************************
* NEMU is licensed under Mulan PSL v2.
* You can use this software according to the terms and conditions of the Mulan PSL v2.
* http://license.coscl.org.cn/MulanPSL2
*
* THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
* EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
* MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
*
* See the Mulan PSL v2 for more details.
***************************************************************************************/

#include <utils.h>
#include <device/map.h>
#include <isa.h>

#ifdef CONFIG_RV_IMSIC

/*
 * Minimal IMSIC machine interrupt-file array (phase-6 AIA spike).
 * Decodes only the MSI write port seteipnum_le at offset 0x000 of each
 * 4 KiB interrupt file (AIA v1.0 section 3.5; seteipnum_be at 0x004 is
 * not modeled) and forwards the written identity to the ISA-level file
 * model (aia.c imsic_msi()). Reads and other offsets are ignored.
 */

#define IMSIC_FILE_SPAN    0x1000
#define IMSIC_FILE_NUM     2
#define IMSIC_REGION_SIZE  (IMSIC_FILE_SPAN * IMSIC_FILE_NUM)
#define IMSIC_SETEIPNUM_LE 0x000

static uint8_t *imsic_base = NULL;

static void imsic_io_handler(uint32_t offset, int len, bool is_write) {
  if (!is_write || len != 4) return;
  uint32_t file_index = offset / IMSIC_FILE_SPAN;
  if (file_index >= IMSIC_FILE_NUM) return;
  if (offset % IMSIC_FILE_SPAN != IMSIC_SETEIPNUM_LE) return;
  word_t iid = *(uint32_t *)(imsic_base + offset);
  imsic_msi(file_index, iid);
}

void init_imsic() {
  imsic_base = new_space(IMSIC_REGION_SIZE);
  add_mmio_map("imsic", CONFIG_IMSIC_ADDRESS, imsic_base, IMSIC_REGION_SIZE, imsic_io_handler);
}

#endif // CONFIG_RV_IMSIC
