// Copyright Microsoft and CHERIoT Contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include "../switcher/trusted-stack.hh"
#include "assembly-helpers.h"
#include "debug.hh"
#include "defines.h"
#include <cheri.hh>
#include <concepts>
#include <magic_enum/magic_enum.hpp>
#include <stddef.h>
#include <stdint.h>

namespace loader
{
	struct CapReloc
	{
		ptraddr_t addr;
		ptraddr_t base;
		size_t    offset;
		size_t    len;
		size_t    flags;

		/**
		 * Returns true if this is a function pointer, false otherwise.
		 */
		[[nodiscard]] bool is_function() const
		{
			constexpr size_t FunctionBit = 0x80000000;
			return flags & FunctionBit;
		}
	};

	class Root
	{
		public:
		/// Hardware roots. Each correspond to a real root defined in the ISA.
		enum class ISAType : size_t
		{
			/// Sealing root, has sealing and user-defined permissions.
			Seal,
			/// Store root.  Has memory-access permissions including store but
			/// not execute.
			RW,
			/// Execute root.  Has memory-access permissions including execute
			/// but not store.
			Execute,
		};

		/**
		 * Software-defined roots. Depending on the ISA, these may or may not
		 * correspond to actual hardware roots.
		 */
		enum class Type : size_t
		{
			/// Sealing type, for creating sealing and unsealing keys.
			Seal,
			/**
			 * Type for building trusted stacks.  Trusted stacks are accessible
			 * only by the switcher and are the only things that are permitted
			 * to have both global and permit-store-local permissions.  Only
			 * sealed versions of these ever leave the switcher.
			 */
			TrustedStack,
			/**
			 * Execute type, used to build capabilities that will become
			 * compartment and library PCCs.
			 */
			Execute,
			/**
			 * Global type, used for all non-stack (global, heap) capabilities.
			 */
			RWGlobal,
			/**
			 * Store-local root.  Used for building stacks and for the loader to
			 * store local capabilities.
			 */
			RWStoreL
		};

// clang-18 requires `static` on explicit specializations of
// static member variable templates, while clang-19 warns if the `static`
// is present.
#if __clang_major__ > 18
#	define CONSTEXPR_STATIC_SPECIALIZATION constexpr
#else
#	define CONSTEXPR_STATIC_SPECIALIZATION static constexpr
#endif

		/**
		 * The architectural root for each type.  Template generic case
		 * evaluates to a null pointer so that it will give a type error if
		 * used.
		 */
		template<Type>
		constexpr static std::nullptr_t ArchitecturalRoot = nullptr;
		/**
		 * The software-defined sealing root corresponds directly to the
		 * architectural sealing root.
		 */
		template<>
		CONSTEXPR_STATIC_SPECIALIZATION ISAType ArchitecturalRoot<Type::Seal> =
		  ISAType::Seal;
		/**
		 * The software-defined trusted-stack root corresponds directly to the
		 * architectural read-write root.
		 */
		template<>
		CONSTEXPR_STATIC_SPECIALIZATION ISAType
		  ArchitecturalRoot<Type::TrustedStack> = ISAType::RW;
		/**
		 * The software-defined read-write global root is derived from the
		 * architectural rear-write root.
		 */
		template<>
		CONSTEXPR_STATIC_SPECIALIZATION ISAType
		  ArchitecturalRoot<Type::RWGlobal> = ISAType::RW;
		/**
		 * The software-defined store-local root is derived from the
		 * architectural rear-write root.
		 */
		template<>
		CONSTEXPR_STATIC_SPECIALIZATION ISAType
		  ArchitecturalRoot<Type::RWStoreL> = ISAType::RW;
		/**
		 * The software-defined executable root corresponds directly to the
		 * architectural executable root.
		 */
		template<>
		CONSTEXPR_STATIC_SPECIALIZATION ISAType
		  ArchitecturalRoot<Type::Execute> = ISAType::Execute;

		/**
		 * Mapping from architectural type to permissions.  Generic case is a
		 * null pointer to give type errors if ever used with an invalid value.
		 */
		template<ISAType>
		static constexpr std::nullptr_t ArchitecturalPermissions = nullptr;

