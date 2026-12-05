# Aethra — menu homebrew Nintendo Switch

## Objectif

Utilitaire homebrew (.nro) pour Switch pucée, conçu de zéro, avec une UX moderne et simple pour centraliser les opérations courantes de gestion de la console. Né d'une frustration envers les menus homebrew existants : leur interface graphique est réussie, mais la navigation est complexe et les fonctions sont enfouies dans les menus. Aethra est une alternative complémentaire, pas un remplaçant.

**Priorité absolue : l'UX.** Fonctions courantes en 2 manipulations maximum, navigation cohérente manette + tactile, pas de sous-menus inutiles.

## Fonctionnalités envisagées (par ordre de roadmap)

1. Socle graphique SDL2 + design system (tuiles, thème clair/sombre, animations)
2. Navigation (manette + tactile), raccourcis personnalisables
3. Accueil + informations système (stockage, batterie, firmware, environnement)
4. Redémarrage vers Hekate UMS (Erista et Mariko)
5. FTP
6. MTP (fonction essentielle, mais la plus risquée : intégrer `libhaze` plutôt que réécrire le protocole ; vérifier les licences des projets existants avant de reprendre du code)
7. Gestion des jeux (titres installés, mises à jour, versions requises)
8. Explorateur de fichiers microSD
9. Gestion des sauvegardes (export, import, restauration)

## Stack

- C17, SDL2 + SDL2_ttf + SDL2_image (pas de SDL2_gfx : arrondis, ombres et dégradés via textures pré-rendues et 9-slice)
- libnx, devkitPro (devkitA64), CMake
- GitHub Actions pour générer les .nro
- Cible Switch + simulateur PC (les fonctions Switch sont simulées sur desktop)

## Architecture (volontairement légère au départ)

```
src/
├── app/
├── features/        (un dossier par fonctionnalité, vides au début)
├── ui/              (components, layouts, rendering, navigation, theme)
├── platform/        (switch/ et desktop/ : init, entrées, chemins, système)
├── shared/
└── main.c
```

Séparations obligatoires dès le début : `platform/` (Switch ou desktop) et `ui/`. Pas de couches d'abstraction (ports/interfaces) par fonctionnalité avant d'avoir un deuxième backend réel. Gestion mémoire explicite, KISS/YAGNI.

## Environnement (déjà installé, Windows + MSYS2)

- **Shell MSYS** : build Switch. devkitPro installé dans `/opt/devkitpro`, `DEVKITPRO` et le `PATH` (devkitA64/bin, tools/bin) configurés dans `~/.bashrc`. Paquets installés : `switch-dev`, `switch-sdl2`, `switch-sdl2_ttf`, `switch-sdl2_image`, `make`, `cmake`, `git`, `zip`. Le build d'un exemple (.nro) a été validé et testé sur la console.
- **Shell UCRT64** : build du simulateur PC. Paquets installés : gcc, cmake, ninja, pkgconf, SDL2, SDL2_ttf, SDL2_image.
- Ne pas mélanger les deux shells (mauvaise toolchain sinon). Builds dans des dossiers séparés : `build-switch/` et `build-pc/`.
- Projet sur un autre disque que MSYS2 : accessible via `/d/...` dans les deux shells. Pas d'espaces ni d'accents dans le chemin.

## Points d'attention

- Côté PC, MSYS2 fournit `sdl2-compat` (API SDL2 par-dessus SDL3), alors que la Switch utilise le vrai SDL2 2.28.5. Rendu et événements peuvent légèrement différer : n'utiliser que l'API SDL2 classique, et valider sur la console.
- Quand lancé depuis un menu homebrew en mode applet, la mémoire disponible est limitée : garder l'application légère.

## Première étape (à faire)

Créer le squelette : `CMakeLists.txt` unique qui détecte Switch/PC, `src/main.c` avec fenêtre SDL2 et boucle principale, couche `platform/` minimale (desktop + Switch), et une page d'accueil avec une grille de tuiles arrondies (textures pré-rendues), focus animé à la manette et au tactile, thème clair/sombre. Vérifier que le même code compile et tourne sur PC (shell UCRT64) et sur Switch (shell MSYS, `.nro`).

## Préférences de travail

Proposer les changements en discussion avant de modifier des fichiers existants. Être franc quand une idée est mauvaise plutôt que complaisant.
