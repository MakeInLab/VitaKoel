#include "language.hpp"
#include <atomic>
#include <cstdio>
#include <string>

namespace language {
namespace {
constexpr const char *names[]={"system","fr","en"};
std::string path;
Choice selected=Choice::System;
bool frenchSystem=false;
// Seul le thread de l’interface modifie le réglage. Les tâches audio et
// réseau peuvent lire la langue au moment de créer un message d’erreur.
std::atomic<bool> useEnglish{false};

void apply(Choice value) {
    selected=value;
    useEnglish=value==Choice::English || (value==Choice::System && !frenchSystem);
}
}

void init(const char *file,bool systemFrench) {
    path=file;
    frenchSystem=systemFrench;
    Choice choice=Choice::System;
    if (FILE *f=std::fopen(file,"rb")) {
        char buf[10];
        size_t n=std::fread(buf,1,sizeof buf,f);
        std::fclose(f);
        std::string code(buf,n);
        if (code=="fr") choice=Choice::French;
        else if (code=="en") choice=Choice::English;
    }
    apply(choice);
}

Choice preference() { return selected; }
bool english() { return useEnglish.load(); }
bool systemIsFrench() { return frenchSystem; }

bool choose(Choice value) {
    if (value<Choice::System || value>Choice::English) return false;
    apply(value);
    // Fichier séparé pour que le réglage fonctionne même sans compte mémorisé.
    FILE *f=std::fopen(path.c_str(),"wb");
    if (!f) return false;
    bool ok=std::fputs(names[static_cast<int>(value)],f)>=0;
    return std::fclose(f)==0 && ok;
}
} // namespace language