		/**
		 * The permissions held by the sealing root.
		 */
		template<>
		CONSTEXPR_STATIC_SPECIALIZATION CHERI::PermissionSet
		  ArchitecturalPermissions<ISAType::Seal> = {CHERI::Permission::Global,
		                                             CHERI::Permission::Seal,
		                                             CHERI::Permission::Unseal,
		                                             CHERI::Permission::User0};
		/**
		 * The permissions held by the execute root.
		 */
		template<>
		CONSTEXPR_STATIC_SPECIALIZATION CHERI::PermissionSet
		  ArchitecturalPermissions<ISAType::Execute> = {
		    CHERI::Permission::Global,
		    CHERI::Permission::Execute,
		    CHERI::Permission::Load,
		    CHERI::Permission::LoadStoreCapability,
		    CHERI::Permission::LoadMutable,
		    CHERI::Permission::LoadGlobal,
		    CHERI::Permission::AccessSystemRegisters};
		/**
		 * The permissions held by the store root.
		 */
		template<>
		CONSTEXPR_STATIC_SPECIALIZATION CHERI::PermissionSet
		  ArchitecturalPermissions<ISAType::RW> = {
		    CHERI::Permission::Global,
		    CHERI::Permission::Load,
		    CHERI::Permission::Store,
		    CHERI::Permission::StoreLocal,
		    CHERI::Permission::LoadStoreCapability,
		    CHERI::Permission::LoadMutable,
		    CHERI::Permission::LoadGlobal};

		/**
		 * Permissions for this (software-defined) root.  By default, these are
		 * identical to the architectural root from which this is derived.
		 */
		// NOLINTBEGIN(google-readability-casting)
		// The lint is disabled because clang-tidy reports a nonsensical
		// warning about C vs C++-style casts on this line.
		template<Type Ty>
		constexpr static CHERI::PermissionSet Permissions =
		  ArchitecturalPermissions<ArchitecturalRoot<Ty>>;
		// NOLINTEND(google-readability-casting)

		/**
		 * The permissions held by the global (software-defined) root.  In
		 * software, we ensure that nothing has both global and store-local
		 * permissions by deriving two new roots from the root that permits
		 * storing.  The global root has global permission but not store local.
		 */
		template<>
		CONSTEXPR_STATIC_SPECIALIZATION CHERI::PermissionSet
		  Permissions<Type::RWGlobal> =
		    ArchitecturalPermissions<ISAType::RW>.without(
		      CHERI::Permission::StoreLocal);
		/**
		 * The permissions held by the store-local (software-defined) root.  In
		 * software, we ensure that nothing has both global and store-local
		 * permissions by deriving two new roots from the root that permits
		 * storing.  The store-local root has store-local permission but not
		 * global.
		 */
		template<>
		CONSTEXPR_STATIC_SPECIALIZATION CHERI::PermissionSet
		  Permissions<Type::RWStoreL> =
		    ArchitecturalPermissions<ISAType::RW>.without(
		      CHERI::Permission::Global);

#undef CONSTEXPR_STATIC_SPECIALIZATION

		/**
		 * Install a root corresponding to an architectural root type.
		 *
		 * This derives and stores capabilities for each of the
		 * software-defined roots that should inherit from this.  After this
		 * call, the architectural roots can be destroyed.
		 */
		template<ISAType ArchitecturalType>
		static inline void
		install_root(CHERI::Capability<void> architecturalRootCapability)
		{
			magic_enum::enum_for_each<Type>([&](auto val) {
				constexpr Type SoftwareType = val;
				if constexpr (ArchitecturalRoot<SoftwareType> ==
				              ArchitecturalType)
				{
					static_assert(
					  Permissions<SoftwareType>.can_derive_from(
					    ArchitecturalPermissions<ArchitecturalType>),
					  "Software-defined root expects more permissions than the "
					  "architectural root from which it is derived");
					auto softwareRoot = architecturalRootCapability;
					if constexpr (ArchitecturalPermissions<ArchitecturalType> !=
					              Permissions<SoftwareType>)
					{
						softwareRoot.permissions() &= Permissions<SoftwareType>;
					}
					roots[static_cast<size_t>(SoftwareType)] = softwareRoot;
				}
			});
		}

		template<Type                 Type,
		         CHERI::PermissionSet RequestedPermissions,
		         bool                 Precise = true>
		static inline void *build_from_root(ptraddr_t addr, size_t size)
		{
			check_permissions<RequestedPermissions, Permissions<Type>>();
			auto ret      = roots[static_cast<size_t>(Type)];
			ret.address() = addr;
			if constexpr (Precise)
			{
				ret.bounds() = size;
			}
			else
			{
				ret.bounds().set_inexact(size);
			}
			ret.permissions() &= RequestedPermissions;

			return ret;
		}

