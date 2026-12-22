#pragma once

#include <JuceHeader.h>
#include <utility>
#include <vector>

namespace primo::tone {
inline constexpr char origin[] = "https://www.tone3000.com";
inline constexpr char api[] = "https://www.tone3000.com/api/v1/";

struct Reply {
    int status = 0;
    juce::var body;
};

inline Reply request(juce::URL url, const juce::String& token = {}, bool post = false)
{
    Reply reply;
    auto headers = juce::String("Accept: application/json\r\n");
    if (post)
        headers += "Content-Type: application/x-www-form-urlencoded\r\n";
    if (token.isNotEmpty())
        headers += "Authorization: Bearer " + token + "\r\n";
    auto options = juce::URL::InputStreamOptions(post ? juce::URL::ParameterHandling::inPostData
                                                    : juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders(headers).withStatusCode(&reply.status)
                    .withNumRedirectsToFollow(0).withConnectionTimeoutMs(5000)
                    .withHttpRequestCmd(post ? "POST" : "GET");
    if (auto stream = url.createInputStream(options)) {
        juce::MemoryOutputStream body;
        constexpr int maximum = 1024 * 1024;
        if (body.writeFromInputStream(*stream, maximum + 1) <= maximum)
            reply.body = juce::JSON::parse(body.toUTF8());
    }
    return reply;
}

// A Tone3000 *public* client ID is safe to embed (device flow carries no
// secret); t3k_cs_... values are client secrets and are always rejected.
inline bool isPublicClientId(const juce::String& candidate)
{
    const auto id = candidate.trim();
    return !id.isEmpty() && id.length() <= 256 && !id.startsWith("t3k_cs_");
}

// Precedence: runtime environment override first, then the ID baked into the
// build (PRIMO_TONE3000_CLIENT_ID). Invalid (e.g. secret) values fall through.
inline juce::String resolveClientId(const juce::String& environmentValue, const juce::String& bakedValue)
{
    if (isPublicClientId(environmentValue))
        return environmentValue.trim();

    if (isPublicClientId(bakedValue))
        return bakedValue.trim();

    return {};
}

inline juce::URL deviceUrl(const juce::String& clientId)
{
    return juce::URL(juce::String(api) + "oauth/device_authorization")
        .withParameter("client_id", clientId);
}

inline juce::URL tokenUrl(const juce::String& clientId, const juce::String& deviceCode)
{
    return juce::URL(juce::String(api) + "oauth/token")
        .withParameter("grant_type", "urn:ietf:params:oauth:grant-type:device_code")
        .withParameter("device_code", deviceCode)
        .withParameter("client_id", clientId);
}

// Standard OAuth2 refresh grant. Used only if the token endpoint actually
// issued a refresh_token during the device flow (captured defensively in
// refreshToken()); if it did not, the panel simply keeps re-login at expiry.
inline juce::URL refreshUrl(const juce::String& clientId, const juce::String& refreshTokenValue)
{
    return juce::URL(juce::String(api) + "oauth/token")
        .withParameter("grant_type", "refresh_token")
        .withParameter("refresh_token", refreshTokenValue)
        .withParameter("client_id", clientId);
}

inline juce::String refreshToken(const Reply& reply)
{
    if (reply.status != 200)
        return {};

    const auto token = reply.body["refresh_token"].toString().trim();
    return (!token.isEmpty() && token.length() <= 4096 && !token.containsAnyOf("\r\n")) ? token : juce::String{};
}

inline juce::URL libraryUrl(int collection, int page, const juce::String& query = {},
                           const juce::String& gear = {})
{
    constexpr const char* routes[] = {"favorited", "created", "downloaded", "search"};
    auto url = juce::URL(juce::String(api) + "tones/" + routes[juce::jlimit(0, 3, collection)])
        .withParameter("page", juce::String(juce::jmax(1, page))).withParameter("page_size", "20");
    const bool publicCatalog = collection == 3;
    if (publicCatalog)
        url = url.withParameter("format", "nam");
    if (query.isNotEmpty())
        url = url.withParameter("query", query);
    if (gear.isNotEmpty())
        url = url.withParameter(publicCatalog ? "gears" : "gear", gear);
    return url;
}

struct DeviceCode {
    juce::String secret, visible;
    int interval = 0, expires = 0;
};

inline DeviceCode deviceCode(const Reply& reply)
{
    if (reply.status != 200)
        return {};
    auto secret = reply.body["device_code"].toString();
    auto visible = reply.body["user_code"].toString();
    const int interval = static_cast<int>(reply.body["interval"]);
    const int expires = static_cast<int>(reply.body["expires_in"]);
    if (secret.isEmpty() || visible.length() != 9 || visible[4] != '-'
        || !visible.containsOnly("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-")
        || interval < 1 || interval > 600 || expires < interval || expires > 3600)
        return {};
    return {secret, visible, juce::jmax(5, interval), expires};
}

enum class PollState { success, pending, slowDown, expired, denied, error };
inline PollState pollState(const Reply& reply)
{
    if (reply.status == 200) {
        const auto token = reply.body["access_token"].toString();
        if (token.isNotEmpty() && !token.containsAnyOf("\r\n")
            && static_cast<int>(reply.body["expires_in"]) > 0)
            return PollState::success;
        return PollState::error;
    }
    if (reply.status != 400)
        return PollState::error;
    const auto error = reply.body["error"].toString();
    if (error == "authorization_pending") return PollState::pending;
    if (error == "slow_down") return PollState::slowDown;
    if (error == "expired_token") return PollState::expired;
    if (error == "access_denied") return PollState::denied;
    return PollState::error;
}

struct Tone {
    juce::String description, page;
    juce::int64 id = 0;
    juce::StringArray tags;
};

inline std::vector<Tone> searchResults(const Reply& reply)
{
    std::vector<Tone> results;
    if (reply.status != 200)
        return results;
    const auto rows = reply.body["data"];
    if (auto* list = rows.getArray()) {
        for (const auto& item : *list) {
            const auto id = static_cast<juce::int64>(item["id"]);
            const auto title = item["title"].toString().trim().substring(0, 120);
            const auto page = item["url"].toString();
            const auto author = item["user"]["username"].toString().substring(0, 60);
            const auto format = item["format"].toString();
            if (id > 0 && title.isNotEmpty() && format == "nam"
                && page.startsWith(juce::String(origin) + "/tones/") && !page.containsAnyOf("\r\n"))
            {
                Tone tone{author.isEmpty() ? title : title + " / " + author, page, id, {}};
                const auto tags = item["tags"];
                if (const auto* values = tags.getArray())
                    for (const auto& value : *values)
                        if (value.isString() && value.toString().trim().isNotEmpty())
                            tone.tags.addIfNotAlreadyThere(value.toString().trim(), true);
                results.push_back(std::move(tone));
            }
            if (results.size() == 20)
                break;
        }
    }
    return results;
}
inline juce::URL modelsUrl(juce::int64 tone, int architecture)
{
    constexpr const char* values[]{"1", "2", "custom"};
    return juce::URL(juce::String(api) + "models").withParameter("tone_id", juce::String(tone))
        .withParameter("page_size", "300").withParameter("architecture", values[juce::jlimit(0, 2, architecture)]);
}

struct Model {
    juce::String name, url;
};

inline std::vector<Model> models(const Reply& reply, juce::int64 tone)
{
    std::vector<Model> results;
    const auto rows = reply.body["data"];
    if (reply.status != 200)
        return results;
    if (const auto* list = rows.getArray()) {
        for (const auto& row : *list) {
            const auto name = row["name"].toString().trim().substring(0, 120);
            const auto url = row["model_url"].toString();
            if (static_cast<juce::int64>(row["tone_id"]) == tone && name.isNotEmpty()
                && url.startsWith(juce::String(origin) + "/") && !url.containsAnyOf("\r\n\\"))
                results.push_back({name, url});
        }
    }
    return results;
}

struct Download {
    int status = 0;
    juce::File file;
};

inline Download downloadModel(const Model& model, const juce::String& token)
{
    Download result;
    if (token.isEmpty() || token.containsAnyOf("\r\n")
        || !model.url.startsWith(juce::String(origin) + "/") || model.url.containsAnyOf("\r\n\\"))
        return result;
    juce::StringPairArray headers;
    auto options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
        .withStatusCode(&result.status).withResponseHeaders(&headers)
        .withNumRedirectsToFollow(0).withConnectionTimeoutMs(5000);
    auto stream = juce::URL(model.url).createInputStream(options.withExtraHeaders("Authorization: Bearer " + token + "\r\n"));
    if (result.status == 301 || result.status == 302 || result.status == 303 || result.status == 307 || result.status == 308) {
        const auto location = headers.getValue("Location", {});
        if (!location.startsWith("https://") || location.containsAnyOf("\r\n\\"))
            return result;
        stream = juce::URL(location).createInputStream(options);
    }
    if (!stream || result.status != 200)
        return result;
    constexpr int limit = 16 * 1024 * 1024;
    juce::MemoryOutputStream body;
    if (body.writeFromInputStream(*stream, limit + 1) > limit || body.getDataSize() == 0)
        return result;
    const auto data = juce::JSON::parse(body.toUTF8());
    if (!data.isObject() || data["architecture"].toString().isEmpty() || !data["weights"].isArray())
        return result;
    const auto folder = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("PrimoAudio/PrimoCSNam/Tone3000");
    if (folder.createDirectory().failed())
        return result;
    const auto stem = juce::File::createLegalFileName(model.name).substring(0, 64);
    const auto file = folder.getChildFile(juce::Uuid().toString()).getChildFile(stem + ".nam");
    if (file.getParentDirectory().createDirectory().wasOk() && file.replaceWithData(body.getData(), body.getDataSize()))
        result.file = file;
    return result;
}

}
