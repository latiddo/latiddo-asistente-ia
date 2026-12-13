// Unit tests of latiddo_shopping_rules (the shopping list of 0.6.16: things, stores, voice answers,
// storage), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. shopping_test.cc ../latiddo_shopping_rules.cc ../latiddo_json.cc -o shopping_test
#include <cstdio>
#include <string>
#include <vector>

#include "latiddo_shopping_rules.h"

using namespace latiddo_shopping_rules;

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

size_t Chars(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

const Item* ByText(const List& l, const std::string& t) {
    for (const auto& i : l.items)
        if (i.text == t) return &i;
    return nullptr;
}

List WithStores() {
    List l;
    std::string e;
    AddStore(&l, "Mercadona", &e);
    AddStore(&l, "Carrefour", &e);
    return l;
}

}  // namespace

int main() {
    printf("-- cleaning and keys\n");
    Same("trim and collapse", CleanItem("  papel   de  cocina "), "papel de cocina");
    Same("control characters out", CleanItem("le\x01" "che\t"), "le che");
    Same("cut at 40 characters", CleanItem(std::string(50, 'a')), std::string(40, 'a'));
    {
        std::string ene;
        for (int i = 0; i < 45; i++) ene += "ñ";
        const std::string c = CleanItem(ene);
        Check("cut at 40 characters with ñ (80 bytes, whole characters)", Chars(c) == 40 && c.size() == 80);
    }
    Same("a cut UTF-8 byte at the end dropped", CleanItem("caf\xC3"), "caf");
    Same("stray continuation byte out", CleanItem("pa\x80n"), "pa n");
    Same("key: case and accents", Key("Café"), "cafe");
    Same("key: article", Key("Los tomates"), "tomate");
    Same("key: plural -s", Key("huevos"), "huevo");
    Same("key: plural -es after n", Key("limones"), "limon");
    Same("key: plural -ces", Key("nueces"), "nuez");
    Same("key: panes = pan", Key("panes"), Key("pan"));
    Same("key: only an article stays", Key("la"), "la");
    Check("tomate = tomates = Los Tomates", Key("tomate") == Key("tomates") && Key("Los Tomates") == Key("tomate"));

    printf("\n-- split\n");
    {
        const auto v = Split("leche, huevos; pan\npapel de cocina");
        Check("commas, semicolons, new lines: 4", v.size() == 4 && v[3] == "papel de cocina");
        const auto y = Split("salsa y nachos");
        Check("«salsa y nachos» stays one", y.size() == 1 && y[0] == "salsa y nachos");
        const auto last = Split("pan, huevos, y leche");
        Check("«, y leche»: leche", last.size() == 3 && last[2] == "leche");
        Check("empty parts out", Split(" , ,leche,, ").size() == 1);
        Check("only punctuation: nothing", Split("¿?, !").empty());
    }

    printf("\n-- add\n");
    {
        List l;
        AddResult r = Add(&l, "leche, huevos", kMaxItems);
        Check("two added", r.added.size() == 2 && l.items.size() == 2 && Pending(l) == 2);
        Same("what Latiddo says", SayAdd(r, Pending(l)), "Añadido a la lista: leche y huevos. Hay 2 cosas por comprar.");
        r = Add(&l, "Leche", kMaxItems);
        Check("the same again: already", r.added.empty() && r.already.size() == 1 && l.items.size() == 2);
        Same("... says so", SayAdd(r, Pending(l)), "Ya estaba en la lista: leche.");
        r = Add(&l, "huevo, el huevo", kMaxItems);
        Check("singular and article: the same", r.added.empty() && l.items.size() == 2);
        r = Add(&l, "pan, pan", kMaxItems);
        Check("twice in one sentence: once, not «ya estaba»", r.added.size() == 1 && r.already.empty() && l.items.size() == 3);
        Check("ids are new each time", l.items[0].id == 1 && l.items[2].id == 3 && l.next_id == 4);
        SetBought(&l, l.items[0].id, true, 1000);
        r = Add(&l, "leche", kMaxItems);
        Check("a bought one said again: to buy again", r.again.size() == 1 && !l.items[0].bought && l.items[0].bought_at == 0);
        Same("... says so", SayAdd(r, Pending(l)), "Otra vez por comprar: leche. Hay 3 cosas por comprar.");
        Same("nothing understood", SayAdd(Add(&l, " , ", kMaxItems), Pending(l)), "No he entendido qué añadir a la lista.");
    }
    {
        List l;
        for (int i = 0; i < kMaxItemsNoLnvs; i++) Add(&l, "cosa " + std::to_string(i), kMaxItemsNoLnvs);
        AddResult r = Add(&l, "una más, otra", kMaxItemsNoLnvs);
        Check("full (15 without lnvs): no room for 2", r.no_room.size() == 2 && l.items.size() == 15);
        Check("... says the list is full", SayAdd(r, Pending(l)).find("La lista está llena") == 0);
        List big;
        for (int i = 0; i < 50; i++) Add(&big, "cosa " + std::to_string(i), kMaxItems);
        Check("never more than 40", big.items.size() == 40);
    }

    printf("\n-- find and remove\n");
    {
        List l;
        Add(&l, "leche, tomates, tomate frito, pan de molde, pan", kMaxItems);
        std::vector<std::string> cand;
        Check("exact key wins over contained («pan» with «pan de molde»)", Find(l, "el pan", &cand) == 4);
        Check("«tomate» exact: tomates", Find(l, "tomate", &cand) == 1);
        Check("«frito»: tomate frito", Find(l, "frito", &cand) == 2);
        Check("«molde»: pan de molde", Find(l, "molde", &cand) == 3);
        Add(&l, "leche de avena", kMaxItems);
        Check("«avena»: leche de avena", Find(l, "avena", &cand) == 5);
        Check("nothing: -1", Find(l, "arroz", &cand) == -1);
        List m;
        Add(&m, "tomate frito, tomate triturado", kMaxItems);
        Check("«tomate» with two: -2 and both as candidates", Find(m, "tomate", &cand) == -2 && cand.size() == 2);
        RemoveResult r = Remove(&m, "tomate");
        Check("ambiguous: nothing removed", !r.removed && m.items.size() == 2 && r.candidates.size() == 2);
        Same("... asks which", SayRemove(r, "tomate", Pending(m)),
             "Hay varias parecidas: tomate frito y tomate triturado. Pregunta al usuario cuál quiere quitar.");
        r = Remove(&l, "quita el pan");
        Check("«quita el pan» as said: still finds pan? (words: quita, el, pan) -> contained", r.removed || !r.candidates.empty());
        List k;
        Add(&k, "pan, leche", kMaxItems);
        r = Remove(&k, "el pan");
        Check("«el pan» removed", r.removed && r.text == "pan" && k.items.size() == 1);
        Same("... says it", SayRemove(r, "el pan", Pending(k)), "Quitado de la lista: pan. Quedan 1.");
        r = Remove(&k, "arroz");
        Same("not there", SayRemove(r, "arroz", Pending(k)), "«arroz» no está en la lista.");
    }

    printf("\n-- bought, delete, clear, 24 h\n");
    {
        List l;
        Add(&l, "a1, b2, c3, d4", kMaxItems);
        Check("bought by id", SetBought(&l, 2, true, 5000) && l.items[1].bought && l.items[1].bought_at == 5000);
        Check("unknown id: false", !SetBought(&l, 99, true, 5000));
        Check("bought without the clock: at 0", SetBought(&l, 3, true, 0) && l.items[2].bought_at == 0);
        Check("pending 2, bought 2", Pending(l) == 2 && Bought(l) == 2);
        bool changed = false;
        Check("no clock: nothing expires", Expire(&l, 0, &changed) == 0 && !changed);
        Check("clock set: the one without a time starts now", Expire(&l, 6000, &changed) == 0 && changed &&
                                                                 l.items[2].bought_at == 6000);
        Check("23 h 59 later: still there", Expire(&l, 5000 + kBoughtKeepSeconds - 1, &changed) == 0);
        Check("24 h later: the first goes", Expire(&l, 5000 + kBoughtKeepSeconds, &changed) == 1 && changed &&
                                               l.items.size() == 3);
        Check("... the other at its own 24 h", Expire(&l, 6000 + kBoughtKeepSeconds, &changed) == 1 && l.items.size() == 2);
        SetBought(&l, 1, true, 7000);
        Check("unmark: back to buy, no time", SetBought(&l, 1, false, 7100) && !l.items[0].bought && l.items[0].bought_at == 0);
        SetBought(&l, 1, true, 7000);
        Check("«Borrar comprados»: 1", ClearBought(&l) == 1 && l.items.size() == 1);
        Check("delete by id", Delete(&l, 4) && l.items.empty() && !Delete(&l, 4));
        Add(&l, "x1, x2, x3", kMaxItems);
        Check("clear: 3", Clear(&l) == 3 && l.items.empty());
        Same("clear says", SayClear(3), "Lista vaciada: fuera 3 cosas.");
        Same("clear of an empty list", SayClear(0), "La lista ya estaba vacía.");
    }

    printf("\n-- «vacía la lista»: confirm from 4\n");
    {
        std::string ask;
        ClearAsk q;
        Check("3 things: no question", !NeedsConfirm(&q, 3, false, 1000, &ask) && !q.asked);
        Check("3 things, confirm=true: no question", !NeedsConfirm(&q, 3, true, 1000, &ask));
        Check("4 things: the question", NeedsConfirm(&q, 4, false, 1000, &ask) && q.asked && q.count == 4);
        Check("the question, as said", ask.find("«¿Vacío la lista de 4 cosas?»") != std::string::npos &&
                                           ask.find("accion=clear y confirm=true") != std::string::npos &&
                                           ask.find("Todavía no se ha vaciado") == 0);
        Check("the «sí» (confirm=true) after it: clears", !NeedsConfirm(&q, 4, true, 1010, &ask) && !q.asked);
        Check("then again: asks again", NeedsConfirm(&q, 4, false, 1020, &ask));

        // the DIY's bug (0.6.16, 7fd320c): the model sent confirm=true the first time and it emptied
        q = ClearAsk();
        Check("confirm=true the FIRST time: still the question", NeedsConfirm(&q, 5, true, 2000, &ask) &&
                                                                     ask.find("de 5 cosas?»") != std::string::npos);
        Check("confirm=true twice in a row (the «sí»): clears", !NeedsConfirm(&q, 5, true, 2005, &ask));

        q = ClearAsk();
        NeedsConfirm(&q, 6, false, 3000, &ask);
        Check("the «sí» too late (> 120 s): asks again", NeedsConfirm(&q, 6, true, 3000 + kConfirmWithinSeconds + 1, &ask));
        Check("…and its «sí» in time: clears", !NeedsConfirm(&q, 6, true, 3000 + kConfirmWithinSeconds + 5, &ask));

        q = ClearAsk();
        NeedsConfirm(&q, 4, false, 4000, &ask);
        Check("the list changed (4 → 5) before the «sí»: asks again", NeedsConfirm(&q, 5, true, 4010, &ask) &&
                                                                         ask.find("de 5 cosas?»") != std::string::npos);
        Check("clock went back: asks again", NeedsConfirm(&q, 5, true, 3000, &ask));

        q = ClearAsk();
        NeedsConfirm(&q, 4, false, 5000, &ask);
        Check("down to 3 before the «sí»: no question, and forgotten", !NeedsConfirm(&q, 3, true, 5005, &ask) && !q.asked);
        Check("12 things: «de 12 cosas»", NeedsConfirm(&q, 12, false, 6000, &ask) &&
                                             ask.find("«¿Vacío la lista de 12 cosas?»") != std::string::npos);
    }

    printf("\n-- what Latiddo reads\n");
    {
        List l;
        Same("empty", SayList(l), "La lista de la compra está vacía.");
        Add(&l, "leche", kMaxItems);
        SetBought(&l, 1, true, 10);
        Same("only bought ones", SayList(l), "No queda nada por comprar.");
        Add(&l, "pan, huevos", kMaxItems);
        Same("no stores: plain", SayList(l), "Hay 2 cosas en la lista. pan y huevos.");
        List big;
        for (int i = 1; i <= 13; i++) Add(&big, "cosa " + std::to_string(i), kMaxItems);
        const std::string s = SayList(big);
        Check("13: reads 10 and «Y 3 más.»", s.find("cosa 10") != std::string::npos && s.find("cosa 11") == std::string::npos &&
                                              s.find("Y 3 más.") != std::string::npos);
    }

    printf("\n-- stores\n");
    {
        List l;
        std::string e;
        Check("add Mercadona", AddStore(&l, "  Mercadona ", &e) && l.stores[0] == "Mercadona");
        Check("again (other case): no", !AddStore(&l, "mercadona", &e) && e == "Mercadona ya está entre tus tiendas.");
        Check("«Cualquiera» is not a store", !AddStore(&l, "cualquiera", &e));
        Check("empty: no", !AddStore(&l, "  ", &e));
        for (const char* s : {"Carrefour", "Lidl", "Día", "Aldi", "El mercado"}) AddStore(&l, s, &e);
        Check("6 stores", l.stores.size() == 6);
        Check("a 7th: no, with the reason", !AddStore(&l, "Eroski", &e) && e.find("Ya hay 6 tiendas") == 0);
        Same("store name cut at 24", CleanStore(std::string(30, 'x')), std::string(24, 'x'));
        bool found = false;
        Same("«el Mercadona» = Mercadona", ResolveStore(l, "el Mercadona", &found), "Mercadona");
        Check("... found", found);
        Same("«en el mercado» = El mercado", ResolveStore(l, "en el mercado", &found), "El mercado");
        Same("«dia» = Día", ResolveStore(l, "dia", &found), "Día");
        ResolveStore(l, "cualquier tienda", &found);
        Check("«cualquier tienda»: none, found", found);
        ResolveStore(l, "", &found);
        Check("nothing said: none, found", found);
        Same("Eroski: not found", ResolveStore(l, "Eroski", &found), "");
        Check("... found false", !found);
        Check("IsAnyStore: «da igual», «Cualquiera», «sin tienda»", IsAnyStore("da igual") && IsAnyStore("Cualquiera") &&
                                                                      IsAnyStore("sin tienda") && !IsAnyStore("Lidl"));
        const std::string unk = SayUnknownStore(l, "Eroski");
        Check("unknown with 6: says the maximum, no add", unk.find("Eroski no está") == 0 &&
                                                           unk.find("el máximo") != std::string::npos &&
                                                           unk.find("add_store") == std::string::npos);
        List two = WithStores();
        const std::string ask = SayUnknownStore(two, "eroski");
        Same("unknown with room: asks first", ask,
             "eroski no está entre las tiendas de la lista (Mercadona y Carrefour). Pregunta al usuario si quiere "
             "añadir eroski como tienda; solo si dice que sí, llama a self.shopping con accion=add_store y "
             "store=eroski, y después repite lo que pidió.");
        List none;
        Check("unknown with no stores: «aún no hay ninguna»",
              SayUnknownStore(none, "Lidl").find("(aún no hay ninguna)") != std::string::npos);
    }
    {
        List l = WithStores();
        AddResult r = Add(&l, "leche, pan", kMaxItems, "Mercadona");
        Check("«añade leche y pan en Mercadona»: both in Mercadona", r.added.size() == 2 && l.items[0].store == "Mercadona" &&
                                                                        l.items[1].store == "Mercadona");
        Same("... says where", SayAdd(r, Pending(l)), "Añadido a la lista (Mercadona): leche y pan. Hay 2 cosas por comprar.");
        Add(&l, "huevos, detergente", kMaxItems);
        Check("without a store: «Cualquiera» (empty)", ByText(l, "huevos")->store.empty());
        r = Add(&l, "leche", kMaxItems);
        Check("said again without a store: keeps Mercadona", ByText(l, "leche")->store == "Mercadona" && r.already.size() == 1);
        r = Add(&l, "huevos", kMaxItems, "Carrefour");
        Check("said again with another store: moved", ByText(l, "huevos")->store == "Carrefour" && r.moved.size() == 1);
        Same("... says it", SayAdd(r, Pending(l)), "Pasado a Carrefour: huevos. Hay 4 cosas por comprar.");
        MoveResult m = Move(&l, "el detergente", "Carrefour");
        Check("«pasa el detergente a Carrefour»", m.moved && ByText(l, "detergente")->store == "Carrefour");
        Same("... says it", SayMove(m, "el detergente", "Carrefour"), "detergente: ahora en Carrefour.");
        m = Move(&l, "pan", "");
        Same("to «Cualquiera»", SayMove(m, "pan", ""), "pan: ahora en cualquier tienda.");
        Check("... store empty", ByText(l, "pan")->store.empty());
        m = Move(&l, "arroz", "Carrefour");
        Same("move of one not there", SayMove(m, "arroz", "Carrefour"), "«arroz» no está en la lista.");
        // now: leche (Mercadona), pan (any), huevos (Carrefour), detergente (Carrefour)
        Same("«¿qué hay?»: by store, then any", SayList(l),
             "Hay 4 cosas en la lista. En Mercadona: leche. En Carrefour: huevos y detergente. En cualquier tienda: pan.");
        Same("«¿qué compro en Mercadona?»: Mercadona and any", SayList(l, "Mercadona", true),
             "Para Mercadona hay 2 cosas. En Mercadona: leche. En cualquier tienda: pan.");
        Same("«¿qué compro en cualquier sitio?»: only any", SayList(l, "", true), "Hay 1 cosa en la lista. En cualquier tienda: pan.");
        SetBought(&l, ByText(l, "leche")->id, true, 1);
        SetBought(&l, ByText(l, "pan")->id, true, 1);
        Same("nothing for Mercadona", SayList(l, "Mercadona", true), "No hay nada que comprar en Mercadona.");
        const auto rows = ScreenRows(l, "Carrefour", true);
        Check("screen rows for Carrefour: its 2, bought ones out", rows.size() == 2 && !rows[0].any);
        SetBought(&l, ByText(l, "pan")->id, false, 0);
        const auto rows2 = ScreenRows(l, "Carrefour", true);
        Check("... then the «Cualquiera» ones, muted", rows2.size() == 3 && rows2[2].text == "pan" && rows2[2].any);
        const auto all = ScreenRows(l, "", false);
        Check("all rows: the store kept, none muted", all.size() == 3 && all[0].text == "pan" && all[0].store.empty() &&
                                                    all[1].store == "Carrefour" && !all[1].any && !all[0].any);
        Check("portal: set a store by id", SetStore(&l, ByText(l, "pan")->id, "Mercadona") && ByText(l, "pan")->store == "Mercadona");
        Check("portal: a store that is not one: no", !SetStore(&l, ByText(l, "pan")->id, "Eroski"));
        Check("portal: back to any", SetStore(&l, ByText(l, "pan")->id, ""));
        std::string e;
        Check("rename Carrefour -> Carrefour Express: its things follow",
              RenameStore(&l, "Carrefour", "Carrefour Express", &e) && ByText(l, "huevos")->store == "Carrefour Express");
        Check("rename to an existing one: no", !RenameStore(&l, "Mercadona", "carrefour express", &e));
        Check("delete Carrefour Express: its things to any", DeleteStore(&l, "Carrefour Express") &&
                                                              ByText(l, "huevos")->store.empty() && l.stores.size() == 1);
    }

    printf("\n-- storage\n");
    {
        List l = WithStores();
        Add(&l, "leche \"entera\", pan\\barra", kMaxItems, "Mercadona");
        Add(&l, "ñoquis", kMaxItems);
        SetBought(&l, 2, true, 1733300000);
        const std::string j = ToJson(l);
        List back;
        Check("round trip", FromJson(j, &back) && back.items.size() == 3 && back.items[0].text == "leche \"entera\"" &&
                                back.items[1].text == "pan\\barra" && back.items[1].bought &&
                                back.items[1].bought_at == 1733300000 && back.items[2].text == "ñoquis" &&
                                back.next_id == l.next_id && back.stores == l.stores &&
                                back.items[0].store == "Mercadona" && back.items[2].store.empty());
        Check("other version: false and empty", !FromJson("{\"v\":2,\"items\":[]}", &back) && back.items.empty());
        Check("not JSON: false", !FromJson("{oops", &back));
        Check("cut in half (corrupt): false, empty", !FromJson(j.substr(0, j.size() / 2), &back) && back.items.empty());
        Check("bad items skipped, duplicate ids once, next above the ids",
              FromJson("{\"v\":1,\"next\":1,\"items\":[{\"id\":7,\"t\":\"a\"},{\"id\":7,\"t\":\"b\"},{\"t\":\"c\"},"
                       "{\"id\":2,\"t\":\"   \"},{\"id\":3,\"t\":5}]}",
                       &back) &&
                  back.items.size() == 1 && back.items[0].text == "a" && back.next_id == 8);
        Check("an item's store that is not in stores: any",
              FromJson("{\"v\":1,\"stores\":[\"Lidl\"],\"items\":[{\"id\":1,\"t\":\"a\",\"s\":\"Eroski\"},"
                       "{\"id\":2,\"t\":\"b\",\"s\":\"Lidl\"}]}",
                       &back) &&
                  back.items[0].store.empty() && back.items[1].store == "Lidl");
        Check("more than 6 stores in storage: 6",
              FromJson("{\"v\":1,\"stores\":[\"a1\",\"a2\",\"a3\",\"a4\",\"a5\",\"a6\",\"a7\"],\"items\":[]}", &back) &&
                  back.stores.size() == 6);
        std::string many = "{\"v\":1,\"items\":[";
        for (int i = 1; i <= 60; i++) many += (i > 1 ? "," : "") + std::string("{\"id\":") + std::to_string(i) + ",\"t\":\"x" + std::to_string(i) + "\"}";
        Check("more than 40 in storage: 40", FromJson(many + "]}", &back) && back.items.size() == 40);
        List full;
        for (int i = 0; i < kMaxItems; i++) {
            Add(&full, std::string(kMaxChars - 2, 'a') + std::to_string(i % 10) + std::to_string(i / 10), kMaxItems);
        }
        std::string ee;
        for (int i = 0; i < kMaxStores; i++) AddStore(&full, std::string(kMaxStoreChars - 1, 's') + std::to_string(i), &ee);
        for (auto& it : full.items) it.store = full.stores[it.id % kMaxStores];
        Check("40 × 40 characters with 6 stores: under 6 KB of JSON (ASCII)", ToJson(full).size() < 6 * 1024);
    }

    printf("\n-- the whole list on screen, in pages (0.6.22)\n");
    {
        // "#" a store's name; lines with ",", pages with " | "
        auto Show = [](const std::vector<Page>& pages) {
            std::string s;
            for (size_t p = 0; p < pages.size(); p++) {
                if (p) s += " | ";
                for (size_t k = 0; k < pages[p].size(); k++) {
                    if (k) s += ",";
                    s += (pages[p][k].header ? "#" : "") + pages[p][k].text;
                }
            }
            return s;
        };
        auto NoNameLast = [](const std::vector<Page>& pages) {
            for (const auto& p : pages)
                if (p.empty() || p.back().header || p.size() > static_cast<size_t>(kPageLines)) return false;
            return true;
        };
        List none;
        Check("empty: no page", Pages(none).empty());
        Add(&none, "leche, huevos, pan", kMaxItems);
        Same("no stores: the things only, one page", Show(Pages(none)), "leche,huevos,pan");
        SetBought(&none, ByText(none, "huevos")->id, true, 1000);
        Same("bought ones out", Show(Pages(none)), "leche,pan");
        List many;
        for (int i = 1; i <= 13; i++) Add(&many, "c" + std::to_string(i), kMaxItems);
        const auto mp = Pages(many);
        Check("no stores, 13 things: 6 + 6 + 1", mp.size() == 3 && mp[0].size() == 6 && mp[2].size() == 1 && mp[2][0].text == "c13");

        List s = WithStores();
        Add(&s, "leche, huevos, pan", kMaxItems, "Mercadona");
        Add(&s, "detergente", kMaxItems, "Carrefour");
        Add(&s, "sal", kMaxItems);
        Same("stores grouped on a page while they fit, «Cualquier tienda» last",
             Show(Pages(s)), "#Mercadona · 3,leche,huevos,pan,#Carrefour · 1,detergente | #Cualquier tienda · 1,sal");
        List w = WithStores();
        Add(&w, "leche, huevos, pan", kMaxItems, "Mercadona");
        Add(&w, "lejía, papel, esponja", kMaxItems, "Carrefour");
        Same("a store that does not fit goes whole to the next page",
             Show(Pages(w)), "#Mercadona · 3,leche,huevos,pan | #Carrefour · 3,lejía,papel,esponja");
        List c = WithStores();
        for (int i = 1; i <= 12; i++) Add(&c, "m" + std::to_string(i), kMaxItems, "Mercadona");
        Add(&c, "detergente", kMaxItems, "Carrefour");
        Same("a store longer than a page is cut, «(sigue)» on the next",
             Show(Pages(c)),
             "#Mercadona · 12,m1,m2,m3,m4,m5 | #Mercadona (sigue),m6,m7,m8,m9,m10 | "
             "#Mercadona (sigue),m11,m12,#Carrefour · 1,detergente");
        List o = WithStores();
        for (int i = 1; i <= 4; i++) Add(&o, "m" + std::to_string(i), kMaxItems, "Mercadona");
        for (int i = 1; i <= 8; i++) Add(&o, "k" + std::to_string(i), kMaxItems, "Carrefour");
        const auto op = Pages(o);
        Check("a long store after 5 lines: never its name alone at the end", NoNameLast(op) && op[0].size() == 5 &&
                                                                                  op[1][0].text == "Carrefour · 8");
        List e = WithStores();
        Add(&e, "detergente", kMaxItems, "Carrefour");
        Same("an empty store is left out", Show(Pages(e)), "#Carrefour · 1,detergente");
        List g = WithStores();
        Add(&g, "pan", kMaxItems, "Mercadona");
        g.items[0].store = "Eroski";  // no longer one of them
        Same("a store no longer there: with «Cualquier tienda»", Show(Pages(g)), "#Cualquier tienda · 1,pan");
        List full;
        std::string err;
        for (int i = 0; i < kMaxStores; i++) AddStore(&full, "T" + std::to_string(i), &err);
        for (int i = 0; i < kMaxItems; i++) {
            Add(&full, "cosa" + std::to_string(i), kMaxItems, i % 7 == 6 ? "" : "T" + std::to_string(i % 7));
        }
        const auto fp = Pages(full);
        int things = 0;
        for (const auto& p : fp)
            for (const auto& l : p) things += !l.header;
        Check("40 things in 6 stores and «Cualquiera»: all of them, 6 lines a page at most, no name last",
              things == 40 && NoNameLast(fp) && fp.size() >= 8 && fp.size() <= 10);
        printf("      (40 things in 7 groups: %u pages)\n", static_cast<unsigned>(fp.size()));
        Check("a click: the next page", NextPage(0, 3) == 1 && NextPage(1, 3) == 2);
        Check("... on the last one: back to the first (a loop)", NextPage(2, 3) == 0 && NextPage(1, 2) == 0);
        Check("... one page (or none): the round goes on, never stuck", NextPage(0, 1) == -1 && NextPage(0, 0) == -1 &&
                                                                            NextPage(-1, 0) == -1);
        {
            int p = 0;
            for (int i = 0; i < 4; i++) p = NextPage(p, 4);
            Check("... 4 clicks on 4 pages: page 1 again", p == 0);
        }
        Same("under the title: count and page", PageNote(23, 0, 4), "23 cosas · 1/4");
        Same("... one page: the count only", PageNote(5, 0, 1), "5 cosas");
        Same("... one thing", PageNote(1, 0, 1), "1 cosa");
    }

    printf("\n-- portal JSON\n");
    {
        List l = WithStores();
        Add(&l, "le\"che", kMaxItems, "Carrefour");
        Same("escaped, with stores and limits", PortalJson(l, kMaxItems),
             "{\"items\":[{\"id\":1,\"text\":\"le\\\"che\",\"bought\":false,\"store\":\"Carrefour\"}],"
             "\"stores\":[\"Mercadona\",\"Carrefour\"],\"pending\":1,\"max\":40,\"max_stores\":6}");
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
