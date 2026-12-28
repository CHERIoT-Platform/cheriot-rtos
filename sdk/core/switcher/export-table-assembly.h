// Copyright Microsoft and CHERIoT Contributors.
// SPDX-License-Identifier: MIT

#pragma once
#include <assembly-helpers.h>

EXPORT_ASSEMBLY_OFFSET(ExportEntry, functionStart, 0)
EXPORT_ASSEMBLY_OFFSET(ExportEntry, minimumStackSize, 2)
EXPORT_ASSEMBLY_OFFSET(ExportEntry, flags, 3)
EXPORT_ASSEMBLY_OFFSET(ExportTableHeader, pcc, 0)
EXPORT_ASSEMBLY_OFFSET(ExportTableHeader, cgp, 8)
EXPORT_ASSEMBLY_OFFSET(ExportTableHeader, errorHandler, 16)
EXPORT_ASSEMBLY_OFFSET(ExportTableHeader, errorHandlerStackless, 18)

EXPORT_ASSEMBLY_EXPRESSION(ExportEntryInterruptStatusSwitcherMask,
                           ExportEntry::InterruptStatusSwitcherMask,
                           0x10)