		private:
		/**
		 * Helper template that checks permissions.  This is used so that the
		 * permission bitmaps for the requested and original permissions are
		 * present in the compiler's error message, making it easy to see the
		 * ones that are missing.
		 */
		template<CHERI::PermissionSet Derived, CHERI::PermissionSet Original>
		static constexpr void check_permissions()
		{
			static_assert(Derived.can_derive_from(Original),
			              "Cannot derive the requested permissions from the "
			              "specified root");
		}

		/**
		 * The set of capabilities from which all others will be derived.
		 */
		static inline constinit CHERI::Capability<void>
		  roots[magic_enum::enum_count<Type>()];
	};

	/**
	 * Helper concept for determining if something is an address.
	 */
	template<typename T>
	concept IsAddress =
	  std::same_as<T, ptraddr_t> || std::same_as<T, ptraddr_t &> ||
	  std::same_as<T, const ptraddr_t &>;

	/**
	 * Concept for a raw address range.  This exposes a range of addresses.
	 */
	template<typename T>
	concept IsAddressRange = requires(T range) {
		{ range.size() } -> IsAddress;
		{ range.start() } -> IsAddress;
	};

	/**
	 * The header that describes a firmware image.  This contains all of the
	 * information that the loader needs to find compartments and initialise
	 * imports and exports.
	 */
	struct __packed ImgHdr
	{
		/**
		 * Helper for encapsulating an address range.
		 */
		template<size_t Shift>
		struct __packed ShiftedAddressRange
		{
			/**
			 * Start address.
			 */
			ptraddr_t startAddress;

			/**
			 * Size in bytes.
			 */
			uint16_t smallSize;

			/**
			 * Returns the start address.
			 */
			[[nodiscard]] ptraddr_t start() const
			{
				return startAddress;
			}

			/**
			 * Returns the size as a 32-bit value.
			 */
			[[nodiscard]] size_t size() const
			{
				return static_cast<size_t>(smallSize) << Shift;
			}

			/**
			 * Returns the end address.
			 */
			[[nodiscard]] ptraddr_t end() const
			{
				return startAddress + size();
			}
		};

		static_assert(IsAddressRange<ShiftedAddressRange<0>>,
		              "ShiftedAddressRange should be an address range");

		/**
		 * Helper for encapsulating an address range of large or oddly-sized
		 * lenthgs.
		 */
		struct __packed BigAddressRange
		{
			/**
			 * Start address.
			 */
			ptraddr_t startAddress;

			/**
			 * End address.
			 */
			ptraddr_t endAddress;

			/**
			 * Returns the start address.
			 */
			[[nodiscard]] ptraddr_t start() const
			{
				return startAddress;
			}

			/**
			 * Returns the size as a 32-bit value.
			 */
			[[nodiscard]] size_t size() const
			{
				return endAddress - startAddress;
			}

			/**
			 * Returns the end address.
			 */
			[[nodiscard]] ptraddr_t end() const
			{
				return endAddress;
			}
		};

		static_assert(IsAddressRange<BigAddressRange>,
		              "BigAddressRange should be an address range");

		/**
		 * Program code range (all compartment and library PCCs).
		 */
		BigAddressRange pccsRange;

		/**
		 * Program mutable data range (all compartment GDCs).
		 */
		BigAddressRange gdcsRange;

		/**
		 * Image-spanning capability relocation records
		 */
		ShiftedAddressRange<2> capRelocs;

		/**
		 * Heap allocator areana range
		 */
		BigAddressRange heapArenaRange;

		/**
		 * Range of addresses swept by the revoker
		 */
		BigAddressRange revokerSweepRange;

		/**
		 * The range of MMIO devices.  Import table entries may point outside
		 * compartment export entries if their addresses are within this range;
		 * this is what enables the MMIO_CAPABILITY primitives.
		 */
		BigAddressRange mmiosRange;

		/**
		 * The range of statically-allocated shared objects.  Import table
		 * entries may point outside compartment export entries if their
		 * addresses are within this range; this is what enables the
		 * SHARED_OBJECT primitives.
		 */
		BigAddressRange staticSharedObjectsRange;

		/**
		 * The header for the switcher.  This is not a full compartment, it has
		 * no state other than its code, which contains read-only globals for a
		 * sealing key and the capabilities required to enter the scheduler.
		 */
		struct __packed
		{
			/**
			 * The PCC for the compartment switcher.
			 */
			ShiftedAddressRange<0> code;

