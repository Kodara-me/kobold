// SPDX-License-Identifier: MIT

#include "checksum.h"

#include <glib.h>

#include <sys/random.h>

#include <array>
#include <cerrno>
#include <memory>

namespace Kobold::Checksum
{

namespace
{
constexpr std::size_t Sha256Size = 32;
using Digest = std::array<guint8, Sha256Size>;

Digest hmac(std::string_view key, std::string_view data)
{
    const std::unique_ptr<GHmac, decltype(&g_hmac_unref)> state(g_hmac_new(G_CHECKSUM_SHA256, reinterpret_cast<const guchar *>(key.data()), key.size()),
                                                                &g_hmac_unref);
    g_hmac_update(state.get(), reinterpret_cast<const guchar *>(data.data()), gssize(data.size()));
    Digest digest{};
    gsize size = digest.size();
    g_hmac_get_digest(state.get(), digest.data(), &size);
    return digest;
}

std::string_view view(const Digest &digest)
{
    return {reinterpret_cast<const char *>(digest.data()), digest.size()};
}
}

std::string sha1(std::string_view data)
{
    const std::unique_ptr<char, decltype(&g_free)> text(
        g_compute_checksum_for_data(G_CHECKSUM_SHA1, reinterpret_cast<const guchar *>(data.data()), data.size()),
        &g_free);
    return text.get();
}

std::string pbkdf2Sha256(std::string_view password, std::string_view salt, int iterations, std::size_t size)
{
    std::string result;
    for (guint32 block = 1; result.size() < size; ++block) {
        std::string seed(salt);
        for (int shift = 24; shift >= 0; shift -= 8) {
            seed += char((block >> shift) & 0xff);
        }
        Digest round = hmac(password, seed);
        Digest sum = round;
        for (int i = 1; i < iterations; ++i) {
            round = hmac(password, view(round));
            for (std::size_t byte = 0; byte < sum.size(); ++byte) {
                sum[byte] ^= round[byte];
            }
        }
        result += view(sum);
    }
    result.resize(size);
    return result;
}

std::string randomBytes(std::size_t size)
{
    std::string bytes(size, '\0');
    std::size_t done = 0;
    while (done < size) {
        const ssize_t received = ::getrandom(bytes.data() + done, size - done, 0);
        if (received < 0 && errno != EINTR) {
            return {};
        }
        done += received > 0 ? std::size_t(received) : 0;
    }
    return bytes;
}

} // namespace Kobold::Checksum
