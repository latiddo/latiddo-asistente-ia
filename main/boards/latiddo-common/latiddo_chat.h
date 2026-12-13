#ifndef LATIDDO_CHAT_H
#define LATIDDO_CHAT_H

#include <cstdint>
#include <string>
#include <vector>

// Text chat of the Latiddo boards: one written sentence -> latiddo_text understands it ->
// this runs it with the same modules as the voice and the buttons (latiddo_reminders,
// latiddo_focus, latiddo_buttons, latiddo_silence) and answers with a short Spanish sentence,
// "✓ ..." when something was done. Silent: the robot does not speak (to use it in a café); it
// only acts, and an alert still beeps as usual.
//
// One conversation for every text channel (web portal now; USB, Desk and MCP later): the open
// question ("¿A qué hora?", "¿Qué te recuerdo?", "¿Cuándo y qué te recuerdo?", "¿Cuál borro?",
// and since 0.6.6 "¿De cuánto tiempo?", "¿De cuántos minutos?", "¿Qué hábito?") and the last
// kHistory messages, in RAM (lost on a restart). Application task only.
//
// The portal's buttons (0.6.6) send «Recordatorio», «Temporizador», «Nuevo hábito» and «Focus»
// alone: the robot asks what is missing, and the next sentence answers it (or is another order,
// and then the question is forgotten; «nada» / «déjalo» drops it).
//
// 0.6.28: with the user's own server, what latiddo_text does not understand (and a greeting) goes
// to the AI (latiddo_textchat): action "ai", no text yet; its answer joins the history when it comes.
// With xiaozhi.me the answer says the AI needs the user's own server.
//
// 0.6.29: while a conversation with the AI is open and the AI wrote last, the AI takes the message
// («no», «leche», «¿y mañana?»), unless the chat waits for its own question or it is a complete order
// (latiddo_text::CompleteOrder: local and instant). «adiós», «nada más»... end the conversation;
// «borra la conversación», «empezar de cero» erase it.
namespace latiddo_chat {

constexpr int kHistory = 20;

struct Reply {
    std::string text;    // the answer
    std::string action;  // what was done or asked: "reminder", "timer", "focus_start", ...
    std::string need;    // "hora", "texto", "cual", or "" when no question waits
    uint32_t ai = 0;     // 0.6.28: sent to the AI (action "ai"): the turn of latiddo_textchat
};

struct Message {
    bool mine = false;   // written by the user (else: the robot's answer)
    std::string text;
    int64_t at = 0;      // UTC seconds
    bool sys = false;    // 0.6.29: a grey line («— Fin de la conversación (…) —»), from:"sys"
};

Reply Handle(const std::string& text);
std::vector<Message> History();

// 0.6.29 (latiddo_textchat, application task): the conversation with the AI ended: its grey line
// ("" for none), and the next message is local first again
void ConversationOver(const std::string& separator);
// «🗑 Borrar» / /borrar: the history and the chat's own questions, all gone
void Clear();

}  // namespace latiddo_chat

#endif  // LATIDDO_CHAT_H
