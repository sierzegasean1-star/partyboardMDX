#ifndef TICKET_H
#define TICKET_H

#include "genie_model.h"

// Prints a picture into the oval of a mode's ticket instead of what is there, on the ticket's paper and as worn as the others.
// The result is scale times as large as the ticket.
void ticket_print(GeniePicture &ticket, const GeniePicture &picture, int scale);

#endif
