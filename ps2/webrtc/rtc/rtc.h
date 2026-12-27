/* OpenSpades PS2 port. GPL-3.0-or-later, see ../../../LICENSE.
 *
 * The part of libdatachannel's C interface that ngnet and Atyha use, so that both compile as
 * they are. libdatachannel itself is far too large for this console, and brings OpenSSL. What
 * is behind this instead is in the folder above.
 *
 * As there, callbacks come from a thread of its own, and none comes once the function that
 * deletes something has returned.
 */
#ifndef RTC_C_API
#define RTC_C_API

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RTC_API

typedef enum {
	RTC_NEW = 0,
	RTC_CONNECTING = 1,
	RTC_CONNECTED = 2,
	RTC_DISCONNECTED = 3,
	RTC_FAILED = 4,
	RTC_CLOSED = 5
} rtcState;

typedef enum {
	RTC_LOG_NONE = 0,
	RTC_LOG_FATAL = 1,
	RTC_LOG_ERROR = 2,
	RTC_LOG_WARNING = 3,
	RTC_LOG_INFO = 4,
	RTC_LOG_DEBUG = 5,
	RTC_LOG_VERBOSE = 6
} rtcLogLevel;

#define RTC_ERR_SUCCESS 0
#define RTC_ERR_INVALID -1
#define RTC_ERR_FAILURE -2
#define RTC_ERR_NOT_AVAIL -3
#define RTC_ERR_TOO_SMALL -4

typedef void (*rtcLogCallbackFunc)(rtcLogLevel level, const char *message);
typedef void (*rtcStateChangeCallbackFunc)(int pc, rtcState state, void *ptr);
typedef void (*rtcOpenCallbackFunc)(int id, void *ptr);
typedef void (*rtcClosedCallbackFunc)(int id, void *ptr);
typedef void (*rtcErrorCallbackFunc)(int id, const char *error, void *ptr);
/* a `size` below 0 means a text that ends with a zero */
typedef void (*rtcMessageCallbackFunc)(int id, const char *message, int size, void *ptr);

void rtcInitLogger(rtcLogLevel level, rtcLogCallbackFunc cb);
void rtcSetUserPointer(int id, void *ptr);

typedef struct {
	const char **iceServers;
	int iceServersCount;
	const char *bindAddress; /* NULL for the console's own */
} rtcConfiguration;

int rtcCreatePeerConnection(const rtcConfiguration *config);
int rtcClosePeerConnection(int pc);
int rtcDeletePeerConnection(int pc);
int rtcSetStateChangeCallback(int pc, rtcStateChangeCallbackFunc cb);
/* only answers: whoever creates the connection here also makes the offer */
int rtcSetRemoteDescription(int pc, const char *sdp, const char *type);
/* the offer, once every way to get here is known. `RTC_ERR_NOT_AVAIL` until then. */
int rtcGetLocalDescription(int pc, char *buffer, int size);

typedef struct {
	bool unordered;
	bool unreliable;
	unsigned int maxPacketLifeTime; /* not supported, must be 0 */
	unsigned int maxRetransmits;
} rtcReliability;

typedef struct {
	rtcReliability reliability;
	const char *protocol;
	bool negotiated; /* not supported */
	bool manualStream; /* not supported */
	uint16_t stream;
} rtcDataChannelInit;

/* channels have to be created before the offer is read, and go with their connection */
int rtcCreateDataChannel(int pc, const char *label);
int rtcCreateDataChannelEx(int pc, const char *label, const rtcDataChannelInit *init);

typedef struct {
	bool disableTlsVerification;
	const char *proxyServer; /* not supported */
	const char **protocols; /* not supported */
	int protocolsCount;
	int connectionTimeoutMs; /* 0 for the default */
	int pingIntervalMs; /* not supported */
	int maxOutstandingPings; /* not supported */
	int maxMessageSize; /* 0 for the default */
} rtcWsConfiguration;

/* only `wss://` */
int rtcCreateWebSocketEx(const char *url, const rtcWsConfiguration *config);
int rtcDeleteWebSocket(int ws);

/* for data channels and web sockets */
int rtcSetOpenCallback(int id, rtcOpenCallbackFunc cb);
int rtcSetClosedCallback(int id, rtcClosedCallbackFunc cb);
int rtcSetErrorCallback(int id, rtcErrorCallbackFunc cb);
int rtcSetMessageCallback(int id, rtcMessageCallbackFunc cb);
int rtcSendMessage(int id, const char *data, int size);
bool rtcIsOpen(int id);
int rtcGetBufferedAmount(int id);

#ifdef __cplusplus
}
#endif

#endif
