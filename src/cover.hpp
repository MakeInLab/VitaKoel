#pragma once
#include <string>
#include <vector>

namespace cover {
constexpr int size=112;
using Pixels=std::vector<unsigned char>;
bool decode(const Pixels &src,Pixels &thumb);
// Toutes les opérations sur les textures sont réservées au thread d'affichage.
bool cached(const std::string &key);
void install(const std::string &key,const Pixels &thumb);
void clear();
}
