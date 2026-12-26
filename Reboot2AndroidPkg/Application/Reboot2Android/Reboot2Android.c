/** @file
  Android Boot State manipulation tool

  Copyright (c) 2024 rodriguezst (https://github.com/rodriguezst)

  SPDX-License-Identifier: MIT
**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

#define MAGIC_ADDRESS  0x17FE00000ULL
#define MAGIC_VALUE    0xC0DEADDEDULL

/**
  The user Entry Point for the application.

  @param[in] ImageHandle    The firmware allocated handle for the EFI image.
  @param[in] SystemTable    A pointer to the EFI System Table.

  @retval EFI_SUCCESS       The entry point executed successfully.
  @retval other             Some error occurred.
**/
EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS            Status;
  EFI_PHYSICAL_ADDRESS  ExpectedPage;
  EFI_PHYSICAL_ADDRESS  TargetPage;
  volatile UINT64       *MagicPtr;
  UINT64                ReadBack;

  // Ensure the target physical address fits within the architecture's pointer width
  if ((EFI_PHYSICAL_ADDRESS)(UINTN)MAGIC_ADDRESS != MAGIC_ADDRESS) {
    Print (
      L"Reboot2Android: Target address 0x%lx is not addressable on this architecture.\n",
      (UINT64)MAGIC_ADDRESS
      );
    return EFI_UNSUPPORTED;
  }

  // Claim the target page before writing so firmware cannot allocate or clobber it
  ExpectedPage = MAGIC_ADDRESS & ~(EFI_PHYSICAL_ADDRESS)(EFI_PAGE_SIZE - 1);
  TargetPage   = ExpectedPage;
  Status       = gBS->AllocatePages (
                        AllocateAddress,
                        EfiLoaderData,
                        1,
                        &TargetPage
                        );
  if (EFI_ERROR (Status)) {
    Print (
      L"Reboot2Android: Failed to claim page at 0x%lx: %r\n",
      ExpectedPage,
      Status
      );
    return Status;
  }

  if (TargetPage != ExpectedPage) {
    Print (
      L"Reboot2Android: Unexpected page address returned (got 0x%lx, expected 0x%lx).\n",
      TargetPage,
      ExpectedPage
      );
    gBS->FreePages (TargetPage, 1);
    return EFI_DEVICE_ERROR;
  }

  // Write the magic keyword at the target address
  MagicPtr  = (volatile UINT64 *)(UINTN)MAGIC_ADDRESS;
  *MagicPtr = MAGIC_VALUE;

  // Ensure the store is ordered before cache maintenance
  MemoryFence ();

  // Write back and invalidate the data cache line so the magic value reaches main memory
  WriteBackInvalidateDataCacheRange (
    (VOID *)(UINTN)MAGIC_ADDRESS,
    sizeof (UINT64)
    );

  // Read back from memory (now invalidated from cache) to verify the write landed
  ReadBack = *MagicPtr;
  if (ReadBack != MAGIC_VALUE) {
    Print (
      L"Reboot2Android: Verification failed at 0x%lx (read 0x%lx, expected 0x%lx).\n",
      (UINT64)MAGIC_ADDRESS,
      ReadBack,
      (UINT64)MAGIC_VALUE
      );
    gBS->FreePages (TargetPage, 1);
    return EFI_DEVICE_ERROR;
  }

  // Perform a warm reset immediately after the verified flush
  gRT->ResetSystem (
         EfiResetWarm,
         EFI_SUCCESS,
         0,
         NULL
         );

  // ResetSystem should not return; scrub the magic value and release the page
  *MagicPtr = 0;
  MemoryFence ();
  WriteBackInvalidateDataCacheRange (
    (VOID *)(UINTN)MAGIC_ADDRESS,
    sizeof (UINT64)
    );
  gBS->FreePages (TargetPage, 1);

  return EFI_DEVICE_ERROR;
}
