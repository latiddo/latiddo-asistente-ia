// Unit tests of «Contar un fallo» (latiddo_report_rules, 0.6.13), on the PC. Standard library only
// (and latiddo_json to read the payload back).
//
//   g++ -std=c++20 -I.. report_test.cc ../latiddo_report_rules.cc ../latiddo_json.cc -o report_test
//   ./report_test [payload.json]   (with a file name: writes there a sample payload, for the web's tests)

#include <cstdio>
#include <string>

#include "latiddo_json.h"
#include "latiddo_report_rules.h"

using namespace latiddo_report_rules;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

}  // namespace

int main(int argc, char** argv) {
    printf("-- SHA-256 (FIPS 180-4 vectors) and the device's summary\n");
    Check("SHA-256 of \"\"", Sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    Check("SHA-256 of \"abc\"", Sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    Check("SHA-256 of 56 bytes (two blocks)",
          Sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    const uint8_t mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    const std::string id = DeviceId(mac);
    Check("device: 16 hex", id.size() == 16 && id.find_first_not_of("0123456789abcdef") == std::string::npos);
    Check("device: the summary of the MAC, never the MAC", id == Sha256Hex("latiddo-device:02:00:00:00:00:01").substr(0, 16) &&
                                                              id.find("020000") == std::string::npos);
    const uint8_t other[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x02};
    Check("another device, another summary", DeviceId(other) != id);

    printf("-- the user's text\n");
    Check("trimmed", CleanText("  hola \n") == "hola");
    Check("CR LF as LF, tabs kept", CleanText("a\r\nb\tc\rd") == "a\nb\tc\nd");
    Check("no control characters", CleanText(std::string("a\x01" "b\x7f" "c\x1b[31m", 10)) == "abc[31m");
    Check("invalid UTF-8 left out", CleanText("a\xff\xfe" "b\xc3") == "ab");
    Check("accents and emoji kept", CleanText("Se apagó 💛") == "Se apagó 💛");
    std::string many;
    for (int i = 0; i < 1500; i++) many += "ñ";
    const std::string cut = CleanText(many);
    Check("at most 1000 characters (not bytes)", cut.size() == 2000);
    Check("empty after cleaning", CleanText(" \n\t\x02").empty());

    printf("-- JSON\n");
    Check("JSON string", JsonString("a\"b\\c\nd\x01") == "\"a\\\"b\\\\c\\nd\\u0001\"");
    Check("board keys", BoardKey("latiddo-proto") == "diy" && BoardKey("latiddo-waveshare-154") == "waveshare" &&
                            BoardKey("otra") == "");
    Check("reset names", std::string(ResetName(1)) == "power_on" && std::string(ResetName(9)) == "brownout" &&
                             std::string(ResetName(99)) == "unknown");
    Tech t;
    t.reset = ResetName(3);
    t.uptime_s = 3725;
    t.heap_internal = 61234;
    t.heap_internal_min = 40112;
    t.psram_free = 5123456;
    t.rssi = -58;
    t.events_json = "[[81,0,\"boot\",1],[12147,1795788151,\"state\",9]]";
    const std::string text = CleanText("Se quedó la pantalla negra al quitar el USB.\n\"¿Por qué?\"");
    const std::string p = Payload(id, "diy", "0.6.13", "abc1234", JsonString(text), &t);
    latiddo_json::Value v;
    auto str = [](const latiddo_json::Value& o, const char* k) {
        std::string x;
        return o.String(k, &x) ? x : std::string("?");
    };
    auto num = [](const latiddo_json::Value& o, const char* k) {
        double x = 0;
        return o.Number(k, &x) ? x : 1e9;
    };
    using T = latiddo_json::Value::Type;
    Check("the payload is JSON", latiddo_json::Parse(p, &v));
    Check("... its fields", str(v, "device") == id && str(v, "board") == "diy" && str(v, "version") == "0.6.13" &&
                                str(v, "commit") == "abc1234" && str(v, "text") == text);
    const latiddo_json::Value* tv = v.Get("tech");
    const latiddo_json::Value* ev = tv != nullptr ? tv->Get("events") : nullptr;
    Check("... the technical data", tv != nullptr && str(*tv, "reset") == "software" && num(*tv, "rssi") == -58 &&
                                        ev != nullptr && ev->IsArray() && ev->array.size() == 2);
    Check("... never the MAC, an SSID or an IP field", p.find("98:c3") == std::string::npos &&
                                                           p.find("ssid") == std::string::npos &&
                                                           p.find("\"ip\"") == std::string::npos);
    const std::string q = Payload(id, "diy", "0.6.13", "abc1234", JsonString(text), nullptr);
    Check("without the technical data: tech null", latiddo_json::Parse(q, &v) && v.Get("tech") != nullptr &&
                                                       v.Get("tech")->type == T::kNull);
    const std::string preview = Payload(id, "diy", "0.6.13", "abc1234", "null", &t);
    Check("the preview: text null", latiddo_json::Parse(preview, &v) && v.Get("text") != nullptr &&
                                        v.Get("text")->type == T::kNull);

    printf("-- 5 a day\n");
    DayCount c;
    const int today = 20423;
    int sent = 0;
    while (CanSend(c, today) && sent < 10) {
        c = AfterSend(c, today);
        sent++;
    }
    Check("5 the same day, not a 6th", sent == kMaxPerDay && !CanSend(c, today) && SentToday(c, today) == 5);
    Check("the next day: again", CanSend(c, today + 1) && SentToday(c, today + 1) == 0);
    Check("the next day's first: counted from 1", AfterSend(c, today + 1).sent == 1);

    printf("-- a network failure: once more, 5 s later\n");
    Check("no connection on the first try: once more", RetryAfter(0, -1) && kRetryDelayMs == 5000);
    Check("... but not a third time", !RetryAfter(1, -1));
    Check("an answer of the web (200, 400, 429, 500): never again", !RetryAfter(0, 200) && !RetryAfter(0, 400) &&
                                                                      !RetryAfter(0, 429) && !RetryAfter(0, 500));
    DayCount r;
    r = AfterSend(r, today);  // the retry that went: one send, not two
    Check("a send that went after its retry counts once", SentToday(r, today) == 1);

    if (argc > 1) {
        FILE* f = fopen(argv[1], "wb");
        if (f != nullptr) {
            fwrite(p.data(), 1, p.size(), f);
            fclose(f);
            printf("wrote %s\n", argv[1]);
        }
    }
    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
