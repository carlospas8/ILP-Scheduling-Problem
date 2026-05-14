#include "read.hpp"
#include "checker.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <vector>
using namespace std;

/**
 * Vérifie la cohérence du nombre de professionnels d'une spécialité associés à un patient.
 * Si la spécialité est requise pour le patient, alors exactement un professionnel de cette spécialité doit être présent.
 * Si la spécialité n'est pas requise, alors aucun professionnel de cette spécialité ne doit être affecté.
 *
 * @param patient Indice du patient concerné.
 * @param specialite Indice de la spécialité à vérifier.
 * @param pros Liste des indices des professionnels de cette spécialité associés au patient.
 * @param spe_necessaires Liste des spécialités requises pour ce patient.
 *
 * @return annonce si la solution est correcte ou non
 */
bool verifier_nombre_pros(int patient, int specialite,
                          const vector<int> &pros,
                          const vector<int> &spe_necessaires)
{
    bool is_correct = true;
    // Nombre de professionnels de cette spécialité affectés au patient
    int count = pros.size();

    // Indique si cette spécialité est requise pour le patient
    bool necessaire = find(spe_necessaires.begin(), spe_necessaires.end(), specialite) != spe_necessaires.end();

    // Cas où la spécialité est nécessaire : on attend exactement un professionnel.
    if (necessaire)
    {
        // Trop de professionnels affectés
        if (count > 1)
        {
            cout << "Il y a trop de professionnels de spécialité " << specialite
                 << " pour le patient " << patient << endl;
            is_correct = false;
        }
        // Aucun professionnel affecté
        else if (count < 1)
        {
            cout << "Il n'y a pas assez de professionnels de spécialité " << specialite
                 << " pour le patient " << patient << endl;
            is_correct = false;
        }
    }
    // Cas où la spécialité n'est pas nécessaire : aucun professionnel ne doit être présent.
    else
    {
        if (count > 0)
        {
            cout << "Il y a trop de professionnels de spécialité " << specialite
                 << " pour le patient " << patient << endl;
            is_correct = false;
        }
    }
    return is_correct;
}

/**
 * Vérifie qu'au moins un professionnel affecté à une séance ADOS possède la compétence correspondante.
 * Seuls les psychologues possèdent la compétence ADOS dans le jeu de données.
 * Cette fonction n'est appelée que pour les patients devant effectuer un test ADOS.
 *
 * @param patient Indice du patient concerné.
 * @param pros Liste des indices des professionnels participant à la séance ADOS.
 * @param data Structure JSON contenant les données du problème (professionnels, compétences, rendez-vous, etc.).
 * @param RDV_ADOS Identifiant de la compétence / du type de rendez-vous ADOS.
 *
 * @return annonce si la solution est correcte ou non
 */
bool verifier_competences_ADOS(int patient,
                               const vector<int> &pros,
                               const json &data,
                               int RDV_ADOS)
{
    bool is_correct = true;
    // Parcours de tous les professionnels affectés au rendez-vous ADOS
    for (int pro : pros)
    {
        // Récupération des compétences du professionnel
        const auto &comp = data["Professionnels"][pro]["Compétences"].get<vector<int>>();

        // Vérifie que la compétence ADOS est bien présente
        if (find(comp.begin(), comp.end(), RDV_ADOS) == comp.end())
        {
            cout << "Le spécialiste psychologue pour le patient " << patient
                 << " n'a pas les bonnes compétences" << endl;
            is_correct = false;
        }
    }
    return is_correct;
}

/**
 * Vérifie que les spécialistes présents pour un rendez-vous correspondent exactement aux spécialités requises.
 *
 * RDV standard : les spécialités présentes doivent correspondre exactement aux spécialités nécessaires au rendez-vous.
 *
 * RDV_ADOS : un seul spécialiste supplémentaire est autorisé.
 *
 * RDV_FIN : tous les spécialistes ayant suivi le patient doivent être présents.
 *
 * @param type_rdv Type du rendez-vous à vérifier.
 * @param patient Indice du patient concerné.
 * @param count_specialiste Compteur du nombre de spécialistes présents par spécialité.
 * Le vecteur est modifié pendant la vérification.
 * @param data Structure JSON contenant les données du problème.
 *
 * @return annonce si la solution est correcte ou non
 */
