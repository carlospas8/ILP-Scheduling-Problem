#ifndef MODEL_H
#define MODEL_H

#include <vector>
#include <string>
#include <optional>

/**
 * Paramètres de configuration utilisés pour résoudre le problème de planification.
 */
struct Params
{
    std::string filename;      // Nom du fichier JSON contenant les données d'entrée
    std::string outfilename;   // Nom du fichier dans lequel écrire la solution
    int nb_week;               // Nombre de semaines à planifier
    int function_objectif;     // Identifiant de la fonction objectif à utiliser
    int batch_size;            // Taille des batchs
    float time_limit = 3600.0; // Temps maximal autorisé pour la résolution d'un batch (en secondes)
    bool shuffle = false;      // Indique si les batchs doivent être mélangés aléatoirement

    bool fixed = true;
    // Si true : les solutions des batchs précédents sont fixées.
    // Si false : les solutions précédentes sont seulement suggérées au solveur comme point de départ.

    std::optional<unsigned int> primal; // Valeur optionnelle d'une borne primale initiale
    std::optional<unsigned int> dual;   // Valeur optionnelle d'une borne duale initiale
};

/**
 * Résultats produits par la résolution du modèle.
 *
 * Cette structure contient les principales informations
 * retournées par le solveur après optimisation.
 */
struct Result
{
    double primal; // Valeur finale de la borne primale
    double dual;   // Valeur finale de la borne duale
    double time;   // Temps total d'exécution (en secondes)
};

Result solve(const Params &params);

#endif