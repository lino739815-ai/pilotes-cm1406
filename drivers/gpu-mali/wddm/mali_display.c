// SPDX-License-Identifier: MIT
/*
 * mali_display.c - Scanout du framebuffer via le pipeline display du MT8189.
 *
 * Chemin interne (DTS quigon/tarkin + patch mainline-mt8189-display) :
 *   OVL0 (0x14002000) -> RDMA0 (0x14006000) -> crossbar COMP_OUT_CB4
 *   -> DVO0 (0x14017000) -> eDP TX (0x11b70000) -> dalle eDP.
 *
 * Routing mmsys (0x14000000) du chemin principal, valeurs exactes du patch
 * mainline-mt8189-display (mt8189-mmsys.h) :
 *   0xe24 OVL0_BGCLR_MOUT_EN  <- BIT(0)   (blendout)
 *   0xc10 OVL0_OUT0_MOUT_EN   <- BIT(1)   (OVL0 -> RDMA0), mask 0x7
 *   0xe04 RDMA0_SEL_IN        <- 1        (from OVL0_OUT0_MOUT)
 *   0xe00 RDMA0_RSZ0_SOUT_SEL <- 0        (RSZ0 -> OVL_PQ_OUT_CROSSBAR1)
 *   0xc78 OVL_PQ_OUT_CROSSBAR1_MOUT_EN <- BIT(4) (-> COMP_OUT_CROSSBAR4)
 *   0xd80 COMP_OUT_CROSSBAR4_MOUT_EN   <- BIT(1) (-> DVO0), mask 0x3f
 *
 * Mutex (0x14001000) : SOF reg 0x2C = MT8189_MUTEX_SOF_DVO (5) | EOF (5<<7) ;
 * MOD0 reg 0x30 bits : OVL0=0, RDMA0=4, DVO0=21.
 *
 * IMPORTANT : le DMA display est en mode PHYSIQUE (pas d'IOMMU sur le chemin
 * display du quigon mainline ; les buffers viennent de CMA). L'adresse du
 * framebuffer doit donc etre physique contigue (segment local du KMD).
 */

#include <ntddk.h>
#include "mali_dd.h"

/* --- registres OVL (mt8189-disp-ovl = donnees mt8183/mt8173 4L) -------- */
#define OVL_EN                  0x000c
#define OVL_RST                 0x0014
#define OVL_INTEN               0x0004
#define OVL_INTSTA              0x0008
#define OVL_ROI_SIZE            0x0020
#define OVL_DATAPATH_CON        0x0024
#define OVL_ROI_BGCLR           0x0028
#define OVL_SRC_CON             0x002c
#define OVL_CON(n)              (0x0030 + 0x20 * (n))
#define OVL_SRC_SIZE(n)         (0x0038 + 0x20 * (n))
#define OVL_OFFSET(n)           (0x003c + 0x20 * (n))
#define OVL_PITCH(n)            (0x0044 + 0x20 * (n))
#define OVL_RDMA_CTRL(n)        (0x00c0 + 0x20 * (n))
#define OVL_ADDR(n)             (0x0f40 + 0x20 * (n))   /* DISP_REG_OVL_ADDR_MT8173 */

/* OVL_CON : format couleur (fmt_rgb565_is_0 = true, comme mt8183) */
#define OVL_CON_CLRFMT_MAN      (1u << 4)
#define OVL_CON_RGB888          (1u << 8)   /* mt8183 : RGBC888 = 5? -> voir mtk_disp_ovl ovl_fmt_convert */
#define OVL_CON_BYTE_SWAP       (1u << 12)
#define OVL_CON_LAYER_EN        (1u << 0)

/* --- registres RDMA (mt8189-disp-rdma = fifo 1920, formats mt8173) ----- */
#define RDMA_INT_ENABLE         0x0000
#define RDMA_INT_STATUS         0x0004
#define RDMA_GLOBAL_CON         0x0010
#define RDMA_SIZE_CON_0         0x0014
#define RDMA_SIZE_CON_1         0x0018
#define RDMA_TARGET_LINE        0x001c
#define RDMA_MEM_CON            0x0024
#define RDMA_MEM_SRC_PITCH      0x002c
#define RDMA_MEM_GMC0           0x0030
#define RDMA_FIFO_CON           0x0040
#define RDMA_MEM_START_ADDR     0x0f00

#define RDMA_ENGINE_EN          (1u << 0)
#define RDMA_MODE_MEMORY        (1u << 1)
#define RDMA_FRAME_END_INT      (1u << 2)
#define RDMA_FIFO_UNDERFLOW_EN  (1u << 31)
#define MEM_MODE_INPUT_FORMAT_ARGB8888   (0x003u << 4)
#define MEM_MODE_INPUT_FORMAT_RGBA8888   (0x002u << 4)
#define RDMA_FIFO_SIZE(r)       (1920)                       /* mt8189_rdma_driver_data */
#define RDMA_FIFO_PSEUDO_SIZE(bytes)      (((bytes) / 16) << 16)
#define RDMA_OUT_VALID_TH(bytes)          ((bytes) / 16)
#define RDMA_MEM_GMC_DEFAULT    0x40402020u

