---
id: licenses
title: Licence et composants
description: Comprenez la licence de la bibliothèque et le périmètre des dépendances optionnelles.
section: Référence
order: 51
sourceRevision: 3
---

## CyOrbe {#cyorbe}

CyOrbe est distribué sous licence MIT. Copyright © 2026 MrMybal CyberAlien. Le fichier `LICENSE` du dépôt contient les conditions complètes. Conservez les mentions de copyright et d'autorisation lorsque vous redistribuez le logiciel concerné.

Core et CAbi lient deux bibliothèques Cyngine, CySkalyr et CySokl (MIT, même auteur), et n'intègrent pas de bibliothèque d'exécution tierce. La bibliothèque standard C++ et l'environnement d'exécution de la plateforme restent soumis aux conditions de distribution de leur chaîne d'outils.

## Composants optionnels {#components}

| Composant | Licence | Périmètre |
| --- | --- | --- |
| CySkalyr 0.12.1 | MIT | Maths (vecteurs, quaternions, transformations, secteurs), nécessaire à Core et CAbi |
| CySokl 0.4.0 | MIT | Bibliothèque socle utilisée par CySkalyr, nécessaire à Core et CAbi |
| CyKive | MIT | Cible optionnelle de persistance, streaming, réplication et rollback |
| CyInsightLib 0.1.1 | MIT | Runtime partagé de suivi optionnel ; activé uniquement avec `CYORBE_TRACE=ON` |
| CyDoc 0.2.0 | MIT | Lecteur de cette documentation et outils de génération |
| marked | MIT | Compilation du Markdown à la génération |
| PrismJS | MIT | Coloration du code à la génération |
| esbuild | MIT | Création des bundles de documentation |

Le manuel n'inclut aucun lecteur optionnel d'image, vidéo, GIF, mesh, galerie ou graphe. Il n'inclut donc pas Three.js. Node.js et les outils de génération documentaire ne sont pas nécessaires à l'exécution de l'ECS.

## Notices complètes {#notices}

Le manuel distribue les copies des licences de CyOrbe, CySkalyr, CySokl, CyKive, CyInsightLib, CyDoc, marked, PrismJS et esbuild sous `DocData/assets/licenses/`. Conservez les notices des composants supplémentaires de votre application ; ce tableau ne remplace pas leurs conditions complètes.
