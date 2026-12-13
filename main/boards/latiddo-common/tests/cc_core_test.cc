// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Copyright (c) 2026 Latiddo (hola@latiddo.com)
// Pruebas en el PC de latiddo_cc_core.h (copia de LatiddoPulse/cc_core.h) (estado de Claude Code y versión del puente).
//   (latiddo-common/tests) g++ -std=c++20 -I.. cc_core_test.cc -o cc_core_test && ./cc_core_test
// (o "python -m ziglang c++ ..." si no hay g++). Sale con 0 si todo pasa.
#include <cstdio>
#include "latiddo_cc_core.h"

static int fails = 0, checks = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

int main() {
  CcCore c;
  ccReset(c);
  uint32_t t = 1000;
  CHECK(ccGlobal(c, t) == CC_NONE);
  CHECK(ccCount(c, t) == 0);

  // Una sesión: working -> needs_you -> working -> done
  CHECK(ccApply(c, 0xA1, CI_WORKING, 100, t));
  CHECK(ccGlobal(c, t) == CC_WORKING);
  CHECK(ccApply(c, 0xA1, CI_NEEDS, 200, t += 1000));
  CHECK(ccGlobal(c, t) == CC_NEEDS);
  CHECK(c.needs_seq == 1);
  CHECK(ccApply(c, 0xA1, CI_NEEDS, 210, t += 10));        // PermissionRequest + Notification: un solo aviso
  CHECK(c.needs_seq == 1);
  CHECK(ccApply(c, 0xA1, CI_WORKING, 300, t += 1000));
  CHECK(ccGlobal(c, t) == CC_WORKING);
  CHECK(ccApply(c, 0xA1, CI_DONE, 400, t += 1000));
  CHECK(ccGlobal(c, t) == CC_DONE);
  CHECK(c.done_seq == 1);
  CHECK(ccApply(c, 0xA1, CI_IDLE, 500, t += 60000));     // idle_prompt: sigue done, sin otra pantalla Done
  CHECK(ccGlobal(c, t) == CC_DONE);
  CHECK(c.done_seq == 1);

  // Desordenados (hooks asíncronos): un working más antiguo que el done se ignora
  CHECK(!ccApply(c, 0xA1, CI_WORKING, 450, t += 5));
  CHECK(ccGlobal(c, t) == CC_DONE);

  // done reciente: pasa a nada a los 5 min
  CHECK(ccGlobal(c, t + CC_RECENT_MS) == CC_NONE);

  // Varias sesiones: needs_you gana a working, working gana a done
  ccReset(c); t = 5000;
  ccApply(c, 1, CI_WORKING, 1, t);
  ccApply(c, 2, CI_DONE, 1, t);
  CHECK(ccGlobal(c, t) == CC_WORKING);
  ccApply(c, 3, CI_NEEDS, 1, t);
  CHECK(ccGlobal(c, t) == CC_NEEDS);
  CHECK(ccCount(c, t) == 3);
  ccApply(c, 3, CI_END, 2, t += 100);                     // SessionEnd: se quita
  CHECK(ccCount(c, t) == 2);
  CHECK(ccGlobal(c, t) == CC_WORKING);
  ccApply(c, 1, CI_ERROR, 2, t += 100);                    // StopFailure
  CHECK(ccGlobal(c, t) == CC_ERROR);
  ccApply(c, 2, CI_DONE, 3, t += 100);
  CHECK(ccGlobal(c, t) == CC_DONE);                        // el último done/error manda

  // Caducidad: working sin noticias 10 min = parado; 30 min = la sesión desaparece
  ccReset(c); t = 1;
  ccApply(c, 7, CI_WORKING, 1, t);
  CHECK(ccGlobal(c, t + CC_WORK_STALE_MS - 1) == CC_WORKING);
  CHECK(ccGlobal(c, t + CC_WORK_STALE_MS) == CC_NONE);
  CHECK(ccCount(c, t + CC_WORK_STALE_MS) == 1);
  CHECK(ccCount(c, t + CC_EXPIRE_MS) == 0);
  ccApply(c, 8, CI_NEEDS, 1, t);
  CHECK(ccGlobal(c, t + CC_EXPIRE_MS - 1) == CC_NEEDS);   // needs_you no caduca a los 10 min
  CHECK(ccGlobal(c, t + CC_EXPIRE_MS) == CC_NONE);
  // Tras caducar, la misma sesión vuelve a avisar
  uint32_t seq = c.needs_seq;
  ccApply(c, 8, CI_NEEDS, 2, t + CC_EXPIRE_MS + 5);
  CHECK(c.needs_seq == seq + 1);

  // Desbordamiento de millis()
  ccReset(c); t = 0xFFFFFF00UL;
  ccApply(c, 9, CI_WORKING, 1, t);
  CHECK(ccGlobal(c, t + 0x200) == CC_WORKING);
  CHECK(ccCount(c, t + 0x200) == 1);

  // Más de 8 sesiones: entra la nueva y sale la de noticias más antiguas
  ccReset(c); t = 100;
  for (uint32_t k = 1; k <= 8; k++) ccApply(c, k, CI_WORKING, 1, t + k);
  ccApply(c, 99, CI_NEEDS, 1, t + 50);
  CHECK(ccCount(c, t + 50) == 8);
  CHECK(ccFind(c, 1) < 0);
  CHECK(ccFind(c, 99) >= 0);

  // Entradas no válidas
  uint32_t sid;
  CHECK(ccParseSid("a1b2c3d4", sid) && sid == 0xa1b2c3d4UL);
  CHECK(!ccParseSid("", sid));
  CHECK(!ccParseSid("123456789", sid));
  CHECK(!ccParseSid("xyz", sid));
  CHECK(!ccParseSid("0", sid));
  CHECK(ccParseState("needs_you") == CI_NEEDS);
  CHECK(ccParseState("weird") == CI_BAD);
  CHECK(ccParseState(nullptr) == CI_BAD);
  CHECK(!ccApply(c, 5, CI_BAD, 1, t));

  // Versión del puente
  CHECK(!ccBridgeOutdated("1.1.0", "1.1.0"));              // igual
  CHECK(ccBridgeOutdated("1.0.9", "1.1.0"));               // menor
  CHECK(ccBridgeOutdated("1.1.0", "1.10.0"));              // numérico, no de texto
  CHECK(!ccBridgeOutdated("1.2.0", "1.1.0"));              // mayor (puente de desarrollo)
  CHECK(!ccBridgeOutdated("", "1.1.0"));                   // sin versión: desconocida, no "desactualizado"
  CHECK(!ccBridgeOutdated("1.1.0", ""));                   // latest.json sin el campo
  CHECK(!ccBridgeOutdated("1.1", "1.2.0"));
  CHECK(!ccBridgeOutdated("1.1.0-beta", "1.2.0"));
  CHECK(!ccBridgeOutdated("1.1.0", "1..0"));
  int v[3];
  CHECK(ccVerParse("10.20.30", v) && v[0] == 10 && v[1] == 20 && v[2] == 30);
  CHECK(!ccVerParse("1.2.3.4", v));
  CHECK(!ccVerParse("12345.0.0", v));

  std::printf("%d/%d checks passed\n", checks - fails, checks);
  return fails ? 1 : 0;
}
