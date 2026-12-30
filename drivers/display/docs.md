# Bloc display — diagnostique du chemin DDP/eDP MT8189

`display.sys` (KMDF) : **outil de terrain**, pas le pilote de scanout.
Le scanout réel vit dans le miniport (`drivers/gpu-mali/wddm/mali_display.c`)
car WDDM exige un adaptateur unique.

## Fichiers

| Fichier | Contenu |
|---|---|
| `kmdf/display.c` | KMDF : mapping mmsys/mutex/OVL0/RDMA0/DVO0, IOCTL de lecture d'état |
| `kmdf/display.h` | `GUID_DEVINTERFACE_CM1406_DISPLAY`, struct `DISPLAY_HW_INFO`, IOCTL 0x810 |
| `kmdf/disp_hw.h` | Fenêtres MMIO + IRQ réelles du chemin display |
| `kmdf/display.inf` | Paquet, HID `ACPI\VEN_MTK&DEV_DDP0` (placeholder, à confirmer DSDT) |

## Usage

Ouvrir `\\DosDevices\\Cm1406Display`, envoyer `IOCTL_CM1406_DISPLAY_QUERY`
et lire : `Ovl0En` (0x14002000+0x000c), `Rdma0En` (0x14006000+0x0010),
`MutexSof` (attendu 0x285 = 5 | 5<<7), `MutexMod0` (bits 0, 4, 21),
`Ovl0Out0Mout` (0x14000000+0xc10, attendu BIT(1)), `CompCb4Mout`
(+0xd80, attendu BIT(1)), `Dvo0En`.

Ces valeurs permettent de vérifier en 1 IOCTL si le chemin firmware/mmsys
est dans l'état attendu avant de chercher un problème d'affichage.
