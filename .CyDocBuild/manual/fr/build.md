---
id: build
title: Compiler et installer
description: Configurez les cibles Core, CAbi et CyKive optionnelle avec CMake.
section: Pour commencer
parent: overview
order: 1
sourceRevision: 1
---

## Prérequis {#requirements}

Utilisez un compilateur C++20 et CMake 3.24 ou ultérieur. Les presets `debug`, `release` et `asan` utilisent Ninja et activent les tests, exemples et mesures. Sous Windows, utilisez un terminal développeur Visual Studio donnant accès à MSVC. Python est facultatif pour les scripts. La configuration CMake ne télécharge aucune dépendance.

## Compiler la bibliothèque autonome {#standalone}

Depuis la racine du dépôt :

```sh
cmake --preset release -DCYORBE_ENABLE_CYKIVE=OFF
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

Le préfixe installé contient les en-têtes publics, bibliothèques et paquet CMake sous `lib/cmake/CyOrbe`. Le manuel inclus est installé sous `share/doc/CyOrbe/Documentation`. Consultez l'[intégration](doc:integration). La configuration CMake par défaut, hors presets, désactive les tests, mesures et exemples.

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

Installez d'abord un paquet CyKive compatible. Avec les dossiers voisins utilisés dans les exemples :

```sh
cmake --preset release -DCYORBE_ENABLE_CYKIVE=ON -DCMAKE_PREFIX_PATH=../CyKive/build/install
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

`AUTO` peut faire varier les modules de la cible globale selon les paquets installés. Utilisez explicitement `ON` ou `OFF` pour reproduire la sélection des cibles.

## Scripts et autres cibles {#helpers}

`python scripts/build.py --preset release --install --install-prefix build/install` configure, compile et installe. `--cykive-prefix` active la persistance. Sous Windows, le script peut charger l'environnement Visual Studio lorsque CMake est absent du `PATH`.

`python scripts/build_android.py --ndk /path/to/ndk` fournit une compilation Android ARM64 avec le fichier de chaîne d'outils inclus et le niveau d'API 26 par défaut. C'est un parcours de compilation croisée ; validez la bibliothèque obtenue dans votre application Android. Windows x64/MSVC est la configuration exercée localement ; la possibilité de générer un projet CMake ne suffit pas à valider une plateforme.
