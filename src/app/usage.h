// usage.h - anonymous "how many people use NovaFile" count.
// Sends a random ID and the app version, at most once a day.  Never a
// name, a file, a folder or anything about the PC.  Stands alone: no other
// module depends on it and it never touches the UI.
#ifndef NOVA_USAGE_H
#define NOVA_USAGE_H

#include <stdbool.h>

// Starts the background thread (once).  *enabled is the Settings switch;
// it is read before every send, so turning it off takes effect at once.
void usage_start(const volatile bool* enabled);

#endif // NOVA_USAGE_H