			/**
			 * The PCC-relative location of the cross-compartment call return
			 * path, used to build the initial return addresses for threads.
			 * That is, "switcher_after_compartment_call".
			 */
			uint16_t crossCallReturnEntry;

			/**
			 * The PCC-relative location of the sealing key, which the
			 * compartment switcher will use to unseal import table entries.
			 */
			uint16_t sealingKey;

			/**
			 * The PCC-relative location of the scheduler's entry point
			 * capability. This is used by the switcher to transition to the
			 * scheduler.
			 */
			uint16_t schedulerPCC;

			/**
			 * The PCC-relative location of the scheduler's global capability.
			 * This is used by the switcher to transition to the scheduler.
			 */
			uint16_t schedulerCGP;

			/**
			 * The PCC-relative location of the scheduler's stack capability.
			 * This is used by the switcher to transition to the scheduler.
			 */
			uint16_t schedulerCSP;

			/**
			 * The offset into the switcher's PCC that is exception_entry_asm.
			 */
			uint16_t exceptionEntry;

			/**
			 * Export table address and length.
			 *
			 * The first export is "well known" to be the compartment switcher
			 * entry point.  See the `export`s at the end of our
			 * sdk/core/switcher/entry.S .
			 */
			ShiftedAddressRange<0> exportTable;

			/**
			 * The location of the sealing key as a full address.
			 */
			[[nodiscard]] ptraddr_t sealing_key() const
			{
				return code.start() + sealingKey;
			}

			/**
			 * The location of scheduler's PCC as a full address.
			 */
			[[nodiscard]] ptraddr_t scheduler_pcc() const
			{
				return code.start() + schedulerPCC;
			}

			/**
			 * The location of the scheduler's CGP as a full address.
			 */
			[[nodiscard]] ptraddr_t scheduler_cgp() const
			{
				return code.start() + schedulerCGP;
			}

			/**
			 * The location of the scheduler's CGP as a full address.
			 */
			[[nodiscard]] ptraddr_t scheduler_csp() const
			{
				return code.start() + schedulerCSP;
			}

			/**
			 * The location of exception_entry_asm as a full address.
			 */
			[[nodiscard]] ptraddr_t exception_entry() const
			{
				return code.start() + exceptionEntry;
			}

		} switcher;

		/**
		 * Privileged compartment header.  Privileged compartments have a
		 * sealing key, in addition to the other attributes of a compartment,
		 * and may be handled differently by the loader.
		 */
		struct __packed PrivilegedCompartment
		{
			/**
			 * The compartment's PCC.
			 */
			ShiftedAddressRange<0> code;

			/**
			 * The compartment's globals.
			 */
			ShiftedAddressRange<2> data;

			/**
			 * The import table for the compartment.
			 */
			ShiftedAddressRange<0> importTable;

			/**
			 * The export table for the compartment.
			 */
			ShiftedAddressRange<0> exportTable;

			/**
			 * The range of statically allocated sealed objects for this
			 * compartment.
			 */
			ShiftedAddressRange<0> sealedObjects;

			/**
			 * Returns the range of the import table.
			 */
			[[nodiscard]] auto import_table() const
			{
				return importTable;
			}

			/**
			 * Returns the location of the sealing key used by the scheduler.
			 */
			[[nodiscard]] ptraddr_t sealing_key() const
			{
				return code.start();
			}

			/**
			 * Privileged libraries are privileged compartments without data
			 * segments.
			 */
			[[nodiscard]] bool is_privileged_library() const
			{
				return (data.start() == 0) && (data.size() == 0);
			}
		};

		class __packed
		{
			/**
			 * Indexes of the privileged compartments.
			 */
			enum PrivilegedCompartmentNumbers
			{
				/// The scheduler
				Scheduler,
				/// The memory allocator, if any.
				Allocator,
				/// The fast token unsealer
				TokenLibrary,
				/// The software revoker implementation, if any.
				SoftwareRevoker,
				/// The number of privileged compartments.
				PrivilegedCompartmentCount
			};

			/**
			 * Array of the privileged compartments.
			 */
			PrivilegedCompartment compartments[PrivilegedCompartmentCount];

			public:
			/**
			 * Returns a reference to the scheduler's header.
			 */
			[[nodiscard]] const PrivilegedCompartment &scheduler() const
			{
				return compartments[Scheduler];
			}

			/**
			 * Returns a reference to the allocator's header.  The code size
			 * will be zero if there is no such compartment in the application.
			 */
			[[nodiscard]] const PrivilegedCompartment &allocator() const
			{
				return compartments[Allocator];
			}

