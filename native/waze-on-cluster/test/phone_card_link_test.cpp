// SPDX-License-Identifier: GPL-3.0-or-later
/* Host test of this fork's phone card link (phone_card_link.h) against a
 * stand-in of patchd's socket: nothing asked until a value is wanted; then
 * one connection holding the request line; patchd's lines read and dropped,
 * the request still held; another value closes the connection and asks
 * again on a new one; patchd closing it brings it back kRetryMs later;
 * none wanted closes it and asks no more; no socket is tried again, said
 * once. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdio>
#include <string>

#include "phone_card_link.h"

using namespace woc;

static int failures;

static void ok(const char *name, bool cond)
{
    std::printf("%-4s %s\n", cond ? "ok" : "FAIL", name);
    if (!cond) failures++;
}

static int listen_at(const std::string &path)
{
    unlink(path.c_str());
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof a.sun_path, "%s", path.c_str());
    if (s < 0 || bind(s, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 || listen(s, 4) != 0) {
        std::printf("FAIL cannot listen at %s: %s\n", path.c_str(), strerror(errno));
        return -1;
    }
    return s;
}

/* A connection waiting on s, or -1 within ms. */
static int accept_within(int s, int ms)
{
    pollfd p{ s, POLLIN, 0 };
    return poll(&p, 1, ms) == 1 ? accept(s, nullptr, nullptr) : -1;
}

/* What c sends until a newline (or "" at its end or within ms). */
static std::string line_from(int c, int ms)
{
    std::string got;
    char ch;
    for (;;) {
        pollfd p{ c, POLLIN, 0 };
        if (poll(&p, 1, ms) != 1 || read(c, &ch, 1) != 1)
            return got;
        got += ch;
        if (ch == '\n')
            return got;
    }
}

/* Whether c's other end is closed within ms. */
static bool closed_within(int c, int ms)
{
    pollfd p{ c, POLLIN, 0 };
    char ch;
    return poll(&p, 1, ms) == 1 && read(c, &ch, 1) == 0;
}

int main()
{
    const std::string path = "/tmp/woc-pc-test-" + std::to_string(getpid()) + ".sock";
    int srv = listen_at(path);
    if (srv < 0)
        return 1;
    PhoneCardLink link(path);
    int64_t now = 1000;

    link.tick(now);
    ok("nothing wanted: no connection", link.fd() < 0 && accept_within(srv, 100) < 0 && link.wake_in_ms(now) < 0);

    link.want("phone", now);
    link.tick(now);
    int c = accept_within(srv, 1000);
    ok("phone wanted: one connection, the request on it",
       c >= 0 && line_from(c, 1000) == "{\"cmd\":\"phone-card\",\"value\":\"phone\"}\n" && link.held() == "phone" && link.fd() >= 0);
    const char status[] = "{\"ev\":\"status\",\"phone_card\":\"phone\"}\n{\"ev\":\"log\",\"line\":\"x\"}\n";
    ok("patchd's lines read and dropped, the request held",
       write(c, status, sizeof status - 1) == (ssize_t)(sizeof status - 1) && (usleep(50000), link.on_readable(now), true) &&
           link.fd() >= 0 && link.held() == "phone");

    link.want("compact", now);
    ok("compact wanted: the old connection closed", closed_within(c, 1000) && link.fd() < 0);
    close(c);
    link.tick(now);
    c = accept_within(srv, 1000);
    ok("the new value asked on a new connection",
       c >= 0 && line_from(c, 1000) == "{\"cmd\":\"phone-card\",\"value\":\"compact\"}\n" && link.held() == "compact");

    close(c);
    usleep(50000);
    link.on_readable(now);
    ok("patchd closes it: dropped, a retry in kRetryMs", link.fd() < 0 && link.held().empty() &&
                                                            link.wake_in_ms(now) == PhoneCardLink::kRetryMs);
    link.tick(now + PhoneCardLink::kRetryMs - 1);
    ok("not before", link.fd() < 0);
    link.tick(now + PhoneCardLink::kRetryMs);
    c = accept_within(srv, 1000);
    ok("then asked again", c >= 0 && line_from(c, 1000) == "{\"cmd\":\"phone-card\",\"value\":\"compact\"}\n" && link.held() == "compact");

    link.want(nullptr, now);
    ok("none wanted: the connection closed, nothing more asked",
       closed_within(c, 1000) && link.fd() < 0 && link.wake_in_ms(now) < 0);
    close(c);
    link.tick(now + 60000);
    ok("not even later", accept_within(srv, 100) < 0);

    close(srv);
    unlink(path.c_str());
    link.want("phone", now);
    link.tick(now);
    ok("no socket: not connected, tried again in kRetryMs", link.fd() < 0 && link.held().empty() &&
                                                              link.wake_in_ms(now) == PhoneCardLink::kRetryMs);
    srv = listen_at(path);
    link.tick(now + PhoneCardLink::kRetryMs);
    c = accept_within(srv, 1000);
    ok("the socket back: asked", c >= 0 && line_from(c, 1000) == "{\"cmd\":\"phone-card\",\"value\":\"phone\"}\n");
    if (c >= 0)
        close(c);
    close(srv);
    unlink(path.c_str());

    PhoneCardLink none("");
    none.want("phone", now);
    none.tick(now);
    ok("no socket path: never connects", none.fd() < 0);

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
