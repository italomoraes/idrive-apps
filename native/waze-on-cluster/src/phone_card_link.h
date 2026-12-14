// SPDX-License-Identifier: GPL-3.0-or-later
/* This fork's phone turn card: while the turn card setting is one of the
 * phone's (turn_card_setting.h), a connection to patchd's socket holding
 * {"cmd":"phone-card","value":"phone"|"compact"}. patchd keeps a request
 * while the connection that made it stays (patch/phone_card.js), and the
 * patch's library gives the phone its own card from the next CarPlay
 * session on. So the request goes when the setting changes (the
 * connection is closed) or the service stops, and is made again whenever
 * a connection is made: one that cannot be made, or that patchd closes, is
 * tried again kRetryMs later. patchd's lines on it (its status and log) are
 * read and dropped. */
#ifndef WOC_PHONE_CARD_LINK_H
#define WOC_PHONE_CARD_LINK_H

#include <cstdint>
#include <string>

namespace woc {

class PhoneCardLink {
public:
    static const int64_t kRetryMs = 5000;

    /* path: patchd's socket; "" never connects. */
    explicit PhoneCardLink(std::string path);
    ~PhoneCardLink();
    PhoneCardLink(const PhoneCardLink &) = delete;
    PhoneCardLink &operator=(const PhoneCardLink &) = delete;

    /* The value to hold ("phone", "compact"), or nullptr for none: a
     * change closes the connection, and the next tick() makes the new one. */
    void want(const char *value, int64_t now_ms);
    /* Connects when a value is wanted and none is held, or retries when due. */
    void tick(int64_t now_ms);
    /* The connection, to poll for input and hangup; -1 without one. */
    int fd() const { return fd_; }
    /* Its input read and dropped; at its end or an error, closed, to be tried again. */
    void on_readable(int64_t now_ms);
    /* ms until a retry is due, or -1. */
    int64_t wake_in_ms(int64_t now_ms) const;
    /* The value held on a connection now, or "". */
    const std::string &held() const { return held_; }

private:
    void drop(int64_t now_ms, const char *why);

    std::string path_, want_, held_;
    int fd_ = -1;
    int64_t retry_at_ = -1;
    bool warned_ = false;
};

}  // namespace woc

#endif
