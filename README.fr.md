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
      <p><sub>Version</sub><br><a href="VERSION.fr.md"><strong>0.1.0</strong></a><br><strong>Distribution des sources</strong></p>
    </td>
  </tr>
</table>

<h1 align="center">CyOrbe</h1>

Un ECS (Entity Component System) et gestionnaire de monde C++20 autonome pour les développeurs de moteurs, simulations et outils. CyOrbe fournit un stockage orienté données, des requêtes typées, des hiérarchies, des prefabs et un ordonnanceur parallèle pour la couche monde de Cyngine.

> **0.1.0 · Distribution des sources**
>
> Compilez la bibliothèque depuis les sources. Consultez les [notes de version et limites](VERSION.fr.md) avant de l'intégrer.

## À propos de CyOrbe

Créez des entités, associez des composants C++ ordinaires et traitez les données correspondantes dans des chunks contigus. Regroupez les systèmes en phases ordonnées, déclarez leurs accès aux composants et différez les changements structurels aux points de synchronisation. Une interface C pure permet l'intégration FFI ; l'application consommatrice fournit les bindings de langage.

`CyOrbe::Core` et `CyOrbe::CAbi` utilisent la bibliothèque standard C++ sans bibliothèque d'exécution tierce. La cible optionnelle `CyOrbe::CyKive` ajoute la persistance, le streaming de secteurs, les instantanés différentiels et le rollback avec CyKive.

## Fonctionnalités

- **Entités et stockage** : identifiants générationnels 64 bits, chunks SoA de 16 Kio, colonnes alignées sur 64 octets, tags sans données et gestion du cycle de vie des types C++ non triviaux.
- **Requêtes** : `Read<T>`, `Write<T>`, filtres d'inclusion et d'exclusion, parcours par chunks, parcours parallèle et filtres `Changed<T>` à l'échelle du chunk.
- **Structure du monde** : relations natives, transformations en double précision, prefabs hiérarchiques, surcharges d'instances, observateurs et secteurs en mémoire.
- **Ordonnancement** : six phases ordonnées, conflits d'accès déclarés et application canonique des commandes différées.
- **Persistance optionnelle** : sérialisation binaire `.cykive` et JSON, migrations de schéma enregistrées, correctifs de prefabs, chargement asynchrone de secteurs, instantanés différentiels et historique de rollback.
- **Manuel** : documentation en anglais et en français, générée avec CyDoc **0.2.0** et lisible depuis les fichiers locaux.

---

## Installation

CyOrbe est une bibliothèque à compiler depuis les sources. Utilisez un compilateur C++20, CMake **3.24+** et Ninja pour les presets fournis. Windows x64/MSVC est la configuration exercée localement. Un script de compilation Android ARM64 est fourni ; les autres cibles nécessitent leur propre validation.

1. Clonez le dépôt avec les commandes ci-dessous.
2. Compilez et installez les cibles nécessaires à votre application.
3. Utilisez `find_package(CyOrbe CONFIG REQUIRED)` et liez `CyOrbe::Core`, `CyOrbe::CAbi` ou la cible optionnelle `CyOrbe::CyKive`.

Ouvrez `Documentation/Documentation.html` depuis la copie téléchargée pour consulter le [manuel français](Documentation/Documentation.html#/fr/overview). Conservez le dossier `Documentation/` complet. L'afficheur de sources de GitHub n'exécute pas le lecteur HTML.

## Sources, compilation et bibliothèques nécessaires

```sh
git clone https://github.com/MrMybal/CyOrbe.git
cd CyOrbe
cmake --preset release -DCYORBE_ENABLE_CYKIVE=OFF
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

Sous Windows, lancez CMake dans un terminal développeur Visual Studio. Le script Python peut initialiser l'environnement MSVC lorsque CMake est absent du `PATH` :

```sh
python scripts/build.py --preset release --install --install-prefix build/install
```

Pour activer la persistance, installez d'abord [CyKive](https://github.com/MrMybal/CyKive), puis configurez avec `-DCYORBE_ENABLE_CYKIVE=ON -DCMAKE_PREFIX_PATH=../CyKive/build/install`. CMake ne télécharge aucune dépendance à la configuration. Python sert uniquement aux scripts ; Node.js 22+ et CyDoc 0.2.0 servent uniquement à régénérer le manuel.

```cmake
find_package(CyOrbe CONFIG REQUIRED)
target_link_libraries(MyApp PRIVATE CyOrbe::Core)
```

Fournissez le préfixe d'installation de CyOrbe dans `CMAKE_PREFIX_PATH`. Le manuel détaille les [options de compilation](Documentation/Documentation.html#/fr/build) et l'[intégration dans une application](Documentation/Documentation.html#/fr/integration).

---

## Licence

CyOrbe utilise la [licence MIT](LICENSE). Copyright © 2026 MrMybal CyberAlien.

| Bibliothèque · sources | Licence · texte | Utilisation / périmètre |
| --- | --- | --- |
| [CyKive](https://github.com/MrMybal/CyKive) | [MIT](https://github.com/MrMybal/CyKive/blob/main/LICENSE) | Cible de persistance optionnelle ; inutile pour Core et CAbi. |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT](Documentation/DocData/assets/licenses/CyDoc-LICENSE.txt) | Lecteur de documentation généré et outils de génération, séparés du moteur ECS. |
| [marked](https://github.com/markedjs/marked) | [MIT](Documentation/DocData/assets/licenses/marked-LICENSE.txt) | Compilation du Markdown pendant la génération du manuel. |
| [PrismJS](https://github.com/PrismJS/prism) | [MIT](Documentation/DocData/assets/licenses/PrismJS-LICENSE.txt) | Coloration du code pendant la génération du manuel. |
| [esbuild](https://github.com/evanw/esbuild) | [MIT](Documentation/DocData/assets/licenses/esbuild-LICENSE.txt) | Création des bundles de documentation. |

Ce tableau indexe les composants ; conservez leurs notices complètes lors d'une distribution. Aucun moteur multimédia optionnel n'est inclus dans ce manuel textuel.

## Références et liens

- [Manuel anglais](Documentation/Documentation.html#/en/overview) · [Manuel français](Documentation/Documentation.html#/fr/overview).
- [Exemples](examples/) · [En-têtes publics](include/cyorbe/) · [Notes techniques](docs/).
- [Dépôt](https://github.com/MrMybal/CyOrbe) · [Suivi des problèmes](https://github.com/MrMybal/CyOrbe/issues).
