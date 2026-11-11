// SPDX-License-Identifier: Mulan-PSL-2.0
/*
 * NEMU device tree source template (RISC-V).
 *
 * This file is preprocessed by the C preprocessor (pulling in
 * generated/autoconf.h so that CONFIG_* macros expand to their current
 * Kconfig values) and then compiled by dtc into build/nemu.dtb.
 *
 * The resulting DTB is consumed by RDSM (rustsbi prototyper) via:
 *   cargo prototyper --fdt $NEMU_HOME/build/nemu.dtb --payload ...
 * prototyper embeds the DTB at build time and ignores the a1 register at
 * run time, so NEMU only needs to produce the DTB here; no run-time code
 * is involved.
 *
 * IMPORTANT TODO / known limitation:
 *   The "riscv,isa-extensions" property below is a STATIC placeholder list
 *   and is NOT auto-generated from Kconfig extension switches. It must be
 *   kept in sync manually with CONFIG_RVH / CONFIG_RV_SMMTT / CONFIG_RV_SSTC
 *   / CONFIG_RV_AIA / ... until auto-generation is implemented.
 */

#include <generated/autoconf.h>

/*
 * Fallback for builds with DETERMINISTIC disabled, in which case
 * CONFIG_CYCLES_PER_MTIME_TICK is not defined. Keep the default consistent
 * with the Kconfig default of CYCLES_PER_MTIME_TICK.
 */
#ifndef CONFIG_CYCLES_PER_MTIME_TICK
#define CONFIG_CYCLES_PER_MTIME_TICK 128
#endif

/*
 * Split a 64-bit value into high/low 32-bit cells for nodes whose parent
 * uses #address-cells = <2> / #size-cells = <2>. dtc evaluates these
 * bitwise/arithmetic expressions at compile time.
 */
#define HI32(x) ((x) >> 32)
#define LO32(x) ((x) & 0xffffffff)

/dts-v1/;

