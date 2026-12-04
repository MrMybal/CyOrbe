<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="Documentation/Documentation.html#/fr/overview">Manuel</a><br>
      <a href="https://github.com/MrMybal/CyOrbe">Dépôt</a><br><br>
      <sub>README</sub><br>
      <a href="README.md">English</a> · <a href="README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle"><strong>CyOrbe</strong></td>
    <td width="300" align="right" valign="top">
      <p><sub>Licence de la bibliothèque</sub><br><a href="LICENSE"><strong>MIT</strong></a></p>
      <p><sub>Version</sub><br><a href="VERSION.fr.md"><strong>0.3.2</strong></a><br><strong>Distribution des sources</strong></p>
    </td>
  </tr>
</table>

<h1 align="center">CyOrbe</h1>

Un ECS (Entity Component System) et gestionnaire de monde C++20 pour les développeurs de moteurs, simulations et outils. CyOrbe fournit un stockage orienté données, des requêtes typées, des hiérarchies, des prefabs et un ordonnanceur parallèle pour la couche monde de Cyngine, au-dessus de CySkalyr, la bibliothèque de maths commune de Cyngine.

> **0.3.2 · Distribution des sources**
>
> Compilez la bibliothèque depuis les sources. Consultez les [notes de version et limites](VERSION.fr.md) avant de l'intégrer.

## À propos de CyOrbe

Créez des entités, associez des composants C++ ordinaires et traitez les données correspondantes dans des chunks contigus. Regroupez les systèmes en phases ordonnées, déclarez leurs accès aux composants et différez les changements structurels aux points de synchronisation. Une interface C pure permet l'intégration FFI ; l'application consommatrice fournit les bindings de langage.

`CyOrbe::Core` et `CyOrbe::CAbi` dépendent de deux bibliothèques Cyngine : **CySkalyr 0.12.0** (maths : vecteurs, quaternions, transformations, secteurs) et **CySokl 0.3.1** (socle), et de rien d'autre hors de la bibliothèque standard C++. La cible optionnelle `CyOrbe::CyKive` ajoute la persistance, le streaming de secteurs, les instantanés différentiels et le rollback avec CyKive.

Les conventions sont celles de toutes les bibliothèques Cyngine : **+X avant, +Y droite, +Z haut, main gauche, 1 unité = 1 cm**. Les transformations de monde sont des `cyskalyr::DTransform` (f64), et chaque résultat donne les mêmes bits sur toutes les machines.

## Fonctionnalités

- **Entités et stockage** : identifiants générationnels 64 bits, chunks SoA de 16 Kio, colonnes alignées sur 64 octets, tags sans données et gestion du cycle de vie des types C++ non triviaux.
- **Requêtes** : `Read<T>`, `Write<T>`, filtres d'inclusion et d'exclusion, parcours par chunks, parcours parallèle et filtres `Changed<T>` à l'échelle du chunk.
- **Structure du monde** : relations natives, transformations en f64 (`cyskalyr::DTransform`), prefabs hiérarchiques, surcharges d'instances, observateurs et secteurs en mémoire (`cyskalyr::SectorCoord`, cubes de 655,36 m par défaut).
- **Ordonnancement** : six phases ordonnées, conflits d'accès déclarés et application canonique des commandes différées.
- **Persistance optionnelle** : sérialisation binaire `.cykive` et JSON (format en version 2), migrations de schéma enregistrées, correctifs de prefabs, chargement asynchrone de secteurs, instantanés différentiels et historique de rollback. Les données de CyOrbe 0.1 sont refusées avec un message clair. Exige CyKive 0.5.0 ou ultérieur avec son adaptateur CySkalyr.
- **Manuel** : documentation en anglais et en français, générée avec CyDoc **0.2.0** et lisible depuis les fichiers locaux.

---

## Installation

CyOrbe est une bibliothèque à compiler depuis les sources. Utilisez un compilateur C++20, CMake **3.24+** et Ninja pour les presets fournis. Windows x64/MSVC est la configuration exercée localement. Un script de compilation Android ARM64 est fourni ; les autres cibles nécessitent leur propre validation.

1. Installez CySokl 0.3.1 et CySkalyr 0.12.0 (chacun avec son propre `scripts/build.py --install-prefix build/install`).
2. Clonez ce dépôt avec les commandes ci-dessous, puis compilez et installez les cibles nécessaires à votre application.
3. Utilisez `find_package(CyOrbe 0.3 CONFIG REQUIRED)` et liez `CyOrbe::Core`, `CyOrbe::CAbi` ou la cible optionnelle `CyOrbe::CyKive`. Le paquet trouve lui-même CySkalyr (et, par lui, CySokl).