bool check_specialistes(
    int type_rdv,
    int patient,
    vector<int> &count_specialiste,
    const json &data)
{
    bool is_correct = true;

    int nb_spe = data["NombreSpécialité"].get<int>();

    // Cas général : rendez-vous classique ou ADOS
    if (type_rdv != RDV_FIN)
    {

        // Retire du compteur les spécialités requises pour ce type de rendez-vous.
        for (int p : data["TypeRDV"][type_rdv]["SpécialitésNécessaires"].get<vector<int>>())
        {
            if (p < nb_spe)
            {
                count_specialiste[p] -= 1;
            }
        }

        // Cas standard : les spécialistes présents doivent correspondre exactement aux spécialités nécessaires du rendez-vous.
        if (type_rdv != RDV_ADOS)
        {
            for (int p = 0; p < nb_spe; p++)
            {
                // Une valeur non nulle indique un écart
                if (count_specialiste[p] != 0)
                {
                    cout << "Les spécialistes du rendez-vous "
                         << type_rdv
                         << " ne sont pas bons pour le patient "
                         << patient << endl;
                    is_correct = false;
                }
            }
        }
        // Cas particulier du rendez-vous ADOS
        else
        {
            int sum = 0;

            // Somme des écarts de spécialités
            for (int p = 0; p < nb_spe; p++)
            {
                sum += count_specialiste[p];
            }

            // Pour un ADOS, on attend exactement un spécialiste supplémentaire.
            // Il s'agit de celui qui ne suit pas le patient.
            if (sum != 1)
            {
                cout << "Les spécialistes du rendez-vous ADOS ne sont pas bons pour le patient "
                     << patient << endl;
                is_correct = false;
            }
        }
    }
    // Cas du réunion finale :
    // tous les spécialistes ayant suivi le patient doivent être présents.
    else
    {
        // Retire du compteur les spécialités nécessaires au patient
        for (int p : data["Patients"][patient]["SpécialitésNécessaires"].get<vector<int>>())
        {
            count_specialiste[p] -= 1;
        }

        // Vérification finale des écarts
        for (int p = 0; p < nb_spe; p++)
        {
            if (count_specialiste[p] != 0)
            {
                cout << "Les spécialistes du rendez-vous finaux ne sont pas bons pour le patient "
                     << patient << endl;
                is_correct = false;
            }
        }
    }
    return is_correct;
}

/**
 * Vérifie la validité d'une solution.
 *
 * Cette fonction contrôle :
 * - la cohérence des rendez-vous ;
 * - les disponibilités des professionnels ;
 * - les compétences requises ;
 * - les contraintes de chevauchement ;
 * - les multiplicités des rendez-vous ;
 * - les contraintes de suivi patient/professionnel ;
 * - les contraintes spécifiques aux rendez-vous ADOS et finaux.
 *
 * @param params
 *        Structure contenant :
 *        - le fichier d'entrée,
 *        - le fichier résultat,
 *        - le nombre de semaines du planning.
 *
 * @return annonce si la solution est correcte ou non
 */
