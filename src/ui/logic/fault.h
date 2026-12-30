/**
 * @file fault.h
 * Erklärt Störungscodes. EMS-ESP meldet nur Kürzel wie "A01(816)", die ohne Anleitung niemandem helfen.
 */
#pragma once

namespace ui {

/// Zusatzcode aus "A01(816)" oder "6A 227", 0 = keiner
unsigned faultNumber(const char * fault);

/// Bedeutung und was zu tun ist, in der Sprache des Displays. Unbekannte Codes liefern einen allgemeinen Hinweis.
const char * faultHelp(const char * fault);

} // namespace ui
