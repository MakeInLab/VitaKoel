#include "language.hpp"
#include "keyboard.hpp"
#include <psp2/apputil.h>
#include <psp2/ime_dialog.h>
#include <psp2/sysmodule.h>
#include <algorithm>
#include <codecvt>
#include <cstdio>
#include <locale>

namespace {
SceImeDialogParam param;
SceWChar16 initial[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1]{};
SceWChar16 result[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1]{};
SceWChar16 title[SCE_IME_DIALOG_MAX_TITLE_LENGTH + 1]{};
bool loadedIme = false, startedApp = false;
void clearBuffers() {
    for (volatile SceWChar16 &c : initial) c = 0;
    for (volatile SceWChar16 &c : result) c = 0;
}
} // namespace

void initKeyboard() {
    SceAppUtilInitParam init{};
    SceAppUtilBootParam boot{};
    startedApp = sceAppUtilInit(&init, &boot) >= 0;
    SceCommonDialogConfigParam config{};
    sceCommonDialogSetConfigParam(&config);
    if (sceSysmoduleIsLoaded(SCE_SYSMODULE_IME) != SCE_SYSMODULE_LOADED)
        loadedIme = sceSysmoduleLoadModule(SCE_SYSMODULE_IME) >= 0;
}

void closeKeyboard() {
    if (loadedIme) sceSysmoduleUnloadModule(SCE_SYSMODULE_IME);
    if (startedApp) sceAppUtilShutdown();
}

std::string showKeyboard(Input field, const std::string &value) {
    clearBuffers();
    std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t> utf("", u"");
    const bool secret = field == Input::Secret || field == Input::Code;
    const auto text = secret ? std::u16string() : utf.from_bytes(value);
    const std::u16string label = field == Input::Server ? tr(u"Adresse HTTPS du serveur Koel",u"Koel server HTTPS address") :
        field == Input::Search ? tr(u"Rechercher dans Koel",u"Search Koel") :
        field == Input::Email ? tr(u"Adresse e-mail Koel",u"Koel email address") :
        field == Input::Code ? tr(u"Code de vérification Koel",u"Koel verification code") : tr(u"Mot de passe ou clé Subsonic",u"Password or Subsonic key");
    std::copy(label.begin(), label.end(), title);
    title[label.size()] = 0;
    sceImeDialogParamInit(&param);
    param.type = field == Input::Server ? SCE_IME_TYPE_URL :
                 field == Input::Email ? SCE_IME_TYPE_MAIL : SCE_IME_TYPE_DEFAULT;
    param.option = SCE_IME_OPTION_NO_AUTO_CAPITALIZATION | SCE_IME_OPTION_NO_ASSISTANCE;
    param.dialogMode = SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
    param.textBoxMode = secret ? SCE_IME_DIALOG_TEXTBOX_MODE_PASSWORD : SCE_IME_DIALOG_TEXTBOX_MODE_DEFAULT;
    param.maxTextLength = field == Input::Code ? 32 : field == Input::Search ? 128 : 512;
    std::copy_n(text.begin(), std::min<size_t>(text.size(), param.maxTextLength), initial);
    param.title = title;
    param.initialText = initial;
    param.inputTextBuffer = result;
    int rc = sceImeDialogInit(&param);
    if (rc < 0) {
        // Certains claviers n'acceptent pas les options URL ou e-mail.
        // Le masquage du mot de passe, du code et de la clé reste actif.
        param.supportedLanguages = SCE_IME_LANGUAGE_FRENCH | SCE_IME_LANGUAGE_ENGLISH;
        param.languagesForced = SCE_TRUE;
        param.type = SCE_IME_TYPE_DEFAULT;
        param.dialogMode = SCE_IME_DIALOG_DIALOG_MODE_DEFAULT;
        param.option = secret ? SCE_IME_OPTION_NO_ASSISTANCE : 0;
        rc = sceImeDialogInit(&param);
    }
    if (rc >= 0) return {};
    char message[80];
    std::snprintf(message, sizeof message, tr("Clavier Vita indisponible (0x%08X).","Vita keyboard unavailable (0x%08X)."), unsigned(rc));
    clearBuffers();
    return message;
}

bool pollKeyboard(std::string &value, bool &accepted) {
    auto state = sceImeDialogGetStatus();
    if (state == SCE_COMMON_DIALOG_STATUS_RUNNING) return false;
    SceImeDialogResult reply{};
    accepted = state == SCE_COMMON_DIALOG_STATUS_FINISHED &&
               sceImeDialogGetResult(&reply) >= 0 && reply.result == SCE_COMMON_DIALOG_RESULT_OK &&
               reply.button == SCE_IME_DIALOG_BUTTON_ENTER;
    if (accepted) {
        std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t> utf("", u"");
        result[param.maxTextLength] = 0;
        value = utf.to_bytes(std::u16string(result, result + std::char_traits<SceWChar16>::length(result)));
    }
    sceImeDialogTerm();
    clearBuffers();
    return true;
}
