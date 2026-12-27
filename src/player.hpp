#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

// Une seule piste à la fois. Le réseau écrit et le décodeur lit en parallèle.
class Stream {
public:
    static constexpr int rate = 48000;
    static constexpr int block = 1024;
    std::atomic<bool> stop{false}, paused{false}, eof{false};
    std::atomic<unsigned> samples{0};

    // Le cache ne contient que les données compressées de la piste active.
    std::atomic<bool> complete{false}, seeking{false}, ready{false};
    unsigned startSample = 0;
    void reset(unsigned offset = 0);
    // Appelé après la fin des deux tâches, avant de rouvrir le décodeur.
    bool replay(unsigned offset);
    static bool receive(void *context, const unsigned char *data, size_t length);
    static int read(void *context, uint8_t *data, int length);
private:
    static constexpr unsigned capacity = 12 * 1024 * 1024;
    uint8_t bytes[capacity];
    // Compteurs non signés. La différence reste correcte après un tour de compteur.
    std::atomic<unsigned> head{0}, tail{0};
};

// La sortie reçoit toujours 1024 paires d'échantillons gauche/droite.
using Output = bool (*)(const int16_t *);
std::string play(Stream &stream, Output output, bool demo);
void waitMs(unsigned ms);
