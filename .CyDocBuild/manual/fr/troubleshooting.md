---
id: troubleshooting
title: Dépannage
description: Diagnostiquez les paquets manquants, résultats de requête inattendus et états incohérents.
section: Référence
order: 50
sourceRevision: 2
---

## CMake ne trouve pas CyOrbe ou CyKive {#packages}

Faites pointer `CMAKE_PREFIX_PATH` vers un préfixe d'installation, pas vers les sources ni un fichier de bibliothèque. Vérifiez la présence de `lib/cmake/CyOrbe/CyOrbeConfig.cmake`. Ajoutez aussi les préfixes de CySkalyr et CySokl (et celui de CyKive pour une installation avec persistance) dans une liste entre guillemets séparée par des points-virgules. Un message qui cite `CySkalyr` ou `CySokl` signale un préfixe absent ou trop ancien (CySkalyr 0.12.0 et CySokl 0.3.1 sont nécessaires). Si la persistance est inutile, configurez CyOrbe avec `CYORBE_ENABLE_CYKIVE=OFF` et installez cette compilation.

Le résultat attendu est la résolution des cibles exportées par `find_package` et une édition de liens réussie sans énumérer manuellement leurs bibliothèques d'implémentation.

## Le compilateur ou Ninja est introuvable {#toolchain}

Utilisez un terminal développeur Visual Studio sous Windows. Vérifiez que CMake, Ninja et le compilateur y sont accessibles. Le script Python peut charger l'environnement MSVC lorsque CMake est absent du `PATH`. Utilisez un compilateur C++20 ; les presets fournis nécessitent Ninja.

## Les requêtes de changement renvoient trop d'entités {#changed}

`Changed<T>` travaille à l'échelle du chunk. L'écriture d'une entité marque sa colonne dans ce chunk, et la requête peut visiter les autres entités du même chunk. Conservez le tick du consommateur, avancez-le avant les écritures suivantes et utilisez `.sinceTick(savedTick)`. Vérifiez que les parcours en lecture seule utilisent `Read<T>` ou un accès constant plutôt que `getMut<T>`.

## Un pointeur de composant ou un identifiant ne fonctionne plus {#lifetime}

Vérifiez `isAlive(entity)` et le résultat non nul de `get<T>`. L'ajout ou le retrait de composants, la destruction d'entités et le compactage des lignes peuvent invalider les adresses. Récupérez de nouveau le pointeur après un changement structurel ; différez ces changements lorsque des lecteurs parallèles sont actifs.

## L'état varie avec le nombre de workers {#state}

Vérifiez les déclarations d'accès, les captures partagées des rappels, les entrées déterministes et les clés de commande. Les clés logiques `(systemOrderId, chunkIndex, rowIndex, sequenceIndex)` ne doivent pas dépendre de l'ordre d'achèvement des workers. Évitez les réductions dépendant du temps et les effets externes. Comparez des états équivalents au même tick ; une empreinte du monde ne couvre pas à elle seule les systèmes externes.

## Les données chargées ou mises à jour réseau sont incomplètes {#data}

Vérifiez l'enregistrement des codecs et schémas de tous les composants et tags nécessaires, la présence des migrations et le contrôle de chaque `Status` ou `Expected`. Gardez des contextes de remappage cohérents pour les secteurs liés. Pour la réplication, coordonnez la livraison des paquets avec l'état de référence qui avance côté émetteur ; supposer qu'un delta non livré a été appliqué ne le répare pas.

## Signaler un problème reproductible {#report}

Utilisez le [suivi des problèmes](https://github.com/MrMybal/CyOrbe/issues). Précisez la version, la plateforme, le compilateur, les options CMake pertinentes et un exemple minimal avec des données fictives. Décrivez le comportement attendu, le résultat obtenu et le message d'erreur exact.
