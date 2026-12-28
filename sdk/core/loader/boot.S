// Copyright Microsoft and CHERIoT Contributors.
// SPDX-License-Identifier: MIT

#include "constants.h"
#include "defines.h"
#include "../switcher/trusted-stack-assembly.h"
#include <cheri-builtins.h>

#include <platform-switcher_cpu_features.h>
#if __has_include(<platform-switcher_cpu_features.inc>)
#	include <platform-switcher_cpu_features.inc>
#endif

/**
 * Machine-mode stack high water mark CSR
 */
#define CSR_MSHWM  0xbc1

/**
 * Machine mode stack high water mark stack base CSR
 */
#define CSR_MSHWMB 0xbc2



.include "assembly-helpers.s"

    .section .loader_start, "ax", @progbits

/*
 * Platforms may wish to hook the boot code before we've said anything at all.
 *
 * The "interface" provided to this #include is that the effects of the above
 * #include-s are in scope, as are the local symbols of this file, and that we
 * have introduced the ".loader_start" linker .section, which is presumed not to
 * have contents defined in any other file and is placed by the
 * sdk/firmware.rocode.ldscript.in file immediately after the well-known
 * "_start" symbol.
 *
 * This #include is therefore in a good position to insert very early
 * instructions if necessary and/or to define other .sections related to the
 * boot process.  It could even move this loader to a different .section.
 */
#if __has_include(<platform-early_boot_prestart.inc>)
#       include <platform-early_boot_prestart.inc>
#endif

    .p2align 2
    .type .Lstart,@function
.Lstart:

	/*
	 * There's very little we need to do in the persistent code section before
	 * jumping to the loader entry point.
	 */

1:
	auipcc			ca0, %cheriot_compartment_hi(.Lstart_ephemeral)
	cincoffset		ca0, ca0, %cheriot_compartment_lo_i(1b)
	cjr				ca0

.size .Lstart, . - .Lstart

    .section .text, "ax", @progbits
    .p2align 1
    .type .Lstart_ephemeral,@function
.Lstart_ephemeral:
	/*
	 * Any code between here and the call into the scheduler entry point (as
	 * returned by the loader), including the loader itself, has access to the
	 * root capabilities.
	 */

	// Load and keep the RW memory root in ca4 throughout
	cspecialr		ca4, mtdc

	// Build the RW root without GL(obal) in a5
	li				a5, ~CHERI_PERM_GLOBAL
	candperm		ca5, ca4, a5

	// Prepare a C execution stack
	la_abs			a3, bootStack
	li				a1, BOOT_STACK_SIZE
	csetaddr		csp, ca5, a3
	csetboundsexact	csp, csp, a1
	cincoffset		csp, csp, a1 // Move to the end and grow downwards.

	/*
	 * Platforms may wish to hook the boot code after we've gotten into "start".
	 * This is the right place to fill in any essential architectural features
	 * whose on-reset values are unspecified (likely to simplify gateware).
	 *
	 * This #include is expected to generate instructions, but of course other
	 * fancy stunts are possible (such as defining .subsections of .loader_start
	 * for new symbols).  Barring such other stunts, these instructions are
	 * generated into the *ephemeral* part of the loader code (and will be
	 * erased after the loader has run).
	 *
	 * At this point, the following register allocations are in place and are
	 * expected to be preserved by any code emitted by this #include:
	 *
	 *  - sp/x2 : holds the stack pointer with which the loader will run; this
	 *            can be used as scratch space by the emitted code and need not
	 *            be zeroed upon exit.
	 *
	 *  - a4/x14: holds the RW cap root.
	 *
	 *  - a5/x15: holds the RW cap root without GL(obal) permission.
	 *
	 * In particular, ra/x1, a0/x10, and a1/x11 are free and may be clobbered.
	 */
