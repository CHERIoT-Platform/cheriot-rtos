// Copyright Microsoft and CHERIoT Contributors.
// SPDX-License-Identifier: MIT

#include <assembly-helpers.h>

#ifdef __cplusplus
#	include <priv/riscv.h>

#	include "types.h"
#	include "../scheduler/loaderinfo.h"
namespace
{
	/// The return type of the loader, to pass information to the scheduler.
	struct SchedulerEntryInfo
	{
		/// The sentry to the switcher
		void *switcherPCC;
		/// The export entry for the scheduler entry
		const void *schedulerExportEntry;
		/// Start of initialiser list.
		void *initialiserList;

		/// The switcher's exception_entry, to be installed to mtcc.
		void *switcherExceptionEntryPCC;

		/**
		 * The location of the switcher's capability to the scheduler's
		 * exception_entry function, to be populated after initializers have
		 * run.
		 */
		void **switcherSchedulerExceptionEntryPCC;

		/**
		 * The location of the switcher's capability to the stack to be used
		 * when the core is running the scheduler's exception_entry function
		 * to be populated after the loader has switched off the stack.
		 */
		void **switcherSchedulerExceptionEntryCSP;

		/**
		 * A capability to the scheduler's exception_entry function, to be
		 * stored into the switcher after initializers have run (see, above,
		 * switcherSchedulerExceptionEntryPCC).
		 */
		void *schedulerExceptionEntryPCC;

		/// Thread descriptors for all threads
		ThreadLoaderInfo *threads;
	};
	using namespace loader;
	/*
	 * This structure will be allocated on the stack from assembly.  Make sure
	 * that its size is a multiple of 16 bytes to ensure that the stack is
	 * always 16-byte aligned.
	 */
	static_assert(sizeof(ThreadLoaderInfo) % 16 == 0);
	static_assert(sizeof(SchedulerEntryInfo) % 16 == 0);

	/*
	 * Two hazard pointers per thread.  More makes free slow, fewer is harder to
	 * use.
	 */
	static constexpr size_t HazardPointersPerThread = 2;

} // namespace
#endif

EXPORT_ASSEMBLY_OFFSET(SchedulerEntryInfo, switcherPCC, 0);
EXPORT_ASSEMBLY_OFFSET(SchedulerEntryInfo, schedulerExportEntry, 8);
EXPORT_ASSEMBLY_OFFSET(SchedulerEntryInfo, initialiserList, 16);
EXPORT_ASSEMBLY_OFFSET(SchedulerEntryInfo, switcherExceptionEntryPCC, 24);
EXPORT_ASSEMBLY_OFFSET(SchedulerEntryInfo,
                       switcherSchedulerExceptionEntryPCC,
                       32);
EXPORT_ASSEMBLY_OFFSET(SchedulerEntryInfo,
                       switcherSchedulerExceptionEntryCSP,
                       40);
EXPORT_ASSEMBLY_OFFSET(SchedulerEntryInfo, schedulerExceptionEntryPCC, 48);
EXPORT_ASSEMBLY_OFFSET(SchedulerEntryInfo, threads, 56);
EXPORT_ASSEMBLY_SIZE(SchedulerEntryInfo, 64);

// NOLINTBEGIN(readability-identifier-naming)
EXPORT_ASSEMBLY_EXPRESSION(MIE_MEIE, priv::MIE_MEIE, 0x800);
EXPORT_ASSEMBLY_EXPRESSION(MIE_MTIE, priv::MIE_MTIE, 0x080);
EXPORT_ASSEMBLY_EXPRESSION(MSTATUS_MIE, priv::MSTATUS_MIE, 8);
EXPORT_ASSEMBLY_EXPRESSION(ThreadHeapHazards_size,
                           HazardPointersPerThread * sizeof(void *),
                           16);
// NOLINTEND(readability-identifier-naming)

EXPORT_ASSEMBLY_SIZE(ThreadLoaderInfo, 16);
