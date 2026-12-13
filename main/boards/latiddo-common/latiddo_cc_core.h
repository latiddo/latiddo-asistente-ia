// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Copyright (c) 2026 Latiddo (hola@latiddo.com)
// ============================================================
// Estado de Claude Code (hooks oficiales -> POST /claude-state): sesiones y estado global.
// C++ puro, sin Arduino: el tiempo llega como parámetro (millis() en el aparato), así que
// también se compila y se prueba en el PC (tools/test_cc_core.cpp).
//  - Hasta CC_MAX_SESS sesiones (id de 32 bits: el hash corto que manda el puente).
//  - Una sesión sin noticias en 30 min caduca; "working" sin noticias en 10 min cuenta como
//    parada (no trabaja).
//  - Global: needs_you si alguna lo necesita; si no, working si alguna trabaja; si no, el
//    último done/error durante CC_RECENT_MS; si no, nada.
//  - Los hooks del puente son asíncronos y pueden llegar desordenados: cada evento trae la
//    hora del PC en ms (ts) y, en una misma sesión, uno más antiguo que el último se ignora.
// ============================================================
// latiddo-common: a copy of LatiddoPulse/cc_core.h of the latiddo-pulse repository (the same
// logic as the Pulse, so both devices react to the same Claude Code events in the same way).
// Its tests: tests/cc_core_test.cc (the Pulse's tools/test_cc_core.cpp).
#pragma once
#include <stdint.h>
#include <string.h>

enum CcState : uint8_t { CC_NONE = 0, CC_WORKING, CC_NEEDS, CC_DONE, CC_ERROR };
enum CcInput : uint8_t { CI_WORKING, CI_NEEDS, CI_DONE, CI_ERROR, CI_END, CI_IDLE, CI_BAD };

static const int      CC_MAX_SESS      = 8;
static const uint32_t CC_EXPIRE_MS     = 30UL * 60UL * 1000UL;
static const uint32_t CC_WORK_STALE_MS = 10UL * 60UL * 1000UL;
static const uint32_t CC_RECENT_MS     = 5UL * 60UL * 1000UL;   // "done"/"error" en el indicador

struct CcSession {
  bool     used;
  uint32_t sid;
  CcState  st;
  uint32_t seen;     // ms (reloj del aparato) del último evento aplicado
  uint64_t ts;       // hora del PC (ms) del último evento aplicado; 0 = desconocida
};

struct CcCore {
  CcSession s[CC_MAX_SESS];
  bool      has_final;     // hubo algún done/error
  CcState   final_st;      // el último done/error
  uint32_t  final_ms;
  bool      has_event;     // llegó algún evento válido
  uint32_t  last_ms;       // ms del último evento válido
  uint32_t  needs_seq;     // +1 cada vez que una sesión PASA a needs_you (aviso a pantalla completa)
  uint32_t  done_seq;      // +1 cada vez que una sesión PASA a done por "done" (pantalla Done)
};

inline void ccReset(CcCore& c) { memset(&c, 0, sizeof(c)); }

inline CcInput ccParseState(const char* s) {
  if (!s) return CI_BAD;
  if (!strcmp(s, "working"))   return CI_WORKING;
  if (!strcmp(s, "needs_you")) return CI_NEEDS;
  if (!strcmp(s, "done"))      return CI_DONE;
  if (!strcmp(s, "error"))     return CI_ERROR;
  if (!strcmp(s, "end"))       return CI_END;
  if (!strcmp(s, "idle"))      return CI_IDLE;
  return CI_BAD;
}

// "a1b2c3d4" (1..8 dígitos hex) -> id; false si no es válido o es 0
inline bool ccParseSid(const char* s, uint32_t& out) {
  if (!s || !*s || strlen(s) > 8) return false;
  uint32_t v = 0;
  for (const char* p = s; *p; p++) {
    char ch = *p;
    int d = (ch >= '0' && ch <= '9') ? ch - '0' : (ch >= 'a' && ch <= 'f') ? ch - 'a' + 10 :
            (ch >= 'A' && ch <= 'F') ? ch - 'A' + 10 : -1;
    if (d < 0) return false;
    v = (v << 4) | (uint32_t)d;
  }
  if (v == 0) return false;
  out = v;
  return true;
}

// Estado efectivo de una sesión ahora (caducada o working parado -> CC_NONE)
inline CcState ccSessEff(const CcSession& x, uint32_t now) {
  if (!x.used) return CC_NONE;
  uint32_t age = now - x.seen;
  if (age >= CC_EXPIRE_MS) return CC_NONE;
  if (x.st == CC_WORKING && age >= CC_WORK_STALE_MS) return CC_NONE;
  return x.st;
}

// Quita las sesiones caducadas
inline void ccExpire(CcCore& c, uint32_t now) {
  for (int i = 0; i < CC_MAX_SESS; i++)
    if (c.s[i].used && now - c.s[i].seen >= CC_EXPIRE_MS) c.s[i].used = false;
}

