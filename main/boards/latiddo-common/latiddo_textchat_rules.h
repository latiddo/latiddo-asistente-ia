#ifndef LATIDDO_TEXTCHAT_RULES_H
#define LATIDDO_TEXTCHAT_RULES_H

// The written chat with the AI (0.6.28), the part without the device (tests/textchat_test.cc on the
// PC): whether a message may go, whether Latiddo says the answer aloud, and
// the answer put together from what the server sends back (the sentences of its TTS, the tools it
// ran) with every text the user reads. The device part: latiddo_textchat.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace latiddo_textchat_rules {

constexpr size_t kMaxChars = 300;   // characters (UTF-8 code points), as the portal's box
constexpr int kTurnSeconds = 60;    // the AI's answer, at most (then what came, or kTimeoutText)
constexpr int kTypingSeconds = 5;   // Telegram's «escribiendo…» lasts about that long
// 0.6.29: the conversation stays open after each answer (the connection kept: the server keeps its
// context), kWindowSeconds after the answer, never more than kWindowCapSeconds after the last
// message sent: the server closes a connection without voice 180 s after its last message
// (close_connection_no_voice_time 120 + 60), and Latiddo closes first.
constexpr int kWindowSeconds = 120;
constexpr int kWindowCapSeconds = 165;

// Where the message was written
enum class Channel { kPortal, kTelegram };

// UTF-8 code points of `s` (a bad byte counts as one)
size_t Chars(const std::string& s);
// The message as it goes: line breaks and tabs as spaces, spaces at both ends trimmed, and every
// byte that is not valid UTF-8 as «�» (U+FFFD): a bad text frame makes the server close the
// connection (seen: Latin-1 «quién»)
std::string Clean(const std::string& s);

// Why a message cannot go now (kNone: it goes)
enum class Refusal { kNone, kEmpty, kTooLong, kCloud, kNoWifi, kBusy };
struct Situation {
    bool custom = false;       // latiddo_server::Custom(): the user's own server (the chat is on)
    bool wifi = false;
    bool idle = false;         // nothing else going on (no conversation, no alarm ringing)
    bool turn = false;         // another written message is still waiting for its answer
};
Refusal Check(const Situation& s, const std::string& cleaned);
std::string RefusalText(Refusal r);

// The notice of the cloud (xiaozhi.me): the portal's line under the box, the answers, Telegram's help
extern const char* const kCloudText;

// Whether Latiddo says the answer aloud: written in the portal (at home), not in the silence mode nor
// in the travel mode; never for Telegram (written from anywhere)
bool Speaks(Channel c, bool muted, bool travel);

// 0.6.32: the "source" of the written message (listen/detect), so the user's own server knows a
// message came from Telegram (not said aloud, written from anywhere): "telegram", only with the
// user's own server (xiaozhi.me gets the message as before); "" (no field) otherwise
const char* Source(Channel c, bool own_server);

// The answer, from the server's messages during the turn
struct Turn {
    std::vector<std::string> sentences;  // tts sentence_start
    std::vector<std::string> tools;      // stt «% name» (each once)
    std::vector<std::string> not_done;   // 0.6.31: tools that did nothing (NotDone): not shown
    bool farewell = false;               // a sentence ended with an end mark («END»): the AI said goodbye
};
// An stt of the turn: «% self_shopping» is a tool the server ran; anything else is the user's text
// echoed (left out)
void Heard(Turn* t, const std::string& stt);
// A sentence of the answer; its end mark («END», latiddo_end_mark) never shown: a farewell
void Said(Turn* t, const std::string& sentence);
// 0.6.31: a tool of the turn did nothing (self.screen.draw blocked in a Telegram turn): left out of
// the «🔧» line. Its MCP name («self.screen.draw») or the server's («self_screen_draw»).
void NotDone(Turn* t, const std::string& tool);
// «lista de la compra» for self_shopping...; "" for the ones not worth showing
std::string ToolLabel(const std::string& name);

// kNotSent (0.6.31): the turn ended before its text went to the server
enum class End { kDone, kTimeout, kInterrupted, kNoServer, kNotSent };
// 0.6.31: a turn «done» whose text never went (the channel closed under it): kNotSent
End Settle(End how, bool sent);
extern const char* const kNotSentText;  // «No he podido enviarlo: prueba otra vez.»
// What the user reads: the sentences, then «🔧 lista de la compra, búsqueda en internet»
std::string Answer(const Turn& t, End how);
// 0.6.32: a «.» after an answer that ends in a letter or a number (the server's last sentence
// comes without its stop); after any other mark (. ! ? … » ) : an emoji…) as it is
std::string FinalStop(const std::string& text);

// ---- 0.6.29: the conversation (esp_timer microseconds)
// When the open conversation ends: kWindowSeconds after the answer, at most kWindowCapSeconds after
// the last message sent
int64_t WindowEndUs(int64_t answered_us, int64_t sent_us);
// Seconds left, rounded up (0: over)
int LeftSeconds(int64_t end_us, int64_t now_us);
// Why it ended
enum class Close {
    kTimeout,    // kWindowSeconds without writing
    kEnded,      // «Terminar», «adiós», /fin
    kCleared,    // «🗑 Borrar», «empezar de cero», /borrar, /nuevo: the history goes too
    kVoice,      // «Latiddo»: the voice goes on in the same connection
    kFarewell,   // the AI said goodbye
    kNoAnswer,   // the AI did not answer in time
    kConnection,  // the connection closed (the server, the network, a setting...)
    kChannel      // 0.6.31: a message from the other channel (Telegram / portal): a new conversation
};
// The portal's grey line: «— Fin de la conversación (2 min sin escribir) —»; "" for kCleared (the
// history is emptied)
std::string Separator(Close why);
// 0.6.31: the next message goes on with the open conversation: one is open, its connection too, and
// it comes from the same channel. From the other one (Telegram after the portal, or the reverse) a new
// conversation, on a new connection: the AI mixed them (told in Telegram «no ve la pantalla», it did
// not draw for the portal a minute later).
bool SameConversation(bool alive, bool connected, Channel last, Channel now);
// Who takes a message written in the portal: true for the AI while a conversation is open, the AI
// asked (wrote) last and the chat is not waiting for its own question, unless it is a complete order
// (latiddo_text::CompleteOrder: those stay local and instant)
bool AiAnswers(bool open, bool ai_last, bool local_waiting, bool complete_order);

extern const char* const kEndedText;        // «Vale, cierro la conversación.»
extern const char* const kClearedText;      // «Conversación borrada: empezamos de cero.»
extern const char* const kNoConversationText;
extern const char* const kAnsweringText;    // «Terminar» / «Borrar» while the AI answers

}  // namespace latiddo_textchat_rules

#endif  // LATIDDO_TEXTCHAT_RULES_H
