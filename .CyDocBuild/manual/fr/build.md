---
id: build
title: Compiler et installer
description: Configurez les cibles Core, CAbi et CyKive optionnelle avec CMake.
section: Pour commencer
parent: overview
order: 1
sourceRevision: 3
---

## Prérequis {#requirements}

Utilisez un compilateur C++20 et CMake 3.24 ou ultérieur. Les presets `debug`, `release`, `asan` et `shared` utilisent Ninja et activent les tests, exemples et mesures. Sous Windows, utilisez un terminal développeur Visual Studio donnant accès à MSVC. Python est facultatif pour les scripts. La configuration par défaut ne télécharge aucune dépendance. Le suivi optionnel peut récupérer CyInsightLib.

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
| `CYORBE_TRACE` | `OFF` | Active le [suivi CyInsightLib](doc:tracing) dans CyOrbe uniquement |
| `CYORBE_BUILD_CABI` | `ON` | Compile l'interface C |
| `CYORBE_BUILD_TESTS` | `OFF` | Compile les tests de régression et de contrats |
| `CYORBE_BUILD_EXAMPLES` | `OFF` | Compile les exécutables d'exemple |
| `CYORBE_BUILD_MEASUREMENTS` | `OFF` | Compile l'exécutable de mesures |
| `CYORBE_ENABLE_CYKIVE` | `AUTO` | Détecte CyKive ; `ON` l'exige, `OFF` l'exclut |
| `CYORBE_SANITIZE_ADDRESS` | `OFF` | Instrumentation AddressSanitizer |
| `CYORBE_SANITIZE_UNDEFINED` | `OFF` | UndefinedBehaviorSanitizer avec Clang/GCC |

## Activer la persistance {#cykive}

`CyOrbe::CyKive` exige **CyKive 0.3 ou ultérieur, construit avec son adaptateur CySkalyr** (`CYKIVE_WITH_CYSKALYR=ON` : cible `CyKive::CySkalyr`, en-tête `cykive/reflect/CySkalyrAdapters.h`). Cet en-tête contient les seuls `cykive::TypeSchema` des types CySkalyr (`CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`, version 1) : CyOrbe n'en spécialise jamais lui-même. CMake vérifie la cible et la forme canonique par une compilation d'essai ; sans elles, `-DCYORBE_ENABLE_CYKIVE=ON` s'arrête en donnant la raison et `AUTO` avertit et ne construit que Core et CAbi. `CyOrbe.FormatBytesRegression` compare chaque format à `tests/data/format-v2` (enregistré avec CyKive 0.3.0, mêmes octets sous Windows, Linux et Android).

Installez d'abord CyKive 0.3 ou ultérieur, construit avec `-DCYKIVE_WITH_CYSKALYR=ON`. Avec les dossiers voisins utilisés dans les exemples :

```sh
cmake --preset release -DCYORBE_ENABLE_CYKIVE=ON "-DCMAKE_PREFIX_PATH=<abs>/CySkalyr/build/install;<abs>/CySokl/build/install;../CyKive/build/install"
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

`AUTO` peut faire varier les modules de la cible globale selon les paquets installés. Utilisez explicitement `ON` ou `OFF` pour reproduire la sélection des cibles.

## Scripts et autres cibles {#helpers}

`python scripts/build.py --preset release --install --install-prefix build/install` configure, compile et installe. Il fournit les paquets CySkalyr et CySokl des dépôts voisins (`../CySkalyr`, `../CySokl`) adaptés au preset choisi ; `--cykive-prefix` active la persistance. Sous Windows, le script peut charger l'environnement Visual Studio lorsque CMake est absent du `PATH`. `python scripts/validate.py --cykive-prefix ../CyKive/build/install` compile et teste les presets `debug`, `release`, `asan` et `shared`.

Les paquets installés de CySkalyr et CySokl ne contiennent que la configuration Release. Le runtime Debug de MSVC ne peut pas les lier, et AddressSanitizer veut des bibliothèques instrumentées : pour les presets `debug` et `asan`, `scripts/deps.py` les construit depuis le `HEAD` commité des dépôts voisins (le travail non commité est ignoré), hors de leurs arbres, dans `build/deps/` de ce dépôt (rien n'est écrit dans leurs dépôts). Un processus ne doit utiliser qu'une copie de CySkalyr et de CySokl : ne mélangez jamais une copie statique et une copie partagée.

`python scripts/build_android.py --ndk /path/to/ndk` fournit une compilation Android ARM64 avec le fichier de chaîne d'outils inclus et le niveau d'API 26 par défaut, contre les paquets `install-android-arm64-v8a` de CySkalyr et CySokl (définissez aussi `ANDROID_NDK_HOME` : le fichier de chaîne d'outils la lit). C'est un parcours de compilation croisée ; validez la bibliothèque obtenue dans votre application Android. Windows x64/MSVC est la configuration exercée localement ; la possibilité de générer un projet CMake ne suffit pas à valider une plateforme.
