/* rc6_hb: heartbeat responder (normal priority). Echoes the 8 bytes sent by the host and appends the guest CLOCK_MONOTONIC (8 bytes). Used to measure whole-system stalls. */
#include "rc6.h"
int main(void) {
    int s = socket(AF_INET, SOCK_DGRAM, 0); struct sockaddr_in a; memset(&a, 0, sizeof(a)); a.sin_family = AF_INET; a.sin_port = htons(PORT_HB); a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (struct sockaddr *)&a, sizeof(a)) < 0) { perror("bind hb"); return 1; }
    for (;;) { uint8_t b[64]; struct sockaddr_in f; socklen_t fl = sizeof(f); ssize_t r = recvfrom(s, b, 8, 0, (struct sockaddr *)&f, &fl); if (r < 8) continue;
        int64_t t = now_ns(); memcpy(b + 8, &t, 8); sendto(s, b, 16, 0, (struct sockaddr *)&f, fl); }
}
