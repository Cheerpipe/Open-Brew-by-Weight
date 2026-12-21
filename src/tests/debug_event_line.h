#pragma once

#include "../OpenBrewByWeightDomain.h"

#include <string>

// A coded event as the Web UI log shows it, for the harnesses that stub the
// application logger.
inline std::string debugEventLine(openbrewbyweight::DebugCode code, int32_t argument1,
                                  int32_t argument2, const char *detail = nullptr) {
  openbrewbyweight::DebugEvent event;
  event.code = code;
  event.argument1 = argument1;
  event.argument2 = argument2;
  if (detail != nullptr) openbrewbyweight::copyCString(event.text, sizeof(event.text), detail);
  char line[openbrewbyweight::DEBUG_EVENT_TEXT_CAPACITY];
  openbrewbyweight::formatDebugEventMessage(event, line, sizeof(line), "test");
  return line;
}
