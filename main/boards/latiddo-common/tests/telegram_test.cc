// Unit tests of latiddo_telegram_rules (Telegram, 0.6.23 phase 1 and 0.6.25 phase 2, the reminders: the token and the allowed IDs, what is
// sent to Telegram and how its answers are read, the menu, the list's buttons and every text of the bot),
// on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. telegram_test.cc ../latiddo_telegram_rules.cc ../latiddo_shopping_rules.cc ../latiddo_websearch_rules.cc ../latiddo_json.cc -o telegram_test
#include <cstdio>
#include <string>

#include "latiddo_json.h"
#include "latiddo_telegram_rules.h"

using namespace latiddo_telegram_rules;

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

const std::string kToken = "123456789:AAEhBP0av28MQ1Zxk_Yq-3abcdEFGhijkl0";  // not a real one

std::string Token(const std::string& in) {
    std::string out, error;
    return CleanToken(in, &out, &error) ? out : "ERROR: " + error;
}

std::string Ids(const std::string& in) {
    std::vector<int64_t> ids;
    std::string error;
    return ParseIds(in, &ids, &error) ? IdsText(ids) : "ERROR: " + error;
}

bool ValidJson(const std::string& s) {
    latiddo_json::Value v;
    return latiddo_json::Parse(s, &v);
}

shop::List Shop() {
    shop::List l;
    l.stores = {"Mercadona", "Lidl"};
    shop::Add(&l, "leche, pan", 40, "Mercadona");
    shop::Add(&l, "pilas", 40, "Lidl");
    shop::Add(&l, "sal", 40, "");
    shop::SetBought(&l, l.items[1].id, true, 1765400000);  // pan
    return l;
}

// How many buttons (callback_data) a markup has
int Buttons(const std::string& markup) {
    int n = 0;
    for (size_t at = 0; (at = markup.find("\"callback_data\"", at)) != std::string::npos; at++) n++;
    return n;
}

bool AllDataShort(const std::string& markup) {
    latiddo_json::Value v;
    if (!latiddo_json::Parse(markup, &v)) return false;
    const latiddo_json::Value* rows = v.Get("inline_keyboard");
    if (rows == nullptr || !rows->IsArray()) return false;
    for (const auto& row : rows->array) {
        for (const auto& b : row.array) {
            std::string d, t;
            if (!b.String("callback_data", &d) || d.empty() || d.size() > kMaxData) return false;
            if (!b.String("text", &t) || t.empty()) return false;
            Action a;
            if (!Decode(d, &a)) return false;
        }
    }
    return true;
}

}  // namespace