#if __has_include(<platform-early_boot.inc>)
#	include <platform-early_boot.inc>
#endif

	// Prepare a bounded, data RO, local pointer to the header.
	la_abs			a1, __compart_headers
	la_abs			a3, __compart_headers_size
	li				a2, ~(CHERI_PERM_STORE | \
					      CHERI_PERM_LOAD_STORE_CAP | \
					      CHERI_PERM_GLOBAL)
	candperm		ca2, ca4, a2
	csetaddr		ca1, ca2, a1
	// FIXME: This should be a set bounds exact, but we currently don't have a
	// 'pad to capability alignment' command in the linker script and it needs
	// to span two sections.
	csetbounds		ca1, ca1, a3

	/*
	 * Set up ra to be the loader's C++ entry point.
	 *
	 * We are safe to clobber ra here because this is the root function on
	 * the call stack.
	 */
		/*
		 * First set the lower bound on the loader's PCC.  While here, leave the
		 * executable root in ca2 for later use as an argument to the loader
		 * entrypoint itself.
		 */
1:
	auipcc			ca2, %cheriot_compartment_hi(.code_ephemeral_start)
	cincoffset		ca2, ca2, %cheriot_compartment_lo_i(1b)
		// Set the size
	la_abs			s0, .code_ephemeral_size
	csetboundsexact	cra, ca2, s0
		// Set the C++ entry point of loader
	la_abs			s0, loader_entry_point
	csetaddr		cra, cra, s0

	/*
	 * Build the loader's globals pointer.  The base address and length are
	 * specified in the header, and the permissions are *stack-flavored* (that
	 * is, granting S(tore)L(ocal) and not GL(obal).
	 */
	la_abs			s0, .data_ephemeral_start
	csetaddr		cgp, ca5, s0 // ca5 has the SL root.
	la_abs			s0, .data_ephemeral_size
	csetboundsexact	cgp, cgp, s0
	srli			s0, s0, 1
	cincoffset		cgp, cgp, s0

	/*
	 * mscratchc still has the sealing root; take it and stash the RW root.
	 * This is one instruction faster below than leaving the only copy in mtdc.
	 */
	cspecialrw		ca3, mscratchc, ca4

	// ca4 still has the RW memory root; nothing to change

	/*
	 * Reserve 16 bytes at the top of the stack to later hold the hazard pointer
	 * slot
	 */
	cincoffset		csp, csp, -ThreadHeapHazards_size

	/*
	 * The first argument (ca0) is a SchedEntryInfo out parameter.  Make space
	 * for it at the top of the current stack frame, where we can easily find
	 * it again after the call returns.
	 */
	// First make space for the thread infos
	la_abs			s1, __thread_count
	csetaddr		cs1, ca4, s1
	clhu			s1, 0(cs1)
	li			t0, -ThreadLoaderInfo_size
	mul			s1, s1, t0
	cincoffset		csp, csp, s1
	// ca1 now contains the bounded capability to the threads array
	neg				s1, s1
	csetboundsexact	ct0, csp, s1
	// Make space for the scheduler info
	cincoffset		csp, csp, -SchedulerEntryInfo_size
	csc				ct0, SchedulerEntryInfo_offset_threads(csp)
	csetbounds		ca0, csp, SchedulerEntryInfo_size

	// Call to loader_entry_point.
	cjalr			cra

.Lstart_ephemeral_after_loader:
	/*
	 * Atlas:
	 *   mepcc, mtcc, mtdc, mscratch: still holding primordial roots
	 *   pcc, ra: here, with ASR and full-address-space bounds
	 *   sp: capability to bootStack, presently pointing at a SchedulerEntryInfo
	 *       structure as populated by the loader
	 *   gp, tp, t0, t1, t2, s0, s1, a0, a1, a2, a3, a4, a5: dead, but may not
	 *       be safe to expose.  We will reuse these but gradually zero out the
	 *       ones we aren't using as we finish making our way to being the idle
	 *       thread.
	 */

	zeroOne			gp
	// Atlas update: gp: zero

	/*
	 * Prepare a trusted stack for the idle thread.  This structure is almost
	 * entirely present to simplify the scheduler.  Unlike other trusted stacks
	 * in the system, it does not make reference to a compartment export table.
	 */
	la_abs			a3, bootTStack
	li				a1, BOOT_TSTACK_SIZE
	cspecialr		ca0, mscratchc // mscratch still has the RW (G+SL) root
	csetaddr		ca3, ca0, a3
	csetboundsexact	ca3, ca3, a1
	/*
	 * Fib to the switcher that we've been created by the loader and so have an
	 * active 0-th TrustedStackFrame.  This matters only for invoking the
	 * initialisers below and keeps the switcher from taking a cross-return out
	 * of the 0th frame as a thread exit.
	 */
	li				a1, TrustedStack_size
	csh				a1, TrustedStack_offset_frameoffset(ca3)

	// Install the default value cpuFeatures for our idle thread.
	li				a1, SWITCHER_CPU_FEATURE_DEFAULT
