// SPDX-License-Identifier: MIT
/*
 * mali_hw.c - Bring-up materiel du Mali-G57 (MT8189).
 *
 * Sequence (calque mainline panfrost) :
 *   1. gate mfgcfg BG3D ouvert (clock CLK_MFG_BG3D)
 *   2. GPU_CMD_SOFT_RESET ; attente GPU_IRQ_RESET_COMPLETED
 *   3. lecture GPU_ID -> 0x9093 attendu ; presence coeurs L2/shader
 *   4. masque d'interruptions (fault + reset + power)
 *   5. MMU : AS0 programme avec les tables AArch64 4K (mali_pt.c)
 *   6. jobs : JS0 descripteur en memoire, JS_COMMAND = START
 */

#include <ntddk.h>
#include "mali_dd.h"

static volatile ULONG32 *HW(PMALI_DEVICE_EXTENSION Ctx, ULONG Reg)
{
    return (volatile ULONG32 *)(Ctx->GpuMmio + Reg);
}

static ULONG32 HWRead(PMALI_DEVICE_EXTENSION Ctx, ULONG Reg)
{
    return *HW(Ctx, Reg);
}

static VOID HWWrite(PMALI_DEVICE_EXTENSION Ctx, ULONG Reg, ULONG32 Value)
{
    *HW(Ctx, Reg) = Value;
}

ULONG32 MaliReadGpuId(IN PUCHAR Mmio)
{
    volatile ULONG32 *mmio = (volatile ULONG32 *)Mmio;
    return mmio[GPU_ID / 4];
}

/* --- horloge mfgcfg ------------------------------------------------- */

static BOOLEAN MfgGateOpen(PMALI_DEVICE_EXTENSION Ctx)
{
    volatile ULONG32 *cfg = (volatile ULONG32 *)Ctx->MfgCfg;
    return (cfg[MFGCFG_CG_STA / 4] >> MFGCFG_BG3D_SHIFT) & 1;
}

static VOID MfgGateSet(PMALI_DEVICE_EXTENSION Ctx, BOOLEAN Open)
{
    volatile ULONG32 *cfg = (volatile ULONG32 *)Ctx->MfgCfg;
    cfg[(Open ? MFGCFG_CG_SET : MFGCFG_CG_CLR) / 4] = 1u << MFGCFG_BG3D_SHIFT;
}

NTSTATUS MaliPowerOn(IN PMALI_DEVICE_EXTENSION Ctx)
{
    /* Les domaines MFG2/MFG3 (core0/core1) et MFG1 sont mus par le SPM ;
     * sous UEFI Windows, l'UEFI les laisse typiquement allumes au boot
     * (le GOP ne touche pas le GPU mais l'UEFI ChromeOS oui).
     * TODO(DSDT) : confirmer les registres SPM via tools/dsdt-dump.ps1.
     * On verifie seulement que le gate BG3D est maniable. */
    if (!MfgGateOpen(Ctx))
        MfgGateSet(Ctx, TRUE);
    if (!MfgGateOpen(Ctx))
        return STATUS_DEVICE_POWER_FAILURE;
    return STATUS_SUCCESS;
}

/* --- reset / identification ----------------------------------------- */

NTSTATUS MaliSoftReset(IN PMALI_DEVICE_EXTENSION Ctx)
{
    NTSTATUS st = STATUS_DEVICE_HARDWARE_ERROR;
    ULONG32 id;

    /* clean interrupt status avant reset */
    HWWrite(Ctx, GPU_INT_CLEAR, GPU_IRQ_MASK_ALL);

    HWWrite(Ctx, GPU_CMD, GPU_CMD_SOFT_RESET);

    for (ULONG spin = 0; spin < 1000000; spin++) {
        if (HWRead(Ctx, GPU_INT_STAT) & GPU_IRQ_RESET_COMPLETED) {
            HWWrite(Ctx, GPU_INT_CLEAR, GPU_IRQ_RESET_COMPLETED);
            st = STATUS_SUCCESS;
            break;
        }
    }
    if (!NT_SUCCESS(st))
        return st;

    id = HWRead(Ctx, GPU_ID);
    /* Convention kbase/panfrost : le produit (0x9093 pour Mali-G57) est dans
     * les bits [31:16] de GPU_ID ; revision dans [7:0]. Si le firmware
     * expose deja le produit seul (16 bits bas), on l'accepte aussi. */
    {
        ULONG32 product = (id >> 16) & 0xffff;
        if (product == 0)
            product = id & 0xffff;
        Ctx->GpuId = product;
        Ctx->Revision = id & 0xff;
    }

    if (Ctx->GpuId != MALI_EXPECTED_GPU_ID) {
        /* pas fatal : on note, mais on refuse le rendu */
        Ctx->Features &= ~MALI_FEATURE_RENDER;
    } else {
        Ctx->Features |= MALI_FEATURE_RENDER;
    }

    /* presence des coeurs */
    {
        ULONG32 sh = HWRead(Ctx, GPU_SHADER_PRESENT_LO);
        ULONG32 l2 = HWRead(Ctx, GPU_L2_PRESENT_LO);
        Ctx->ShaderCores = 0;
        while (sh) { Ctx->ShaderCores += (sh & 1); sh >>= 1; }
        UNREFERENCED_PARAMETER(l2);
    }
    Ctx->JobSlots = HWRead(Ctx, GPU_JS_PRESENT) ? HWRead(Ctx, GPU_JS_PRESENT) : 1;

    return STATUS_SUCCESS;
}

