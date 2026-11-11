#ifdef CONFIG_RV_IMSIC

#ifndef __AIA_H__
#define __AIA_H__

#include "common.h"
#include "csr.h"
#include "intr.h"

// 0,4,8 is reserved
#define IPRIO_ENABLE_NUM 61
#define IPRIO_NUM 8

typedef struct {
  word_t val;
} Iprio;

typedef struct IpriosModule {
  Iprio iprios[IPRIO_NUM];
} IpriosModule;

typedef struct {
  bool enable;
  bool isZero;
  bool greaterThan255;
  uint8_t priority;
} IpriosEnable;

typedef struct IpriosSort {
  IpriosEnable ipriosEnable[IPRIO_ENABLE_NUM];
} IpriosSort;

typedef struct {
  uint8_t hviprios[24];
} Hviprios;

void set_iprios_sort(uint64_t topi_gather, IpriosSort* iprios_sort, IpriosModule* iprios, uint8_t xei, mtopei_t* xtopei);
void set_viprios_sort(uint64_t topi_gather);
uint8_t high_iprio(IpriosSort* ipriosSort, uint8_t xei);
uint8_t get_prio_idx_in_group(uint8_t irq);

extern int interrupt_default_prio[IPRIO_ENABLE_NUM];

bool no_mtopi();
bool no_stopi();
bool no_vstopi();

// Minimal machine IMSIC file model (implemented in aia.c)
void imsic_msi(int file_index, word_t iid);
word_t imsic_indirect_read(word_t iselect);
void imsic_indirect_write(word_t iselect, word_t src);
word_t imsic_mtopei_claim();

#ifdef CONFIG_RV_SMSDIA
// Supervisor-domain (Smsdia) file hierarchy (implemented in aia.c)
bool imsic_sidn_implemented(int sidn);
void imsic_domain_model_reset();
struct ImsicFile *imsic_domain_file(int sidn, int file_idx);
bool imsic_file_has_signal(struct ImsicFile *f);
word_t imsic_file_topei(struct ImsicFile *f);
bool imsic_file_claim_top(struct ImsicFile *f);
word_t imsic_file_read(struct ImsicFile *f, word_t iselect);
void imsic_file_write(struct ImsicFile *f, word_t iselect, word_t src, bool is_guest);
void imsic_s_msi(int sidn, int hart, int file_idx, word_t iid);
uint64_t imsic_domain_hgeip(int sidn);
bool imsic_guest_vseip(int sidn, int vgein);
uint64_t imsic_hgeie_get(int sidn);
void imsic_hgeie_set(int sidn, uint64_t v);
bool imsic_select_is_file_window(word_t iselect);
#endif

#endif // __AIA_H__
#endif // CONFIG_RV_IMSIC