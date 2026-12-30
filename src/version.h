/**
 * @file version.h
 * Version der Firmware. Vor jeder Veröffentlichung hier erhöhen. "0.2.0-dev.2" ist eine Entwicklungsversion nach 0.2.0.
 */
#pragma once

#define APP_VERSION "0.2.0-dev.2"

/// Aus den Releases dieses GitHub-Repositorys kommen die Updates. Abweichend: -DUPDATE_REPOSITORY=\"besitzer/name\"
#ifndef UPDATE_REPOSITORY
#define UPDATE_REPOSITORY "beabel/EMS-RCxx"
#endif
