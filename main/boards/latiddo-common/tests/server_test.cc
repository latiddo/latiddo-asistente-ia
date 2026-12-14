// Unit tests of latiddo_server_rules (the AI's server, 0.6.20: the OTA address of the user's own
// Xiaozhi server, its host, «en casa», the texts and the confirmation on Latiddo; 0.6.30: why the
// OTA check failed, for «No encuentro mi servidor»), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. server_test.cc ../latiddo_server_rules.cc -o server_test
#include <cstdio>
#include <string>

#include "latiddo_server_rules.h"

using namespace latiddo_server_rules;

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

}  // namespace

int main() {
    // ---------------------------------------------------------------- the host of a URL
    Same("host and port", HostPort("http://192.168.1.20:8003/xiaozhi/ota/"), "192.168.1.20:8003");
    Same("host without port", HostPort("https://api.example.com/xiaozhi/ota/"), "api.example.com");
    Same("lowercase", HostPort("http://Mi-Servidor.LOCAL:8003/ota"), "mi-servidor.local:8003");
    Same("never the user info", HostPort("http://user:secret@10.0.0.5:8003/ota/"), "10.0.0.5:8003");
    Same("query, no path", HostPort("http://10.0.0.5:8003?x=1"), "10.0.0.5:8003");
    Same("no scheme: none", HostPort("192.168.1.20:8003/xiaozhi/ota/"), "");
    Same("IPv6", HostPort("http://[fd00::5]:8003/ota/"), "[fd00::5]:8003");

    // ---------------------------------------------------------------- user:password@ out (/api/status)
    Same("user and password out", StripUserInfo("http://user:secret@10.0.0.5:8003/xiaozhi/ota/"), "http://10.0.0.5:8003/xiaozhi/ota/");
    Same("only a user out", StripUserInfo("https://admin@ota.example.com/ota/"), "https://ota.example.com/ota/");
    Same("an @ in the password", StripUserInfo("http://u:p@ss@10.0.0.5:8003/ota/"), "http://10.0.0.5:8003/ota/");
    Same("an @ in the path stays", StripUserInfo("http://10.0.0.5:8003/ota/a@b"), "http://10.0.0.5:8003/ota/a@b");
    Same("an @ in the query stays", StripUserInfo("http://10.0.0.5:8003/ota?x=a@b"), "http://10.0.0.5:8003/ota?x=a@b");
    Same("nothing to take", StripUserInfo("http://192.168.1.20:8003/xiaozhi/ota/"), "http://192.168.1.20:8003/xiaozhi/ota/");
    Same("no path", StripUserInfo("http://u:p@10.0.0.5:8003"), "http://10.0.0.5:8003");
    Same("no scheme: as it is", StripUserInfo("u:p@10.0.0.5"), "u:p@10.0.0.5");

    // ---------------------------------------------------------------- «en casa»
    Check("192.168.x", IsLocalHost("192.168.1.20:8003"));
    Check("10.x", IsLocalHost("10.1.2.3"));
    Check("172.16.x", IsLocalHost("172.16.0.1:80"));
    Check("172.31.x", IsLocalHost("172.31.255.255"));
    Check("172.32.x is not", !IsLocalHost("172.32.0.1"));
    Check("172.15.x is not", !IsLocalHost("172.15.0.1"));
    Check("127.x", IsLocalHost("127.0.0.1:8003"));
    Check("169.254.x", IsLocalHost("169.254.10.1"));
    Check(".local", IsLocalHost("ubuntu.local:8003"));
    Check(".local with a final dot", IsLocalHost("ubuntu.local."));
    Check("localhost", IsLocalHost("localhost:8003"));
    Check("a public name is not", !IsLocalHost("api.tenclass.net"));
    Check("a public IP is not", !IsLocalHost("8.8.8.8:8003"));
    Check("192.168 inside a name is not", !IsLocalHost("192.168.1.20.example.com"));
    Check("«local» without the dot is not", !IsLocalHost("mylocal"));
    Check("a bad IPv4 is not", !IsLocalHost("192.168.1.300"));
    Check("IPv6 unique local", IsLocalHost("[fd00::5]:8003"));
    Check("IPv6 public is not", !IsLocalHost("[2001:db8::1]:8003"));

    // ---------------------------------------------------------------- the address
    Same("valid http", Reject("http://192.168.1.20:8003/xiaozhi/ota/"), "");
    Same("valid https", Reject("https://ota.example.com/xiaozhi/ota/"), "");
    Same("spaces around: fine", Reject("  http://192.168.1.20:8003/xiaozhi/ota/  "), "");
    Same("trimmed", Trim("  http://x/ \n"), "http://x/");
    Check("the WebSocket: refused, says why", Reject("ws://192.168.1.20:8000/xiaozhi/v1/").find("WebSocket") != std::string::npos);
    Check("wss too", Reject("WSS://example.com/xiaozhi/v1/").find("WebSocket") != std::string::npos);
    Check("no scheme", Reject("192.168.1.20:8003/xiaozhi/ota/").find("http://") != std::string::npos);
    Check("ftp", !Reject("ftp://192.168.1.20/").empty());
    Check("no host", !Reject("http:///xiaozhi/ota/").empty());
    Check("only a port", !Reject("http://:8003/xiaozhi/ota/").empty());
    Check("a space inside", !Reject("http://192.168.1.20:8003/xiaozhi ota/").empty());
    Check("an accent", !Reject("http://servidor-de-casa.local/año/").empty());
    Same("255 characters: fine", Reject("http://a/" + std::string(255 - 9, 'x')), "");
    Check("256: too long", Reject("http://a/" + std::string(256 - 9, 'x')).find("larga") != std::string::npos);

    // ---------------------------------------------------------------- the texts
    Same("header, cloud", HeaderLabel(false), "Nube");
    Same("header, own", HeaderLabel(true), "Servidor propio");
    Same("service, cloud", ServiceName(false), "xiaozhi.me");
    Same("service, own", ServiceName(true), "tu servidor");
    Same("activation, cloud", ActivationLine(false), "Regístralo en xiaozhi.me");
    Same("activation, own", ActivationLine(true), "Regístralo en tu servidor");

    // ---------------------------------------------------------------- the confirmation
    {
        Confirmation c;
        Same("nothing yet", ResultName(c.result()), "none");
        std::string none;
        Check("no click without a request", !c.Accept(&none) && none.empty());
        Check("no cancel without a request", !c.Cancel());
        Check("start", c.Start("http://10.0.0.5:8003/ota/", 100));
        Check("pending", c.pending());
        Check("request 1", c.seq() == 1);
        Check("30 s left", c.SecondsLeft(100) == kConfirmSeconds);
        Check("12 s left", c.SecondsLeft(118) == 12);
        Check("a second one waits", !c.Start("http://10.0.0.6:8003/ota/", 101));
        Check("still the first", c.url() == "http://10.0.0.5:8003/ota/");
        Check("not expired at 129", !c.Tick(129));
        std::string url;
        Check("the click takes it", c.Accept(&url));
        Same("its URL", url, "http://10.0.0.5:8003/ota/");
        Same("confirmed", ResultName(c.result()), "confirmed");
        Check("only once", !c.Accept(&url));
        Check("not pending", !c.pending() && c.SecondsLeft(120) == 0);
    }
    {
        Confirmation c;
        c.Start("http://10.0.0.5:8003/ota/", 0);
        Check("the double click cancels", c.Cancel());
        Same("cancelled", ResultName(c.result()), "cancelled");
        Check("its URL forgotten", c.url().empty());
        std::string url;
        Check("then no click", !c.Accept(&url));
        Check("another request", c.Start("http://10.0.0.7:8003/ota/", 5) && c.seq() == 2);
    }
    {
        Confirmation c;
        c.Start("http://10.0.0.5:8003/ota/", 0);
        Check("expires at 30 s, once", c.Tick(kConfirmSeconds) && !c.Tick(kConfirmSeconds + 1));
        Same("expired", ResultName(c.result()), "expired");
        std::string url;
        Check("a late click does nothing", !c.Accept(&url) && url.empty());
        Check("a late double click does nothing", !c.Cancel());
    }

    // ---------------------------------------------------------------- «No encuentro mi servidor» (0.6.30)
    // The real strings of esp-ml307 NetworkError::ToString() ("%s (%s)", "%s (%s, native=%d)",
    // "%s %d (%s)" for HttpFailed), as Ota::CheckVersion gives them
    {
        int st = 0, nat = 0;
        Check("dns, http (getaddrinfo EAI_FAIL)", ParseError("DNS resolution failed (dns_failed, native=202)", &st, &nat) == ErrorKind::kDns && nat == 202);
        Check("dns, https (esp-tls 0x8001)", ParseError("DNS resolution failed (dns_failed, native=32769)", &st, &nat) == ErrorKind::kDns);
        Check("refused", ParseError("Connection failed (connect_failed, native=111)", &st, &nat) == ErrorKind::kConnect && nat == 111);
        Check("unreachable", ParseError("Connection failed (connect_failed, native=118)", &st, &nat) == ErrorKind::kConnect && nat == 118);
        Check("https connect (0x8004)", ParseError("Connection failed (connect_failed, native=32772)", &st, &nat) == ErrorKind::kConnect && nat == 32772);
        Check("timeout with errno", ParseError("Connection timed out (timeout, native=116)", &st, &nat) == ErrorKind::kTimeout);
        Check("timeout", ParseError("Connection timed out (timeout)", &st, &nat) == ErrorKind::kTimeout && nat == 0);
        Check("tls", ParseError("TLS handshake failed (tls_failed, native=32794)", &st, &nat) == ErrorKind::kTls);
        Check("http 404", ParseError("HTTP request failed 404 (http_failed)", &st, &nat) == ErrorKind::kHttp && st == 404 && nat == 0);
        Check("http 502", ParseError("HTTP request failed 502 (http_failed)", &st, &nat) == ErrorKind::kHttp && st == 502);
        Check("http without a code", ParseError("HTTP request failed (http_failed)", &st, &nat) == ErrorKind::kHttp && st == 0);
        Check("not JSON", ParseError("Protocol error (protocol_error)", &st, &nat) == ErrorKind::kProtocol);
        Check("bad URL", ParseError("Invalid argument (invalid_argument)", &st, &nat) == ErrorKind::kInvalid);
        Check("disconnected: other", ParseError("Server disconnected (server_disconnected)", &st, &nat) == ErrorKind::kOther);
        Check("unknown: other", ParseError("Unknown network error (unknown, native=-1)", &st, &nat) == ErrorKind::kOther && nat == -1);
        Check("empty: other", ParseError("", &st, &nat) == ErrorKind::kOther);
        Check("no parenthesis: other", ParseError("whatever", &st, &nat) == ErrorKind::kOther);
    }
    {
        auto cause = [](const char* detail, bool wifi, bool custom, int probe) {
            int st = 0, nat = 0;
            const ErrorKind k = ParseError(detail, &st, &nat);
            return CauseName(Classify(k, nat, st, wifi, custom, probe));
        };
        Same("no Wi-Fi wins", cause("HTTP request failed 404 (http_failed)", false, true, -1), "no_wifi");
        Same("xiaozhi.me's DNS: no internet", cause("DNS resolution failed (dns_failed, native=32769)", true, false, -1), "no_internet");
        Same("your DNS, releases resolves: bad address", cause("DNS resolution failed (dns_failed, native=202)", true, true, 1), "bad_address");
        Same("your DNS, releases does not: no internet", cause("DNS resolution failed (dns_failed, native=202)", true, true, 0), "no_internet");
        Same("your DNS, no probe: no answer", cause("DNS resolution failed (dns_failed, native=202)", true, true, -1), "no_answer");
        Same("refused", cause("Connection failed (connect_failed, native=111)", true, true, -1), "refused");
        Same("refused as lwIP says it (reset while connecting)", cause("Connection failed (connect_failed, native=104)", true, true, -1), "refused");
        Same("unreachable: no answer", cause("Connection failed (connect_failed, native=118)", true, true, -1), "no_answer");
        Same("https connect: no answer", cause("Connection failed (connect_failed, native=32772)", true, false, -1), "no_answer");
        Same("timeout: no answer", cause("Connection timed out (timeout, native=116)", true, true, -1), "no_answer");
        Same("404: bad path", cause("HTTP request failed 404 (http_failed)", true, true, -1), "bad_path");
        Same("403: bad path", cause("HTTP request failed 403 (http_failed)", true, true, -1), "bad_path");
        Same("500: server error", cause("HTTP request failed 500 (http_failed)", true, true, -1), "server_error");
        Same("301: not Xiaozhi", cause("HTTP request failed 301 (http_failed)", true, true, -1), "not_xiaozhi");
        Same("not JSON: not Xiaozhi", cause("Protocol error (protocol_error)", true, true, -1), "not_xiaozhi");
        Same("tls", cause("TLS handshake failed (tls_failed, native=32794)", true, false, -1), "tls");
        Same("bad URL: bad address", cause("Invalid argument (invalid_argument)", true, true, -1), "bad_address");
        Same("disconnected: no answer", cause("Server disconnected (server_disconnected)", true, true, -1), "no_answer");
        Same("unknown: no answer", cause("Unknown network error (unknown)", true, true, -1), "no_answer");
        Same("none: empty", CauseName(Cause::kNone), "");
        Check("probe only for your own server's DNS", NeedsDnsProbe(ErrorKind::kDns, true) && !NeedsDnsProbe(ErrorKind::kDns, false) && !NeedsDnsProbe(ErrorKind::kConnect, true));
    }
    {
        Same("screen, no internet", ScreenLine(Cause::kNoInternet, true, 0), "Sin internet");
        Same("screen, bad path", ScreenLine(Cause::kBadPath, true, 404), "Ruta incorrecta (404)");
        Same("screen, refused", ScreenLine(Cause::kRefused, true, 0), "Conexión rechazada");
        Same("screen, bad address", ScreenLine(Cause::kBadAddress, true, 0), "Dirección no encontrada");
        Same("screen, server error", ScreenLine(Cause::kServerError, true, 502), "Error 502 del servidor");
        Same("screen, no answer, own", ScreenLine(Cause::kNoAnswer, true, 0), "Tu servidor no responde");
        Same("screen, no answer, cloud", ScreenLine(Cause::kNoAnswer, false, 0), "xiaozhi.me no responde");
        Same("screen, no Wi-Fi", ScreenLine(Cause::kNoWifi, true, 0), "Sin WiFi");
        const Cause all[] = {Cause::kNoWifi, Cause::kNoInternet, Cause::kBadAddress, Cause::kBadPath, Cause::kRefused,
                             Cause::kNoAnswer, Cause::kServerError, Cause::kNotXiaozhi, Cause::kTls};
        bool short_lines = true, no_ellipsis = true, portal = true;
        for (Cause c : all) {
            for (bool custom : {false, true}) {
                const std::string line = ScreenLine(c, custom, 404);
                // characters, not bytes (the accents are 2 bytes): 26 fit 232 px in the 16 px font
                size_t chars = 0;
                for (unsigned char ch : line) chars += (ch & 0xC0) != 0x80;
                short_lines = short_lines && chars <= 26;
                no_ellipsis = no_ellipsis && line.find("\xE2\x80\xA6") == std::string::npos;
                const std::string text = PortalText(c, custom, 404, "10.0.0.5:8003");
                portal = portal && !text.empty() && text.find("\xE2\x80\xA6") == std::string::npos;
            }
        }
        Check("every screen line fits (26 characters)", short_lines);
        Check("no «…» on the screen (not in the fonts)", no_ellipsis);
        Check("a portal text for every cause", portal);
        Same("portal, refused", PortalText(Cause::kRefused, true, 0, "10.0.0.5:8003"),
             "Puerto cerrado en 10.0.0.5:8003: revisa el puerto (suele ser 8003) y que el servidor esté en marcha.");
        Same("portal, bad path", PortalText(Cause::kBadPath, true, 404, "10.0.0.5:8003"),
             "Tu servidor contesta, pero no en esa ruta (error 404): suele ser /xiaozhi/ota/.");
        Same("portal, none", PortalText(Cause::kNone, true, 0, "x"), "");
        Same("portal, bad address: the name without its port", PortalText(Cause::kBadAddress, true, 0, "noexiste.com:8003"),
             "El nombre noexiste.com no existe: revisa la dirección.");
        Same("retry 40", RetryLine(40), "Reintento en 40 s...");
        Same("retry 0", RetryLine(0), "Reintentando...");
        Check("retry now: not before 10 s after the failure", RetryNowAt(100, 103) == 110);
        Check("retry now: at once after 10 s", RetryNowAt(100, 110) == 110 && RetryNowAt(100, 250) == 250);
        Check("one failure: no screen", !ShowNoServer(0) && !ShowNoServer(1));
        Check("two in a row: the screen", ShowNoServer(2) && ShowNoServer(7));
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
