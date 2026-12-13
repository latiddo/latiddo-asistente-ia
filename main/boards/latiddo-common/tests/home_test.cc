// Unit tests of latiddo_home_rules (Home Assistant, 0.6.21: the address and the token, what is sent to
// Assist and how its answers are read), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. home_test.cc ../latiddo_home_rules.cc ../latiddo_websearch_rules.cc ../latiddo_json.cc -o home_test
#include <cstdio>
#include <string>

#include "latiddo_home_rules.h"

using namespace latiddo_home_rules;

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

std::string Url(const std::string& in) {
    std::string out, error;
    return CleanUrl(in, &out, &error) ? out : "ERROR: " + error;
}

const std::string kToken = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJhYmMxMjMifQ.Zx9_Qw-ab12";

}  // namespace

int main() {
    printf("-- the address\n");
    Same("IP and port", Url("http://192.168.1.20:8123"), "http://192.168.1.20:8123");
    Same("without http://", Url("192.168.1.20:8123"), "http://192.168.1.20:8123");
    Same("spaces and trailing /", Url("  http://192.168.1.20:8123/  "), "http://192.168.1.20:8123");
    Same("/api goes", Url("http://192.168.1.20:8123/api"), "http://192.168.1.20:8123");
    Same("/api/ goes", Url("http://192.168.1.20:8123/api/"), "http://192.168.1.20:8123");
    Same(".local name", Url("homeassistant.local:8123"), "http://homeassistant.local:8123");
    Same("upper case host", Url("HTTP://HomeAssistant.Local:8123"), "http://homeassistant.local:8123");
    Same("Nabu Casa https", Url("https://abcdef123.ui.nabu.casa"), "https://abcdef123.ui.nabu.casa");
    Same("a path stays", Url("https://casa.example.org/ha"), "https://casa.example.org/ha");
    Same("empty", Url("   "), "ERROR: Escribe la dirección de tu Home Assistant (http://192.168.1.20:8123).");
    Same("user:password@", Url("http://yo:secreto@192.168.1.20:8123"),
         "ERROR: La dirección no puede llevar usuario ni clave: el token va en su campo.");
    Same("other scheme", Url("ftp://192.168.1.20"), "ERROR: La dirección empieza por http:// o https://.");
    Same("bad port", Url("http://192.168.1.20:99999"), "ERROR: El puerto no es válido.");
    Check("a query is refused", Url("http://192.168.1.20:8123/?x=1").rfind("ERROR", 0) == 0);
    Check("spaces inside are refused", Url("http://192.168 .1.20").rfind("ERROR", 0) == 0);
    Same("too long", Url("http://" + std::string(140, 'a') + ".com"), "ERROR: La dirección es demasiado larga.");

    printf("-- host, mDNS\n");
    Same("HostPort", HostPort("http://192.168.1.20:8123/x"), "192.168.1.20:8123");
    Same("HostPort without port", HostPort("https://abc.ui.nabu.casa"), "abc.ui.nabu.casa");
    std::string host;
    Check(".local over http: mDNS", MdnsHost("http://homeassistant.local:8123", &host) && host == "homeassistant.local");
    Check("an IP: no mDNS", !MdnsHost("http://192.168.1.20:8123", &host));
    Check(".local over https: no mDNS (the certificate)", !MdnsHost("https://homeassistant.local:8123", &host));
    Check("just «.local»: no", !MdnsHost("http://.local", &host));
    Same("WithHost keeps port and path", WithHost("http://homeassistant.local:8123/x", "192.168.1.20"),
         "http://192.168.1.20:8123/x");
    Same("WithHost without port", WithHost("http://ha.local", "10.0.0.5"), "http://10.0.0.5");

    printf("-- the token\n");
    std::string t, error;
    Check("a token", CleanToken("  " + kToken + "\n", &t, &error) && t == kToken);
    Check("«Bearer » goes", CleanToken("Bearer " + kToken, &t, &error) && t == kToken);
    Check("too short", !CleanToken("abc", &t, &error) && error == "El token no parece completo: cópialo entero.");
    Check("a space inside", !CleanToken("abcdefghij klmnopqrstuvwxyz", &t, &error) &&
                                error == "El token solo puede llevar letras, números y signos, sin espacios.");
    Check("too long", !CleanToken(std::string(401, 'a'), &t, &error));
    Same("masked", Mask(kToken), "••••••••ab12");
    Same("no token: nothing", Mask(""), "");

    printf("-- saving\n");
    Stored now, next;
    std::string msg;
    Check("address and token", ApplySave(now, "save", "192.168.1.20:8123", true, kToken, true, &next, &msg) &&
                                   next.url == "http://192.168.1.20:8123" && next.token == kToken && next.Ready());
    Same("…its message", msg, "Guardado. Pulsa «Probar» para comprobar la conexión.");
    now = next;
    Check("the same address again keeps the token",
          ApplySave(now, "save", "http://192.168.1.20:8123/", true, "", false, &next, &msg) && next.token == kToken);
    Check("another address erases the token",
          ApplySave(now, "save", "http://192.168.1.30:8123", true, "", false, &next, &msg) && next.token.empty() &&
              next.url == "http://192.168.1.30:8123" && !next.Ready());
    Same("…and says so", msg, "Dirección guardada. Al cambiar la dirección se borra el token: vuelve a escribirlo.");
    Check("…an empty token field erases it too",
          ApplySave(now, "save", "http://192.168.1.30:8123", true, "  ", true, &next, &msg) && next.token.empty());
    Check("another address with a new token keeps the new one",
          ApplySave(now, "save", "http://192.168.1.30:8123", true, kToken + "Z", true, &next, &msg) &&
              next.token == kToken + "Z");
    Check("a new token alone keeps the address",
          ApplySave(now, "save", "", false, "Bearer " + kToken + "Q", true, &next, &msg) &&
              next.url == now.url && next.token == kToken + "Q");
    Check("a bad address changes nothing",
          !ApplySave(now, "save", "ftp://x", true, kToken, true, &next, &msg) && msg == "La dirección empieza por http:// o https://.");
    Check("a bad token changes nothing", !ApplySave(now, "save", "", false, "abc", true, &next, &msg));
    Check("no address at all", !ApplySave(Stored(), "save", "", false, kToken, true, &next, &msg) &&
                                   msg == "Falta la dirección de tu Home Assistant.");
    Check("address only: saved, not ready",
          ApplySave(Stored(), "save", "192.168.1.20:8123", true, "", false, &next, &msg) && !next.Ready());
    Same("…its message", msg, "Dirección guardada. Falta el token.");
    Check("forget", ApplySave(now, "forget", "", false, "", false, &next, &msg) && next.url.empty() && next.token.empty());
    Same("…its message", msg, "Quitado: Latiddo ya no controla tu Home Assistant.");
    Check("unknown action", !ApplySave(now, "delete", "", false, "", false, &next, &msg) && msg == "Acción desconocida.");

    printf("-- the requests\n");
    Request r;
    Check("process", BuildProcess(now, "  apaga la luz\n del salón ", &r, &error));
    Same("…url", r.url, "http://192.168.1.20:8123/api/conversation/process");
    Same("…method", r.method, "POST");
    Same("…body", r.body, "{\"text\":\"apaga la luz del salón\",\"language\":\"es\"}");
    Check("…Bearer token", r.headers.size() == 2 && r.headers[0].first == "Authorization" &&
                               r.headers[0].second == "Bearer " + kToken);
    Check("quotes escaped", BuildProcess(now, "pon la escena \"cine\"", &r, &error) &&
                                r.body == "{\"text\":\"pon la escena \\\"cine\\\"\",\"language\":\"es\"}");
    Check("long text cut at 200 bytes", BuildProcess(now, std::string(300, 'a'), &r, &error) &&
                                            r.body.size() == std::string("{\"text\":\"\",\"language\":\"es\"}").size() + 200);
    Check("empty order", !BuildProcess(now, "   ", &r, &error) && error == "No hay ninguna orden para Home Assistant.");
    Check("not configured", !BuildProcess(Stored(), "apaga", &r, &error));
    Check("config", BuildConfig(now, &r, &error) && r.method == "GET" && r.url == "http://192.168.1.20:8123/api/config" &&
                        r.body.empty());
    Stored no_token = now;
    no_token.token.clear();
    Check("config without token", !BuildConfig(no_token, &r, &error) && error == "Falta el token de Home Assistant.");

    printf("-- Assist's answers\n");
    Answer a;
    const std::string done =
        "{\"response\":{\"speech\":{\"plain\":{\"speech\":\"Apagada\",\"extra_data\":null}},\"card\":{},\"language\":\"es\","
        "\"response_type\":\"action_done\",\"data\":{\"targets\":[],\"success\":[{\"name\":\"Salón\",\"type\":\"area\","
        "\"id\":\"salon\"},{\"name\":\"Luz del salón\",\"type\":\"entity\",\"id\":\"light.salon\"}],\"failed\":[]}},"
        "\"conversation_id\":\"01J\",\"continue_conversation\":false}";
    Check("action_done", ParseProcess(done, &a, &error) && a.kind == Kind::kDone && a.speech == "Apagada");
    Check("…the device, not the area", a.names.size() == 1 && a.names[0] == "Luz del salón");
    Same("…screen", ScreenLine(a), "Hecho: Luz del salón");
    Same("…model", ToolText(a), "Hecho en Home Assistant: «Apagada» (Luz del salón). Confírmaselo al usuario en una frase corta.");
    const std::string area =
        "{\"response\":{\"speech\":{\"plain\":{\"speech\":\"Encendidas\"}},\"response_type\":\"action_done\","
        "\"data\":{\"success\":[{\"name\":\"Cocina\",\"type\":\"area\"}]}}}";
    Check("only an area: the area", ParseProcess(area, &a, &error) && a.names.size() == 1 && a.names[0] == "Cocina");
    const std::string query =
        "{\"response\":{\"speech\":{\"plain\":{\"speech\":\"La luz de la cocina está\\nencendida\"}},"
        "\"response_type\":\"query_answer\",\"data\":{\"success\":[],\"failed\":[]}}}";
    Check("query_answer", ParseProcess(query, &a, &error) && a.kind == Kind::kAnswer &&
                              a.speech == "La luz de la cocina está encendida");
    Same("…model", ToolText(a), "Home Assistant responde: «La luz de la cocina está encendida». Díselo al usuario en una frase.");
    Same("…screen cut", ScreenLine(a), "La luz de la cocina está encendida");
    const std::string nomatch =
        "{\"response\":{\"speech\":{\"plain\":{\"speech\":\"Sorry, I couldn't understand that\"}},"
        "\"response_type\":\"error\",\"data\":{\"code\":\"no_intent_match\"}}}";
    Check("no_intent_match", ParseProcess(nomatch, &a, &error) && a.kind == Kind::kError && a.code == "no_intent_match");
    Same("…model", ToolText(a), "No se ha podido: Home Assistant no ha entendido la orden. Díselo al usuario en una frase.");
    Same("…screen", ScreenLine(a), "Home Assistant no ha entendido la orden");
    const std::string notarget =
        "{\"response\":{\"speech\":{\"plain\":{\"speech\":\"No hay ningún dispositivo llamado garaje\"}},"
        "\"response_type\":\"error\",\"data\":{\"code\":\"no_valid_targets\"}}}";
    Check("no_valid_targets", ParseProcess(notarget, &a, &error) && a.code == "no_valid_targets");
    Same("…sentence", AnswerError(a), "Home Assistant no encuentra ese dispositivo (¿está expuesto a Assist?)");
    Same("…screen", ScreenLine(a), "Home Assistant no encuentra ese dispositivo");
    const std::string failed =
        "{\"response\":{\"speech\":{\"plain\":{\"speech\":\"Error al ejecutar la acción\"}},"
        "\"response_type\":\"error\",\"data\":{\"code\":\"failed_to_handle\"}}}";
    Check("failed_to_handle keeps its sentence", ParseProcess(failed, &a, &error) &&
                                                     AnswerError(a) == "Home Assistant dice: «Error al ejecutar la acción»");
    Check("error without sentence", ParseProcess("{\"response\":{\"response_type\":\"error\",\"data\":{}}}", &a, &error) &&
                                        AnswerError(a) == "Home Assistant respondió con un error");
    Check("not JSON", !ParseProcess("<html>login</html>", &a, &error) &&
                          error == "Home Assistant respondió algo que Latiddo no entiende");
    Check("JSON without response", !ParseProcess("{\"message\":\"API running.\"}", &a, &error));
    Check("cut answer", !ParseProcess(done.substr(0, 60), &a, &error));
    const std::string longspeech = "{\"response\":{\"speech\":{\"plain\":{\"speech\":\"" + std::string(500, 'x') +
                                   "\"}},\"response_type\":\"query_answer\"}}";
    Check("long sentence cut", ParseProcess(longspeech, &a, &error) && a.speech.size() < 260);
    Check("done without names nor speech", ParseProcess("{\"response\":{\"response_type\":\"action_done\"}}", &a, &error) &&
                                               ScreenLine(a) == "Hecho");

    printf("-- /api/config\n");
    std::string name, version;
    Check("name and version", ParseConfig("{\"location_name\":\"Casa\",\"version\":\"2026.11.3\",\"components\":[\"a\"]}",
                                          &name, &version) && name == "Casa" && version == "2026.11.3");
    Same("…ok text", TestOkText(name, version), "Conectado a «Casa» (Home Assistant 2026.11.3)");
    Check("cut answer: not understood", !ParseConfig("{\"location_name\":\"Casa\",\"comp", &name, &version));
    Same("…ok text without them", TestOkText("", ""), "Conectado a Home Assistant");
    Same("…only the version", TestOkText("", "2026.11.3"), "Conectado a Home Assistant 2026.11.3");

    printf("-- failures\n");
    const std::string hp = "192.168.1.20:8123";
    Same("no Wi-Fi", FailText(Failure::kNoWifi, 0, hp, false), "Latiddo no tiene wifi ahora");
    Same("no answer", FailText(Failure::kConnect, 0, hp, false), "Home Assistant no contesta en 192.168.1.20:8123");
    Same("timeout", FailText(Failure::kTimeout, 0, hp, false), "Home Assistant no contesta en 192.168.1.20:8123");
    Same("DNS .local", FailText(Failure::kDns, 0, "homeassistant.local:8123", false),
         "No encuentro homeassistant.local: prueba con la IP");
    Same("DNS name", FailText(Failure::kDns, 0, "casa.example.org", false), "No encuentro casa.example.org");
    Same("401", FailText(Failure::kHttp, 401, hp, false), "Home Assistant no acepta el token");
    Same("403", FailText(Failure::kHttp, 403, hp, true), "Home Assistant no acepta el token");
    Same("404 order", FailText(Failure::kHttp, 404, hp, false), "Tu Home Assistant no tiene Assist activado");
    Same("404 test", FailText(Failure::kHttp, 404, hp, true), "Esa dirección no parece un Home Assistant");
    Same("500", FailText(Failure::kHttp, 500, hp, false), "Home Assistant respondió con error 500");
    Same("TLS", FailText(Failure::kTls, 0x2700, hp, false),
         "El certificado de tu Home Assistant no vale: usa la dirección local http://…");
    Same("busy", FailText(Failure::kBusy, 0, hp, false), "Latiddo ya está hablando con Home Assistant");
    Same("hint: no answer", PortalHint(Failure::kTimeout, 0),
         "¿Está encendido y en esa dirección? Si su IP cambia, resérvala en el router o usa homeassistant.local.");
    Same("hint: 401", PortalHint(Failure::kHttp, 401),
         "Crea uno nuevo en Home Assistant → tu perfil → Seguridad → Tokens de acceso de larga duración.");
    Same("hint: 500 none", PortalHint(Failure::kHttp, 500), "");

    printf("-- the portal never gets the token\n");
    View v;
    v.stored = now;
    v.test_state = "ok";
    v.test_message = "Conectado a «Casa»";
    v.apply_state = "done";
    const std::string json = PortalJson(v);
    Check("no token in the JSON", json.find(kToken) == std::string::npos && json.find("eyJ") == std::string::npos);
    Same("the JSON", json,
         "{\"url\":\"http://192.168.1.20:8123\",\"token\":\"••••••••ab12\",\"ready\":true,"
         "\"test\":{\"state\":\"ok\",\"message\":\"Conectado a «Casa»\"},\"apply\":{\"state\":\"done\"}}");
    Same("nothing saved", PortalJson(View()), "{\"url\":\"\",\"token\":\"\",\"ready\":false}");

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
