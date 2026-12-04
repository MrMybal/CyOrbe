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

CyOrbe a besoin de deux bibliothèques Cyngine, à installer d'abord : **CySokl 0.3.1** (socle) et **CySkalyr 0.12.0** (maths). Installez chacune avec son propre `python scripts/build.py --install-prefix build/install` (ajoutez `--shared --install-prefix build/install-shared` pour la variante partagée). Ne compilez jamais le code qui utilise CyOrbe avec `-ffast-math`, `/fp:fast` ou `-march=native`.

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
| `CYORBE_CYNGINE_STRICT` | `OFF` | Options de compilation de Cyngine (Clang seulement) : avertissements en erreurs, aucune contraction, `/MD` |
| `CYORBE_CYNGINE_TIER` | vide | Un palier de Cyngine : `Debug`, `Development`, `Test`, `Shipping` (implique `CYORBE_CYNGINE_STRICT`) |

## Activer la persistance {#cykive}

`CyOrbe::CyKive` exige **CyKive 0.5.0 ou ultérieur, construit avec son adaptateur CySkalyr** (`CYKIVE_WITH_CYSKALYR=ON` : cible `CyKive::CySkalyr`, en-tête `cykive/reflect/CySkalyrAdapters.h`). Cet en-tête contient les seuls `cykive::TypeSchema` des types CySkalyr (`CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`, version 1) : CyOrbe n'en spécialise jamais lui-même. CMake vérifie la cible et la forme canonique par une compilation d'essai ; sans elles, `-DCYORBE_ENABLE_CYKIVE=ON` s'arrête en donnant la raison et `AUTO` avertit et ne construit que Core et CAbi. `CyOrbe.FormatBytesRegression` compare chaque format à `tests/data/format-v2` (enregistré avec CyKive 0.3.0, mêmes octets sous Windows, Linux et Android).

Installez d'abord CyKive 0.5.0 ou ultérieur, construit avec `-DCYKIVE_WITH_CYSKALYR=ON`. Avec les dossiers voisins utilisés dans les exemples :

```sh
cmake --preset release -DCYORBE_ENABLE_CYKIVE=ON "-DCMAKE_PREFIX_PATH=<abs>/CySkalyr/build/install;<abs>/CySokl/build/install;../CyKive/build/install"
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

`AUTO` peut faire varier les modules de la cible globale selon les paquets installés. Utilisez explicitement `ON` ou `OFF` pour reproduire la sélection des cibles.

## Scripts et autres cibles {#helpers}

`python scripts/build.py --preset release --install --install-prefix build/install` configure, compile et installe, avec la persistance. Sous Windows, le script peut charger l'environnement Visual Studio lorsque CMake est absent du `PATH`. `python scripts/validate.py` compile et teste les presets `debug`, `release`, `asan` et `shared`, et affiche la révision de chaque dépendance contre laquelle il a validé.

Les deux scripts compilent contre le **dernier commit** des dépôts voisins `../CySokl`, `../CySkalyr` et `../CyKive` (ou `CYSOKL_SOURCE_DIR`, `CYSKALYR_SOURCE_DIR`, `CYKIVE_SOURCE_DIR`) : `scripts/deps.py` exporte le `HEAD` commité de chacun (le travail non commité est ignoré) et construit les trois bibliothèques pour le preset (runtime Debug, AddressSanitizer, CySokl et CySkalyr partagées), hors de leurs arbres, dans `build/deps/` de ce dépôt ; rien n'est écrit dans leurs dépôts. Un preset n'est reconstruit que si l'un des trois commits change. `--cykive-prefix` utilise une autre installation de CyKive.

`python scripts/validate_cyngine.py` compile et teste CyOrbe comme Cyngine le compile : le Clang 23.1.7, le CMake et le Ninja du moteur, son fichier de chaîne d'outils et ses quatre paliers (`--wsl` les passe aussi sous Linux, dans WSL ; `--cyinsight-source` suivi d'un checkout de CyInsightLib v0.1.1 active le [suivi](doc:tracing) en Debug, Development et Test, comme le moteur). Le moteur doit avoir été préparé sur la machine. `docs/BuildManifest.md` dit ce qu'un système de construction autre que CMake doit savoir. Un processus ne doit utiliser qu'une copie de CySkalyr et de CySokl : ne mélangez jamais une copie statique et une copie partagée.

`python scripts/build_android.py --ndk /path/to/ndk` fournit une compilation Android ARM64 avec le fichier de chaîne d'outils inclus et le niveau d'API 26 par défaut, contre les paquets `install-android-arm64-v8a` de CySkalyr et CySokl (définissez aussi `ANDROID_NDK_HOME` : le fichier de chaîne d'outils la lit). C'est un parcours de compilation croisée ; validez la bibliothèque obtenue dans votre application Android. Windows x64/MSVC est la configuration exercée localement ; la possibilité de générer un projet CMake ne suffit pas à valider une plateforme.
