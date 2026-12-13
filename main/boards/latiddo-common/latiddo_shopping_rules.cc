#include "latiddo_shopping_rules.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include "latiddo_json.h"

namespace latiddo_shopping_rules {

std::string CleanText(const std::string& text, size_t max_chars);

namespace {

bool IsCont(unsigned char c) {
    return (c & 0xC0) == 0x80;
}

// Lower case, no accents, letters and digits only, single spaces (other characters: a space)
std::string Fold(const std::string& text) {
    std::string out;
    auto put = [&out](char c) {
        if (c == ' ') {
            if (!out.empty() && out.back() != ' ') {
                out += ' ';
            }
        } else {
            out += c;
        }
    };
    for (size_t i = 0; i < text.size(); i++) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) {
            put(std::isalnum(c) ? static_cast<char>(std::tolower(c)) : ' ');
            continue;
        }
        if (c == 0xC3 && i + 1 < text.size()) {
            const unsigned char d = static_cast<unsigned char>(text[++i]) | 0x20;
            const char plain = d == 0xA1 || d == 0xA0 || d == 0xA4 ? 'a'
                             : d == 0xA9 || d == 0xA8 || d == 0xAB ? 'e'
                             : d == 0xAD || d == 0xAC || d == 0xAF ? 'i'
                             : d == 0xB3 || d == 0xB2 || d == 0xB6 ? 'o'
                             : d == 0xBA || d == 0xB9 || d == 0xBC ? 'u'
                             : d == 0xB1                           ? 'n'
                             : d == 0xA7                           ? 'c'
                                                                   : ' ';
            put(plain);
            continue;
        }
        while (i + 1 < text.size() && IsCont(static_cast<unsigned char>(text[i + 1]))) {
            i++;
        }
        put(' ');
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::vector<std::string> Words(const std::string& folded) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start < folded.size()) {
        size_t end = folded.find(' ', start);
        if (end == std::string::npos) {
            end = folded.size();
        }
        if (end > start) {
            out.push_back(folded.substr(start, end - start));
        }
        start = end + 1;
    }
    return out;
}

// «tomates» -> «tomate», «limones» -> «limon», «nueces» -> «nuez», «panes» -> «pan»
std::string Singular(const std::string& w) {
    if (w.size() <= 3 || w.back() != 's') {
        return w;
    }
    if (w.size() > 4 && w.compare(w.size() - 3, 3, "ces") == 0) {
        return w.substr(0, w.size() - 3) + "z";
    }
    if (w.size() > 4 && w[w.size() - 2] == 'e' && std::string("lrndj").find(w[w.size() - 3]) != std::string::npos) {
        return w.substr(0, w.size() - 2);
    }
    return w.substr(0, w.size() - 1);
}

bool IsArticle(const std::string& w) {
    static const char* const kArticles[] = {"el", "la", "los", "las", "un", "una", "unos", "unas", "lo"};
    for (const char* a : kArticles) {
        if (w == a) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> KeyWords(const std::string& text) {
    std::vector<std::string> words = Words(Fold(text));
    while (words.size() > 1 && IsArticle(words.front())) {
        words.erase(words.begin());
    }
    for (auto& w : words) {
        w = Singular(w);
    }
    return words;
}

// All of `part` in `whole` (as whole words)
bool Contains(const std::vector<std::string>& whole, const std::vector<std::string>& part) {
    if (part.empty()) {
        return false;
    }
    for (const auto& p : part) {
        if (std::find(whole.begin(), whole.end(), p) == whole.end()) {
            return false;
        }
    }
    return true;
}

// «a», «a y b», «a, b y c»
std::string JoinY(const std::vector<std::string>& v) {
    std::string out;
    for (size_t i = 0; i < v.size(); i++) {
        if (i > 0) {
            out += i + 1 == v.size() ? " y " : ", ";
        }
        out += v[i];
    }
    return out;
}

std::string JsonString(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out + "\"";
}

std::string Things(int n) {
    return std::to_string(n) + (n == 1 ? " cosa" : " cosas");
}

}  // namespace

std::string CleanText(const std::string& text, size_t max_chars) {
    std::string out;
    size_t chars = 0;
    bool space = false;
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        size_t len = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
        if (i + len > text.size()) {
            break;  // a cut character at the end
        }
        bool ok = len == 1 ? c >= 0x20 && c != 0x7F : true;
        for (size_t k = 1; k < len && ok; k++) {
            ok = IsCont(static_cast<unsigned char>(text[i + k]));
        }
        if (len == 1 && c >= 0x80) {
            ok = false;  // a stray continuation byte
        }
        if (!ok || c == ' ' || c == '\t') {
            space = !out.empty();
            i += ok ? len : 1;
            continue;
        }
        if (chars + (space ? 1 : 0) + 1 > max_chars) {
            break;
        }
        if (space) {
            out += ' ';
            chars++;
            space = false;
        }
        out.append(text, i, len);
        chars++;
        i += len;
    }
    return out;
}

