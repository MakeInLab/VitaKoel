#pragma once

namespace language {
enum class Choice { System, French, English };
void init(const char *file, bool systemFrench);
Choice preference();
bool english();
bool systemIsFrench();
bool choose(Choice value);
} // namespace language

// Également utilisé pour les titres UTF-16 du clavier système.
template<class Char>
inline const Char *tr(const Char *fr, const Char *en) {
    return language::english() ? en : fr;
}