#if __has_include(<platform-switcher_cpu_features.inc>)
	platform_switcher_cpu_features_activate a1, a2
#endif
	csh				a1, (TrustedStack_offset_frames + \
					      TrustedStackFrame_offset_cpuFeatures)(ca3)

	/*
	 * Initialise the stack high-water mark registers as if we have used the
	 * entirety of the loader stack.  The first cross-call (into an initialiser
	 * or the scheduler's initialization hook) will zero up to csp's address at
	 * time of call.
	 */
	cgetbase		a1, csp
	csrw			CSR_MSHWMB, a1
	csrw			CSR_MSHWM, a1

	/*
	 * Set up dummy hazard-pointer space in this trusted stack frame.
	 * The switcher wants to zero this on call and return, so make sure that it
	 * exists, to avoid a branch in the switcher.
	 */
	cgettop			a2, csp
	addi			a2, a2, -ThreadHeapHazards_size
	csetaddr		ca2, csp, a2
	csetbounds		ca2, ca2, ThreadHeapHazards_size
	csc				ca2, TrustedStack_offset_hazardPointers(ca3)

	/*
	 * At this point, we look enough like a RTOS thread that we're justified in
	 * installing ourselves to mtdc and the switcher exception vector to mtcc.
	 *
	 * This clobbers mtdc's initial value (the RW root) and mtcc's initial value
	 * (a RX root).
	 */
	cspecialw		mtdc, ca3
	clc				ca2, \
	  SchedulerEntryInfo_offset_switcherExceptionEntryPCC(csp)
	cspecialw		mtcc, ca2

	/*
	 * Install an ersatz "scheduler's exception_entry" PCC that's pointing at a
	 * `cret` instruction (below), which will cause any path through the
	 * switcher's `.Lexception_scheduler_call` to simply resume running the
	 * thread that was just taken off core.
	 *
	 * As a defense in depth, bound the pointer we use to just one instruction.
	 */
1:
	auipcc			ca0, %cheriot_compartment_hi(.Lcret)
	cincoffset		ca0, ca0, %cheriot_compartment_lo_i(1b)
1:
	auipcc			ca1, %cheriot_compartment_hi(.Lcret_end)
	cincoffset		ca1, ca1, %cheriot_compartment_lo_i(1b)
	sub				a1, a1, a0
	csetbounds		ca0, ca0, a1

	clc				ca1, \
	  SchedulerEntryInfo_offset_switcherSchedulerExceptionEntryPCC(csp)
	csc				ca0, 0(ca1)

	/*
	 * Clear most capability roots.
	 *
	 * - mtcc (aka mtvecc, mtvec) has just been set, above.
	 * - mtdc has just been set, above.
	 * - mscratchc holds a copy of the initial mtdc, the RW (G+SL) root, which
	 *   we briefly want again, so take it while writing zero
	 * - mepcc is safe to zero
	 */
	zeroOne			a0
	cspecialw		mepcc, ca0
	cspecialrw		ca0, mscratchc, ca0

	/*
	 * Prepare to zero the entire heap.  Get a capability to it in a0 and its
	 * maximum address in a1.
	 */
	la_abs			a1, __export_mem_heap
	csetaddr		ca0, ca0, a1
	la_abs			a1, __export_mem_heap_end

	/*
	 * That's about everything we can do before zeroing the heap, and that means
	 * erasing the span of memory holding the instructions we're running now!
	 * So go jump back to the persistent region.
	 *
	 * As a defense in depth, bound our code pointer to just that segment of
	 * code.
	 */
