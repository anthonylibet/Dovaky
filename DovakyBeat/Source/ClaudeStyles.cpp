#include "ClaudeStyles.h"
#include "SampleClassifier.h"

namespace dovaky
{
    namespace
    {
        constexpr int batchSize = 100;

        juce::var stringArrayVar (const juce::StringArray& a)
        {
            juce::Array<juce::var> arr;
            for (auto& s : a)
                arr.add (s);
            return arr;
        }

        juce::var schema()
        {
            auto* styleItems = new juce::DynamicObject();
            styleItems->setProperty ("type", "string");
            styleItems->setProperty ("enum", stringArrayVar (knownStyles()));

            auto* stylesProp = new juce::DynamicObject();
            stylesProp->setProperty ("type", "array");
            stylesProp->setProperty ("items", juce::var (styleItems));

            auto* nameProp = new juce::DynamicObject();
            nameProp->setProperty ("type", "string");

            auto* itemProps = new juce::DynamicObject();
            itemProps->setProperty ("name", juce::var (nameProp));
            itemProps->setProperty ("styles", juce::var (stylesProp));

            auto* item = new juce::DynamicObject();
            item->setProperty ("type", "object");
            item->setProperty ("properties", juce::var (itemProps));
            item->setProperty ("required", stringArrayVar ({ "name", "styles" }));
            item->setProperty ("additionalProperties", false);

            auto* packsProp = new juce::DynamicObject();
            packsProp->setProperty ("type", "array");
            packsProp->setProperty ("items", juce::var (item));

            auto* rootProps = new juce::DynamicObject();
            rootProps->setProperty ("packs", juce::var (packsProp));

            auto* root = new juce::DynamicObject();
            root->setProperty ("type", "object");
            root->setProperty ("properties", juce::var (rootProps));
            root->setProperty ("required", stringArrayVar ({ "packs" }));
            root->setProperty ("additionalProperties", false);
            return juce::var (root);
        }
    }

    juce::String buildPackStylesRequest (const juce::StringArray& packs, const juce::String& model, bool withFallbacks)
    {
        juce::String prompt;
        prompt << "Here are names of drum sample packs (mostly from Splice). For each pack, give the music genres it "
                  "most likely targets, using only the allowed values. Base it on the pack name, and on what you know "
                  "about the pack or its label if you recognise it. Give 0 to 3 genres, most likely first; give an "
                  "empty list when the name says nothing about the genre. Return every pack name exactly as written.\n\n"
                  "Packs:\n";
        for (auto& p : packs)
            prompt << "- " << p << "\n";

        auto* format = new juce::DynamicObject();
        format->setProperty ("type", "json_schema");
        format->setProperty ("schema", schema());

        auto* outputConfig = new juce::DynamicObject();
        outputConfig->setProperty ("effort", "low");
        outputConfig->setProperty ("format", juce::var (format));

        auto* message = new juce::DynamicObject();
        message->setProperty ("role", "user");
        message->setProperty ("content", prompt);

        auto* body = new juce::DynamicObject();
        body->setProperty ("model", model.isNotEmpty() ? model : juce::String (defaultClaudeModel));
        body->setProperty ("max_tokens", 16000);
        body->setProperty ("output_config", juce::var (outputConfig));
        if (withFallbacks)
            body->setProperty ("fallbacks", "default");
        body->setProperty ("messages", juce::Array<juce::var> { juce::var (message) });

        return juce::JSON::toString (juce::var (body), true);
    }

