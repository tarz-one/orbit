#pragma once
#include <stdint.h>
#include <math.h>

enum class AlertKind : uint8_t { None, Approval, Input, Complete };
enum class AlertSource : uint8_t { Codex, Claude };
struct DisplayAlert {
  uint32_t id = 0;
  AlertKind kind = AlertKind::None;
  AlertSource source = AlertSource::Codex;
};
struct AlertLight { uint16_t wash; uint8_t label; };

inline uint32_t alertDuration(AlertKind kind) {
  return kind == AlertKind::Complete ? 3800u : 8200u;
}
inline AlertLight alertLight(AlertKind kind, uint32_t elapsed) {
  const uint32_t duration = alertDuration(kind);
  if (kind == AlertKind::None || elapsed >= duration) return {0, 0};
  float fade = fminf(1.f, fminf(elapsed / 900.f, (duration - elapsed) / 1150.f));
  fade = fade * fade * (3.f - 2.f * fade);
  const float breath = .5f - .5f*cosf(elapsed*(6.2831853f/3200.f));
  return {uint16_t(lroundf(fade*(2230.f+920.f*breath))), uint8_t(lroundf(fade*255.f))};
}