1:
	auipcc			ca2, %cheriot_compartment_hi(.Lstart_after_loader)
	cincoffset		ca2, ca2, %cheriot_compartment_lo_i(1b)
1:
	auipcc			ca3, %cheriot_compartment_hi(.Lstart_after_loader_end)
	cincoffset		ca3, ca3, %cheriot_compartment_lo_i(1b)
	sub				a3, a3, a2
	csetbounds		ca2, ca2, a3

	cjr				ca2

    .section .loader_start, "ax", @progbits
    .p2align 1
    .type .Lstart_after_loader,@function
.Lstart_after_loader:
	/*
	 * Atlas:
	 *
	 *   mepcc, mscratch: zero
	 *
	 *   mtcc: switcher entry vector
	 *
	 *   mtdc: idle thread trusted stack pointer
	 *
	 *   pcc: here, with ASR but bounds limited to from .Lstart_after_loader
	 *        until .Lstart_after_loader_end
	 *
	 *   ra: dead
	 *
	 *   sp: capability to bootStack, presently pointing at a SchedulerEntryInfo
	 *       structure as populated by the loader.
	 *
	 *   gp: zero
	 *
	 *   a0: RW capability spanning (at least) the heap, with address at the
	 *       smallest heap address
	 *
	 *   a1: largest heap address
	 *
	 *   tp, t0, t1, t2, s0, s1, a2, a3, a4, a5: dead, may not be safe to expose
	 */

.Lzero_heap:
	csc				c0, 0(ca0)
	cincoffset		ca0, ca0, 8
	bltu			a0, a1, .Lzero_heap

	/*
	 * Get the array of initialisers and the switcher PCC into
	 * switcher-preserved ("callee-save") psABI registers; these will be
	 * invariant while looping over initialisers.
	 */
	clc				cs0, SchedulerEntryInfo_offset_switcherPCC(csp)
	clc				cs1, SchedulerEntryInfo_offset_initialiserList(csp)

	// Loop prelude
.Lnext_initialiser:
	// Get the end of the initialiser list
	cgettop			t1, cs1
	// Loop exit
	bge				s1, t1, .Ldone_initialisers

	// Loop body
	// Load the sealed capability for the entry point
	clc				ct1, 0(cs1)
	/*
	 * Call the switcher.  We have verified (over in boot.cc) that initialisers
	 * take zero arguments, and so this call is going to zero all argument
	 * registers (a0 through a5) before entry to the untrusted function.  The
	 * switcher always returns to us with a2 through a5 (the argument and not
	 * also return registers) zeroed.
	 */
	cjalr			cs0
	// Increment the array pointer
	cincoffset		cs1, cs1, 8

	// Loop
	j				.Lnext_initialiser
