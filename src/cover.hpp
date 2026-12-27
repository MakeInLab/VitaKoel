#pragma once
#include <string>
#include <vector>

namespace cover {
constexpr int size=112;
// Largeur multiple de huit pour que les lignes RGBA soient contiguës sur Vita.
constexpr int bannerWidth=208, bannerHeight=116;
void fadeBanner(const unsigned char *thumb, unsigned char *out);
using Pixels=std::vector<unsigned char>;
bool decode(const Pixels &src,Pixels &thumb);
// Toutes les opérations sur les textures sont réservées au thread d'affichage.
bool cached(const std::string &key);
void install(const std::string &key,const Pixels &thumb);
void clear();
}
