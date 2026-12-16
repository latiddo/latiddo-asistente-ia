#ifndef LATIDDO_TEXTCHAT_H
#define LATIDDO_TEXTCHAT_H

// The written chat with the AI (0.6.28): a message written in the portal or in Telegram goes to the AI
// as if said aloud, and its answer comes back as text. On by itself with the user's own server
// (latiddo_server::Custom(), asked at every message; a change of server restarts Latiddo, so there is
// no half state), off with xiaozhi.me: its detect message only takes a wake word ("Detect is only for
// wake words, do not send long texts"); then nothing is sent and the user reads
// latiddo_textchat_rules::kCloudText.
//
// One message at a time, only with Latiddo idle (no conversation, no alarm ringing): otherwise «Ahora
// estoy ocupado». Application::LatiddoSendText sends it as listen/detect with its text (escaped, no
// wake word audio) and the microphone sends nothing during the turn; the AI's tools run as by voice
// («añade leche a la lista» -> self.shopping). Latiddo says the answer aloud only when written in the
// portal, not in the silence or the travel mode; for Telegram never (its audio is dropped). A turn
// ends when the answer has been played, after kTurnSeconds, when someone says «Latiddo» (the voice
// wins) or when the server does not answer. Neither the text nor the answer go to the log: only their
// length and the tools.
//
// 0.6.29, the conversation: after an answer the connection stays open (Latiddo idle, the microphone
// sends nothing, the Wi-Fi back to power save), so the next message goes with the server's context,
// kWindowSeconds after the answer and at most kWindowCapSeconds after the last message sent. It ends
// then, with «Terminar» / «adiós» / /fin (EndByUser), «🗑 Borrar» / /borrar (ClearByUser: the portal's
// history goes too), «Latiddo» (VoiceTookOver: the voice goes on in the same connection, with the
// context), the AI's goodbye, or when the connection closes (ChannelClosed). 0.6.31: a message from the
// other channel (Telegram after the portal, or the reverse) starts a new conversation on a new
// connection (rules::SameConversation). Before, one conversation for the
// portal and Telegram. Telegram stays out of what is seen at home: during a Telegram turn nothing is
// shown on the robot's screen (Private), and a conversation only Telegram took part in shows nothing
// in the portal (no «Conversación abierta», no grey line).
// The rules and every text: latiddo_textchat_rules.

#include <cstdint>
#include <functional>
#include <string>

#include <cJSON.h>

#include "latiddo_textchat_rules.h"

namespace latiddo_textchat {

using Channel = latiddo_textchat_rules::Channel;

// The chat with the AI is on: the user's own server
bool Enabled();

// Application task. A message for the AI: the turn's id (> 0), or 0 and why not in `refusal` (a
// sentence for the user). `done` runs in the application task with the answer when the turn ends.
uint32_t Start(Channel channel, const std::string& text, std::string* refusal,
               std::function<void(const std::string& answer)> done = nullptr);
// Any task: the answer of turn `id` once it has ended (the last few are kept)
bool Result(uint32_t id, std::string* answer);
// A number drawn at every start-up: the portal sees a restart in the middle of a turn
uint32_t Boot();

// /api/chat: "ai": {"on", "busy", "id" (the last turn), "boot", "open", "left_s"}; "open" only for a
// conversation the portal took part in
void AddStatus(cJSON* root);

// ---- 0.6.29: the conversation (application task unless said)
bool Open();  // any task: a conversation waits for the next message (no turn now)
// The user ends it («Terminar», «adiós», /fin) or erases it («🗑 Borrar», /borrar: the portal's
// history and the chat's questions too). The sentence for the user.
std::string EndByUser(bool from_portal);
std::string ClearByUser();

// ---- application.cc (any task unless said)
bool Busy();     // a written turn: the microphone sends nothing, the log shows no words
bool Silent();   // its answer is not played (Telegram, silence, travel)
bool Private();  // a Telegram turn: nothing of it on the robot's screen
void Heard(const char* stt);       // an stt of the turn (the echo, «% tool»)
// 0.6.31: the written message went to the server (Application::LatiddoSendTextWhenReady); a turn that
// ends before it answers «No he podido enviarlo: prueba otra vez.»
void Sent();
// 0.6.31: a tool of this turn did nothing (self.screen.draw blocked in a Telegram turn...): not in the
// answer's «🔧» line. Its MCP name («self.screen.draw»).
void NotDone(const char* tool);
void Said(const char* sentence);   // a sentence of the answer
// Application task: the turn is over, how (the device is back to idle, the voice took over, the
// server did not answer)
void Over(latiddo_textchat_rules::End how);
// Application task: «Latiddo» was heard (a turn: over; a conversation: the voice goes on with it)
void VoiceTookOver();
// Application task: the audio channel closed (the server, the network, a setting, Latiddo itself)
void ChannelClosed();

}  // namespace latiddo_textchat

#endif  // LATIDDO_TEXTCHAT_H
