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
 * Minimal IMSIC interrupt-file arrays.
 * Decodes only the MSI write port seteipnum_le at offset 0x000 of each
 * 4 KiB interrupt file (AIA v1.0 section 3.5; seteipnum_be at 0x004 is
 * not modeled) and forwards the written identity to the ISA-level file
 * model (aia.c). Per section 3.5 only naturally aligned 32-bit writes
 * carry an MSI — every other access is ignored — and a read of
 * seteipnum_le returns zero in all cases, so the backing store is kept
 * all-zero after every write.
 *
 * Two regions are mapped:
 * - machine files at CONFIG_IMSIC_ADDRESS (2 harts x 1 file);
 * - with Smsdia, supervisor-domain files at CONFIG_IMSIC_S_ADDRESS:
 *   CONFIG_SMSDIA_SIDN_NUM domains x 2 harts x (1 + GEILEN) files,
 *   address = B + n*2^I + h*2^D + file*2^12 with I = 14, D = 13
 *   (SmmTT v0.49 section 6.1; GEILEN = 1 gives D = 13, k = 1).
 */

#define IMSIC_FILE_SPAN    0x1000
#define IMSIC_FILE_NUM     2
#define IMSIC_REGION_SIZE  (IMSIC_FILE_SPAN * IMSIC_FILE_NUM)
#define IMSIC_SETEIPNUM_LE 0x000

#ifdef CONFIG_RV_SMSDIA
#define IMSIC_S_HART_NUM   2
#define IMSIC_S_GUEST_NUM  CONFIG_GEILEN
#define IMSIC_S_FILE_NUM   (1 + IMSIC_S_GUEST_NUM) /* S file + G_0.. */
#define IMSIC_S_HART_SPAN  (IMSIC_FILE_SPAN * IMSIC_S_FILE_NUM)          /* 2^D */
#define IMSIC_S_DOMAIN_SPAN (IMSIC_S_HART_SPAN * IMSIC_S_HART_NUM)       /* 2^I */
#define IMSIC_S_REGION_SIZE (IMSIC_S_DOMAIN_SPAN * CONFIG_SMSDIA_SIDN_NUM)
#endif

static uint8_t *imsic_base = NULL;
#ifdef CONFIG_RV_SMSDIA
static uint8_t *imsic_s_base = NULL;
#endif

static void imsic_io_handler(uint32_t offset, int len, bool is_write) {
  if (!is_write) return;
  if (len == 4 && offset % IMSIC_FILE_SPAN == IMSIC_SETEIPNUM_LE) {
    uint32_t file_index = offset / IMSIC_FILE_SPAN;
    if (file_index < IMSIC_FILE_NUM) {
      word_t iid = *(uint32_t *)(imsic_base + offset);
      imsic_msi(file_index, iid);
    }
  }
  /* map_write already committed the store to the backing RAM; clear it so
   * reads of the file page always return zero (AIA v1.0 section 3.5). */
  if (offset + (uint32_t)len <= IMSIC_REGION_SIZE) {
    memset(imsic_base + offset, 0, len);
  }
}

#ifdef CONFIG_RV_SMSDIA
static void imsic_s_io_handler(uint32_t offset, int len, bool is_write) {
  if (!is_write) return;
  if (len == 4 && offset % IMSIC_FILE_SPAN == IMSIC_SETEIPNUM_LE) {
    uint32_t sidn = offset / IMSIC_S_DOMAIN_SPAN;
    uint32_t hart = (offset % IMSIC_S_DOMAIN_SPAN) / IMSIC_S_HART_SPAN;
    uint32_t file_idx = (offset % IMSIC_S_HART_SPAN) / IMSIC_FILE_SPAN;
    word_t iid = *(uint32_t *)(imsic_s_base + offset);
    imsic_s_msi(sidn, hart, file_idx, iid);
  }
  if (offset + (uint32_t)len <= IMSIC_S_REGION_SIZE) {
    memset(imsic_s_base + offset, 0, len);
  }
}
#endif

void init_imsic() {
  imsic_base = new_space(IMSIC_REGION_SIZE);
  add_mmio_map("imsic", CONFIG_IMSIC_ADDRESS, imsic_base, IMSIC_REGION_SIZE, imsic_io_handler);
#ifdef CONFIG_RV_SMSDIA
  imsic_s_base = new_space(IMSIC_S_REGION_SIZE);
  add_mmio_map("imsic-s", CONFIG_IMSIC_S_ADDRESS, imsic_s_base, IMSIC_S_REGION_SIZE, imsic_s_io_handler);
#endif
}

#endif // CONFIG_RV_IMSIC
