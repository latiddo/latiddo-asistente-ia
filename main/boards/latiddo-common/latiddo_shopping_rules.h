#ifndef LATIDDO_SHOPPING_RULES_H
#define LATIDDO_SHOPPING_RULES_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The shopping list (0.6.16): one list, by voice (the tool self.shopping), in the portal (Hoy) and on the
// screen for a few seconds after each voice change. Plain C++ (no ESP-IDF): tests/shopping_test.cc.
// latiddo_shopping keeps it (lnvs, NVS namespace "shopping", key "list": this JSON as a blob) and
// draws it; everything it decides is here.
// - At most kMaxItems (kMaxItemsNoLnvs on a Latiddo still on the old partition table, without lnvs:
//   then it goes in the main nvs, which also holds the Wi-Fi and the settings), kMaxChars each.
// - The same thing twice is one: compared without case, accents, a leading article or a simple plural
//   («Los tomates» = «tomate»); a bought one said again is to buy again.
// - Bought ones stay crossed out for kBoughtKeepSeconds (24 h) from when they were marked, then go by
//   themselves; «Borrar comprados» in the portal takes them away at once.
// - «Vacía la lista» by voice asks first with kConfirmFrom things or more. Latiddo keeps the question
//   (ClearAsk): confirm=true only counts right after it was asked (kConfirmWithinSeconds) and with the
//   same number of things, so a model that sends confirm=true at once still gets the question.
// - Stores: each thing has one, or none («Cualquiera»). The stores are set in the portal (at most
//   kMaxStores); a store said by voice that is not one of them is not created: Latiddo asks first
//   (self.shopping accion=add_store after a yes). «¿Qué tengo que comprar en Mercadona?» reads Mercadona's
//   and the ones of «Cualquiera».
namespace latiddo_shopping_rules {

constexpr int kMaxItems = 40;
constexpr int kMaxItemsNoLnvs = 15;
constexpr size_t kMaxChars = 40;                 // characters (not bytes)
constexpr int kConfirmFrom = 4;
constexpr int64_t kConfirmWithinSeconds = 120;  // the «sí» to «¿Vacío la lista…?»
constexpr int64_t kBoughtKeepSeconds = 24 * 60 * 60;
constexpr int kSayMax = 10;                      // read aloud, then «y N más»
constexpr int kVersion = 1;
constexpr int kMaxStores = 6;
constexpr size_t kMaxStoreChars = 24;
constexpr const char* kAnyStore = "Cualquiera";  // what the portal shows for no store

struct Item {
    uint32_t id = 0;
    std::string text;
    bool bought = false;
    int64_t bought_at = 0;  // UTC seconds; 0: marked without the clock (it starts when the clock is set)
    std::string store;      // one of List::stores, "" = «Cualquiera»
};

struct List {
    std::vector<Item> items;  // in the order they were added
    uint32_t next_id = 1;
    std::vector<std::string> stores;  // the user's stores, in the portal's order
};

// ---------------------------------------------------------------- stores

// Trimmed, spaces collapsed, cut at kMaxStoreChars characters
std::string CleanStore(const std::string& name);
// «», «cualquiera», «cualquier tienda», «da igual», «ninguna»...: no store
bool IsAnyStore(const std::string& said);
// The user's store meant (case and accents aside, «el Mercadona» = «Mercadona»): its name as saved;
// "" with *found false when it is none of them (an «any» word: "" and found true)
std::string ResolveStore(const List& list, const std::string& said, bool* found);
// False and a Spanish reason: empty, «Cualquiera», already there, or kMaxStores already
bool AddStore(List* list, const std::string& name, std::string* error);
bool RenameStore(List* list, const std::string& from, const std::string& to, std::string* error);
// Its things go to «Cualquiera»
bool DeleteStore(List* list, const std::string& name);
// For the tools: «Mercadona no está entre tus tiendas (Carrefour y Lidl)...» and what to do
std::string SayUnknownStore(const List& list, const std::string& said);

// Trimmed, spaces collapsed, control characters out, cut at kMaxChars characters (UTF-8 safe)
std::string CleanItem(const std::string& text);
// For comparing: lower case, no accents, no leading article, each word without a simple plural
std::string Key(const std::string& text);
// «leche, huevos; pan» -> «leche», «huevos», «pan» (commas, semicolons and new lines only: «salsa y
// nachos» stays one), cleaned, empty ones out
std::vector<std::string> Split(const std::string& items);

int Pending(const List& list);  // not bought
int Bought(const List& list);

struct AddResult {
    std::vector<std::string> added;    // new
    std::vector<std::string> already;  // already there to buy
    std::vector<std::string> again;    // were bought: to buy again
    std::vector<std::string> no_room;  // the list is full
    std::vector<std::string> moved;    // already there with another store: now in this one
    std::string store;                 // where they went ("" = «Cualquiera»)
};
// store: already resolved (ResolveStore), "" for «Cualquiera». An item already there keeps its store
// when none is said, and moves to the said one otherwise.
AddResult Add(List* list, const std::string& items, int max_items, const std::string& store = "");

// The item meant by what the user said: the same key; else one whose words contain all the said
// words (or the other way round). none: -1; more than one: -2 (candidates filled)
int Find(const List& list, const std::string& said, std::vector<std::string>* candidates);

struct RemoveResult {
    bool removed = false;
    std::string text;                     // the one removed
    std::vector<std::string> candidates;  // more than one fits: none removed
};
RemoveResult Remove(List* list, const std::string& said);

struct MoveResult {
    bool moved = false;
    std::string text;
    std::vector<std::string> candidates;
};
// «Pasa el detergente a Carrefour» (store resolved, "" = «Cualquiera»)
MoveResult Move(List* list, const std::string& said, const std::string& store);
bool SetStore(List* list, uint32_t id, const std::string& store);  // portal: store must be one of them or ""

bool SetBought(List* list, uint32_t id, bool bought, int64_t now);  // now 0: clock not set
bool Delete(List* list, uint32_t id);
int ClearBought(List* list);
int Clear(List* list);
// Bought ones older than kBoughtKeepSeconds go; one marked without the clock starts counting now.
// Returns how many went (and *changed: anything to save).
int Expire(List* list, int64_t now, bool* changed);

// What Latiddo says
std::string SayAdd(const AddResult& r, int pending);
// store "": everything, by store («En Mercadona: leche y pan. En cualquier tienda: huevos.»); a
// store: that one and «Cualquiera»
std::string SayList(const List& list, const std::string& store = "", bool filtered = false);
std::string SayMove(const MoveResult& r, const std::string& said, const std::string& store);

// The screen's card: the things to buy, a store's first (filtered) then «Cualquiera»
struct Row {
    std::string text;
    std::string store;  // "" = «Cualquiera»
    bool any = false;   // in a filtered view, one of «Cualquiera» (drawn muted)
};
std::vector<Row> ScreenRows(const List& list, const std::string& store, bool filtered);

// The whole list on screen, in pages (0.6.22): the round of the double press and «muéstrame la
// lista». kPageLines lines a page; with stores (the portal's), each store takes a line for its name
// («Mercadona · 3») and one per thing, in the portal's order and «Cualquier tienda» last; empty ones
// are left out. A store goes whole to the next page when it does not fit in this one; one longer
// than a page is cut, and its name comes again on the next page with «(sigue)»; a store's name is
// never the last line of a page. Without stores, only the things. Bought ones are not shown.
constexpr int kPageLines = 6;
constexpr const char* kAnyStoreTitle = "Cualquier tienda";
struct PageLine {
    std::string text;
    bool header = false;  // a store's name
};
using Page = std::vector<PageLine>;
std::vector<Page> Pages(const List& list, int lines = kPageLines);
// A click on page `page` of `pages`: the next page, from the last one back to the first (a loop);
// -1 with a single page (or none): then the round goes on
int NextPage(int page, int pages);
// Under the title: «23 cosas · 1/4», or «5 cosas» on one page
std::string PageNote(int pending, int page, int pages);
std::string SayRemove(const RemoveResult& r, const std::string& said, int pending);
// «Vacía la lista»: true and *ask (for the model) when the question comes first. `confirmed` only
// counts after Latiddo asked: within kConfirmWithinSeconds of `now` (seconds, any monotonic clock) and
// with the same count. Clearing (or fewer than kConfirmFrom) forgets the question.
struct ClearAsk {
    bool asked = false;
    int64_t at = 0;
    int count = 0;
};
std::string SayClear(int count);
bool NeedsConfirm(ClearAsk* state, int count, bool confirmed, int64_t now, std::string* ask);

// Storage: {"v":1,"next":N,"stores":["Mercadona"],"items":[{"id":1,"t":"leche","b":1,"at":1733300000,"s":"Mercadona"}]}
std::string ToJson(const List& list);
// False (and an empty list) when it is not a list of this version; bad items are skipped
bool FromJson(const std::string& json, List* list);

// The portal's list: {"items":[{"id","text","bought","store"}],"stores":[..],"pending","max","max_stores"}
std::string PortalJson(const List& list, int max_items);

}  // namespace latiddo_shopping_rules

#endif  // LATIDDO_SHOPPING_RULES_H