/* --- mutex -------------------------------------------------------------- */
#define MUTEX_SOF_REG           0x2c
#define MUTEX_MOD0_REG          0x30
#define MUTEX_MOD1_REG          0x34
#define MUTEX_EN_REG            0x20
#define MUTEX_INT_EN            0x0c

#define MT8189_MUTEX_SOF_DVO    5
#define MT8189_MUTEX_EOF_DVO    (MT8189_MUTEX_SOF_DVO << 7)
#define MT8189_MUTEX_MOD_OVL0   0
#define MT8189_MUTEX_MOD_RDMA0  4
#define MT8189_MUTEX_MOD_DVO0   21

/* --- mmsys routing (valeurs du patch mainline) --------------------------- */
#define MMSYS_OVL0_BGCLR_MOUT_EN        0xe24
#define MMSYS_OVL_TO_BLENDOUT           (1u << 0)
#define MMSYS_OVL0_OUT0_MOUT_EN         0xc10
#define MMSYS_MOUT_OVL0_TO_RDMA0        (1u << 1)
#define MMSYS_OVL0_OUT0_MOUT_MASK       0x7
#define MMSYS_RDMA0_SEL_IN              0xe04
#define MMSYS_RDMA0_FROM_OVL0_OUT0      1
#define MMSYS_RDMA0_RSZ0_SOUT_SEL       0xe00
#define MMSYS_SOUT_RDMA0_TO_PQCB1       0
#define MMSYS_PQ_CB1_MOUT_EN            0xc78
#define MMSYS_PQ_CB1_TO_COMP_CB4        (1u << 4)
#define MMSYS_COMP_CB4_MOUT_EN          0xd80
#define MMSYS_COMP_CB4_TO_DVO0          (1u << 1)
#define MMSYS_COMP_CB4_MOUT_MASK        0x3f

/* helpers */
static VOID Wr(PUCHAR Base, ULONG Reg, ULONG32 Val) { *(volatile ULONG32 *)(Base + Reg) = Val; }
static ULONG32 Rd(PUCHAR Base, ULONG Reg) { return *(volatile ULONG32 *)(Base + Reg); }

static VOID MmsysSet(PMALI_DEVICE_EXTENSION Ctx, ULONG Reg, ULONG32 Mask, ULONG32 Val)
{
    ULONG32 cur = Rd(Ctx->Mmsys, Reg);
    cur = (cur & ~Mask) | (Val & Mask);
    Wr(Ctx->Mmsys, Reg, cur);
}

/* --- programmation complete du chemin ----------------------------------- */

NTSTATUS MaliDisplayRoute(IN PMALI_DEVICE_EXTENSION Ctx)
{
    /* crossbars mmsys : OVL0 -> RDMA0 -> PQ_CB1 -> COMP_CB4 -> DVO0 */
    MmsysSet(Ctx, MMSYS_OVL0_BGCLR_MOUT_EN,      MMSYS_OVL_TO_BLENDOUT,  MMSYS_OVL_TO_BLENDOUT);
    MmsysSet(Ctx, MMSYS_OVL0_OUT0_MOUT_EN,       MMSYS_OVL0_OUT0_MOUT_MASK, MMSYS_MOUT_OVL0_TO_RDMA0);
    MmsysSet(Ctx, MMSYS_RDMA0_SEL_IN,            0x3, MMSYS_RDMA0_FROM_OVL0_OUT0);
    MmsysSet(Ctx, MMSYS_RDMA0_RSZ0_SOUT_SEL,     0x1, MMSYS_SOUT_RDMA0_TO_PQCB1);
    MmsysSet(Ctx, MMSYS_PQ_CB1_MOUT_EN,          MMSYS_COMP_CB4_MOUT_MASK, MMSYS_PQ_CB1_TO_COMP_CB4);
    MmsysSet(Ctx, MMSYS_COMP_CB4_MOUT_EN,        MMSYS_COMP_CB4_MOUT_MASK, MMSYS_COMP_CB4_TO_DVO0);
    return STATUS_SUCCESS;
}

