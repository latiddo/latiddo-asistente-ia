// Unit tests of latiddo_textchat_rules (the written chat with the AI, 0.6.28: whether a message goes,
// the voice, the answer put together), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. textchat_test.cc ../latiddo_textchat_rules.cc -o textchat_test
#include <cstdio>
#include <string>

#include "latiddo_textchat_rules.h"

using namespace latiddo_textchat_rules;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

void Same(const char* what, const std::string& got, const std::string& want) {
    const bool ok = got == want;
    Check(what, ok);
    if (!ok) printf("      got  «%s»\n      want «%s»\n", got.c_str(), want.c_str());
}

bool Has(const std::string& s, const std::string& part) {
    return s.find(part) != std::string::npos;
}

Situation Ready() {
    Situation s;
    s.custom = true;
    s.wifi = true;
    s.idle = true;
    return s;
}

}  // namespace

int main() {
    // ---- characters and cleaning
    Check("Chars: ascii", Chars("hola") == 4);
    Check("Chars: accents count once", Chars("¿qué?") == 5);
    Check("Chars: an emoji counts once", Chars("\xF0\x9F\x8C\x8B") == 1);
    Same("Clean: line breaks and tabs as spaces, ends trimmed", Clean("  busca\n el\ttiempo \r\n"), "busca  el tiempo");
    Same("Clean: only spaces -> empty", Clean(" \n\t "), "");
    Same("Clean: valid UTF-8 kept as it is", Clean("¿quién? 🔧 ñ €"), "¿quién? 🔧 ñ €");
    Same("Clean: Latin-1 «é» -> U+FFFD", Clean("qui\xE9n gan\xF3"), "qui\xEF\xBF\xBDn gan\xEF\xBF\xBD");
    Same("Clean: a stray continuation byte", Clean("a\x80" "b"), "a\xEF\xBF\xBD" "b");
    Same("Clean: a sequence cut at the end", Clean("ok \xC3"), "ok \xEF\xBF\xBD");
    Same("Clean: overlong «/»", Clean("\xC0\xAF"), "\xEF\xBF\xBD\xEF\xBF\xBD");
    Same("Clean: a surrogate", Clean("\xED\xA0\x80"), "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD");
    Same("Clean: past U+10FFFF", Clean("\xF4\x90\x80\x80").substr(0, 3), "\xEF\xBF\xBD");

    // ---- whether it goes
    Check("Check: ready -> goes", Check(Ready(), "¿qué es un volcán?") == Refusal::kNone);
    Check("Check: empty", Check(Ready(), "") == Refusal::kEmpty);
    Check("Check: 300 characters go", Check(Ready(), std::string(300, 'a')) == Refusal::kNone);
    Check("Check: 301 characters do not", Check(Ready(), std::string(301, 'a')) == Refusal::kTooLong);
    std::string accents;
    for (int i = 0; i < 300; i++) accents += "á";  // 600 bytes, 300 characters
    Check("Check: 300 accented characters go (characters, not bytes)", Check(Ready(), accents) == Refusal::kNone);
    Situation cloud = Ready();
    cloud.custom = false;
    Check("Check: xiaozhi.me -> cloud notice", Check(cloud, "hola") == Refusal::kCloud);
    Check("Check: too long beats cloud (the box says why first)", Check(cloud, std::string(400, 'a')) == Refusal::kTooLong);
    Situation nowifi = Ready();
    nowifi.wifi = false;
    Check("Check: no Wi-Fi", Check(nowifi, "hola") == Refusal::kNoWifi);
    Situation talking = Ready();
    talking.idle = false;
    Check("Check: in a conversation / an alarm -> busy", Check(talking, "hola") == Refusal::kBusy);
    Situation waiting = Ready();
    waiting.turn = true;
    Check("Check: another message waiting -> busy", Check(waiting, "hola") == Refusal::kBusy);
    Check("RefusalText: cloud names the setting", Has(RefusalText(Refusal::kCloud), "Servidor de la IA"));
    Check("RefusalText: too long says 300", Has(RefusalText(Refusal::kTooLong), "300"));
    Check("RefusalText: busy", Has(RefusalText(Refusal::kBusy), "ocupado"));
    Same("RefusalText: empty says nothing", RefusalText(Refusal::kEmpty), "");

    // ---- the voice
    Check("Speaks: portal, normal -> aloud", Speaks(Channel::kPortal, false, false));
    Check("Speaks: portal in silence mode -> no", !Speaks(Channel::kPortal, true, false));
    Check("Speaks: portal in travel mode -> no", !Speaks(Channel::kPortal, false, true));
    Check("Speaks: Telegram -> never", !Speaks(Channel::kTelegram, false, false));

    // ---- the answer
    Turn t;
    Heard(&t, "¿Qué es un volcán?");  // the echo
    Said(&t, "Un volcán es una abertura de la Tierra");
    Said(&t, "por la que sale lava.");
    Same("Answer: sentences joined, the echo left out", Answer(t, End::kDone),
         "Un volcán es una abertura de la Tierra por la que sale lava.");
    Turn s;
    Heard(&s, "añade leche a la lista");
    Heard(&s, "% self_shopping");
    Heard(&s, "% self_shopping");  // twice: once
    Said(&s, "Hecho, leche en la lista.");
    Same("Answer: the tools line", Answer(s, End::kDone), "Hecho, leche en la lista.\n\xF0\x9F\x94\xA7 lista de la compra");
    Check("Heard: a tool once", s.tools.size() == 1);
    Turn q;
    Heard(&q, "% self_web_search");
    Heard(&q, "% poner_musica_concentracion");
    Heard(&q, "% mi_herramienta_rara");
    Same("Answer: no sentence but tools -> Hecho", Answer(q, End::kDone),
         "Hecho.\n\xF0\x9F\x94\xA7 búsqueda en internet, música, mi herramienta rara");
    Turn bye;
    Heard(&bye, "% self_conversation_end");
    Said(&bye, "¡Hasta luego!");
    Same("Answer: the farewell tool is not shown", Answer(bye, End::kDone), "¡Hasta luego!");
    Turn none;
    Same("Answer: nothing at all", Answer(none, End::kDone), "La IA no ha dicho nada.");
    Check("Answer: timeout with nothing", Has(Answer(none, End::kTimeout), "no ha contestado a tiempo"));
    Turn part;
    Said(&part, "Empiezo a contarte");
    Same("Answer: timeout with a part -> (…)", Answer(part, End::kTimeout), "Empiezo a contarte (…)");
    Check("Answer: interrupted with nothing", Has(Answer(none, End::kInterrupted), "en voz alta"));
    Check("Answer: no server", Has(Answer(part, End::kNoServer), "no contesta"));
    Same("ToolLabel: alarm", ToolLabel("self_alarm_set"), "alarmas");
    Same("ToolLabel: reminder", ToolLabel("self_reminder_add"), "recordatorios");
    Same("ToolLabel: focus", ToolLabel("self_focus_start"), "focus");
    Said(&none, "   ");
    Check("Said: blank sentences left out", none.sentences.empty());
    Heard(&none, "%  ");
    Check("Heard: «%» alone is no tool", none.tools.empty());

    // ---- 0.6.29: the end mark, the window, the separators, who answers
    Turn fw;
    Said(&fw, "¡Hasta luego, que vaya bien! END");
    Check("Said: an end mark is a farewell", fw.farewell);
    Same("Said: the end mark never shown", Answer(fw, End::kDone), "¡Hasta luego, que vaya bien!");
    Turn only_mark;
    Said(&only_mark, "[END]");
    Check("Said: only the mark: no sentence, still a farewell", only_mark.sentences.empty() && only_mark.farewell);
    Turn plain;
    Said(&plain, "Vale, apuntado.");
    Check("Said: no mark, no farewell", !plain.farewell);

    const int64_t s1 = 1000000000;  // 1000 s
    Check("Window: 120 s after the answer", WindowEndUs(s1 + 5000000, s1) == s1 + 125000000);
    Check("Window: never past 165 s after the last message (a slow answer)",
          WindowEndUs(s1 + 58000000, s1) == s1 + 165000000);
    Check("Window: an answer at the cap: over then", WindowEndUs(s1 + 165000000, s1) == s1 + 165000000);
    Check("Window: a new message starts it again", WindowEndUs(s1 + 300000000, s1 + 297000000) == s1 + 420000000);
    Check("Left: rounded up", LeftSeconds(s1 + 1500000, s1) == 2 && LeftSeconds(s1 + 120000000, s1) == 120);
    Check("Left: over -> 0", LeftSeconds(s1, s1) == 0 && LeftSeconds(s1, s1 + 5) == 0);

    Same("Separator: timeout", Separator(Close::kTimeout), "— Fin de la conversación (2 min sin escribir) —");
    Same("Separator: ended", Separator(Close::kEnded), "— Fin de la conversación (la has terminado) —");
    Same("Separator: voice", Separator(Close::kVoice), "— Fin de la conversación (sigue por voz) —");
    Same("Separator: farewell", Separator(Close::kFarewell), "— Fin de la conversación (la IA se ha despedido) —");
    Same("Separator: no answer", Separator(Close::kNoAnswer), "— Fin de la conversación (la IA no contestó) —");
    Same("Separator: connection", Separator(Close::kConnection), "— Fin de la conversación (se cerró la conexión) —");
    Same("Separator: erased: none (the history goes)", Separator(Close::kCleared), "");

    Check("Who: open, the AI asked, nothing local waiting, not an order -> the AI", AiAnswers(true, true, false, false));
    Check("Who: a complete order stays local", !AiAnswers(true, true, false, true));
    Check("Who: the chat's own question waits -> local", !AiAnswers(true, true, true, false));
    Check("Who: the last answer was local -> local", !AiAnswers(true, false, false, false));
    Check("Who: no conversation open -> local first", !AiAnswers(false, true, false, false));
    Same("Texts: ended", kEndedText, "Vale, cierro la conversación.");
    Same("Texts: erased", kClearedText, "Conversación borrada: empezamos de cero.");

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
