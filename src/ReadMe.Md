Ce fichier sert à parler des différents fichiers sources du code.

---

Le fichier ```data.json``` permet de voir à quoi ressemble un fichier instance.

---

Le fichier ```read.hpp``` permet de mettre de côté le code qui nous sert à lire les fichiers .json.

---

Les fichiers ```checker.h``` et ```checker.cpp``` permettent de créer et utiliser le checker.
Il y a un objet ```Params_checker``` pour simplifier la réutilisation du code.

---

Les fichiers ```model.h``` et ```model.cpp``` permettent de créer le modèle mathématiques et d'utiliser le solveur Gurobi.
Il y a des objets ```Params``` et ```Result``` pour simplifier la réutilisation du code.

---

Le fichier ```model_bp.cpp``` permet de créer le modèle mathématique et d'utiliser le solveur Gurobi en prenant en 
compte le résultat d'une heuristique (par batchs) utilisé comme borne primale. Il y a donc du code dupliqué avec 
```model.cpp``` et nous sommes conscients. 

---

Le fichier ```main.cpp``` montre une utilisation possible des autres fichiers dans un code plus global. 
A noter que nous avons d'autres fichiers pour lancer les expériences précises du rapport. 
Ce fichier est plus un aperçu.

---

Les fichiers du dossier ```result``` sont ceux obtenus si nous utilisons ```main.cpp``` avec comme instance ```data.json``` sur une planification de 17 semaines avec la fonction objectif 0 (somme des dates de fin de parcours).
La dernière section du fichier ```exemple.txt``` permet de voir dans quel ordre les patients ont été mélangés pour la création des batchs aléatoires.

---

Le fichier ```heuristique_prototype_python.py``` est un prototype d'heuristique sans solveur.
Le code fournit un planing mais celui-ci n'est pas réalisable (manque des rendez-vous, ne respecte pas les horaires de disponibilités ...)
Par manque de temps, nous n'avons pas pu corriger ce code.
Pour l'utiliser, il suffit d'utiliser la commande ```heuristique_prototype_python.py``` et de répondre aux questions en utilisant les noms de fichiers sans extension.