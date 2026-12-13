#include "latiddo_conversation.h"

#include <atomic>
#include <string>

#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>

#include "application.h"
#include "latiddo_activity.h"
#include "latiddo_focus.h"
#include "latiddo_game.h"

#define TAG "LatiddoConversation"

namespace latiddo_conversation {

namespace {

std::atomic<int> scene_request{0};
std::atomic<int64_t> scene_request_us{0};

// "corretear" / "tararear" / "buscar" / "dormir" (and a few spellings the model may use).
// "", "jugar", "algo", "azar": one of the first three at random; never the sleep one, which is
// only for "duérmete" and the like.
int SceneFromName(const std::string& name) {
    auto has = [&name](const char* word) { return name.find(word) != std::string::npos; };
    if (has("dorm") || has("duerm") || has("siesta") || has("sleep") || has("sueño")) {
        return 4;
    }
    if (name.empty() || has("azar") || has("cualquier") || has("jug") || has("jueg") ||
        has("algo") || has("random")) {
        return 1 + static_cast<int>(esp_random() % 3);
    }
    if (has("corre") || has("run")) {
        return 1;
    }
    if (has("tarar") || has("cant") || has("hum") || has("music") || has("músic")) {
        return 2;
    }
    if (has("busc") || has("search") || has("mir")) {
        return 3;
    }
    return 0;
}

const char* SceneName(int scene) {
    return scene == 1 ? "corretear" : scene == 2 ? "tararear" : scene == 3 ? "buscar" : "dormir";
}

}  // namespace

void CloseAfterAnswer(bool reopen) {
    ESP_LOGI(TAG, "Order carried out: the conversation closes after the answer%s",
             reopen ? " (listening a moment more first)" : "");
    Application::GetInstance().CloseAfterSpeaking(reopen);
    // Back in standby after the answer, LatiddoDisplay takes this: idle count from zero and the
    // normal face, even if the robot was asleep before the conversation
    latiddo_activity::Notify("conversation closed after an order");
}

ToolResult Closing(ToolResult result, bool reopen) {
    if (result) {
        CloseAfterAnswer(reopen);
    }
    return result;
}

int TakeSceneRequest() {
    const int scene = scene_request.exchange(0);
    if (scene == 0) {
        return 0;
    }
    if (esp_timer_get_time() - scene_request_us.load() > static_cast<int64_t>(kSceneRequestMs) * 1000) {
        ESP_LOGW(TAG, "Idle scene request too old: dropped");
        return 0;
    }
    return scene;
}

bool RequestPlay() {
    if (latiddo_focus::Active()) {
        return false;
    }
    latiddo_game::Request();  // «Reflejos» (0.6.8)
    return true;
}

// "juega", "haz algo", "entretente" (or no scene): «Reflejos», not a scene (0.6.8)
bool IsGame(const std::string& name) {
    auto has = [&name](const char* word) { return name.find(word) != std::string::npos; };
    return name.empty() || has("jug") || has("jueg") || has("algo") || has("azar") || has("cualquier") ||
           has("random") || has("reflejo") || has("entret");
}

void RegisterTools() {
    static bool done = false;
    if (done) {
        return;
    }
    done = true;
    auto& mcp = McpServer::GetInstance();

    mcp.AddTool(
        "self.conversation.end",
        "Termina la conversación: Latiddo deja de escuchar al acabar tu respuesta y vuelve a su "
        "pantalla de reposo (o a la del modo focus). Úsalo SIEMPRE que el usuario se despida o "
        "pida que pares de escuchar: «adiós», «hasta luego», «hasta mañana», «buenas noches», "
        "«descansa», «modo espera», «déjalo», «ya está», «nada más, gracias», «eso es todo». "
        "Despídete con una frase muy corta («¡Hasta luego!»). Nunca escribas «END», «FIN» ni "
        "marcas parecidas en tu respuesta: para terminar, usa esta herramienta.",
        PropertyList(), [](const PropertyList& properties) -> ToolResult {
            CloseAfterAnswer();
            return std::string("Hecho: la conversación se cierra cuando termines de hablar. "
                               "Despídete en pocas palabras, sin «END».");
        });

    mcp.AddTool(
        "self.idle.play",
        "Juega con el usuario o hace una de sus animaciones, en cuanto termines de hablar (la "
        "conversación se cierra para que se vea). Úsalo cuando el usuario diga «juega», «vamos a "
        "jugar», «haz algo», «entretente», «corretea», «tararea», «cántame algo», «búscame» o "
        "«mírame», o «duérmete» / «échate una siesta».\n"
        "- scene: vacío para jugar a «Reflejos» («juega», «vamos a jugar», «haz algo», «entretente»): "
        "una salida de carrera: el usuario pulsa el botón de Latiddo para empezar, se encienden cinco "
        "luces rojas y, cuando se apagan todas, pulsa lo antes posible y ve su tiempo y su récord. «corretear», «tararear» o "
        "«buscar» para una animación. «dormir» SOLO si el usuario pide que se duerma («duérmete», "
        "«a dormir», «échate una siesta»): Latiddo se duerme hasta que le hablen.\n"
        "No funciona con el modo focus en marcha (devuelve un error: díselo al usuario). Responde "
        "con una frase muy corta («¡Vale, mira!»).",
        PropertyList({Property("scene", kPropertyTypeString, std::string(""))}),
        [](const PropertyList& properties) -> ToolResult {
            if (latiddo_focus::Active()) {
                return std::unexpected(std::string(
                    "Con el modo focus en marcha Latiddo no juega. Si el usuario quiere, puede "
                    "parar el focus con self.focus.stop y pedírselo otra vez."));
            }
            const std::string name = properties["scene"].value<std::string>();
            if (IsGame(name)) {
                latiddo_game::Request();
                ESP_LOGI(TAG, "«Reflejos» asked by voice");
                CloseAfterAnswer();
                return std::string("Vale: al terminar de hablar empieza «Reflejos»: el usuario pulsa el botón "
                                   "de Latiddo para empezar y otra vez cuando se apaguen las luces. Di solo una frase muy corta.");
            }
            const int scene = SceneFromName(name);
            if (scene == 0) {
                return std::unexpected("No conozco la animación «" + name +
                                       "». Usa «corretear», «tararear», «buscar», «dormir» o vacío.");
            }
            scene_request_us = esp_timer_get_time();
            scene_request = scene;
            ESP_LOGI(TAG, "Idle scene asked by voice: %s", SceneName(scene));
            CloseAfterAnswer();
            return std::string("Vale: al terminar de hablar, Latiddo se pone a ") + SceneName(scene) +
                   ". Di solo una frase muy corta.";
        });
}

}  // namespace latiddo_conversation
