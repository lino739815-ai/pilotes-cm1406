# 13. Vidéo et SCP

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| Décodage logiciel (inbox) | **Oui** | Sans accélération, Windows décode la vidéo sur le CPU. Lent, mais tout fonctionne. |
| `Media Foundation` + pilote MFT matériel | Cadre, pilote à écrire | Il faudrait un MFT (Media Foundation Transform) matériel s'appuyant sur le décodeur MediaTek. |
| SCP (coprocesseur cadencé) | Non | C'est le *System Control Processor* MediaTek : il exécute le firmware de gestion d'énergie et, sur ChromeOS, sert de relais pour certaines tâches. Aucun équivalent Windows. |

## 2. Le matériel, tel que nos sources le décrivent

| Élément | Base | Source |
|---|---|---|
| Décodeur vidéo (`video-decoder`) | `0x16000000` | P2 (`scripts/`) — **chiffre à vérifier** : il vient d'un script, pas d'un dtsi |
| `scpsys` (contrôle de domaines d'alimentation) | `0x1c001000` (+ sous-nœud `spm`) | **à vérifier** : absent du fichier U1 épinglé (AUDIT.md A-03) |
| `vcodec`, `jpeg`, `mfg` (nœuds cités par le dtsi u-boot) | adresses **à vérifier** : présentes dans `mt8189.dtsi` de plateforme, absentes du fichier U1 | — |
| Interruptions (vidéo, SCP) | **à vérifier** | — |
| Firmware du SCP | binaire séparé, **non disponible** dans nos sources | — |

## 3. Registres

Aucun registre du décodeur n'est documenté dans nos sources. LM
`drivers/media/platform/mediatek/vcodec/` contient la carte (fichiers
`mtk_vcodec_dec_*`, `mtk_vdec_hw_*`), en GPL. Les noms de registres y sont
nombreux (>1000 définitions), mais aucune adresse de base : elles sont dans le
dtsi de plateforme.

## 4. Dépendances

IOMMU (bloc 12) — le décodeur est un maître DMA et **ne fonctionne pas** sans
traduction d'adresses ; horloges (bloc 3) ; `scpsys` pour alimenter le domaine.

## 5. Verdict

**Pas de code.** Trois raisons cumulatives :

1. pas d'adresse de base ni d'IRQ dans nos sources ;
2. dépendance forte à l'IOMMU (bloc 12), lui-même sans pilote ;
3. le SCP exige un firmware signé que nous n'avons pas et que nous ne pouvons
   pas modifier (contrainte du projet : aucune modification de firmware).

Le décodage logiciel Windows suffit pour un premier portage ; l'accélération
vidéo est un objectif de confort, pas de démarrage.
