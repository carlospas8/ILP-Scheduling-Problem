#ifndef READ_HPP
#define READ_HPP

#include <iostream>
#include <fstream>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

/**
 * Lit un fichier JSON et retourne son contenu sous forme d'objet json.
 *
 * @param filename Chemin du fichier JSON à lire.
 *
 * @return Objet json contenant les données du fichier.
 */
inline json read(const std::string &filename)
{
    std::ifstream fichier(filename);
    if (fichier.is_open())
    {
        json data;
        fichier >> data;
        fichier.close();
        return data;
    }
    else
    {
        std::cout << "Erreur : Impossible de lire le fichier." << std::endl;
        exit(EXIT_FAILURE);
    }
}

#endif