NTSTATUS MaliEnableIrq(IN PMALI_DEVICE_EXTENSION Ctx)
{
    HWWrite(Ctx, GPU_INT_CLEAR, GPU_IRQ_MASK_ALL);
    HWWrite(Ctx, GPU_INT_MASK, GPU_IRQ_MASK_ALL);
    /* MMU : toutes les fautes AS */
    *(volatile ULONG32 *)(Ctx->GpuMmio + MMU_INT_MASK) = MMU_INT_EMPTY_ALL;
    *(volatile ULONG32 *)(Ctx->GpuMmio + MMU_INT_CLEAR) = MMU_INT_EMPTY_ALL;
    return STATUS_SUCCESS;
}

/* --- job manager ------------------------------------------------------ */

VOID MaliSubmitJob(IN PMALI_DEVICE_EXTENSION Ctx,
                   IN PHYSICAL_ADDRESS JobDescPhys,
                   IN ULONG Config)
{
    volatile ULONG32 *mmio = (volatile ULONG32 *)Ctx->GpuMmio;
    ULONG slot = 0;                     /* JS0 : fragment/tiler unifie */

    mmio[JS_CONFIG(slot) / 4] = Config
        | JS_CONFIG_START_MMU
        | JS_CONFIG_END_FLUSH_CLEAN
        | JS_CONFIG_THREAD_PRI(2);
    mmio[JS_HEAD_NEXT_LO(slot) / 4] = (ULONG32)(JobDescPhys.QuadPart & 0xffffffff);
    mmio[JS_HEAD_NEXT_HI(slot) / 4] = (ULONG32)(JobDescPhys.QuadPart >> 32);
    mmio[JS_COMMAND(slot) / 4] = JS_CMD_START;
}

ULONG32 MaliJobSlotStatus(IN PMALI_DEVICE_EXTENSION Ctx, IN ULONG Slot)
{
    return *HW(Ctx, JS_STATUS(Slot));
}

VOID MaliCacheFlush(IN PMALI_DEVICE_EXTENSION Ctx, IN ULONG FlushId)
{
    HWWrite(Ctx, GPU_LATEST_FLUSH_ID, FlushId);
    HWWrite(Ctx, GPU_CMD, GPU_CMD_CLEAN_INV_CACHES);
}

/* --- interruptions ----------------------------------------------------- */

BOOLEAN MaliIrqHandler(IN PMALI_DEVICE_EXTENSION Ctx)
{
    ULONG32 stat = HWRead(Ctx, GPU_INT_STAT);

    if (!stat)
        return FALSE;

    /* Accuse reception immediat : le DPC recolte ensuite */
    if (stat & (GPU_IRQ_FAULT | GPU_IRQ_MULTIPLE_FAULT)) {
        /* fault GPU : relecture en DPC (GPU_FAULT_STATUS/ADDRESS) */
        HWWrite(Ctx, GPU_INT_CLEAR, GPU_IRQ_MASK_ERROR);
    }
    if (stat & GPU_IRQ_CLEAN_CACHES_DONE)
        HWWrite(Ctx, GPU_INT_CLEAR, GPU_IRQ_CLEAN_CACHES_DONE);

    return TRUE;
}

VOID MaliDpcHandler(IN PMALI_DEVICE_EXTENSION Ctx)
{
    /* fautes MMU : journalisation + desactivation du AS fautif */
    volatile ULONG32 *mmio = (volatile ULONG32 *)Ctx->GpuMmio;
    ULONG32 mmuStat = mmio[MMU_INT_STAT / 4];

    if (mmuStat) {
        ULONG32 faultStatus = mmio[AS_FAULTSTATUS(0) / 4];
        ULONG32 faLo = mmio[AS_FAULTADDRESS_LO(0) / 4];
        ULONG32 faHi = mmio[AS_FAULTADDRESS_HI(0) / 4];
        UNREFERENCED_PARAMETER(faultStatus);
        UNREFERENCED_PARAMETER(faLo);
        UNREFERENCED_PARAMETER(faHi);
        mmio[MMU_INT_CLEAR / 4] = mmuStat;
        /* recuperation : remappe en UPDATE (les allocations sont statiques,
         * un fault = bug logiciel) */
        mmio[AS_COMMAND(0) / 4] = AS_CMD_UPDATE;
    }

    /* completion de job : JS_STATUS doit passer a STOPPED */
    if (MaliJobSlotStatus(Ctx, 0) == 0 /* STOPPED */) {
        InterlockedIncrement64(&Ctx->LastCompletedFence);
    }
}

VOID MaliStopDeviceHw(IN PMALI_DEVICE_EXTENSION Ctx)
{
    /* arret propre : soft stop du JS0, gate BG3D ferme */
    HWWrite(Ctx, JS_COMMAND(0), JS_CMD_SOFT_STOP);
    HWWrite(Ctx, GPU_INT_MASK, 0);
    *(volatile ULONG32 *)(Ctx->GpuMmio + MMU_INT_MASK) = 0;
    MfgGateSet(Ctx, FALSE);
}
