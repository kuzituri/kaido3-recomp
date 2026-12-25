#include "game/day_internal.h"

namespace game::day_impl {

size_t current_car(const Sys& s) {
    const int32_t n = s.s32(0x387C);
    if (n == -1) return 0x3880;
    List cars(const_cast<Sys&>(s), 0xD74, 0, 0xE40 - 0xD74, 0xE44 - 0xD74);
    return 0xE48 + static_cast<size_t>(cars.data(n)) * 0xD8u;
}

static List mail_list(Sys& s, size_t box) {
    return List(s, box, 0x1FC, 0x200, 0x204);
}

// FUN_0033F840
int64_t mail_find(Sys& s, size_t box, uint32_t msg) {
    List m = mail_list(s, box);
    const uint16_t n = s.u16(box + 0x204);
    for (int pos = 0; pos < n; ++pos) {
        const size_t o = box + 0x208 + static_cast<size_t>(m.data(pos)) * 0x3Cu;
        if (s.u32(o + 8) == msg) return static_cast<int64_t>(o);
    }
    return -1;
}

// FUN_0022D7C0: clear bit 3 of byte +2 of the mail in both boxes
void mail_close(Sys& s, uint32_t msg) {
    for (size_t box : {kInbox, kInbox2}) {
        const int64_t o = mail_find(s, box, msg);
        if (o >= 0) {
            const size_t at = static_cast<size_t>(o) + 2u;
            s.w8(at, s.u8(at) & 0xF7u);
        }
    }
}

// FUN_0033F910: insert at the top; a full box drops its last read mail (byte 0 != 0), else its last
void mail_add(Sys& s, size_t box, const MailBuf& mail) {
    List m = mail_list(s, box);
    const int n = s.u16(box + 0x204);
    if (n >= 0x78) {
        bool removed = false;
        for (int pos = n - 1; pos >= 0; --pos) {
            if (s.u8(box + 0x208 + static_cast<size_t>(m.data(pos)) * 0x3Cu) != 0) {
                m.remove(pos);
                removed = true;
                break;
            }
        }
        if (!removed) m.remove(n - 1);
    }
    const size_t o = box + 0x208 + static_cast<size_t>(m.insert(0)) * 0x3Cu;
    std::memcpy(s.b.data() + o, mail.data(), 3);                  // FUN_0033FBB0: byte 3 is not copied
    std::memcpy(s.b.data() + o + 4, mail.data() + 4, 0x3C - 4);
}

// FUN_0033FDC0 + FUN_0033FD80
MailBuf make_mail(const Sys& s, const DayTables& t, uint32_t msg, const std::vector<MailArg>& args) {
    MailBuf mail{};
    mail[0] = 0;
    mail[1] = static_cast<uint8_t>(args.size());
    mail[2] = t.mail_header(msg)[0];
    mail[3] = 0;
    buf_w32(mail.data() + 4, static_cast<uint32_t>(s.s32(0xD10)));
    buf_w32(mail.data() + 8, msg);
    for (size_t i = 0; i < args.size() && i < 3; ++i) {
        std::memcpy(mail.data() + 0x0C + 16u * i, args[i].data(), 16);
    }
    return mail;
}

// FUN_00232340
MailArg mail_args(const Sys& s, const DayTables& t, const uint8_t* types, uint32_t line, const PerfFn& perf) {
    MailArg a{};
    buf_w32(a.data(), line);
    auto stat = [&](size_t base, size_t k, size_t j) { return s.u32(base + 12u * k + 4u * j); };
    auto total = [&](size_t base, size_t k) { return stat(base, k, 0) + stat(base, k, 1) + stat(base, k, 2); };

    for (size_t i = 0; i < 3; ++i) {
        const uint8_t ty = types[i];
        uint8_t* out = a.data() + 4u + 4u * i;
        auto put = [&](uint32_t v) { buf_w32(out, v); };

        if (ty == 0) {
            put(0);
        } else if (ty == 1) {
            buf_w16(out, s.u8(0x17));
            buf_w16(out + 2, s.u8(0x18));
        } else if (ty == 2) {
            put(static_cast<uint32_t>(s.s16(0xC40)));
        } else if (ty == 3) {
            put(static_cast<uint32_t>(s.s16(0xBC8)));
        } else if (ty == 4) {
            put(static_cast<uint32_t>(s.s16(0xBCA)));
        } else if (ty == 0x2D) {
            put(static_cast<uint32_t>(s.s16(0x60)));
        } else if (ty == 0x2E) {
            put(static_cast<uint32_t>(s.s16(0x62)));
        } else if (ty == 0x2F) {
            put(static_cast<uint32_t>(s.s16(0x24)));
        } else if (ty == 0x30) {
            put(static_cast<uint32_t>(s.s16(0x26)));
        } else if (ty == 0x21 || ty == 0x22) {
            put(static_cast<uint32_t>(s.s16(0xC70)));
        } else if (ty == 0x24 || ty == 0x25) {
            put(static_cast<uint32_t>(s.s16(0xC6C)));
        } else if (ty == 0x27 || ty == 0x28) {
            put(static_cast<uint32_t>(s.s16(0xC72)));
        } else if (ty == 0x2A || ty == 0x2B) {
            put(static_cast<uint32_t>(s.s16(0xC6E)));
        } else if (ty >= 5 && ty <= 7) {
            put(stat(0xBCC, static_cast<size_t>(7 - ty), 0));
        } else if ((ty >= 8 && ty <= 0x0E) || ty == 0x19) {
            static constexpr size_t kOff[7] = {0xC34, 0xC30, 0xC3C, 0xC1C, 0xC38, 0xC28, 0xC74};
            put(s.u32(ty == 0x19 ? 0xC24u : kOff[ty - 8]));
        } else if (ty >= 0x0F && ty <= 0x11) {
            const size_t j = static_cast<size_t>(ty - 0x0F);
            const uint32_t x = stat(0x28, 1, j) * 2u;
            const uint32_t y = total(0x28, 2) * 2u;
            buf_wf32(out, fdiv(f32(static_cast<double>(f32(static_cast<double>(x))) * 100.0),
                               f32(static_cast<double>(y))));
        } else if (ty == 0x12) {
            put(total(0x28, 1));
        } else if (ty == 0x13) {
            put(total(0x28, 2));
        } else if (ty == 0x14) {
            put(stat(0x28, 2, 0));
        } else if (ty == 0x15) {
            put(stat(0x28, 2, 2) + stat(0x28, 2, 1));
        } else if (ty == 0x16) {
            put(stat(0x28, 1, 0));
        } else if (ty == 0x17) {
            put(stat(0x28, 1, 2) + stat(0x28, 2, 1));
        } else if (ty == 0x18) {
            uint32_t sum = 0;
            for (int32_t k = 0; k < 0x28; ++k) sum += s.bit(0xD03C, k) ? 1u : 0u;
            put(sum);
        } else if (ty >= 0x1A && ty <= 0x1F) {
            const size_t rec = ty >= 0x1D ? 0x5684u : current_car(s);
            if (ty == 0x1A || ty == 0x1D) {
                put(s.u16(rec + 8u));
            } else if (perf) {
                const DayPerf p = perf(s.b, rec);
                if (ty == 0x1B || ty == 0x1E) {
                    buf_wf32(out, fdiv(p.torque, 9.8f));
                } else {
                    put(p.power);
                }
            }
        } else if (ty == 0x20 || ty == 0x23 || ty == 0x26 || ty == 0x29) {
            size_t off = 0xC6E;
            if (ty == 0x20) off = 0xC70;
            else if (ty == 0x23) off = 0xC6C;
            else if (ty == 0x26) off = 0xC72;
            const int16_t c = s.s16(off);
            put(t.course(static_cast<size_t>(c))[0x48]);
        } else if (ty == 0x2C) {
            put(s.u8(0x566E));
        }
    }
    return a;
}

void send_mail(Sys& s, const DayTables& t, uint32_t msg, const PerfFn& perf) {
    s.set_bit(0x8E98, static_cast<int32_t>(msg));
    const uint8_t* h = t.mail_header(msg);
    const MailBuf mail = make_mail(s, t, msg, {mail_args(s, t, h + 8, 0, perf)});
    mail_add(s, (h[0] & 0x40u) ? kInbox : kInbox2, mail);
}

}  // namespace game::day_impl