			/**
			 * Returns a reference to the object-fast-paths library's header.
			 */
			[[nodiscard]] const PrivilegedCompartment &token_library() const
			{
				return compartments[TokenLibrary];
			}

			/**
			 * Returns a reference to the software revoker's header.  The code
			 * size will be zero if there is no such compartment in the
			 * application.
			 */
			[[nodiscard]] const PrivilegedCompartment &software_revoker() const
			{
				return compartments[SoftwareRevoker];
			}

			/**
			 * Returns an iterator for privileged compartments.
			 */
			[[nodiscard]] const PrivilegedCompartment *begin() const
			{
				return compartments;
			}

			/**
			 * Returns an end iterator for privileged compartments.
			 */
			[[nodiscard]] const PrivilegedCompartment *end() const
			{
				return compartments + PrivilegedCompartmentCount;
			}
		} privilegedCompartments;

		/**
		 * Convenience function to get the header for the scheduler.
		 */
		[[nodiscard]] const PrivilegedCompartment &scheduler() const
		{
			return privilegedCompartments.scheduler();
		}

		/**
		 * Convenience function to get the header for the allocator.
		 */
		[[nodiscard]] const PrivilegedCompartment &allocator() const
		{
			return privilegedCompartments.allocator();
		}

		/**
		 * Convenience function to get the header for the object-fast-paths
		 * library.
		 */
		[[nodiscard]] const PrivilegedCompartment &token_library() const
		{
			return privilegedCompartments.token_library();
		}

		/**
		 * Magic number.  A random value that is always at this location.
		 * Provides some sanity checking that the linker script is in sync with
		 * this header.
		 */
		uint32_t magic;

		/**
		 * Returns true if the magic field contains the expected value.
		 */
		[[nodiscard]] bool is_magic_valid() const
		{
			// This is a random 32-bit number and should be changed whenever
			// the compartment header layout changes to provide some sanity
			// checking.
			return magic == 0x196823d6;
		}

		/**
		 * The total number of libraries.  This is the number of entries in
		 * the `compartments` array that are libraries.
		 */
		uint16_t libraryCount;

		/**
		 * The total number of compartments.  This is the number of entries in
		 * the `compartments` array that are stateful compartments.
		 */
		uint16_t compartmentCount;

		/**
		 * The firmware initialiser list.
		 */
		ShiftedAddressRange<0> initialisers;

		/**
		 * The raw compartment header that's generated in the final link step.
		 * This is parsed to an internal representation, used during linking,
		 * and then discarded.
		 */
		struct __packed CompartmentHeader
		{
			/**
			 * The bias in the code size.  The value stored in the header is
			 * left shifted by this quantity to give the correct value.
			 */
			static constexpr uint16_t CodeSizeShift = 3;

			/**
			 * Compartment headers should never be copied or moved, only
			 * referenced, so delete the copy constructor.
			 */
			CompartmentHeader(CompartmentHeader &) = delete;

			/**
			 * The code section for this compartment.
			 */
			ShiftedAddressRange<CodeSizeShift> code;

			/**
			 * Length in bytes of the import table.  The start of the import
			 * table is always at the start of the code section.
			 */
			uint16_t importTableSize;

			/**
			 * Returns the import table as an address range.
			 */
			[[nodiscard]] ShiftedAddressRange<0> import_table() const
			{
				return {code.start(), importTableSize};
			}

			/**
			 * Export table start location.
			 */
			ShiftedAddressRange<0> exportTable;

			/**
			 * The (mutable) data section for this compartment.
			 */
			ShiftedAddressRange<2> data;

			/**
			 * The size in bytes of the data section that is initialised
			 * (everything after this should be zeroes).  This is currently
			 * unused but can eventually allow compartment reset.
			 *
			 * This counts in the same units as `data.size()`.
			 */
			uint16_t initialisedDataSize;

			/**
			 * The range of the cap relocs for this section.
			 */
			ShiftedAddressRange<0> capRelocs;

			/**
			 * The range of statically allocated sealed objects for this
			 * compartment.
			 */
			ShiftedAddressRange<0> sealedObjects;

			/**
			 * The range of initialised data for this compartment.
			 */
			ShiftedAddressRange<2> initialised_data()
			{
				return {data.start(), initialisedDataSize};
			}

