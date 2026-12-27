# 14. GPU Mali-G57

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| `BasicDisplay.sys` / `BasicRender.sys` (inbox) | **Oui, secours** | Affichage minimal en logiciel : pas d'accélération 2D/3D, pas de décodage. C'est ce qu'on aura au mieux au début. |
| Pilote Windows pour Mali-G57 | **Non, à notre connaissance** | Arm ne publie pas de pilote WDDM pour ses GPU Mali. Les pilotes Mali (kbase) sont pour Linux/Android. **À vérifier** auprès d'Arm/ASUS. |
| Panthor / Panfrost (Linux) | Oui, pour Linux | LM `drivers/gpu/drm/panthor/` pilote les Mali de 10e génération (dont G57) sous Linux. Cela ne sert qu'à comprendre le matériel : ce n'est pas transposable à WDDM. |

## 2. Le matériel, tel que nos sources le décrivent

| Élément | Valeur | Source |
|---|---|---|
| GPU | Mali-G57 (architecture Valhall, 10e génération) | P2 (nom du GPU), LM `panthor` |
| Base du GPU (`mfg`) | **à vérifier** : le nœud existe dans `mt8189.dtsi` de plateforme, absent du fichier U1 | — |
| Domaine d'alimentation | via `scpsys@1c001000` (bloc 13) | **à vérifier** : `scpsys` n'est pas dans le fichier U1 épinglé (AUDIT.md A-03) |
| Tensions | `buck_vgpu11` (400 000 – 1 193 750 µV) et `buck_vgpu12` côté PMIC | LM `mt6359-regulator.c` |
| Fréquences OPP | **à vérifier** | — |
| Zones thermiques | `gpu0`, `gpu1` font partie des 18 zones du CM1406 | P1 |

## 3. Registres

Non documentés dans nos sources. LM `panthor` contient la carte des registres du
GPU (fichiers `panthor_hw.c`, `panthor_gpu.c`), en GPL : lecture seule. Un pilote
WDDM n'utiliserait de toute façon pas ces registres directement, mais passerait
par un compilateur de shaders et un moteur de commandes — c'est un projet de
plusieurs années-homme.

## 4. Dépendances

IOMMU (bloc 12), alimentation (bloc 5), `scpsys` (bloc 13), écran (bloc 8).

## 5. Verdict

**Pas de code, et il n'y en aura pas.** Écrire un pilote WDDM pour un GPU dont
le modèle de programmation n'est pas documenté publiquement est hors de portée.
Le plan réaliste :

1. affichage logiciel via `BasicDisplay` (bloc 8) ;
2. décodage vidéo logiciel (bloc 13) ;
3. accélération : aucune, sauf si Arm ou MediaTek publiait une documentation de
   programmation du Mali-G57 (elle n'existe pas à ce jour, **à vérifier**).
