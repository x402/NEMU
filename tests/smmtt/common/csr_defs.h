/***************************************************************************************
* CSR definitions for Smmtt extension testing
***************************************************************************************/

#ifndef __CSR_DEFS_H__
#define __CSR_DEFS_H__

#define CSR_MMPT    0x382
#define CSR_MSDCFG  0x74E
#define CSR_MSIDEIE 0x74F
#define CSR_MSIDEIP 0xF4F
#define CSR_MIP     0x344
#define CSR_MIE     0x304
#define CSR_MIDELEG 0x303
#define CSR_MSTATUS 0x300
#define CSR_MISELECT 0x350
#define CSR_MIREG    0x351
#define CSR_MTOPEI   0x35C
#define CSR_MTOPI    0xFB0
#define CSR_HIDELEG 0x603
#define CSR_SIE     0x104
#define CSR_HGATP   0x680
#define CSR_HSTATUS 0x600
#define CSR_VSATP   0x280
#define CSR_VSSTATUS 0x200
#define CSR_STVEC    0x105
#define CSR_SCAUSE   0x142
#define CSR_STIMECMP 0x14D
#define CSR_SISELECT 0x150
#define CSR_SIREG    0x151
#define CSR_STOPEI   0x15C
#define CSR_VSIE     0x204
#define CSR_VSTVEC   0x205
#define CSR_VSEPC    0x241
#define CSR_VSCAUSE  0x242
#define CSR_VSISELECT 0x250
#define CSR_VSIREG   0x251
#define CSR_VSTOPEI  0x25C
#define CSR_HGEIE    0x607
#define CSR_HGEIP    0xE12

#define MSTATUS_SPP (1ULL << 8)
#define MSTATUS_SPIE (1ULL << 5)
#define MSTATUS_MPIE (1ULL << 7)
#define MSTATUS_MIE  (1ULL << 3)
#define MSTATUS_MPV  (1ULL << 39)

#define MSTATUS_MPP_M  0x3
#define MSTATUS_MPP_S  0x1
#define MSTATUS_MPP_MASK (0x3ULL << 11)

#define MCAUSE_MASK     0x8000000000000000ULL
#define MCAUSE_CODE_MASK 0x7FFFFFFFFFFFFFFFULL

#define EX_II   2   // Illegal instruction
#define EX_IAM   0   // Instruction address misaligned
#define EX_IAF  1   // Instruction access fault
#define EX_LAF  5   // Load access fault
#define EX_SAF  7   // Store/AMO access fault
#define EX_ECALL_S  9   // S-mode ecall
#define EX_ECALL_VS 10  // VS-mode ecall
#define EX_VI   22   // Virtual instruction

// Interrupt bits of mip/mie
#define IRQ_S_TIMER 5
#define IRQ_S_EXT   9
#define IRQ_VS_EXT  10
#define MIP_SEIP    (1ULL << IRQ_S_EXT)
#define MIP_SGEIP   (1ULL << 12)

#define PGSIZE 4096
#define PGSHIFT 12

// mmpt field extraction
static inline uint64_t mmpt_mode(uint64_t val) { return (val >> 60) & 0xF; }
static inline uint64_t mmpt_sdid(uint64_t val) { return (val >> 52) & 0x3F; }
static inline uint64_t mmpt_ppn(uint64_t val)  { return val & 0xFFFFFFFFFFFULL; }

// msdcfg field extraction
static inline uint64_t msdcfg_sidn(uint64_t val) { return val & 0x3F; }
static inline uint64_t msdcfg_seda(uint64_t val) { return (val >> 6) & 1; }
static inline uint64_t msdcfg_seta(uint64_t val) { return (val >> 7) & 1; }

// MSDEI interrupt bit (bit 14 in mip/mie/sip/sie)
#define IRQ_MSDEI  14
#define MIP_MSDEIP (1ULL << IRQ_MSDEI)
#define MIE_MSDEIE (1ULL << IRQ_MSDEI)

// MPTE encodings
#define MPTE_V (1ULL << 0)
#define MPTE_L (1ULL << 1)
#define MPTE_N (1ULL << 2)

// NAPOT leaf: G field at bits [15:12]
#define NAPOT_G_SHIFT 12
#define NAPOT_G_4     4  // 2MiB

// XWR permissions
#define XWR_NONE  0
#define XWR_R     1
#define XWR_W     2
#define XWR_RW    3
#define XWR_X     4
#define XWR_RX    5
#define XWR_WX    6
#define XWR_RWX   7

// HGATP mode encodings
#define HGATP_MODE_BARE   0
#define HGATP_MODE_Sv39x4 8
#define HGATP_MODE_Sv48x4 9

// PTE bits
#define PTE_V (1ULL << 0)
#define PTE_R (1ULL << 1)
#define PTE_W (1ULL << 2)
#define PTE_X (1ULL << 3)
#define PTE_U (1ULL << 4)
#define PTE_G (1ULL << 5)
#define PTE_A (1ULL << 6)
#define PTE_D (1ULL << 7)

// Inline CSR read/write
#define read_csr(csr) ({ uint64_t __v; asm volatile ("csrr %0, %1" : "=r"(__v) : "i"(csr)); __v; })
#define write_csr(csr, val) ({ asm volatile ("csrw %0, %1" :: "i"(csr), "r"(val)); })
#define set_csr(csr, val) ({ asm volatile ("csrs %0, %1" :: "i"(csr), "r"(val)); })
#define clear_csr(csr, val) ({ asm volatile ("csrc %0, %1" :: "i"(csr), "r"(val)); })

#endif // __CSR_DEFS_H__