std::string CleanItem(const std::string& text) {
    return CleanText(text, kMaxChars);
}

std::string Key(const std::string& text) {
    std::string out;
    for (const auto& w : KeyWords(text)) {
        if (!out.empty()) {
            out += ' ';
        }
        out += w;
    }
    return out;
}

std::vector<std::string> Split(const std::string& items) {
    std::vector<std::string> out;
    std::string cur;
    auto flush = [&]() {
        std::string c = CleanItem(cur);
        // «y leche» at the start of the last one («pan, huevos, y leche»)
        if (c.size() > 2 && (c.rfind("y ", 0) == 0 || c.rfind("Y ", 0) == 0)) {
            c = CleanItem(c.substr(2));
        }
        if (!c.empty() && !Key(c).empty()) {
            out.push_back(c);
        }
        cur.clear();
    };
    for (char ch : items) {
        if (ch == ',' || ch == ';' || ch == '\n') {
            flush();
        } else {
            cur += ch;
        }
    }
    flush();
    return out;
}

// ---------------------------------------------------------------- stores

std::string CleanStore(const std::string& name) {
    return CleanText(name, kMaxStoreChars);
}

bool IsAnyStore(const std::string& said) {
    const std::string f = Fold(said);
    static const char* const kAny[] = {"", "cualquiera", "cualquier tienda", "cualquier sitio", "cualquier lado",
                                       "da igual", "ninguna", "ninguna tienda", "sin tienda", "cualquier super",
                                       "cualquier supermercado"};
    for (const char* a : kAny) {
        if (f == a) {
            return true;
        }
    }
    return false;
}

namespace {
std::string StoreKey(const std::string& name) {
    std::vector<std::string> w = Words(Fold(name));
    while (w.size() > 1 && (IsArticle(w.front()) || w.front() == "en" || w.front() == "al" || w.front() == "del")) {
        w.erase(w.begin());
    }
    std::string out;
    for (const auto& x : w) {
        out += (out.empty() ? "" : " ") + x;
    }
    return out;
}
}  // namespace

std::string ResolveStore(const List& list, const std::string& said, bool* found) {
    if (IsAnyStore(said)) {
        *found = true;
        return "";
    }
    const std::string key = StoreKey(said);
    for (const auto& st : list.stores) {
        if (StoreKey(st) == key) {
            *found = true;
            return st;
        }
    }
    *found = false;
    return "";
}

bool AddStore(List* list, const std::string& name, std::string* error) {
    const std::string clean = CleanStore(name);
    if (clean.empty() || StoreKey(clean).empty()) {
        *error = "Escribe el nombre de la tienda.";
        return false;
    }
    if (IsAnyStore(clean)) {
        *error = "«Cualquiera» ya está: es para lo que no tiene tienda.";
        return false;
    }
    bool found = false;
    const std::string existing = ResolveStore(*list, clean, &found);
    if (found) {
        *error = existing + " ya está entre tus tiendas.";
        return false;
    }
    if (static_cast<int>(list->stores.size()) >= kMaxStores) {
        *error = "Ya hay " + std::to_string(kMaxStores) + " tiendas: quita una en el portal para añadir otra.";
        return false;
    }
    list->stores.push_back(clean);
    return true;
}

bool RenameStore(List* list, const std::string& from, const std::string& to, std::string* error) {
    auto it = std::find(list->stores.begin(), list->stores.end(), from);
    if (it == list->stores.end()) {
        *error = "Esa tienda ya no está.";
        return false;
    }
    const std::string clean = CleanStore(to);
    if (clean.empty() || StoreKey(clean).empty() || IsAnyStore(clean)) {
        *error = "Escribe el nombre de la tienda.";
        return false;
    }
    for (const auto& st : list->stores) {
        if (st != from && StoreKey(st) == StoreKey(clean)) {
            *error = clean + " ya está entre tus tiendas.";
            return false;
        }
    }
    *it = clean;
    for (auto& i : list->items) {
        if (i.store == from) {
            i.store = clean;
        }
    }
    return true;
}