inline int ccFind(const CcCore& c, uint32_t sid) {
  for (int i = 0; i < CC_MAX_SESS; i++) if (c.s[i].used && c.s[i].sid == sid) return i;
  return -1;
}

// Hueco para una sesión nueva: uno libre o, si están las 8, la de noticias más antiguas
inline int ccSlot(CcCore& c, uint32_t now) {
  int oldest = 0;
  for (int i = 0; i < CC_MAX_SESS; i++) {
    if (!c.s[i].used) return i;
    if (now - c.s[i].seen > now - c.s[oldest].seen) oldest = i;
  }
  return oldest;
}

// Aplica un evento. Devuelve true si se aplicó, false si se ignoró (más antiguo que el último
// de esa sesión, o entrada no válida).
inline bool ccApply(CcCore& c, uint32_t sid, CcInput in, uint64_t ts, uint32_t now) {
  if (in == CI_BAD || sid == 0) return false;
  ccExpire(c, now);
  int i = ccFind(c, sid);
  if (i >= 0 && ts && c.s[i].ts && ts < c.s[i].ts) return false;   // llegó tarde: ya hay uno más nuevo
  c.has_event = true;
  c.last_ms = now;
  if (in == CI_END) {
    if (i >= 0) c.s[i].used = false;
    return true;
  }
  CcState before = CC_NONE;
  if (i < 0) {
    i = ccSlot(c, now);
    c.s[i].used = true;
    c.s[i].sid  = sid;
  } else {
    before = ccSessEff(c.s[i], now);
  }
  CcSession& x = c.s[i];
  x.seen = now;
  if (ts) x.ts = ts;
  switch (in) {
    case CI_WORKING: x.st = CC_WORKING; break;
    case CI_NEEDS:
      x.st = CC_NEEDS;
      if (before != CC_NEEDS) c.needs_seq++;
      break;
    case CI_DONE:
      x.st = CC_DONE;
      if (before != CC_DONE) c.done_seq++;
      c.has_final = true; c.final_st = CC_DONE; c.final_ms = now;
      break;
    case CI_ERROR:
      x.st = CC_ERROR;
      c.has_final = true; c.final_st = CC_ERROR; c.final_ms = now;
      break;
    case CI_IDLE:
      // Esperando al usuario tras terminar: no es una alarma. Sigue (o pasa a) done, sin la
      // pantalla Done; si era una sesión que no se conocía, no cuenta como "done reciente".
      if (before != CC_NONE && before != CC_DONE) {
        c.has_final = true; c.final_st = CC_DONE; c.final_ms = now;
      }
      x.st = CC_DONE;
      break;
    default: break;
  }
  return true;
}

inline CcState ccGlobal(const CcCore& c, uint32_t now) {
  bool work = false;
  for (int i = 0; i < CC_MAX_SESS; i++) {
    CcState e = ccSessEff(c.s[i], now);
    if (e == CC_NEEDS) return CC_NEEDS;
    if (e == CC_WORKING) work = true;
  }
  if (work) return CC_WORKING;
  if (c.has_final && now - c.final_ms < CC_RECENT_MS) return c.final_st;
  return CC_NONE;
}

// Sesiones vivas (sin caducar)
inline int ccCount(const CcCore& c, uint32_t now) {
  int n = 0;
  for (int i = 0; i < CC_MAX_SESS; i++)
    if (c.s[i].used && now - c.s[i].seen < CC_EXPIRE_MS) n++;
  return n;
}

inline const char* ccStateName(CcState s) {
  switch (s) {
    case CC_WORKING: return "working";
    case CC_NEEDS:   return "needs_you";
    case CC_DONE:    return "done";
    case CC_ERROR:   return "error";
    default:         return "none";
  }
}

// MAJOR.MINOR.PATCH de una versión del puente; false si no lo es (o es demasiado larga)
inline bool ccVerParse(const char* s, int v[3]) {
  if (!s || !*s || strlen(s) > 15) return false;
  int part = 0, n = 0;
  v[0] = v[1] = v[2] = 0;
  for (const char* p = s; ; p++) {
    if (*p >= '0' && *p <= '9') {
      if (++n > 4) return false;
      v[part] = v[part] * 10 + (*p - '0');
    } else if ((*p == '.' || *p == '\0') && n > 0) {
      if (*p == '\0') return part == 2;
      if (++part > 2) return false;
      n = 0;
    } else {
      return false;
    }
  }
}

// El puente está desactualizado: las dos versiones son válidas y latest > have
inline bool ccBridgeOutdated(const char* have, const char* latest) {
  int a[3], b[3];
  if (!ccVerParse(have, a) || !ccVerParse(latest, b)) return false;
  for (int i = 0; i < 3; i++) if (a[i] != b[i]) return b[i] > a[i];
  return false;
}
