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
    Check("Source: Telegram, own server -> telegram", std::string(Source(Channel::kTelegram, true)) == "telegram");
    Check("Source: Telegram, xiaozhi.me -> none", std::string(Source(Channel::kTelegram, false)).empty());
    Check("Source: portal, own server -> none", std::string(Source(Channel::kPortal, true)).empty());
    Check("Source: portal, xiaozhi.me -> none", std::string(Source(Channel::kPortal, false)).empty());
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

    // ---- 0.6.31: a tool that did nothing, the drawing's label, a text that never went
    Turn tg;  // Telegram: the AI called self.screen.draw, the tool said «no se ha dibujado»
    Heard(&tg, "% self_screen_draw");
    NotDone(&tg, "self.screen.draw");
    Said(&tg, "El teorema dice que a² + b² = c².");
    Same("NotDone: a blocked drawing: no 🔧 line", Answer(tg, End::kDone), "El teorema dice que a² + b² = c².");
    Turn tg2;  // the same, the tool's answer before the server's echo
    NotDone(&tg2, "self.screen.draw");
    Heard(&tg2, "% self_screen_draw");
    Heard(&tg2, "% self_web_search");
    Said(&tg2, "Te lo explico.");
    Same("NotDone: in any order; the other tools stay", Answer(tg2, End::kDone),
         "Te lo explico.\n\xF0\x9F\x94\xA7 búsqueda en internet");
    Turn drawn;  // the portal: it drew
    Heard(&drawn, "% self_screen_draw");
    Said(&drawn, "Mira la pantalla.");
    Same("ToolLabel: a drawing -> «🔧 dibujo»", Answer(drawn, End::kDone), "Mira la pantalla.\n\xF0\x9F\x94\xA7 dibujo");
    Same("ToolLabel: the other screen tools stay «pantalla»", ToolLabel("self_screen_set_brightness"), "pantalla");
    Turn only_blocked;  // nothing said, only the blocked drawing
    Heard(&only_blocked, "% self_screen_draw");
    NotDone(&only_blocked, "self_screen_draw");
    Same("NotDone: nothing said, nothing done -> «no ha dicho nada», no 🔧", Answer(only_blocked, End::kDone),
         "La IA no ha dicho nada.");
    // 17:45 on the DIY: the channel closed under the turn before the text went
    Check("Settle: done but never sent -> not sent", Settle(End::kDone, false) == End::kNotSent);
    Check("Settle: done and sent -> done", Settle(End::kDone, true) == End::kDone);
    Check("Settle: the voice took over stays so", Settle(End::kInterrupted, false) == End::kInterrupted);
    Check("Settle: no server stays so", Settle(End::kNoServer, false) == End::kNoServer);
    Same("Answer: not sent", Answer(none, Settle(End::kDone, false)), "No he podido enviarlo: prueba otra vez.");
    Same("Answer: not sent, even with something heard", Answer(drawn, End::kNotSent), kNotSentText);

    // ---- 0.6.31: the other channel starts a new conversation (DIY 14:29: Telegram, then the portal)
    Check("Same conversation: portal after portal", SameConversation(true, true, Channel::kPortal, Channel::kPortal));
    Check("Same conversation: Telegram after Telegram",
          SameConversation(true, true, Channel::kTelegram, Channel::kTelegram));
    Check("New conversation: the portal after Telegram", !SameConversation(true, true, Channel::kTelegram, Channel::kPortal));
    Check("New conversation: Telegram after the portal", !SameConversation(true, true, Channel::kPortal, Channel::kTelegram));
    Check("New conversation: the connection is gone", !SameConversation(true, false, Channel::kPortal, Channel::kPortal));
    Check("New conversation: none open", !SameConversation(false, true, Channel::kPortal, Channel::kPortal));
    Same("Separator: the other channel (nothing of Telegram in the portal)", Separator(Close::kChannel),
         "— Fin de la conversación —");

    // ---- 0.6.31: pieces that start or end with a space are joined with one (Telegram 16:20: the words
    // came glued from the server, «Mira, enun triángulo rectángulo» = 33 bytes as logged; here, never)
    {
        Turn e1;
        Said(&e1, "Mira, en");
        Said(&e1, " un triángulo rectángulo");
        Same("Edges: «en» + « un triángulo»", Answer(e1, End::kDone), "Mira, en un triángulo rectángulo.");
        Turn e2;
        Said(&e2, "Mira, en ");
        Said(&e2, "un triángulo rectángulo");
        Same("Edges: «en » + «un triángulo»", Answer(e2, End::kDone), "Mira, en un triángulo rectángulo.");
        Turn e3;
        Said(&e3, "Mira, en");
        Said(&e3, "un triángulo rectángulo");
        Same("Edges: no space on either side: one between", Answer(e3, End::kDone), "Mira, en un triángulo rectángulo.");
        Turn e4;
        Said(&e4, "  Mira, en un triángulo rectángulo, o sea con un ángulo de noventa grados,  ");
        Said(&e4, "  el lado más largo se llama hipotenusa.  ");
        Same("Edges: spaces at both ends, once; the inside ones kept", Answer(e4, End::kDone),
             "Mira, en un triángulo rectángulo, o sea con un ángulo de noventa grados, el lado más largo se llama hipotenusa.");
        Turn e5;
        Said(&e5, "Mira, en un triángulo rectángulo");
        Said(&e5, " el teorema dice que si sumas los cuadrados de los catetos ");
        Said(&e5, " te da el cuadrado de la hipotenusa.");
        Same("Edges: three pieces (16:20), every space kept", Answer(e5, End::kDone),
             "Mira, en un triángulo rectángulo el teorema dice que si sumas los cuadrados de los catetos te da el "
             "cuadrado de la hipotenusa.");
        Same("Edges: glued words from the server stay as they came (nothing to split)",
             Answer([] { Turn g; Said(&g, "Mira, enun triángulo rectángulo"); return g; }(), End::kDone),
             "Mira, enun triángulo rectángulo.");
    }
    // 0.6.32: the stop the server leaves out at the end
    Same("FinalStop: a number", FinalStop("frente a 0,67"), "frente a 0,67.");
    Same("FinalStop: a word", FinalStop("15 por 4 son 60"), "15 por 4 son 60.");
    Same("FinalStop: an accented letter", FinalStop("ya lo terminó"), "ya lo terminó.");
    Same("FinalStop: ñ", FinalStop("es de España"), "es de España.");
    Same("FinalStop: already a stop", FinalStop("Hecho."), "Hecho.");
    Same("FinalStop: a question", FinalStop("¿Algo más?"), "¿Algo más?");
    Same("FinalStop: an exclamation", FinalStop("¡Hola!"), "¡Hola!");
    Same("FinalStop: an ellipsis", FinalStop("y luego…"), "y luego…");
    Same("FinalStop: a closing quote", FinalStop("dijo «hola»"), "dijo «hola»");
    Same("FinalStop: a parenthesis", FinalStop("(90 grados)"), "(90 grados)");
    Same("FinalStop: an emoji", FinalStop("listo 🙂"), "listo 🙂");
    Same("FinalStop: a colon", FinalStop("los pasos:"), "los pasos:");
    Same("FinalStop: × is not a letter", FinalStop("3 ×"), "3 ×");
    Same("FinalStop: empty", FinalStop(""), "");
    {
        Turn c;
        Said(&c, "Un ángulo recto mide 90 grados");
        Same("Answer: done, the stop added", Answer(c, End::kDone), "Un ángulo recto mide 90 grados.");
        Same("Answer: cut, no stop before (…)", Answer(c, End::kTimeout), "Un ángulo recto mide 90 grados (…)");
    }
    for (const char* end : {"¿Quieres que te lo dibuje?", "¡Qué buena pregunta!", "y así sucesivamente…",
                            "¿Seguro?»", "¡Listo!)"}) {
        Turn t;
        Said(&t, "Te lo cuento.");
        Said(&t, end);
        Same((std::string("Answer: nothing after «") + end + "»").c_str(), Answer(t, End::kDone),
             std::string("Te lo cuento. ") + end);
    }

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
