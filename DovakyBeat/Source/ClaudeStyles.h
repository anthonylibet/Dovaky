#pragma once

#include "Common.h"
#include <functional>
#include <map>

namespace dovaky
{
    /** Demande a Claude (API Messages) le style musical de banques de samples d'apres leur nom.
        N'envoie que les noms de banques, jamais les sons. Cle API de l'utilisateur. */
    struct ClaudeStylesResult
    {
        bool ok = false;
        juce::String error;
        std::map<juce::String, juce::StringArray> styles;   // banque -> styles canoniques (peut etre vide)
    };

    constexpr const char* defaultClaudeModel = "claude-opus-5-5";

    /** Corps JSON d'une requete pour un lot de banques. */
    juce::String buildPackStylesRequest (const juce::StringArray& packs, const juce::String& model, bool withFallbacks);

    /** Lit la reponse HTTP de l'API (code + corps). */
    ClaudeStylesResult parsePackStylesResponse (int httpStatus, const juce::String& body, const juce::StringArray& requestedPacks);

    /** Appel reseau bloquant (a lancer hors du thread message), par lots de 100 banques.
        progress (lotsFaits, lotsTotal) ; shouldStop pour interrompre. */
    ClaudeStylesResult askClaudeForPackStyles (const juce::String& apiKey, const juce::String& model,
                                               const juce::StringArray& packs,
                                               std::function<void (int, int)> progress = {},
                                               std::function<bool()> shouldStop = {});
}
