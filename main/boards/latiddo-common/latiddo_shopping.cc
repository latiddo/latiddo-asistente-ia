#include "latiddo_shopping.h"

#include <algorithm>
#include <ctime>
#include <mutex>

#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>

#include "application.h"
#include "latiddo_clock.h"
#include "latiddo_conversation.h"
#include "latiddo_infos.h"
#include "latiddo_lnvs.h"
#include "latiddo_shopping_rules.h"
#include "mcp_server.h"

#define TAG "LatiddoShopping"

namespace latiddo_shopping {

namespace rules = latiddo_shopping_rules;

namespace {

constexpr const char* kNamespace = "shopping";
constexpr const char* kKey = "list";
constexpr uint64_t kExpireEveryUs = 10ULL * 60 * 1000000;

std::mutex mutex;
rules::List list;
int max_items = rules::kMaxItemsNoLnvs;
bool loaded = false;
esp_timer_handle_t timer = nullptr;
rules::ClearAsk clear_ask;  // «¿Vacío la lista de N cosas?» asked (under mutex)

// What the last voice change was, for the screen's card
enum class Kind { kList, kAdd, kMove, kRemove, kClear, kFull };
struct Last {
    Kind kind = Kind::kList;
    std::vector<std::string> added;  // texts
    std::vector<std::string> moved;
    std::string removed;
    std::string store;               // the store of the change, or of the list asked for
    bool filtered = false;           // «¿qué compro en Mercadona?»
};
Last last;
int page_index = 0;  // 0.6.22: the page of the whole list on screen (a click shows the next one)

int64_t Now() {
    return latiddo_clock::IsValid() ? static_cast<int64_t>(time(nullptr)) : 0;
}

// Under the mutex
void SaveLocked() {
    const std::string json = rules::ToJson(list);
    nvs_handle_t nvs;
    esp_err_t err = latiddo_lnvs::Open(kNamespace, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_blob(nvs, kKey, json.data(), json.size());
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not save the list (%s, %u bytes)", esp_err_to_name(err), static_cast<unsigned>(json.size()));
    }
}

void LoadLocked() {
    max_items = latiddo_lnvs::Available() ? rules::kMaxItems : rules::kMaxItemsNoLnvs;
    nvs_handle_t nvs;
    if (latiddo_lnvs::Open(kNamespace, NVS_READONLY, &nvs) != ESP_OK) {
        loaded = true;
        return;  // nothing saved yet
    }
    size_t size = 0;
    if (nvs_get_blob(nvs, kKey, nullptr, &size) == ESP_OK && size > 0 && size < 16 * 1024) {
        std::string json(size, '\0');
        if (nvs_get_blob(nvs, kKey, json.data(), &size) == ESP_OK && !rules::FromJson(json, &list)) {
            ESP_LOGW(TAG, "The saved list is not readable: starting empty");
        }
    }
    nvs_close(nvs);
    while (static_cast<int>(list.items.size()) > max_items) {
        list.items.pop_back();
    }
    loaded = true;
    ESP_LOGI(TAG, "List: %u things, %u stores (max %d)", static_cast<unsigned>(list.items.size()),
             static_cast<unsigned>(list.stores.size()), max_items);
}

void EnsureLoaded() {
    if (!loaded) {
        LoadLocked();
    }
}

void ExpireLocked() {
    bool changed = false;
    const int gone = rules::Expire(&list, Now(), &changed);
    if (gone > 0) {
        ESP_LOGI(TAG, "%d bought things gone (24 h)", gone);
    }
    if (changed) {
        SaveLocked();
    }
}

// After a voice change or a question: the card on screen for a few seconds
void ShowCard(const Last& l) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        last = l;
        page_index = 0;
    }
    latiddo_infos::ShowShopping(kShowMs);
}

// ---------------------------------------------------------------- voice

