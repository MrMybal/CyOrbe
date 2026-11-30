---
id: build
title: Compiler et installer
description: Configurez les cibles Core, CAbi et CyKive optionnelle avec CMake.
section: Pour commencer
parent: overview
order: 1
sourceRevision: 2
---

## Prérequis {#requirements}

Utilisez un compilateur C++20 et CMake 3.24 ou ultérieur. Les presets `debug`, `release`, `asan` et `shared` utilisent Ninja et activent les tests, exemples et mesures. Sous Windows, utilisez un terminal développeur Visual Studio donnant accès à MSVC. Python est facultatif pour les scripts. La configuration CMake ne télécharge aucune dépendance.

CyOrbe a besoin de deux bibliothèques Cyngine, à installer d'abord : **CySokl 0.2** (socle) et **CySkalyr 0.6** (maths). Installez chacune avec son propre `python scripts/build.py --install-prefix build/install` (ajoutez `--shared --install-prefix build/install-shared` pour la variante partagée). Ne compilez jamais le code qui utilise CyOrbe avec `-ffast-math`, `/fp:fast` ou `-march=native`.

## Compiler la bibliothèque {#standalone}

Depuis la racine du dépôt :

```sh
cmake --preset release -DCYORBE_ENABLE_CYKIVE=OFF "-DCMAKE_PREFIX_PATH=<abs>/CySkalyr/build/install;<abs>/CySokl/build/install"
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

Remplacez `<abs>` par le chemin absolu du dossier qui contient les dépôts CySkalyr et CySokl. Le préfixe installé contient les en-têtes publics, bibliothèques et paquet CMake sous `lib/cmake/CyOrbe` ; ce paquet retrouve CySkalyr (et CySokl) par `find_dependency`. Le manuel inclus est installé sous `share/doc/CyOrbe/Documentation`. Consultez l'[intégration](doc:integration). La configuration CMake par défaut, hors presets, désactive les tests, mesures et exemples.

## Options {#options}

| Paramètre | Défaut | Effet |
| --- | --- | --- |
| `CYORBE_BUILD_CABI` | `ON` | Compile l'interface C |
| `CYORBE_BUILD_TESTS` | `OFF` | Compile les tests de régression et de contrats |
| `CYORBE_BUILD_EXAMPLES` | `OFF` | Compile les exécutables d'exemple |
| `CYORBE_BUILD_MEASUREMENTS` | `OFF` | Compile l'exécutable de mesures |
| `CYORBE_ENABLE_CYKIVE` | `AUTO` | Détecte CyKive ; `ON` l'exige, `OFF` l'exclut |
| `CYORBE_SANITIZE_ADDRESS` | `OFF` | Instrumentation AddressSanitizer |
| `CYORBE_SANITIZE_UNDEFINED` | `OFF` | UndefinedBehaviorSanitizer avec Clang/GCC |

## Activer la persistance {#cykive}

**`CyOrbe::CyKive` est gelé** jusqu'à ce que CyKive fournisse son adaptateur CySkalyr : les `cykive::TypeSchema` de `cyskalyr::DVec3` (`"CySkalyr.DVec3"` : 1 x, 2 y, 3 z), `cyskalyr::DQuat` (`"CySkalyr.DQuat"` : 1 x, 2 y, 3 z, 4 w, `w` = 1,0 par défaut) et `cyskalyr::SectorCoord` (`"CySkalyr.SectorCoord"` : 1 x, 2 y, 3 z), tous en version 1, communs à toutes les bibliothèques Cyngine. Ses sources restent dans le dépôt sans être compilées. CMake lève le gel tout seul dès que le CyKive installé exporte la cible `CyKive::CySkalyr` (CyKive construit avec `CYKIVE_WITH_CYSKALYR`, en-tête `cykive/reflect/CySkalyrAdapters.h`) et qu'une compilation d'essai confirme la forme canonique ; `CyOrbe.FormatBytesRegression` compare alors chaque format aux octets enregistrés avant le gel (`tests/data/format-v2`). D'ici là, `-DCYORBE_ENABLE_CYKIVE=ON` s'arrête avec cette explication, et `AUTO` ne construit que Core et CAbi.

Une fois l'adaptateur disponible, installez d'abord un paquet CyKive compatible. Avec les dossiers voisins utilisés dans les exemples :

```sh
cmake --preset release -DCYORBE_ENABLE_CYKIVE=ON "-DCMAKE_PREFIX_PATH=<abs>/CySkalyr/build/install;<abs>/CySokl/build/install;../CyKive/build/install"
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

`AUTO` peut faire varier les modules de la cible globale selon les paquets installés. Utilisez explicitement `ON` ou `OFF` pour reproduire la sélection des cibles.

## Scripts et autres cibles {#helpers}

`python scripts/build.py --preset release --install --install-prefix build/install` configure, compile et installe. Il fournit les paquets CySkalyr et CySokl des dépôts voisins (`../CySkalyr`, `../CySokl`) adaptés au preset choisi ; `--cykive-prefix` active la persistance (gelée pour l'instant, voir [plus haut](doc:build#cykive)). Sous Windows, le script peut charger l'environnement Visual Studio lorsque CMake est absent du `PATH`. `python scripts/validate.py` compile et teste les presets `debug`, `release`, `asan` et `shared`.

Les paquets installés de CySkalyr et CySokl ne contiennent que la configuration Release. Le runtime Debug de MSVC ne peut pas les lier, et AddressSanitizer veut des bibliothèques instrumentées : pour les presets `debug` et `asan`, `scripts/deps.py` les construit depuis le `HEAD` commité des dépôts voisins (le travail non commité est ignoré), hors de leurs arbres, dans `build/deps/` de ce dépôt (rien n'est écrit dans leurs dépôts). Un processus ne doit utiliser qu'une copie de CySkalyr et de CySokl : ne mélangez jamais une copie statique et une copie partagée.

`python scripts/build_android.py --ndk /path/to/ndk` fournit une compilation Android ARM64 avec le fichier de chaîne d'outils inclus et le niveau d'API 26 par défaut, contre les paquets `install-android-arm64-v8a` de CySkalyr et CySokl (définissez aussi `ANDROID_NDK_HOME` : le fichier de chaîne d'outils la lit). C'est un parcours de compilation croisée ; validez la bibliothèque obtenue dans votre application Android. Windows x64/MSVC est la configuration exercée localement ; la possibilité de générer un projet CMake ne suffit pas à valider une plateforme.