bool DeleteStore(List* list, const std::string& name) {
    auto it = std::find(list->stores.begin(), list->stores.end(), name);
    if (it == list->stores.end()) {
        return false;
    }
    list->stores.erase(it);
    for (auto& i : list->items) {
        if (i.store == name) {
            i.store.clear();
        }
    }
    return true;
}

std::string SayUnknownStore(const List& list, const std::string& said) {
    const std::string name = CleanStore(said);
    std::string out = name + " no está entre las tiendas de la lista";
    out += list.stores.empty() ? " (aún no hay ninguna)." : " (" + JoinY(list.stores) + ").";
    if (static_cast<int>(list.stores.size()) >= kMaxStores) {
        return out + " Ya hay " + std::to_string(kMaxStores) + ", el máximo: dile al usuario que quite una en el portal o "
               "que elija una de esas.";
    }
    return out + " Pregunta al usuario si quiere añadir " + name + " como tienda; solo si dice que sí, llama a "
           "self.shopping con accion=add_store y store=" + name + ", y después repite lo que pidió.";
}

int Pending(const List& list) {
    return static_cast<int>(std::count_if(list.items.begin(), list.items.end(), [](const Item& i) { return !i.bought; }));
}

int Bought(const List& list) {
    return static_cast<int>(list.items.size()) - Pending(list);
}

AddResult Add(List* list, const std::string& items, int max_items, const std::string& store) {
    AddResult r;
    r.store = store;
    for (const std::string& text : Split(items)) {
        const std::string key = Key(text);
        auto it = std::find_if(list->items.begin(), list->items.end(), [&](const Item& i) { return Key(i.text) == key; });
        if (it != list->items.end()) {
            const bool move = !store.empty() && it->store != store;
            if (move) {
                it->store = store;
            }
            if (it->bought) {
                it->bought = false;
                it->bought_at = 0;
                r.again.push_back(it->text);
            } else if (std::find(r.added.begin(), r.added.end(), it->text) != r.added.end()) {
                // said twice in the same sentence
            } else if (move) {
                r.moved.push_back(it->text);
            } else {
                r.already.push_back(it->text);
            }
            continue;
        }
        if (static_cast<int>(list->items.size()) >= max_items) {
            r.no_room.push_back(text);
            continue;
        }
        Item item;
        item.id = list->next_id++;
        item.text = text;
        item.store = store;
        list->items.push_back(item);
        r.added.push_back(text);
    }
    return r;
}

int Find(const List& list, const std::string& said, std::vector<std::string>* candidates) {
    const std::string key = Key(said);
    if (key.empty()) {
        return -1;
    }
    for (size_t i = 0; i < list.items.size(); i++) {
        if (Key(list.items[i].text) == key) {
            return static_cast<int>(i);
        }
    }
    const std::vector<std::string> words = KeyWords(said);
    std::vector<int> fits;
    for (size_t i = 0; i < list.items.size(); i++) {
        const std::vector<std::string> item = KeyWords(list.items[i].text);
        if (Contains(item, words) || Contains(words, item)) {
            fits.push_back(static_cast<int>(i));
        }
    }
    if (fits.size() == 1) {
        return fits[0];
    }
    if (fits.empty()) {
        return -1;
    }
    if (candidates != nullptr) {
        candidates->clear();
        for (int i : fits) {
            candidates->push_back(list.items[i].text);
        }
    }
    return -2;
}

RemoveResult Remove(List* list, const std::string& said) {
    RemoveResult r;
    const int i = Find(*list, said, &r.candidates);
    if (i >= 0) {
        r.removed = true;
        r.text = list->items[i].text;
        r.candidates.clear();
        list->items.erase(list->items.begin() + i);
    } else if (i == -1) {
        r.candidates.clear();
    }
    return r;
}

MoveResult Move(List* list, const std::string& said, const std::string& store) {
    MoveResult r;
    const int i = Find(*list, said, &r.candidates);
    if (i >= 0) {
        r.moved = true;
        r.text = list->items[i].text;
        r.candidates.clear();
        list->items[i].store = store;
    } else if (i == -1) {
        r.candidates.clear();
    }
    return r;
}

bool SetStore(List* list, uint32_t id, const std::string& store) {
    if (!store.empty() && std::find(list->stores.begin(), list->stores.end(), store) == list->stores.end()) {
        return false;
    }
    for (auto& i : list->items) {
        if (i.id == id) {
            i.store = store;
            return true;
        }
    }
    return false;
}