Ouvrez `Documentation/Documentation.html` depuis la copie téléchargée pour consulter le [manuel français](Documentation/Documentation.html#/fr/overview). Conservez le dossier `Documentation/` complet. L'afficheur de sources de GitHub n'exécute pas le lecteur HTML.

## Sources, compilation et bibliothèques nécessaires

```sh
git clone https://github.com/MrMybal/CyOrbe.git
cd CyOrbe
cmake --preset release -DCYORBE_ENABLE_CYKIVE=OFF \
      "-DCMAKE_PREFIX_PATH=<abs>/CySkalyr/build/install;<abs>/CySokl/build/install"
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

Sous Windows, lancez CMake dans un terminal développeur Visual Studio. Les scripts Python initialisent l'environnement MSVC lorsque CMake est absent du `PATH`, et choisissent pour chaque preset les paquets CySkalyr et CySokl des dépôts voisins (`../CySkalyr`, `../CySokl`) :

```sh
python scripts/build.py --preset release --install --install-prefix build/install
python scripts/validate.py   # debug, release, asan, shared, contre les derniers CySokl, CySkalyr, CyKive
```

Le preset `shared` lie CySkalyr et CySokl en bibliothèques partagées. Les paquets installés de CySkalyr et CySokl ne contiennent que la configuration Release : pour les presets `debug` et `asan`, `scripts/deps.py` les construit à partir de leur `HEAD` commité (exporté par `git archive`, le travail non commité est ignoré), hors de leurs arbres, dans `build/deps/` (rien n'est écrit dans leurs dépôts). Un processus ne doit utiliser qu'une seule copie de CySkalyr et de CySokl : ne mélangez jamais une copie statique et une copie partagée.

Pour activer la persistance, installez [CyKive](https://github.com/MrMybal/CyKive) 0.5.0 ou ultérieur avec `-DCYKIVE_WITH_CYSKALYR=ON`, puis configurez avec `-DCYORBE_ENABLE_CYKIVE=ON` en ajoutant `../CyKive/build/install` à `CMAKE_PREFIX_PATH`. `CyOrbe::CyKive` exige **CyKive 0.5.0 ou ultérieur, construit avec son adaptateur CySkalyr** (`CYKIVE_WITH_CYSKALYR=ON` : cible `CyKive::CySkalyr`, en-tête `cykive/reflect/CySkalyrAdapters.h`). Cet en-tête contient les seuls `cykive::TypeSchema` des types CySkalyr (`CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`, version 1) : CyOrbe n'en spécialise jamais lui-même. CMake vérifie la cible et la forme canonique par une compilation d'essai ; sans elles, `-DCYORBE_ENABLE_CYKIVE=ON` s'arrête en donnant la raison et `AUTO` avertit et ne construit que Core et CAbi. `CyOrbe.FormatBytesRegression` compare chaque format à `tests/data/format-v2` (enregistré avec CyKive 0.3.0, mêmes octets sous Windows, Linux et Android). La configuration CMake par défaut ne télécharge aucune dépendance ; le suivi optionnel peut récupérer CyInsightLib. Python sert uniquement aux scripts ; Node.js 22+ et CyDoc 0.2.0 servent uniquement à régénérer le manuel.

```cmake
find_package(CyOrbe 0.3 CONFIG REQUIRED)   # trouve CySkalyr 0.12.0 et CySokl 0.3.1
target_link_libraries(MyApp PRIVATE CyOrbe::Core)
```

Fournissez les préfixes d'installation de CyOrbe, CySkalyr et CySokl dans `CMAKE_PREFIX_PATH`. Ne compilez pas le code qui utilise CyOrbe avec `-ffast-math`, `/fp:fast` ou `-march=native` : `CySkalyr::CySkalyr` transmet `-ffp-contract=off` à GCC et Clang pour que les résultats restent identiques sur toutes les machines. Le manuel détaille les [options de compilation](Documentation/Documentation.html#/fr/build) et l'[intégration dans une application](Documentation/Documentation.html#/fr/integration).

## Suivi CyInsightLib optionnel

`python scripts/build.py --preset trace` instrumente uniquement CyOrbe. L’application possède la session et partage un seul runtime CyInsightLib entre ses modules. Lancez `build/trace/CyOrbeExampleTrace` (Windows : `build\trace\CyOrbeExampleTrace.exe`) pour écrire une capture. La compilation par défaut avec `CYORBE_TRACE=OFF` ne dépend ni du SDK ni du runtime. Consultez le [guide du suivi](Documentation/Documentation.html#/fr/tracing).

---

## Licence

CyOrbe utilise la [licence MIT](LICENSE). Copyright © 2026 MrMybal CyberAlien.

| Bibliothèque · sources | Licence · texte | Utilisation / périmètre |
| --- | --- | --- |
| CySkalyr 0.12.0 | MIT | Maths (vecteurs, quaternions, transformations, secteurs) ; nécessaire à Core et CAbi. |
| CySokl 0.3.1 | MIT | Bibliothèque socle utilisée par CySkalyr ; nécessaire à Core et CAbi. |
| [CyKive](https://github.com/MrMybal/CyKive) | [MIT](https://github.com/MrMybal/CyKive/blob/main/LICENSE) | Cible de persistance optionnelle ; inutile pour Core et CAbi. |
| [CyInsightLib 0.1.1](https://github.com/MrMybal/CyInsightLib) | [MIT](Documentation/DocData/assets/licenses/CyInsightLib-LICENSE.txt) | Runtime partagé de suivi optionnel ; uniquement avec `CYORBE_TRACE=ON`. |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT](Documentation/DocData/assets/licenses/CyDoc-LICENSE.txt) | Lecteur de documentation généré et outils de génération, séparés du moteur ECS. |
| [marked](https://github.com/markedjs/marked) | [MIT](Documentation/DocData/assets/licenses/marked-LICENSE.txt) | Compilation du Markdown pendant la génération du manuel. |
| [PrismJS](https://github.com/PrismJS/prism) | [MIT](Documentation/DocData/assets/licenses/PrismJS-LICENSE.txt) | Coloration du code pendant la génération du manuel. |
| [esbuild](https://github.com/evanw/esbuild) | [MIT](Documentation/DocData/assets/licenses/esbuild-LICENSE.txt) | Création des bundles de documentation. |

Ce tableau indexe les composants ; conservez leurs notices complètes lors d'une distribution. Aucun moteur multimédia optionnel n'est inclus dans ce manuel textuel.

## Références et liens

- [Manuel anglais](Documentation/Documentation.html#/en/overview) · [Manuel français](Documentation/Documentation.html#/fr/overview).
- [Exemples](examples/) · [En-têtes publics](include/cyorbe/) · [Notes techniques](docs/).
- [Dépôt](https://github.com/MrMybal/CyOrbe) · [Suivi des problèmes](https://github.com/MrMybal/CyOrbe/issues).