ToolResult AddTool(const std::string& items, const std::string& store_said) {
    Last l;
    std::string say;
    {
        std::lock_guard<std::mutex> lock(mutex);
        EnsureLoaded();
        bool found = true;
        const std::string store = rules::ResolveStore(list, store_said, &found);
        if (!found) {
            return rules::SayUnknownStore(list, store_said);  // a question: the conversation goes on
        }
        const rules::AddResult r = rules::Add(&list, items, max_items, store);
        if (r.added.empty() && r.again.empty() && r.moved.empty() && r.already.empty() && r.no_room.empty()) {
            return std::unexpected(std::string("No he entendido qué añadir. Pásalo separado por comas («leche, huevos»)."));
        }
        if (!r.added.empty() || !r.again.empty() || !r.moved.empty()) {
            SaveLocked();
        }
        say = rules::SayAdd(r, rules::Pending(list));
        l.kind = r.added.empty() && r.again.empty() && r.moved.empty() && !r.no_room.empty() ? Kind::kFull : Kind::kAdd;
        l.added = r.added;
        l.added.insert(l.added.end(), r.again.begin(), r.again.end());
        l.moved = r.moved;
        l.store = store;
        ESP_LOGI(TAG, "self.shopping add: %u added, %u again, %u moved, %u already, %u no room (store \"%s\")",
                 static_cast<unsigned>(r.added.size()), static_cast<unsigned>(r.again.size()),
                 static_cast<unsigned>(r.moved.size()), static_cast<unsigned>(r.already.size()),
                 static_cast<unsigned>(r.no_room.size()), store.c_str());
    }
    ShowCard(l);
    return latiddo_conversation::Closing(say);
}

// «Muéstrame la lista», «abre la lista de la compra»: the screen, fixed (latiddo_infos::kFixed)
ToolResult ShowTool(const std::string& store_said) {
    Last l;
    std::string say;
    {
        std::lock_guard<std::mutex> lock(mutex);
        EnsureLoaded();
        ExpireLocked();
        bool found = true;
        const std::string store = rules::ResolveStore(list, store_said, &found);
        const int pending = rules::Pending(list);
        l.kind = Kind::kList;
        l.store = found ? store : "";
        l.filtered = found && !store_said.empty() && !store.empty();
        auto things = [](int n) { return std::to_string(n) + (n == 1 ? " cosa" : " cosas"); };
        if (!found) {
            say = rules::CleanStore(store_said) + " no está entre tus tiendas: te enseño la lista entera.";
        } else if (list.items.empty()) {
            say = "La lista está vacía.";
        } else if (pending == 0) {
            say = "No queda nada por comprar.";
        } else if (l.filtered) {
            say = "Ahí tienes lo de " + store + ".";
        } else {
            say = "Ahí tienes la lista: " + things(pending) + ".";
        }
        ESP_LOGI(TAG, "self.shopping show: %d to buy (store \"%s\")", pending, l.store.c_str());
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        last = l;
        page_index = 0;
    }
    latiddo_infos::ShowShopping(latiddo_infos::kFixed);
    return latiddo_conversation::Closing(say);
}

ToolResult ListTool(const std::string& store_said) {
    Last l;
    std::string say;
    {
        std::lock_guard<std::mutex> lock(mutex);
        EnsureLoaded();
        ExpireLocked();
        const bool filtered = !store_said.empty();
        bool found = true;
        const std::string store = rules::ResolveStore(list, store_said, &found);
        if (!found) {
            say = rules::CleanStore(store_said) + " no está entre las tiendas de la lista. " + rules::SayList(list);
        } else {
            say = rules::SayList(list, store, filtered);
        }
        l.kind = Kind::kList;
        l.store = found ? store : "";
        l.filtered = found && filtered && !store.empty();
    }
    ShowCard(l);
    return say;
}

ToolResult RemoveTool(const std::string& item) {
    Last l;
    std::string say;
    bool removed = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        EnsureLoaded();
        const rules::RemoveResult r = rules::Remove(&list, item);
        say = rules::SayRemove(r, item, rules::Pending(list));
        removed = r.removed;
        if (removed) {
            SaveLocked();
            l.kind = Kind::kRemove;
            l.removed = r.text;
        }
    }
    if (!removed) {
        return say;  // not there, or which one: the conversation goes on
    }
    ShowCard(l);
    return latiddo_conversation::Closing(say);
}

ToolResult MoveTool(const std::string& item, const std::string& store_said) {
    Last l;
    std::string say;
    {
        std::lock_guard<std::mutex> lock(mutex);
        EnsureLoaded();
        bool found = true;
        const std::string store = rules::ResolveStore(list, store_said, &found);
        if (!found) {
            return rules::SayUnknownStore(list, store_said);
        }
        const rules::MoveResult r = rules::Move(&list, item, store);
        say = rules::SayMove(r, item, store);
        if (!r.moved) {
            return say;
        }
        SaveLocked();
        l.kind = Kind::kMove;
        l.moved = {r.text};
        l.store = store;
    }
    ShowCard(l);
    return latiddo_conversation::Closing(say);
}

