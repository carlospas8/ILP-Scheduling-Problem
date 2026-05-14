#include "gurobi_c++.h"
#include "read.hpp"
#include "model.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <chrono>
#include <vector>
#include <numeric>
#include <random>

using namespace std;

/**
 * Applique une permutation à un vecteur.
 * Cette fonction construit un nouveau vecteur en réordonnant les éléments
 * du vecteur d'entrée `v` selon un vecteur d'indices `ordre`.
 *
 * @param v Vecteur d'entrée à permuter.
 * @param ordre Vecteur de permutation : donne la nouvelle position des éléments de `v`.
 *
 * @return Nouveau vecteur contenant les éléments de `v` réordonnés selon `ordre`.
 */
template <typename T>
vector<T> appliquerPermutation(const vector<T> &v, const vector<int> &ordre)
{
    vector<T> resultat(v.size());

    for (size_t i = 0; i < ordre.size(); ++i)
    {
        resultat[i] = v[ordre[i]];
    }

    return resultat;
}

/**
 * Résout le problème de planification à partir des paramètres fournis.
 * Les paramètres sont considérés comme valides.
 *
 * @param params Structure Params
 * @return Structure Result
 */
Result solve(const Params &params)
{

    json data = read(params.filename);

    try
    {
        GRBEnv env = GRBEnv(true);
        env.start();

        // Récupération des données
        int nbSpecialites = data["NombreSpécialité"].get<int>();
        int nbPro = data["NombreProfessionnel"].get<int>();
        int nbPatients = data["NombrePatient"].get<int>();
        int nbCreneaux = data["NombreCréneaux"].get<int>();
        int nbTypesRDV = data["NombreTypeRDV"].get<int>();
        int totalH = nbCreneaux * params.nb_week;
        vector<int> H = data["Créneaux"].get<vector<int>>();
        vector<int> H_f_data = data["CréneauxFinaux"].get<vector<int>>();
        vector<int> H_n_data = data["CréneauxNormaux"].get<vector<int>>();

        // Création de masques booléens (O(1) pour la vérification)
        vector<bool> is_Hf(nbCreneaux, false);
        for (int h : H_f_data)
        {
            is_Hf[h] = true;
        }

        vector<bool> is_Hn(nbCreneaux, false);
        for (int h : H_n_data)
        {
            is_Hn[h] = true;
        }

        // Informations sur les séances
        vector<string> nomRDV(nbTypesRDV);
        vector<int> nbProRDV(nbTypesRDV);
        vector<vector<int>> specialitesRDV(nbTypesRDV);
        vector<int> multipliciteRDV(nbTypesRDV);
        vector<int> presencePatientRDV(nbTypesRDV);

        for (int r = 0; r < nbTypesRDV; r++)
        {
            auto &rdv = data["TypeRDV"][r];
            nomRDV[r] = rdv["Nom"].get<string>();
            nbProRDV[r] = rdv["NbProfessionnels"].get<int>();
            specialitesRDV[r] = rdv["SpécialitésNécessaires"].get<vector<int>>();
            multipliciteRDV[r] = rdv["Multiplicité"].get<int>();
            presencePatientRDV[r] = rdv["Patient"].get<int>();
        }

        // Séances associées à chaque spécialité
        vector<vector<int>> RDV_specialite = data["RDVSpécialité"].get<vector<vector<int>>>();

        // Informations sur les professionnels
        vector<int> specialitePro(nbPro);
        vector<vector<int>> dispoPro(nbPro);
        vector<vector<int>> competencesPro(nbPro);
        vector<vector<int>> dispoProADOS(nbPro);
        vector<vector<int>> Indisponibilité(nbPro);

        for (int p = 0; p < nbPro; p++)
        {
            auto &pro = data["Professionnels"][p];
            specialitePro[p] = pro["Spécialité"].get<int>();
            dispoPro[p] = pro["Disponibilité"].get<vector<int>>();
            competencesPro[p] = pro["Compétences"].get<vector<int>>();
            dispoProADOS[p] = pro.value("DisponibilitéADOS", vector<int>{});
            Indisponibilité[p] = pro.value("Indisponibilité", vector<int>{});
        }

        // Professionnels par spécialité
        vector<vector<int>> proParSpecialite = data["ProfessionnelsSpécialité"].get<vector<vector<int>>>();
        vector<int> nbProParSpecialite = data["NbProfessionnelsSpécialité"].get<vector<int>>();

        // Informations sur les patients.
        // Nous considérons sont classés par ordre d'arrivée.
        vector<vector<int>> parcoursPatient(nbPatients);
        vector<int> rdvFinal(nbPatients);
        vector<vector<int>> specialitesPatient(nbPatients);
        vector<vector<int>> IndisponibilitéPatient(nbPatients);
        vector<vector<int>> SuiviPatient(nbPatients);

        for (int e = 0; e < nbPatients; e++)
        {
            auto &pat = data["Patients"][e];
            parcoursPatient[e] = pat["Parcours"].get<vector<int>>();
            rdvFinal[e] = pat["RendezVousFinal"].get<int>();
            specialitesPatient[e] = pat["SpécialitésNécessaires"].get<vector<int>>();
            IndisponibilitéPatient[e] = pat.value("Indisponibilité", vector<int>{}); // Non utilisé pour le projet mais intéressant pour le stage
            SuiviPatient[e] = pat.value("SuiviPatient", vector<int>{});              // Non utilisé pour le projet mais intéressant pour le stage
        }

        // Listes des patients avec séance ADOS
        int nbPatientsAdos = data["NbPatientAdos"].get<int>();
        vector<int> patientsAdos = data["PatientADOS"].get<vector<int>>();

        // Liste binaire des compétences des professionnels
        vector<vector<int>> o(nbPro, vector<int>(nbTypesRDV, 0));
        for (int p = 0; p < nbPro; p++)
        {
            for (int r : competencesPro[p])
            {
                o[p][r] = 1;
            }
        }

        // Liste des patients avec séance ADOS
        int r_ADOS = -1;
        for (int r = 0; r < nbTypesRDV; r++)
        {
            if (nomRDV[r] == "ADOS")
            {
                r_ADOS = r;
                break;
            }
        }

        // Lecture des Conflits (I)
        vector<vector<int>> I_out = data["Conflits"].get<vector<vector<int>>>();

        // Nous préparons un parcours complet pour chaque patient (Parcours + Final)
        vector<vector<int>> parcoursComplet(nbPatients);
        for (int e = 0; e < nbPatients; e++)
        {
            parcoursComplet[e] = parcoursPatient[e];   // Le parcours
            parcoursComplet[e].push_back(rdvFinal[e]); // La réunion de fin
        }

        // Matrices binaires des disponobilités à deux di pour un accès rapide
        vector<vector<int>> Hp(nbPro, vector<int>(nbCreneaux, 0));
        vector<vector<int>> Hp_ADOS(nbPro, vector<int>(nbCreneaux, 0));

        for (int p = 0; p < nbPro; p++)
        {
            for (int h : dispoPro[p])
            {
                Hp[p][h] = 1;
            }
            for (int h : dispoProADOS[p])
            {
                Hp_ADOS[p][h] = 1;
            }
        }

        map<tuple<int, int, int, int>, int> fixed_x;
        map<tuple<int, int, int>, int> fixed_z;
        map<tuple<int, int>, int> fixed_y;

        /* Liste des patients */
        vector<int> ordre(nbPatients);
        iota(ordre.begin(), ordre.end(), 0);
        if (params.shuffle)
        {
            mt19937 rng(chrono::steady_clock::now().time_since_epoch().count());
            shuffle(ordre.begin(), ordre.end(), rng);
            parcoursPatient = appliquerPermutation(parcoursPatient, ordre);
            rdvFinal = appliquerPermutation(rdvFinal, ordre);
            specialitesPatient = appliquerPermutation(specialitesPatient, ordre);
            parcoursComplet = appliquerPermutation(parcoursComplet, ordre);
            IndisponibilitéPatient = appliquerPermutation(IndisponibilitéPatient, ordre);
            SuiviPatient = appliquerPermutation(SuiviPatient, ordre);
        }

        auto debut = std::chrono::high_resolution_clock::now();
        for (int end = params.batch_size;; end += params.batch_size)
        {
            int E = min(end, nbPatients);
            GRBModel model = GRBModel(env);

            /* Variables */

            // x[e][r][p][h]
            vector<vector<vector<vector<GRBVar>>>> x(
                E,
                vector<vector<vector<GRBVar>>>(
                    nbTypesRDV,
                    vector<vector<GRBVar>>(nbPro, vector<GRBVar>(totalH))));

            for (int e = 0; e < E; e++)
            {
                for (int r : parcoursComplet[e])
                {
                    for (int p = 0; p < nbPro; p++)
                    {
                        for (int h = 0; h < totalH; h++)
                        {
                            string name = "x_" + to_string(ordre[e]) + "_" +
                                          to_string(r) + "_" +
                                          to_string(p) + "_" +
                                          to_string(h);

                            x[e][r][p][h] = model.addVar(0, 1, 0, GRB_BINARY, name);

                            auto key = make_tuple(e, r, p, h);
                            if (fixed_x.count(key))
                            {
                                if (params.fixed)
                                {
                                    x[e][r][p][h].set(GRB_DoubleAttr_LB, 1);
                                    x[e][r][p][h].set(GRB_DoubleAttr_UB, 1);
                                }
                                else
                                {
                                    x[e][r][p][h].set(GRB_DoubleAttr_Start, 1.0);
                                }
                            }
                        }
                    }
                }
            }

            // z[e][r][h]
            vector<vector<vector<GRBVar>>> z(
                E,
                vector<vector<GRBVar>>(nbTypesRDV, vector<GRBVar>(totalH)));

            for (int e = 0; e < E; e++)
            {
                for (int r : parcoursComplet[e])
                {
                    for (int h = 0; h < totalH; h++)
                    {
                        string name = "z_" + to_string(ordre[e]) + "_" +
                                      to_string(r) + "_" +
                                      to_string(h);

                        z[e][r][h] = model.addVar(0, 1, 0, GRB_BINARY, name);

                        auto key = make_tuple(e, r, h);
                        if (fixed_z.count(key))
                        {
                            if (params.fixed)
                            {
                                z[e][r][h].set(GRB_DoubleAttr_LB, 1);
                                z[e][r][h].set(GRB_DoubleAttr_UB, 1);
                            }
                            else
                            {
                                z[e][r][h].set(GRB_DoubleAttr_Start, 1.0);
                            }
                        }
                    }
                }
            }

            // y[e][p]
            vector<vector<GRBVar>> y(E, vector<GRBVar>(nbPro));

            for (int e = 0; e < E; e++)
            {
                for (int p = 0; p < nbPro; p++)
                {
                    string name = "y_" + to_string(ordre[e]) + "_" + to_string(p);

                    y[e][p] = model.addVar(0, 1, 0, GRB_BINARY, name);

                    auto key = make_tuple(e, p);
                    if (fixed_y.count(key))
                    {
                        if (params.fixed)
                        {
                            y[e][p].set(GRB_DoubleAttr_LB, 1);
                            y[e][p].set(GRB_DoubleAttr_UB, 1);
                        }
                        else
                        {
                            y[e][p].set(GRB_DoubleAttr_Start, 1.0);
                        }
                    }
                }
            }

            vector<GRBVar> Start(E); // Ce sont les variables d_e mais avec un nom plus lisible
            vector<GRBVar> End(E);   // Ce sont les variables c_e mais avec un nom plus lisible

            for (int e = 0; e < E; e++)
            {
                string name = "Start_" + to_string(ordre[e]);
                Start[e] = model.addVar(0, nbCreneaux * params.nb_week + 1, 0, GRB_INTEGER, name);

                string name2 = "End_" + to_string(ordre[e]);
                End[e] = model.addVar(0, nbCreneaux * params.nb_week + 1, 0, GRB_INTEGER, name2);
            }

            // C = max(c_e) mais avec un nom plus lisible
            GRBVar Final_End = model.addVar(0, nbCreneaux * params.nb_week + 1, 0, GRB_INTEGER, "Final_end");

            /* Objectif */
            GRBLinExpr obj = 0;

            if (params.function_objectif == 0)
            {
                // Somme des dates de fins
                for (int e = 0; e < E; ++e)
                {
                    obj += End[e];
                }
            }
            else
            {
                // Date de la denière réunion finale
                obj = Final_End;
            }

            model.setObjective(obj, GRB_MINIMIZE);

            if (params.primal)
            {
                model.addConstr(obj <= *params.primal);
            }

            if (params.dual)
            {
                model.addConstr(obj >= *params.dual);
            }

            /* Contraintes */

            // Linéarisation de Final_End
            for (int e = 0; e < E; e++)
            {
                model.addConstr(End[e] <= Final_End, "Final_après_" + to_string(ordre[e]));
            }

            // Multiplicité des séances
            for (int e = 0; e < E; e++)
            {
                for (int r : parcoursComplet[e])
                {
                    GRBLinExpr expr = 0;
                    for (int h = 0; h < totalH; h++)
                    {
                        expr += z[e][r][h];
                    }
                    model.addConstr(expr == multipliciteRDV[r],
                                    "pres_e" + to_string(ordre[e]) + "_r" + to_string(r));
                }
            }

            // Indisponibilité des professionnels
            for (int e = 0; e < E; e++)
            {
                for (int r : parcoursComplet[e])
                {
                    for (int p = 0; p < nbPro; p++)
                    {

                        // RDV déjà placé par un autre moyen
                        for (int h : Indisponibilité[p])
                        {
                            x[e][r][p][h].set(GRB_DoubleAttr_UB, 0.0);
                        }

                        for (int h = 0; h < totalH; h++)
                        {
                            int h_rel = h % nbCreneaux;

                            if (r == r_ADOS)
                            {
                                // Pour ADOS, nous regardons Hp_ADOS
                                if (Hp_ADOS[p][h_rel] == 0)
                                {
                                    x[e][r][p][h].set(GRB_DoubleAttr_UB, 0.0);
                                }
                            }
                            else
                            {
                                // Pour les autres, nous regardons Hp classique
                                if (Hp[p][h_rel] == 0)
                                {
                                    x[e][r][p][h].set(GRB_DoubleAttr_UB, 0.0);
                                }
                            }
                        }
                    }
                }
            }

            // Indisponibilité des patients
            for (int e = 0; e < E; e++)
            {
                for (int r : parcoursComplet[e])
                {
                    for (int h : IndisponibilitéPatient[e])
                    {
                        z[e][r][h].set(GRB_DoubleAttr_UB, 0.0);
                    }
                }
            }

            // Patient qui ont déjà un début de suivi
            for (int e = 0; e < E; e++)
            {
                for (int p : SuiviPatient[e])
                {
                    y[e][p].set(GRB_DoubleAttr_LB, 1.0);
                }
            }

            // Bon type de séance à la bonne horaire
            for (int e = 0; e < E; e++)
            {
                int rf = rdvFinal[e];

                for (int r : parcoursComplet[e])
                {
                    for (int h = 0; h < totalH; h++)
                    {
                        int h_hebdo = h % nbCreneaux; // nous regardons l'heure dans la semaine

                        if (r == rf)
                        {
                            // Si c'est la réunion finale, elle DOIT être dans H^f
                            if (!is_Hf[h_hebdo])
                            {
                                z[e][r][h].set(GRB_DoubleAttr_UB, 0.0);
                            }
                        }
                        else
                        {
                            // Si c'est une séance normal, elle DOIT être dans H^n
                            if (!is_Hn[h_hebdo])
                            {
                                z[e][r][h].set(GRB_DoubleAttr_UB, 0.0);
                            }
                        }
                    }
                }
            }

            // Un rendez-vous à la fois pour les professionnels
            for (int p = 0; p < nbPro; p++)
            {
                for (int h_glob = 0; h_glob < totalH; h_glob++)
                {
                    int h_rel = h_glob % nbCreneaux;
                    int s = h_glob / nbCreneaux;

                    // Nous ne créeons la contrainte que si le pro est potentiellement disponible
                    if (Hp[p][h_rel] == 1 || Hp_ADOS[p][h_rel] == 1)
                    {

                        GRBLinExpr exprPro = 0;

                        // Somme des x_{e,r,p,h} (le créneau actuel)
                        for (int e = 0; e < E; e++)
                        {
                            for (int r : parcoursComplet[e])
                            {
                                exprPro += x[e][r][p][h_glob];
                            }
                        }

                        // Somme des x_{e,r,p,h'} (les créneaux en conflit)
                        // On parcourt les h' relatifs définis dans ton JSON pour la ligne
                        // h_rel
                        for (int hp_rel : I_out[h_rel])
                        {
                            int hp_glob =
                                hp_rel + (s * nbCreneaux); // Nous restons dans la même semaine s

                            if (hp_glob < totalH)
                            {
                                for (int e = 0; e < E; e++)
                                {
                                    for (int r : parcoursComplet[e])
                                    {
                                        exprPro += x[e][r][p][hp_glob];
                                    }
                                }
                            }
                        }
                        string name =
                            "non_chevauch_P" + to_string(p) + "_H" + to_string(h_glob);
                        model.addConstr(exprPro <= 1, name);
                    }
                }
            }

            // Un rendez-vous à la fois pour les patients
            for (int e = 0; e < E; e++)
            {
                for (int h_glob = 0; h_glob < totalH; h_glob++)
                {
                    int h_rel = h_glob % nbCreneaux;
                    int s = h_glob / nbCreneaux;

                    GRBLinExpr exprEnfant = 0;  // Pour v_r <= 1 (0 ou 1)
                    GRBLinExpr exprParents = 0; // Pour v_r >= 1 (1 ou 2)

                    // Nous ajoutons les RDV du créneau h_glob actuel
                    for (int r : parcoursComplet[e])
                    {
                        int vr = presencePatientRDV[r];

                        if (vr <= 1)
                            exprEnfant += z[e][r][h_glob];
                        if (vr >= 1)
                            exprParents += z[e][r][h_glob];
                    }

                    // Nous ajoutons les RDV des créneaux h'_glob en conflit avec h_glob
                    for (int hp_rel : I_out[h_rel])
                    {
                        int hp_glob = hp_rel + (s * nbCreneaux);

                        if (hp_glob < totalH)
                        {
                            for (int r : parcoursComplet[e])
                            {
                                int vr = presencePatientRDV[r];

                                if (vr <= 1)
                                    exprEnfant += z[e][r][hp_glob];
                                if (vr >= 1)
                                    exprParents += z[e][r][hp_glob];
                            }
                        }
                    }

                    // Ajout des contraintes au modèle
                    model.addConstr(exprEnfant <= 1, "non_chevauch_Enfant_e" +
                                                         to_string(ordre[e]) + "_h" +
                                                         to_string(h_glob));
                    model.addConstr(exprParents <= 1, "non_chevauch_Parents_e" +
                                                          to_string(ordre[e]) + "_h" +
                                                          to_string(h_glob));
                }
            }

            // Bon nombre de professionnels par rendez-vous
            for (int e = 0; e < E; e++)
            {
                for (int r : parcoursComplet[e])
                {
                    if (r == r_ADOS)
                        continue;
                    vector<int> B_r;
                    if (r == rdvFinal[e])
                    {
                        // Si c'est la réunion finale, B_r devient B_e (les spécialités du patient)
                        B_r = specialitesPatient[e];
                    }
                    else
                    {
                        // Sinon, B_r reste les spécialités classiques du RDV
                        B_r = specialitesRDV[r];
                    }

                    // nous bouclons sur toutes les spécialités b appartenant à B_r
                    for (int b : B_r)
                    {
                        int nbRequis = 1; // Il faut 1 professionnel pour cette spécialité b

                        for (int h = 0; h < totalH; h++)
                        {
                            GRBLinExpr exprSpe = 0;
                            for (int p : proParSpecialite[b])
                            {
                                exprSpe += x[e][r][p][h];
                            }
                            model.addConstr(exprSpe == nbRequis * z[e][r][h],
                                            "spe_E" + to_string(ordre[e]) + "_R" + to_string(r) +
                                                "_B" + to_string(b) + "_H" + to_string(h));
                        }
                    }
                }
            }

            // Deux professionnels pour ADOS
            for (int e = 0; e < E; e++)
            {
                if (std::find(patientsAdos.begin(),
                              patientsAdos.end(),
                              ordre[e]) != patientsAdos.end())
                {
                    for (int h = 0; h < totalH; h++)
                    {
                        GRBLinExpr exprBinome = 0;
                        for (int p = 0; p < nbPro; p++)
                        {
                            exprBinome += x[e][r_ADOS][p][h];
                        }
                        model.addConstr(exprBinome == 2 * z[e][r_ADOS][h],
                                        "binome_ADOS_E" + to_string(ordre[e]) + "_H" + to_string(h));
                    }
                }
            }

            // Au moins un psychologue avec la compétence ADOS pour ADOS
            for (int e = 0; e < E; e++)
            {
                if (std::find(patientsAdos.begin(),
                              patientsAdos.end(),
                              ordre[e]) != patientsAdos.end())
                {
                    for (int h = 0; h < totalH; h++)
                    {
                        GRBLinExpr exprPsy = 0;
                        for (int p : proParSpecialite[0])
                        { // 0 est la psychologie
                            if (o[p][r_ADOS] == 1)
                            {
                                exprPsy += x[e][r_ADOS][p][h];
                            }
                        }
                        model.addConstr(exprPsy >= z[e][r_ADOS][h], "at_least_one_psy_ADOS_E" +
                                                                        to_string(ordre[e]) + "_H" +
                                                                        to_string(h));
                    }
                }
            }

            // Chaque patient possède un professionnel référent par spécialité
            for (int e = 0; e < E; e++)
            {
                for (int b : specialitesPatient[e])
                {
                    GRBLinExpr exprRef = 0;
                    for (int p : proParSpecialite[b])
                    {
                        exprRef += y[e][p];
                    }
                    string name = "unique_ref_E" + to_string(ordre[e]) + "_B" + to_string(b);
                    model.addConstr(exprRef == 1, name);
                }
            }

            // Le professionnel ne peut intervenir que si le rendez-vous existe
            for (int e = 0; e < E; e++)
            {
                for (int r : parcoursComplet[e])
                {
                    for (int h = 0; h < totalH; h++)
                    {
                        for (int p = 0; p < nbPro; p++)
                        {
                            // seulement si le pro est compétent pour r, petite optimisation
                            string name = "couplage_x_z_E" + to_string(ordre[e]) + "_R" +
                                          to_string(r) + "_P" + to_string(p) + "_H" +
                                          to_string(h);
                            model.addConstr(x[e][r][p][h] <= z[e][r][h], name);
                        }
                    }
                }
            }

            // Délais avant le rendez-vous final
            for (int e = 0; e < E; e++)
            {
                int rf = rdvFinal[e];

                // Calcul de l'instant T du RDV Final
                GRBLinExpr tempsFinal = 0;
                for (int h = 0; h < totalH; h++)
                {
                    tempsFinal += h * z[e][rf][h];
                }

                // Nous forçons chaque RDV du parcours initial à être avant
                for (int r_avant : parcoursPatient[e])
                {
                    GRBLinExpr tempsAvant = 0;
                    for (int h = 0; h < totalH; h++)
                    {
                        tempsAvant += h * z[e][r_avant][h];
                    }
                    string name = "final_after_r" + to_string(r_avant) + "_e" + to_string(ordre[e]);

                    // Au moins 1 semaine d'écart pour l'analyse des résultats.
                    model.addConstr(tempsAvant + nbCreneaux <= tempsFinal, name);
                }
            }

            // Linéarisation de End
            for (int e = 0; e < E; e++)
            {
                int rf = rdvFinal[e];
                GRBLinExpr tempsFinal = 0;

                for (int h = 0; h < totalH; h++)
                {
                    tempsFinal += h * z[e][rf][h];
                }
                string name = "def_cout_fin_e" + to_string(ordre[e]);
                model.addConstr(End[e] == tempsFinal, name);
            }

            // Le professionnel doit être présent à toutes les séances
            // où il est requis si il est affilié au patient.
            for (int e = 0; e < E; e++)
            {
                for (int p = 0; p < nbPro; p++)
                {
                    int b_p = specialitePro[p];

                    for (int r : parcoursComplet[e])
                    {
                        bool r_est_de_ma_specialite = false;

                        if (r == rdvFinal[e])
                        {
                            for (int b_pat : specialitesPatient[e])
                            {
                                if (b_pat == b_p)
                                    r_est_de_ma_specialite = true;
                            }
                        }
                        else
                        {
                            for (int r_liste : RDV_specialite[b_p])
                            {
                                if (r_liste == r)
                                    r_est_de_ma_specialite = true;
                            }
                        }

                        if (r != r_ADOS && r_est_de_ma_specialite)
                        {
                            for (int h = 0; h < totalH; h++)
                            {
                                string name = "ref_obligatoire_e" + to_string(ordre[e]) + "_p" +
                                              to_string(p) + "_r" + to_string(r) + "_h" +
                                              to_string(h);
                                model.addConstr(x[e][r][p][h] >= z[e][r][h] + y[e][p] - 1, name);
                            }
                        }
                    }
                }
            }

            // Le psychologue doit être présent à toutes les séances ADOS
            // où il est requis si il est affilié au patient.
            for (int e = 0; e < E; e++)
            {
                if (std::find(patientsAdos.begin(),
                              patientsAdos.end(),
                              ordre[e]) != patientsAdos.end())
                {
                    // nous bouclons sur les psychologues
                    for (int p : proParSpecialite[0])
                    {
                        for (int h = 0; h < totalH; h++)
                        {
                            string name = "cont_ados_e" + to_string(ordre[e]) + "_p" + to_string(p) + "_h" + to_string(h);
                            model.addConstr(x[e][r_ADOS][p][h] >= z[e][r_ADOS][h] + y[e][p] - 1, name);
                        }
                    }
                }
            }

            // Le psychologue doit pouvoir assurer ADOS pour suivre l'enfant.
            for (int e = 0; e < E; e++)
            {
                if (std::find(patientsAdos.begin(),
                              patientsAdos.end(),
                              ordre[e]) != patientsAdos.end())
                {
                    if (e >= E)
                        continue;
                    // nous bouclons sur les psychologues (Spécialité 0)
                    for (int p : proParSpecialite[0])
                    {
                        string name = "comp_ref_ados_e" + to_string(ordre[e]) + "_p" + to_string(p);
                        model.addConstr(y[e][p] <= o[p][r_ADOS], name);
                    }
                }
            }

            // Chaque professionnel doit avoir les bonnes compétences.
            for (int e = 0; e < E; e++)
            {
                for (int r : parcoursComplet[e])
                {
                    if (r == r_ADOS)
                        continue; // Hors ADOS

                    for (int p = 0; p < nbPro; p++)
                    {
                        if (o[p][r] == 0)
                        {
                            for (int h = 0; h < totalH; h++)
                            {
                                string name = "no_comp_e" + to_string(ordre[e]) + "_r" + to_string(r) +
                                              "_p" + to_string(p) + "_h" + to_string(h);
                                model.addConstr(x[e][r][p][h] == 0, name);
                            }
                        }
                    }
                }
            }

            // Fixé les dates de débuts
            for (int e = 0; e < E; e++)
            {
                for (int r : parcoursComplet[e])
                {
                    GRBLinExpr tempsDébut = 0;
                    for (int h = 0; h < totalH; h++)
                    {
                        tempsDébut += h * z[e][r][h];
                    }
                    string name = "def_debut_parcours_" + to_string(ordre[e]) + "_rdv_" + to_string(r);
                    model.addConstr(Start[e] <= tempsDébut, name);
                }
            }

            // Pas plus long que 16 semaines
            for (int e = 0; e < E; e++)
            {
                string name = "durée_totale_" + to_string(ordre[e]);
                model.addConstr(End[e] - Start[e] <= nbCreneaux * 16, name);
            }

            /* Lancement */

            model.set(GRB_DoubleParam_TimeLimit, params.time_limit);
            model.set(GRB_DoubleParam_MIPGap, 0.0);
            model.set(GRB_IntParam_Threads, 0); // nous laissons Gurobi tous les processeurs de la machine
            model.write("model.lp");
            model.optimize();

            for (int e = 0; e < E; e++)
            {
                for (int r : parcoursComplet[e])
                {
                    for (int p = 0; p < nbPro; p++)
                    {
                        for (int h = 0; h < totalH; h++)
                        {
                            if (x[e][r][p][h].get(GRB_DoubleAttr_X) > 0.5)
                                fixed_x[{e, r, p, h}] = 1;
                        }
                    }

                    for (int h = 0; h < totalH; h++)
                    {
                        if (z[e][r][h].get(GRB_DoubleAttr_X) > 0.5)
                            fixed_z[{e, r, h}] = 1;
                    }
                }

                for (int p = 0; p < nbPro; p++)
                {
                    if (y[e][p].get(GRB_DoubleAttr_X) > 0.5)
                        fixed_y[{e, p}] = 1;
                }
            }

            cout << "Batch '" << E << "/" << nbPatients << " patients' terminé." << endl;

            if (E >= nbPatients)
            {

                auto fin = std::chrono::high_resolution_clock::now();

                std::chrono::duration<double> duree = fin - debut;

                /* Résultats*/

                // Ouverture du fichier de sortie
                ofstream outfile(params.outfilename + ".txt");
                if (!outfile.is_open())
                {
                    cerr << "Erreur : impossible d'ouvrir le fichier " << params.outfilename
                         << " pour l'écriture." << endl;
                    exit(EXIT_FAILURE);
                }

                int status = model.get(GRB_IntAttr_Status);

                if (status == GRB_OPTIMAL ||
                    (status == GRB_TIME_LIMIT && model.get(GRB_IntAttr_SolCount) > 0))
                {

                    double runtime = duree.count();

                    // Notification sur la console
                    if (status == GRB_TIME_LIMIT)
                    {
                        cout << "Temps limite atteint, écriture de la solution intermédiaire "
                                "dans "
                             << params.outfilename << endl;
                        double gap = model.get(GRB_DoubleAttr_MIPGap);
                        outfile << "Qualité de la solution (Gap) : " << gap * 100 << "%"
                                << endl;
                    }
                    else
                    {
                        cout << "Solution optimale trouvée en " << runtime
                             << " secondes. Écriture dans " << params.outfilename << endl;
                    }

                    // Écriture de l'en-tête dans le fichier
                    outfile << (status == GRB_TIME_LIMIT
                                    ? "--- SOLUTION INTERMÉDIAIRE (Temps limite) ---"
                                    : "=== PLANNING OPTIMAL TROUVÉ ===")
                            << endl;
                    outfile << "Temps de résolution : " << runtime << " secondes" << endl;
                    outfile << "Horizon : " << params.nb_week << " semaines (" << totalH
                            << " créneaux globaux)" << endl;

                    outfile << "Borne primale : " << model.get(GRB_DoubleAttr_ObjVal) << endl;
                    outfile << "Borne duale : " << model.get(GRB_DoubleAttr_ObjBound) << endl;

                    for (int p = 0; p < nbPro; p++)
                    {
                        outfile << "\n--------------------------------------------------"
                                << endl;
                        outfile << "EMPLOI DU TEMPS DU PROFESSIONNEL " << p << " (Spécialité "
                                << specialitePro[p] << ")" << endl;
                        outfile << "--------------------------------------------------" << endl;

                        bool aDesRDV = false;
                        for (int h = 0; h < totalH; h++)
                        {
                            for (int e = 0; e < nbPatients; e++)
                            {
                                for (int r : parcoursComplet[e])
                                {
                                    // On utilise une petite marge pour les variables binaires
                                    if (x[e][r][p][h].get(GRB_DoubleAttr_X) > 0.5)
                                    {
                                        aDesRDV = true;

                                        int numSemaine = (h / nbCreneaux);
                                        int h_hebdo = h % nbCreneaux;

                                        outfile << "[Semaine " << numSemaine << "] Créneau " << h_hebdo
                                                << " : Patient " << ordre[e] + 1 << " - RDV: " << nomRDV[r];

                                        // AJOUT POUR DÉTECTER LE CRÉNEAU RÉEL DE RATTACHEMENT (ADOS)
                                        if (r == r_ADOS && Hp[p][h_hebdo] == 0 &&
                                            Hp_ADOS[p][h_hebdo] == 1)
                                        {
                                            int creneau_rattachement = -1;

                                            // nous regardons si son créneau habituel est juste avant
                                            if (h_hebdo > 0 && Hp[p][h_hebdo - 1] == 1)
                                            {
                                                creneau_rattachement = h_hebdo - 1;
                                            }
                                            // Sinon, nous regardons s'il est juste après
                                            else if (h_hebdo < nbCreneaux - 1 &&
                                                     Hp[p][h_hebdo + 1] == 1)
                                            {
                                                creneau_rattachement = h_hebdo + 1;
                                            }
                                            if (creneau_rattachement != -1)
                                            {
                                                outfile
                                                    << " (Marge utilisée autour de son créneau habituel "
                                                    << creneau_rattachement << ")";
                                            }
                                            else
                                            {
                                                outfile << " (Créneau exceptionnel ADOS)";
                                            }
                                        }
                                        // -------------------------------------------------------------------

                                        outfile << endl;
                                    }
                                }
                            }
                        }
                        if (!aDesRDV)
                        {
                            outfile << "  Aucun rendez-vous affecté." << endl;
                        }
                    }

                    // Ajout des dates de fin Ce dans le fichier également
                    outfile << "\n=== DATES DE FIN DES PARCOURS (Ce) ===" << endl;
                    for (int e = 0; e < nbPatients; e++)
                    {
                        double finRealisee = End[e].get(GRB_DoubleAttr_X);
                        outfile << "Patient " << ordre[e] + 1 << " termine au créneau global "
                                << finRealisee << " (Semaine "
                                << ((int)finRealisee / nbCreneaux) << ")" << endl;
                    }
                }
                else if (status == GRB_INFEASIBLE)
                {
                    cout << " Infeasible" << endl;
                }
                else if (status == GRB_TIME_LIMIT)
                {
                    int solCount = model.get(GRB_IntAttr_SolCount);
                    outfile << "Temps limite atteint sans solution. SolCount: " << solCount
                            << endl;
                    cout << "ÉCHEC : Temps limite atteint sans solution." << endl;
                }
                else
                {
                    outfile << "Le solveur s'est arrêté avec le statut : " << status << endl;
                }

                outfile.close(); // Important : fermer le fichier

                // On crée le JSON uniquement si on a une solution valide
                if (status == GRB_OPTIMAL ||
                    (status == GRB_TIME_LIMIT && model.get(GRB_IntAttr_SolCount) > 0))
                {

                    std::chrono::duration<double> duree = fin - debut;

                    ofstream jsonfile(params.outfilename + ".json");
                    if (!jsonfile.is_open())
                    {
                        cerr << "Erreur : impossible d'ouvrir le fichier JSON." << endl;
                        exit(EXIT_FAILURE);
                    }

                    json x_result;
                    x_result["EdT"] = json::array();
                    x_result["Pro"] = json::array();

                    for (int p = 0; p < nbPro; ++p)
                    {
                        json pro;
                        pro["specialite"] = specialitePro[p];
                        // On crée un tableau JSON pour stocker les IDs des patients
                        pro["referent_pour"] = json::array();

                        for (int e = 0; e < nbPatients; ++e)
                        {
                            // Si le pro p est le référent du patient e
                            if (y[e][p].get(GRB_DoubleAttr_X) > 0.5)
                            {
                                pro["referent_pour"].push_back(ordre[e]);
                            }
                        }
                        x_result["Pro"].push_back(pro);

                        x_result["EdT"].push_back(json::array());

                        for (int n = 0; n < params.nb_week; ++n)
                        {
                            x_result["EdT"][p].push_back(json::array());

                            for (int h = 0; h < nbCreneaux; ++h)
                            {
                                x_result["EdT"][p][n].push_back(json::array());

                                int real_h = n * nbCreneaux + h;

                                for (int e = 0; e < nbPatients; e++)
                                {
                                    for (int r : parcoursComplet[e])
                                    {
                                        if (x[e][r][p][real_h].get(GRB_DoubleAttr_X) > 0.5)
                                        {
                                            json rdv;
                                            rdv["patient"] = ordre[e];
                                            rdv["rdv"] = r;
                                            x_result["EdT"][p][n][h].push_back(rdv);
                                        }
                                    }
                                }
                            }
                        }
                    }

                    x_result["Fin_Parcours"] = json::array();

                    for (int e = 0; e < nbPatients; e++)
                    {
                        json fin;
                        double finRealisee = End[e].get(GRB_DoubleAttr_X);

                        fin["patient"] = ordre[e];
                        fin["creneau_global"] = finRealisee;
                        fin["semaine"] = ((int)finRealisee / nbCreneaux);
                        fin["creneau"] = ((int)finRealisee % nbCreneaux);

                        x_result["Fin_Parcours"].push_back(fin);
                    }

                    jsonfile << x_result.dump(4);
                    jsonfile.close();
                    cout << "Export JSON terminé avec succès." << endl;

                    Result result;
                    result.primal = model.get(GRB_DoubleAttr_ObjVal);
                    result.dual = model.get(GRB_DoubleAttr_ObjBound);
                    result.time = duree.count();

                    return result;
                }

                break;
            }
        }
    }
    catch (GRBException &e)
    {
        cout << "Erreur Gurobi: " << e.getMessage() << endl;
    }
    catch (const std::exception &e)
    {
        cout << "Erreur Standard C++: " << e.what() << endl;
    }
    catch (...)
    {
        cout << "Erreur inconnue." << endl;
    }

    Result result;
    result.primal = 0.0;
    result.dual = 0.0;
    result.time = 0.0;

    return result;
}