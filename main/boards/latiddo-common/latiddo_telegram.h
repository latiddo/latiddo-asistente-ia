#ifndef LATIDDO_TELEGRAM_H
#define LATIDDO_TELEGRAM_H

#include <string>

// Telegram (0.6.23, phase 1): latiddo_telegram_rules decides what is sent and read and every text of the
// bot; this keeps the settings and talks to Telegram.
// - Settings in lnvs (latiddo_lnvs), namespace "telegram": "token", "ids" (text: «123, -456») and
//   "remind" (u8, the reminders' notices, «Avisos» in the portal). Set only from the portal (Ajustes → Conexiones →
//   Telegram). Saving needs no restart: the task takes the new settings after its current wait.
// - One task (created when there is a token, kept until a restart) asks Telegram for messages with
//   getUpdates (long polling, rules::kPollSeconds) over one HTTPS connection kept open (keep-alive), and
//   answers on the same connection: one socket. Nothing about the AI: no voice tool (the 32 tools of
//   xiaozhi.me are not touched), no reconnection when saving.
// - Answers only allowed private chats (rules::Allowed); anyone else gets nothing, except during
//   «Averiguar mi ID» (StartLearn: rules::kLearnSeconds), when they get their ID and the portal shows it.
// - The list: latiddo_shopping (Snapshot and Portal, the portal's own code). The reminders: read in the
//   application task (latiddo_reminders is not thread-safe).
// - The token is never logged nor shown whole (the portal gets Mask()); the messages' words are never
//   logged either. The network library's info lines (they would repeat every 25 s) are set to warnings.
// - Without Wi-Fi, during an update by Wi-Fi or with little memory: it waits; failures are retried with a
//   growing pause (up to a minute). Telegram keeps the messages 24 h: they are answered later, with
//   «(llegó con retraso)».
// - Phase 2 (0.6.25), the reminders: when one rings (latiddo_reminders::SetListener) a notice goes to every
//   allowed private chat with [✓ Hecho] [⏰ 10 min] (the «Recordatorios» box of «Avisos»), on the same
//   connection, before the next getUpdates (up to kPollSeconds late). ✓ closes only that reminder on Latiddo
//   (Dismiss); seen, snoozed or deleted, every notice of it is edited. Without network up to
//   rules::Outbox::kMaxNotices wait (lost on a restart). 🔔 lists them with [🗑] and [➕ Nuevo] (text, then
//   when: buttons or «18:30» / «24/12 18:30»). Still no voice tool.
namespace latiddo_telegram {

void Init();  // once, from the board's InitializeTools(): the settings, and the task if there is a token

// The portal (GET /api/telegram): rules::PortalJson, never the token
std::string SettingsJson();
// {"action":"save",("token"),("ids"),("reminders")} | {"action":"forget"}: false and a Spanish reason when
// nothing was saved
bool Save(const std::string& action, const std::string& token, bool has_token, const std::string& ids, bool has_ids,
          bool reminders, bool has_reminders, std::string* message);
// «Probar»: getMe in its own task, returns at once; the result in SettingsJson()'s "test"
bool StartTest(std::string* message);
// «Averiguar mi ID»: for rules::kLearnSeconds, who writes to the bot is shown in SettingsJson()'s "learn"
bool StartLearn(std::string* message);
// «Enviar aviso de prueba» (0.6.25, D11): a test notice queued for every allowed private chat (also with the
// «Recordatorios» box off: it only tests the way)
bool SendTestNotice(std::string* message);

// The last failure since the start: {"up_s","kind","code"} or null. In GET /api/debug/events.
std::string LastErrorJson();

}  // namespace latiddo_telegram

#endif  // LATIDDO_TELEGRAM_H