NTSTATUS MaliDisplaySetScanout(IN PMALI_DEVICE_EXTENSION Ctx,
                               IN UINT64 PhysAddr, IN ULONG Width,
                               IN ULONG Height, IN ULONG Pitch)
{
    volatile ULONG32 *ovl = (volatile ULONG32 *)Ctx->Ovl0;
    volatile ULONG32 *rdma = (volatile ULONG32 *)Ctx->Rdma0;
    volatile ULONG32 *mtx = (volatile ULONG32 *)Ctx->Mutex;

    if (PhysAddr & 0xfff)
        return STATUS_INVALID_PARAMETER;    /* OVL exige l'alignement page */

    /* 1. mutex : route la chaine OVL0/RDMA0/DVO0 + SOF sur DVO */
    mtx[MUTEX_MOD0_REG / 4] =
        (1u << MT8189_MUTEX_MOD_OVL0) |
        (1u << MT8189_MUTEX_MOD_RDMA0) |
        (1u << MT8189_MUTEX_MOD_DVO0);
    mtx[MUTEX_SOF_REG / 4] = MT8189_MUTEX_SOF_DVO | MT8189_MUTEX_EOF_DVO;

    /* 2. OVL0 : ROI plein ecran, fond noir, layer0 = framebuffer */
    Wr(Ctx->Ovl0, OVL_RST, 1);
    Wr(Ctx->Ovl0, OVL_RST, 0);
    Wr(Ctx->Ovl0, OVL_INTSTA, 0);
    Wr(Ctx->Ovl0, OVL_ROI_SIZE, ((Height - 1) << 16) | (Width - 1));
    Wr(Ctx->Ovl0, OVL_ROI_BGCLR, 0xff000000);   /* noir opaque */
    Wr(Ctx->Ovl0, OVL_SRC_CON, 1u);             /* layer 0 actif */
    /* CON layer0 : format ARGB8888, no swap, enable */
    Wr(Ctx->Ovl0, OVL_CON(0), OVL_CON_CLRFMT_MAN | 0x5 | OVL_CON_LAYER_EN);
    Wr(Ctx->Ovl0, OVL_SRC_SIZE(0), ((Height - 1) << 16) | (Width - 1));
    Wr(Ctx->Ovl0, OVL_OFFSET(0), 0);
    Wr(Ctx->Ovl0, OVL_PITCH(0), Pitch / 2);     /* OVL pitch = pixels */
    Wr(Ctx->Ovl0, OVL_ADDR(0), (ULONG32)(PhysAddr & 0xffffffff));
    /* OVL 4L : MSB de l'adresse (ADDR_MSB reg 0x0460+... ; mt8183+ : L_ADDR_MSB) */
    Wr(Ctx->Ovl0, OVL_ADDR(0) - 0x0f40 + 0x0460, (ULONG32)(PhysAddr >> 32));
    Wr(Ctx->Ovl0, OVL_RDMA_CTRL(0), 0x2010);    /* cache releve, RDMA interne on */
    Wr(Ctx->Ovl0, OVL_EN, 1);

    /* 3. RDMA0 : passthrough depuis OVL0 (SEL_IN=1 deja pose), FIFO ok */
    Wr(Ctx->Rdma0, RDMA_INT_ENABLE, RDMA_FRAME_END_INT);
    Wr(Ctx->Rdma0, RDMA_INT_STATUS, 0xffffffff);
    Wr(Ctx->Rdma0, RDMA_SIZE_CON_0, ((Height - 1) << 16) | (Width - 1));
    Wr(Ctx->Rdma0, RDMA_FIFO_CON,
       RDMA_FIFO_UNDERFLOW_EN |
       RDMA_FIFO_PSEUDO_SIZE(RDMA_FIFO_SIZE(0) * 2) |
       RDMA_OUT_VALID_TH(RDMA_FIFO_SIZE(0) / 2));
    Wr(Ctx->Rdma0, RDMA_GLOBAL_CON, RDMA_ENGINE_EN | RDMA_MODE_MEMORY);

    UNREFERENCED_PARAMETER(rdma);
    UNREFERENCED_PARAMETER(ovl);

    Ctx->PrimaryPhys = PhysAddr;
    Ctx->PrimaryWidth = Width;
    Ctx->PrimaryHeight = Height;
    Ctx->PrimaryPitch = Pitch;
    return STATUS_SUCCESS;
}

NTSTATUS MaliDisplayEnable(IN PMALI_DEVICE_EXTENSION Ctx, IN BOOLEAN Enable)
{
    volatile ULONG32 *mtx = (volatile ULONG32 *)Ctx->Mutex;

    if (Enable) {
        Wr(Ctx->Dvo0, 0x000 /* DVO_EN */, 1 | (1u << 4));  /* EN | FORCE_ON */
        mtx[MUTEX_EN_REG / 4] = 1;
    } else {
        mtx[MUTEX_EN_REG / 4] = 0;
        Wr(Ctx->Dvo0, 0x000 /* DVO_EN */, (1u << 8));      /* LINK_OFF */
    }
    Ctx->SourceVisible = Enable;
    return STATUS_SUCCESS;
}

VOID MaliDisplayClearFifo(IN PMALI_DEVICE_EXTENSION Ctx)
{
    Wr(Ctx->Rdma0, RDMA_INT_STATUS, 0xffffffff);
}

NTSTATUS MaliDisplayBringUp(IN PMALI_DEVICE_EXTENSION Ctx)
{
    NTSTATUS st = MaliDisplayRoute(Ctx);
    if (!NT_SUCCESS(st))
        return st;
    /* Ne PAS toucher eDP TX ni le DVO au premier plan : l'UEFI (GOP) a deja
     * enlace le lien eDP et programme TVDPLL2. On alimente uniquement
     * OVL0/RDMA0 et le mutex ; le DVO reste en l'etat. */
    Ctx->DisplayPathReady = TRUE;
    return STATUS_SUCCESS;
}
