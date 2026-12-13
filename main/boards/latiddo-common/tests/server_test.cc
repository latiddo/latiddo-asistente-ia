// Unit tests of latiddo_server_rules (the AI's server, 0.6.20: the OTA address of the user's own
// Xiaozhi server, its host, «en casa», the texts and the confirmation on Latiddo), on the PC:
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

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
