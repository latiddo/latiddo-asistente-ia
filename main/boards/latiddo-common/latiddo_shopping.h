#ifndef LATIDDO_SHOPPING_H
#define LATIDDO_SHOPPING_H

#include <string>
#include <vector>

#include "latiddo_shopping_rules.h"

// The shopping list (0.6.16): latiddo_shopping_rules decides, this keeps it and offers it.
// - Saved in lnvs (latiddo_lnvs), NVS namespace "shopping", key "list" (a blob: the rules' JSON);
//   40 things, or 15 on a Latiddo without lnvs (then in the main nvs).
// - Voice: one tool, self.shopping, with accion add / list / show / remove / move / clear / add_store
//   (registered by Init(); one and not seven: xiaozhi.me takes at most 32 tools).
//   show («muéstrame la lista»): the list on screen, fixed until a press or another thing.
// - Portal: GET and POST /api/shopping (latiddo_portal), PortalJson() and Portal().
// - Telegram (0.6.23, latiddo_telegram): Snapshot() to show it, Portal() to change it.
// - Screen: after each voice change, the list for kShowMs (latiddo_infos::ShowShopping; the display
//   draws View()). Also during the conversation: it is what the user just asked for.
// - Bought things go by themselves 24 h after being marked (a check every 10 min).
// Every function: any task (a mutex inside).
namespace latiddo_shopping {

constexpr int kShowMs = 8000;

void Init();  // once, from the board's InitializeTools(): load and register the tools

// The double press's round (latiddo_infos): what is left to buy (0: the page is skipped), and the
// whole list on its page (not the last voice change)
int Pending();
void ShowRound();  // from its first page (0.6.22)
// 0.6.22: a click on the list's page shows its next page, from the last one back to the first (a
// loop); false with a single page (or on a card of a voice change, or a store's list): then the
// round goes on
bool NextPage();

// The portal
std::string PortalJson();
// {"action":"add","text","store"} | {"action":"bought","id","bought"} | {"action":"delete","id"} |
// {"action":"store","id","store"} | {"action":"clear_bought"} | {"action":"clear"} |
// {"action":"store_add","name"} | {"action":"store_rename","from","to"} | {"action":"store_delete","name"}
// Returns false and a Spanish reason when it cannot be done.
bool Portal(const std::string& action, int id, bool flag, const std::string& text, const std::string& store,
            const std::string& to, std::string* message);
// 0.6.23 (Telegram): a copy of the list (the bought ones past 24 h already gone)
latiddo_shopping_rules::List Snapshot();

// The screen's card
struct Row {
    std::string text;
    std::string store;  // shown on the right, "" none
    int mark = 0;       // 0 plain, 1 just added, 2 just removed (crossed out), 3 just moved, 4 of «Cualquiera» in a store's view,
                        // 5 a store's name on a page of the whole list (0.6.22)
};
struct View {
    std::string title;      // «Lista de la compra» or the store
    std::string note;       // under it: «5 cosas», «23 cosas · 1/4», «Pasado a Carrefour», «Quitado: pan · quedan 4»...
    std::vector<Row> rows;  // the whole list: one page (0.6.22); a card: all, the screen shows what fits and «y N más»
    std::string empty;      // instead of rows: «La lista está vacía», «La lista está llena»...
    std::string hint;       // under `empty`
};
View GetView();

}  // namespace latiddo_shopping

#endif  // LATIDDO_SHOPPING_H