			/**
			 * The range of zeroed data for this compartment.
			 */
			ShiftedAddressRange<2> zeroed_data()
			{
				return {
				  data.start() + initialisedDataSize,
				  static_cast<uint16_t>(data.smallSize - initialisedDataSize)};
			}
		};
		static_assert(sizeof(CompartmentHeader) == 34,
		              "Keep the compartment-header extent check in the linker "
		              "script in sync");

		/**
		 * Array of compartments.
		 */
		CompartmentHeader compartmentHeaders[];

		/**
		 * Class encapsulating a range of typed values.
		 */
		template<typename T>
		class Range
		{
			friend class ImgHdr;
			const T *first;
			const T *onePastEnd;
			Range(const T *first, const T *onePastEnd)
			  : first(first), onePastEnd(onePastEnd)
			{
			}

			public:
			/**
			 * Begin iterator.
			 */
			[[nodiscard]] const T *begin() const
			{
				return first;
			}

			/**
			 * End iterator.
			 */
			[[nodiscard]] const T *end() const
			{
				return onePastEnd;
			}
		};

		/**
		 * Structure describing the configuration of a single thread.
		 */
		struct __packed ThreadConfig
		{
			/**
			 * The priority of this thread.
			 */
			uint16_t priority;
			/**
			 * The address of the export table entry for the entry point for
			 * this thread.
			 */
			ptraddr_t entryPoint;
			/**
			 * The location for the stack for this thread.
			 */
			ShiftedAddressRange<0> stack;
			/**
			 * The location for the trusted stack for this thread.
			 */
			ShiftedAddressRange<0> trustedStack;
		};
		static_assert(
		  sizeof(ThreadConfig) == 18,
		  "Keep the thread-record extent check in the linker script in sync");

		/**
		 * Structure describing the threads in this image.
		 */
		class __packed ThreadInfo
		{
			/**
			 * The total number of threads.
			 */
			uint16_t threadCount;

			/**
			 * The array of per-thread configuration data.
			 */
			ThreadConfig threadConfigs[];

			public:
			/**
			 * Returns the per-thread configuration data range.
			 */
			[[nodiscard]] Range<const ThreadConfig> threads() const
			{
				return {threadConfigs, &threadConfigs[threadCount]};
			}

			/**
			 * Returns the number of threads in this image.
			 */
			[[nodiscard]] auto count() const
			{
				return threadCount;
			}
		};

		/// Convenience type for a range of compartment headers.
		using CompartmentHeaderRange = Range<CompartmentHeader>;

		[[nodiscard]] const CompartmentHeaderRange libraries() const
		{
			return {compartmentHeaders, &compartmentHeaders[libraryCount]};
		}

		[[nodiscard]] const CompartmentHeaderRange compartments() const
		{
			return {&compartmentHeaders[libraryCount],
			        &compartmentHeaders[libraryCount + compartmentCount]};
		}

		[[nodiscard]] const CompartmentHeaderRange
		libraries_and_compartments() const
		{
			return {compartmentHeaders,
			        &compartmentHeaders[libraryCount + compartmentCount]};
		}

		[[nodiscard]] auto threads() const
		{
			return reinterpret_cast<const ThreadInfo *>(
			         &compartmentHeaders[libraryCount + compartmentCount])
			  ->threads();
		}

		[[nodiscard]] auto thread_count() const
		{
			return reinterpret_cast<const ThreadInfo *>(
			         &compartmentHeaders[libraryCount + compartmentCount])
			  ->count();
		}
	};

	/**
	 * An entry in an import table.  This is an address and an optional size on
	 * load and becomes a capability.
	 */
	union ImportEntry
	{
		/**
		 * Bit in `sizeAndPermissions` indicating that this import has load
		 * permission.
		 */
		static constexpr size_t PermitLoad = (1UL << 31);

		/**
		 * Bit in `sizeAndPermissions` indicating that this import has store
		 * permission.
		 */
		static constexpr size_t PermitStore = (1UL << 30);

		/**
		 * Bit in `sizeAndPermissions` indicating that this import has
		 * load/store capabilities permission.
		 */
		static constexpr size_t PermitLoadStoreCapabilities = (1UL << 29);

		/**
		 * Bit in `sizeAndPermissions` indicating that this import has
		 * load-mutable permission.
		 */
		static constexpr size_t PermitLoadMutable = (1UL << 28);

		/**
		 * Bit in `sizeAndPermissions` indicating that this import has
		 * load-global permission.
		 */
		static constexpr size_t PermitLoadGlobal = (1UL << 27);

