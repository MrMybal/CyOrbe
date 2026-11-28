# CyOrbe 0.1.0

[English](VERSION.md) · [README](README.fr.md)

## Distribution

La version `0.1.0` est celle des sources, déclarée par CMake et par l'API publique de version. Le projet ne déclare pas de stade de maturité. Compilez avec C++20 et CMake 3.24+ ; les presets fournis utilisent Ninja. Le lecteur de documentation utilise CyDoc **0.2.0**, indépendamment de la version de CyOrbe.

## Fonctionnalités incluses

- Entités générationnelles, archétypes, chunks SoA alignés, requêtes typées et détection des changements.
- Relations, hiérarchies de transformations en double précision, prefabs, surcharges d'instances et observateurs.
- Ordonnancement parallèle avec déclaration des accès aux composants et ordre déterministe des commandes.
- ABI destinée au C99/C11 pour les bindings FFI fournis par les applications.
- Persistance CyKive optionnelle, migrations de schéma, correctifs de prefabs, streaming de secteurs, réplication et rollback.
- Manuel HTML hors ligne en anglais et en français, accompagné des deux README.

## Limites et problèmes connus

- La configuration exercée localement est Windows x64 avec MSVC. Android ARM64 dispose d'un script de compilation ; la compatibilité à l'exécution nécessite une validation distincte sur la cible.
- La persistance nécessite un paquet CyKive installé et compatible. Core et CAbi n'en dépendent pas.
- `Changed<T>` sélectionne des chunks entiers plutôt que les seules entités modifiées.
- Les changements structurels peuvent invalider les adresses de composants ; différez-les pendant les parcours parallèles. Le déterminisme dépend de déclarations d'accès correctes, de clés de commande canoniques et de systèmes applicatifs déterministes. Il ne garantit pas l'identité des calculs flottants entre plateformes.
- La réplication fournit le codage et l'application des instantanés ; l'hôte gère le transport, la livraison des paquets et les états de référence.
- Les performances dépendent du matériel, de la charge et de la compilation. Les temps d'exemple ne garantissent pas une latence.

Ces notes ne contiennent pas de liste distincte de bugs confirmés. Signalez les problèmes reproductibles dans le [suivi des problèmes](https://github.com/MrMybal/CyOrbe/issues).
