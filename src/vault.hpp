#pragma once
#include "koel.hpp"

namespace vault {
bool stored(const std::string &path);
std::string seal(const std::string &path, const Config &account);
// Les sauvegardes JSON de la 0.5 sont converties lors de la première lecture.
std::string open(const std::string &path, Config &out);
void wipe(std::string &secret);
#ifndef __vita__
// Fourni uniquement par le banc de tests Linux.
bool testDevice(unsigned char *out, size_t count);
#endif
}