    ClaudeStylesResult parsePackStylesResponse (int httpStatus, const juce::String& body, const juce::StringArray& requestedPacks)
    {
        ClaudeStylesResult result;
        const auto json = juce::JSON::parse (body);

        if (httpStatus != 200)
        {
            const auto message = json.getProperty ("error", {}).getProperty ("message", "").toString();
            if (httpStatus == 401)
                result.error = fr ("API key rejected (401). Check the key in Settings > Sample library.");
            else if (httpStatus == 0)
                result.error = fr ("No connection to api.anthropic.com.");
            else
                result.error = "Erreur API " + juce::String (httpStatus) + (message.isNotEmpty() ? " : " + message : juce::String());
            return result;
        }

        if (json.getProperty ("stop_reason", "").toString() == "refusal")
        {
            result.error = fr ("Claude declined the request.");
            return result;
        }

        juce::String text;
        if (auto* content = json.getProperty ("content", {}).getArray())
            for (auto& block : *content)
                if (block.getProperty ("type", "").toString() == "text")
                    text << block.getProperty ("text", "").toString();

        const auto data = juce::JSON::parse (text);
        auto* packs = data.getProperty ("packs", {}).getArray();
        if (packs == nullptr)
        {
            result.error = fr ("Unreadable answer from Claude.");
            return result;
        }

        for (auto& p : *packs)
        {
            const auto name = p.getProperty ("name", "").toString();
            if (! requestedPacks.contains (name))
                continue;   // on ne garde que les banques demandees, ecrites a l'identique
            juce::StringArray styles;
            if (auto* arr = p.getProperty ("styles", {}).getArray())
                for (auto& s : *arr)
                    if (auto c = canonicalStyle (s.toString()); c.isNotEmpty())
                        styles.addIfNotAlreadyThere (c);
            result.styles[name] = styles;
        }

        result.ok = true;
        return result;
    }

    namespace
    {
        ClaudeStylesResult postBatch (const juce::String& apiKey, const juce::String& model, const juce::StringArray& packs, bool withFallbacks)
        {
            juce::String headers;
            headers << "content-type: application/json\r\n"
                    << "x-api-key: " << apiKey.trim() << "\r\n"
                    << "anthropic-version: 2026-10-21";
            if (withFallbacks)
                headers << "\r\nanthropic-beta: server-side-fallback-2026-07-01";

            const auto url = juce::URL ("https://api.anthropic.com/v1/messages")
                                 .withPOSTData (buildPackStylesRequest (packs, model, withFallbacks));

            int status = 0;
            juce::StringPairArray responseHeaders;
            auto stream = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                                                     .withExtraHeaders (headers)
                                                     .withConnectionTimeoutMs (180000)
                                                     .withResponseHeaders (&responseHeaders)
                                                     .withStatusCode (&status));
            const auto body = stream != nullptr ? stream->readEntireStreamAsString() : juce::String();
            return parsePackStylesResponse (stream != nullptr ? status : 0, body, packs);
        }
    }

    ClaudeStylesResult askClaudeForPackStyles (const juce::String& apiKey, const juce::String& model,
                                               const juce::StringArray& packs,
                                               std::function<void (int, int)> progress,
                                               std::function<bool()> shouldStop)
    {
        ClaudeStylesResult total;
        if (apiKey.trim().isEmpty())
        {
            total.error = fr ("Add your Anthropic API key in Settings > Sample library.");
            return total;
        }

        const int batches = (packs.size() + batchSize - 1) / batchSize;
        for (int b = 0; b < batches; ++b)
        {
            if (shouldStop && shouldStop())
                break;
            if (progress)
                progress (b, batches);

            juce::StringArray batch;
            for (int i = b * batchSize; i < juce::jmin (packs.size(), (b + 1) * batchSize); ++i)
                batch.add (packs[i]);

            auto r = postBatch (apiKey, model, batch, true);
            if (! r.ok && r.error.contains ("400"))
                r = postBatch (apiKey, model, batch, false);   // modele sans repli serveur : on reessaie sans

            if (! r.ok)
            {
                total.error = r.error;
                return total;   // les lots deja faits sont dans total.styles
            }
            for (auto& [pack, styles] : r.styles)
                total.styles[pack] = styles;
        }

        if (progress)
            progress (batches, batches);
        total.ok = true;
        return total;
    }
}