		/**
		 * Mask for the used permissions.
		 */
		static constexpr size_t PermissionsMask =
		  PermitLoad | PermitStore | PermitLoadStoreCapabilities |
		  PermitLoadMutable | PermitLoadGlobal;

		/**
		 * Mask for the space reserved for permissions.
		 */
		static constexpr size_t ReservedPermissionsMask = 0xff000000;

		/**
		 * Mask for the space not used yet for permissions.
		 */
		static constexpr size_t UnusedPermissionsMask =
		  ReservedPermissionsMask & ~PermissionsMask;

		static_assert(
		  (PermissionsMask & ReservedPermissionsMask) == PermissionsMask,
		  "Permissions must be in the space reserved for permissions");

		/**
		 * Mask for the size.
		 */
		static constexpr size_t SizeMask = ~ReservedPermissionsMask;

		/**
		 * State on boot.
		 */
		struct
		{
			/**
			 * Address.  If the low bit is 1 and this points to an export table
			 * entry then this should be a direct call, skipping the compartment
			 * switcher and not changing $cgp.
			 */
			ptraddr_t address;

			/**
			 * The size and permissions.  The size is currently used for static
			 * sealed objects and MMIO imports.  The permissions part is used
			 * only for MMIO regions.
			 *
			 * The size is stored in the low 24 bits.  We cannot provide
			 * fine-grained capabilities beyond that size, leaving the top 8
			 * bits free.  These encode a subset of permissions.  MMIO regions
			 * cannot be local or executable.
			 */
			size_t sizeAndPermissions;
		};

		/**
		 * The initialised value of this.
		 */
		void *pointer;

		/**
		 * Returns the size.
		 */
		[[nodiscard]] size_t size() const
		{
			Debug::Invariant((sizeAndPermissions & UnusedPermissionsMask) == 0,
			                 "Unused bits in sizeAndPermissions are not zero, "
			                 "field contains {}",
			                 sizeAndPermissions);
			return sizeAndPermissions & SizeMask;
		}

		/**
		 * The permissions requested for this MMIO export.
		 */
		[[nodiscard]] CHERI::PermissionSet permissions() const
		{
			using CHERI::Permission;
			// If we dynamically initialise from an initialiser list, we end up
			// with a memcpy call, which breaks the loader.  A copy construct
			// from a constexpr version is a simple 32-bit assignment and so
			// doesn't suffer from this problem.
			constexpr CHERI::PermissionSet DefaultPermissions{
			  Permission::Global,
			  Permission::Load,
			  Permission::Store,
			  Permission::LoadStoreCapability,
			  Permission::LoadMutable,
			  Permission::LoadGlobal};
			CHERI::PermissionSet p{DefaultPermissions};
			if ((sizeAndPermissions & PermitLoad) == 0)
			{
				p = p.without(Permission::Load);
			}
			if ((sizeAndPermissions & PermitStore) == 0)
			{
				p = p.without(Permission::Store);
			}
			if ((sizeAndPermissions & PermitLoadStoreCapabilities) == 0)
			{
				p = p.without(Permission::LoadStoreCapability);
			}
			if ((sizeAndPermissions & PermitLoadMutable) == 0)
			{
				p = p.without(Permission::LoadMutable);
			}
			if ((sizeAndPermissions & PermitLoadGlobal) == 0)
			{
				p = p.without(Permission::LoadGlobal);
			}
			return p;
		}
	};
	static_assert(sizeof(ImportEntry) == sizeof(void *));

	struct ImportTable
	{
		void       *switcher;
		ImportEntry imports[];
	};

	/**
	 * The header of an export table.
	 *
	 * This is followed by an array of `ExportEntry`.
	 */
	struct ExportTableHeader
	{
		/**
		 * The compartment's $pcc.
		 */
		void *pcc;

		/**
		 * The compartment's $cgp.
		 */
		void *cgp;

		/**
		 * The offset of the compartment's error handler from the start of
		 * `pcc`.  A value of 0xffff indicates that this compartment does not
		 * provide an error handler.
		 *
		 * The value provided by the linker is a displacement from the address
		 * one past the end of the import table, and we will rewrite it to be
		 * the displacement from the start of PCC.  That is, the various
		 * "middle" linker scripts (sdk/compartment.ldscript and friends) do not
		 * need to know the final layout, nor does the switcher, but we, the
		 * loader, and the linker -- or, more accurately, the top-level ldscript
		 * generated from sdk/firmware.*.ldscript.in -- must agree that code
		 * begins immediately after the import table.
		 */
		uint16_t errorHandler;

