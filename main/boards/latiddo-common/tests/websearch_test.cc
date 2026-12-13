// Unit tests of latiddo_websearch_rules («Buscar en internet», 0.6.16: what is sent to Tavily, Exa or
// SearXNG and how their answers are read), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. websearch_test.cc ../latiddo_websearch_rules.cc ../latiddo_json.cc -o websearch_test
#include <cstdio>
#include <string>
#include <vector>

#include "latiddo_websearch_rules.h"

using namespace latiddo_websearch_rules;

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

bool ValidUtf8(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const size_t len = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        if (len == 0 || i + len > s.size()) return false;
        for (size_t k = 1; k < len; k++)
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        i += len;
    }
    return true;
}

std::string Header(const Request& r, const std::string& name) {
    for (const auto& h : r.headers)
        if (h.first == name) return h.second;
    return "";
}

bool Url(const std::string& in, std::string* out) {
    std::string error;
    return CleanBaseUrl(in, out, &error);
}

// Answers as the services send them (shortened), saved here
const char* kTavily = R"({"query":"quién ganó el tour 2026","follow_up_questions":null,"answer":null,"images":[],
"results":[{"url":"https://www.example.com/tour-2026","title":"Tour de Francia 2026: el ganador","content":"El ciclista ganó la general en París tras 21 etapas &amp; una contrarreloj final.","score":0.91,"raw_content":null},
{"url":"https://es.wikipedia.org/wiki/Tour_2026","title":"Tour de Francia 2026 - Wikipedia","content":"La 113.ª edición del <b>Tour</b> se disputó del 4 al 26 de julio.","score":0.88,"raw_content":null},
{"url":"https://deportes.example.org/ciclismo","title":"Clasificación final","content":"Podio: primero, segundo y tercero.","score":0.7,"raw_content":null},
{"url":"https://cuarto.example.net","title":"Cuarto","content":"No se lee.","score":0.5,"raw_content":null}],
"response_time":1.2})";

const char* kExa = R"({"requestId":"abc","resolvedSearchType":"neural","results":[
{"id":"https://www.bbc.com/mundo/x","title":"Noticia de la BBC","url":"https://www.bbc.com/mundo/x","publishedDate":"2026-12-01","author":null,"text":"Texto de la noticia con\nsaltos de línea y\tun tabulador."},
{"id":"https://y.example.com","title":"Solo resaltado","url":"https://y.example.com/a?b=1","highlights":["Lo más importante de la página."]},
{"id":"https://z.example.com","title":"Con resumen","url":"http://z.example.com:8080/z","summary":"Un resumen corto."}],
"costDollars":{"total":0.005}})";

std::string SearxngAnswer(int n, bool html) {
    std::string s = R"({"query":"receta tortilla","number_of_results":0,"results":[)";
    for (int i = 1; i <= n; i++) {
        if (i > 1) s += ",";
        s += R"({"url":"https://recetas)" + std::to_string(i) + R"(.example.com/tortilla","title":"Tortilla )" +
             std::to_string(i) + R"(","content":")" + (html ? "Con <em>cebolla</em> &quot;o&quot; sin &#241;" : "Sin cebolla") +
             R"(","engine":"duckduckgo","parsed_url":["https","x","/","","",""],"template":"default.html","engines":["duckduckgo"],"positions":[1],"score":1.0,"category":"general"})";
    }
    s += R"(],"answers":[],"corrections":[],"infoboxes":[],"suggestions":["tortilla de patatas"],"unresponsive_engines":[]})";
    return s;
}

}  // namespace

