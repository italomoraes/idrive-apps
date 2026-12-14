// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone_card_link.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <utility>

#include "log.h"

namespace woc {

PhoneCardLink::PhoneCardLink(std::string path) : path_(std::move(path)) {}

PhoneCardLink::~PhoneCardLink()
{
    if (fd_ >= 0)
        close(fd_);
}

void PhoneCardLink::drop(int64_t now_ms, const char *why)
{
    if (fd_ >= 0) {
        close(fd_);
        fd_ = -1;
    }
    if (!held_.empty())
        log_info("phone card: %s (%s) no longer held: %s", held_.c_str(), path_.c_str(), why);
    held_.clear();
    retry_at_ = want_.empty() ? -1 : now_ms + kRetryMs;
}

void PhoneCardLink::want(const char *value, int64_t now_ms)
{
    const std::string v = value ? value : "";
    if (v == want_)
        return;
    want_ = v;
    drop(now_ms, v.empty() ? "the turn card is no longer the phone's" : "the phone's card changed");
    retry_at_ = want_.empty() ? -1 : now_ms;
}

void PhoneCardLink::tick(int64_t now_ms)
{
    if (want_.empty() || fd_ >= 0 || path_.empty() || retry_at_ < 0 || now_ms < retry_at_)
        return;
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    if (path_.size() >= sizeof a.sun_path) {
        if (!warned_)
            log_warn("phone card: %s is too long a socket path; the phone's card is not asked for", path_.c_str());
        warned_ = true;
        retry_at_ = -1;
        return;
    }
    memcpy(a.sun_path, path_.c_str(), path_.size() + 1);
    const int s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s < 0) {
        retry_at_ = now_ms + kRetryMs;
        return;
    }
    /* Non-blocking from the start: a connect that would wait (patchd's
     * backlog full) fails and is tried again, so the loop never waits. */
    fcntl(s, F_SETFD, FD_CLOEXEC);
    fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
    const std::string line = "{\"cmd\":\"phone-card\",\"value\":\"" + want_ + "\"}\n";
    if (connect(s, reinterpret_cast<const sockaddr *>(&a), sizeof a) != 0 ||
        write(s, line.data(), line.size()) != (ssize_t)line.size()) {
        if (!warned_)
            log_warn("phone card: cannot ask %s for %s: %s; trying again every %lld s", path_.c_str(), want_.c_str(),
                     strerror(errno), (long long)(kRetryMs / 1000));
        warned_ = true;
        close(s);
        retry_at_ = now_ms + kRetryMs;
        return;
    }
    fd_ = s;
    held_ = want_;
    warned_ = false;
    retry_at_ = -1;
    log_info("phone card: %s asked of %s, from the next CarPlay session", held_.c_str(), path_.c_str());
}

void PhoneCardLink::on_readable(int64_t now_ms)
{
    char buf[4096];
    for (;;) {
        const ssize_t n = read(fd_, buf, sizeof buf);
        if (n > 0)
            continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            return;
        if (n < 0 && errno == EINTR)
            continue;
        drop(now_ms, n == 0 ? "patchd closed the connection" : strerror(errno));
        return;
    }
}

int64_t PhoneCardLink::wake_in_ms(int64_t now_ms) const
{
    if (retry_at_ < 0 || fd_ >= 0)
        return -1;
    return retry_at_ > now_ms ? retry_at_ - now_ms : 0;
}

}  // namespace woc