bool checker(Params_checker params)
{
    bool is_correct = true;

    // Lecture des données d'entrée et de la solution produite
    string filename = params.filename;
    string outfilename = params.outfilename;
    int N = params.nb_week;
    if (N <= 0)
    {
        cout << "Erreur : le nombre de semaines doit être un entier strictement positif." << endl;
        exit(EXIT_FAILURE);
    }
    json data = read(filename);
    json result = read(outfilename);
    int nbPatients = data["NombrePatient"].get<int>();
    int nbTypesRDV = data["NombreTypeRDV"].get<int>();
    int nbCreneaux = data["NombreCréneaux"].get<int>();
    int nbProfessionnels = data["NombreProfessionnel"].get<int>();

    // Vérification de la présence des champs obligatoires dans le fichier résultat
    if (!result.contains("EdT") || !result.contains("Fin_Parcours"))
    {
        cerr << "Clés nécessaires absentes !" << endl;
        exit(EXIT_FAILURE);
    }

    // Initialisation des structures de contrôle :
    // - C : créneau du rendez-vous final de chaque patient
    // - tab : nombre d'occurrences de chaque rendez-vous par patient
    vector<int> C = vector<int>(nbPatients);
    vector<vector<int>> tab;
    tab = vector<vector<int>>(nbPatients);
    for (int e = 0; e < nbPatients; e++)
    {
        tab[e] = vector<int>(nbTypesRDV, 0);
        C[result["Fin_Parcours"][e]["patient"].get<int>()] =
            result["Fin_Parcours"][e]["creneau_global"].get<int>();
    }

    vector<int> creneauNormaux = data["CréneauxNormaux"].get<vector<int>>();
    vector<int> creneauFinaux = data["CréneauxFinaux"].get<vector<int>>();

    // Vérification du planning des professionnels :
    // - disponibilités
    // - conflits de créneaux
    // - compétences
    // - contraintes de suivi
    // - précédences des rendez-vous
    for (size_t p = 0; p < result["EdT"].size(); ++p)
    {

        vector<int> dispo = data["Professionnels"][p]["Disponibilité"].get<vector<int>>();
        vector<int> dispoAdos = data["Professionnels"][p]["DisponibilitéADOS"].get<vector<int>>();
        vector<int> competences = data["Professionnels"][p]["Compétences"].get<vector<int>>();
        vector<int> suivi = result["Pro"][p]["referent_pour"].get<vector<int>>();

        for (size_t n = 0; n < result["EdT"][p].size(); ++n)
        {
            vector<int> cheuv(nbCreneaux);
            for (size_t h = 0; h < result["EdT"][p][n].size(); ++h)
            {
                const auto &slot = result["EdT"][p][n][h];
                if (!slot.empty())
                {
                    int rdv_count = 0;
                    for (const auto &rdv : slot)
                    {
                        rdv_count += 1;
                        cheuv[h] += 1;
                        for (auto i : data["Conflits"][h].get<vector<int>>())
                        {
                            cheuv[i] += 1;
                        }

                        int r = rdv["rdv"].get<int>();
                        int patient = rdv["patient"].get<int>();

                        if (patient < 0 || patient >= nbPatients || r < 0 || r >= nbTypesRDV)
                        {
                            cout << "Index invalide : patient=" << patient
                                 << ", rdv=" << r << endl;
                            is_correct = false;
                            continue;
                        }

                        tab[patient][r] += 1;

                        // Vérifie que la réunion finale soit bien à une semaine d'interval.
                        if ((n + 1) * nbCreneaux + h >= C[patient] && r < RDV_FIN)
                        {
                            cout << "Le réunion finale pour le patient " << patient << " est placé en "
                                 << C[patient] << " alors que le rendez-vous "
                                 << r << " est placé en " << n * nbCreneaux + h << endl;
                            is_correct = false;
                        }

                        if (n * nbCreneaux + h + 16 * nbCreneaux < C[patient] && r < RDV_FIN)
                        {
                            cout << "Le réunion finale pour le patient " << patient << " est placé en" << C[patient]
                                 << " alors que le rendez-vous " << r << " est placé en " << n * nbCreneaux + h
                                 << ". Il y a plus de 16 semaines de décalage !" << endl;
                            is_correct = false;
                        }

                        // Vérifie que le professionnel est bien disponible.
                        // Vérifie qu'il possède les bonnes compétences.
                        // Vérifie qu'il suit bien le patient.
                        if (r == RDV_ADOS)
                        {
                            auto it = find(dispoAdos.begin(), dispoAdos.end(), h);
                            if (it == dispoAdos.end())
                            {
                                cout << "Le professionnel " << p << " n'est pas disponible au créneau "
                                     << h << endl;
                                is_correct = false;
                            }
                        }
                        else if (r == RDV_FIN)
                        {
                            auto it = find(dispo.begin(), dispo.end(), h);
                            auto it2 = find(creneauFinaux.begin(), creneauFinaux.end(), h);
                            if (it == dispo.end() || it2 == creneauFinaux.end())
                            {
                                cout << "Le professionnel " << p << " n'est pas disponible au créneau "
                                     << h << endl;
                                is_correct = false;
                            }
                            auto it4 = find(suivi.begin(), suivi.end(), patient);
                            if (it4 == suivi.end())
                            {
                                cout << "Le professionnel " << p << " ne suit pas le patient " << patient << endl;
                                is_correct = false;
                            }
                        }
                        else
                        {
                            auto it = find(dispo.begin(), dispo.end(), h);
                            auto it2 = find(creneauNormaux.begin(), creneauNormaux.end(), h);
                            if (it == dispo.end() || it2 == creneauNormaux.end())
                            {
                                cout << "Le professionnel " << p << " n'est pas disponible au créneau "
                                     << h << endl;
                                is_correct = false;
                            }
                            // Contraintes 30
                            auto it3 = find(competences.begin(), competences.end(), r);
                            if (it3 == competences.end())
                            {
                                cout << "Le professionnel " << p << " ne peut pas assurer " << "le rendez-vous de type " << r << endl;
                                is_correct = false;
                            }
                            // Suivie
                            auto it4 = find(suivi.begin(), suivi.end(), patient);
                            if (it4 == suivi.end())
                            {
                                cout << "Le professionnel " << p << " ne suit pas le patient " << patient << endl;
                                is_correct = false;
                            }
                        }
                    }

                    // Vérifie que le professionnel n'a pas deux rendez-vous en même temps.
                    if (rdv_count > 1)
                    {
                        cout << "Le professionel " << p << " possède "
                             << rdv_count << " au créneau " << h << " de la semaine " << n << endl;
                        is_correct = false;
                    }
                }
            }
            // Pour éviter les conflits
            for (size_t h = 0; h < nbCreneaux; ++h)
            {
                if (cheuv[h] > 1)
                {
                    cout << "Le professionel " << p << " possède " << cheuv[h] << " au créneau " << h << " de la semaine " << n << endl;
                    is_correct = false;
                }
            }
        }
    }

    // Vérification des multiplicités des rendez-vous pour chaque patient
    for (int e = 0; e < nbPatients; e++)
    {
        vector<int> RDVPatient = data["Patients"][e]["Parcours"].get<vector<int>>();
        RDVPatient.push_back(RDV_FIN); // Tjr l'ajouter
        int nbSpe = data["Patients"][e]["NbSpécialitéNécess"].get<int>();
        for (int r : RDVPatient)
        {
            int m = data["TypeRDV"][r]["Multiplicité"].get<int>();
            if (tab[e][r] != m && r != RDV_ADOS && r != RDV_FIN)
            {
                cout << "Le patient " << e << " devait faire le rendez-vous "
                     << r << " " << m << " fois, mais il le fait " << tab[e][r] << " fois." << endl;
                is_correct = false;
            }
            else if (tab[e][r] != 2 * m && r == RDV_ADOS)
            {
                cout << "Le patient " << e << " devait faire le rendez-vous "
                     << r << " " << m << " fois, mais il le fait " << tab[e][r] / 2 << " fois." << endl;
                is_correct = false;
            }
            else if (tab[e][r] != nbSpe * m && r == RDV_FIN)
            {
                cout << "Le patient " << e << " devait faire le rendez-vous "
                     << r << " " << m << " fois, mais il le fait " << tab[e][r] / nbSpe << " fois." << endl;
                is_correct = false;
            }
        }
    }

    // Construction d'un planning du point de vue patient
    json planning_patient;
    planning_patient["EdT_patient"] = json::array();

    for (int p = 0; p < nbPatients; p++)
    {
        json semaines = json::array();
        for (int s = 0; s < N; s++)
        {
            json creneaux = json::array();
            for (int c = 0; c < nbCreneaux; c++)
            {
                creneaux.push_back(json::array());
            }
            semaines.push_back(creneaux);
        }
        planning_patient["EdT_patient"].push_back(semaines);
    }

    for (int m = 0; m < nbProfessionnels; m++)
    {
        for (int s = 0; s < N; s++)
        {
            for (int c = 0; c < nbCreneaux; c++)
            {

                for (auto &rdv : result["EdT"][m][s][c])
                {
                    int patient = rdv["patient"];
                    int id_rdv = rdv["rdv"];

                    planning_patient["EdT_patient"][patient][s][c].push_back({{"medecin", m},
                                                                              {"rdv", id_rdv}});
                }
            }
        }
    }

    // Vérification des contraintes côté patient :
    // - chevauchements
    // - cardinalités
    // - spécialistes présents
    // - contraintes ADOS
    for (int e = 0; e < nbPatients; e++)
    {
        int nbSpe = data["Patients"][e]["NbSpécialitéNécess"].get<int>();

        for (int s = 0; s < N; s++)
        {

            vector<int> rdv_type0(nbCreneaux, -1);
            vector<int> rdv_type2(nbCreneaux, -1);

            for (int c = 0; c < nbCreneaux; c++)
            {

                const auto &slot = planning_patient["EdT_patient"][e][s][c];
                if (!slot.empty())
                {
                    const auto &conflits = data["Conflits"][c].get<vector<int>>();
                    int count_r1 = 0;
                    int count_r_final = 0;
                    vector<int> count_specialiste0(3, 0);
                    vector<int> count_specialiste2(3, 0);
                    int type_rdv0 = -1;
                    int type_rdv2 = -1;
                    bool psy_ados = false;

                    for (const auto &rdv : slot)
                    {

                        int r = rdv["rdv"].get<int>();
                        int m = rdv["medecin"].get<int>();
                        int spe_m = result["Pro"][m]["specialite"].get<int>();

                        if (r == RDV_ADOS)
                        {
                            if (spe_m == 0)
                            {
                                vector<int> competences = data["Professionnels"][m]["Compétences"].get<vector<int>>();
                                auto it3 = find(competences.begin(), competences.end(), r);
                                if (it3 != competences.end())
                                {
                                    psy_ados = true;
                                }
                            }
                            count_r1++;
                        }
                        if (r == RDV_FIN)
                        {
                            count_r_final++;
                        }

                        int t = data["TypeRDV"][r]["Patient"].get<int>();

                        // Vérification des chevauchements de rendez-vous pour le patient.
                        //
                        // Les rendez-vous sont répartis en trois catégories de compatibilité :
                        // - t = 0 : enfant uniquement.
                        // - t = 1 : enfant et parent(s).
                        // - t = 2 : parent(s) uniquement.
                        //
                        // Les vecteurs rdv_type0 et rdv_type2 représentent donc deux groupes
                        // de conflits différents :
                        // - rdv_type0 contrôle les incompatibilités des types 0 et 1 ;
                        // - rdv_type2 contrôle les incompatibilités des types 1 et 2.
                        // Un rendez-vous de type 1 appartient aux deux groupes de conflits.
                        // Il doit donc être vérifié dans les deux vecteurs.
                        //
                        vector<int> *rdv_type = nullptr;

                        // Cas t = 0 ou t = 1 :
                        // le rendez-vous doit être vérifié dans le groupe {0,1}
                        if (t <= 1)
                            rdv_type = &rdv_type0;

                        // Cas t = 1 ou t = 2 :
                        if (t >= 1)
                        {
                            // Cas particulier t = 1 :
                            // le rendez-vous est incompatible avec tous les autres types.
                            // Il doit donc être enregistré à la fois dans :
                            // - rdv_type0 (conflits avec 0 et 1)
                            // - rdv_type2 (conflits avec 1 et 2)
                            if (t == 1)
                            {
                                vector<vector<int> *> targets = {&rdv_type0, &rdv_type2};

                                for (auto *current : targets)
                                {
                                    // Vérifie si un autre rendez-vous incompatible
                                    // est déjà positionné sur ce créneau.
                                    if ((*current)[c] != -1 && (*current)[c] != r)
                                    {
                                        cout << "Le patient " << e
                                             << " a deux rendez-vous qui se chevauchent "
                                             << "au créneau " << c
                                             << " de la semaine " << s << endl;
                                        is_correct = false;
                                    }

                                    // Marque le créneau comme occupé par ce rendez-vous
                                    (*current)[c] = r;

                                    // Propagation aux créneaux en conflit
                                    for (int i : conflits)
                                    {
                                        if ((*current)[i] == -1)
                                        {
                                            (*current)[i] = r;
                                        }
                                        else if ((*current)[i] != r)
                                        {
                                            cout << "Le patient " << e
                                                 << " a deux rendez-vous qui se chevauchent "
                                                 << "au créneau " << i
                                                 << " de la semaine " << s << endl;
                                            is_correct = false;
                                        }
                                    }
                                }
                            }

                            // Cas t = 2 :
                            // vérification dans le groupe {1,2}
                            rdv_type = &rdv_type2;
                        }
                        // Comptage des spécialistes associés aux rendez-vous
                        // du groupe {0,1}
                        if (t <= 1)
                        {
                            if (type_rdv0 == -1)
                            {
                                type_rdv0 = r;
                            }

                            count_specialiste0[result["Pro"][m]["specialite"]]++;
                        }

                        // Comptage des spécialistes associés aux rendez-vous
                        // du groupe {1,2}
                        if (t >= 1)
                        {
                            if (type_rdv2 == -1)
                            {
                                type_rdv2 = r;
                            }

                            count_specialiste2[result["Pro"][m]["specialite"]]++;
                        }

                        // Traitement standard des cas t = 0 et t = 2.
                        //
                        // Vérifie qu'aucun rendez-vous incompatible
                        // n'est déjà présent sur le même créneau.
                        if ((*rdv_type)[c] != -1 && (*rdv_type)[c] != r)
                        {
                            cout << "Le patient " << e
                                 << " a deux rendez-vous qui se chevauchent "
                                 << "au créneau " << c
                                 << " de la semaine " << s << endl;
                            is_correct = false;
                        }

                        // Marque le créneau comme occupé
                        (*rdv_type)[c] = r;

                        // Propagation des conflits vers les créneaux incompatibles
                        for (int i : conflits)
                        {
                            if ((*rdv_type)[i] == -1)
                            {
                                (*rdv_type)[i] = r;
                            }
                            else if ((*rdv_type)[i] != r)
                            {
                                cout << "Le patient " << e
                                     << " a deux rendez-vous qui se chevauchent "
                                     << "au créneau " << i
                                     << " de la semaine " << s << endl;
                                is_correct = false;
                            }
                        }
                    }

                    // Il faut deux occurences du rendez-vous ADOS au même créneau
                    if (count_r1 != 0 && count_r1 != 2)
                    {
                        cout << "Erreur cardinalité : le patient " << e
                             << " a " << count_r1 << " occurrences du rdv ADOS "
                             << "au créneau " << c
                             << " de la semaine " << s << endl;
                        is_correct = false;
                    }

                    // Il faut que tous les professionnels soient présents lors de la réunion finale
                    if (count_r_final != 0 && count_r_final != nbSpe)
                    {
                        cout << "Erreur cardinalité : le patient " << e
                             << " a " << count_r_final << " occurrences du rdv final "
                             << "au créneau " << c
                             << " de la semaine " << s << endl;
                        is_correct = false;
                    }

                    // Vérifie que les spécialistes présents pour un rendez-vous correspondent exactement aux spécialités requises.
                    if (type_rdv0 != -1)
                    {
                        is_correct = (is_correct && check_specialistes(type_rdv0, e, count_specialiste0, data));
                    }
                    if (type_rdv0 == RDV_ADOS && !psy_ados)
                    {
                        cout << "Le spécialiste ADOS n'est pas bon pour le patient " << e << endl;
                        is_correct = false;
                    }
                    if (type_rdv2 != -1)
                    {
                        is_correct = (is_correct && check_specialistes(type_rdv2, e, count_specialiste2, data));
                    }
                }
            }
        }
    }

    // Construction de la liste des professionnels référents par patient et par spécialité
    vector<vector<vector<int>>> patients_specialistes(
        nbPatients, vector<vector<int>>(3));

    for (int pro = 0; pro < nbProfessionnels; pro++)
    {
        int specialite = result["Pro"][pro]["specialite"].get<int>();
        for (int patient : result["Pro"][pro]["referent_pour"].get<vector<int>>())
        {
            patients_specialistes[patient][specialite].push_back(pro);
        }
    }

    vector<int> patientADOS = data["PatientADOS"].get<vector<int>>();

    // Vérifications finales :
    // - nombre de professionnels par spécialité
    // - compétences ADOS
    for (int p = 0; p < nbPatients; p++)
    {
        const auto &spe_necessaires = data["Patients"][p]["SpécialitésNécessaires"].get<vector<int>>();

        // Vérification du nombre de professionnels pour chaque spécialité
        for (int s = 0; s < 3; s++)
        {
            is_correct = (is_correct && verifier_nombre_pros(p, s, patients_specialistes[p][s], spe_necessaires));
        }

        // Vérification compétences ADOS
        if (find(patientADOS.begin(), patientADOS.end(), p) != patientADOS.end())
        {
            is_correct = (is_correct && verifier_competences_ADOS(p, patients_specialistes[p][0], data, RDV_ADOS));
        }
    }

    cout << "Vérification finie." << endl;
    return is_correct;
}