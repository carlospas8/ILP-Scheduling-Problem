#include <fstream>
#include <vector>
#include <nlohmann/json.hpp>
using namespace std;

const int RDV_FIN = 13; // Constante liée à notre jeu de données
const int RDV_ADOS = 1; // Constante liée à notre jeu de données

/**
 * Paramètres d'entrée utilisés par la fonction de vérification.
 */
struct Params_checker
{
    string filename;    // Nom du fichier JSON contenant les données d'entrée
    string outfilename; // Nom du fichier JSON contenant la solution à vérifier
    int nb_week;        // Nombre total de semaines du planning
};

bool verifier_nombre_pros(int patient, int specialite, const vector<int> &pros, const vector<int> &spe_necessaires);
bool verifier_competences_ADOS(int patient, const vector<int> &pros, const json &data, int RDV_ADOS);
bool check_specialistes(int type_rdv, int patient, vector<int> &count_specialiste, const json &data);
bool checker(Params_checker params);