bool SetBought(List* list, uint32_t id, bool bought, int64_t now) {
    for (auto& i : list->items) {
        if (i.id == id) {
            i.bought = bought;
            i.bought_at = bought ? (now > 0 ? now : 0) : 0;
            return true;
        }
    }
    return false;
}

bool Delete(List* list, uint32_t id) {
    auto it = std::find_if(list->items.begin(), list->items.end(), [id](const Item& i) { return i.id == id; });
    if (it == list->items.end()) {
        return false;
    }
    list->items.erase(it);
    return true;
}

int ClearBought(List* list) {
    const size_t before = list->items.size();
    list->items.erase(std::remove_if(list->items.begin(), list->items.end(), [](const Item& i) { return i.bought; }),
                      list->items.end());
    return static_cast<int>(before - list->items.size());
}

int Clear(List* list) {
    const int n = static_cast<int>(list->items.size());
    list->items.clear();
    return n;
}

int Expire(List* list, int64_t now, bool* changed) {
    if (changed != nullptr) {
        *changed = false;
    }
    if (now <= 0) {
        return 0;  // no clock: nothing is old yet
    }
    int gone = 0;
    for (auto it = list->items.begin(); it != list->items.end();) {
        if (it->bought && it->bought_at == 0) {
            it->bought_at = now;  // marked before the clock was set: 24 h from now
            if (changed != nullptr) {
                *changed = true;
            }
        }
        if (it->bought && now - it->bought_at >= kBoughtKeepSeconds) {
            it = list->items.erase(it);
            gone++;
            if (changed != nullptr) {
                *changed = true;
            }
        } else {
            ++it;
        }
    }
    return gone;
}

std::string SayAdd(const AddResult& r, int pending) {
    std::string out;
    auto sentence = [&out](const std::string& s) {
        if (!out.empty()) {
            out += ' ';
        }
        out += s;
    };
    const std::string where = r.store.empty() ? "" : " (" + r.store + ")";
    if (!r.added.empty()) {
        sentence("Añadido a la lista" + where + ": " + JoinY(r.added) + ".");
    }
    if (!r.moved.empty()) {
        sentence("Pasado a " + r.store + ": " + JoinY(r.moved) + ".");
    }
    if (!r.again.empty()) {
        sentence("Otra vez por comprar: " + JoinY(r.again) + ".");
    }
    if (!r.already.empty()) {
        sentence((r.already.size() == 1 ? "Ya estaba en la lista: " : "Ya estaban en la lista: ") + JoinY(r.already) + ".");
    }
    if (!r.no_room.empty()) {
        sentence("La lista está llena; no caben: " + JoinY(r.no_room) + ".");
    }
    if (out.empty()) {
        return "No he entendido qué añadir a la lista.";
    }
    if (!r.added.empty() || !r.again.empty() || !r.moved.empty()) {
        sentence("Hay " + Things(pending) + " por comprar.");
    }
    return out;
}

std::string SayList(const List& list, const std::string& store, bool filtered) {
    // the groups in order: the store asked (or every store, in the portal's order), then «Cualquiera»
    std::vector<std::string> groups;
    if (filtered) {
        if (!store.empty()) {
            groups.push_back(store);
        }
    } else {
        groups = list.stores;
    }
    groups.push_back("");
    int total = 0;
    int said = 0;
    std::string out;
    for (const auto& g : groups) {
        std::vector<std::string> names;
        for (const auto& i : list.items) {
            if (!i.bought && i.store == g) {
                names.push_back(i.text);
            }
        }
        total += static_cast<int>(names.size());
        if (names.empty() || said >= kSayMax) {
            continue;
        }
        if (said + static_cast<int>(names.size()) > kSayMax) {
            names.resize(kSayMax - said);
        }
        said += static_cast<int>(names.size());
        const bool only_any = g.empty() && out.empty() && (!filtered || store.empty()) && list.stores.empty();
        out += (out.empty() ? "" : " ") + std::string(only_any ? "" : g.empty() ? "En cualquier tienda: " : "En " + g + ": ") +
               JoinY(names) + ".";
    }
    if (total == 0) {
        if (filtered && !store.empty()) {
            return "No hay nada que comprar en " + store + ".";
        }
        return list.items.empty() ? "La lista de la compra está vacía." : "No queda nada por comprar.";
    }
    std::string head = filtered && !store.empty() ? "Para " + store + " hay " + Things(total) + ". "
                                                    : "Hay " + Things(total) + " en la lista. ";
    if (total > said) {
        out += " Y " + std::to_string(total - said) + " más.";
    }
    return head + out;
}