/ {
	model = "NEMU (riscv64)";
	#address-cells = <2>;
	#size-cells = <2>;

	aliases {
#ifdef CONFIG_HAS_UART16550
		serial0 = &uart16550;
#endif
	};

	chosen {
#ifdef CONFIG_HAS_UART16550
		/* Points prototyper's console at the uart16550 node. */
		stdout-path = "serial0";
#endif
	};

	memory@CONFIG_MBASE {
		device_type = "memory";
		reg = <HI32(CONFIG_MBASE) LO32(CONFIG_MBASE)
		       HI32(CONFIG_DTB_DRAM_SIZE) LO32(CONFIG_DTB_DRAM_SIZE)>;
	};

	/*
	 * CoVE substrate reservations (phase-6.5 D1b): regions carved out of
	 * RAM that the RDSM firmware manages outside the normal supervisor
	 * memory model. The Runtime excludes reserved ranges from
	 * SupervisorMemory, so S-mode physical-address plumbing via SBI (DBCN
	 * buffers, etc.) can never stray into them.
	 *
	 * Deliberately NOT reserved: [0x80800000, 0x80900000) — the host image
	 * region is the host-allocatable source area for COVH page conversion.
	 *
	 * Layout constants mirror cove-sw/xtask pack.rs (TSM_LOAD_PADDR /
	 * HOST_LOAD_PADDR / MPT_PAGE_POOL_PADDR); keep them in sync.
	 */
#ifdef CONFIG_RV_SMMTT
	reserved-memory {
		#address-cells = <2>;
		#size-cells = <2>;
		ranges;

		cove-tsm@80400000 {
			reg = <0x0 0x80400000 0x0 0x400000>;
			no-map;
		};

		cove-mpt-pool@80900000 {
			reg = <0x0 0x80900000 0x0 0x400000>;
			no-map;
		};
	};
#endif

	cpus {
		#address-cells = <1>;
		#size-cells = <0>;

		cpu@0 {
			device_type = "cpu";
			reg = <0>;
			compatible = "riscv";
			mmu-type = "riscv,sv48";
			/*
			 * timebase-frequency assumes a 1 GHz instruction
			 * frequency (NEMU CPI = 1) divided by
			 * CONFIG_CYCLES_PER_MTIME_TICK. If the instruction
			 * frequency model changes, update this assumption.
			 */
			timebase-frequency = <(1000000000 / CONFIG_CYCLES_PER_MTIME_TICK)>;
			riscv,isa = "rv64imafdc";
			/*
			 * Advertised extensions follow the Kconfig gates where a
			 * symbol exists (CONFIG_RVH / CONFIG_RV_SSTC /
			 * CONFIG_RV_SMMTT / CONFIG_RV_SMSDIA), so a build without
			 * the extension stops advertising it. "smaia" and "smepmp"
			 * have no matching Kconfig option and remain static.
			 */
			riscv,isa-extensions =
#ifdef CONFIG_RVH
				"h",
#endif
#ifdef CONFIG_RV_SSTC
				"sstc",
#endif
				"smaia",
#ifdef CONFIG_RV_SMMTT
				"smsdid", "smmpt",
#endif
#ifdef CONFIG_RV_SMSDIA
				"smsdia",
#endif
				"smepmp";

			intc: interrupt-controller {
				compatible = "riscv,cpu-intc";
				#interrupt-cells = <1>;
				interrupt-controller;
			};
		};

		/*
		 * Second hart declaration (phase-5.6 Track 3a): the DTB now
		 * advertises two harts so the firmware boot flow can be exercised
		 * against a multi-hart topology. NEMU's execution model is still
		 * single-hart: hart@1 is described but never scheduled, so this
		 * only validates that boot flow is unchanged under a multi-hart
		 * DTB. Running hart 1 requires the NEMU multi-hart execution
		 * model (Track 3b, separately scoped).
		 */
		cpu@1 {
			device_type = "cpu";
			reg = <1>;
			compatible = "riscv";
			mmu-type = "riscv,sv48";
			timebase-frequency = <(1000000000 / CONFIG_CYCLES_PER_MTIME_TICK)>;
			riscv,isa = "rv64imafdc";
			riscv,isa-extensions =
#ifdef CONFIG_RVH
				"h",
#endif
#ifdef CONFIG_RV_SSTC
				"sstc",
#endif
				"smaia",
#ifdef CONFIG_RV_SMMTT
				"smsdid", "smmpt",
#endif
#ifdef CONFIG_RV_SMSDIA
				"smsdia",
#endif
				"smepmp";

			intc1: interrupt-controller {
				compatible = "riscv,cpu-intc";
				#interrupt-cells = <1>;
				interrupt-controller;
			};
		};
	};

	soc {
		#address-cells = <2>;
		#size-cells = <2>;
		compatible = "simple-bus";
		ranges;

		clint@CONFIG_CLINT_MMIO {
			compatible = "sifive,clint0.0.0", "riscv,clint0";
			reg = <0x0 CONFIG_CLINT_MMIO 0x0 0x10000>;
			interrupts-extended = <&intc 3 &intc 7 &intc1 3 &intc1 7>;
		};

#ifdef CONFIG_HAS_PLIC
		plic@CONFIG_PLIC_ADDRESS {
			compatible = "riscv,plic0";
			reg = <0x0 CONFIG_PLIC_ADDRESS 0x0 0x4000000>;
			interrupts-extended = <&intc 11>;
			riscv,ndev = <52>;
		};
#endif

#ifdef CONFIG_RV_IMSIC
		/*
		 * IMSIC machine-level interrupt-file array (phase-6 AIA spike).
		 * One 4 KiB machine file per advertised hart: with
		 * riscv,guest-index-bits = 0 the machine file of the hart whose
		 * "<&intc 11>" entry appears Nth in interrupts-extended lives at
		 * CONFIG_IMSIC_ADDRESS + N * 0x1000. The MSI write port
		 * (seteipnum_le) is decoded at offset 0x000 of each file per
		 * AIA v1.0 section 3.5.
		 *
		 * Each interrupt file is a 64-bit eip/eie pair: identity zero is
		 * reserved, so 63 is the largest implemented identity. AIA v1.0
		 * section 3.1 sizes every interrupt file at one less than a
		 * multiple of 64 identities, which is what riscv,num-ids reports.
		 */
		imsic@CONFIG_IMSIC_ADDRESS {
			compatible = "riscv,imsics";
			reg = <0x0 CONFIG_IMSIC_ADDRESS 0x0 0x2000>;
			interrupt-controller;
			#interrupt-cells = <2>;
			interrupts-extended = <&intc 11 &intc1 11>;
			riscv,num-ids = <63>;
		};
#endif

#if defined(CONFIG_RV_IMSIC) && defined(CONFIG_RV_SMSDIA)
		/*
		 * IMSIC supervisor-domain interrupt-file array (SmmTT v0.49
		 * section 6.1). Address = B + n*2^I + h*2^D + file*2^12 with
		 * D = 13 (GEILEN = 1: one S file + G_0 per hart, page order
		 * S,G0), hart-index-bits k = 1 and domain shift I = k + D = 14.
		 * reg covers both implemented supervisor interrupt domains
		 * (SIDN 0 host, SIDN 1 confidential); the machine-level array
		 * above is deliberately kept in a separate address region per
		 * AIA v1.0 section 3.6.
		 */
		imsic-s@CONFIG_IMSIC_S_ADDRESS {
			compatible = "riscv,imsics";
			reg = <0x0 CONFIG_IMSIC_S_ADDRESS 0x0 0x8000>;
			interrupt-controller;
			#interrupt-cells = <2>;
			interrupts-extended = <&intc 9 &intc1 9>;
			riscv,num-ids = <63>;
			riscv,hart-index-bits = <1>;
			riscv,guest-index-bits = <1>;
		};
#endif

#ifdef CONFIG_HAS_UART16550
		uart16550: uart16550@CONFIG_UART16550_MMIO {
			compatible = "snps,dw-apb-uart", "ns16550a";
			reg = <0x0 CONFIG_UART16550_MMIO 0x0 0x20>;
			clock-frequency = <50000000>;
			reg-shift = <2>;
			reg-io-width = <4>;
		};
#endif

#ifdef CONFIG_HAS_UARTLITE
		uartlite@CONFIG_UARTLITE_MMIO {
			compatible = "xlnx,xps-uartlite-1.00.a";
			reg = <0x0 CONFIG_UARTLITE_MMIO 0x0 0xd>;
		};
#endif
	};
};
