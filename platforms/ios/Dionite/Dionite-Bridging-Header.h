//
//  Dionite-Bridging-Header.h
//
//  Exposes the pure-C game surface (Snapshot.h + DioniteAPI.h) to Swift.
//  Both headers are valid C99 so they import cleanly through Objective-C.
//
#ifndef DIONITE_BRIDGING_HEADER_H
#define DIONITE_BRIDGING_HEADER_H

#include "DioniteAPI.h"

void dionite_install_crash_handler(int fd);

#endif /* DIONITE_BRIDGING_HEADER_H */