.Ldone_initialisers:

	/*
	 * Load the scheduler entry point (as a cross-compartment function pointer,
	 * for use with the compartment switcher) and its argument.
	 */
	clc				ct1, SchedulerEntryInfo_offset_schedulerExportEntry(csp)
	clc				ca0, SchedulerEntryInfo_offset_threads(csp)

	/*
	 * Call the scheduler initialisation function (via the switcher).  We have
	 * verified (over in boot.cc) that this function takes exactly one argument,
	 * meaning that we don't have to worry about the contents of a1 from above.
	 */
	cjalr			cs0
	/*
	 * Atlas:
	 *
	 *   mepcc, mscratch: zero
	 *
	 *   mtcc: switcher entry vector
	 *
	 *   mtdc: idle thread trusted stack pointer
	 *
	 *   pcc, ra: here, with ASR and full-address-space bounds
	 *
	 *   sp: capability to bootStack, presently pointing at a SchedulerEntryInfo
	 *       structure as populated by the loader.  Everything below that is
	 *       zeroed from the switcher return path.
	 *
	 *   gp: zero (from above, spilled and restored by switcher)
	 *
	 *   tp, t0, t1, t2, a2, a3, a4, a5: zero (from switcher return path)
	 *
	 *   s0, s1, a0, a1: dead
	 */

	/*
	 * Done scheduler setup.  Prepare the current thread's stack for use by the
	 * scheduler's exception_entry function and install the appropriate caps to
	 * the switcher.
	 *
	 * Begin by loading everything we will need into registers...
	 */
	clc				cs0, \
	  SchedulerEntryInfo_offset_schedulerExceptionEntryPCC(csp)
	clc				cs1, \
	  SchedulerEntryInfo_offset_switcherSchedulerExceptionEntryPCC(csp)
	clc				ca0, \
	  SchedulerEntryInfo_offset_switcherSchedulerExceptionEntryCSP(csp)

	/*
	 * Now zero the entire stack up to the hazard pointer storage area we
	 * created at the top.  The switcher will have zeroed that for us, too.
	 * Conveniently, that's also where we want to set the stack capability's
	 * cursor before we install it to the switcher.
	 *
	 * We don't bother setting bounds on csp to exclude the hazard area, because
	 * both spans are accessible to the scheduler if it wishes.
	 */
	cgettop			a1, csp
	addi			a1, a1, -ThreadHeapHazards_size
.Lzero_stack:
	csc				cnull, 0(csp)
	cincoffset		csp, csp, 8
	bltu			sp, a1, .Lzero_stack

	// Install this stack as the switcher's scheduler exception_entry CSP
	csc				csp, 0(ca0)

	/*
	 * Install the scheduler's exception_entry PCC into the switcher.  This
	 * supplants the ersatz capability to `.Lcret` that we installed earlier.
	 */
	csc				cs0, 0(cs1)

	/*
	 * Drop our reference to the stack, as it is now exclusively property of the
	 * scheduler, having been installed over in switcher/entry.S's
	 * switcher_scheduler_entry_csp.  Zero some additional registers for defence
	 * in depth.
	 */
	zeroRegisters  ra, sp, s0, s1, a0, a1

	// Enable external and timer interrupts.
	li				t1, (MIE_MEIE | MIE_MTIE)
	csrs			mie, t1
	// Globally enable interrupts.
	csrsi			mstatus, MSTATUS_MIE

	// Note: In theory, we should drop ASR permission from pcc here, but we
	// don't really need to because there's no data processed by the wfi loop
	// that would allow an attacker to do anything useful.

	/*
	 * Yield to the scheduler to start real tasks, if a well-timed interrupt
	 * hasn't already kicked off the machinery.  We are enough like a real RTOS
	 * thread that we can do this just like stdlib.h's yield().
	 */
	ecall

	// The idle thread sleeps and only waits for interrupts.
.Lidle_loop:
	wfi
	j				.Lidle_loop

.size .Lstart_after_loader, . - .Lstart_after_loader

.Lstart_after_loader_end:

	/*
	 * A simple "return" instruction which we install as an ersatz scheduler
	 * exception_entry function while we are running initialisers.  That way, if
	 * initialisers `ecall` (or otherwise trap in a way that would enter the
	 * scheduler), the scheduler is not invoked and the thread simply resumes.
	 *
	 * This is somewhat kind and somewhat defense in depth, since the primary
	 * concern is that the scheduler's exception_entry function might gain
	 * access to on-stack state left by the loader and which has not yet been
	 * cleared, but, if we get here, we also haven't installed a copy of our
	 * stack pointer into the switcher yet.
	 */
.Lcret:
	cret

.Lcret_end:

	.section .loader_trusted_stack, "a", @progbits
	.p2align 3
	.type bootTStack, @object
	.size bootTStack, BOOT_TSTACK_SIZE
bootTStack:
	.fill BOOT_TSTACK_SIZE

	.section .loader_stack, "a", @progbits
	.p2align 4
	.type bootStack, @object
	.size bootStack, BOOT_STACK_SIZE
bootStack:
	.fill BOOT_STACK_SIZE