int main() {
    printf("-- the token\n");
    Same("as @BotFather gives it", Token(kToken), kToken);
    Same("spaces and a line break go", Token("  " + kToken + "\n"), kToken);
    Same("copied from a URL («bot» in front)", Token("bot" + kToken), kToken);
    Check("empty: asks for it", Has(Token(""), "Pega el token"));
    Check("no colon", Has(Token("123456789AAEhBP0av28MQ1Zxk_Yq-3abcdEFGhijkl0"), "no parece completo"));
    Check("letters before the colon", Has(Token("12a456789:AAEhBP0av28MQ1Zxk_Yq-3abcdEFGhijkl0"), "no parece completo"));
    Check("too short after the colon", Has(Token("123456789:AAEhBP0av28"), "no parece completo"));
    Check("a strange character", Has(Token("123456789:AAEhBP0av28MQ1Zxk_Yq+3abcdEFGhijkl0"), "no parece completo"));
    Same("masked", Mask(kToken), "••••••••jkl0");
    Same("masked: none", Mask(""), "");

    printf("\n-- the allowed IDs\n");
    Same("one", Ids("123456789"), "123456789");
    Same("commas and spaces", Ids(" 123456789 ,  987654321 "), "123456789, 987654321");
    Same("semicolons and lines", Ids("1;2\n3"), "1, 2, 3");
    Same("a group (negative)", Ids("123, -1001234567890"), "123, -1001234567890");
    Same("duplicates once", Ids("5, 5, 6"), "5, 6");
    Same("empty: no IDs", Ids(""), "");
    Same("5 at most", Ids("1,2,3,4,5"), "1, 2, 3, 4, 5");
    Check("6: too many", Has(Ids("1,2,3,4,5,6"), "Como mucho 5"));
    Check("letters: not an ID", Has(Ids("123, abc"), "«abc» no es un ID"));
    Check("@user: not an ID", Has(Ids("@rafa"), "no es un ID"));
    Check("0: not an ID", Has(Ids("0"), "no es un ID"));
    Check("a lone «-»", Has(Ids("-"), "no es un ID"));
    Check("too long", Has(Ids("12345678901234567"), "no es un ID"));
    {
        std::vector<int64_t> ids = {123, -1001234567890LL};
        Check("groups: seen", HasGroups(ids) && !HasGroups({123}));
        Check("an allowed private chat", Allowed(ids, 123, "private"));
        Check("not in the list", !Allowed(ids, 124, "private"));
        Check("a group in the list: not answered in this version", !Allowed(ids, -1001234567890LL, "supergroup"));
        Check("an allowed user writing in a group: not answered", !Allowed(ids, 123, "group"));
        Check("no IDs: nobody", !Allowed({}, 123, "private"));
    }

    printf("\n-- saving from the portal\n");
    {
        Stored none, next;
        std::string m;
        Check("save: token and ID", ApplySave(none, "save", kToken, true, "123", true, true, true, &next, &m) &&
                                        next.token == kToken && next.ids.size() == 1 && Has(m, "contesta en tu bot"));
        Check("save: without a token, nothing", !ApplySave(none, "save", "", true, "123", true, true, true, &next, &m) &&
                                                    Has(m, "Falta el token"));
        Stored now;
        now.token = kToken;
        now.ids = {123};
        Check("save: an empty token keeps the saved one",
              ApplySave(now, "save", "", true, "123, 456", true, true, true, &next, &m) && next.token == kToken &&
                  next.ids.size() == 2);
        Check("save: only the IDs", ApplySave(now, "save", "", false, "", true, true, false, &next, &m) &&
                                        next.ids.empty() && Has(m, "Averiguar mi ID"));
        Check("save: a bad ID, nothing changes", !ApplySave(now, "save", "", false, "12x", true, true, false, &next, &m) &&
                                                     Has(m, "no es un ID"));
        Check("save: a bad token, nothing changes", !ApplySave(now, "save", "123:abc", true, "", false, true, false, &next, &m) &&
                                                        Has(m, "no parece completo"));
        Check("save: the reminders' box", ApplySave(now, "save", "", false, "", false, false, true, &next, &m) &&
                                              !next.notify_reminders && next.ids.size() == 1);
        Check("save: a group, with its warning", ApplySave(now, "save", "", false, "123, -100200", true, true, false, &next, &m) &&
                                                     Has(m, "solo contesta en chats privados"));
        Check("forget: everything", ApplySave(now, "forget", "", false, "", false, false, false, &next, &m) &&
                                        next.token.empty() && next.ids.empty() && Has(m, "Quitado"));
        Check("an unknown action", !ApplySave(now, "x", "", false, "", false, false, false, &next, &m));
    }

    printf("\n-- the requests\n");
    {
        const Request r = Call(kToken, "getUpdates", UpdatesBody(42, kPollSeconds));
        Same("POST", r.method, "POST");
        Same("the URL", r.url, "https://api.telegram.org/bot" + kToken + "/getUpdates");
        Check("JSON header", r.headers.size() == 1 && r.headers[0].second == "application/json");
        Same("getUpdates", r.body,
             "{\"offset\":42,\"timeout\":25,\"limit\":10,\"allowed_updates\":[\"message\",\"callback_query\"]}");
        Check("the poll waits less than the connection", kPollTimeoutMs > kPollSeconds * 1000);
        const std::string send = SendBody(123, "Hola \"tú\"\nadiós", MainKeyboard());
        Check("sendMessage: valid JSON", ValidJson(send));
        Check("sendMessage: quotes and lines escaped", Has(send, "\"text\":\"Hola \\\"tú\\\"\\nadiós\""));
        Check("sendMessage: the keyboard", Has(send, "\"reply_markup\":{\"keyboard\""));
        Check("sendMessage: no link previews", Has(send, "\"link_preview_options\":{\"is_disabled\":true}"));
        Same("sendMessage: no markup", SendBody(-100, "x", ""),
             "{\"chat_id\":-100,\"text\":\"x\",\"link_preview_options\":{\"is_disabled\":true}}");
        const std::string edit = EditBody(123, 77, "Lista", "{\"inline_keyboard\":[]}");
        Check("editMessageText", ValidJson(edit) && Has(edit, "\"message_id\":77"));
        Same("answerCallbackQuery", AnswerBody("abc", "✅ leche"), "{\"callback_query_id\":\"abc\",\"text\":\"✅ leche\"}");
        Same("answerCallbackQuery: no text", AnswerBody("abc", ""), "{\"callback_query_id\":\"abc\"}");
        Check("a big chat ID", Has(SendBody(-1001234567890LL, "x", ""), "\"chat_id\":-1001234567890"));
    }

    printf("\n-- Telegram's answers\n");
    {
        const std::string body =
            "{\"ok\":true,\"result\":["
            "{\"update_id\":500,\"message\":{\"message_id\":10,\"from\":{\"id\":123,\"is_bot\":false,\"first_name\":\"Rafa\","
            "\"username\":\"rafa\"},\"chat\":{\"id\":123,\"type\":\"private\"},\"date\":1765400000,\"text\":\"leche\"}},"
            "{\"update_id\":501,\"callback_query\":{\"id\":\"cb1\",\"from\":{\"id\":123,\"first_name\":\"Rafa\"},"
            "\"message\":{\"message_id\":11,\"chat\":{\"id\":123,\"type\":\"private\"},\"date\":1765400001},\"data\":\"b:3:-1\"}},"
            "{\"update_id\":502,\"edited_message\":{\"message_id\":10}},"
            "{\"update_id\":503,\"message\":{\"message_id\":12,\"from\":{\"id\":9},\"chat\":{\"id\":-1001234567890,"
            "\"type\":\"supergroup\"},\"date\":1765400002,\"sticker\":{}}}"
            "]}";
        std::vector<Update> u;
        int64_t next = 0;
        Check("read", ParseUpdates(body, &u, &next));
        Check("3 kept (an edited message skipped)", u.size() == 3);
        Check("the offset goes past all of them", next == 504);
        if (u.size() == 3) {
            Check("a message", !u[0].callback && u[0].chat_id == 123 && u[0].chat_type == "private" &&
                                   u[0].text == "leche" && u[0].date == 1765400000 && u[0].message_id == 10);
            Check("its sender", u[0].from_id == 123 && u[0].first_name == "Rafa" && u[0].username == "rafa");
            Check("a button", u[1].callback && u[1].callback_id == "cb1" && u[1].data == "b:3:-1" &&
                                  u[1].message_id == 11 && u[1].chat_id == 123 && u[1].date == 0);
            Check("a group: read (and then not answered)", u[2].chat_id == -1001234567890LL &&
                                                                u[2].chat_type == "supergroup" && u[2].text.empty());
        }
        int64_t n2 = 7;
        Check("nothing new: the offset stays", ParseUpdates("{\"ok\":true,\"result\":[]}", &u, &n2) && u.empty() && n2 == 7);
        Check("an error: not read", !ParseUpdates("{\"ok\":false,\"error_code\":401,\"description\":\"Unauthorized\"}", &u, &n2));
        Check("not JSON", !ParseUpdates("<html>", &u, &n2));
        std::string user, name;
        Check("getMe", ParseMe("{\"ok\":true,\"result\":{\"id\":1,\"is_bot\":true,\"first_name\":\"Mi Latiddo\","
                               "\"username\":\"mi_latiddo_bot\"}}", &user, &name) &&
                           user == "mi_latiddo_bot" && name == "Mi Latiddo");
        Check("getMe: an error", !ParseMe("{\"ok\":false}", &user, &name));
        Check("sendMessage: the new id", ParseMessageId("{\"ok\":true,\"result\":{\"message_id\":99}}") == 99);
        Check("sendMessage: not understood", ParseMessageId("nope") == 0);
        Check("an edit that changed nothing", NotModified("{\"ok\":false,\"error_code\":400,\"description\":"
                                                          "\"Bad Request: message is not modified: …\"}") &&
                                                  !NotModified("{\"ok\":true}"));
    }

    printf("\n-- what a text means\n");
    Check("the keyboard's buttons", RouteText(kButtonList, false) == Route::kList &&
                                        RouteText(kButtonReminders, false) == Route::kReminders &&
                                        RouteText(kButtonMore, false) == Route::kMore);
    Check("without their emoji", RouteText("lista", false) == Route::kList && RouteText("Más", false) == Route::kMore &&
                                     RouteText("MÁS", false) == Route::kMore && RouteText("⚙ Más", false) == Route::kMore &&
                                     RouteText("mas", false) == Route::kMore);
    Check("commands", RouteText("/start", false) == Route::kWelcome && RouteText("/lista", false) == Route::kList &&
                          RouteText("/recordatorios@mi_bot", false) == Route::kReminders &&
                          RouteText("/ayuda", false) == Route::kHelp && RouteText("/otra", false) == Route::kWelcome);
    Check("hola, menú: the welcome", RouteText("Hola", false) == Route::kWelcome && RouteText("menú", false) == Route::kWelcome);
    Check("a loose text: ask", RouteText("leche", false) == Route::kLoose && RouteText("lista de la compra", false) == Route::kLoose);
    Check("after ➕: added", RouteText("leche, pan", true) == Route::kAdd);
    Check("after ➕ a menu button still wins", RouteText(kButtonList, true) == Route::kList);
    Check("nothing (a photo)", RouteText("  ", false) == Route::kIgnore);
    Check("/fin ends the conversation with the AI (0.6.29)",
          RouteText("/fin", false) == Route::kChatEnd && RouteText("/FIN@MiBot", false) == Route::kChatEnd);
    Check("/borrar and /nuevo erase it (0.6.29)",
          RouteText("/borrar", false) == Route::kChatClear && RouteText("/nuevo", false) == Route::kChatClear);
    Check("«fin» without the slash: a loose text (the chat decides)", RouteText("fin", false) == Route::kLoose);

    printf("\n-- the buttons' data\n");
    {
        Action a;
        a.kind = Action::Kind::kBought;
        a.id = 4294967295u;
        a.filter = kAny;
        Same("bought: encoded", Encode(a), "b:4294967295:-2");
        Action b;
        Check("bought: decoded", Decode("b:4294967295:-2", &b) && b.kind == Action::Kind::kBought && b.id == 4294967295u &&
                                     b.filter == kAny);
        Check("list with a store", Decode("l:1", &b) && b.kind == Action::Kind::kList && b.filter == 1);
        Check("add, clear", Decode("a:-1", &b) && b.kind == Action::Kind::kAdd && Decode("c:0", &b) &&
                                b.kind == Action::Kind::kClearBought && b.filter == 0);
        Check("yes, no, reminders, status, help", Decode("y", &b) && b.kind == Action::Kind::kYes && Decode("n", &b) &&
                                                      Decode("r", &b) && Decode("s", &b) && Decode("h", &b) &&
                                                      b.kind == Action::Kind::kHelp);
        Check("junk: not decoded", !Decode("", &b) && !Decode("x", &b) && !Decode("b:0:-1", &b) && !Decode("b:3", &b) &&
                                       !Decode("l:9", &b) && !Decode("l:-3", &b) && !Decode("b:12a:-1", &b) &&
                                       !Decode("b:99999999999:-1", &b) && !Decode("l:", &b));
        Check("the longest fits Telegram's 64 bytes", Encode(a).size() <= kMaxData);
    }

    printf("\n-- the list\n");
    {
        const shop::List l = Shop();
        const Message all = ListMessage(l, kAll, "");
        Check("valid JSON", ValidJson(all.markup));
        Check("every button: data short and understood", AllDataShort(all.markup));
        Check("title and count", Has(all.text, "🛒 Lista de la compra\n3 por comprar · 1 comprada"));
        Check("the hint", Has(all.text, "Toca una cosa para marcarla como comprada."));
        Check("the filter: every store with things", Has(all.markup, "\"✓ Todas\"") && Has(all.markup, "\"Mercadona\"") &&
                                                          Has(all.markup, "\"Lidl\"") && Has(all.markup, "\"Cualquier tienda\""));
        Check("headers: a tap shows the store", Has(all.markup, "{\"text\":\"🏪 Mercadona · 1\",\"callback_data\":\"l:0\"}"));
        Check("a thing to buy", Has(all.markup, "{\"text\":\"☐ leche\",\"callback_data\":\"b:1:-1\"}"));
        Check("a bought one", Has(all.markup, "{\"text\":\"✅ pan\",\"callback_data\":\"b:2:-1\"}"));
        Check("to buy before bought (Mercadona)", all.markup.find("☐ leche") < all.markup.find("✅ pan"));
        Check("stores in the portal's order, «Cualquier tienda» last",
              all.markup.find("🏪 Mercadona") < all.markup.find("🏪 Lidl") &&
                  all.markup.find("🏪 Lidl") < all.markup.find("🏪 Cualquier tienda"));
        Check("add, clear the bought, refresh", Has(all.markup, "\"➕ Añadir\",\"callback_data\":\"a:-1\"") &&
                                                    Has(all.markup, "\"🧹 Quitar comprados\",\"callback_data\":\"c:-1\"") &&
                                                    Has(all.markup, "\"🔄\",\"callback_data\":\"l:-1\""));
        const Message merc = ListMessage(l, 0, "");
        Check("one store: its title", Has(merc.text, "🛒 Mercadona\n1 por comprar · 1 comprada"));
        Check("one store: only its things", Has(merc.markup, "☐ leche") && !Has(merc.markup, "pilas") &&
                                                !Has(merc.markup, "☐ sal"));
        Check("one store: no headers, chosen in the filter", !Has(merc.markup, "🏪") && Has(merc.markup, "\"✓ Mercadona\""));
        Check("one store: its buttons keep the filter", Has(merc.markup, "\"b:1:0\"") && Has(merc.markup, "\"a:0\""));
        const Message any = ListMessage(l, kAny, "");
        Check("«Cualquier tienda»", Has(any.text, "🛒 Cualquier tienda\n1 por comprar") && Has(any.markup, "☐ sal") &&
                                        Has(any.markup, "\"b:4:-2\""));
        Check("a store no longer there: every store", Has(ListMessage(l, 5, "").text, "🛒 Lista de la compra"));
        Same("ValidFilter", std::to_string(ValidFilter(l, 1)) + std::to_string(ValidFilter(l, 2)) +
                                std::to_string(ValidFilter(l, kAny)), "1-1-2");
        // ➕ and «¿Lo añado?» add to the store of the list the chat saw last (fix of 0.6.23)
        const ListView vm = ViewOf(l, 0);
        Check("seen [Mercadona]: kept by its name", vm.filter == 0 && vm.store == "Mercadona");
        Same("... adds to Mercadona", StoreOf(l, vm), "Mercadona");
        Check("seen [Todas]: to «Cualquier tienda»", StoreOf(l, ViewOf(l, kAll)).empty() &&
                                                         FilterOf(l, ViewOf(l, kAll)) == kAll);
        Check("seen [Cualquier tienda]: there", StoreOf(l, ViewOf(l, kAny)).empty() &&
                                                    FilterOf(l, ViewOf(l, kAny)) == kAny);
        Check("a filter no longer there: [Todas]", ViewOf(l, 4).filter == kAll && StoreOf(l, ViewOf(l, 4)).empty());
        Check("nothing seen yet: «Cualquier tienda»", StoreOf(l, ListView()).empty() && FilterOf(l, ListView()) == kAll);
        shop::List moved = l;
        moved.stores.erase(moved.stores.begin());  // Mercadona deleted: Lidl is index 0 now
        const ListView vl = ViewOf(l, 1);
        Check("a store deleted before it: the name still finds Lidl", FilterOf(moved, vl) == 0 &&
                                                                         StoreOf(moved, vl) == "Lidl");
        Check("its own store deleted: [Todas], «Cualquier tienda»", FilterOf(moved, vm) == kAll &&
                                                                       StoreOf(moved, vm).empty());
        shop::List added = l;
        shop::Add(&added, "Pasta", 40, StoreOf(added, vm));
        Check("[Mercadona] ➕ «Pasta»: in Mercadona", added.items.back().text == "Pasta" &&
                                                        added.items.back().store == "Mercadona" &&
                                                        Has(ListMessage(added, FilterOf(added, vm), "").markup, "☐ Pasta"));
        Check("what was done goes on top", Has(ListMessage(l, kAll, "Añadido a la lista: sal.").text,
                                               "Añadido a la lista: sal.\n\n🛒 Lista de la compra"));

        shop::List plain;
        shop::Add(&plain, "leche, huevos", 40, "");
        const Message p = ListMessage(plain, kAll, "");
        Check("no stores: no filter, no headers", !Has(p.markup, "Todas") && !Has(p.markup, "🏪") && Has(p.markup, "☐ huevos"));
        Check("no stores: no «Quitar comprados» without bought things", !Has(p.markup, "Quitar comprados"));
        shop::List empty;
        const Message e = ListMessage(empty, kAll, "");
        Check("empty: what to do", Has(e.text, "La lista está vacía.\nPulsa ➕ Añadir o escribe lo que falta."));
        Check("empty: add and refresh only", Buttons(e.markup) == 2 && ValidJson(e.markup));
        shop::List with_store = empty;
        with_store.stores = {"Mercadona"};
        shop::Add(&with_store, "leche", 40, "");
        Check("a store without things: only «Cualquier tienda»", Has(ListMessage(with_store, 0, "").text, "Nada en esta tienda."));
        shop::List full;
        full.stores = {"A", "B", "C", "D", "E", "F"};
        for (int i = 0; i < 40; i++) {
            shop::Add(&full, "cosa número " + std::to_string(i) + " con un nombre largo", 40,
                      i % 7 == 6 ? "" : full.stores[i % 7]);
        }
        const Message f = ListMessage(full, kAll, "");
        Check("40 things in 7 groups: every button understood", AllDataShort(f.markup));
        Check("... 40 things, 7 headers, 7 filters, 2 below", Buttons(f.markup) == 40 + 7 + 8 + 2);
        Check("... the filter in rows of 3", Has(f.markup, "[{\"text\":\"✓ Todas\",\"callback_data\":\"l:-1\"},"
                                                           "{\"text\":\"A\",\"callback_data\":\"l:0\"},"
                                                           "{\"text\":\"B\",\"callback_data\":\"l:1\"}]"));
    }

    printf("\n-- adding\n");
    {
        const Message a = AskAdd("Mercadona");
        Check("➕ in a store", Has(a.text, "¿Qué añado a Mercadona?") && ValidJson(a.markup));
        Check("➕: the fixed keyboard, not force_reply (it hid the keyboard)",
              !Has(a.markup, "force_reply") && Has(a.markup, "\"keyboard\":[[") && Has(a.markup, "\"is_persistent\":true") &&
                  Has(a.markup, "\"input_field_placeholder\":\"leche, pan, huevos\""));
        Check("➕ anywhere", Has(AskAdd("").text, "¿Qué añado?\nUna cosa por línea o separadas por comas."));
        Check("the keyboard alone: no placeholder", !Has(MainKeyboard(), "placeholder") && ValidJson(MainKeyboard()));
        const Message l = AskLoose("  leche y cacao  ", "");
        Same("a loose text: asked", l.text, "¿Lo añado a la lista?\n«leche y cacao»");
        Same("... seen [Mercadona]: to Mercadona", AskLoose("pan", "Mercadona").text, "¿Lo añado a Mercadona?\n«pan»");
        Check("... with yes / no", Has(l.markup, "\"✓ Añadir\",\"callback_data\":\"y\"") &&
                                        Has(l.markup, "\"✗ No\",\"callback_data\":\"n\""));
        std::string longer;
        for (int i = 0; i < 200; i++) longer += "ñ";
        Check("a long one kept cut, UTF-8 whole", LooseKept(longer).size() <= kMaxLoose &&
                                                      LooseKept(longer).size() % 2 == 0);
    }

    printf("\n-- reminders\n");
    {
        const LocalTime now{2026, 12, 10, 12, 0};
        Same("today", When({2026, 12, 10, 18, 0}, now), "hoy 18:00");
        Same("tomorrow", When({2026, 12, 11, 9, 5}, now), "mañana 9:05");
        Same("yesterday", When({2026, 12, 9, 22, 10}, now), "ayer 22:10");
        Same("this year", When({2026, 12, 12, 10, 0}, now), "sáb 12 dic 10:00");
        Same("another weekday", When({2026, 12, 18, 10, 0}, now), "vie 18 dic 10:00");
        Same("next year", When({2027, 1, 12, 10, 0}, now), "12 ene 2027 10:00");
        Same("over midnight of the year", When({2027, 1, 1, 0, 30}, {2026, 12, 31, 23, 50}), "mañana 0:30");
        Same("a leap day", When({2028, 2, 29, 8, 0}, {2028, 2, 27, 8, 0}), "mar 29 feb 8:00");
        std::vector<ReminderLine> lines = {{{2026, 12, 10, 11, 30}, "Llamar al dentista", true, 7, 1796902200},
                                           {{2026, 12, 10, 18, 0}, "Comprar pan", false, 8, 1796925600},
                                           {{2026, 12, 11, 9, 0}, "Reunión", false, 9, 1796979600}};
        const Message m = RemindersMessage(lines, now, true);
        Check("ringing first", Has(m.text, "🔔 Recordatorios\n🔴 Sonando: Llamar al dentista (hoy 11:30)\n• hoy 18:00 · Comprar pan\n"
                                           "• mañana 9:00 · Reunión"));
        Check("how to create and delete them (0.6.25)", Has(m.text, "Toca 🗑 para borrar uno, o ➕ Nuevo para crear otro."));
        Check("✓ for the ringing one, 🗑 for each coming one, ➕ Nuevo and 🔄",
              Buttons(m.markup) == 5 && Has(m.markup, "\"callback_data\":\"D:7:29948370\"") &&
                  Has(m.markup, "\"callback_data\":\"x:8:29948760\"") && Has(m.markup, "\"callback_data\":\"x:9:29949660\"") &&
                  Has(m.markup, "\"callback_data\":\"N\"") && Has(m.markup, "\"callback_data\":\"r\""));
        Check("the buttons' labels", Has(m.markup, "✓ Hecho · Llamar al dentista") && Has(m.markup, "🗑 hoy 18:00 · Comprar pan"));
        Check("every button valid", AllDataShort(m.markup));
        Check("what was just done, above", RemindersMessage(lines, now, true, "🗑 Borrado.").text.rfind("🗑 Borrado.\n\n🔔 Recordatorios", 0) == 0);
        const Message none = RemindersMessage({}, now, true);
        Check("none: and how to create one", Has(none.text, "No hay recordatorios") && Has(none.text, "➕ Nuevo") &&
                                                 Buttons(none.markup) == 2 && AllDataShort(none.markup));
        Check("only ringing: no 🗑 hint", Has(RemindersMessage({lines[0]}, now, true).text, "\n\nPulsa ➕ Nuevo para crear otro."));
        const Message noclock = RemindersMessage(lines, now, false);
        Check("no clock yet: only 🔄", Has(noclock.text, "aún no sabe la hora") && Buttons(noclock.markup) == 1);
        Check("a long text, cut on the button", Has(RemindersMessage({{{2026, 12, 10, 18, 0}, std::string(40, 'a'), false, 3, 1796925600}},
                                                                     now, true).markup,
                                                    "🗑 hoy 18:00 · " + std::string(24, 'a') + "…"));
        const Message ask = AskDelete(lines[1], now);
        Same("🗑 asks first (D6)", ask.text, "🗑 ¿Borro este recordatorio?\n«Comprar pan» · hoy 18:00");
        Check("🗑: «Sí, borrar» and «No»", Has(ask.markup, "\"callback_data\":\"X:8:29948760\"") &&
                                              Has(ask.markup, "\"callback_data\":\"r\"") && AllDataShort(ask.markup));
    }

    printf("\n-- reminders: the buttons' data (0.6.25)\n");
    {
        Action a;
        a.kind = Action::Kind::kDone;
        a.id = 4294967295u;
        a.minute = 99999999;
        Same("✓ on a notice", Encode(a), "d:4294967295:99999999");
        Check("the longest fits", Encode(a).size() <= kMaxData);
        Action b;
        Check("✓ decoded", Decode("d:4294967295:99999999", &b) && b.kind == Action::Kind::kDone && b.id == 4294967295u &&
                               b.minute == 99999999);
        Check("each kind", Decode("D:7:5", &b) && b.kind == Action::Kind::kDoneInList && Decode("z:7:5", &b) &&
                               b.kind == Action::Kind::kSnooze && Decode("x:7:5", &b) && b.kind == Action::Kind::kAskDelete &&
                               Decode("X:7:5", &b) && b.kind == Action::Kind::kDelete && b.id == 7 && b.minute == 5);
        Check("➕ Nuevo", Decode("N", &b) && b.kind == Action::Kind::kNew);
        bool all = true;
        for (WhenChoice w : {WhenChoice::kIn10, WhenChoice::kIn60, WhenChoice::kToday18, WhenChoice::kTomorrow18,
                             WhenChoice::kTomorrow9, WhenChoice::kOther, WhenChoice::kCancel}) {
            Action c;
            c.kind = Action::Kind::kWhen;
            c.when = w;
            Action d;
            all = all && Decode(Encode(c), &d) && d.kind == Action::Kind::kWhen && d.when == w;
        }
        Check("«¿Cuándo?»: each button, both ways", all);
        Check("junk: not decoded", !Decode("d:0:5", &b) && !Decode("d:5:0", &b) && !Decode("d:5", &b) && !Decode("d:5:x", &b) &&
                                       !Decode("d:4294967296:5", &b) && !Decode("w:zz", &b) && !Decode("w:", &b) &&
                                       !Decode("z::5", &b) && !Decode("x", &b));
    }

    printf("\n-- reminders: what the next text is for (0.6.25)\n");
    Check("after ➕ Nuevo: its text", RouteText("llamar a mamá", Waiting::kReminderText) == Route::kReminderText);
    Check("after «Otra…»: the time", RouteText("18:30", Waiting::kReminderTime) == Route::kReminderTime);
    Check("a menu button still wins", RouteText(kButtonReminders, Waiting::kReminderText) == Route::kReminders &&
                                          RouteText(kButtonList, Waiting::kReminderTime) == Route::kList);
    Check("waiting for nothing: ask", RouteText("18:30", Waiting::kNone) == Route::kLoose);

    printf("\n-- reminders: creating one (0.6.25)\n");
    {
        bool cut = true;
        Same("kept: lines and spaces joined", ReminderKept("  llamar\n a   mamá ", &cut), "llamar a mamá");
        Check("not cut", !cut);
        Same("60 characters", ReminderKept(std::string(70, 'a'), &cut), std::string(60, 'a'));
        Check("cut", cut);
        std::string enes;
        for (int i = 0; i < 61; i++) enes += "ñ";
        Check("60 characters, not bytes", ReminderKept(enes, &cut).size() == 120 && cut);
        const Message what = AskReminderText();
        Check("«¿Qué te recuerdo?» with the fixed keyboard", Has(what.text, "¿Qué te recuerdo?") && Has(what.markup, "\"keyboard\"") &&
                                                               Has(what.markup, "llamar a mamá"));
        const LocalTime noon{2026, 12, 10, 12, 0};
        const Message when = AskWhen("llamar a mamá", false, noon);
        Same("«¿Cuándo?»", when.text, "🔔 ¿Cuándo te recuerdo «llamar a mamá»?");
        Check("six buttons, valid", Buttons(when.markup) == 6 && AllDataShort(when.markup));
        Check("before 18:00: «Hoy 18:00»", Has(when.markup, "Hoy 18:00") && Has(when.markup, "w:t18") && !Has(when.markup, "Mañana 18:00"));
        const Message late = AskWhen("llamar a mamá", false, {2026, 12, 10, 18, 0});
        Check("from 18:00: «Mañana 18:00» (D7)", Has(late.markup, "Mañana 18:00") && Has(late.markup, "w:m18") && !Has(late.markup, "Hoy 18:00"));
        Check("cut: it says so", Has(AskWhen("x", true, noon).text, "(Lo he acortado a 60 letras.)"));
        const Message other = AskOtherTime("llamar a mamá");
        Check("«Otra…»: how to write it, and ✗", Has(other.text, "18:30") && Has(other.text, "24/12 18:30") &&
                                                    Buttons(other.markup) == 1 && Has(other.markup, "w:c"));

        std::string at, error;
        int minutes = -1;
        Check("in 10 min", ResolveWhen(WhenChoice::kIn10, noon, &at, &minutes, &error) && minutes == 10 && at.empty());
        Check("in 1 h", ResolveWhen(WhenChoice::kIn60, noon, &at, &minutes, &error) && minutes == 60 && at.empty());
        Check("today 18:00", ResolveWhen(WhenChoice::kToday18, noon, &at, &minutes, &error) && at == "2026-12-10 18:00" && minutes == 0);
        Check("today 18:00, at 18:00: no", !ResolveWhen(WhenChoice::kToday18, {2026, 12, 10, 18, 0}, &at, &minutes, &error) &&
                                               Has(error, "más de las 18:00"));
        Check("tomorrow 18:00", ResolveWhen(WhenChoice::kTomorrow18, {2026, 12, 10, 19, 0}, &at, &minutes, &error) &&
                                    at == "2026-12-11 18:00");
        Check("tomorrow 9:00, on the 31st", ResolveWhen(WhenChoice::kTomorrow9, {2026, 12, 31, 20, 0}, &at, &minutes, &error) &&
                                                at == "2027-01-01 09:00");
        Check("tomorrow 9:00, on 28 Feb of a leap year", ResolveWhen(WhenChoice::kTomorrow9, {2028, 2, 28, 20, 0}, &at, &minutes, &error) &&
                                                             at == "2028-02-29 09:00");
        Check("«Otra…» is not a time", !ResolveWhen(WhenChoice::kOther, noon, &at, &minutes, &error));

        auto when_at = [&](const std::string& text, const LocalTime& now) {
            std::string a, e;
            return ParseWhen(text, now, &a, &e) ? a : "ERROR: " + e;
        };
        Same("18:30: today", when_at("18:30", noon), "2026-12-10 18:30");
        Same("spaces around", when_at(" 18:30 ", noon), "2026-12-10 18:30");
        Same("9:05 has passed: tomorrow (D8)", when_at("9:05", noon), "2026-12-11 09:05");
        Same("this very minute: tomorrow", when_at("12:00", noon), "2026-12-11 12:00");
        Same("0:10 just before midnight of the year", when_at("0:10", {2026, 12, 31, 23, 50}), "2027-01-01 00:10");
        Same("24/12 18:30", when_at("24/12 18:30", noon), "2026-12-24 18:30");
        Same("1/1 0:00: next year", when_at("1/1 0:00", noon), "2027-01-01 00:00");
        Same("a day that has passed: next year", when_at("10/12 11:00", noon), "2027-12-10 11:00");
        Same("29/02 in March of 2027: 2028", when_at("29/02 10:00", {2027, 3, 1, 9, 0}), "2028-02-29 10:00");
        Check("29/02 with no leap year next: it does not exist", Has(when_at("29/02 10:00", noon), "no existe"));
        Check("phrases: no", Has(when_at("mañana a las 6", noon), "ERROR") && Has(when_at("a las 18:30", noon), "ERROR"));
        Check("wrong numbers: no", Has(when_at("25:00", noon), "ERROR") && Has(when_at("18:60", noon), "ERROR") &&
                                       Has(when_at("32/1 10:00", noon), "ERROR") && Has(when_at("1/13 10:00", noon), "ERROR") &&
                                       Has(when_at("31/04 10:00", noon), "ERROR"));
        Check("other shapes: no", Has(when_at("18.30", noon), "ERROR") && Has(when_at("24/12", noon), "ERROR") &&
                                      Has(when_at("", noon), "ERROR") && Has(when_at("18", noon), "ERROR"));
        Check("how to write it", Has(when_at("18h", noon), "Escribe la hora (18:30) o el día y la hora (24/12 18:30)"));
    }

    printf("\n-- reminders: the notices (0.6.25)\n");
    {
        const LocalTime six{2026, 12, 10, 18, 0};
        Notice n;
        n.id = 7;
        n.at = 1796925600;
        n.text = "Llamar a mamá";
        const Message m = NoticeMessage(n, six, six, false);
        Same("the notice", m.text, "🔔 Recordatorio · 18:00\nLlamar a mamá");
        Check("✓ Hecho and ⏰ 10 min", Buttons(m.markup) == 2 && Has(m.markup, "\"callback_data\":\"d:7:29948760\"") &&
                                           Has(m.markup, "\"callback_data\":\"z:7:29948760\"") && Has(m.markup, "⏰ 10 min") &&
                                           AllDataShort(m.markup));
        Notice missed = n;
        missed.missed = true;
        Check("missed while off (D5)", Has(NoticeMessage(missed, six, six, false).text, "🔔 Recordatorio · 18:00 (Latiddo estaba apagado)"));
        Check("late, without network", Has(NoticeMessage(n, six, {2026, 12, 10, 18, 7}, true).text, "\n(sin conexión: enviado a las 18:07)"));
        Check("from yesterday", Has(NoticeMessage(n, {2026, 12, 9, 23, 50}, {2026, 12, 10, 0, 5}, false).text,
                                    "🔔 Recordatorio · ayer 23:50\n"));
        Notice dropped = n;
        dropped.dropped = 1;
        Check("one dropped", Has(NoticeMessage(dropped, six, six, false).text, "(y 1 aviso más que no se pudo enviar)"));
        dropped.dropped = 3;
        Check("three dropped", Has(NoticeMessage(dropped, six, six, false).text, "(y 3 avisos más que no se pudieron enviar)"));
        Notice closed = n;
        closed.closed.how = CloseHow::kLatiddo;
        closed.closed.when = {2026, 12, 10, 18, 1};
        const Message cm = NoticeMessage(closed, six, {2026, 12, 10, 18, 5}, false);
        Check("seen before it went out: said, no buttons (D4)", Has(cm.text, "\n\n✅ Visto en Latiddo · 18:01") && cm.markup.empty());
        Notice test;
        test.test = true;
        const Message tm = NoticeMessage(test, LocalTime(), six, false);
        Check("the test notice: no buttons", Has(tm.text, "🔔 Aviso de prueba · 18:00") && Has(tm.text, "✓ Hecho y ⏰ 10 min") &&
                                                tm.markup.empty());

        Closed c;
        c.how = CloseHow::kTelegram;
        c.when = {2026, 12, 10, 18, 2};
        Same("done in Telegram", ClosedLine(c, six), "✅ Hecho desde Telegram · 18:02");
        c.who = "Ana";
        Same("done, with more than one person (D2)", ClosedLine(c, six), "✅ Hecho desde Telegram (Ana) · 18:02");
        c.who = "";
        c.when = {2026, 12, 9, 23, 0};
        Same("done another day", ClosedLine(c, six), "✅ Hecho desde Telegram · ayer 23:00");
        c.how = CloseHow::kLatiddo;
        c.when = {2026, 12, 10, 18, 1};
        Same("seen on Latiddo", ClosedLine(c, six), "✅ Visto en Latiddo · 18:01");
        c.how = CloseHow::kSnoozed;
        c.snooze_at = {2026, 12, 10, 18, 12};
        Same("snoozed", ClosedLine(c, six), "⏰ Te lo recuerdo a las 18:12");
        Same("snoozed past midnight", SnoozedToast({2026, 12, 11, 0, 5}, {2026, 12, 10, 23, 55}), "⏰ Te lo recuerdo mañana 0:05");
        c.how = CloseHow::kDeleted;
        Same("deleted", ClosedLine(c, six), "🗑 Quitado en Latiddo");
        c.how = CloseHow::kGone;
        Check("gone", Has(ClosedLine(c, six), "ya no está"));
        c.how = CloseHow::kLatiddo;
        Same("the sent text and its line", ClosedText("🔔 Recordatorio · 18:00\nLlamar a mamá", c, six),
             "🔔 Recordatorio · 18:00\nLlamar a mamá\n\n✅ Visto en Latiddo · 18:01");
        Same("who: short", Who("  Ana María de los Ángeles Pérez "), "Ana María de los Áng…");
        Same("who: as it is", Who("Rafa"), "Rafa");
        Same("the gone toast", kGoneToast, "Este recordatorio ya no está");
    }

    printf("\n-- reminders: the outbox (0.6.25)\n");
    {
        Outbox o;
        auto notice = [](uint32_t id) {
            Notice n;
            n.id = id;
            n.at = 1796925600 + id * 60;
            n.text = "r" + std::to_string(id);
            return n;
        };
        for (uint32_t i = 1; i <= 6; i++) o.Notify(notice(i));
        Notice f;
        Check("at most 5 waiting", o.Notices() == 5);
        Check("the oldest goes, counted", o.FrontNotice(&f) && f.id == 2 && f.dropped == 1);
        o.Notify(notice(7));
        Check("dropped ones add up", o.FrontNotice(&f) && f.id == 3 && f.dropped == 2);
        o.Close(4, 1796925600 + 4 * 60 + 30, Closed{CloseHow::kLatiddo, {}, "", {}});
        Check("closed while waiting: a closing too", o.Closings() == 1);
        Outbox::Closing cl;
        Check("the closing: by minute", o.FrontClosing(&cl) && cl.id == 4 && cl.minute == (1796925600 + 4 * 60) / 60);
        o.SentTo(3, 1796925600 + 3 * 60, 111);
        o.SentTo(9, 1796925600 + 9 * 60, 222);
        Check("sent to a chat: the front only", o.FrontNotice(&f) && f.sent_to.size() == 1 && f.sent_to[0] == 111);
        o.PopNotice(9, 1796925600 + 9 * 60);
        Check("another one is not popped", o.Notices() == 5);
        o.PopNotice(3, 1796925600 + 3 * 60);
        Check("popped: then the closed one, closed (D4)", o.FrontNotice(&f) && f.id == 4 && f.closed.how == CloseHow::kLatiddo);
        for (int i = 0; i < 12; i++) o.Close(100 + i, 60, Closed{});
        Check("at most 10 closings", o.Closings() == 10 && o.FrontClosing(&cl) && cl.id == 102);
        o.PopClosing();
        Check("a closing popped", o.Closings() == 9);
        Outbox t;
        Notice test;
        test.test = true;
        t.Notify(test);
        t.Close(0, 0, Closed{CloseHow::kLatiddo, {}, "", {}});
        Check("the test notice is never closed", t.FrontNotice(&f) && f.closed.how == CloseHow::kNone);
    }

    printf("\n-- reminders: the notices sent (0.6.25)\n");
    {
        SentNotices s;
        for (int i = 0; i < 31; i++) s.Add({static_cast<uint32_t>(i + 1), 100, 111, 1000 + i, "t"});
        Check("at most 30", s.Size() == 30 && !s.Has(111, 1000) && s.Has(111, 1030));
        s.Add({50, 200, 111, 5000, "a"});
        s.Add({50, 200, 222, 6000, "b"});
        s.Add({50, 201, 222, 7000, "c"});
        const auto taken = s.Take(50, 200);
        Check("every chat of that reminder", taken.size() == 2 && taken[0].chat == 111 && taken[1].chat == 222);
        Check("and forgotten", !s.Has(111, 5000) && !s.Has(222, 6000) && s.Has(222, 7000));
        Check("nothing there: nothing", s.Take(99, 1).empty());
    }

    printf("\n-- more\n");
    {
        const Message m = MoreMessage();
        Check("status and help", Has(m.markup, "\"📊 Estado\",\"callback_data\":\"s\"") &&
                                     Has(m.markup, "\"❓ Ayuda\",\"callback_data\":\"h\"") && AllDataShort(m.markup));
        StatusInfo s;
        s.version = "0.6.23";
        s.board = "latiddo-proto";
        s.state = "Reposo";
        s.battery = "78 % · cargando";
        s.ssid = "Casa";
        s.rssi = -40;
        s.ip = "10.20.30.40";
        s.uptime_s = 2 * 3600 + 5 * 60;
        s.pending = 12;
        s.bought = 2;
        s.reminders = 3;
        Same("the status", StatusText(s),
             "📊 Latiddo 0.6.23 (latiddo-proto)\nEstado: Reposo\nBatería: 78 % · cargando\nWi-Fi: Casa · señal muy buena "
             "(-40 dBm)\nEncendido desde hace 2 h 5 min\nLista: 12 por comprar · 2 compradas\nRecordatorios: 3\n"
             "Portal (en casa): http://10.20.30.40");
        s.battery.clear();
        s.reminders = -1;
        s.rssi = -80;
        Check("no battery, reminders unknown, weak signal", !Has(StatusText(s), "Batería") &&
                                                                !Has(StatusText(s), "Recordatorios") &&
                                                                Has(StatusText(s), "señal débil"));
        Same("uptime: seconds", Uptime(30), "menos de 1 min");
        Same("uptime: minutes", Uptime(59 * 60), "59 min");
        Same("uptime: hours", Uptime(3 * 3600), "3 h");
        Same("uptime: days", Uptime(26 * 3600 + 120), "1 d 2 h");
        Check("help: the three buttons", Has(HelpText(false), "🛒 Lista") &&
                                             Has(HelpText(false), "🔔 Recordatorios") && Has(HelpText(false), "⚙️ Más"));
        Check("help, xiaozhi.me: «¿Lo añado?» and what the AI needs",
              Has(HelpText(false), "te preguntaré si lo añado") && Has(HelpText(false), "tu propio servidor"));
        Check("help, own server: the conversation, /fin and /borrar (0.6.29)",
              Has(HelpText(true), "2 min") && Has(HelpText(true), "/fin") && Has(HelpText(true), "/borrar") &&
                  !Has(HelpText(false), "/borrar"));
        Check("help, own server: a loose text goes to the AI",
              Has(HelpText(true), "se lo pregunto a la IA") && !Has(HelpText(true), "si lo añado") &&
                  Has(HelpText(true), "🔔 Recordatorios"));
        Same("typing", TypingBody(42), "{\"chat_id\":42,\"action\":\"typing\"}");
        const Message w = Welcome("Rafa");
        Check("welcome: the name and the fixed keyboard", Has(w.text, "¡Hola, Rafa! Soy Latiddo.") &&
                                                              Has(w.markup, "\"keyboard\":[[{\"text\":\"🛒 Lista\"}") &&
                                                              Has(w.markup, "\"is_persistent\":true") && ValidJson(w.markup));
        Check("welcome: no name", Has(Welcome("").text, "¡Hola! Soy Latiddo."));
        Check("learning: the ID and where to add it", Has(LearnReply(123456789), "Tu ID de Telegram es 123456789.") &&
                                                          Has(LearnReply(1), "Ajustes → Conexiones → Telegram"));
        Same("late", LateNote(), "\n\n(llegó con retraso)");
        Same("toast: bought", BoughtToast("leche", true), "✅ leche");
        Same("toast: to buy again", BoughtToast("leche", false), "☐ leche: otra vez por comprar");
    }

    printf("\n-- failures\n");
    Check("401: the token", Has(FailText(Failure::kHttp, 401), "no acepta el token"));
    Check("404: the token too", Has(FailText(Failure::kHttp, 404), "no acepta el token"));
    Check("409: another program or Latiddo", Has(FailText(Failure::kHttp, 409), "su propio bot"));
    Check("no internet", Has(FailText(Failure::kDns, 0), "¿hay internet?") && Has(FailText(Failure::kTimeout, 0), "¿hay internet?"));
    Check("TLS", Has(FailText(Failure::kTls, 0x8017), "conexión segura"));
    Check("another status", Has(FailText(Failure::kHttp, 502), "(502)"));

    printf("\n-- the portal\n");
    {
        View v;
        v.stored.token = kToken;
        v.stored.ids = {123, -100200};
        v.bot = "@mi_latiddo_bot";
        v.state = "ok";
        v.state_message = "Escuchando";
        v.learn_left_s = 90;
        v.learned.push_back({987654321, "Ana \"la\" de casa", "ana"});
        const std::string json = PortalJson(v);
        Check("valid JSON", ValidJson(json));
        Check("never the token", !Has(json, kToken) && !Has(json, "AAEhBP0av28"));
        Check("masked, ids, groups, the box", Has(json, "\"token\":\"••••••••jkl0\"") && Has(json, "\"ids\":\"123, -100200\"") &&
                                                  Has(json, "\"groups\":true") && Has(json, "\"notify\":{\"reminders\":true}"));
        Check("the bot and its state", Has(json, "\"bot\":\"@mi_latiddo_bot\"") &&
                                           Has(json, "\"state\":{\"kind\":\"ok\",\"message\":\"Escuchando\"}"));
        Check("learning: who wrote", Has(json, "\"learn\":{\"left_s\":90,\"seen\":[{\"id\":\"987654321\",\"name\":\"Ana \\\"la\\\" de casa\","
                                               "\"user\":\"@ana\"}]}"));
        Same("nothing saved", PortalJson(View()),
             "{\"token\":\"\",\"ready\":false,\"ids\":\"\",\"groups\":false,\"notify\":{\"reminders\":true},\"bot\":\"\","
             "\"state\":{\"kind\":\"off\",\"message\":\"\"}}");
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