std::string SayMove(const MoveResult& r, const std::string& said, const std::string& store) {
    if (r.moved) {
        return r.text + (store.empty() ? ": ahora en cualquier tienda." : ": ahora en " + store + ".");
    }
    if (!r.candidates.empty()) {
        return "Hay varias parecidas: " + JoinY(r.candidates) + ". Pregunta al usuario cuál quiere pasar.";
    }
    return "«" + CleanItem(said) + "» no está en la lista.";
}

std::vector<Row> ScreenRows(const List& list, const std::string& store, bool filtered) {
    std::vector<Row> rows;
    auto take = [&](bool want_any_group, const std::string& g) {
        for (const auto& i : list.items) {
            if (i.bought) {
                continue;
            }
            if (want_any_group ? !i.store.empty() : (!g.empty() && i.store != g)) {
                continue;
            }
            Row r;
            r.text = i.text;
            r.store = i.store;
            r.any = filtered && i.store.empty();
            rows.push_back(r);
        }
    };
    if (filtered && !store.empty()) {
        take(false, store);
        take(true, "");
    } else {
        take(false, "");
    }
    return rows;
}

std::vector<Page> Pages(const List& list, int lines) {
    if (lines < 2) {
        lines = 2;  // a name and a thing at least
    }
    // The groups: the user's stores in order, then «Cualquiera» (and any store no longer one of them)
    std::vector<std::string> order = list.stores;
    const bool headers = !list.stores.empty();
    std::vector<std::vector<std::string>> groups(order.size() + 1);
    for (const auto& i : list.items) {
        if (i.bought) {
            continue;
        }
        size_t g = order.size();
        for (size_t k = 0; k < order.size(); k++) {
            if (order[k] == i.store) {
                g = k;
                break;
            }
        }
        groups[g].push_back(i.text);
    }
    std::vector<Page> pages;
    Page page;
    auto flush = [&]() {
        if (!page.empty()) {
            pages.push_back(page);
            page.clear();
        }
    };
    for (size_t g = 0; g < groups.size(); g++) {
        const auto& things = groups[g];
        if (things.empty()) {
            continue;
        }
        if (!headers) {
            for (const auto& t : things) {
                if (static_cast<int>(page.size()) == lines) flush();
                page.push_back({t, false});
            }
            continue;
        }
        const std::string name = g < order.size() ? order[g] : kAnyStoreTitle;
        const int need = 1 + static_cast<int>(things.size());
        const int room = lines - static_cast<int>(page.size());
        if (need > room && need <= lines) {
            flush();  // whole on the next page
        } else if (need > room && room < 2) {
            flush();  // too long for any page: cut, but never a name alone at the end
        }
        page.push_back({name + " · " + std::to_string(things.size()), true});
        for (const auto& t : things) {
            if (static_cast<int>(page.size()) == lines) {
                flush();
                page.push_back({name + " (sigue)", true});
            }
            page.push_back({t, false});
        }
    }
    flush();
    return pages;
}

int NextPage(int page, int pages) {
    if (pages < 2) {
        return -1;  // one page (or none): the round goes on, so the screen never gets stuck
    }
    return page + 1 < pages ? page + 1 : 0;  // a loop: from the last page back to the first
}

std::string PageNote(int pending, int page, int pages) {
    std::string note = std::to_string(pending) + (pending == 1 ? " cosa" : " cosas");
    if (pages > 1) {
        note += " · " + std::to_string(page + 1) + "/" + std::to_string(pages);
    }
    return note;
}

std::string SayRemove(const RemoveResult& r, const std::string& said, int pending) {
    if (r.removed) {
        return "Quitado de la lista: " + r.text + ". " + (pending == 0 ? std::string("No queda nada por comprar.")
                                                                         : "Quedan " + std::to_string(pending) + ".");
    }
    if (!r.candidates.empty()) {
        return "Hay varias parecidas: " + JoinY(r.candidates) + ". Pregunta al usuario cuál quiere quitar.";
    }
    return "«" + CleanItem(said) + "» no está en la lista.";
}

std::string SayClear(int count) {
    return count == 0 ? "La lista ya estaba vacía." : "Lista vaciada: fuera " + Things(count) + ".";
}