ToolResult ClearTool(bool confirm) {
    Last l;
    std::string say;
    {
        std::lock_guard<std::mutex> lock(mutex);
        EnsureLoaded();
        std::string ask;
        // Latiddo asks, whatever `confirm` says the first time (models do send confirm=true at once)
        const int64_t secs = esp_timer_get_time() / 1000000;
        if (rules::NeedsConfirm(&clear_ask, static_cast<int>(list.items.size()), confirm, secs, &ask)) {
            ESP_LOGI(TAG, "Clear: asked first (%u things, confirm=%d)", static_cast<unsigned>(list.items.size()),
                     confirm ? 1 : 0);
            return ask;  // the question first; the conversation stays open for the answer
        }
        const int n = rules::Clear(&list);
        if (n > 0) {
            SaveLocked();
        }
        say = rules::SayClear(n);
        l.kind = Kind::kClear;
    }
    ShowCard(l);
    return latiddo_conversation::Closing(say);
}

ToolResult AddStoreTool(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex);
    EnsureLoaded();
    std::string error;
    if (!rules::AddStore(&list, name, &error)) {
        return std::unexpected(error);
    }
    SaveLocked();
    return "Tienda añadida: " + list.stores.back() + ". Ahora haz lo que pidió el usuario con esa tienda.";
}

// One tool for the whole list (0.6.16): xiaozhi.me takes at most 32 tools and the seven of the list
// took Latiddo to 33. `accion` picks what the seven did; everything behind it is the same.
ToolResult ShoppingTool(const std::string& accion_said, const std::string& items, const std::string& store,
                        bool confirm) {
    std::string a;
    for (char c : accion_said) {
        if (c != ' ') a += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    }
    // the Spanish words too, in case the model translates them
    if (a == "añadir" || a == "anadir" || a == "apuntar") a = "add";
    else if (a == "leer" || a == "lista" || a == "listar") a = "list";
    else if (a == "mostrar" || a == "ver" || a == "pantalla") a = "show";
    else if (a == "quitar" || a == "borrar") a = "remove";
    else if (a == "mover" || a == "cambiar") a = "move";
    else if (a == "vaciar") a = "clear";
    else if (a == "añadir_tienda" || a == "anadir_tienda" || a == "tienda") a = "add_store";
    ESP_LOGI(TAG, "self.shopping: accion %s", a.c_str());
    auto need_items = [&]() -> ToolResult {
        return std::unexpected(std::string("Falta items: qué cosa («pan»)."));
    };
    if (a == "add") return items.empty() ? need_items() : AddTool(items, store);
    if (a == "list") return ListTool(store);
    if (a == "show") return ShowTool(store);
    if (a == "remove") return items.empty() ? need_items() : RemoveTool(items);
    if (a == "move") return items.empty() ? need_items() : MoveTool(items, store);
    if (a == "clear") return ClearTool(confirm);
    if (a == "add_store") return AddStoreTool(store.empty() ? items : store);
    return std::unexpected(std::string("accion no válida: usa add, list, show, remove, move o clear (add_store solo "
                                       "después del «sí» del usuario)."));
}

void RegisterTools() {
    McpServer::GetInstance().AddTool(
        "self.shopping",
        "Lista de la compra (con tiendas). accion:\n"
        "- add: «añade leche y huevos», «apunta pan en Mercadona». items: separadas por comas, tal cual, sin "
        "cantidades inventadas («papel de cocina» va junto). store: la tienda si la dice.\n"
        "- list: leerla («¿qué tengo que comprar?»; store opcional).\n"
        "- show: en pantalla, sin leerla («muéstrame la lista»; store opcional).\n"
        "- remove: «quita el pan». items: la cosa. Si hay varias parecidas, pregunta.\n"
        "- move: «pasa el detergente a Carrefour». items y store (o «cualquiera»).\n"
        "- clear: solo con «vacía la lista» o «borra toda la lista». Siempre primero confirm=false; si te dice "
        "qué preguntar, confirm=true solo tras el «sí».\n"
        "- add_store (hasta 6): solo si preguntaste por una tienda que no estaba y dijo «sí»; store: el "
        "nombre. Luego repite lo pedido.\n"
        "Di la frase que devuelve.",
        PropertyList({Property("accion", kPropertyTypeString), Property("items", kPropertyTypeString, std::string("")),
                      Property("store", kPropertyTypeString, std::string("")),
                      Property("confirm", kPropertyTypeBoolean, false)}),
        [](const PropertyList& p) -> ToolResult {
            return ShoppingTool(p["accion"].value<std::string>(), p["items"].value<std::string>(),
                                p["store"].value<std::string>(), p["confirm"].value<bool>());
        });
}

}  // namespace

