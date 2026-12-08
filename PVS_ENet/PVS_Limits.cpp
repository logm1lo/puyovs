#include "PVS_Limits.h"

#include <enet/enet.h>

namespace pvs {

namespace {
void ENET_CALLBACK noMemory()
{
	// Do nothing: the caller gets NULL and handles it. The default handler calls abort().
}
}

bool initializeEnet()
{
	ENetCallbacks callbacks {};
	callbacks.no_memory = noMemory;
	return enet_initialize_with_callbacks(ENET_VERSION, &callbacks) == 0;
}

void applyHostLimits(_ENetHost* host)
{
	if (!host)
		return;
	host->maximumPacketSize = kMaxPacketSize;
	host->maximumWaitingData = kMaxWaitingData;
}

}