int main() {
    printf("-- providers\n");
    {
        Provider p;
        Check("ids round trip", ParseProvider("tavily", &p) && p == Provider::kTavily && ParseProvider("exa", &p) &&
                                    p == Provider::kExa && ParseProvider("searxng", &p) && p == Provider::kSearxng &&
                                    ParseProvider("xiaozhi", &p) && p == Provider::kXiaozhi);
        Check("unknown id: false", !ParseProvider("google", &p) && !ParseProvider("", &p));
        Check("keys: Tavily and Exa only", NeedsKey(Provider::kTavily) && NeedsKey(Provider::kExa) &&
                                               !NeedsKey(Provider::kSearxng) && !NeedsKey(Provider::kXiaozhi));
    }

    printf("\n-- the query\n");
    Same("trim, collapse, controls to spaces", CleanQuery("  tiempo\n en\t\tMadrid  "), "tiempo en Madrid");
    Same("broken UTF-8 bytes out", CleanQuery("caf\xC3 bien \xFF"), "caf bien");
    {
        std::string ene;
        for (int i = 0; i < 150; i++) ene += "ñ";  // 300 bytes
        const std::string q = CleanQuery(ene);
        Check("cut at 200 bytes, whole characters", q.size() == 200 && ValidUtf8(q));
    }
    Same("url encoding: spaces, accents, & # + ?", UrlEncode("año & #1 +?/"), "a%C3%B1o%20%26%20%231%20%2B%3F%2F");
    Same("url encoding: unreserved kept", UrlEncode("Az09-_.~"), "Az09-_.~");
    Same("url encoding: emoji", UrlEncode("\xF0\x9F\x8D\x95"), "%F0%9F%8D%95");

    printf("\n-- SearXNG's address\n");
    {
        std::string o;
        Check("http with IP and port", Url("http://192.168.1.20:8080", &o) && o == "http://192.168.1.20:8080");
        Check("https, upper case, trailing slashes", Url(" HTTPS://Search.Home.LAN/searx// ", &o) && o == "https://search.home.lan/searx");
        Check("a path kept (case kept)", Url("http://nas.local/SearX", &o) && o == "http://nas.local/SearX");
        for (const char* bad : {"javascript:alert(1)", "file:///etc/passwd", "ftp://x", "192.168.1.20:8080",
                                "http://user:pass@host", "http://host/search?q=x", "http://host/#a", "http://ho st",
                                "http://host:0", "http://host:65536", "http://host:80a", "http://host:", "http://",
                                "http://.host", "http://host..lan", "http://[::1]:8080", "http://host/a b",
                                "http://host/a\r\nX-Header: 1", "http://host/../etc", "http://host\\x", "http://hóst"}) {
            std::string what = std::string("rejected: ") + bad;
            for (auto& c : what) if (c == '\r' || c == '\n') c = ' ';
            Check(what.c_str(), !Url(bad, &o));
        }
        std::string error;
        Check("empty: asks for it", !CleanBaseUrl("", &o, &error) && error.find("Escribe la dirección") == 0);
        Check("over 128: rejected", !Url("http://h/" + std::string(130, 'a'), &o));
    }

    printf("\n-- keys\n");
    {
        std::string k, error;
        Check("trimmed", CleanKey("  tvly-ABCdef123456  ", &k, &error) && k == "tvly-ABCdef123456");
        Check("too short", !CleanKey("abc", &k, &error));
        Check("too long", !CleanKey(std::string(129, 'a'), &k, &error));
        Check("a space inside: no", !CleanKey("tvly ABCdef123456", &k, &error));
        Check("a new line inside: no", !CleanKey("tvly-ABC\ndef123456", &k, &error));
        Check("non-ASCII: no", !CleanKey("tvly-ABCdéf123456", &k, &error));
        Same("mask: the last 4", MaskKey("tvly-ABCdef123f9a"), "••••••••3f9a");
        Same("mask: no key", MaskKey(""), "");
        Same("mask: 4 or fewer show nothing", MaskKey("abcd"), "••••••••");
        Check("the mask never holds more than 4 of the key", MaskKey("SECRETSECRET").find("SECR") == std::string::npos);
    }

    printf("\n-- requests\n");
    {
        Request r;
        std::string error;
        Check("Tavily: POST, Bearer, 3 results, basic", BuildRequest(Provider::kTavily, "", "tvly-KEY12345", "el \"tiempo\"", &r, &error) &&
                                                            r.method == "POST" && r.url == kTavilyUrl &&
                                                            Header(r, "Authorization") == "Bearer tvly-KEY12345" &&
                                                            r.body.find("\"max_results\":3") != std::string::npos &&
                                                            r.body.find("\"search_depth\":\"basic\"") != std::string::npos);
        Check("... the query escaped in JSON", r.body.find("\"query\":\"el \\\"tiempo\\\"\"") != std::string::npos);
        Check("... the key not in the body", r.body.find("KEY12345") == std::string::npos);
        Check("Exa: POST, x-api-key, numResults 3, text 300", BuildRequest(Provider::kExa, "", "exa-KEY12345", "hola", &r, &error) &&
                                                                  r.url == kExaUrl && Header(r, "x-api-key") == "exa-KEY12345" &&
                                                                  r.body == "{\"query\":\"hola\",\"numResults\":3,\"contents\":{\"text\":{\"maxCharacters\":300}}}");
        Check("SearXNG: only GET /search?q=...&format=json",
              BuildRequest(Provider::kSearxng, "http://192.168.1.20:8080/", "", "receta de tortilla & más", &r, &error) &&
                  r.method == "GET" && r.body.empty() &&
                  r.url == "http://192.168.1.20:8080/search?q=receta%20de%20tortilla%20%26%20m%C3%A1s&format=json");
        Check("SearXNG: a query cannot add parameters", BuildRequest(Provider::kSearxng, "http://h", "", "x&format=html&engines=y", &r, &error) &&
                                                            r.url == "http://h/search?q=x%26format%3Dhtml%26engines%3Dy&format=json");
        Check("SearXNG without an address: no request", !BuildRequest(Provider::kSearxng, "", "", "x", &r, &error) &&
                                                            error.find("dirección") != std::string::npos);
        Check("SearXNG with a bad saved address: no request", !BuildRequest(Provider::kSearxng, "javascript:x", "", "x", &r, &error));
        Check("Tavily without a key: no request", !BuildRequest(Provider::kTavily, "", "", "x", &r, &error) &&
                                                      error.find("Falta la clave de Tavily") == 0);
        Check("xiaozhi.me: no request", !BuildRequest(Provider::kXiaozhi, "", "", "x", &r, &error));
        Check("empty query: no request", !BuildRequest(Provider::kTavily, "", "k1234567", " \n ", &r, &error));
    }

    printf("\n-- reading answers\n");
    {
        std::vector<Result> v;
        std::string error;
        Check("Tavily: 3 of 4", ParseResults(Provider::kTavily, kTavily, &v, &error) && v.size() == 3);
        Same("... title", v[0].title, "Tour de Francia 2026: el ganador");
        Same("... entities decoded", v[0].snippet, "El ciclista ganó la general en París tras 21 etapas & una contrarreloj final.");
        Same("... domain without www", v[0].domain, "example.com");
        Same("... HTML tags out", v[1].snippet, "La 113.ª edición del Tour se disputó del 4 al 26 de julio.");
        Check("Exa: 3", ParseResults(Provider::kExa, kExa, &v, &error) && v.size() == 3);
        Same("... text, new lines and tabs to spaces", v[0].snippet, "Texto de la noticia con saltos de línea y un tabulador.");
        Same("... highlights when no text", v[1].snippet, "Lo más importante de la página.");
        Same("... summary when no text", v[2].snippet, "Un resumen corto.");
        Same("... domain without port", v[2].domain, "z.example.com");
        Check("SearXNG: 3 of 10", ParseResults(Provider::kSearxng, SearxngAnswer(10, true), &v, &error) && v.size() == 3);
        Same("... HTML and entities", v[0].snippet, "Con cebolla \"o\" sin ñ");
        Check("SearXNG: no results: true, empty", ParseResults(Provider::kSearxng, SearxngAnswer(0, false), &v, &error) && v.empty());
        const std::string full = SearxngAnswer(10, false);
        const size_t second = full.find("{\"url\":\"https://recetas2");
        Check("cut inside the 2nd result: the 1st only",
              ParseResults(Provider::kSearxng, full.substr(0, second + 40), &v, &error) && v.size() == 1);
        Check("cut before the list: false", !ParseResults(Provider::kSearxng, full.substr(0, 30), &v, &error));
        Check("no results key: false", !ParseResults(Provider::kTavily, "{\"detail\":{\"error\":\"Unauthorized\"}}", &v, &error) &&
                                           error.find("no trae resultados") != std::string::npos);
        Check("not JSON (an HTML page): false", !ParseResults(Provider::kSearxng, "<html><body>403</body></html>", &v, &error));
        Check("results not a list: false", !ParseResults(Provider::kTavily, "{\"results\":5}", &v, &error));
        Check("results before other keys with tricky strings", ParseResults(Provider::kTavily,
              R"({"a":"x}]\"{[","b":[1,{"c":"]"}],"results":[{"title":"T","url":"https://a.b","content":"C"}]})", &v, &error) &&
              v.size() == 1 && v[0].title == "T");
        Check("empty items skipped", ParseResults(Provider::kTavily,
              R"({"results":[{"url":"https://a.b"},{"title":"","content":""},{"title":"Uno","url":"u"}]})", &v, &error) &&
              v.size() == 1 && v[0].title == "Uno");
        std::string longer = R"({"results":[{"title":")" + std::string(200, 'T') + R"(","url":"https://a.b","content":")";
        for (int i = 0; i < 400; i++) longer += "é";
        longer += R"("}]})";
        Check("long title and snippet cut (80 and 300 characters, «…»)",
              ParseResults(Provider::kTavily, longer, &v, &error) && Chars(v[0].title) == 80 && Chars(v[0].snippet) == 300 &&
                  ValidUtf8(v[0].snippet) && v[0].snippet.size() > 3 &&
                  v[0].snippet.compare(v[0].snippet.size() - 3, 3, "…") == 0);
    }

    printf("\n-- html, cut, domain\n");
    Same("tags to spaces, collapsed", StripHtml("<p>Hola</p><p>mundo</p>"), "Hola mundo");
    Same("numeric entities", StripHtml("&#225;&#xE9;&#x1F355;"), "áé\xF0\x9F\x8D\x95");
    Same("unknown entity kept", StripHtml("a &foo; b"), "a &foo; b");
    Same("a lone < kept", StripHtml("2 < 3"), "2 < 3");
    Same("cut: short stays", Cut("hola", 10), "hola");
    Same("cut: exactly the max stays", Cut("hola", 4), "hola");
    Same("cut: 3 characters and …", Cut("holamundo", 4), "hol…");
    Same("cut: accents whole", Cut("ñañañaña", 4), "ñañ…");
    Same("domain: userinfo and port", Domain("https://u:p@WWW.Example.COM:443/x"), "example.com");
    Same("domain: no scheme", Domain("example.org/a"), "example.org");

    printf("\n-- for the model and the screen\n");
    {
        std::vector<Result> v;
        std::string error;
        Same("no results", ToolText("tortilla", v), "No he encontrado nada en internet sobre «tortilla».");
        ParseResults(Provider::kTavily, kTavily, &v, &error);
        const std::string t = ToolText("quién ganó el tour", v);
        Check("3 numbered results with domains", t.find("\n1. Tour de Francia 2026: el ganador — ") != std::string::npos &&
                                                     t.find("(es.wikipedia.org)") != std::string::npos &&
                                                     t.find("\n3. Clasificación final") != std::string::npos);
        Check("... no URLs, no key", t.find("https://") == std::string::npos);
        std::vector<Result> big(3);
        for (auto& r : big) {
            r.title = std::string(80, 'T');
            for (int i = 0; i < 300; i++) r.snippet += "é";
            r.domain = "example.com";
        }
        const std::string b = ToolText(std::string(300, 'q'), big);
        Check("always under 1500 bytes, valid UTF-8", b.size() <= kMaxToolText && ValidUtf8(b));
        Same("source line: the first domain", SourceLine(v), "Fuente: example.com");
        Same("source line without results", SourceLine({}), "");
    }

    printf("\n-- errors\n");
    Same("no answer", ErrorText(Provider::kSearxng, -1), "SearXNG no responde");
    Same("SearXNG 403: json", ErrorText(Provider::kSearxng, 403), "SearXNG no tiene activado el formato json");
    Same("SearXNG 404", ErrorText(Provider::kSearxng, 404), "SearXNG: esa dirección no tiene /search");
    Same("Tavily 401: key", ErrorText(Provider::kTavily, 401), "Clave de Tavily no válida");
    Same("Exa 403: key", ErrorText(Provider::kExa, 403), "Clave de Exa no válida");
    Same("Tavily 432: no searches left", ErrorText(Provider::kTavily, 432), "Sin búsquedas disponibles en Tavily");
    Same("Exa 429", ErrorText(Provider::kExa, 429), "Sin búsquedas disponibles en Exa");
    Same("400", ErrorText(Provider::kExa, 400), "Exa no entendió la búsqueda");
    Same("500", ErrorText(Provider::kTavily, 500), "Tavily respondió con error 500");

    printf("\n-- why it failed (0.6.16): one text per cause\n");
    {
        Memory ok{90 * 1024, 30 * 1024, 2 * 1024 * 1024};
        std::string why;
        Check("enough memory", EnoughMemory(ok, &why));
        Memory low = ok;
        low.internal_free = 30 * 1024;
        Check("internal RAM short", !EnoughMemory(low, &why) &&
                                       why == "Latiddo no tiene memoria libre ahora (RAM libre: 30 KB; hacen falta 40)");
        Memory frag = ok;
        frag.internal_block = 9 * 1024;  // enough in total, but in pieces
        Check("fragmented: the largest block", !EnoughMemory(frag, &why) &&
                                                  why == "Latiddo no tiene memoria libre ahora (bloque libre más "
                                                         "grande: 9 KB; hacen falta 12)");
        Memory ps = ok;
        ps.psram_block = 20 * 1024;
        Check("PSRAM block short", !EnoughMemory(ps, &why) &&
                                       why.find("bloque libre más grande de PSRAM: 20 KB; hacen falta 40") != std::string::npos);

        Check("DNS", Classify(Stage::kDns, 0x8001, ok) == Failure::kDns);
        Check("connect", Classify(Stage::kConnect, 0x8004, ok) == Failure::kConnect);
        Check("other: as «no conecta»", Classify(Stage::kOther, 0, ok) == Failure::kConnect);
        Check("timeout", Classify(Stage::kTimeout, 0x8006, ok) == Failure::kTimeout);
        Check("TLS with memory: plain TLS", Classify(Stage::kTls, 0x801A, ok) == Failure::kTls);
        Check("TLS, mbedTLS setup failed: memory", Classify(Stage::kTls, kTlsSetupFailed, ok) == Failure::kTlsMemory);
        Check("TLS, PSRAM short after: memory", Classify(Stage::kTls, 0x801A, ps) == Failure::kTlsMemory);
        Memory tiny = ok;
        tiny.internal_block = 5 * 1024;
        Check("TLS, internal block tiny after: memory", Classify(Stage::kTls, 0x801A, tiny) == Failure::kTlsMemory);
        // 0.6.16, the DIY with the portal open and a conversation: «tls_failed, native=32770»
        Check("no socket (0x8002) at the TLS stage: not TLS", Classify(Stage::kTls, kNoSocketNative, ok) == Failure::kNoSocket);
        Check("no socket, memory short too: still no socket", Classify(Stage::kTls, 0x8002, tiny) == Failure::kNoSocket);
        Check("no socket at any stage", Classify(Stage::kConnect, 0x8002, ok) == Failure::kNoSocket &&
                                         Classify(Stage::kOther, 0x8002, ok) == Failure::kNoSocket);

        Same("text: DNS", FailText(Provider::kTavily, Failure::kDns, 0), "Sin DNS: Latiddo no encuentra Tavily");
        Same("text: connect", FailText(Provider::kExa, Failure::kConnect, 0), "No conecta con Exa");
        Same("text: TLS with its code", FailText(Provider::kTavily, Failure::kTls, 0x801A), "Error TLS con Tavily (0x801A)");
        Same("text: TLS without code", FailText(Provider::kTavily, Failure::kTls, 0), "Error TLS con Tavily");
        Same("text: TLS, memory", FailText(Provider::kTavily, Failure::kTlsMemory, kTlsSetupFailed),
             "Error TLS con Tavily: falta memoria");
        Same("text: timeout (kTimeoutMs)", FailText(Provider::kSearxng, Failure::kTimeout, 0), "SearXNG tarda más de 8 s");
        Same("text: HTTP is ErrorText", FailText(Provider::kTavily, Failure::kHttp, 401), "Clave de Tavily no válida");
        Same("text: no Wi-Fi", FailText(Provider::kTavily, Failure::kNoWifi, 0), "Sin Wi-Fi");
        Same("text: no socket, without its code", FailText(Provider::kTavily, Failure::kNoSocket, kNoSocketNative),
             "Latiddo no tiene conexiones libres ahora: prueba en unos segundos");
        Check("no socket: its own number in the diary", static_cast<int>(Failure::kNoSocket) == 11);
        Check("no cause says «no responde»", [] {
            for (int f = 1; f <= 11; f++) {
                if (FailText(Provider::kTavily, static_cast<Failure>(f), 0).find("no responde") != std::string::npos) return false;
            }
            return true;
        }());
        Same("ids for the log", std::string(FailureId(Failure::kTlsMemory)) + "," + FailureId(Failure::kDns) + "," +
                                    FailureId(Failure::kTimeout) + "," + FailureId(Failure::kNoSocket),
             "tls_memory,dns,timeout,no_socket");
    }

    printf("\n-- Tavily's balance (0.6.17, «Ver saldo»)\n");
    {
        Request r;
        std::string err;
        Check("usage: no key, no request", !BuildUsageRequest("", &r, &err) && !err.empty());
        Check("usage: GET to api.tavily.com/usage", BuildUsageRequest("tvly-abcdef123456", &r, &err) && r.method == "GET" &&
                                                        r.url == "https://api.tavily.com/usage" && r.body.empty());
        Check("usage: the key only in its Bearer header",
              r.headers.size() == 1 && r.headers[0].first == "Authorization" &&
                  r.headers[0].second == "Bearer tvly-abcdef123456" && r.url.find("tvly") == std::string::npos);

        // The fields of Tavily's documentation (GET /usage, 200)
        const std::string full =
            "{\"key\":{\"usage\":150,\"limit\":1000,\"search_usage\":100,\"extract_usage\":25,\"crawl_usage\":15,"
            "\"map_usage\":7,\"research_usage\":3},\"account\":{\"current_plan\":\"Bootstrap\",\"plan_usage\":500,"
            "\"plan_limit\":15000,\"paygo_usage\":25,\"paygo_limit\":100,\"search_usage\":350}}";
        Usage u;
        Check("usage: the documented answer", ParseUsage(full, &u, &err));
        Check("usage: plan 500 of 15000 (Bootstrap)", u.plan == "Bootstrap" && u.plan_used == 500 && u.plan_limit == 15000);
        Check("usage: key 150 of 1000", u.key_used == 150 && u.key_limit == 1000);
        Check("usage: pay as you go 25 of 100", u.paygo_used == 25 && u.paygo_limit == 100);
        Same("usage: the log line, never the key", UsageLog(u), "plan 500/15000 (Bootstrap), key 150/1000, paygo 25/100");

        // The free plan as it comes: the key without a limit of its own (null), no pay as you go
        const std::string free_plan =
            "{\"key\":{\"usage\":37,\"limit\":null},\"account\":{\"current_plan\":\"Researcher\",\"plan_usage\":37,"
            "\"plan_limit\":1000,\"paygo_usage\":0,\"paygo_limit\":0}}";
        Check("usage: free plan", ParseUsage(free_plan, &u, &err) && u.plan == "Researcher" && u.plan_used == 37 &&
                                      u.plan_limit == 1000);
        Check("usage: limit null = none of its own", u.key_used == 37 && u.key_limit == -1);
        Check("usage: paygo limit 0 = none", u.paygo_used == 0 && u.paygo_limit == -1);
        Same("usage: log of the free plan", UsageLog(u), "plan 37/1000 (Researcher), key 37/-, paygo 0/-");

        Check("usage: only the key", ParseUsage("{\"key\":{\"usage\":5}}", &u, &err) && u.key_used == 5 &&
                                         u.plan_used == -1 && u.plan_limit == -1 && u.plan.empty());
        Check("usage: only the account", ParseUsage("{\"account\":{\"plan_usage\":12,\"plan_limit\":1000}}", &u, &err) &&
                                             u.plan_used == 12 && u.key_used == -1);
        Check("usage: negative and text counts are not said (none left: refused)",
              !ParseUsage("{\"key\":{\"usage\":-3},\"account\":{\"plan_usage\":\"12\",\"plan_limit\":1000}}", &u, &err));
        Check("usage: a plan name on one line, cut",
              ParseUsage("{\"account\":{\"plan_usage\":1,\"current_plan\":\"  Plan\\nmuy " + std::string(60, 'x') + "\"}}",
                         &u, &err) &&
                  u.plan.find('\n') == std::string::npos && Chars(u.plan) <= kMaxPlanName && u.plan.rfind("Plan muy", 0) == 0);
        Check("usage: not JSON", !ParseUsage("<html>502</html>", &u, &err) &&
                                     err == "Tavily respondió algo que Latiddo no entiende");
        Check("usage: neither key nor account (Tavily's 401 body)",
              !ParseUsage("{\"detail\":{\"error\":\"Unauthorized: missing or invalid API key.\"}}", &u, &err));
        Check("usage: no count at all", !ParseUsage("{\"key\":{},\"account\":{\"current_plan\":\"Researcher\"}}", &u, &err));
        Check("usage: a cut answer", !ParseUsage(full.substr(0, 60), &u, &err));

        Check("Retry-After: seconds", ParseRetryAfter(" 240 ") == 240);
        Check("Retry-After: none", ParseRetryAfter("") == -1);
        Check("Retry-After: the date form is not read", ParseRetryAfter("Wed, 21 Oct 2026 07:28:00 GMT") == -1);
        Check("Retry-After: at most a day", ParseRetryAfter("999999") == 24 * 3600);

        int wait = 0;
        Check("ask: never asked", UsageMayAsk(-1, -1, &wait));
        Check("ask: 20 s ago, wait 40 s", !UsageMayAsk(20, -1, &wait) && wait == 40);
        Check("ask: a minute ago, yes", UsageMayAsk(60, -1, &wait));
        Check("ask: after a 429 of 240 s, 100 s ago: wait 140 s", !UsageMayAsk(100, 240, &wait) && wait == 140);
        Check("ask: a 429 of 10 s still waits the minute", !UsageMayAsk(30, 10, &wait) && wait == 30);
        Check("ask: after the 429's time, yes", UsageMayAsk(240, 240, &wait));
        Check("ask: never more than 10 in 10 min", kUsageMinSeconds >= 60);

        Same("wait: seconds", WaitText(40), "40 s");
        Same("wait: minutes, rounded up", WaitText(140), "3 min");
        Same("wait: never 0", WaitText(0), "1 s");
        Same("error 401", UsageErrorText(401, -1), "Tavily no acepta la clave");
        Same("error 403", UsageErrorText(403, -1), "Tavily no acepta la clave");
        Same("error 429 with Retry-After", UsageErrorText(429, 240), "Tavily pide esperar 4 min para volver a consultar el saldo");
        Same("error 429 without it", UsageErrorText(429, -1), "Tavily pide esperar un poco para volver a consultar el saldo");
        Same("error 500", UsageErrorText(500, -1), "Tavily respondió con error 500");
        Same("no answer", UsageErrorText(-1, -1), "Tavily no responde");
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
