/***************************************************************************************
* IMSIC layout of the NEMU platform, shared by the test modules
*
* The addresses must match src/isa/riscv64/Kconfig: CONFIG_IMSIC_ADDRESS places
* one 4 KiB machine-level interrupt file per hart, CONFIG_IMSIC_S_ADDRESS the
* supervisor-domain array. The hart offset is h * 2^D, and the S-level file
* page is followed by the guest file pages G0, G1, ... (AIA v1.0 section
* 3.6), so guest file g sits at (vgein + 1) pages. The domains are separated
* by the new constant I of Smmtt v0.49 section 6.1, the offset n * 2^I.
***************************************************************************************/

#ifndef __IMSIC_H__
#define __IMSIC_H__

#define IMSIC_MMIO_BASE 0x30000000ULL
#define IMSIC_SETEIPNUM_LE 0x000 /* AIA v1.0 section 3.5 */

#define IMSIC_S_BASE 0x30008000ULL
#define IMSIC_S_DOMAIN_SPAN 0x4000ULL /* 2^I, I = 14 */
#define IMSIC_S_HART_SPAN 0x2000ULL   /* 2^D, D = 13 */
#define IMSIC_S_FILE_SPAN 0x1000ULL

#define IMSIC_S_FILE(sidn, hart) \
    (IMSIC_S_BASE + (sidn) * IMSIC_S_DOMAIN_SPAN + (hart) * IMSIC_S_HART_SPAN)
#define IMSIC_G_FILE(sidn, hart, g) \
    (IMSIC_S_FILE(sidn, hart) + ((g) + 1) * IMSIC_S_FILE_SPAN)

/* Indirect CSR selectors of one interrupt file (AIA v1.0) */
#define ISELECT_EIDELIVERY  0x70
#define ISELECT_EITHRESHOLD 0x72
#define ISELECT_EIP0        0x80 /* RV64: identities 63:0 */
#define ISELECT_EIE0        0xC0 /* RV64: identities 63:0 */

#endif // __IMSIC_H__