void Init() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        EnsureLoaded();
        ExpireLocked();
    }
    if (timer == nullptr) {
        esp_timer_create_args_t args = {};
        // esp_timer task: the work (NVS) in the application task
        args.callback = [](void*) {
            Application::GetInstance().Schedule([]() {
                std::lock_guard<std::mutex> lock(mutex);
                ExpireLocked();
            });
        };
        args.dispatch_method = ESP_TIMER_TASK;
        args.name = "latiddo_shop";
        args.skip_unhandled_events = true;
        if (esp_timer_create(&args, &timer) == ESP_OK) {
            esp_timer_start_periodic(timer, kExpireEveryUs);
        }
    }
    RegisterTools();
}

std::string PortalJson() {
    std::lock_guard<std::mutex> lock(mutex);
    EnsureLoaded();
    ExpireLocked();
    return rules::PortalJson(list, max_items);
}

bool Portal(const std::string& action, int id, bool flag, const std::string& text, const std::string& store,
            const std::string& to, std::string* message) {
    std::lock_guard<std::mutex> lock(mutex);
    EnsureLoaded();
    bool ok = false;
    std::string error;
    if (action == "add") {
        bool found = true;
        const std::string st = rules::ResolveStore(list, store, &found);
        if (!found) {
            *message = "Esa tienda ya no está.";
            return false;
        }
        const rules::AddResult r = rules::Add(&list, text, max_items, st);
        ok = !r.added.empty() || !r.again.empty() || !r.moved.empty();
        *message = rules::SayAdd(r, rules::Pending(list));
        if (!ok) {
            return !r.already.empty();  // «ya estaba»: not an error, nothing to save
        }
    } else if (action == "bought") {
        ok = rules::SetBought(&list, static_cast<uint32_t>(id), flag, Now());
    } else if (action == "delete") {
        ok = rules::Delete(&list, static_cast<uint32_t>(id));
    } else if (action == "store") {
        ok = rules::SetStore(&list, static_cast<uint32_t>(id), rules::IsAnyStore(store) ? "" : store);
    } else if (action == "clear_bought") {
        rules::ClearBought(&list);
        ok = true;
    } else if (action == "clear") {
        rules::Clear(&list);
        ok = true;
    } else if (action == "store_add") {
        ok = rules::AddStore(&list, text, &error);
    } else if (action == "store_rename") {
        ok = rules::RenameStore(&list, store, to, &error);
    } else if (action == "store_delete") {
        ok = rules::DeleteStore(&list, store);
    } else {
        *message = "Acción desconocida.";
        return false;
    }
    if (!ok) {
        *message = error.empty() ? "Eso ya no está en la lista." : error;
        return false;
    }
    SaveLocked();
    if (message->empty()) {
        *message = "Hecho.";
    }
    return true;
}

rules::List Snapshot() {
    std::lock_guard<std::mutex> lock(mutex);
    EnsureLoaded();
    ExpireLocked();
    return list;
}

int Pending() {
    std::lock_guard<std::mutex> lock(mutex);
    EnsureLoaded();
    return rules::Pending(list);
}

void ShowRound() {
    std::lock_guard<std::mutex> lock(mutex);
    last = Last();  // kList, every store
    page_index = 0;
}

bool NextPage() {
    std::lock_guard<std::mutex> lock(mutex);
    EnsureLoaded();
    if (last.kind != Kind::kList || last.filtered) {
        return false;  // a voice change's card or a store's list: one card, the round goes on
    }
    const int pages = static_cast<int>(rules::Pages(list).size());
    const int next = rules::NextPage(page_index < pages ? page_index : pages - 1, pages);
    if (next < 0) {
        return false;
    }
    page_index = next;
    ESP_LOGI(TAG, "The list on screen: page %d of %d", next + 1, pages);
    return true;
}

