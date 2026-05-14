#include <iostream>
#include "read.hpp"
#include "model.h"
#include "checker.h"
using namespace std;

/**
 * Fonction main qui n'est pas celle utilisée pour les tests.
 * Il s'agit d'une fonction pour montrer une utilisation possible du code.
 *
 * Ce code lance une fois la résolution par batch de taille 1 pour obtenir
 * une borne primale puis sur l'ensemble pour obtenir une meilleure solution.
 *
 * Les batchs sont dans un ordre aléatoire et la durée de résolution est fixé à 10 minutes par batch.
 *
 * La résolution globale est fixé à une durée de 1 heure.
 *
 * @param argv Doit posséder 5 arguments :
 *
 * - le nom du programme
 *
 * - le nom du fichier instance (avec l'extension .json)
 *
 * - le nom du fichier résultat (sans extension)
 *
 * - le nombre de semaines à optimiser
 *
 * - le type de la fonction objectif 0 ou 1 de préférence
 */
int main(int argc, char *argv[])
{
    if (argc != 5)
    {
        cout << "Usage : " << argv[0]
             << "<fichier.json> <nom_resultat> <nombre_semaines> <fonction_objectif>\n"
             << endl;
        return EXIT_FAILURE;
    }
    Params p;
    p.filename = argv[1];
    p.outfilename = argv[2];
    json data = read(p.filename);
    if (!data.contains("NombrePatient"))
    {
        cout << "Erreur : clé NombrePatient absente" << endl;
        return EXIT_FAILURE;
    }
    int nbPatients = data["NombrePatient"].get<int>();

    int nb_week = stoi(argv[3]);
    if (nb_week <= 0)
    {
        cout << "Erreur : le second paramètre doit être un entier strictement "
                "positif."
             << endl;
        return EXIT_FAILURE;
    }
    p.nb_week = nb_week;

    int fonction_objectif = stoi(argv[4]);
    if (fonction_objectif != 1)
    {
        fonction_objectif = 0;
    }
    p.function_objectif = fonction_objectif;

    p.batch_size = 1;
    p.shuffle = true;
    p.time_limit = 600;
    Result res = solve(p);

    Params_checker check;
    check.filename = p.filename;
    check.outfilename = p.outfilename + ".json";
    check.nb_week = p.nb_week;
    bool is_correct = checker(check);
    if (!is_correct)
    {
        cout << "Solution 1 incorrecte." << endl;
        return EXIT_FAILURE;
    }

    Params p2;
    json instance = read(p.filename);
    p2.filename = p.filename;
    p2.outfilename = p.outfilename + "_2";
    p2.nb_week = p.nb_week;
    p2.function_objectif = p.function_objectif;
    p2.batch_size = instance["NombrePatient"];
    p2.primal = res.primal;

    // toujours vrai car il y a le décalage d'une semaine
    if (p2.function_objectif == 0)
    {
        p2.dual = instance["NombrePatient"].get<int>() * instance["NombreCréneaux"].get<int>();
    }
    else
    {
        p2.dual = instance["NombreCréneaux"].get<int>();
    }

    Result res2 = solve(p2);

    check.filename = p2.filename;
    check.outfilename = p2.outfilename + ".json";
    check.nb_week = p2.nb_week;
    is_correct = checker(check);
    if (!is_correct)
    {
        cout << "Solution 2 incorrecte." << endl;
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}