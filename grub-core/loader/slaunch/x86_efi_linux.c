/*
 *  GRUB  --  GRand Unified Bootloader
 *  Copyright (C) 2024, Oracle and/or its affiliates.
 *
 *  GRUB is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  GRUB is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with GRUB.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <grub/charset.h>
#include <grub/command.h>
#include <grub/err.h>
#include <grub/linux.h>
#include <grub/loader.h>
#include <grub/mm.h>
#include <grub/types.h>
#include <grub/slr_table.h>
#include <grub/slaunch.h>
#include <grub/efi/efi.h>
#include <grub/efi/memory.h>
#include <grub/x86_64/efi/memory.h>
#include <grub/i386/msr.h>
#include <grub/i386/mmio.h>
#include <grub/i386/memory.h>
#include <grub/i386/linux.h>
#include <grub/i386/txt.h>

GRUB_MOD_LICENSE ("GPLv3+");

#define GRUB_EFI_SLAUNCH_TPM_EVT_LOG_SIZE	0x8000
#define GRUB_EFI_MLE_AP_WAKE_BLOCK_SIZE		0x14000
#define OFFSET_OF(x, y) ((grub_size_t)((grub_uint8_t *)(&(y)->x) - (grub_uint8_t *)(y)))

static struct linux_kernel_params boot_params = {0};

static void *
sl_efi_txt_setup_slmem (struct grub_slaunch_params *slparams,
                        grub_efi_physical_address_t max_addr,
                        grub_uint32_t *slmem_size_out)
{
  grub_uint8_t *slmem;
  grub_uint32_t slmem_size =
     GRUB_EFI_PAGE_SIZE + GRUB_EFI_SLAUNCH_TPM_EVT_LOG_SIZE + GRUB_EFI_MLE_AP_WAKE_BLOCK_SIZE;

  slmem = grub_efi_allocate_pages_real (max_addr,
                                        GRUB_EFI_BYTES_TO_PAGES(slmem_size),
                                        GRUB_EFI_ALLOCATE_MAX_ADDRESS,
                                        GRUB_EFI_LOADER_DATA);
  if (!slmem)
    return NULL;

  grub_memset (slmem, 0, slmem_size);

  slparams->slr_table_base = (grub_uint64_t)slmem;
  slparams->slr_table_size = GRUB_EFI_PAGE_SIZE;
  slparams->slr_table_mem = slmem;

  slparams->tpm_evt_log_base = (grub_uint64_t)(slmem + GRUB_EFI_PAGE_SIZE);
  slparams->tpm_evt_log_size = GRUB_EFI_SLAUNCH_TPM_EVT_LOG_SIZE;

  slparams->ap_wake_block = (grub_uint32_t)(grub_uint64_t)(slmem + GRUB_EFI_PAGE_SIZE + GRUB_EFI_SLAUNCH_TPM_EVT_LOG_SIZE);
  slparams->ap_wake_block_size = GRUB_EFI_MLE_AP_WAKE_BLOCK_SIZE;

  *slmem_size_out = slmem_size;
  return slmem;
}

grub_err_t
grub_sl_efi_txt_setup (struct grub_slaunch_params *slparams,
                       grub_efi_loaded_image_t *loaded_image)
{
  grub_uint64_t image_base = (grub_uint64_t)loaded_image->image_base;
  grub_err_t err;
  void *slmem = NULL;
  grub_uint32_t slmem_size = 0;

  slparams->boot_type = GRUB_SL_BOOT_TYPE_EFI;
  slparams->platform_type = grub_slaunch_platform_type ();

  /*
   * Dummy empty boot params structure for now. EFI stub will create a boot params
   * and populate it. The SL code in EFI stub will update the boot params structure
   * in the OSMLE data and SLRT.
   */
  slparams->boot_params = &boot_params;
  slparams->boot_params_base = (grub_uint64_t)&boot_params;

  /* Allocate a block of memory for Secure Launch entities */
  slmem = sl_efi_txt_setup_slmem (slparams, image_base, &slmem_size);
  if (!slmem)
    {
      err = GRUB_ERR_OUT_OF_MEMORY;
      goto fail;
    }

  /* Final stage for secure launch, setup TXT and install the SLR table */
  err = grub_txt_boot_prepare (slparams);
  if (err != GRUB_ERR_NONE)
    goto fail;

  err = grub_efi_install_slr_table (slparams);
  if (err != GRUB_ERR_NONE)
    goto fail;

  return GRUB_ERR_NONE;

fail:

  if (slmem && slmem_size)
    grub_efi_free_pages ((grub_addr_t)slmem, slmem_size);

  return err;
}