View GetView() {
    std::lock_guard<std::mutex> lock(mutex);
    EnsureLoaded();
    View v;
    v.title = last.filtered ? last.store : "Lista de la compra";
    // 0.6.22: the whole list (the round, «muéstrame la lista», «¿qué tengo que comprar?»), in pages
    // grouped by store; the page stays when the list changes (the last one if it is gone)
    if (last.kind == Kind::kList && !last.filtered) {
        const auto pages = rules::Pages(list);
        if (pages.empty()) {
            v.empty = list.items.empty() ? "La lista está vacía" : "No queda nada por comprar";
            v.hint = "Di «añade leche a la lista»";
            return v;
        }
        if (page_index >= static_cast<int>(pages.size())) {
            page_index = static_cast<int>(pages.size()) - 1;
        }
        for (const auto& line : pages[page_index]) {
            Row r;
            r.text = line.text;
            r.mark = line.header ? 5 : 0;
            v.rows.push_back(r);
        }
        v.note = rules::PageNote(rules::Pending(list), page_index, static_cast<int>(pages.size()));
        return v;
    }
    auto has = [](const std::vector<std::string>& in, const std::string& t) {
        return std::find(in.begin(), in.end(), t) != in.end();
    };
    if (last.kind == Kind::kRemove) {
        Row r;
        r.text = last.removed;
        r.mark = 2;
        v.rows.push_back(r);
    }
    // the store of a change goes first; then the user's stores in order, then «Cualquiera»
    std::vector<std::string> order;
    if (last.filtered) {
        order = {last.store, ""};
    } else {
        order = list.stores;
        order.push_back("");
        if ((last.kind == Kind::kAdd || last.kind == Kind::kMove) && !last.store.empty()) {
            auto it = std::find(order.begin(), order.end(), last.store);
            if (it != order.end()) {
                order.erase(it);
                order.insert(order.begin(), last.store);  // the store of the change first
            }
        }
    }
    int store_count = 0, any_count = 0;
    for (const auto& g : order) {
        for (const auto& i : list.items) {
            if (i.bought || i.store != g) continue;
            Row r;
            r.text = i.text;
            r.store = last.filtered ? "" : i.store;
            r.mark = has(last.added, i.text) ? 1 : has(last.moved, i.text) ? 3 : (last.filtered && g.empty()) ? 4 : 0;
            (g.empty() ? any_count : store_count)++;
            // what just changed first, within its group
            if (r.mark == 1 || r.mark == 3) {
                auto pos = v.rows.begin();
                while (pos != v.rows.end() && (pos->mark == 2 || pos->mark == 1 || pos->mark == 3)) ++pos;
                v.rows.insert(pos, r);
            } else {
                v.rows.push_back(r);
            }
        }
    }
    const int pending = rules::Pending(list);
    auto things = [](int n) { return std::to_string(n) + (n == 1 ? " cosa" : " cosas"); };
    switch (last.kind) {
        case Kind::kRemove:
            v.note = "Quitado: " + last.removed + " · quedan " + std::to_string(pending);
            break;
        case Kind::kMove:
            v.note = last.store.empty() ? "Pasado a cualquiera" : "Pasado a " + last.store;
            break;
        case Kind::kFull:
            v.empty = "La lista está llena";
            v.hint = std::to_string(max_items) + " de " + std::to_string(max_items) + " · quita algo o vacíala";
            v.rows.clear();
            return v;
        case Kind::kClear:
            v.empty = "Lista vaciada";
            v.hint = "Di «añade leche a la lista»";
            v.rows.clear();
            return v;
        default:
            v.note = last.filtered ? std::to_string(store_count) + " aquí · " + std::to_string(any_count) + " en cualquiera"
                                   : things(pending);
    }
    if (v.rows.empty()) {
        v.empty = last.filtered ? "Nada para " + last.store
                                : list.items.empty() ? "La lista está vacía" : "No queda nada por comprar";
        v.hint = "Di «añade leche a la lista»";
    }
    return v;
}

}  // namespace latiddo_shopping