bool NeedsConfirm(ClearAsk* state, int count, bool confirmed, int64_t now, std::string* ask) {
    if (count < kConfirmFrom) {
        *state = ClearAsk();
        return false;
    }
    if (confirmed && state->asked && state->count == count && now >= state->at &&
        now - state->at <= kConfirmWithinSeconds) {
        *state = ClearAsk();  // the «sí» to the question Latiddo asked
        return false;
    }
    state->asked = true;
    state->at = now;
    state->count = count;
    if (ask != nullptr) {
        *ask = "Todavía no se ha vaciado: hay " + Things(count) + " en la lista. Pregunta al usuario exactamente: "
               "«¿Vacío la lista de " + Things(count) + "?». Solo si dice que sí, llama otra vez a "
               "self.shopping con accion=clear y confirm=true; si dice que no, déjala como está.";
    }
    return true;
}

std::string ToJson(const List& list) {
    std::string out = "{\"v\":" + std::to_string(kVersion) + ",\"next\":" + std::to_string(list.next_id) + ",\"stores\":[";
    for (size_t k = 0; k < list.stores.size(); k++) {
        out += (k > 0 ? "," : "") + JsonString(list.stores[k]);
    }
    out += "],\"items\":[";
    for (size_t k = 0; k < list.items.size(); k++) {
        const Item& i = list.items[k];
        if (k > 0) {
            out += ',';
        }
        out += "{\"id\":" + std::to_string(i.id) + ",\"t\":" + JsonString(i.text) + ",\"b\":" + (i.bought ? "1" : "0") +
               ",\"at\":" + std::to_string(static_cast<long long>(i.bought_at)) +
               (i.store.empty() ? "" : ",\"s\":" + JsonString(i.store)) + "}";
    }
    return out + "]}";
}

bool FromJson(const std::string& json, List* list) {
    *list = List();
    latiddo_json::Value root;
    double v = 0;
    if (!latiddo_json::Parse(json, &root) || !root.IsObject() || !root.Number("v", &v) ||
        static_cast<int>(v) != kVersion) {
        return false;
    }
    const latiddo_json::Value* stores = root.Get("stores");
    if (stores != nullptr && stores->IsArray()) {
        for (const auto& e : stores->array) {
            std::string error;
            if (e.IsString()) {
                AddStore(list, e.string, &error);  // cleaned, no duplicates, at most kMaxStores
            }
        }
    }
    const latiddo_json::Value* items = root.Get("items");
    if (items == nullptr || !items->IsArray()) {
        return false;
    }
    uint32_t max_id = 0;
    for (const auto& e : items->array) {
        double id = 0;
        std::string t;
        if (!e.IsObject() || !e.Number("id", &id) || id < 1 || id > 4e9 || !e.String("t", &t)) {
            continue;
        }
        Item item;
        item.id = static_cast<uint32_t>(id);
        item.text = CleanItem(t);
        if (item.text.empty() ||
            std::any_of(list->items.begin(), list->items.end(), [&](const Item& o) { return o.id == item.id; })) {
            continue;
        }
        double b = 0, at = 0;
        e.Number("b", &b);
        e.Number("at", &at);
        item.bought = b != 0;
        item.bought_at = item.bought && at > 0 ? static_cast<int64_t>(at) : 0;
        std::string st;
        if (e.String("s", &st) &&
            std::find(list->stores.begin(), list->stores.end(), st) != list->stores.end()) {
            item.store = st;  // a store that is no longer there: «Cualquiera»
        }
        max_id = std::max(max_id, item.id);
        list->items.push_back(item);
        if (static_cast<int>(list->items.size()) >= kMaxItems) {
            break;
        }
    }
    double next = 0;
    root.Number("next", &next);
    list->next_id = std::max<uint32_t>(next >= 1 && next < 4e9 ? static_cast<uint32_t>(next) : 1, max_id + 1);
    return true;
}

std::string PortalJson(const List& list, int max_items) {
    std::string out = "{\"items\":[";
    for (size_t k = 0; k < list.items.size(); k++) {
        const Item& i = list.items[k];
        if (k > 0) {
            out += ',';
        }
        out += "{\"id\":" + std::to_string(i.id) + ",\"text\":" + JsonString(i.text) +
               ",\"bought\":" + (i.bought ? "true" : "false") + ",\"store\":" + JsonString(i.store) + "}";
    }
    out += "],\"stores\":[";
    for (size_t k = 0; k < list.stores.size(); k++) {
        out += (k > 0 ? "," : "") + JsonString(list.stores[k]);
    }
    return out + "],\"pending\":" + std::to_string(Pending(list)) + ",\"max\":" + std::to_string(max_items) +
           ",\"max_stores\":" + std::to_string(kMaxStores) + "}";
}

}  // namespace latiddo_shopping_rules