		/**
		 * The offset of the compartment's stackless error handler from the
		 * start of `pcc`.  A value of 0xffff indicates that this compartment
		 * does not provide a stackless error handler.
		 *
		 * See the comment on `errorHandler` for the nuances of this value, too.
		 */
		uint16_t errorHandlerStackless;
	};

	/**
	 * The size of all fields in an ExportTableHeader.
	 *
	 * Marking the structure as __packed triggers warnings since it contains
	 * capablities, and leaving it unmarked introduces some padding that isn't
	 * actually present in the tables generated in our linker script.
	 */
	static constexpr size_t ExportTableHeaderSize = 20;

	// It's not quite what we mean, but it captures what's going on
	static_assert(ExportTableHeaderSize ==
	              offsetof(ExportTableHeader, errorHandlerStackless) +
	                sizeof(ExportTableHeader::errorHandlerStackless));

	/**
	 * The interrupt status for a called function.
	 *
	 * The values correspond to the encoding in the export table.
	 */
	enum class InterruptStatus
	{
		/// Interrupt status is inherited from the caller.
		Inherited = 0,
		/// Interrupts are enabled.
		Enabled = 1,
		/// Interrupts are disabled.
		Disabled = 2,
	};

	/**
	 * An export table entry, used to describe a compartment's entry point.
	 */
	struct __packed ExportEntry
	{
		/**
		 * The shift amount to move the bits used to store the interrupt
		 * status to the low bits of the word.
		 */
		static constexpr uint8_t InterruptStatusShift = 3;

		/**
		 * The mask to isolate the bits that describe interrupt status.
		 */
		static constexpr uint8_t InterruptStatusMask =
		  static_cast<uint8_t>(0b11) << InterruptStatusShift;

		static constexpr uint8_t InterruptStatusSwitcherMask =
		  static_cast<uint8_t>(0b10) << InterruptStatusShift;

		/*
		 * The switcher tests the high bit of the InterruptStatus word of
		 * compartment-crossing calls through export entries by masking the
		 * ExportEntry::flags field with InterruptStatusSwitcherMask.  Assert
		 * that its understanding is correct.
		 */
		static_assert(
		  ((static_cast<int>(InterruptStatus::Enabled)
		    << InterruptStatusShift) &
		   InterruptStatusSwitcherMask) == 0,
		  "Switcher interpretation of InterruptStatus no longer correct");
		static_assert(
		  ((static_cast<int>(InterruptStatus::Disabled)
		    << InterruptStatusShift) &
		   InterruptStatusSwitcherMask) != 0,
		  "Switcher interpretation of InterruptStatus no longer correct");

		/**
		 * The flag indicating that this is a fake entry used to identify
		 * sealing types.  No import table entries should refer to this
		 * other than from the same compartment, which will be populated
		 * with a sealing capability. Statically sealed objects will have
		 * their first word initialised to point to this, the loader will
		 * set them up to instead hold the value of the sealing key.
		 */
		static constexpr uint8_t SealingTypeEntry =
		  static_cast<uint8_t>(0b100000);

		static_assert((InterruptStatusMask & SealingTypeEntry) == 0);

		/**
		 * The offset from the start of this compartment's PCC of the called
		 * function.
		 *
		 * If this is a sealing key, then this will be filled in by the
		 * loader to indicate the sealing type.
		 */
		uint16_t functionStart;

		/**
		 * The minimum stack size required by this function.
		 */
		uint8_t minimumStackSize;

		/**
		 * Flags.  The low three bits indicate the number of registers that
		 * should be passed in the compartment switcher.  The next two bits
		 * indicate the interrupt status.  The remaining three are currently
		 * unused.
		 */
		uint8_t flags;

		/**
		 * Returns the interrupt status for this entry.
		 */
		[[nodiscard]] InterruptStatus interrupt_status() const
		{
			uint8_t status =
			  (flags & InterruptStatusMask) >> InterruptStatusShift;
			return static_cast<InterruptStatus>(status);
		}

		/**
		 * Returns the number of argument registers.
		 */
		[[nodiscard]] unsigned argument_register_count() const
		{
			// The low three bits are the number of registers to preserve.
			return flags & 0x7;
		}

		/**
		 * Returns true if this export table entry is a static sealing type.
		 */
		[[nodiscard]] bool is_sealing_type() const
		{
			return (flags & SealingTypeEntry);
		}
	};

#include "../switcher/export-table-assembly.h"
} // namespace loader
