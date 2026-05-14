#include "gurobi_c++.h"
#include "model.h"
#include "read.hpp"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <vector>
using namespace std;

Result solve(const Params &params) {
  Result res;
  res.obj = -1.0;
  res.bound = -1.0;
  res.time = 0.0;

  // Déballage de 'params'
  string filename = params.filename;
  string outfilename = params.outfilename;
  int N = params.N;
  int function_objectif = params.function_objectif;
  int batch_size = params.batch_size;

  json data = read(filename);
  cout << "Nombre de semaines : " << N << endl;

  try {
    GRBEnv env = GRBEnv(true);
    env.start();
    /* On récupère les données */
    int nbSpecialites = data["NombreSpécialité"].get<int>();
    int nbPro = data["NombreProfessionnel"].get<int>();
    int nbPatients = data["NombrePatient"].get<int>();
    int nbCreneaux = data["NombreCréneaux"].get<int>();
    int nbTypesRDV = data["NombreTypeRDV"].get<int>();
    int totalH = nbCreneaux * N;
    // Créneaux
    vector<int> H = data["Créneaux"].get<vector<int>>();
    vector<int> H_f_data = data["CréneauxFinaux"].get<vector<int>>();
    vector<int> H_n_data = data["CréneauxNormaux"].get<vector<int>>();

    // Création de masques booléens (O(1) pour la vérification)
    vector<bool> is_Hf(nbCreneaux, false);
    for (int h : H_f_data) {
      is_Hf[h] = true;
    }

    vector<bool> is_Hn(nbCreneaux, false);
    for (int h : H_n_data) {
      is_Hn[h] = true;
    }

    // Types de rdv
    vector<string> nomRDV(nbTypesRDV);
    vector<int> nbProRDV(nbTypesRDV);
    vector<vector<int>> specialitesRDV(nbTypesRDV);
    vector<int> multipliciteRDV(nbTypesRDV);
    vector<int> presencePatientRDV(nbTypesRDV);

    for (int r = 0; r < nbTypesRDV; r++) {
      auto &rdv = data["TypeRDV"][r];

      nomRDV[r] = rdv["Nom"].get<string>();
      nbProRDV[r] = rdv["NbProfessionnels"].get<int>();
      specialitesRDV[r] = rdv["SpécialitésNécessaires"].get<vector<int>>();
      multipliciteRDV[r] = rdv["Multiplicité"].get<int>();
      presencePatientRDV[r] = rdv["Patient"].get<int>();
    }

    // Rdv associés à chaque spécialité
    vector<vector<int>> RDV_specialite =
        data["RDVSpécialité"].get<vector<vector<int>>>();

    // Professionnels
    vector<int> specialitePro(nbPro);
    vector<vector<int>> dispoPro(nbPro);
    vector<vector<int>> competencesPro(nbPro);
    vector<vector<int>> dispoProADOS(nbPro);
    vector<vector<int>> Indisponibilité(nbPro);

    for (int p = 0; p < nbPro; p++) {
      auto &pro = data["Professionnels"][p];
      specialitePro[p] = pro["Spécialité"].get<int>();
      dispoPro[p] = pro["Disponibilité"].get<vector<int>>();
      competencesPro[p] = pro["Compétences"].get<vector<int>>();
      dispoProADOS[p] = pro.value("DisponibilitéADOS", vector<int>{});
      Indisponibilité[p] = pro.value("Indisponibilité", vector<int>{});
    }

    // Professionnels par spécialité
    vector<vector<int>> proParSpecialite =
        data["ProfessionnelsSpécialité"].get<vector<vector<int>>>();

    vector<int> nbProParSpecialite =
        data["NbProfessionnelsSpécialité"].get<vector<int>>();

    // Patients
    // On ne tient pas en compte la date car pas besoin dans le modèle
    // (ils sont classés par ordre d'arrivée donc ordre respecté)
    vector<vector<int>> parcoursPatient(nbPatients);
    vector<vector<pair<int, int>>> precedence(nbPatients);
    vector<int> rdvFinal(nbPatients);
    vector<vector<int>> specialitesPatient(nbPatients);
    vector<int> nbRDV(nbPatients);

    for (int e = 0; e < nbPatients; e++) {
      auto &pat = data["Patients"][e];

      nbRDV[e] = pat["NbRDV"].get<int>();
      parcoursPatient[e] = pat["Parcours"].get<vector<int>>();
      rdvFinal[e] = pat["RendezVousFinal"].get<int>();
      specialitesPatient[e] = pat["SpécialitésNécessaires"].get<vector<int>>();

      // précédence
      if (pat.contains("Précédence")) {
        for (auto &pr : pat["Précédence"]) {
          precedence[e].push_back({pr[0], pr[1]});
        }
      }
    }

    // Patients ADOS
    int nbPatientsAdos = data["NbPatientAdos"].get<int>();
    vector<int> patientsAdos = data["PatientADOS"].get<vector<int>>();

    // H_p
    vector<vector<int>> H_p(nbPro, vector<int>(nbCreneaux, 0));
    for (int p = 0; p < nbPro; p++) {
      for (int h : dispoPro[p]) {
        H_p[p][h] = 1;
      }
    }

    // o_p,r
    vector<vector<int>> o(nbPro, vector<int>(nbTypesRDV, 0));
    for (int p = 0; p < nbPro; p++) {
      for (int r : competencesPro[p]) {
        o[p][r] = 1;
      }
    }

    // P_psycholo
    vector<int> P_psy;
    for (int p = 0; p < nbPro; p++) {
      if (specialitePro[p] == 0) {
        P_psy.push_back(p);
      }
    }

    // indice ADOS
    int r_ADOS = -1;
    for (int r = 0; r < nbTypesRDV; r++) {
      if (nomRDV[r] == "ADOS") {
        r_ADOS = r;
        break;
      }
    }

    // Lecture des Conflits (I)
    vector<vector<int>> I_out = data["Conflits"].get<vector<vector<int>>>();

    // On prépare un parcours complet pour chaque patient (Parcours + Final)
    vector<vector<int>> parcoursComplet(nbPatients);
    for (int e = 0; e < nbPatients; e++) {
      parcoursComplet[e] = parcoursPatient[e];   // On copie le parcours
      parcoursComplet[e].push_back(rdvFinal[e]); // On ajoute le final à la fin
    }

    // Matrices binaires pour un accès rapide
    vector<vector<int>> Hp(nbPro, vector<int>(nbCreneaux, 0));
    vector<vector<int>> Hp_ADOS(nbPro, vector<int>(nbCreneaux, 0));

    for (int p = 0; p < nbPro; p++) {
      for (int h : dispoPro[p]) {
        Hp[p][h] = 1;
      }
      for (int h : dispoProADOS[p]) {
        Hp_ADOS[p][h] = 1;
      }
    }

    map<tuple<int, int, int, int>, int> fixed_x;
    map<tuple<int, int, int>, int> fixed_z;
    map<tuple<int, int>, int> fixed_y;

    // Lecture du warm start sauvegardé (s'il existe)
    // On extrait juste le nom du fichier d'entrée (sans le dossier "data/")
    size_t lastSlash = filename.find_last_of("/\\");
    string inputName =
        (lastSlash != string::npos) ? filename.substr(lastSlash + 1) : filename;

    // On construit un nom de cache spécifique
    string nomFichierWarmStart =
        outfilename + "_warmstart_" + inputName + "_" + to_string(nbPatients) +
        "pat_" + to_string(N) + "sem_" + "obj" + to_string(function_objectif) +
        "_" + "batch" + to_string(batch_size) + ".json";
    bool skipPhase1 = false;
    double tempsTotalPhase1 = 0.0;
    
    if (params.batch_size == 0) {
        skipPhase1 = true;
        cout << "Phase 1 ignorée : Lancement direct de l'optimisation globale sur les 30 patients." << endl;
    }

    ifstream checkWarmStart(nomFichierWarmStart);
    if (checkWarmStart.good()) {
      cout << "Cache trouvé ! Chargement de la solution heuristique depuis "
           << nomFichierWarmStart << "..." << endl;
      json cacheData;
      checkWarmStart >> cacheData;
      checkWarmStart.close();

      // On reconstruit nos listes de variables fixées
      for (auto &item : cacheData["fixed_x"]) {
        fixed_x[{item[0], item[1], item[2], item[3]}] = 1;
      }
      for (auto &item : cacheData["fixed_z"]) {
        fixed_z[{item[0], item[1], item[2]}] = 1;
      }
      for (auto &item : cacheData["fixed_y"]) {
        fixed_y[{item[0], item[1]}] = 1;
      }

      // On récupère le temps qu'avait pris la Phase 1
      tempsTotalPhase1 = cacheData["tempsTotalPhase1"].get<double>();

      skipPhase1 = true; // On indique qu'on peut sauter la Phase 1 !
    }

    // ==========================================================
    // PHASE 1 : CONSTRUCTION DE LA SOLUTION INITIALE PAR BATCH
    // ==========================================================
    if (!skipPhase1) {
      tempsTotalPhase1 = 0.0; // Compteur de temps pour l'heuristique
      for (int end = batch_size;; end += batch_size) {
        int E = min(end, nbPatients);
        GRBModel model = GRBModel(env);

        /* Variables */

        // x[e][r][p][h]
        vector<vector<vector<vector<GRBVar>>>> x(
            E, vector<vector<vector<GRBVar>>>(
                   nbTypesRDV,
                   vector<vector<GRBVar>>(nbPro, vector<GRBVar>(totalH))));

        for (int e = 0; e < E; e++) {
          for (int r : parcoursComplet[e]) {
            for (int p = 0; p < nbPro; p++) {
              for (int h = 0; h < totalH; h++) {
                string name = "x_" + to_string(e) + "_" + to_string(r) + "_" +
                              to_string(p) + "_" + to_string(h);

                x[e][r][p][h] = model.addVar(0, 1, 0, GRB_BINARY, name);

                auto key = make_tuple(e, r, p, h);
                if (fixed_x.count(key)) {
                  x[e][r][p][h].set(GRB_DoubleAttr_LB, 1);
                  x[e][r][p][h].set(GRB_DoubleAttr_UB, 1);
                }
              }
            }
          }
        }

        // z[e][r][h]
        vector<vector<vector<GRBVar>>> z(
            E, vector<vector<GRBVar>>(nbTypesRDV, vector<GRBVar>(totalH)));

        for (int e = 0; e < E; e++) {
          for (int r : parcoursComplet[e]) {
            for (int h = 0; h < totalH; h++) {
              string name =
                  "z_" + to_string(e) + "_" + to_string(r) + "_" + to_string(h);

              z[e][r][h] = model.addVar(0, 1, 0, GRB_BINARY, name);

              auto key = make_tuple(e, r, h);
              if (fixed_z.count(key)) {
                z[e][r][h].set(GRB_DoubleAttr_LB, 1);
                z[e][r][h].set(GRB_DoubleAttr_UB, 1);
              }
            }
          }
        }

        // y[e][p]
        vector<vector<GRBVar>> y(E, vector<GRBVar>(nbPro));

        for (int e = 0; e < E; e++) {
          for (int p = 0; p < nbPro; p++) {
            string name = "y_" + to_string(e) + "_" + to_string(p);

            y[e][p] = model.addVar(0, 1, 0, GRB_BINARY, name);

            auto key = make_tuple(e, p);
            if (fixed_y.count(key)) {
              y[e][p].set(GRB_DoubleAttr_LB, 1);
              y[e][p].set(GRB_DoubleAttr_UB, 1);
            }
          }
        }

        vector<GRBVar> Start(E);
        vector<GRBVar> End(E);

        for (int e = 0; e < E; e++) {
          string name = "Start_" + to_string(e);
          Start[e] = model.addVar(0, nbCreneaux * N + 1, 0, GRB_INTEGER, name);

          string name2 = "End_" + to_string(e);
          End[e] = model.addVar(0, nbCreneaux * N + 1, 0, GRB_INTEGER, name2);
        }

        GRBVar Final_End =
            model.addVar(0, nbCreneaux * N + 1, 0, GRB_INTEGER, "Final_end");

        /* Objectif */
        if (function_objectif == 0) {
          for (int e = 0; e < E; e++)
            obj_expr += End_global[e];
          global_model.setObjective(obj_expr, GRB_MINIMIZE);
        } else {
          obj_expr = Final_End_global;
          global_model.setObjective(obj_expr, GRB_MINIMIZE);
        } 

        /* Contraintes */

        // Linéarisation de Final_End
        for (int e = 0; e < E; e++) {
          model.addConstr(End[e] <= Final_End, "Final_après_" + to_string(e));
        }

        // Multiplicité
        for (int e = 0; e < E; e++) {
          for (int r : parcoursComplet[e]) {
            GRBLinExpr expr = 0;
            for (int h = 0; h < totalH; h++) {
              expr += z[e][r][h];
            }
            model.addConstr(expr == multipliciteRDV[r],
                            "pres_e" + to_string(e) + "_r" + to_string(r));
          }
        }

        // Indisponibilité des professionnels
        for (int e = 0; e < E; e++) {
          for (int r : parcoursComplet[e]) {
            for (int p = 0; p < nbPro; p++) {
              for (int h : Indisponibilité[p]) {
                x[e][r][p][h].set(GRB_DoubleAttr_UB, 0.0);
              }

              for (int h = 0; h < totalH; h++) {
                int h_rel = h % nbCreneaux;

                if (r == r_ADOS) {
                  if (Hp_ADOS[p][h_rel] == 0) {
                    x[e][r][p][h].set(GRB_DoubleAttr_UB, 0.0);
                  }
                } else {
                  if (Hp[p][h_rel] == 0) {
                    x[e][r][p][h].set(GRB_DoubleAttr_UB, 0.0);
                  }
                }
              }
            }
          }
        }

        // Bon type de rendez-vous à la bonne horaire
        for (int e = 0; e < E; e++) {
          int rf = rdvFinal[e];

          for (int r : parcoursComplet[e]) {
            for (int h = 0; h < totalH; h++) {
              int h_hebdo = h % nbCreneaux;

              if (r == rf) {
                if (!is_Hf[h_hebdo]) {
                  z[e][r][h].set(GRB_DoubleAttr_UB, 0.0);
                }
              } else {
                if (!is_Hn[h_hebdo]) {
                  z[e][r][h].set(GRB_DoubleAttr_UB, 0.0);
                }
              }
            }
          }
        }

        // Un rendez-vous à la fois pour les professionnels
        for (int p = 0; p < nbPro; p++) {
          for (int h_glob = 0; h_glob < totalH; h_glob++) {
            int h_rel = h_glob % nbCreneaux;
            int s = h_glob / nbCreneaux;

            if (Hp[p][h_rel] == 1 || Hp_ADOS[p][h_rel] == 1) {
              GRBLinExpr exprPro = 0;

              for (int e = 0; e < E; e++) {
                for (int r : parcoursComplet[e]) {
                  exprPro += x[e][r][p][h_glob];
                }
              }

              for (int hp_rel : I_out[h_rel]) {
                int hp_glob = hp_rel + (s * nbCreneaux);

                if (hp_glob < totalH) {
                  for (int e = 0; e < E; e++) {
                    for (int r : parcoursComplet[e]) {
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
        for (int e = 0; e < E; e++) {
          for (int h_glob = 0; h_glob < totalH; h_glob++) {
            int h_rel = h_glob % nbCreneaux;
            int s = h_glob / nbCreneaux;

            GRBLinExpr exprEnfant = 0;
            GRBLinExpr exprParents = 0;

            for (int r : parcoursComplet[e]) {
              int vr = presencePatientRDV[r];
              if (vr <= 1)
                exprEnfant += z[e][r][h_glob];
              if (vr >= 1)
                exprParents += z[e][r][h_glob];
            }

            for (int hp_rel : I_out[h_rel]) {
              int hp_glob = hp_rel + (s * nbCreneaux);

              if (hp_glob < totalH) {
                for (int r : parcoursComplet[e]) {
                  int vr = presencePatientRDV[r];

                  if (vr <= 1)
                    exprEnfant += z[e][r][hp_glob];
                  if (vr >= 1)
                    exprParents += z[e][r][hp_glob];
                }
              }
            }

            model.addConstr(exprEnfant <= 1, "non_chevauch_Enfant_e" +
                                                 to_string(e) + "_h" +
                                                 to_string(h_glob));
            model.addConstr(exprParents <= 1, "non_chevauch_Parents_e" +
                                                  to_string(e) + "_h" +
                                                  to_string(h_glob));
          }
        }

        // Bon nombre de professionnels par rendez-vous
        for (int e = 0; e < E; e++) {
          for (int r : parcoursComplet[e]) {
            if (r == r_ADOS)
              continue;
            vector<int> B_r;
            if (r == rdvFinal[e]) {
              B_r = specialitesPatient[e];
            } else {
              B_r = specialitesRDV[r];
            }

            for (int b : B_r) {
              int nbRequis = 1;

              for (int h = 0; h < totalH; h++) {
                GRBLinExpr exprSpe = 0;
                for (int p : proParSpecialite[b]) {
                  exprSpe += x[e][r][p][h];
                }
                model.addConstr(exprSpe == nbRequis * z[e][r][h],
                                "spe_E" + to_string(e) + "_R" + to_string(r) +
                                    "_B" + to_string(b) + "_H" + to_string(h));
              }
            }
          }
        }

        // Deux professionnels pour ADOS
        for (int e : patientsAdos) {
          if (e >= E)
            continue;
          for (int h = 0; h < totalH; h++) {
            GRBLinExpr exprBinome = 0;
            for (int p = 0; p < nbPro; p++) {
              exprBinome += x[e][r_ADOS][p][h];
            }
            model.addConstr(exprBinome == 2 * z[e][r_ADOS][h],
                            "binome_ADOS_E" + to_string(e) + "_H" +
                                to_string(h));
          }
        }

        // Au moins un psychologue avec la compétence ADOS pour ADOS
        for (int e : patientsAdos) {
          if (e >= E)
            continue;
          for (int h = 0; h < totalH; h++) {
            GRBLinExpr exprPsy = 0;
            for (int p : proParSpecialite[0]) {
              if (o[p][r_ADOS] == 1) {
                exprPsy += x[e][r_ADOS][p][h];
              }
            }
            model.addConstr(exprPsy >= z[e][r_ADOS][h],
                            "at_least_one_psy_ADOS_E" + to_string(e) + "_H" +
                                to_string(h));
          }
        }

        // Chaque patient possède un professionnel référent par spécialité
        for (int e = 0; e < E; e++) {
          for (int b : specialitesPatient[e]) {
            GRBLinExpr exprRef = 0;
            for (int p : proParSpecialite[b]) {
              exprRef += y[e][p];
            }
            string name = "unique_ref_E" + to_string(e) + "_B" + to_string(b);
            model.addConstr(exprRef == 1, name);
          }
        }

        // Le professionnel ne peut intervenir que si le rendez-vous existe
        for (int e = 0; e < E; e++) {
          for (int r : parcoursComplet[e]) {
            for (int h = 0; h < totalH; h++) {
              for (int p = 0; p < nbPro; p++) {
                string name = "couplage_x_z_E" + to_string(e) + "_R" +
                              to_string(r) + "_P" + to_string(p) + "_H" +
                              to_string(h);
                model.addConstr(x[e][r][p][h] <= z[e][r][h], name);
              }
            }
          }
        }

        // Délais avant le rendez-vous final
        for (int e = 0; e < E; e++) {
          int rf = rdvFinal[e];

          GRBLinExpr tempsFinal = 0;
          for (int h = 0; h < totalH; h++) {
            tempsFinal += h * z[e][rf][h];
          }

          for (int r_avant : parcoursPatient[e]) {
            GRBLinExpr tempsAvant = 0;
            for (int h = 0; h < totalH; h++) {
              tempsAvant += h * z[e][r_avant][h];
            }
            string name =
                "final_after_r" + to_string(r_avant) + "_e" + to_string(e);
            model.addConstr(tempsAvant + nbCreneaux <= tempsFinal, name);
          }
        }

        // Linéarisation de End
        for (int e = 0; e < E; e++) {
          int rf = rdvFinal[e];
          GRBLinExpr tempsFinal = 0;

          for (int h = 0; h < totalH; h++) {
            tempsFinal += h * z[e][rf][h];
          }
          string name = "def_cout_fin_e" + to_string(e);
          model.addConstr(End[e] == tempsFinal, name);
        }

        // Le professionnel doit être présent à tous les rendez-vous
        // où il est requis si il est affilié au patient.
        for (int e = 0; e < E; e++) {
          for (int p = 0; p < nbPro; p++) {
            int b_p = specialitePro[p];

            for (int r : parcoursComplet[e]) {
              bool r_est_de_ma_specialite = false;

              if (r == rdvFinal[e]) {
                for (int b_pat : specialitesPatient[e]) {
                  if (b_pat == b_p)
                    r_est_de_ma_specialite = true;
                }
              } else {
                for (int r_liste : RDV_specialite[b_p]) {
                  if (r_liste == r)
                    r_est_de_ma_specialite = true;
                }
              }

              if (r != r_ADOS && r_est_de_ma_specialite) {
                for (int h = 0; h < totalH; h++) {
                  string name = "ref_obligatoire_e" + to_string(e) + "_p" +
                                to_string(p) + "_r" + to_string(r) + "_h" +
                                to_string(h);
                  model.addConstr(x[e][r][p][h] >= z[e][r][h] + y[e][p] - 1,
                                  name);
                }
              }
            }
          }
        }

        // Le psychologue doit être présent à tous les rendez-vous ADOS
        for (int e : patientsAdos) {
          if (e >= E)
            continue;
          for (int p : proParSpecialite[0]) {
            for (int h = 0; h < totalH; h++) {
              string name = "cont_ados_e" + to_string(e) + "_p" + to_string(p) +
                            "_h" + to_string(h);
              model.addConstr(
                  x[e][r_ADOS][p][h] >= z[e][r_ADOS][h] + y[e][p] - 1, name);
            }
          }
        }

        // Le psychologue doit pouvoir assurer ADOS pour suivre l'enfant.
        for (int e : patientsAdos) {
          if (e >= E)
            continue;
          for (int p : proParSpecialite[0]) {
            string name =
                "comp_ref_ados_e" + to_string(e) + "_p" + to_string(p);
            model.addConstr(y[e][p] <= o[p][r_ADOS], name);
          }
        }

        // Chaque professionnel doit avoir les bonnes compétences.
        for (int e = 0; e < E; e++) {
          for (int r : parcoursComplet[e]) {
            if (r == r_ADOS)
              continue;

            for (int p = 0; p < nbPro; p++) {
              if (o[p][r] == 0) {
                for (int h = 0; h < totalH; h++) {
                  string name = "no_comp_e" + to_string(e) + "_r" +
                                to_string(r) + "_p" + to_string(p) + "_h" +
                                to_string(h);
                  model.addConstr(x[e][r][p][h] == 0, name);
                }
              }
            }
          }
        }

        // Fixé les dates de débuts
        for (int e = 0; e < E; e++) {
          for (int r : parcoursComplet[e]) {
            GRBLinExpr tempsDébut = 0;
            for (int h = 0; h < totalH; h++) {
              tempsDébut += h * z[e][r][h];
            }
            string name = "def_debut_parcours_" + to_string(e);
            model.addConstr(Start[e] <= tempsDébut, name);
          }
        }

        // Pas plus que 16 semaines
        for (int e = 0; e < E; e++) {
          string name = "durée_totale_" + to_string(e);
          model.addConstr(End[e] - Start[e] <= nbCreneaux * 16, name);
        }

        /* Lancement */
        model.set(GRB_DoubleParam_TimeLimit, 900.0); // 15 min max par batch
        // model.set(GRB_DoubleParam_MIPGap, mipGap);
        model.set(
            GRB_DoubleParam_MIPGap,
            0.0); // les batchs car petits, vont à l'optimalité tout le temps
        model.set(GRB_IntParam_Threads, 0);
        // On écrit le .lp seulement à la dernière étape (ou jamais pendant les
        // batchs) pour ne pas ralentir

        model.optimize();
        // On ajoute le temps pris par ce batch
        tempsTotalPhase1 += model.get(GRB_DoubleAttr_Runtime);
        int status = model.get(GRB_IntAttr_Status);
        if (status == GRB_INFEASIBLE) {
          cout << "L'heuristique bloque au patient " << E << " (Horizon de "
               << N << " semaines trop court pour le mode glouton)." << endl;
          cout << "Sauvetage : On transmet le planning partiel des patients "
                  "précédents à la Phase 2"
               << endl;
          break; // On quitte la boucle de la Phase 1 sans crasher.
        }

        // SAUVEGARDE DES SOLUTIONS POUR LE WARM START
        for (int e = 0; e < E; e++) {
          for (int r : parcoursComplet[e]) {
            for (int p = 0; p < nbPro; p++) {
              for (int h = 0; h < totalH; h++) {
                if (x[e][r][p][h].get(GRB_DoubleAttr_X) > 0.5)
                  fixed_x[{e, r, p, h}] = 1;
              }
            }

            for (int h = 0; h < totalH; h++) {
              if (z[e][r][h].get(GRB_DoubleAttr_X) > 0.5)
                fixed_z[{e, r, h}] = 1;
            }
          }

          for (int p = 0; p < nbPro; p++) {
            if (y[e][p].get(GRB_DoubleAttr_X) > 0.5)
              fixed_y[{e, p}] = 1;
          }
        }

        cout << "Batch jusqu'à patient " << E << " terminé." << endl;

        if (E >= nbPatients) {
          break; // FIN DE LA PHASE 1. On quitte la boucle.
        }
      }

      // On a fini de calculer la Phase 1, on la sauvegarde pour la prochaine
      // fois !
      cout << "Sauvegarde de l'heuristique dans " << nomFichierWarmStart
           << "..." << endl;
      json cacheData;
      cacheData["tempsTotalPhase1"] = tempsTotalPhase1;
      cacheData["fixed_x"] = json::array();
      cacheData["fixed_z"] = json::array();
      cacheData["fixed_y"] = json::array();

      for (auto const &[key, val] : fixed_x) {
        cacheData["fixed_x"].push_back(
            {get<0>(key), get<1>(key), get<2>(key), get<3>(key)});
      }
      for (auto const &[key, val] : fixed_z) {
        cacheData["fixed_z"].push_back({get<0>(key), get<1>(key), get<2>(key)});
      }
      for (auto const &[key, val] : fixed_y) {
        cacheData["fixed_y"].push_back({get<0>(key), get<1>(key)});
      }

      ofstream outfileWarmStart(nomFichierWarmStart);
      outfileWarmStart << cacheData.dump(4);
      outfileWarmStart.close();
    }

    // ==========================================================
    // PHASE 2 : OPTIMISATION GLOBALE AVEC WARM START
    // ==========================================================
    cout << "\nDébut de l'optimisation globale avec Warm Start..." << endl;

    GRBModel global_model = GRBModel(env);
    int E = nbPatients;

    /* Variables du modèle global */

    // x_global[e][r][p][h]
    vector<vector<vector<vector<GRBVar>>>> x_global(
        E,
        vector<vector<vector<GRBVar>>>(
            nbTypesRDV, vector<vector<GRBVar>>(nbPro, vector<GRBVar>(totalH))));

    for (int e = 0; e < E; e++) {
      for (int r : parcoursComplet[e]) {
        for (int p = 0; p < nbPro; p++) {
          for (int h = 0; h < totalH; h++) {
            string name = "xg_" + to_string(e) + "_" + to_string(r) + "_" +
                          to_string(p) + "_" + to_string(h);
            x_global[e][r][p][h] =
                global_model.addVar(0, 1, 0, GRB_BINARY, name);

            // INJECTION DU WARM START ICI
            auto key = make_tuple(e, r, p, h);
            if (fixed_x.count(key)) {
              x_global[e][r][p][h].set(GRB_DoubleAttr_Start, 1.0);
            } else {
              x_global[e][r][p][h].set(GRB_DoubleAttr_Start, 0.0);
            }
          }
        }
      }
    }

    // z_global[e][r][h]
    vector<vector<vector<GRBVar>>> z_global(
        E, vector<vector<GRBVar>>(nbTypesRDV, vector<GRBVar>(totalH)));

    for (int e = 0; e < E; e++) {
      for (int r : parcoursComplet[e]) {
        for (int h = 0; h < totalH; h++) {
          string name =
              "zg_" + to_string(e) + "_" + to_string(r) + "_" + to_string(h);
          z_global[e][r][h] = global_model.addVar(0, 1, 0, GRB_BINARY, name);

          // INJECTION DU WARM START ICI
          auto key = make_tuple(e, r, h);
          if (fixed_z.count(key)) {
            z_global[e][r][h].set(GRB_DoubleAttr_Start, 1.0);
          } else {
            z_global[e][r][h].set(GRB_DoubleAttr_Start, 0.0);
          }
        }
      }
    }

    // y_global[e][p]
    vector<vector<GRBVar>> y_global(E, vector<GRBVar>(nbPro));

    for (int e = 0; e < E; e++) {
      for (int p = 0; p < nbPro; p++) {
        string name = "yg_" + to_string(e) + "_" + to_string(p);
        y_global[e][p] = global_model.addVar(0, 1, 0, GRB_BINARY, name);

        // INJECTION DU WARM START ICI
        auto key = make_tuple(e, p);
        if (fixed_y.count(key)) {
          y_global[e][p].set(GRB_DoubleAttr_Start, 1.0);
        } else {
          y_global[e][p].set(GRB_DoubleAttr_Start, 0.0);
        }
      }
    }

    vector<GRBVar> Start_global(E);
    vector<GRBVar> End_global(E);

    for (int e = 0; e < E; e++) {
      string name = "Start_global_" + to_string(e);
      Start_global[e] =
          global_model.addVar(0, nbCreneaux * N + 1, 0, GRB_INTEGER, name);

      string name2 = "End_global_" + to_string(e);
      End_global[e] =
          global_model.addVar(0, nbCreneaux * N + 1, 0, GRB_INTEGER, name2);
    }

    GRBVar Final_End_global = global_model.addVar(
        0, nbCreneaux * N + 1, 0, GRB_INTEGER, "Final_end_global");

    /* Contraintes Globales */

    // Linéarisation de Final_End
    for (int e = 0; e < E; e++) {
      global_model.addConstr(End_global[e] <= Final_End_global,
                             "Final_apres_global_" + to_string(e));
    }

    // Multiplicité
    for (int e = 0; e < E; e++) {
      for (int r : parcoursComplet[e]) {
        GRBLinExpr expr = 0;
        for (int h = 0; h < totalH; h++) {
          expr += z_global[e][r][h];
        }
        global_model.addConstr(expr == multipliciteRDV[r],
                               "pres_g_e" + to_string(e) + "_r" + to_string(r));
      }
    }

    // Indisponibilité des professionnels
    for (int e = 0; e < E; e++) {
      for (int r : parcoursComplet[e]) {
        for (int p = 0; p < nbPro; p++) {
          for (int h : Indisponibilité[p]) {
            x_global[e][r][p][h].set(GRB_DoubleAttr_UB, 0.0);
          }

          for (int h = 0; h < totalH; h++) {
            int h_rel = h % nbCreneaux;

            if (r == r_ADOS) {
              if (Hp_ADOS[p][h_rel] == 0) {
                x_global[e][r][p][h].set(GRB_DoubleAttr_UB, 0.0);
              }
            } else {
              if (Hp[p][h_rel] == 0) {
                x_global[e][r][p][h].set(GRB_DoubleAttr_UB, 0.0);
              }
            }
          }
        }
      }
    }

    // Bon type de rendez-vous à la bonne horaire
    for (int e = 0; e < E; e++) {
      int rf = rdvFinal[e];

      for (int r : parcoursComplet[e]) {
        for (int h = 0; h < totalH; h++) {
          int h_hebdo = h % nbCreneaux;

          if (r == rf) {
            if (!is_Hf[h_hebdo]) {
              z_global[e][r][h].set(GRB_DoubleAttr_UB, 0.0);
            }
          } else {
            if (!is_Hn[h_hebdo]) {
              z_global[e][r][h].set(GRB_DoubleAttr_UB, 0.0);
            }
          }
        }
      }
    }

    // Un rendez-vous à la fois pour les professionnels
    for (int p = 0; p < nbPro; p++) {
      for (int h_glob = 0; h_glob < totalH; h_glob++) {
        int h_rel = h_glob % nbCreneaux;
        int s = h_glob / nbCreneaux;

        if (Hp[p][h_rel] == 1 || Hp_ADOS[p][h_rel] == 1) {
          GRBLinExpr exprPro = 0;

          for (int e = 0; e < E; e++) {
            for (int r : parcoursComplet[e]) {
              exprPro += x_global[e][r][p][h_glob];
            }
          }

          for (int hp_rel : I_out[h_rel]) {
            int hp_glob = hp_rel + (s * nbCreneaux);

            if (hp_glob < totalH) {
              for (int e = 0; e < E; e++) {
                for (int r : parcoursComplet[e]) {
                  exprPro += x_global[e][r][p][hp_glob];
                }
              }
            }
          }
          string name =
              "non_chevauch_g_P" + to_string(p) + "_H" + to_string(h_glob);
          global_model.addConstr(exprPro <= 1, name);
        }
      }
    }

    // Un rendez-vous à la fois pour les patients
    for (int e = 0; e < E; e++) {
      for (int h_glob = 0; h_glob < totalH; h_glob++) {
        int h_rel = h_glob % nbCreneaux;
        int s = h_glob / nbCreneaux;

        GRBLinExpr exprEnfant = 0;
        GRBLinExpr exprParents = 0;

        for (int r : parcoursComplet[e]) {
          int vr = presencePatientRDV[r];

          if (vr <= 1)
            exprEnfant += z_global[e][r][h_glob];
          if (vr >= 1)
            exprParents += z_global[e][r][h_glob];
        }

        for (int hp_rel : I_out[h_rel]) {
          int hp_glob = hp_rel + (s * nbCreneaux);

          if (hp_glob < totalH) {
            for (int r : parcoursComplet[e]) {
              int vr = presencePatientRDV[r];

              if (vr <= 1)
                exprEnfant += z_global[e][r][hp_glob];
              if (vr >= 1)
                exprParents += z_global[e][r][hp_glob];
            }
          }
        }

        global_model.addConstr(exprEnfant <= 1, "non_chevauch_g_Enfant_e" +
                                                    to_string(e) + "_h" +
                                                    to_string(h_glob));
        global_model.addConstr(exprParents <= 1, "non_chevauch_g_Parents_e" +
                                                     to_string(e) + "_h" +
                                                     to_string(h_glob));
      }
    }

    // Bon nombre de professionnels par rendez-vous
    for (int e = 0; e < E; e++) {
      for (int r : parcoursComplet[e]) {
        if (r == r_ADOS)
          continue;
        vector<int> B_r;
        if (r == rdvFinal[e]) {
          B_r = specialitesPatient[e];
        } else {
          B_r = specialitesRDV[r];
        }

        for (int b : B_r) {
          int nbRequis = 1;

          for (int h = 0; h < totalH; h++) {
            GRBLinExpr exprSpe = 0;
            for (int p : proParSpecialite[b]) {
              exprSpe += x_global[e][r][p][h];
            }
            global_model.addConstr(exprSpe == nbRequis * z_global[e][r][h],
                                   "spe_g_E" + to_string(e) + "_R" +
                                       to_string(r) + "_B" + to_string(b) +
                                       "_H" + to_string(h));
          }
        }
      }
    }

    // Deux professionnels pour ADOS
    for (int e : patientsAdos) {
      if (e >= E)
        continue;
      for (int h = 0; h < totalH; h++) {
        GRBLinExpr exprBinome = 0;
        for (int p = 0; p < nbPro; p++) {
          exprBinome += x_global[e][r_ADOS][p][h];
        }
        global_model.addConstr(exprBinome == 2 * z_global[e][r_ADOS][h],
                               "binome_g_ADOS_E" + to_string(e) + "_H" +
                                   to_string(h));
      }
    }

    // Au moins un psychologue avec la compétence ADOS pour ADOS
    for (int e : patientsAdos) {
      if (e >= E)
        continue;
      for (int h = 0; h < totalH; h++) {
        GRBLinExpr exprPsy = 0;
        for (int p : proParSpecialite[0]) {
          if (o[p][r_ADOS] == 1) {
            exprPsy += x_global[e][r_ADOS][p][h];
          }
        }
        global_model.addConstr(exprPsy >= z_global[e][r_ADOS][h],
                               "at_least_one_psy_g_ADOS_E" + to_string(e) +
                                   "_H" + to_string(h));
      }
    }

    // Chaque patient possède un professionnel référent par spécialité
    for (int e = 0; e < E; e++) {
      for (int b : specialitesPatient[e]) {
        GRBLinExpr exprRef = 0;
        for (int p : proParSpecialite[b]) {
          exprRef += y_global[e][p];
        }
        string name = "unique_ref_g_E" + to_string(e) + "_B" + to_string(b);
        global_model.addConstr(exprRef == 1, name);
      }
    }

    // Le professionnel ne peut intervenir que si le rendez-vous existe
    for (int e = 0; e < E; e++) {
      for (int r : parcoursComplet[e]) {
        for (int h = 0; h < totalH; h++) {
          for (int p = 0; p < nbPro; p++) {
            string name = "couplage_xg_zg_E" + to_string(e) + "_R" +
                          to_string(r) + "_P" + to_string(p) + "_H" +
                          to_string(h);
            global_model.addConstr(x_global[e][r][p][h] <= z_global[e][r][h],
                                   name);
          }
        }
      }
    }

    // Délais avant le rendez-vous final
    for (int e = 0; e < E; e++) {
      int rf = rdvFinal[e];

      GRBLinExpr tempsFinal = 0;
      for (int h = 0; h < totalH; h++) {
        tempsFinal += h * z_global[e][rf][h];
      }

      for (int r_avant : parcoursPatient[e]) {
        GRBLinExpr tempsAvant = 0;
        for (int h = 0; h < totalH; h++) {
          tempsAvant += h * z_global[e][r_avant][h];
        }
        string name =
            "final_after_r_g_" + to_string(r_avant) + "_e" + to_string(e);
        global_model.addConstr(tempsAvant + nbCreneaux <= tempsFinal, name);
      }
    }

    // Linéarisation de End_global
    for (int e = 0; e < E; e++) {
      int rf = rdvFinal[e];
      GRBLinExpr tempsFinal = 0;

      for (int h = 0; h < totalH; h++) {
        tempsFinal += h * z_global[e][rf][h];
      }
      string name = "def_cout_fin_g_e" + to_string(e);
      global_model.addConstr(End_global[e] == tempsFinal, name);
    }

    // Le professionnel doit être présent à tous les rendez-vous où il est
    // requis si il est affilié au patient.
    for (int e = 0; e < E; e++) {
      for (int p = 0; p < nbPro; p++) {
        int b_p = specialitePro[p];

        for (int r : parcoursComplet[e]) {
          bool r_est_de_ma_specialite = false;

          if (r == rdvFinal[e]) {
            for (int b_pat : specialitesPatient[e]) {
              if (b_pat == b_p)
                r_est_de_ma_specialite = true;
            }
          } else {
            for (int r_liste : RDV_specialite[b_p]) {
              if (r_liste == r)
                r_est_de_ma_specialite = true;
            }
          }

          if (r != r_ADOS && r_est_de_ma_specialite) {
            for (int h = 0; h < totalH; h++) {
              string name = "ref_obligatoire_g_e" + to_string(e) + "_p" +
                            to_string(p) + "_r" + to_string(r) + "_h" +
                            to_string(h);
              global_model.addConstr(x_global[e][r][p][h] >=
                                         z_global[e][r][h] + y_global[e][p] - 1,
                                     name);
            }
          }
        }
      }
    }

    // Le psychologue doit être présent à tous les rendez-vous ADOS
    for (int e : patientsAdos) {
      if (e >= E)
        continue;
      for (int p : proParSpecialite[0]) {
        for (int h = 0; h < totalH; h++) {
          string name = "cont_ados_g_e" + to_string(e) + "_p" + to_string(p) +
                        "_h" + to_string(h);
          global_model.addConstr(x_global[e][r_ADOS][p][h] >=
                                     z_global[e][r_ADOS][h] + y_global[e][p] -
                                         1,
                                 name);
        }
      }
    }

    // Le psychologue doit pouvoir assurer ADOS pour suivre l'enfant.
    for (int e : patientsAdos) {
      if (e >= E)
        continue;
      for (int p : proParSpecialite[0]) {
        string name = "comp_ref_ados_g_e" + to_string(e) + "_p" + to_string(p);
        global_model.addConstr(y_global[e][p] <= o[p][r_ADOS], name);
      }
    }

    // Chaque professionnel doit avoir les bonnes compétences.
    for (int e = 0; e < E; e++) {
      for (int r : parcoursComplet[e]) {
        if (r == r_ADOS)
          continue;

        for (int p = 0; p < nbPro; p++) {
          if (o[p][r] == 0) {
            for (int h = 0; h < totalH; h++) {
              string name = "no_comp_g_e" + to_string(e) + "_r" + to_string(r) +
                            "_p" + to_string(p) + "_h" + to_string(h);
              global_model.addConstr(x_global[e][r][p][h] == 0, name);
            }
          }
        }
      }
    }

    // Fixé les dates de débuts
    for (int e = 0; e < E; e++) {
      for (int r : parcoursComplet[e]) {
        GRBLinExpr tempsDébut = 0;
        for (int h = 0; h < totalH; h++) {
          tempsDébut += h * z_global[e][r][h];
        }
        string name = "def_debut_parcours_g_" + to_string(e);
        global_model.addConstr(Start_global[e] <= tempsDébut, name);
      }
    }

    // Pas plus que 16 semaines
    for (int e = 0; e < E; e++) {
      string name = "durée_totale_g_" + to_string(e);
      global_model.addConstr(End_global[e] - Start_global[e] <= nbCreneaux * 16,
                             name);
    }

    /* Lancement Global */
    global_model.set(GRB_DoubleParam_TimeLimit,
                     params.time_limit); // 3600.0s venant de params
    global_model.set(GRB_DoubleParam_MIPGap, 0.05);
    global_model.set(GRB_IntParam_Threads, 0);
    global_model.write("model_global.lp");

    // Optimisation Finale
    GRBLinExpr obj_expr = 0;

        if (function_objectif == 0) {
            for (int e = 0; e < E; e++) {
                obj_expr += End_global[e];
            }
            global_model.setObjective(obj_expr, GRB_MINIMIZE);
        } 
        else if (function_objectif == 1) {
            obj_expr = Final_End_global;
            global_model.setObjective(obj_expr, GRB_MINIMIZE);
        } 
        else {
            // Cas multi-objectif : alpha * Makespan + beta * Somme(Durées)
            double alpha = 1.0; 
            double beta = 0.0;

            switch (function_objectif) {
                case 2: alpha = 1.0; beta = 0.01; break; 
                case 3: alpha = 1.0; beta = 0.1;  break; 
                case 4: alpha = 1.0; beta = 0.5;  break; 
                case 5: alpha = 1.0; beta = 1.0;  break; 
                case 6: alpha = 1.0; beta = 5.0;  break; 
                default: alpha = 1.0; beta = 0.5;
            }

            obj_expr = alpha * Final_End_global;
            for (int e = 0; e < E; e++) {
                obj_expr += beta * (End_global[e] - Start_global[e]);
            }
            global_model.setObjective(obj_expr, GRB_MINIMIZE);
        }
    global_model.optimize();

    // Export des résultats finaux
    ofstream outfile(outfilename + ".txt");
    if (!outfile.is_open()) {
      cerr << "Erreur : impossible d'ouvrir le fichier " << outfilename
           << " pour l'écriture." << endl;
      return res;
    }

    int status = global_model.get(GRB_IntAttr_Status);

    if (status == GRB_OPTIMAL || (status == GRB_TIME_LIMIT &&
                                  global_model.get(GRB_IntAttr_SolCount) > 0)) {
      double runtime = global_model.get(GRB_DoubleAttr_Runtime);

      if (status == GRB_TIME_LIMIT) {
        cout << "Temps limite atteint, écriture de la solution intermédiaire "
                "dans "
             << outfilename << endl;
        double gap = global_model.get(GRB_DoubleAttr_MIPGap);
        outfile << "Qualité de la solution (Gap) : " << gap * 100 << "%"
                << endl;
      } else {
        cout << "Solution optimale trouvée en " << runtime
             << " secondes. Écriture dans " << outfilename << endl;
      }

      outfile << (status == GRB_TIME_LIMIT
                      ? "--- SOLUTION INTERMÉDIAIRE (Temps limite) ---"
                      : "=== PLANNING OPTIMAL TROUVÉ ===")
              << endl;
      outfile << "--- Temps de Résolution ---" << endl;
      outfile << "Phase 1 (Heuristique / Batchs) : " << tempsTotalPhase1
              << " secondes" << endl;
      outfile << "Phase 2 (Optimisation globale) : " << runtime << " secondes"
              << endl;
      outfile << "Temps Total Cumulé           : " << runtime + tempsTotalPhase1
              << " secondes" << endl;
      outfile << "Horizon : " << N << " semaines (" << totalH
              << " créneaux globaux)" << endl;

      for (int p = 0; p < nbPro; p++) {
        outfile << "\n--------------------------------------------------"
                << endl;
        outfile << "EMPLOI DU TEMPS DU PROFESSIONNEL " << p << " (Spécialité "
                << specialitePro[p] << ")" << endl;
        outfile << "--------------------------------------------------" << endl;

        bool aDesRDV = false;
        for (int h = 0; h < totalH; h++) {
          for (int e = 0; e < nbPatients; e++) {
            for (int r : parcoursComplet[e]) {
              if (x_global[e][r][p][h].get(GRB_DoubleAttr_X) > 0.5) {
                aDesRDV = true;

                int numSemaine = (h / nbCreneaux);
                int h_hebdo = h % nbCreneaux;

                outfile << "[Semaine " << numSemaine << "] Créneau " << h_hebdo
                        << " : Patient " << e + 1 << " - RDV: " << nomRDV[r];

                if (r == r_ADOS && Hp[p][h_hebdo] == 0 &&
                    Hp_ADOS[p][h_hebdo] == 1) {
                  int creneau_rattachement = -1;

                  if (h_hebdo > 0 && Hp[p][h_hebdo - 1] == 1) {
                    creneau_rattachement = h_hebdo - 1;
                  } else if (h_hebdo < nbCreneaux - 1 &&
                             Hp[p][h_hebdo + 1] == 1) {
                    creneau_rattachement = h_hebdo + 1;
                  }
                  if (creneau_rattachement != -1) {
                    outfile
                        << " (Marge utilisée autour de son créneau habituel "
                        << creneau_rattachement << ")";
                  } else {
                    outfile << " (Créneau exceptionnel ADOS)";
                  }
                }
                outfile << endl;
              }
            }
          }
        }
        if (!aDesRDV) {
          outfile << "  Aucun rendez-vous affecté." << endl;
        }
      }

      outfile << "\n=== DATES DE FIN DES PARCOURS (Ce) ===" << endl;
      for (int e = 0; e < nbPatients; e++) {
        double finRealisee = End_global[e].get(GRB_DoubleAttr_X);
        outfile << "Patient " << e + 1 << " termine au créneau global "
                << finRealisee << " (Semaine "
                << ((int)finRealisee / nbCreneaux) << ")" << endl;
      }
    } else if (status == GRB_INFEASIBLE) {
      cout << " Infeasible" << endl;
    } else if (status == GRB_TIME_LIMIT) {
      int solCount = global_model.get(GRB_IntAttr_SolCount);
      outfile << "Temps limite atteint sans solution. SolCount: " << solCount
              << endl;
      cout << "ÉCHEC : Temps limite atteint sans solution." << endl;
    } else {
      outfile << "Le solveur s'est arrêté avec le statut : " << status << endl;
    }

    outfile.close();

    if (status == GRB_OPTIMAL || (status == GRB_TIME_LIMIT &&
                                  global_model.get(GRB_IntAttr_SolCount) > 0)) {
      ofstream jsonfile(outfilename + ".json");
      if (!jsonfile.is_open()) {
        cerr << "Erreur : impossible d'ouvrir le fichier JSON." << endl;
        return res;
      }

      json x_result;
      x_result["EdT"] = json::array();
      x_result["Pro"] = json::array();

      for (int p = 0; p < nbPro; ++p) {
        json pro;
        pro["specialite"] = specialitePro[p];
        pro["referent_pour"] = json::array();

        for (int e = 0; e < nbPatients; ++e) {
          if (y_global[e][p].get(GRB_DoubleAttr_X) > 0.5) {
            pro["referent_pour"].push_back(e);
          }
        }
        x_result["Pro"].push_back(pro);

        x_result["EdT"].push_back(json::array());

        for (int n = 0; n < N; ++n) {
          x_result["EdT"][p].push_back(json::array());

          for (int h = 0; h < nbCreneaux; ++h) {
            x_result["EdT"][p][n].push_back(json::array());

            int real_h = n * nbCreneaux + h;

            for (int e = 0; e < nbPatients; e++) {
              for (int r : parcoursComplet[e]) {
                if (x_global[e][r][p][real_h].get(GRB_DoubleAttr_X) > 0.5) {
                  json rdv;
                  rdv["patient"] = e;
                  rdv["rdv"] = r;
                  x_result["EdT"][p][n][h].push_back(rdv);
                }
              }
            }
          }
        }
      }

      x_result["Fin_Parcours"] = json::array();

      for (int e = 0; e < nbPatients; e++) {
        json fin;
        double finRealisee = End_global[e].get(GRB_DoubleAttr_X);

        fin["patient"] = e;
        fin["creneau_global"] = finRealisee;
        fin["semaine"] = ((int)finRealisee / nbCreneaux);
        fin["creneau"] = ((int)finRealisee % nbCreneaux);

        x_result["Fin_Parcours"].push_back(fin);
      }

      jsonfile << x_result.dump(4);
      jsonfile.close();
      cout << "Export JSON terminé avec succès." << endl;
    }
    // On récupère les valeurs pour Result
    int global_status = global_model.get(GRB_IntAttr_Status);

    if (global_status == GRB_OPTIMAL ||
        (global_status == GRB_TIME_LIMIT &&
         global_model.get(GRB_IntAttr_SolCount) > 0)) {
      res.obj = global_model.get(GRB_DoubleAttr_ObjVal);
      res.bound = global_model.get(GRB_DoubleAttr_ObjBound);
      res.time = global_model.get(GRB_DoubleAttr_Runtime);
      double val_makespan = Final_End_global.get(GRB_DoubleAttr_X);
            double val_flowtime = 0.0;
            for (int e = 0; e < E; e++) {
                val_flowtime += (End_global[e].get(GRB_DoubleAttr_X) - Start_global[e].get(GRB_DoubleAttr_X));
            }

            // Affichage propre dans la console
            cout << " [ANALYSE] Makespan : " << val_makespan 
                 << " | FlowTime : " << val_flowtime << endl;

            // Sauvegarde  dans un fichier CSV pour les graphiques
            ofstream pareto_log("../result/pareto_log.csv", ios::app);
            if (pareto_log.is_open()) {
                // Format : Semaines, Objectif, Alpha, Beta, Makespan, Flowtime, Temps_Resolution
                pareto_log << params.N << "," 
                           << params.function_objectif << "," 
                           << val_makespan << "," 
                           << val_flowtime << ","
                           << res.time << "\n";
                pareto_log.close();
            }
    }
  } catch (GRBException &e) {
    cout << "Erreur Gurobi: " << e.getMessage() << endl;
  } catch (const std::exception &e) {
    cout << "Erreur Standard C++: " << e.what() << endl;
  } catch (...) {
    cout << "Erreur inconnue." << endl;
  }

  return res;
}