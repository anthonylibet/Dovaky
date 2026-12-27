// Tests du moteur Dovaky Beat (sans hote) : lancer ./DovakyBeatTests, code de sortie 0 = tout est vert.

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "ShapePanel.h"
#include "MidiEditor.h"
#include "StylePicker.h"
#include "Fx/FxEditor.h"
#include "Fx/FxRender.h"
#include "TypeColours.h"
#include "SampleClassifier.h"
#include "BeatExporter.h"
#include "Patterns.h"
#include "SoundFeatures.h"
#include "Sampler/SamplerProcessor.h"
#include "Sampler/SamplerEditor.h"
#include <thread>

using namespace dovaky;

namespace
{
    juce::File writeTestSample (const juce::File& dir, const juce::String& name, int length, float value, bool impulse, double sr = 48000.0)
    {
        juce::AudioBuffer<float> b (1, length);
        b.clear();
        if (impulse)
            b.setSample (0, 0, value);
        else
            for (int i = 0; i < length; ++i)
                b.setSample (0, i, value);

        auto f = dir.getChildFile (name);
        writeWav (f, b, sr);
        return f;
    }

    struct FakeHead : public juce::AudioPlayHead
    {
        double ppq = 0.0, bpm = 120.0;
        bool playing = true;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (bpm);
            info.setPpqPosition (ppq);
            info.setIsPlaying (playing);
            return info;
        }
    };

    /** Niveaux exacts : pas de normalisation, toutes les pistes a 0 dB (le kit demarre a -3 / -6 dB). */
    void exactLevels (DovakyBeatProcessor& proc)
    {
        proc.apvts.getParameter ("normalize")->setValueNotifyingHost (0.0f);
        for (int l = 0; l < numLanes; ++l)
        {
            auto* vol = proc.apvts.getParameter (DovakyBeatProcessor::paramId (l, "vol"));
            vol->setValueNotifyingHost (vol->convertTo0to1 (0.0f));
        }
    }

    /** Positions (en echantillons) des fronts montants au-dessus de 0.05. */
    std::vector<std::pair<int, float>> onsets (const juce::AudioBuffer<float>& b)
    {
        std::vector<std::pair<int, float>> result;
        const float* d = b.getReadPointer (0);
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (std::abs (d[i]) > 0.05f && (i == 0 || std::abs (d[i - 1]) <= 0.05f))
                result.push_back ({ i, d[i] });
        return result;
    }
}

#if JUCE_WINDOWS
 #include <winsqlite/winsqlite3.h>
#else
 #include <sqlite3.h>
#endif
#include "SampleDatabase.h"
#include "SpliceDatabase.h"
#include "ClaudeStyles.h"

//==============================================================================
class ClassifierTests : public juce::UnitTest
{
public:
    ClassifierTests() : juce::UnitTest ("Classement des samples") {}

    void runTest() override
    {
        beginTest ("categories d'apres le nom");
        expectEquals (classifySamplePath ("/Users/a/Splice/sounds/packs/Trap Essentials/Drums/TE_Kick_Hard_01.wav"), (int) catKick);
        expectEquals (classifySamplePath ("/x/Splice/packs/X/one_shots/kicks/punchy 03.wav"), (int) catKick);
        expectEquals (classifySamplePath ("C:\\Users\\a\\Documents\\Splice\\sounds\\packs\\Y\\HandClap_Tight.wav"), (int) catClap);
        expectEquals (classifySamplePath ("/x/p/Z/ClosedHat_04.aif"), (int) catHat);
        expectEquals (classifySamplePath ("/x/p/Z/KSHMR_HH_Closed_12.wav"), (int) catHat);
        // Basse : one-shots de basse, mais pas les noms de style
        expectEquals (classifySamplePath ("/x/p/Z/Reese_Bass_F.wav"), (int) catBass);
        expectEquals (classifySamplePath ("/x/p/Z/DnB_Bass_Shot_01.wav"), (int) catBass);
        expectEquals (classifySamplePath ("/x/p/Bass House Essentials/One Shots/Bass/Growl_03.wav"), (int) catBass);
        expectEquals (classifySamplePath ("/x/p/Future Bass Pack/Synth/Pluck_C.wav"), -1);
        expectEquals (classifySamplePath ("/x/p/Z/Drum_and_Bass_Snare_02.wav"), (int) catSnare);
        expectEquals (classifySamplePath ("/x/p/Z/Bass_Loop_124_Am.wav"), -1);
        expectEquals (classifySamplePath ("/x/p/Z/808_Bass_Long_C.wav"), (int) cat808);
        expectEquals (classifySamplePath ("/x/p/Z/Sub_Hit_A.wav"), (int) cat808);
        expectEquals (categoryFromTags ({ "bass", "synth" }), (int) catBass);
        expectEquals (categoryFromTags ({ "future bass", "synth" }), -1);
        expectEquals (categoryFromId ("bass"), (int) catBass);
        expectEquals (defaultLaneCategory (numLanes - 1), (int) catBass);
        expectEquals (classifySamplePath ("/x/p/Z/hi_hat_open.wav"), (int) catOpenHat);
        expectEquals (classifySamplePath ("/x/p/Z/OpenHat_Long.wav"), (int) catOpenHat);
        expectEquals (classifySamplePath ("/x/p/Z/BD_909.wav"), (int) catKick);
        expectEquals (classifySamplePath ("/x/p/Z/snare_tight.wav"), (int) catSnare);
        expectEquals (classifySamplePath ("/x/p/Z/Rimshot_02.wav"), (int) catRim);
        expectEquals (classifySamplePath ("/x/p/Z/shaker_tick.wav"), (int) catShaker);
        expectEquals (classifySamplePath ("/x/p/Z/Conga_Hi.wav"), (int) catPerc);
        expectEquals (classifySamplePath ("/x/p/Z/Tom_Low.wav"), (int) catTom);
        expectEquals (classifySamplePath ("/x/p/Z/Crash_Big.wav"), (int) catCrash);
        expectEquals (classifySamplePath ("/x/p/Z/Ride_Bell_02.wav"), (int) catRide);
        expectEquals (classifySamplePath ("/x/p/Z/Splash_02.wav"), (int) catCymbal);
        expectEquals (categoryFromTags ({ "drums", "cymbals", "crashes" }), (int) catCrash);
        expectEquals (refineCymbal (catCymbal, "/x/p/Z/ABC_Ride_02.wav", { "cymbals" }), (int) catRide, "bibliotheque d'avant : le nom precise");
        expectEquals (refineCymbal (catCymbal, "/x/p/Z/ABC_02.wav", { "cymbals", "crash" }), (int) catCrash);
        expectEquals (refineCymbal (catKick, "/x/p/Z/ABC_Ride_02.wav", {}), (int) catKick);
        expect (categoryMatches (catCymbal, catCrash) && categoryMatches (catCymbal, catRide) && ! categoryMatches (catCrash, catRide));
        expect (! categoryMatches (catCrash, catCymbal));
        expectEquals (classifySamplePath ("/x/p/Z/808_Long_C.wav"), (int) cat808);
        expectEquals (classifySamplePath ("/x/p/Z/808_Kick.wav"), (int) catKick);
        expectEquals (classifySamplePath ("/x/p/Z/Riser_Noise.wav"), (int) catFx);
        expectEquals (classifySamplePath ("/x/p/Z/Vox_Hey.wav"), (int) catVocal);

        beginTest ("boucles et sons inconnus exclus");
        expectEquals (classifySamplePath ("/x/p/Z/Kick_Loop_120bpm.wav"), -1);
        expectEquals (classifySamplePath ("/x/p/Z/Drum Loops/hat groove.wav"), -1);
        expectEquals (classifySamplePath ("/x/p/Z/hat_120_bpm.wav"), -1);
        expectEquals (classifySamplePath ("/x/p/Z/what_the_synth.wav"), -1);   // "what" n'est pas un hat
        expectEquals (classifySamplePath ("/x/p/Beats Vol 2/Kick_01.wav"), (int) catKick);

        beginTest ("categorie d'apres les tags Splice");
        expectEquals (categoryFromTags ({ "drums", "kicks", "techno" }), (int) catKick);
        expectEquals (categoryFromTags ({ "drums", "percussion", "hats" }), (int) catHat);
        expectEquals (categoryFromTags ({ "drums", "percussion", "congas" }), (int) catPerc);
        expectEquals (categoryFromTags ({ "synth", "lead" }), -1);

        beginTest ("styles d'apres le nom de la banque");
        expect (detectStyles ("KSHMR Tech House Essentials") == juce::StringArray { "tech house" });
        expect (detectStyles ("Toolroom Techno Vol. 2") == juce::StringArray { "techno" });
        expect (detectStyles ("Trap Essentials") == juce::StringArray { "trap" });
        expect (detectStyles ("Afro_House_Rhythms") == juce::StringArray { "afro house" });
        expect (detectStyles ("Splice Drums Vol 1").isEmpty());
        expect (detectStyles ("Lo-Fi Hip Hop Kit").contains ("lo-fi hip hop"));
        expectEquals (canonicalStyle ("DnB"), juce::String ("drum and bass"));
        expectEquals (canonicalStyle ("Tech House"), juce::String ("tech house"));
        expect (canonicalStyle ("vocal").isEmpty());

        beginTest ("familles de styles");
        expectEquals (styleFamily ("deep house"), juce::String ("House / Techno"));
        expectEquals (styleFamily ("drum and bass"), juce::String ("Bass Music"));
        expectEquals (styleFamily ("trap"), juce::String ("Hip Hop / R&B"));
        // Rangement de Splice
        expectEquals (styleFamily ("amapiano"), juce::String ("House / Techno"));
        expectEquals (styleFamily ("uk garage"), juce::String ("House / Techno"));
        expectEquals (styleFamily ("hardstyle"), juce::String ("House / Techno"));
        expectEquals (styleFamily ("future bass"), juce::String ("Hip Hop / R&B"));
        expectEquals (styleFamily ("reggaeton"), juce::String ("Hip Hop / R&B"));
        expectEquals (styleFamily ("future house"), juce::String ("Pop / EDM"));
        expectEquals (styleFamily ("trance"), juce::String ("Pop / EDM"));
        expectEquals (styleFamily ("footwork"), juce::String ("Electronic"));
        expectEquals (styleFamily ("indie dance"), juce::String ("Live Sounds"));
        expectEquals (styleFamily ("latin american"), juce::String ("Global"));
        expectEquals (styleFamily ("game audio"), juce::String ("Cinematic / FX"));
        expect (styleFamilies() == juce::StringArray { "Hip Hop / R&B", "House / Techno", "Pop / EDM", "Bass Music", "Electronic",
                                                        "Live Sounds", "Global", "Cinematic / FX", "Other" });
        expectEquals (styleDisplayName ("afropop & afrobeats"), juce::String ("Afropop & Afrobeats"));
        expectEquals (styleDisplayName ("jump up dnb"), juce::String ("Jump Up DnB"));
        // Genres tels que Splice les ecrit dans sounds.db, et noms de banques
        expectEquals (canonicalStyle ("tech-house"), juce::String ("tech house"));
        expectEquals (canonicalStyle ("afropop-afrobeats"), juce::String ("afropop & afrobeats"));
        expectEquals (canonicalStyle ("Lo-Fi Hip Hop"), juce::String ("lo-fi hip hop"));
        expectEquals (canonicalStyle ("baile funk"), juce::String ("brazilian funk"));
        expectEquals (canonicalStyle ("UK Drill"), juce::String ("uk drill"));
        expectEquals (canonicalStyle ("K-Pop"), juce::String ("k-pop"));
        expect (detectStyles ("Trap EDM Anthems") == juce::StringArray { "trap edm" });
        expect (detectStyles ("Dub Techno Textures") == juce::StringArray { "dub techno" });
        expect (detectStyles ("Melodic House & Techno") == juce::StringArray { "melodic techno" });
        // Anciens projets
        expectEquals (migrateStyleFilter ("family:Techno"), familyFilter ("House / Techno"));
        expectEquals (migrateStyleFilter ("family:Chill & Experimental"), familyFilter ("Electronic"));
        expectEquals (migrateStyleFilter ("nu-disco"), juce::String ("nu disco"));
        expectEquals (migrateStyleFilter ("afrobeats"), juce::String ("afropop & afrobeats"));
        expectEquals (migrateStyleFilter ("family:Inconnue"), juce::String());
        expectEquals (styleFamily ("inconnu"), juce::String ("Other"));
        for (auto& st : knownStyles())
            expect (styleFamily (st) != "Other", st + " sans famille");
        expect (styleFilterMatches (familyFilter ("House / Techno"), { "trap", "afro house" }));
        expect (! styleFilterMatches (familyFilter ("Bass Music"), { "afro house" }));
        expect (styleFilterMatches ("trap", { "trap" }) && styleFilterMatches ({}, {}));
        expectEquals (styleFilterLabel (familyFilter ("House / Techno")), juce::String ("House / Techno"));
        expectEquals (styleFilterLabel ("tech house"), juce::String ("Tech House"));

        beginTest ("plusieurs styles combines en OU");
        auto multi = toggleStyleFilter ({}, "tech house");
        multi = toggleStyleFilter (multi, "techno");
        expectEquals (multi, juce::String ("tech house|techno"));
        expect (styleFilterMatches (multi, { "techno" }) && styleFilterMatches (multi, { "tech house", "minimal techno" }));
        expect (! styleFilterMatches (multi, { "trap" }));
        expect (styleFilterMatches ("trap|" + familyFilter ("House / Techno"), { "afro house" }));
        expectEquals (styleFilterLabel (multi), juce::String ("Tech House, Techno"));
        expectEquals (styleFilterLabel ("tech house|techno|trap|house"), juce::String ("Tech House, Techno +2"));
        expectEquals (styleFilterLabel ({}), juce::String ("All styles"));
        expectEquals (toggleStyleFilter (multi, "tech house"), juce::String ("techno"));
        expectEquals (toggleStyleFilter ("techno", "techno"), juce::String());
        expect (styleFilterParts ("a| b |a||") == juce::StringArray { "a", "b" });
        expectEquals (migrateStyleFilter ("afrobeats|family:Techno"), "afropop & afrobeats|" + familyFilter ("House / Techno"));
        expectEquals (juce::String (categoryInfo (catBass).name), juce::String ("Bass"));
        expectEquals (juce::String (categoryInfo (catVocal).label), juce::String ("Vocal"));

        beginTest ("tags descriptifs et nom de banque");
        expect (descriptorTags ("Kick_Punchy_909_Dist.wav") == juce::StringArray { "punchy", "909", "distorted" });
        const juce::File root ("/x/Splice");
        expectEquals (packNameForFile (root.getChildFile ("sounds/packs/Trap Essentials/Drums/k.wav"), root), juce::String ("Trap Essentials"));
        expectEquals (packNameForFile (juce::File ("/y/Samples/My Kit/Kicks/k.wav"), juce::File ("/y/Samples")), juce::String ("My Kit"));
    }
};

class PatternTests : public juce::UnitTest
{
public:
    PatternTests() : juce::UnitTest ("Motifs et notes") {}

    void runTest() override
    {
        beginTest ("motif par defaut : electro classique, pistes libres vides");
        const auto p = defaultPattern();
        for (int bar = 0; bar < numBars; ++bar)
            for (int s = 0; s < stepsPerBar; ++s)
            {
                const auto i = (size_t) (bar * stepsPerBar + s);
                expect ((p[0][i] != stepOff) == (s % 4 == 0), "kick sur chaque temps");
                expect ((p[1][i] != stepOff) == (s == 4 || s == 12), "clap sur 2 et 4");
                expect ((p[2][i] != stepOff) == (s % 4 == 2), "hat a contretemps");
            }
        for (int l = 3; l < numLanes; ++l)
            for (auto v : p[(size_t) l])
                expect (v == stepOff);

        std::array<uint8_t, numSteps> back {};
        laneFromString (laneToString (p[2]), back);
        expect (back == p[2]);

        beginTest ("velocite par pas : sauvegarde et 8 crans");
        {
            expect (! laneToString (p[2]).startsWith ("v:"), "tout a 127 : ancien format");
            auto withGhosts = p[2];
            withGhosts[2] = 40;
            withGhosts[63] = 1;
            const auto text = laneToString (withGhosts);
            expect (text.startsWith ("v:"));
            laneFromString (text, back);
            expect (back == withGhosts);
            laneFromString ("X.x.", back);   // anciens projets (accent = X)
            expect (back[0] == stepOn && back[1] == stepOff && back[2] == stepOn);
            const int notches[] = { 16, 32, 48, 64, 79, 95, 111, 127 };
            for (int i = 0; i < 8; ++i)
                expectEquals (snapVelocity (notches[i] + (i % 2 == 0 ? 3 : -3)), notches[i]);
            expectEquals (snapVelocity (1), 16);
            expectEquals (snapVelocity (127), 127);
        }

        beginTest ("notes MIDI : hauteur, swing, velocite");
        std::array<uint8_t, numSteps> steps {};
        steps[0] = 64;          // ghost note (clic droit + glisser)
        steps[1] = stepOn;
        const auto notes = buildNotes (steps, -2, 1.0f);
        expectEquals ((int) notes.size(), 2);
        expectEquals (notes[0].pitch, 58);
        expectEquals (notes[0].velocity, 64);
        expectWithinAbsoluteError (notes[1].startBeats, 0.25 + 0.25 / 3.0, 1e-9);
        expectEquals (notes[1].velocity, 127);                  // velocite max par defaut

        beginTest ("motif aleatoire par categorie");
        juce::Random r (42);
        for (int i = 0; i < 20; ++i)
        {
            expect (randomLane (catKick, r)[0] != stepOff);
            const auto clap = randomLane (catClap, r);
            expect (clap[4] != stepOff && clap[12] != stepOff);
        }
    }
};

class SpliceAndDatabaseTests : public juce::UnitTest
{
public:
    SpliceAndDatabaseTests() : juce::UnitTest ("Base Splice et bibliotheque") {}

    static void exec (sqlite3* db, const juce::String& sql)
    {
        char* err = nullptr;
        sqlite3_exec (db, sql.toRawUTF8(), nullptr, nullptr, &err);
        jassert (err == nullptr);
        sqlite3_free (err);
    }

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("dovaky-db");
        dir.createDirectory();
        const auto splice = dir.getChildFile ("Splice");
        const auto packs = splice.getChildFile ("sounds/packs");

        // Un faux dossier Splice
        const auto kickSplice = writeTestSample (packs.getChildFile ("Night Drive/Drums").createDirectory() ? packs.getChildFile ("Night Drive/Drums") : packs,
                                                 "ND_Hit_01.wav", 4800, 0.5f, false);
        const auto loopSplice = writeTestSample (packs.getChildFile ("Night Drive/Drums"), "ND_Kick_Loop_01.wav", 4800, 0.5f, false);
        packs.getChildFile ("Trap Essentials").createDirectory();
        const auto clapNamed = writeTestSample (packs.getChildFile ("Trap Essentials"), "TE_Clap_Dry.wav", 4800, 0.5f, false);
        packs.getChildFile ("Mystery Pack").createDirectory();
        const auto hatMystery = writeTestSample (packs.getChildFile ("Mystery Pack"), "MP_Hat_Closed_909.wav", 4800, 0.5f, false);
        const auto longKick = writeTestSample (packs.getChildFile ("Mystery Pack"), "Kick_Long.wav", 48000 * 6, 0.5f, false);

        // Une fausse base Splice (colonnes de l'app)
        const auto dbFile = dir.getChildFile ("sounds.db");
        {
            sqlite3* db = nullptr;
            sqlite3_open (dbFile.getFullPathName().toRawUTF8(), &db);
            exec (db, "CREATE TABLE samples (id INTEGER PRIMARY KEY, local_path TEXT, attr_hash TEXT, dir TEXT, audio_key TEXT, "
                      "bpm INTEGER, chord_type TEXT, duration INTEGER, file_hash TEXT, sas_id TEXT, filename TEXT, genre TEXT, "
                      "pack_uuid TEXT, sample_type TEXT, tags TEXT, popularity INTEGER, purchased_at INTEGER, "
                      "last_modified_at INTEGER, waveform_url TEXT, provider_name TEXT)");
            exec (db, "CREATE TABLE packs (uuid TEXT, name TEXT)");
            exec (db, "INSERT INTO packs VALUES ('p1', 'Night Drive')");
            exec (db, "INSERT INTO samples (local_path, filename, genre, pack_uuid, sample_type, tags, provider_name) VALUES ('"
                      + kickSplice.getFullPathName() + "', 'ND_Hit_01.wav', 'techno', 'p1', 'oneshot', 'drums,kicks,techno,punchy', 'Label X')");
            exec (db, "INSERT INTO samples (local_path, filename, genre, pack_uuid, sample_type, tags, provider_name) VALUES ('"
                      + loopSplice.getFullPathName() + "', 'ND_Kick_Loop_01.wav', 'techno', 'p1', 'loop', 'drums,kicks,techno', 'Label X')");
            sqlite3_close (db);
        }

        beginTest ("lecture de sounds.db");
        SpliceIndex index;
        juce::String error;
        expect (index.load (dbFile, error), error);
        expectEquals (index.size(), 2);
        const auto* info = index.find (kickSplice);
        expect (info != nullptr);
        if (info != nullptr)
        {
            expect (info->tags.contains ("kicks"));
            expectEquals (info->genre, juce::String ("techno"));
            expectEquals (info->pack, juce::String ("Night Drive"));
            expectEquals (info->sampleType, juce::String ("oneshot"));
        }
        expect (index.find (juce::File ("/ailleurs/ND_Hit_01.wav")) != nullptr, "retrouve par nom de fichier");

        beginTest ("analyse : tags Splice, styles, boucles et sons trop longs exclus");
        const auto dataDir = dir.getChildFile ("data");
        {
            SampleDatabase db (dataDir, false);
            db.removeFolder (juce::File());
            for (auto& f : db.getFolders())
                db.removeFolder (f);
            db.getSettings().setValue ("folders", splice.getFullPathName());
            db.addFolder (splice);
            db.setSpliceDatabase (dbFile);
            db.scanNow();

            const auto st = db.getStats();
            expectEquals (st.total, 3);
            expectEquals (st.fromSplice, 1);
            expectEquals (st.perCategory[catKick], 1);
            expectEquals (st.perCategory[catClap], 1);
            expectEquals (st.perCategory[catHat], 1);

            SampleEntry e;
            expect (db.getEntry (kickSplice, e));
            expectEquals (e.category, (int) catKick);       // "ND_Hit_01" : seule Splice sait que c'est un kick
            expect (e.styles == juce::StringArray { "techno" });
            expect (e.tags.contains ("punchy"));
            expectEquals (e.source, juce::String ("splice"));
            expectEquals (e.pack, juce::String ("Night Drive"));

            expect (db.getEntry (clapNamed, e));
            expect (e.styles == juce::StringArray { "trap" });   // deduit du nom de la banque
            expectEquals (e.pack, juce::String ("Trap Essentials"));

            expect (! db.getEntry (loopSplice, e), "boucle Splice exclue");
            expect (! db.getEntry (longKick, e), "son trop long exclu");

            expectEquals (db.getFiles (catKick, "techno").size(), 1);
            expectEquals (db.getFiles (catKick, "trap").size(), 0);
            expectEquals (db.getFiles (catHat, {}, "909").size(), 1);
            expectEquals (db.getFiles (catHat, {}, "909 open").size(), 0);
            expect (db.getStyles (catKick).front().first == "techno");
            const auto families = db.getStyleFamilies (catKick);
            expect (! families.empty() && families.front().family == "House / Techno");
            expectEquals (db.getFiles (catKick, familyFilter ("House / Techno")).size(), 1);
            expectEquals (db.getFiles (catKick, familyFilter ("Hip Hop / R&B")).size(), 0);
            expectEquals (db.getFiles (catKick, "trap|techno").size(), 1);   // OU : le kick techno passe
            expectEquals (db.getFiles (catKick, "trap|drill").size(), 0);

            beginTest ("styles donnes par Claude pour les banques sans style");
            expect (db.getPacksWithoutStyle() == juce::StringArray { "Mystery Pack" });
            db.setPackStyles ({ { "Mystery Pack", { "house" } } });
            expectEquals (db.getFiles (catHat, "house").size(), 1);
            expect (db.getPacksWithoutStyle().isEmpty());
            db.getSettings().saveIfNeeded();
        }

        beginTest ("cache : la base est disponible au demarrage sans rescanner");
        {
            SampleDatabase db (dataDir, false);
            expectEquals (db.getStats().total, 3);
            expectEquals (db.getFiles (catHat, "house").size(), 1);
        }
        dir.deleteRecursively();
    }
};

class ClaudeTests : public juce::UnitTest
{
public:
    ClaudeTests() : juce::UnitTest ("Styles par Claude (sans reseau)") {}

    void runTest() override
    {
        beginTest ("requete");
        const auto body = juce::JSON::parse (buildPackStylesRequest ({ "Night Drive", "Mystery" }, defaultClaudeModel, true));
        expectEquals (body["model"].toString(), juce::String (defaultClaudeModel));
        expectEquals (body["output_config"]["format"]["type"].toString(), juce::String ("json_schema"));
        expectEquals (body["fallbacks"].toString(), juce::String ("default"));
        expect (body["messages"][0]["content"].toString().contains ("- Night Drive"));
        expect (! juce::JSON::parse (buildPackStylesRequest ({ "A" }, defaultClaudeModel, false)).hasProperty ("fallbacks"));

        beginTest ("reponse");
        const juce::String answer = R"({"packs":[{"name":"Night Drive","styles":["techno","Tech House"]},{"name":"Mystery","styles":[]},{"name":"Autre","styles":["trap"]}]})";
        auto* block = new juce::DynamicObject();
        block->setProperty ("type", "text");
        block->setProperty ("text", answer);
        auto* response = new juce::DynamicObject();
        response->setProperty ("stop_reason", "end_turn");
        response->setProperty ("content", juce::Array<juce::var> { juce::var (block) });
        const auto r = parsePackStylesResponse (200, juce::JSON::toString (juce::var (response)), { "Night Drive", "Mystery" });
        expect (r.ok, r.error);
        expect (r.styles.at ("Night Drive") == juce::StringArray { "techno", "tech house" });
        expect (r.styles.at ("Mystery").isEmpty());
        expect (r.styles.find ("Autre") == r.styles.end(), "banque non demandee ignoree");

        beginTest ("erreurs");
        expect (! parsePackStylesResponse (401, R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"}})", {}).ok);
        expect (! parsePackStylesResponse (200, R"({"stop_reason":"refusal","content":[]})", {}).ok);
        expect (! askClaudeForPackStyles ("", defaultClaudeModel, { "A" }).ok);
    }
};

class ExportTests : public juce::UnitTest
{
public:
    ExportTests() : juce::UnitTest ("Export") {}

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("dovaky-export");
        dir.createDirectory();
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        beginTest ("boucle audio : longueur exacte et queue rebouclee");
        LaneExport lane;
        lane.name = "Kick";
        lane.sample = SampleData::load (writeTestSample (dir, "long.wav", 12000, 0.5f, false), formats);
        expect (lane.sample != nullptr);
        lane.steps[63] = stepOn;                  // derniere double-croche : beat 15.75
        const auto loop = renderLoop (lane, 0.0f, 120.0, 48000.0);
        expectEquals (loop.getNumSamples(), 384000);  // 16 temps a 120 BPM, 48 kHz
        expectWithinAbsoluteError (loop.getSample (0, 1000), 0.5f, 1e-4f);   // queue revenue au debut
        expectWithinAbsoluteError (loop.getSample (0, 380000), 0.5f, 1e-4f);
        expectWithinAbsoluteError (loop.getSample (0, 100000), 0.0f, 1e-6f);

        beginTest ("exportBeat : fichiers + demande pour Ableton");
        ExportRequest req;
        req.bpm = 128.0;
        req.sampleRate = 48000.0;
        req.exportRoot = dir.getChildFile ("Exports");
        req.jobsDir = dir.getChildFile ("Jobs");
        const auto preset = defaultPattern();
        for (int l = 0; l < 3; ++l)
        {
            auto& out = req.lanes[(size_t) l];
            out.name = categoryInfo (defaultLaneCategory (l)).name;
            out.steps = preset[(size_t) l];
            out.sample = SampleData::load (writeTestSample (dir, out.name + "_src.wav", 2000, 1.0f, true), formats);
        }
        req.lanes[2].muted = true;

        const auto res = exportBeat (req);
        expect (res.ok, res.error);
        expectEquals (res.numTracks, 2);
        expectEquals (res.midiFiles.size(), 2);
        expectEquals (res.loopFiles.size(), 2);
        expectEquals (res.sampleFiles.size(), 2);
        expect (res.jobFile.existsAsFile());
        expect (! res.jobFile.withFileExtension ("tmp").exists());

        const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
        expectEquals ((double) job["bpm"], 128.0);
        expectEquals (job["tracks"].size(), 2);
        expectEquals (job["tracks"][0]["name"].toString(), juce::String ("Kick"));
        expectEquals (job["tracks"][0]["notes"].size(), 16);   // 4 kicks x 4 mesures
        expect (juce::File (job["tracks"][0]["sample"].toString()).existsAsFile());

        beginTest ("fichier MIDI relu");
        juce::MidiFile midi;
        juce::FileInputStream in (res.midiFiles[0]);
        expect (midi.readFrom (in));
        int noteOns = 0;
        double lastBeat = -1.0;
        for (auto* e : *midi.getTrack (0))
            if (e->message.isNoteOn())
            {
                ++noteOns;
                lastBeat = e->message.getTimeStamp() / midi.getTimeFormat();
                expectEquals (e->message.getNoteNumber(), simplerRootNote);
            }
        expectEquals (noteOns, 16);
        expectWithinAbsoluteError (lastBeat, 15.0, 1e-9);

        beginTest ("build-up : roulement qui accelere, kick coupe avant le drop");
        {
            LaneExport snare;
            snare.category = catSnare;
            const auto roll = buildUpNotes (snare, BuildUpRole::roll, 0.0f, 4, 8);   // 32 temps
            // 8 noires + 16 croches + 32 doubles + 64 triples croches
            expectEquals ((int) roll.size(), 8 + 16 + 32 + 64);
            expectWithinAbsoluteError (roll.back().startBeats, 32.0 - 0.125, 1e-9);
            expect (roll.front().velocity < 50 && roll.back().velocity > 120);
            for (size_t i = 1; i < roll.size(); ++i)
            {
                expect (roll[i].velocity >= roll[i - 1].velocity);
                expect (roll[i].startBeats > roll[i - 1].startBeats);
            }

            LaneExport kick;
            kick.category = catKick;
            kick.steps = defaultPattern()[0];
            const auto cut = buildUpNotes (kick, BuildUpRole::cut, 0.0f, 4, 8);
            const auto kept = buildUpNotes (kick, BuildUpRole::keep, 0.0f, 4, 8);
            expectEquals ((int) kept.size(), 32);                 // la boucle de 4 mesures jouee 2 fois
            expectEquals ((int) cut.size(), 28);                  // silence sur la derniere mesure
            for (const auto& n : cut)
                expect (n.startBeats < 28.0);
            const auto shortCut = buildUpNotes (kick, BuildUpRole::cut, 0.0f, 4, 4);
            expectEquals ((int) shortCut.size(), 14);             // 4 mesures : seulement 2 temps de silence

            expectEquals (buildUpBarsForChoice (0), 4);
            expectEquals (buildUpBarsForChoice (1), 8);
            expectEquals (buildUpBarsForChoice (2), 16);
        }

        beginTest ("build-up : demande pour Ableton");
        {
            ExportRequest up = req;
            up.exportRoot = dir.getChildFile ("ExportsBuildUp");
            up.lanes[2].muted = false;
            for (int l = 0; l < numLanes; ++l)
                up.lanes[(size_t) l].category = defaultLaneCategory (l);
            // une caisse claire sans aucun coup : elle sert quand meme au roulement
            up.lanes[4].name = "Snare";
            up.lanes[4].sample = req.lanes[0].sample;
            up.buildupBars = 16;
            expectEquals (pickRollLane (up), 4);

            const auto res = exportBeat (up);
            expect (res.ok, res.error);
            expect (res.folder.getFileName().startsWith ("Build-up "));
            expect (res.folder.getFileName().contains ("16 mesures"));
            expectEquals (res.numTracks, 4);
            expectEquals (res.loopFiles.size(), 0);
            expect (res.midiFiles[0].getFileName().contains ("(build-up)"));

            const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
            expectEquals ((double) job["lengthBeats"], 64.0);
            expectEquals ((int) job["buildup"]["bars"], 16);
            expectEquals (job["buildup"]["effects"].size(), 4);
            juce::StringArray roles;
            for (int i = 0; i < job["tracks"].size(); ++i)
                roles.add (job["tracks"][i]["name"].toString() + "=" + job["tracks"][i]["buildupRole"].toString());
            expectEquals (roles.joinIntoString (","), juce::String ("Kick=cut,Clap=keep,Hat=keep,Snare=roll"));
            expectEquals (job["tracks"][3]["notes"].size(), 16 + 32 + 64 + 128);

            // sans caisse claire, le clap fait le roulement
            ExportRequest noSnare = up;
            noSnare.lanes[4].sample = nullptr;
            expectEquals (pickRollLane (noSnare), 1);
            expect (buildUpRole (noSnare, 1) == BuildUpRole::roll);
            expect (buildUpRole (noSnare, 0) == BuildUpRole::cut);
            expect (buildUpRole (noSnare, 2) == BuildUpRole::keep);
        }

        beginTest ("pistes liees : demande de mise a jour, liens relus et sauvegardes");
        {
            ExportRequest linked = req;
            linked.exportRoot = dir.getChildFile ("ExportsLinked");
            linked.lanes[0].linkTrack = "Kick";
            linked.lanes[0].linkSample = "Kick - old.wav";
            linked.updateLinked = true;
            const auto res = exportBeat (linked);
            expect (res.ok, res.error);
            const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
            expectEquals (job["mode"].toString(), juce::String ("update"));
            expectEquals (job["tracks"][0]["link"]["track"].toString(), juce::String ("Kick"));
            expectEquals (job["tracks"][0]["link"]["sample"].toString(), juce::String ("Kick - old.wav"));
            expect (! job["tracks"][0]["link"].hasProperty ("sampler") && ! job["tracks"][0]["link"].hasProperty ("state"), "lien d'avant");
            expectEquals ((int) job["tracks"][1]["lane"], 1);
            expect (! job["tracks"][1].hasProperty ("link"));

            linked.updateLinked = false;   // "Créer de nouvelles pistes" : aucun lien envoye
            linked.exportRoot = dir.getChildFile ("ExportsLinked2");
            const auto fresh = juce::JSON::parse (exportBeat (linked).jobFile.loadFileAsString());
            expectEquals (fresh["mode"].toString(), juce::String ("new"));
            expect (! fresh["tracks"][0].hasProperty ("link"));

            DovakyBeatProcessor proc;
            expect (! proc.hasLinks());
            proc.applyLinksFromResult (juce::JSON::parse (R"({"ok": true, "tracks": [
                {"lane": 0, "name": "Kick", "sample": "Kick - a.wav"}, {"lane": 2, "name": "Hat", "sample": "Hat - b.wav"}]})"));
            expect (proc.getLinkedTrackNames() == juce::StringArray { "Kick", "Hat" });
            juce::MemoryBlock state;
            proc.getStateInformation (state);
            DovakyBeatProcessor restored;
            restored.setStateInformation (state.getData(), (int) state.getSize());
            expect (restored.getLinkedTrackNames() == juce::StringArray { "Kick", "Hat" });
            restored.unlinkAll();
            expect (! restored.hasLinks());

            // Dovaky Sampler : son identifiant et ce qui a ete exporte sont retenus, et renvoyes au prochain Update
            {
                auto lane = linked;
                lane.exportRoot = dir.getChildFile ("ExportsLinked3");
                lane.updateLinked = true;
                lane.lanes[0].useSampler = true;
                const auto sent = juce::JSON::parse (exportBeat (lane).jobFile.loadFileAsString())["tracks"][0]["state"];
                expectEquals (sent["source"].toString(), lane.lanes[0].sample->file.getFullPathName());
                expectWithinAbsoluteError ((double) sent["volume"], (double) (lane.lanes[0].volumeDb + lane.lanes[0].gainDb), 0.006);
                auto* track = new juce::DynamicObject();
                track->setProperty ("lane", 0);
                track->setProperty ("name", "Kick");
                track->setProperty ("sample", "Kick - a.wav");
                track->setProperty ("sampler", "uid-1");
                track->setProperty ("state", sent);
                auto* answer = new juce::DynamicObject();
                answer->setProperty ("tracks", juce::Array<juce::var> { juce::var (track) });
                proc.applyLinksFromResult (juce::var (answer));
                juce::MemoryBlock saved;
                proc.getStateInformation (saved);
                DovakyBeatProcessor again;
                again.setStateInformation (saved.getData(), (int) saved.getSize());
                const auto out = again.makeLaneExport (0);
                expectEquals (out.linkSampler, juce::String ("uid-1"));
                lane.lanes[0].linkSampler = out.linkSampler;
                lane.lanes[0].linkState = out.linkState;
                lane.exportRoot = dir.getChildFile ("ExportsLinked4");
                const auto next = juce::JSON::parse (exportBeat (lane).jobFile.loadFileAsString())["tracks"][0];
                expectEquals (next["link"]["sampler"].toString(), juce::String ("uid-1"));
                expectEquals (juce::JSON::toString (next["link"]["state"]), juce::JSON::toString (next["state"]), "rien n'a change : meme etat");
            }

            // Par defaut, l'export se fait avec des Dovaky Sampler ; le choix Simpler est garde dans le projet
            for (int l = 0; l < numLanes; ++l)
                expect (proc.isUseSampler (l), "Dovaky Sampler par defaut");
            proc.setUseSampler (1, false);
            juce::MemoryBlock withSimpler;
            proc.getStateInformation (withSimpler);
            DovakyBeatProcessor reopened;
            reopened.setStateInformation (withSimpler.getData(), (int) withSimpler.getSize());
            expect (reopened.isUseSampler (0) && ! reopened.isUseSampler (1));
        }

        beginTest ("rien a exporter");
        ExportRequest empty;
        empty.exportRoot = dir.getChildFile ("Exports2");
        const auto none = exportBeat (empty);
        expect (! none.ok);

        dir.deleteRecursively();
    }
};

class SequencerTests : public juce::UnitTest
{
public:
    SequencerTests() : juce::UnitTest ("Sequenceur cale sur l'hote") {}

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("dovaky-seq");
        dir.createDirectory();
        const auto impulse = writeTestSample (dir, "impulse.wav", 64, 1.0f, true);

        beginTest ("chargement");
        DovakyBeatProcessor proc;
        exactLevels (proc);   // niveaux exacts
        FakeHead head;
        proc.setPlayHead (&head);
        proc.prepareToPlay (48000.0, 512);
        expect (proc.loadSample (0, impulse));

        auto render = [&] (int totalSamples, int blockSize)
        {
            juce::AudioBuffer<float> out (2, totalSamples), block (2, blockSize);
            out.clear();
            juce::MidiBuffer midi;
            const double samplesPerBeat = 48000.0 * 60.0 / head.bpm;
            for (int pos = 0; pos < totalSamples; pos += blockSize)
            {
                const int n = juce::jmin (blockSize, totalSamples - pos);
                block.setSize (2, n, false, false, true);
                head.ppq = pos / samplesPerBeat;
                proc.processBlock (block, midi);
                for (int ch = 0; ch < 2; ++ch)
                    out.copyFrom (ch, pos, block, ch, 0, n);
            }
            return out;
        };

        Pattern p {};
        for (int s = 0; s < numSteps; s += 4)
            p[0][(size_t) s] = s % 16 == 4 ? (uint8_t) 64 : stepOn;   // 2e temps : ghost note
        proc.setPattern (p);

        beginTest ("kick sur chaque temps, a l'echantillon pres, blocs de 512");
        auto out = render (96000, 512);              // 1 mesure a 120 BPM
        auto hits = onsets (out);
        expectEquals ((int) hits.size(), 4);
        if (hits.size() == 4)
        {
            const int expected[] = { 0, 24000, 48000, 72000 };
            for (int i = 0; i < 4; ++i)
                expectEquals (hits[(size_t) i].first, expected[i]);
            expectWithinAbsoluteError (hits[0].second, 1.0f, 1e-4f);              // velocite max par defaut
            expectWithinAbsoluteError (hits[1].second, 64.0f / 127.0f, 1e-4f);    // velocite 64 : moitie du niveau
        }

        beginTest ("volumes de depart : kick et clap -3 dB, hats -6 dB");
        {
            DovakyBeatProcessor fresh;
            const float expected[] = { -3.0f, -3.0f, -6.0f, -6.0f, 0.0f, 0.0f, 0.0f };
            for (int l = 0; l < numLanes; ++l)
                expectWithinAbsoluteError (fresh.apvts.getRawParameterValue (DovakyBeatProcessor::paramId (l, "vol"))->load(),
                                           expected[l], 0.001f);
        }

        beginTest ("tailles de bloc irregulieres : aucun coup double ni manque");
        head.ppq = 0;
        proc.prepareToPlay (48000.0, 333);
        out = render (96000, 333);
        expectEquals ((int) onsets (out).size(), 4);

        beginTest ("swing a 100 % : double-croche paire en triolet");
        Pattern sw {};
        sw[0][1] = stepOn;
        proc.setPattern (sw);
        auto* swing = proc.apvts.getParameter ("swing");
        swing->setValueNotifyingHost (1.0f);
        proc.prepareToPlay (48000.0, 512);
        out = render (24000, 512);
        hits = onsets (out);
        expectEquals ((int) hits.size(), 1);
        if (! hits.empty())
            expectEquals (hits[0].first, 8000);      // (0.25 + 0.25/3) temps = 1/3 temps
        swing->setValueNotifyingHost (0.0f);

        beginTest ("mute et transport arrete");
        proc.setPattern (p);
        proc.apvts.getParameter ("l1_mute")->setValueNotifyingHost (1.0f);
        proc.prepareToPlay (48000.0, 512);
        expectEquals ((int) onsets (render (48000, 512)).size(), 0);
        proc.apvts.getParameter ("l1_mute")->setValueNotifyingHost (0.0f);

        // Solo : une autre piste en solo coupe le kick ; le kick en solo joue
        proc.apvts.getParameter ("l2_solo")->setValueNotifyingHost (1.0f);
        expectEquals ((int) onsets (render (48000, 512)).size(), 0);
        proc.apvts.getParameter ("l1_solo")->setValueNotifyingHost (1.0f);
        expectEquals ((int) onsets (render (48000, 512)).size(), 2);
        proc.apvts.getParameter ("l1_solo")->setValueNotifyingHost (0.0f);
        proc.apvts.getParameter ("l2_solo")->setValueNotifyingHost (0.0f);
        head.playing = false;
        expectEquals ((int) onsets (render (48000, 512)).size(), 0);
        head.playing = true;

        beginTest ("entree MIDI : C1 + n declenche la piste n+1");
        proc.setPattern (Pattern {});
        proc.loadSample (3, impulse);
        {
            head.playing = false;
            juce::AudioBuffer<float> block (2, 512);
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, firstLaneMidiNote + 3, (juce::uint8) 127), 100);
            proc.processBlock (block, midi);
            const auto h = onsets (block);
            expectEquals ((int) h.size(), 1);
            if (! h.empty())
                expectEquals (h[0].first, 100);
            head.playing = true;
        }

        beginTest ("categories des pistes et sauvegarde / rechargement de l'etat");
        expectEquals (proc.getCategory (0), (int) catKick);
        expectEquals (proc.getCategory (3), (int) catOpenHat);
        proc.setStyle (2, "techno");
        proc.setPattern (p);
        juce::MemoryBlock state;
        proc.getStateInformation (state);
        DovakyBeatProcessor other;
        other.setStateInformation (state.getData(), (int) state.getSize());
        expect (other.getPattern() == proc.getPattern());
        expect (other.getSampleFile (0) == impulse);
        expectEquals (other.getStyle (2), juce::String ("techno"));
        expectEquals (other.getCategory (5), (int) catPerc);

        beginTest ("la lecture revient sur le pas qui vient de jouer : il rejoue");
        {
            proc.setPattern (Pattern {});
            proc.setStep (0, 0, stepOn);
            head.bpm = 120.0;
            head.playing = true;
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> block (2, 512);
            for (int turn = 0; turn < 3; ++turn)
            {
                float peak = 0.0f;
                for (int b = 0; b < 4; ++b)   // moins d'un pas, puis retour au debut
                {
                    head.ppq = b * 512 / 24000.0;
                    proc.processBlock (block, midi);
                    peak = juce::jmax (peak, block.getMagnitude (0, 512));
                }
                expectGreaterThan (peak, 0.1f, "tour " + juce::String (turn));
            }
        }
        proc.setPlayHead (nullptr);
        dir.deleteRecursively();
    }
};

static ClassifierTests classifierTests;
static PatternTests patternTests;
static SpliceAndDatabaseTests spliceAndDatabaseTests;
static ClaudeTests claudeTests;
static ExportTests exportTests;
static SequencerTests sequencerTests;

class LoopAndShapeTests : public juce::UnitTest
{
public:
    LoopAndShapeTests() : juce::UnitTest ("Boucle 1/2/4 mesures, hats, duree et fondu") {}

    static void setParam (DovakyBeatProcessor& proc, const juce::String& id, float value)
    {
        auto* param = proc.apvts.getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("dovaky-shape");
        dir.createDirectory();
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        beginTest ("forme d'un son");
        auto beats = [] (double b, float fade = 0.0f) { ShapeSettings st; st.lengthBeats = b; st.fadePercent = fade; return st; };
        auto sh = makeVoiceShape (beats (0.5), 120.0, 48000.0, 48000.0, 48000, 1.0);
        expectEquals (sh.length, 12000);                 // 1/2 temps a 120 BPM
        expectEquals (sh.fade, 144);                     // 3 ms anti-clic
        expect (! makeVoiceShape (ShapeSettings {}, 120.0, 48000.0, 48000.0, 1000, 1.0).changesSound());
        expect (! makeVoiceShape (beats (2.0), 120.0, 48000.0, 48000.0, 1000, 1.0).isActive(), "plus long que le sample : entier");
        sh = makeVoiceShape (beats (0.0, 50.0f), 120.0, 48000.0, 48000.0, 1000, 1.0);
        expectEquals (sh.length, 1000);
        expectEquals (sh.fade, 500);
        expectEquals (juce::String (lengthChoiceName (fullLengthChoice)), juce::String ("Full"));
        expectEquals (juce::String (lengthChoiceName (freeLengthChoice)), juce::String ("Free"));
        expectEquals (lengthChoiceBeats (3), 0.5);
        expectEquals (juce::String (lengthChoiceName (0)), juce::String ("1/32"));
        expectEquals (lengthChoiceBeats (0), 0.125);
        expectEquals (lengthChoiceBeats (1), 0.25);

        beginTest ("debut decale, duree libre en ms, courbes de fondu");
        {
            ShapeSettings st;
            st.startMs = 100.0;                          // saute l'attaque : 4800 echantillons
            sh = makeVoiceShape (st, 120.0, 48000.0, 48000.0, 48000, 1.0);
            expectEquals (sh.start, 4800);
            expect (sh.changesSound() && ! sh.isActive());
            st.lengthMs = 50.0;                          // 50 ms = 2400 echantillons
            sh = makeVoiceShape (st, 120.0, 48000.0, 48000.0, 48000, 1.0);
            expectEquals (sh.length, 2400);
            st.startMs = 990.0;                          // il ne reste que 10 ms : on joue jusqu'a la fin
            expect (! makeVoiceShape (st, 120.0, 48000.0, 48000.0, 48000, 1.0).isActive());
            sh = makeVoiceShape (beats (0.5), 120.0, 48000.0, 48000.0, 48000, 2.0);   // transpose d'une octave
            expectEquals (sh.length, 12000, "la duree calee sur le tempo ne depend pas du pitch");

            expectWithinAbsoluteError (fadeCurveGain (curveLinear, 0.5f), 0.5f, 1e-6f);
            expectWithinAbsoluteError (fadeCurveGain (curveFast, 0.5f), 0.125f, 1e-6f);
            expectWithinAbsoluteError (fadeCurveGain (curveSlow, 0.5f), 0.875f, 1e-6f);
            expectEquals (fadeCurveGain (curveFast, 1.0f), 1.0f);
            expectEquals (fadeCurveGain (curveSlow, 0.0f), 0.0f);
            expectWithinAbsoluteError (fadeCurveGain (-0.5f, 0.5f), 0.25f, 1e-6f);   // courbe libre : x^2
            expectWithinAbsoluteError (fadeCurveGain (0.5f, 0.5f), 0.75f, 1e-6f);    // 1 - (1-x)^2
            expect (ShapeSettings {}.isNeutral());
            expect (! st.isNeutral());
        }

        beginTest ("editeur de forme : valeurs de note");
        expectEquals (noteValueLabel (2), juce::String ("1/16"));
        expectEquals (noteValueLabel (6), juce::String ("3/16"));
        expectEquals (noteValueLabel (8), juce::String ("1/4"));
        expectEquals (noteValueLabel (32), juce::String ("1 bar"));
        expectEquals (noteValueLabel (64), juce::String ("2 bars"));
        expectEquals (ShapeWaveView::nearestTempoChoice (0.13), 0);   // 1/32
        expectEquals (ShapeWaveView::nearestTempoChoice (0.26), 1);   // 1/16
        expectEquals (ShapeWaveView::nearestTempoChoice (1.1), 5);    // 1/4
        expectEquals (ShapeWaveView::nearestTempoChoice (9.0), 7);    // 1 bar

        beginTest ("attaque");
        {
            ShapeSettings st;
            st.attackMs = 10.0;                          // 480 echantillons
            expect (! st.isNeutral());
            sh = makeVoiceShape (st, 120.0, 48000.0, 48000.0, 48000, 1.0);
            expectEquals (sh.fadeIn, 480);
            expect (sh.changesSound());
            st.lengthMs = 5.0;                           // attaque plus longue que le son : bornee
            sh = makeVoiceShape (st, 120.0, 48000.0, 48000.0, 48000, 1.0);
            expect (sh.fadeIn <= sh.length);

            LaneExport lane;
            auto data = new SampleData();
            data->sampleRate = 48000.0;
            data->buffer.setSize (1, 4800);
            for (int i = 0; i < 4800; ++i)
                data->buffer.setSample (0, i, 1.0f);
            lane.sample = data;
            lane.shape.attackMs = 10.0;
            const auto simpler = simplerSettings (lane, 120.0);   // Fade In du Simpler
            expectWithinAbsoluteError (simpler.attackMs, 10.0, 0.05);
            expectEquals (simpler.startFrame, 0);
            expectEquals (simpler.endFrame, -1);
            expectEquals (simpler.fadeOutMs, 0.0);
        }

        beginTest ("reglages du Simpler : debut, fin, fondu, hauteur (le sample reste d'origine)");
        {
            LaneExport lane;
            auto data = new SampleData();
            data->sampleRate = 48000.0;
            data->buffer.setSize (1, 48000);
            lane.sample = data;
            auto st = simplerSettings (lane, 120.0);
            expect (! st.slicing);
            expectEquals (st.startFrame, 0);
            expectEquals (st.endFrame, -1);               // sample entier
            expectEquals (st.fadeOutMs, 0.0);
            expectEquals (st.transpose, 0.0f);

            lane.shape.startMs = 250.0;
            lane.shape.lengthMs = 100.0;
            lane.shape.fadePercent = 50.0f;
            lane.shape.curve = curveFast;
            st = simplerSettings (lane, 120.0);
            expectEquals (st.startFrame, 12000);          // commence a 250 ms
            expectEquals (st.endFrame, 12000 + 4800);     // 100 ms plus loin
            expectWithinAbsoluteError (st.fadeOutMs, 25.0, 0.05);   // fondu rapide (x^3) = fondu lineaire 2 fois plus court
            expectEquals (st.curve, curveFast);
            expectWithinAbsoluteError (linearFadeEquivalent (curveLinear), 1.0, 1.0e-9);
            expectWithinAbsoluteError (linearFadeEquivalent (curveSlow), 1.5, 1.0e-9);

            lane.pitchSemitones = 12;                     // une octave plus haut : 100 ms entendues = 200 ms de sample
            lane.tuneSemitones = -0.5f;                   // accordage : dans le Simpler
            st = simplerSettings (lane, 120.0);
            expectWithinAbsoluteError (st.endFrame, 12000 + (int) std::round (4800 * pitchToRatio (11.5f)), 1);
            expectEquals (st.transpose, 11.5f);           // PITCH + accordage : dans le Simpler
            expectWithinAbsoluteError (st.fadeOutMs, 25.0, 0.05);   // les fondus restent en temps entendu
        }

        beginTest ("duree et fondu dans le plugin (kick qui s'arrete a la moitie du temps)");
        {
            DovakyBeatProcessor proc;
            exactLevels (proc);   // niveaux exacts
            FakeHead head;
            head.playing = false;
            proc.setPlayHead (&head);
            proc.prepareToPlay (48000.0, 512);
            expect (proc.loadSample (0, writeTestSample (dir, "long.wav", 48000, 0.5f, false)));
            setParam (proc, "l1_len", 3.0f);              // 1/2 temps

            auto hit = [&]
            {
                juce::AudioBuffer<float> out (2, 24000);
                juce::MidiBuffer midi;
                midi.addEvent (juce::MidiMessage::noteOn (1, firstLaneMidiNote, (juce::uint8) 127), 0);
                proc.processBlock (out, midi);
                return out;
            };
            auto out = hit();
            expectWithinAbsoluteError (out.getSample (0, 6000), 0.5f, 1e-3f);
            expectWithinAbsoluteError (out.getSample (0, 11800), 0.5f, 1e-3f);
            expectWithinAbsoluteError (out.getSample (0, 12100), 0.0f, 1e-6f);   // coupe apres 12000

            setParam (proc, "l1_fade", 50.0f);
            out = hit();
            expectWithinAbsoluteError (out.getSample (0, 3000), 0.5f, 1e-3f);
            expectWithinAbsoluteError (out.getSample (0, 9000), 0.25f, 1e-3f);   // milieu du fondu
            expectWithinAbsoluteError (out.getSample (0, 12100), 0.0f, 1e-6f);

            setParam (proc, "l1_fcurve", 100.0f);
            out = hit();
            expectWithinAbsoluteError (out.getSample (0, 9000), 0.5f * 0.875f, 1e-3f);   // courbe lente : tient plus longtemps

            setParam (proc, "l1_len", (float) freeLengthChoice);
            setParam (proc, "l1_lenms", 100.0f);
            setParam (proc, "l1_fade", 0.0f);
            out = hit();
            expectWithinAbsoluteError (out.getSample (0, 4000), 0.5f, 1e-3f);
            expectWithinAbsoluteError (out.getSample (0, 4900), 0.0f, 1e-6f);   // 100 ms = 4800 echantillons

            setParam (proc, "l1_start", 990.0f);             // il ne reste que 10 ms du sample
            out = hit();
            expectWithinAbsoluteError (out.getSample (0, 100), 0.5f, 1e-3f);
            expectWithinAbsoluteError (out.getSample (0, 600), 0.0f, 1e-6f);
            setParam (proc, "l1_start", 0.0f);
            setParam (proc, "l1_attack", 10.0f);             // 10 ms = 480 echantillons
            out = hit();
            expect (out.getSample (0, 0) < 0.01f, "l'attaque part du silence");
            expectWithinAbsoluteError (out.getSample (0, 240), 0.25f, 0.01f);
            expectWithinAbsoluteError (out.getSample (0, 1000), 0.5f, 1e-3f);
            setParam (proc, "l1_attack", 0.0f);
            setParam (proc, "l1_start", 990.0f);

            const auto st = proc.getShapeSettings (0);
            expectWithinAbsoluteError (st.startMs, 990.0, 0.5);
            expectWithinAbsoluteError (st.lengthMs, 100.0, 0.5);
            expectWithinAbsoluteError (st.curve, curveSlow, 1e-6f);
        }

        beginTest ("boucle sur 1 mesure / 4 mesures");
        {
            DovakyBeatProcessor proc;
            exactLevels (proc);   // niveaux exacts
            FakeHead head;
            proc.setPlayHead (&head);
            proc.prepareToPlay (48000.0, 512);
            expect (proc.loadSample (0, writeTestSample (dir, "impulse.wav", 64, 1.0f, true)));
            Pattern p {};
            p[0][0] = stepOn;                             // un seul coup, au debut de la mesure 1
            proc.setPattern (p);

            auto render = [&]
            {
                juce::AudioBuffer<float> out (2, 192000), block (2, 512);   // 2 mesures a 120 BPM
                out.clear();
                juce::MidiBuffer midi;
                for (int pos = 0; pos < 192000; pos += 512)
                {
                    head.ppq = pos / 24000.0;
                    proc.processBlock (block, midi);
                    out.copyFrom (0, pos, block, 0, 0, 512);
                }
                return onsets (out);
            };

            expectEquals (proc.getPatternBars(), 1, "1 mesure par defaut");
            setParam (proc, "length", 2.0f);              // 4 mesures
            expectEquals (proc.getPatternBars(), 4);
            expectEquals ((int) render().size(), 1);
            setParam (proc, "length", 0.0f);              // 1 mesure
            expectEquals (proc.getPatternBars(), 1);
            proc.prepareToPlay (48000.0, 512);
            const auto hits = render();
            expectEquals ((int) hits.size(), 2);
            if (hits.size() == 2)
                expectEquals (hits[1].first, 96000);
            setParam (proc, "length", 1.0f);
            expectEquals (proc.getPatternBars(), 2);
        }

        beginTest ("export sur 1 mesure avec un son raccourci");
        {
            ExportRequest req;
            req.bpm = 120.0;
            req.sampleRate = 48000.0;
            req.bars = 1;
            req.exportRoot = dir.getChildFile ("Exports");
            req.jobsDir = dir.getChildFile ("Jobs");
            auto& kick = req.lanes[0];
            kick.name = "Kick";
            kick.sample = SampleData::load (writeTestSample (dir, "kick_long.wav", 48000, 0.5f, false), formats);
            kick.shape.lengthBeats = 0.5;
            for (int s = 0; s < 16; s += 4) kick.steps[(size_t) s] = stepOn;
            req.lanes[1].name = "Clap";
            req.lanes[1].steps[20] = stepOn;              // mesure 2 seulement : hors boucle d'1 mesure

            const auto res = exportBeat (req);
            expect (res.ok, res.error);
            expectEquals (res.numTracks, 1);
            expectEquals (res.sampleFiles[0].getFileName(), juce::String ("Kick - kick_long.wav"));
            expect (res.sampleFiles[0].hasIdenticalContentTo (kick.sample->file), "sample d'origine, non modifie");
            std::unique_ptr<juce::AudioFormatReader> loop (formats.createReaderFor (res.loopFiles[0]));
            if (loop != nullptr)
                expectEquals ((int) loop->lengthInSamples, 96000);
            const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
            expectEquals ((double) job["lengthBeats"], 4.0);
            const auto simpler = job["tracks"][0]["simpler"];
            expectEquals (simpler["mode"].toString(), juce::String ("one-shot"));
            expectEquals ((int) simpler["start"], 0);
            expectEquals ((int) simpler["end"], 12000);   // 1/2 temps a 120 BPM
            expectWithinAbsoluteError ((double) simpler["fadeOutMs"], 3.0, 0.01);   // anti-clic
        }

        beginTest ("Hats (tous) = hats fermes + ouverts");
        {
            const auto folder = dir.getChildFile ("Lib/My Pack");
            folder.createDirectory();
            writeTestSample (folder, "Hat_Closed_01.wav", 4800, 0.5f, false);
            writeTestSample (folder, "OpenHat_02.wav", 4800, 0.5f, false);
            writeTestSample (folder, "Kick_03.wav", 4800, 0.5f, false);
            SampleDatabase db (dir.getChildFile ("data"), false);
            for (auto& f : db.getFolders())
                db.removeFolder (f);
            db.addFolder (dir.getChildFile ("Lib"));
            db.scanNow();
            expectEquals (db.getFiles (catHat).size(), 1);
            expectEquals (db.getFiles (catOpenHat).size(), 1);
            expectEquals (db.getFiles (catHats).size(), 2);
            expectEquals (categoryFromId ("hats"), (int) catHats);
            expect (! categoryMatches (catHats, catKick));
        }

        beginTest ("temoin du script Ableton");
        {
            const auto jobs = dir.getChildFile ("JobsAlive");
            jobs.createDirectory();
            expect (! isAbletonBridgeAlive (jobs));
            const auto alive = jobs.getChildFile ("bridge.alive");
            alive.replaceWithText ("{}");
            expect (isAbletonBridgeAlive (jobs));
            alive.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::seconds (60));
            expect (! isAbletonBridgeAlive (jobs));
        }

        dir.deleteRecursively();
    }
};

static LoopAndShapeTests loopAndShapeTests;
class SamePackTests : public juce::UnitTest
{
public:
    SamePackTests() : juce::UnitTest ("Rester dans le meme pack") {}

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("dovaky-pack");
        const auto lib = dir.getChildFile ("Splice/sounds/packs");
        for (auto pack : { "Pack A", "Pack B" })
        {
            lib.getChildFile (pack).createDirectory();
            for (int i = 1; i <= 4; ++i)
                writeTestSample (lib.getChildFile (pack), juce::String (pack).removeCharacters (" ") + "_Kick_0" + juce::String (i) + ".wav", 4800, 0.5f, false);
            writeTestSample (lib.getChildFile (pack), juce::String (pack).removeCharacters (" ") + "_Clap.wav", 4800, 0.5f, false);
        }

        beginTest ("requete par pack");
        {
            SampleDatabase db (dir.getChildFile ("data"), false);
            for (auto& f : db.getFolders())
                db.removeFolder (f);
            db.addFolder (dir.getChildFile ("Splice"));
            db.scanNow();
            expectEquals (db.getFiles (catKick).size(), 8);
            expectEquals (db.getFiles (catKick, {}, {}, "Pack A").size(), 4);
            expectEquals (db.getFiles (catClap, {}, {}, "Pack B").size(), 1);
            expectEquals (db.getFiles (catKick, {}, {}, "Pack C").size(), 0);
        }

        beginTest ("fleches et hasard restent dans le pack");
        {
            DovakyBeatProcessor proc;
            exactLevels (proc);   // niveaux exacts
            auto& db = proc.getDatabase();
            db.addFolder (dir.getChildFile ("Splice"));
            db.scanNow();

            const auto first = lib.getChildFile ("Pack A/PackA_Kick_01.wav");
            expect (proc.loadSample (0, first));
            expectEquals (proc.getLanePack (0), juce::String ("Pack A"));
            proc.setSamePack (0, true);

            bool stayed = true;
            for (int i = 0; i < 30; ++i)
            {
                if (i % 2 == 0) proc.randomSample (0); else proc.stepSample (0, +1);
                stayed = stayed && proc.getSampleFile (0).getParentDirectory().getFileName() == "Pack A";
            }
            expect (stayed, "toujours dans Pack A");
            int total = 0;
            proc.getLibraryPosition (0, total);
            expectEquals (total, 4);

            proc.setSamePack (0, false);
            proc.getLibraryPosition (0, total);
            expect (total >= 8);

            // Un pack sans son de la categorie : on retombe sur toute la bibliotheque
            proc.setSamePack (1, true);
            proc.setCategory (1, catTom);
            expect (proc.isSamePack (1));

            juce::MemoryBlock state;
            proc.setSamePack (0, true);
            proc.getStateInformation (state);
            DovakyBeatProcessor other;
            other.setStateInformation (state.getData(), (int) state.getSize());
            expect (other.isSamePack (0));

            db.removeFolder (dir.getChildFile ("Splice"));
        }

        dir.deleteRecursively();
    }
};

static SamePackTests samePackTests;

//==============================================================================
class RecentAndSimilarTests : public juce::UnitTest
{
public:
    RecentAndSimilarTests() : juce::UnitTest ("Sons recents et sons similaires") {}

    static juce::AudioBuffer<float> sound (double freq, double seconds, double decaySeconds, bool noise, double sr = 48000.0)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * sr));
        juce::Random r (7);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const double env = std::exp (-t / decaySeconds);
            const double v = noise ? r.nextFloat() * 2.0 - 1.0 : std::sin (2.0 * juce::MathConstants<double>::pi * freq * t);
            b.setSample (0, i, (float) (0.8 * env * v));
        }
        return b;
    }

    void runTest() override
    {
        beginTest ("date Splice : secondes, millisecondes, texte ISO, valeurs absurdes");
        expectEquals (parseSpliceDate ("1700000000"), (juce::int64) 1700000000000);
        expectEquals (parseSpliceDate ("1700000000000"), (juce::int64) 1700000000000);
        expectEquals (parseSpliceDate ("2023-11-14T22:13:20Z"), (juce::int64) 1700000000000);
        expect (parseSpliceDate ("2023-11-14") > 0);
        expectEquals (parseSpliceDate (""), (juce::int64) 0);
        expectEquals (parseSpliceDate ("100"), (juce::int64) 0);           // 1970
        expectEquals (parseSpliceDate ("99999999999999"), (juce::int64) 0); // futur
        expectEquals (parseSpliceDate ("hier"), (juce::int64) 0);

        beginTest ("poids du hasard : un son recent sort plus souvent");
        const auto now = juce::Time::currentTimeMillis();
        const juce::int64 day = 24 * 3600 * 1000LL;
        expectWithinAbsoluteError (recencyWeight (now, now), 1.0, 1e-6);
        expect (recencyWeight (now, now - 30 * day) < 0.7 && recencyWeight (now, now - 30 * day) > 0.6);
        expect (recencyWeight (now, now - 365 * day) < 0.25);
        {
            juce::Random r (1);
            std::vector<double> w { 1.0, 0.25, 0.0 };
            int counts[3] {};
            for (int i = 0; i < 4000; ++i)
                counts[pickWeighted (w, -1, r)]++;
            expectEquals (counts[2], 0);
            expect (counts[0] > counts[1] * 3 && counts[1] > 500, juce::String (counts[0]) + " / " + juce::String (counts[1]));
            expectEquals (pickWeighted (w, 0, r), 1);            // le son en cours est exclu
            expectEquals (pickWeighted ({ 0.0, 0.0 }, -1, r), -1);
        }

        beginTest ("empreinte : un son grave ressemble a un son grave, pas a un charley");
        const double sr = 48000.0;
        const auto kickA = computeSoundFeatures (sound (55.0, 0.5, 0.12, false), 24000, sr, 0.5);
        const auto kickB = computeSoundFeatures (sound (62.0, 0.5, 0.15, false), 24000, sr, 0.5);
        const auto hat = computeSoundFeatures (sound (0.0, 0.1, 0.02, true), 4800, sr, 0.1);
        const auto tone = computeSoundFeatures (sound (3000.0, 0.5, 0.12, false), 24000, sr, 0.5);
        expectEquals ((int) kickA.size(), numSoundFeatures);
        const std::vector<float> unit ((size_t) numSoundFeatures, 1.0f);
        expect (soundFeatureDistance (kickA, kickB, unit) < soundFeatureDistance (kickA, hat, unit));
        expect (soundFeatureDistance (kickA, kickB, unit) < soundFeatureDistance (kickA, tone, unit));
        expect (computeSoundFeatures (sound (55.0, 0.0001, 0.1, false), 4, sr, 0.0).empty());

        // Bibliotheque : 3 kicks graves, 1 kick aigu, 1 kick bruite ; dates Splice differentes
        const auto dir = juce::File::createTempFile ("dovaky-recent");
        const auto lib = dir.getChildFile ("Splice/sounds/packs/Pack");
        lib.createDirectory();
        auto write = [&] (const juce::String& name, const juce::AudioBuffer<float>& b)
        {
            const auto f = lib.getChildFile (name);
            writeWav (f, b, sr);
            return f;
        };
        const auto low1 = write ("Kick_Low_1.wav", sound (50.0, 0.5, 0.12, false));
        const auto low2 = write ("Kick_Low_2.wav", sound (56.0, 0.5, 0.14, false));
        const auto low3 = write ("Kick_Low_3.wav", sound (60.0, 0.5, 0.10, false));
        const auto high = write ("Kick_High.wav", sound (2500.0, 0.5, 0.05, false));
        const auto noisy = write ("Kick_Noise.wav", sound (0.0, 0.3, 0.03, true));

        const auto dbFile = dir.getChildFile ("sounds.db");
        {
            sqlite3* db = nullptr;
            sqlite3_open (dbFile.getFullPathName().toRawUTF8(), &db);
            auto exec = [db] (const juce::String& sql) { sqlite3_exec (db, sql.toRawUTF8(), nullptr, nullptr, nullptr); };
            exec ("CREATE TABLE samples (local_path TEXT, filename TEXT, sample_type TEXT, tags TEXT, purchased_at INTEGER)");
            const std::pair<juce::File, int> ages[] = { { low1, 2 }, { low2, 20 }, { low3, 400 }, { high, 1 }, { noisy, 100 } };
            for (auto& [f, days] : ages)
                exec ("INSERT INTO samples VALUES ('" + f.getFullPathName() + "', '" + f.getFileName() + "', 'oneshot', 'drums,kicks', "
                      + juce::String ((now - days * day) / 1000) + ")");
            sqlite3_close (db);
        }

        beginTest ("base : date de telechargement, les plus recents d'abord, filtre par periode");
        {
            SampleDatabase db (dir.getChildFile ("data"), false);
            for (auto& f : db.getFolders())
                db.removeFolder (f);
            db.addFolder (dir.getChildFile ("Splice"));
            db.setSpliceDatabase (dbFile);
            db.scanNow();

            SampleEntry e;
            expect (db.getEntry (low2, e));
            expect (std::abs (e.added - (now - 20 * day)) < 2000, "date lue dans sounds.db");
            expectEquals ((int) e.features.size(), numSoundFeatures);

            const auto all = db.getFiles (catKick);
            expectEquals (all.size(), 5);
            if (all.size() == 5)
            {
                expect (all[0] == high && all[1] == low1 && all[2] == low2 && all[3] == noisy && all[4] == low3, "du plus recent au plus ancien");
            }
            expectEquals (db.getFiles (catKick, {}, {}, {}, false, now - 7 * day).size(), 2);
            expectEquals (db.getFiles (catKick, {}, {}, {}, false, now - 30 * day).size(), 3);

            beginTest ("base : les plus proches d'abord");
            const auto similar = db.getSimilar (low1, all);
            expectEquals (similar.size(), 4);
            expect (! similar.contains (low1));
            if (similar.size() == 4)
            {
                expect (similar[0] == low2 || similar[0] == low3, similar[0].getFileName());
                expect (similar[1] == low2 || similar[1] == low3, similar[1].getFileName());
            }
            db.getSettings().saveIfNeeded();
        }

        beginTest ("cache : date et empreinte gardees");
        {
            SampleDatabase db (dir.getChildFile ("data"), false);
            SampleEntry e;
            expect (db.getEntry (low2, e));
            expect (std::abs (e.added - (now - 20 * day)) < 2000);
            expectEquals ((int) e.features.size(), numSoundFeatures);
            expectEquals (db.getSimilar (low1, db.getFiles (catKick)).size(), 4);
        }

        beginTest ("plugin : periode, bouton similaire, sauvegarde");
        {
            DovakyBeatProcessor proc;
            auto& db = proc.getDatabase();
            const auto previousSplice = db.getSpliceDatabaseSetting();
            db.addFolder (dir.getChildFile ("Splice"));
            db.setSpliceDatabase (dbFile);
            db.scanNow();

            auto* recent = proc.apvts.getParameter ("recent");
            recent->setValueNotifyingHost (recent->convertTo0to1 (1.0f));   // 7 jours
            expect (proc.getRecentCutoff() > now - 8 * day && proc.getRecentCutoff() < now - 6 * day);
            bool onlyRecent = true;
            for (int i = 0; i < 20; ++i)
            {
                proc.randomSample (0);
                onlyRecent = onlyRecent && (proc.getSampleFile (0) == low1 || proc.getSampleFile (0) == high);
            }
            expect (onlyRecent, "7 jours : seulement les 2 sons recents");
            int total = 0;
            proc.getLibraryPosition (0, total);
            expectEquals (total, 2);

            // Aucun son recent dans un pack sans son de la periode : tous les sons
            recent->setValueNotifyingHost (recent->convertTo0to1 (0.0f));
            expect (proc.loadSample (0, low1));
            proc.getLibraryPosition (0, total);
            expect (total >= 5);

            proc.setSimilar (0, true);
            expect (proc.isSimilar (0));
            expect (proc.getSimilarReference (0) == low1);
            int index = proc.getLibraryPosition (0, total);
            expectEquals (index, 0);
            expect (total >= 5);
            proc.stepSample (0, +1);
            expect (proc.getSampleFile (0) == low2 || proc.getSampleFile (0) == low3, proc.getSampleFile (0).getFileName());
            expect (proc.getSimilarReference (0) == low1, "la reference ne bouge pas");
            for (int i = 0; i < 10; ++i)
            {
                proc.randomSample (0);
                expect (proc.getSampleFile (0) != low1);
            }

            juce::MemoryBlock state;
            proc.getStateInformation (state);
            {
                DovakyBeatProcessor other;
                other.setStateInformation (state.getData(), (int) state.getSize());
                expect (other.getSimilarReference (0) == low1);
            }

            proc.setCategory (0, catClap);
            expect (! proc.isSimilar (0), "coupe au changement de type");
            proc.setCategory (0, catKick);

            const auto outside = dir.getChildFile ("outside.wav");
            writeWav (outside, sound (50.0, 0.5, 0.12, false), sr);
            expect (proc.loadSample (0, outside));
            proc.setSimilar (0, true);
            expect (! proc.isSimilar (0), "pas de reference sans son analyse");

            db.removeFolder (dir.getChildFile ("Splice"));
            db.setSpliceDatabase (previousSplice);
        }

        dir.deleteRecursively();
    }
};

static RecentAndSimilarTests recentAndSimilarTests;

//==============================================================================
class TuningTests : public juce::UnitTest
{
public:
    TuningTests() : juce::UnitTest ("Accordage sur la tonalite du projet") {}

    /** Sinus (avec harmoniques si voice) qui s'eteint lentement. */
    static juce::AudioBuffer<float> tone (double hz, double seconds, double rate, bool harmonics, double decay = 3.0)
    {
        const int length = (int) (seconds * rate);
        juce::AudioBuffer<float> b (1, length);
        for (int i = 0; i < length; ++i)
        {
            const double t = i / rate, w = juce::MathConstants<double>::twoPi * hz * t;
            double v = std::sin (w);
            if (harmonics)
                v = 0.6 * v + 0.3 * std::sin (2 * w) + 0.15 * std::sin (3 * w);
            b.setSample (0, i, (float) (0.8 * v * std::exp (-t * decay) * juce::jmin (1.0, t * 1000.0)));
        }
        return b;
    }

    static juce::File writeWav (const juce::File& file, const juce::AudioBuffer<float>& b, double rate)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (file), rate, 1, 24, {}, 0));
        if (w != nullptr)
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return file;
    }

    /** Frequence par comptage des passages a zero (montants) sur [from, to[. */
    static double zeroCrossingHz (const juce::AudioBuffer<float>& b, int from, int to, double rate)
    {
        int first = -1, last = -1, count = 0;
        for (int i = from + 1; i < to; ++i)
            if (b.getSample (0, i - 1) < 0.0f && b.getSample (0, i) >= 0.0f)
            {
                if (first < 0) first = i; else ++count;
                last = i;
            }
        return count > 0 ? count * rate / (last - first) : 0.0;
    }

    void runTest() override
    {
        beginTest ("lire une tonalite (Splice, nom de fichier, Live)");
        expectEquals (parseKey ("c#").pitchClass, 1);
        expect (parseKey ("A min").minor);
        expectEquals (parseKey ("Bb minor").pitchClass, 10);
        expect (! parseKey ("C").modeKnown);
        auto k = keyFromFileName ("Vox_Hey_Am_120.wav");
        expect (k.valid() && k.pitchClass == 9 && k.minor);
        expectEquals (keyFromFileName ("808 Bass - F#.wav").pitchClass, 6);
        k = keyFromFileName ("Bass in G minor.wav");
        expect (k.pitchClass == 7 && k.minor);
        k = keyFromFileName ("Synth_Bb_min.wav");
        expect (k.pitchClass == 10 && k.minor);
        expectEquals (keyFromFileName ("Em_Vocal_Chop.wav").pitchClass, 4);
        expect (! keyFromFileName ("Kick_B_02.wav").valid(), "une lettre seule = variante, pas une tonalite");
        expect (! keyFromFileName ("FM_Kick.wav").valid());
        expect (! keyFromFileName ("Clap_Tight.wav").valid());
        expect (! keyFromFileName ("Ebow_Lead.wav").valid());
        k = keyFromLive (2, "Dorian");
        expect (k.pitchClass == 2 && k.minor);
        expect (! keyFromLive (0, "Major").minor);
        expectEquals (keyChoiceNames().size(), numKeyChoices);
        expect (keyForChoice (20).pitchClass == 9 && keyForChoice (20).minor);   // "A mineur"
        expect (! keyForChoice (0).valid());
        expect (isTunableCategory (catKick) && isTunableCategory (catVocal) && ! isTunableCategory (catHat));

        beginTest ("detection de hauteur");
        expectWithinAbsoluteError (detectPitch (tone (55.0, 0.8, 44100.0, false), 44100.0, true), 33.0f, 0.15f);     // A1
        expectWithinAbsoluteError (detectPitch (tone (220.0, 1.0, 48000.0, true), 48000.0, false), 57.0f, 0.15f);    // A3
        expectWithinAbsoluteError (detectPitch (tone (311.13, 1.0, 44100.0, true), 44100.0, false), 63.0f, 0.15f);   // D#4
        {
            juce::AudioBuffer<float> noise (1, 44100);
            juce::Random r (3);
            for (int i = 0; i < noise.getNumSamples(); ++i)
                noise.setSample (0, i, (r.nextFloat() * 2.0f - 1.0f) * std::exp (-i / 8000.0f));
            expect (detectPitch (noise, 44100.0, false) < 0.0f, "un bruit n'a pas de note");
        }

        beginTest ("decalage calcule");
        {
            bool ok = false;
            juce::String why;
            SamplePitchInfo kick;
            kick.detectedMidi = 33.0f;                          // A
            expectWithinAbsoluteError (tuningShift (kick, catKick, keyForChoice (2), ok, why), 3.0f, 1e-4f);   // C mineur : +3
            expect (ok);
            expectWithinAbsoluteError (tuningShift (kick, catKick, keyForChoice (15), ok, why), -2.0f, 1e-4f); // G majeur : -2
            kick.detectedMidi = 33.3f;
            expectWithinAbsoluteError (tuningShift (kick, catKick, keyForChoice (19), ok, why), -0.3f, 1e-4f); // A : corrige les cents

            SamplePitchInfo vox;
            vox.key = parseKey ("Am");
            expectWithinAbsoluteError (tuningShift (vox, catVocal, keyForChoice (1), ok, why), 0.0f, 1e-4f);   // relative de C majeur
            expectWithinAbsoluteError (tuningShift (vox, catVocal, keyForChoice (6), ok, why), 5.0f, 1e-4f);   // D mineur : +5
            vox = {};
            vox.detectedMidi = 61.3f;                           // C# +30 cents, projet C majeur -> D (+0,7)
            expectWithinAbsoluteError (tuningShift (vox, catVocal, keyForChoice (1), ok, why), 0.7f, 1e-4f);

            tuningShift (kick, catHat, keyForChoice (1), ok, why);
            expect (! ok);
            tuningShift (kick, catKick, MusicalKey {}, ok, why);
            expect (! ok, "tonalite inconnue");
        }

        const auto dir = juce::File::createTempFile ("dovaky-tune");
        dir.createDirectory();

        beginTest ("le kick joue vraiment a la bonne hauteur");
        {
            DovakyBeatProcessor proc;
            exactLevels (proc);   // niveaux exacts
            FakeHead head;
            head.playing = false;
            proc.setPlayHead (&head);
            proc.prepareToPlay (48000.0, 512);
            expect (proc.loadSample (0, writeWav (dir.getChildFile ("Kick_Sub.wav"), tone (55.0, 1.0, 48000.0, false, 1.0), 48000.0)));
            auto setParam = [&] (const juce::String& id, float value)
            {
                auto* param = proc.apvts.getParameter (id);
                param->setValueNotifyingHost (param->convertTo0to1 (value));
            };
            setParam ("key", 2.0f);                             // C mineur
            proc.refreshTuning();
            expect (proc.getTuningInfo (0).available);
            expect (! proc.getTuningInfo (0).enabled);
            expectEquals (proc.getTuneShift (0), 0.0f, "bouton eteint : pas de changement");
            proc.setTuned (0, true);
            expectWithinAbsoluteError (proc.getTuneShift (0), 3.0f, 0.1f);
            expect (! proc.getTuningInfo (1).available, "piste Clap : pas d'accordage");

            juce::AudioBuffer<float> out (2, 24000);
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, firstLaneMidiNote, (juce::uint8) 127), 0);
            proc.processBlock (out, midi);
            expectWithinAbsoluteError (zeroCrossingHz (out, 2000, 24000, 48000.0), 55.0 * std::pow (2.0, 3.0 / 12.0), 0.8);

            beginTest ("tonalite lue dans Ableton (fichier temoin du script)");
            const auto jobs = dir.getChildFile ("Jobs");
            jobs.createDirectory();
            jobs.getChildFile ("bridge.alive").replaceWithText ("{\"time\": 1, \"live\": \"12.1\", \"root_note\": 2, \"scale_name\": \"Dorian\"}");
            setParam ("key", 0.0f);                             // Auto
            proc.readAbletonKey (jobs);
            bool fromAbleton = false;
            const auto key = proc.getProjectKey (fromAbleton);
            expect (fromAbleton);
            expect (key.pitchClass == 2 && key.minor);
            proc.refreshTuning();
            expectWithinAbsoluteError (proc.getTuneShift (0), 5.0f, 0.1f);   // A -> D
            jobs.getChildFile ("bridge.alive").setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::minutes (5));
            proc.readAbletonKey (jobs);
            proc.refreshTuning();
            expect (! proc.getProjectKey (fromAbleton).valid(), "script arrete : tonalite inconnue");
            expectEquals (proc.getTuneShift (0), 0.0f);
        }

        beginTest ("export : sample accorde");
        {
            LaneExport lane;
            SampleData::Ptr data = new SampleData();
            data->sampleRate = 48000.0;
            data->buffer = tone (100.0, 1.0, 48000.0, false, 0.5);
            lane.sample = data;
            lane.tuneSemitones = 12.0f;
            lane.shape.startMs = 100.0;
            const auto st = simplerSettings (lane, 120.0);
            expectEquals (st.transpose, 12.0f);
            expectEquals (st.startFrame, 4800);           // le debut reste en temps du sample d'origine

            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            ExportRequest req;
            req.bpm = 120.0;
            req.sampleRate = 48000.0;
            req.bars = 1;
            req.exportRoot = dir.getChildFile ("Exports");
            auto& kick = req.lanes[0];
            kick.name = "Kick";
            kick.sample = SampleData::load (writeWav (dir.getChildFile ("Kick_A.wav"), tone (55.0, 0.5, 48000.0, false), 48000.0), formats);
            kick.tuneSemitones = 3.0f;
            kick.pitchSemitones = 2;                      // PITCH du plugin : Transpose du Simpler, pas la note
            kick.steps[0] = stepOn;
            req.jobsDir = dir.getChildFile ("Jobs");
            const auto res = exportBeat (req);
            expect (res.ok, res.error);
            if (res.sampleFiles.size() == 1)
                expect (res.sampleFiles[0].hasIdenticalContentTo (kick.sample->file), "sample d'origine, non modifie");
            const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
            expectEquals ((float) job["tracks"][0]["simpler"]["transpose"], 5.0f);
            expectEquals ((int) job["tracks"][0]["notes"][0][0], simplerRootNote);
            if (res.midiFiles.size() == 1)   // le fichier MIDI seul (glisser-deposer) garde la hauteur dans la note
            {
                juce::FileInputStream in (res.midiFiles[0]);
                juce::MidiFile midi;
                expect (midi.readFrom (in));
                bool found = false;
                for (int t = 0; t < midi.getNumTracks(); ++t)
                    for (auto* e : *midi.getTrack (t))
                        if (e->message.isNoteOn())
                            found = found || e->message.getNoteNumber() == simplerRootNote + 2;
                expect (found, "note du fichier MIDI");
            }
            // La boucle audio (glisser-deposer) est, elle, rendue a la bonne hauteur.
            if (res.loopFiles.size() == 1)
            {
                const auto rendered = SampleData::load (res.loopFiles[0], formats);
                if (rendered != nullptr)
                    expectWithinAbsoluteError (zeroCrossingHz (rendered->buffer, 0, 20000, 48000.0), 55.0 * pitchToRatio (5.0f), 1.0);
            }
        }

        beginTest ("export : notes de la duree du shape (Simpler en Classic)");
        {
            std::vector<NoteEvent> notes (4);
            notes[0].startBeats = 0.0; notes[1].startBeats = 0.25; notes[2].startBeats = 2.0; notes[3].startBeats = 3.75;
            applyGateLengths (notes, 0.5, 4.0);
            expectEquals (notes[0].durationBeats, 0.25, "coupee par la note suivante");
            expectEquals (notes[1].durationBeats, 0.5);
            expectEquals (notes[2].durationBeats, 0.5);
            expectEquals (notes[3].durationBeats, 0.25, "coupee a la fin du clip");

            LaneExport lane;
            SampleData::Ptr data = new SampleData();
            data->sampleRate = 48000.0;
            data->buffer = tone (100.0, 1.0, 48000.0, false, 0.5);
            lane.sample = data;
            expectWithinAbsoluteError (gateLengthBeats (lane, 120.0), 2.0, 1.0e-9);            // sample entier : 1 s
            lane.pitchSemitones = 12;
            expectWithinAbsoluteError (gateLengthBeats (lane, 120.0), 1.0, 1.0e-6);            // une octave plus haut : 2 x plus court
            lane.shape.lengthMs = 250.0;
            expectWithinAbsoluteError (gateLengthBeats (lane, 120.0), 0.5, 1.0e-9);
            lane.shape.lengthBeats = 0.5;                                                     // 1/8
            expectWithinAbsoluteError (gateLengthBeats (lane, 140.0), 0.5, 1.0e-9);

            lane.pitchSemitones = 0;
            lane.gateNotes = true;
            lane.shape.fadePercent = 20.0f;
            const auto st = simplerSettings (lane, 120.0);
            expect (st.classic);
            expectEquals (st.endFrame, -1, "pas de marqueur de fin : la note tient le son");
            expectWithinAbsoluteError (st.releaseMs, 50.0, 0.5);                              // 20 % d'1/8 a 120 BPM
            expectEquals (st.fadeOutMs, 0.0);
        }

        beginTest ("export : racine sur C, notes MIDI a la hauteur reelle");
        {
            LaneExport lane;
            SampleData::Ptr data = new SampleData();
            data->sampleRate = 48000.0;
            data->buffer = tone (100.0, 1.0, 48000.0, false, 0.5);
            lane.sample = data;
            lane.rootOnC = true;
            expect (! rootOnCFor (lane).ok, "hauteur inconnue");
            lane.detectedPitch = 41.3f;                     // F2 un peu haut
            lane.tuneSemitones = -0.3f;                     // accorde : F2 juste
            auto r = rootOnCFor (lane);
            expect (r.ok);
            expectEquals (r.note, 41);
            expectWithinAbsoluteError (r.transpose, 18.7f, 1.0e-4f);   // le sample sonne C3 sur la note C3
            lane.pitchSemitones = 2;                        // PITCH +2 : G2
            r = rootOnCFor (lane);
            expectEquals (r.note, 43);
            expectWithinAbsoluteError (r.transpose, 18.7f, 1.0e-4f);
            lane.pitchSemitones = 0;
            lane.tuneSemitones = 0.0f;
            lane.detectedPitch = 5.0f;                      // trop grave pour +/- 48 : une octave plus haut
            r = rootOnCFor (lane);
            expectEquals (r.note, 17);
            expectWithinAbsoluteError (r.transpose, 43.0f, 1.0e-4f);
            lane.rootOnC = false;
            expect (! rootOnCFor (lane).ok);

            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            ExportRequest req;
            req.bpm = 120.0;
            req.sampleRate = 48000.0;
            req.bars = 1;
            req.exportRoot = dir.getChildFile ("Exports");
            req.jobsDir = dir.getChildFile ("Jobs");
            auto& bass = req.lanes[0];
            bass.name = "Bass";
            bass.sample = SampleData::load (writeWav (dir.getChildFile ("Bass_A.wav"), tone (55.0, 0.5, 48000.0, false), 48000.0), formats);
            bass.detectedPitch = 33.0f;                     // A1
            bass.rootOnC = true;
            bass.gateNotes = true;
            bass.shape.lengthBeats = 0.5;
            bass.steps[0] = stepOn;
            bass.steps[8] = stepOn;
            const auto res = exportBeat (req);
            expect (res.ok, res.error);
            const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
            const auto simpler = job["tracks"][0]["simpler"];
            expectEquals (simpler["mode"].toString(), juce::String ("classic"));
            expectEquals ((float) simpler["transpose"], 27.0f);
            const auto notes = job["tracks"][0]["notes"];
            expectEquals (notes.size(), 2);
            expectEquals ((int) notes[0][0], 33);
            expectEquals ((double) notes[0][2], 0.5);
            expectEquals ((double) notes[1][1], 2.0);
            if (res.midiFiles.size() == 1)
            {
                juce::FileInputStream in (res.midiFiles[0]);
                juce::MidiFile midi;
                expect (midi.readFrom (in));
                midi.setTicksPerQuarterNote (960);
                int found = 0;
                for (int t = 0; t < midi.getNumTracks(); ++t)
                {
                    auto* track = midi.getTrack (t);
                    for (auto* e : *track)
                        if (e->message.isNoteOn())
                        {
                            expectEquals (e->message.getNoteNumber(), 33, "note reelle (A1) dans le fichier MIDI");
                            ++found;
                        }
                }
                expectEquals (found, 2);
            }
        }

        dir.deleteRecursively();
    }
};

static TuningTests tuningTests;

class NormalizeTests : public juce::UnitTest
{
public:
    NormalizeTests() : juce::UnitTest ("Normalisation du volume percu") {}

    static juce::AudioBuffer<float> tone (double hz, float amplitude, int length, float decay = 0.0f, double sr = 48000.0)
    {
        juce::AudioBuffer<float> b (1, length);
        for (int i = 0; i < length; ++i)
            b.setSample (0, i, amplitude * std::exp (-decay * (float) i / (float) sr)
                                   * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr));
        return b;
    }

    static juce::AudioBuffer<float> noiseBurst (float amplitude, int length, float decay)
    {
        juce::Random r (7);
        juce::AudioBuffer<float> b (1, length);
        for (int i = 0; i < length; ++i)
            b.setSample (0, i, amplitude * std::exp (-decay * (float) i / 48000.0f) * (r.nextFloat() * 2.0f - 1.0f));
        return b;
    }

    float loudnessAfterGain (const juce::AudioBuffer<float>& b)
    {
        const float gainDb = normalizeGainFor (measureLoudness (b, 48000.0), measurePeakDb (b));
        juce::AudioBuffer<float> copy (b);
        copy.applyGain (std::pow (10.0f, gainDb / 20.0f));
        expect (measurePeakDb (copy) <= normalizePeakCeilingDb + 0.01f);
        return measureLoudness (copy, 48000.0);
    }

    void runTest() override
    {
        beginTest ("mesure : sinus de 1 kHz, 20 dB d'ecart, silence");
        const auto loud = tone (1000.0, 0.5f, 48000), soft = tone (1000.0, 0.05f, 48000);
        // sinus d'amplitude 0,5 : -9 dB RMS, la ponderation K est quasi neutre a 1 kHz
        expectWithinAbsoluteError (measureLoudness (loud, 48000.0), -9.0f, 1.0f);
        expectWithinAbsoluteError (measureLoudness (loud, 48000.0) - measureLoudness (soft, 48000.0), 20.0f, 0.05f);
        expectWithinAbsoluteError (measurePeakDb (loud), -6.02f, 0.05f);
        juce::AudioBuffer<float> silence (1, 4800);
        silence.clear();
        expectEquals (normalizeGainFor (measureLoudness (silence, 48000.0), measurePeakDb (silence)), 0.0f);

        beginTest ("meme volume percu pour des sons tres differents");
        expectWithinAbsoluteError (loudnessAfterGain (loud), normalizeTargetLufs, 0.1f);
        expectWithinAbsoluteError (loudnessAfterGain (soft), normalizeTargetLufs, 0.1f);
        const auto hat = noiseBurst (0.2f, 6000, 40.0f);           // hat court et doux
        const auto clap = noiseBurst (0.9f, 12000, 25.0f);         // clap fort
        expectWithinAbsoluteError (loudnessAfterGain (hat), normalizeTargetLufs, 0.1f);
        expectWithinAbsoluteError (loudnessAfterGain (clap), normalizeTargetLufs, 0.1f);

        beginTest ("jamais de saturation : la crete limite le gain");
        const auto kick = tone (3000.0, 0.9f, 96);                  // clic de 2 ms : beaucoup de crete, peu de sonie
        const float kickGain = normalizeGainFor (measureLoudness (kick, 48000.0), measurePeakDb (kick));
        expectWithinAbsoluteError (kickGain, normalizePeakCeilingDb - measurePeakDb (kick), 0.01f);
        expect (loudnessAfterGain (kick) < normalizeTargetLufs);

        beginTest ("plugin : gain par piste, bouton Normaliser, export");
        const auto dir = juce::File::createTempFile ("dovaky-normalize");
        dir.createDirectory();
        const auto loudFile = dir.getChildFile ("loud.wav"), softFile = dir.getChildFile ("soft.wav");
        writeWav (loudFile, tone (1000.0, 0.5f, 4800), 48000.0);
        writeWav (softFile, tone (1000.0, 0.05f, 4800), 48000.0);
        {
            DovakyBeatProcessor proc;
            expect (proc.isNormalizing());                       // actif par defaut
            expect (proc.loadSample (0, loudFile));
            expect (proc.loadSample (1, softFile));
            const float g0 = proc.getNormalizeGainDb (0), g1 = proc.getNormalizeGainDb (1);
            expectWithinAbsoluteError (g1 - g0, 20.0f, 0.05f);
            expectEquals (proc.getNormalizeGainDb (2), 0.0f);    // pas de sample

            // les deux pistes sonnent au meme niveau dans le plugin
            proc.prepareToPlay (48000.0, 512);
            auto peakOf = [&] (int lane)
            {
                juce::AudioBuffer<float> block (2, 512);
                block.clear();
                juce::MidiBuffer midi;
                midi.addEvent (juce::MidiMessage::noteOn (1, firstLaneMidiNote + lane, (juce::uint8) 127), 0);
                proc.processBlock (block, midi);
                return block.getMagnitude (0, 0, 512);
            };
            proc.setPattern (Pattern {});
            const float p0 = peakOf (0), p1 = peakOf (1);
            expectWithinAbsoluteError (p0, p1, 0.01f);
            expect (p0 > 0.1f);

            proc.apvts.getParameter ("normalize")->setValueNotifyingHost (0.0f);
            expect (! proc.isNormalizing());
            expectEquals (proc.getNormalizeGainDb (1), 0.0f);
        }

        ExportRequest req;
        req.bpm = 120.0;
        req.exportRoot = dir.getChildFile ("Exports");
        req.jobsDir = dir.getChildFile ("Jobs");
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        auto& lane = req.lanes[0];
        lane.name = "Clap";
        lane.sample = SampleData::load (softFile, formats);
        lane.steps[0] = stepOn;
        lane.gainDb = 6.0206f;                                    // x2
        const auto res = exportBeat (req);
        expect (res.ok, res.error);
        // Le Simpler recoit le sample d'origine, le gain passe dans la demande pour Ableton.
        expectEquals (res.sampleFiles[0].getFileName(), juce::String ("Clap - soft.wav"));
        expect (res.sampleFiles[0].hasIdenticalContentTo (softFile));
        // ...mais la boucle audio (glisser-deposer) est bien au niveau normalise.
        const auto loop = SampleData::load (res.loopFiles[0], formats);
        expect (loop != nullptr);
        if (loop != nullptr)
            expectWithinAbsoluteError (loop->buffer.getMagnitude (0, 0, loop->buffer.getNumSamples()),
                                       2.0f * lane.sample->buffer.getMagnitude (0, 0, lane.sample->buffer.getNumSamples()), 0.005f);
        const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
        expectWithinAbsoluteError ((float) job["tracks"][0]["gainDb"], 6.0206f, 0.001f);
        dir.deleteRecursively();
    }
};

static NormalizeTests normalizeTests;

//==============================================================================
class LoopModeTests : public juce::UnitTest
{
public:
    LoopModeTests() : juce::UnitTest ("Mode loop : boucle calee au tempo, 1/16 mutes") {}

    static void setParamValue (DovakyBeatProcessor& proc, const juce::String& id, float value)
    {
        auto* param = proc.apvts.getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    /** Boucle d'une mesure a 120 BPM (48 kHz) : la tranche k vaut (k + 1) / 20, on sait donc d'ou vient chaque echantillon. */
    static juce::AudioBuffer<float> steppedLoop()
    {
        juce::AudioBuffer<float> b (1, 96000);
        for (int i = 0; i < 96000; ++i)
            b.setSample (0, i, (float) (i / 6000 + 1) / 20.0f);
        return b;
    }

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("dovaky-lm");
        dir.createDirectory();

        beginTest ("classement et tempo des boucles");
        expectEquals (classifyLoopPath ("Pack/Drum Loops/Full_Drum_Loop_124.wav"), (int) catDrums);
        expectEquals (classifyLoopPath ("Pack/Drum Loops/Top_Loop_124.wav"), (int) catTops);
        expectEquals (classifyLoopPath ("Pack/Tops/Groove_03_124.wav"), (int) catTops);
        expectEquals (classifyLoop ("Pack/Loop_07_124.wav", { "tops", "drums", "hats" }), (int) catTops);
        expectEquals (classifyLoop ("Pack/Loop_08_124.wav", { "drums", "kick", "snare" }), (int) catDrums);
        expectEquals (juce::String (categoryInfo (catTops).label), juce::String ("Tops (loops)"));
        expectEquals (classifyLoopPath ("Pack/Loops/Synth_Loop_Cm_124.wav"), -1, "boucle melodique ignoree");
        expectEquals (tempoFromFileName ("Groove_124bpm_full.wav"), 124.0);
        expectEquals (tempoFromFileName ("Top_Loop_128_.wav"), 128.0);
        expectEquals (tempoFromFileName ("Kick_01.wav"), 0.0);
        expectWithinAbsoluteError (estimateLoopBpm (3.75, 0.0), 128.0, 0.01);     // 8 temps
        expectWithinAbsoluteError (estimateLoopBpm (2.0, 120.0), 120.0, 0.01);    // tempo donne et plausible
        expectEquals (loopBeatsFor (3.75, 128.0), 8);
        expectEquals (loopBeatsFor (2.0, 120.0), 4);

        const auto loopFile = dir.getChildFile ("Lib/Pack/Drum Loops/Drum_Loop_120bpm.wav");
        loopFile.getParentDirectory().createDirectory();
        writeWav (loopFile, steppedLoop(), 48000.0);

        beginTest ("base : les boucles a part des one-shots");
        {
            writeTestSample (dir.getChildFile ("Lib/Pack"), "Kick_01.wav", 4800, 0.5f, false);
            SampleDatabase db (dir.getChildFile ("data"), false);
            for (auto& f : db.getFolders())
                db.removeFolder (f);
            db.addFolder (dir.getChildFile ("Lib"));
            db.scanNow();
            expectEquals (db.getFiles (catDrums, {}, {}, {}, true).size(), 1);
            expectEquals (db.getFiles (catDrums).size(), 0);
            expectEquals (db.getFiles (catKick, {}, {}, {}, true).size(), 0);
            expectEquals (db.getFiles (catKick).size(), 1);
            SampleEntry entry;
            expect (db.getEntry (loopFile, entry));
            expect (entry.loop);
            expectWithinAbsoluteError ((double) entry.bpm, 120.0, 0.01);
            expectEquals (db.getStats().loops, 1);

            // Un son vu avant la fin de sa copie, a la meme date : trouve au scan suivant, sans reecrire pour rien d'ici la
            const auto late = dir.getChildFile ("Lib/Pack/Kick_Late.wav");
            const auto before = juce::Time::getCurrentTime() - juce::RelativeTime::minutes (1);
            expect (late.replaceWithText ("RIFF") && late.setLastModificationTime (before));
            db.scanNow();
            expectEquals (db.getFiles (catKick).size(), 1);
            expect (db.getCacheFile().setLastModificationTime (before));
            const auto stamp = db.getCacheFile().getLastModificationTime();
            db.scanNow();
            expect (db.getCacheFile().getLastModificationTime() == stamp, "toujours illisible : rien de neuf");
            writeTestSample (dir.getChildFile ("Lib/Pack"), "Kick_Late.wav", 4800, 0.5f, false);
            expect (late.setLastModificationTime (before));
            db.scanNow();
            expectEquals (db.getFiles (catKick).size(), 2, "copie finie");
            expect (late.deleteFile());
        }

        beginTest ("plugin : chaque 1/16 joue sa tranche, au tempo du projet");
        DovakyBeatProcessor proc;
        exactLevels (proc);   // niveaux exacts
        FakeHead head;
        proc.setPlayHead (&head);
        proc.prepareToPlay (48000.0, 512);
        proc.setLoopMode (0, true);
        expect (proc.isLoopMode (0));
        expect (proc.loadSample (0, loopFile));
        expectWithinAbsoluteError (proc.getLoopBpm (0), 120.0, 0.01);
        expectEquals (proc.getLoopBeats (0), 4);
        expect (! proc.getTuningInfo (0).available, "une boucle ne s'accorde pas");
        proc.setPattern (Pattern {});                // le pattern n'a pas d'effet en mode loop

        auto render = [&] (int totalSamples)
        {
            juce::AudioBuffer<float> out (2, totalSamples), block (2, 512);
            out.clear();
            juce::MidiBuffer midi;
            const double samplesPerBeat = 48000.0 * 60.0 / head.bpm;
            for (int pos = 0; pos < totalSamples; pos += 512)
            {
                const int n = juce::jmin (512, totalSamples - pos);
                block.setSize (2, n, false, false, true);
                head.ppq = pos / samplesPerBeat;
                proc.processBlock (block, midi);
                out.copyFrom (0, pos, block, 0, 0, n);
            }
            return out;
        };

        head.bpm = 120.0;
        auto out = render (96000);
        for (int k = 0; k < 16; ++k)
            expectWithinAbsoluteError (out.getSample (0, k * 6000 + 3000), (float) (k + 1) / 20.0f, 0.002f);

        beginTest ("clic sur un 1/16 : il se tait, les autres jouent");
        expect (proc.getLoopStep (0, 4));
        proc.setLoopStep (0, 4, false);
        expect (! proc.getLoopStep (0, 4));
        proc.prepareToPlay (48000.0, 512);
        out = render (96000);
        expectWithinAbsoluteError (out.getSample (0, 4 * 6000 + 3000), 0.0f, 0.001f);
        expectWithinAbsoluteError (out.getSample (0, 5 * 6000 + 3000), 6.0f / 20.0f, 0.002f);
        expectWithinAbsoluteError (out.getSample (0, 3 * 6000 + 3000), 4.0f / 20.0f, 0.002f);

        beginTest ("tempo double : la boucle suit, sans changer de hauteur");
        head.bpm = 240.0;                            // un pas = 3000 echantillons
        proc.prepareToPlay (48000.0, 512);
        out = render (48000);
        for (int k : { 0, 3, 7, 15 })
            expectWithinAbsoluteError (out.getSample (0, k * 3000 + 1500), (float) (k + 1) / 20.0f, 0.002f);
        expectWithinAbsoluteError (out.getSample (0, 4 * 3000 + 1500), 0.0f, 0.001f);

        beginTest ("mute ou arret : la boucle se tait tout de suite");
        {
            head.bpm = 120.0;
            auto silentAfter = [&] (const juce::AudioBuffer<float>& b) { return b.getMagnitude (0, 512, b.getNumSamples() - 512); };
            proc.prepareToPlay (48000.0, 512);
            render (93000);                                    // au milieu de la derniere tranche
            setParamValue (proc, "l1_mute", 1.0f);
            expectWithinAbsoluteError (silentAfter (render (4096)), 0.0f, 1e-6f);
            setParamValue (proc, "l1_mute", 0.0f);

            proc.prepareToPlay (48000.0, 512);
            render (93000);
            head.playing = false;
            expectWithinAbsoluteError (silentAfter (render (4096)), 0.0f, 1e-6f);
            head.playing = true;
        }

        beginTest ("etat sauvegarde : mode, boucle et mutes");
        {
            juce::MemoryBlock state;
            proc.getStateInformation (state);
            DovakyBeatProcessor copy;
            copy.setStateInformation (state.getData(), (int) state.getSize());
            expect (copy.isLoopMode (0));
            expect (! copy.isLoopMode (1));
            expect (copy.getSampleFile (0) == loopFile);
            expect (! copy.getLoopStep (0, 4));
            expect (copy.getLoopStep (0, 5));
        }

        beginTest ("retour en one-shot : le son one-shot revient");
        {
            const auto kick = dir.getChildFile ("Lib/Pack/Kick_01.wav");
            proc.setLoopMode (1, false);
            expect (proc.loadSample (1, kick));
            proc.setLoopMode (1, true);
            proc.loadSample (1, loopFile);
            proc.setLoopMode (1, false);
            expect (proc.getSampleFile (1) == kick);
            proc.setLoopMode (1, true);
            expect (proc.getSampleFile (1) == loopFile);
        }

        beginTest ("changer de type garde le style quand il existe");
        {
            const auto lib = dir.getChildFile ("StyleLib");
            for (auto [pack, name] : { std::pair<const char*, const char*> { "Techno Pack", "Kick_01.wav" }, { "Techno Pack", "Clap_01.wav" },
                                       { "Trap Pack", "Kick_02.wav" } })
            {
                lib.getChildFile (pack).createDirectory();
                writeTestSample (lib.getChildFile (pack), name, 4800, 0.5f, false);
            }
            auto& db = proc.getDatabase();
            db.addFolder (lib);
            db.scanNow();
            expect (db.getFiles (catKick, "techno").size() == 1 && db.getFiles (catClap, "techno").size() == 1,
                    "styles deduits du nom des packs");
            proc.setCategory (2, catKick);
            proc.setStyle (2, "techno");
            proc.setCategory (2, catClap);
            expectEquals (proc.getStyle (2), juce::String ("techno"));
            proc.setCategory (2, catTom);                     // aucun tom techno : tous styles
            expectEquals (proc.getStyle (2), juce::String());
            proc.setCategory (2, catKick);
            proc.setStyle (2, familyFilter ("House / Techno"));
            proc.setCategory (2, catClap);
            expectEquals (proc.getStyle (2), familyFilter ("House / Techno"));

            beginTest ("FX : plus un type de piste ; style de toutes les pistes");
            writeTestSample (lib.getChildFile ("Techno Pack"), "Riser_Noise_01.wav", 4800, 0.5f, false);
            db.scanNow();
            expect (! isLaneCategory (catFx) && isLaneCategory (catPerc) && isLaneCategory (catDrums));
            expectEquals (db.getFiles (catFx, "techno").size(), 1);
            expect (! db.getFiles (anyCategory, "techno").contains (lib.getChildFile ("Techno Pack/Riser_Noise_01.wav")),
                    "le panneau de toutes les pistes ne compte pas les FX");
            expect (db.getFiles (anyCategory, "techno").size() >= 2);
            bool hasTechno = false;
            for (auto& f : db.getStyleFamilies (anyCategory))
                hasTechno = hasTechno || f.family == "House / Techno";
            expect (hasTechno);

            for (int l = 0; l < numLanes; ++l)
                proc.setLoopMode (l, false);
            proc.setCategory (0, catKick);
            proc.setCategory (2, catTom);
            proc.setStyleForAll ("techno");
            expectEquals (proc.getStyle (0), juce::String ("techno"));
            expectEquals (proc.getStyle (2), juce::String());   // aucun tom techno : tous styles pour cette piste
            bool mixed = true;
            expectEquals (proc.getStyleForAll (mixed), juce::String ("techno"));
            expect (! mixed, "le selecteur global affiche le style choisi");
            proc.setStyle (0, "trap");
            proc.getStyleForAll (mixed);
            expect (mixed, "une piste changee a la main : styles melanges");

            beginTest ("annuler / retablir : kit au hasard, pas, geste en cours");
            for (int l = 0; l < numLanes; ++l)
            {
                proc.setStyle (l, {});
                proc.setLocked (l, false);
            }
            const auto kickA = lib.getChildFile ("Techno Pack/Kick_01.wav"), kickB = lib.getChildFile ("Trap Pack/Kick_02.wav");
            expect (proc.loadSample (0, kickA));
            for (int i = 0; i < 3; ++i)
                proc.pollHistory (false);
            proc.randomKit();
            proc.pollHistory (false);
            proc.pollHistory (false);
            const auto randomKick = proc.getSampleFile (0);
            expect (randomKick != kickA, "le de change le kick");
            expect (proc.canUndo());
            expect (! proc.canRedo());
            proc.undo();
            expect (proc.getSampleFile (0) == kickA, "Annuler : le kick d'avant revient");
            expect (proc.canRedo());
            proc.redo();
            expect (proc.getSampleFile (0) == randomKick, "Retablir : le kick tire au hasard revient");
            proc.pollHistory (false);
            proc.pollHistory (false);

            // Un pas ajoute puis annule (meme sans attendre que l'historique l'ait note)
            const auto stepBefore = proc.getStep (1, 5);
            proc.setStep (1, 5, stepBefore == stepOff ? (uint8_t) stepOn : (uint8_t) stepOff);
            proc.undo();
            expectEquals ((int) proc.getStep (1, 5), (int) stepBefore);
            expect (proc.getSampleFile (0) == randomKick, "annuler le pas ne change pas le son");
            proc.pollHistory (false);
            proc.pollHistory (false);

            // Souris enfoncee : pas de pas note tant que le geste n'est pas fini, puis un seul
            proc.setStep (2, 7, stepOff);
            proc.setStep (2, 8, stepOff);
            for (int i = 0; i < 3; ++i)
                proc.pollHistory (false);
            proc.setStep (2, 7, stepOn);
            proc.pollHistory (true);
            proc.setStep (2, 8, stepOn);
            proc.pollHistory (true);
            proc.pollHistory (true);
            proc.pollHistory (false);
            proc.undo();
            expectEquals ((int) proc.getStep (2, 7), (int) stepOff);
            expectEquals ((int) proc.getStep (2, 8), (int) stepOff);
            expect (proc.getSampleFile (0) == randomKick);
            // Un nouveau changement apres Annuler : plus rien a retablir
            proc.pollHistory (false);
            proc.pollHistory (false);
            proc.pollHistory (false);
            proc.setStep (3, 1, stepOn);
            proc.pollHistory (false);
            proc.pollHistory (false);
            expect (! proc.canRedo());
            ignoreUnused (kickB);
            db.removeFolder (lib);
        }

        beginTest ("export : boucle d'origine, une note par tranche, mutes = notes absentes");
        {
            ExportRequest req;
            req.bpm = 60.0;
            req.sampleRate = 48000.0;
            req.bars = 1;
            req.exportRoot = dir.getChildFile ("Exports");
            req.jobsDir = dir.getChildFile ("Jobs");
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            auto& lane = req.lanes[0];
            lane.name = "Drums";
            lane.loop = true;
            lane.sample = SampleData::load (loopFile, formats, 40.0);
            lane.sample->loopBpm = 120.0;
            lane.sample->loopBeats = 4;
            lane.loopSteps.assign (16, stepOn);
            lane.loopSteps[4] = stepOff;
            const auto res = exportBeat (req);
            expect (res.ok, res.error);
            expectEquals (res.sampleFiles[0].getFileName(), "Drums - " + loopFile.getFileName());
            expect (res.sampleFiles[0].hasIdenticalContentTo (loopFile), "boucle d'origine, non modifiee");
            expectEquals (res.midiFiles.size(), 1);
            const auto rendered = SampleData::load (res.loopFiles[0], formats, 40.0);   // glisser-deposer : boucle rendue
            expect (rendered != nullptr);
            if (rendered != nullptr)
            {
                expectEquals (rendered->buffer.getNumSamples(), 192000);     // 1 mesure a 60 BPM
                expectWithinAbsoluteError (rendered->buffer.getSample (0, 2 * 12000 + 3000), 3.0f / 20.0f, 0.002f);
                expectWithinAbsoluteError (rendered->buffer.getSample (0, 4 * 12000 + 3000), 0.0f, 0.001f);
            }
            const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
            const auto simpler = job["tracks"][0]["simpler"];
            expectEquals (simpler["mode"].toString(), juce::String ("slicing"));
            expectEquals (simpler["slices"].size(), 16);
            expectEquals ((int) simpler["slices"][1], lane.sample->sliceStart (1));
            const auto notes = job["tracks"][0]["notes"];
            expectEquals (notes.size(), 15);                       // le 1/16 n° 4 est mute
            expectEquals ((int) notes[3][0], firstSliceNote + 3);
            expectEquals ((int) notes[4][0], firstSliceNote + 5);
            expectEquals ((double) notes[4][1], 1.25);
            expectEquals ((double) notes[4][2], 0.25);

            // Dans Ableton : la boucle d'origine en clip audio, le 1/16 mute = une marche du Gain de l'Utility
            const auto audio = job["tracks"][0]["audio"];
            expect (audio.isObject(), "boucle exportee en audio");
            expectEquals ((double) audio["loopBeats"], 4.0);
            expectEquals ((double) job["tracks"][0]["lengthBeats"], 4.0);
            expectEquals (audio["mutes"].size(), 1);
            expectEquals ((double) audio["mutes"][0][0], 1.0);
            expectEquals ((double) audio["mutes"][0][1], 0.25);

            // Glissee vers Ableton : la boucle d'origine (Ableton en fait le clip audio), la demande en .drop
            auto dropRequest = req;
            dropRequest.dropToken = "dk123456";
            const auto dropped = exportBeat (dropRequest);
            expect (dropped.ok, dropped.error);
            expectEquals (dropped.dragFile.getFileName(), juce::String ("Drums dk123456.wav"));
            expect (dropped.dragFile.hasIdenticalContentTo (loopFile));
            expectEquals (dropped.jobFile.getFileExtension(), juce::String (".drop"));
        }

        beginTest ("loop plus longue que le motif : la grille fait la longueur de la boucle ; plus courte : mutes par tour");
        {
            LaneExport lane;
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            lane.loop = true;
            lane.sample = SampleData::load (loopFile, formats, 40.0);
            lane.sample->loopBpm = 120.0;
            lane.sample->loopBeats = 4;                   // 1 mesure, motif de 2 mesures : la grille fait le motif
            lane.loopSteps.assign (32, stepOn);
            expectEquals (laneLengthBeats (lane, 2), 8.0);
            lane.loopSteps[2] = lane.loopSteps[18] = stepOff;   // le meme 1/16 a chaque tour : clip audio d'1 mesure
            auto audio = audioLoopFor (lane, 0.0f, 2);
            expect (audio.ok);
            expectEquals (audio.clipBeats, 4.0);
            expectEquals ((int) audio.mutes.size(), 1);
            lane.loopSteps[18] = stepOn;                  // un tour different de l'autre : repli sur le Simpler
            expect (! audioLoopFor (lane, 0.0f, 2).ok);

            lane.sample->loopBeats = 32;                  // 8 mesures, motif d'1 mesure
            lane.loopSteps.assign (128, stepOn);
            expectEquals (laneLengthBeats (lane, 1), 32.0);
            audio = audioLoopFor (lane, 0.0f, 1);
            expect (audio.ok);
            expectEquals (audio.clipBeats, 32.0);
        }

        dir.deleteRecursively();
    }
};

static LoopModeTests loopModeTests;


//==============================================================================
class ColourTests : public juce::UnitTest
{
public:
    ColourTests() : juce::UnitTest ("Couleurs des types de piste") {}

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("dovaky-colours");
        dir.createDirectory();
        beginTest ("couleurs des types : choisies, gardees, remises par defaut");
        {
            const DovakyBeatProcessor before;   // la bibliotheque partagee lit ses couleurs a l'ouverture : que ce soit fait
            juce::PropertiesFile::Options o;
            o.applicationName = "colours";
            o.filenameSuffix = ".settings";
            juce::PropertiesFile settings (dir.getChildFile ("colours.settings"), o);
            resetCategoryColours (settings);
            expect (categoryColour (catKick) == defaultCategoryColour (catKick));
            setCategoryColour (settings, catKick, juce::Colours::red);
            setCategoryColour (settings, catSnare, juce::Colours::red);
            expect (categoryColour (catKick) == juce::Colours::red);
            expect (hasCustomCategoryColour (catSnare));
            expect (! hasCustomCategoryColour (catBass));
            settings.saveIfNeeded();
            resetCategoryColours (settings);                  // efface en memoire...
            juce::PropertiesFile reread (dir.getChildFile ("colours.settings"), o);
            reread.setValue ("typeColours", "kick=ffff0000,snare=ffff0000");
            loadCategoryColours (reread);                     // ... et relit
            expect (categoryColour (catSnare) == juce::Colours::red);
            DovakyBeatProcessor proc;
            proc.setCategory (0, catKick);
            expect (proc.getLaneColour (0) == juce::Colours::red, "la piste prend la couleur de son type");
            resetCategoryColours (reread);
            expect (categoryColour (catKick) == defaultCategoryColour (catKick));
        }
        dir.deleteRecursively();
    }
};

static ColourTests colourTests;

//==============================================================================
class FxTests : public juce::UnitTest
{
public:
    FxTests() : juce::UnitTest ("Dovaky FX : types, calage, pitch, glisser") {}

    static int bits (std::initializer_list<int> types)
    {
        int mask = 0;
        for (int t : types)
            mask |= fxTypeBit (t);
        return mask;
    }

    static void setParam (fxp::FxProcessor& p, const juce::String& id, float value)
    {
        auto* param = p.apvts.getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    static juce::MouseEvent mouse (juce::Component& c, juce::Point<float> at, juce::Point<float> from, bool dragged, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, from, now, 1, dragged };
    }

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("dovaky-fx");
        dir.createDirectory();

        beginTest ("classement : un son peut avoir plusieurs types");
        expectEquals (fxTypesFor ("Pack/FX/Riser_01.wav", {}), bits ({ fxRiser }));
        expectEquals (fxTypesFor ("Pack/FX/Uplifter_Bright_02.wav", {}), bits ({ fxRiser }));
        expectEquals (fxTypesFor ("Pack/FX/Riser_White_Noise_01.wav", {}), bits ({ fxRiser, fxNoise }));
        expectEquals (fxTypesFor ("Pack/FX/Build_Up_03.wav", {}), bits ({ fxRiser }));
        expectEquals (fxTypesFor ("Pack/FX/Vocal_Riser_04.wav", {}), bits ({ fxRiser, fxVoice }));
        expectEquals (fxTypesFor ("Pack/FX/Synth_Downlifter_03.wav", {}), bits ({ fxDownlifter, fxSynth }));
        expectEquals (fxTypesFor ("Pack/FX/Down_Sweep_04.wav", {}), bits ({ fxDownlifter, fxTransition }));
        expectEquals (fxTypesFor ("Pack/FX/Downer_05.wav", {}), bits ({ fxDownlifter }));
        expectEquals (fxTypesFor ("Pack/FX/Impact_Boom_06.wav", {}), bits ({ fxImpact }));
        expectEquals (fxTypesFor ("Pack/FX/Sub_Drop_07.wav", {}), bits ({ fxImpact, fxSub }));
        expectEquals (fxTypesFor ("Pack/FX/Whoosh_08.wav", {}), bits ({ fxTransition }));
        expectEquals (fxTypesFor ("Pack/FX/FX_09.wav", { "fx", "risers", "synth" }), bits ({ fxRiser, fxSynth }), "tags Splice");
        expectEquals (fxTypesFor ("Pack/FX/Riser_09.wav", { "fx", "impacts", "noise" }), bits ({ fxRiser, fxNoise }), "le nom l'emporte sur les tags");
        expectEquals (fxTypesFor ("Pack/Risers/FX_10.wav", {}), bits ({ fxRiser }), "dossier");
        expectEquals (fxTypesFor ("Pack/Vocal FX/Riser_11.wav", {}), bits ({ fxRiser, fxVoice }), "dossier Vocal FX");
        expectEquals (fxTypesFor ("Vocal House/FX/Impact_12.wav", {}), bits ({ fxImpact }), "le nom du pack ne compte pas");
        expectEquals (fxTypesFor ("Pack/FX/Zorp_13.wav", {}), 0, "sans type");
        expectEquals (classifyLoopPath ("Pack/Loops/Riser_8_Bars_128.wav"), (int) catFx, "riser en boucle : FX, pas une boucle de batterie");
        expectEquals (classifyLoopPath ("Pack/Loops/Synth_FX_Loop_128.wav"), (int) catFx);
        expectEquals (classifyLoopPath ("Pack/Loops/Synth_Loop_128.wav"), -1, "boucle melodique : toujours ecartee");
        expectEquals (classifySamplePath ("Pack/One Shots/Impact_Boom_01.wav"), (int) catFx);
        expect (isFxInContext (catVocal, "Pack/Vocal FX/Vox_01.wav", {}) && isFxInContext (cat808, "Pack/FX/Sub_01.wav", {}));
        expect (! isFxInContext (catVocal, "Pack/Vocals/Vox_01.wav", {}) && ! isFxInContext (catKick, "Pack/FX/Kick_01.wav", {}));
        for (int t = fxAnyType; t < numFxTypes; ++t)
            expectEquals (fxTypeFromId (fxTypeId (t)), t);

        beginTest ("calage : le riser arrive sur la position, libre ou non, et le cycle contient le FX");
        {
            auto t = fxp::makeTiming (true, 0.0, 8.0, 32.0);        // riser de 2 mesures, toutes les 8 mesures
            expectEquals (t.cycle, 32.0);
            expectEquals (t.start, 24.0);
            t = fxp::makeTiming (true, 4.37, 6.0, 32.0);            // hors grille
            expectWithinAbsoluteError (t.start, 30.37, 1.0e-9);
            t = fxp::makeTiming (false, 2.13, 3.0, 4.0);
            expectWithinAbsoluteError (t.start, 2.13, 1.0e-9);
            t = fxp::makeTiming (false, 0.0, 17.0, 4.0);            // plus long que le cycle : il double jusqu'a 8 mesures
            expectEquals (t.cycle, 32.0);
            expectEquals (fxp::wrapBeat (-1.0, 4.0), 3.0);
            expectEquals (fxp::wrapBeat (4.0, 4.0), 0.0);
        }

        const auto fxDir = dir.getChildFile ("Lib/Pack/FX");
        fxDir.createDirectory();
        const auto voxDir = dir.getChildFile ("Lib/Pack/Vocal FX");
        voxDir.createDirectory();
        writeTestSample (fxDir, "Riser_Long_01.wav", 4 * 48000, 0.5f, false);
        writeTestSample (fxDir, "Riser_Short_02.wav", 48000, 0.5f, false);
        const auto technoDir = dir.getChildFile ("Lib/Techno Pack/FX");
        technoDir.createDirectory();
        writeTestSample (technoDir, "Synth_Riser_03.wav", 3 * 48000, 0.5f, false);
        writeTestSample (fxDir, "Downlifter_03.wav", 2 * 48000, 0.5f, false);
        writeTestSample (fxDir, "Impact_Boom_04.wav", 72000, 0.5f, false);
        writeTestSample (fxDir, "Whoosh_05.wav", 48000, 0.5f, false);
        writeTestSample (voxDir, "Vox_06.wav", 48000, 0.5f, false);
        writeTestSample (dir.getChildFile ("Lib/Pack"), "Kick_01.wav", 4800, 0.5f, false);
        SampleDatabase db (dir.getChildFile ("data"), false);
        for (auto& f : db.getFolders())
            db.removeFolder (f);
        db.addFolder (dir.getChildFile ("Lib"));
        db.scanNow();
        const auto whoosh = fxDir.getChildFile ("Whoosh_05.wav"), synthRiser = technoDir.getChildFile ("Synth_Riser_03.wav");

        beginTest ("base : FX par type et par duree");
        {
            expectEquals (db.getFxFiles (fxRiser).size(), 3);
            expectEquals (db.getFxFiles (fxSynth).size(), 1);
            expect (db.getFxFiles (fxSynth)[0] == synthRiser && db.getFxFiles (fxRiser).contains (synthRiser), "dans ses deux types");
            expectEquals (db.getFxFiles (fxDownlifter).size(), 1);
            expectEquals (db.getFxFiles (fxImpact).size(), 1);
            expectEquals (db.getFxFiles (fxTransition).size(), 1);
            expectEquals (db.getFxFiles (fxVoice).size(), 1, "voix du dossier Vocal FX");
            expectEquals (db.getFxFiles (fxSub).size(), 0);
            expectEquals (db.getFxFiles (fxAnyType).size(), 7, "tous les FX");
            expectEquals (db.getFxFiles (fxRiser, {}, 2.0, 3.5).size(), 1);
            expectEquals (db.getFxTypes (whoosh), bits ({ fxTransition }));
            expectEquals (db.getFiles (catKick).size(), 1);
            expectEquals (db.getFiles (catVocal).size(), 1, "la voix reste aussi une voix pour Dovaky Beat");
            expect (! db.getFiles (anyCategory).contains (whoosh), "les FX ne vont pas sur les pistes");
        }

        beginTest ("bibliotheque partagee : Dovaky Beat et Dovaky FX voient les changements l'un de l'autre");
        {
            SampleDatabase other (dir.getChildFile ("data"), false);
            const auto more = dir.getChildFile ("More");
            more.createDirectory();
            writeTestSample (more, "Impact_New_01.wav", 48000, 0.5f, false);
            // Des sons deja anciens, une bibliotheque ecrite il y a une minute : une reecriture se verrait a sa date
            const auto before = juce::Time::getCurrentTime() - juce::RelativeTime::minutes (1);
            for (const auto& e : juce::RangedDirectoryIterator (dir.getChildFile ("Lib"), true, "*.wav"))
                expect (e.getFile().setLastModificationTime (before));
            db.scanNow();
            expect (db.getCacheFile().setLastModificationTime (before));
            const auto stamp = db.getCacheFile().getLastModificationTime();
            db.scanNow();
            expect (db.getCacheFile().getLastModificationTime() == stamp, "rien de neuf : la bibliotheque n'est pas reecrite");
            other.addFolder (more);
            other.scanNow();
            expectEquals (other.getFxFiles (fxImpact).size(), 2);
            db.scanNow();
            expect (db.getFolders().contains (more), "le dossier ajoute dans l'autre plugin");
            expectEquals (db.getFxFiles (fxImpact).size(), 2);
            db.removeFolder (more);
            other.scanNow();
            expect (! other.getFolders().contains (more), "et retire");
            expectEquals (other.getFxFiles (fxImpact).size(), 1);
        }

        // Un FX d'1 s (2 temps a 120 BPM) dont la tranche k de 6000 echantillons vaut (k + 1) / 10
        juce::AudioBuffer<float> stepped (1, 48000);
        for (int i = 0; i < 48000; ++i)
            stepped.setSample (0, i, (float) (i / 6000 + 1) / 10.0f);
        const auto fxFile = dir.getChildFile ("Stepped_FX.wav");
        writeWav (fxFile, stepped, 48000.0);

        const int riser = 0, down = 1, impact = 2, free = 3;
        fxp::FxProcessor proc;
        proc.setDatabase (&db);
        setParam (proc, "normalize", 0.0f);
        setParam (proc, "loop", 0.0f);   // toutes les mesures
        FakeHead head;
        proc.setPlayHead (&head);
        proc.prepareToPlay (48000.0, 512);

        auto render = [&] (double startPpq, int totalSamples)
        {
            juce::AudioBuffer<float> out (2, totalSamples), block (2, 512);
            out.clear();
            juce::MidiBuffer midi;
            const double samplesPerBeat = 48000.0 * 60.0 / head.bpm;
            for (int pos = 0; pos < totalSamples; pos += 512)
            {
                const int n = juce::jmin (512, totalSamples - pos);
                block.setSize (2, n, false, false, true);
                head.ppq = startPpq + pos / samplesPerBeat;
                proc.processBlock (block, midi);
                for (int ch = 0; ch < 2; ++ch)
                    out.copyFrom (ch, pos, block, ch, 0, n);
            }
            return out;
        };
        /** Debuts des FX : echantillons ou le signal passe de 0 a la 1re tranche. */
        auto starts = [] (const juce::AudioBuffer<float>& b)
        {
            std::vector<int> result;
            const float* d = b.getReadPointer (0);
            for (int i = 0; i < b.getNumSamples(); ++i)
                if (std::abs (d[i]) > 0.05f && (i == 0 || std::abs (d[i - 1]) < 0.01f))
                    result.push_back (i);
            return result;
        };

        beginTest ("au depart : riser, downlifter, impact, puis trois pistes sans type");
        expectEquals (proc.getType (0), (int) fxRiser);
        expectEquals (proc.getType (1), (int) fxDownlifter);
        expectEquals (proc.getType (2), (int) fxImpact);
        for (int i = 3; i < fxp::numTracks; ++i)
            expectEquals (proc.getType (i), fxAnyType);

        beginTest ("impact : joue sur la position choisie, meme hors grille, a l'echantillon pres");
        expect (proc.loadSound (impact, fxFile));
        proc.setPosition (impact, 1.1);
        {
            const auto out = render (0.0, 4 * 96000);              // 4 mesures
            const auto s = starts (out);
            expectEquals ((int) s.size(), 4);
            for (size_t i = 0; i < s.size(); ++i)
                expectEquals (s[i], 26400 + (int) i * 96000);
            expectWithinAbsoluteError (out.getSample (0, 26400 + 47000), 0.8f, 0.01f);
            expectWithinAbsoluteError (out.getSample (0, 26400 + 49000), 0.0f, 1.0e-4f);
        }

        beginTest ("piste coupee : silence ; ecoute : joue tout de suite, meme a l'arret");
        setParam (proc, "f3_on", 0.0f);
        expectEquals (render (0.0, 96000).getMagnitude (0, 0, 96000), 0.0f);
        head.playing = false;
        proc.preview (impact);
        expectWithinAbsoluteError (render (0.0, 4096).getSample (0, 0), 0.1f, 0.01f);
        expect (proc.isPreviewing (impact), "le bouton play devient stop");
        proc.stopPreview (impact);
        expectWithinAbsoluteError (render (0.0, 4096).getMagnitude (0, 1024, 3072), 0.0f, 1.0e-6f);   // stop : coupe en 3 ms
        expect (! proc.isPreviewing (impact));
        proc.preview (impact);
        render (0.0, 48000 + 4096);                                // ecoute jusqu'au bout : le bouton redevient play
        expect (! proc.isPreviewing (impact));
        head.playing = true;

        beginTest ("riser : arrive pile sur la position choisie");
        expect (proc.loadSound (riser, fxFile));
        {
            expectEquals (proc.getTiming (riser).start, 2.0);
            const auto out = render (0.0, 2 * 96000);
            const auto s = starts (out);
            expectEquals ((int) s.size(), 2);
            if (s.size() == 2)
            {
                expectEquals (s[0], 48000);
                expectEquals (s[1], 48000 + 96000);
            }
            expectWithinAbsoluteError (out.getSample (0, 95999), 0.8f, 0.01f);   // derniere tranche juste avant la mesure
        }

        beginTest ("pitch : la duree change, le riser arrive toujours au meme endroit");
        setParam (proc, "f1_pitch", 12.0f);
        {
            expectWithinAbsoluteError (proc.getTiming (riser).length, 1.0, 1.0e-9);
            const auto out = render (0.0, 96000);
            const auto s = starts (out);
            expectEquals ((int) s.size(), 1);
            expectEquals (s.empty() ? 0 : s[0], 72000, "une octave plus haut : deux fois plus court");
            expectWithinAbsoluteError (out.getSample (0, 95990), 0.8f, 0.01f);
        }
        setParam (proc, "f1_pitch", -12.0f);
        {
            expectWithinAbsoluteError (proc.getTiming (riser).length, 4.0, 1.0e-9);
            const auto out = render (0.0, 96000);
            expectWithinAbsoluteError (out.getSample (0, 500), 0.1f, 0.01f);
            expectWithinAbsoluteError (out.getSample (0, 95900), 0.8f, 0.01f, "une octave plus bas : toute la mesure");
        }
        setParam (proc, "f1_pitch", 0.0f);

        beginTest ("lecture lancee au milieu du riser, ou riser deplace pendant la lecture : il part au bon endroit");
        {
            const auto out = render (2.5, 4096);                   // 1/2 temps (12000 echantillons) dans le riser
            expectWithinAbsoluteError (out.getSample (0, 0), 0.3f, 0.01f);
            expectWithinAbsoluteError (out.getSample (0, 1000), 0.3f, 0.01f);
            render (2.0, 24576);                                   // la tete avance jusqu'a 3.024
            proc.setPosition (riser, 0.5);                         // il commence maintenant a 2.5
            const auto moved = render (2.0 + 24576 / 24000.0, 2048);
            expectWithinAbsoluteError (moved.getSample (0, 1000), 0.3f, 0.01f);
            proc.setPosition (riser, 2.0);                         // il finit maintenant avant la tete
            const auto gone = render (2.0 + 26624 / 24000.0, 2048);
            expectWithinAbsoluteError (gone.getMagnitude (0, 1024, 1024), 0.0f, 1.0e-6f);
            proc.setPosition (riser, 0.0);
        }

        beginTest ("le morceau boucle sur le meme passage : le FX rejoue a chaque tour");
        for (int turn = 0; turn < 3; ++turn)
            expectEquals ((int) starts (render (0.0, 96000)).size(), 1);

        beginTest ("arret de l'hote : le FX s'arrete");
        {
            render (2.0, 2048);
            head.playing = false;
            const auto out = render (2.1, 2048);
            expectWithinAbsoluteError (out.getMagnitude (0, 1024, 1024), 0.0f, 1.0e-6f);
            head.playing = true;
        }

        beginTest ("frise : un clic ne deplace rien ; on attrape la forme d'onde et elle suit, sur la grille ou non");
        {
            fxp::FxTimeline timeline (proc, impact);
            timeline.setBounds (0, 0, 802, 60);                    // zone utile : 800 px pour 4 temps
            proc.setPosition (impact, 1.0);                        // de 200 a 600 px
            proc.setGridChoice (3);                                // au temps
            auto drag = [&] (float from, float to, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
            {
                const juce::Point<float> a (1.0f + from, 30.0f), b (1.0f + to, 30.0f);
                timeline.mouseDown (mouse (timeline, a, a, false, mods));
                timeline.mouseDrag (mouse (timeline, b, a, true, mods));
                const double during = proc.getPosition (impact);
                timeline.mouseUp (mouse (timeline, b, a, true, mods));
                return during;
            };
            drag (500.0f, 500.0f);
            expectEquals (proc.getPosition (impact), 1.0, "un clic");
            drag (500.0f, 501.5f);
            expectEquals (proc.getPosition (impact), 1.0, "un clic qui tremble");
            drag (50.0f, 400.0f);
            expectEquals (proc.getPosition (impact), 1.0, "a cote de la forme d'onde : rien");
            expectEquals (drag (500.0f, 690.0f), 1.0, "le son ne bouge qu'une fois lache");
            expectEquals (proc.getPosition (impact), 2.0, "+0,95 temps : au temps");
            drag (500.0f, 526.0f, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
            expectWithinAbsoluteError (proc.getPosition (impact), 2.13, 1.0e-6, "Maj : libre");
            proc.setGridChoice (0);
            drag (500.0f, 460.0f);
            expectWithinAbsoluteError (proc.getPosition (impact), 1.93, 1.0e-6, "grille coupee : libre");
            drag (500.0f, 0.0f);
            expectWithinAbsoluteError (proc.getPosition (impact), 3.43, 1.0e-6, "au-dela du debut : la fin du cycle");
            proc.setGridChoice (1);
            drag (750.0f, 761.0f);
            expectWithinAbsoluteError (proc.getPosition (impact), 3.5, 1.0e-6, "au 1/16");
            expect (timeline.isOverSound (1.0f + 750.0f) && timeline.isOverSound (1.0f + 100.0f), "a cheval sur la fin du cycle");
            expect (! timeline.isOverSound (1.0f + 500.0f));
        }

        beginTest ("duree mini / maxi, entendue (pitch compris) ; reglage de toutes les pistes");
        {
            fxp::FxProcessor p;
            p.setDatabase (&db);
            expectEquals (p.candidates (riser).size(), 3);
            p.setSecondsRange (riser, 2.0, 0.0);
            expectEquals (p.candidates (riser).size(), 2, "3 s et 4 s");
            p.setSecondsRange (riser, 2.0, 3.5);
            expectEquals (p.candidates (riser).size(), 1);
            setParam (p, "f1_pitch", 12.0f);
            expect (p.candidates (riser)[0].getFileName() == "Riser_Long_01.wav", "4 s une octave plus haut : 2 s entendues");
            bool mixed = false;
            double low = 0.0, high = 0.0;
            p.getSecondsRangeForAll (low, high, mixed);
            expect (mixed);
            p.setSecondsRangeForAll (0.5, 30.0);
            p.getSecondsRangeForAll (low, high, mixed);
            expect (! mixed && low > 0.49 && high <= 0.0, "tout en haut : pas de maximum");

            fxp::TimeRange range;
            range.setBounds (0, 0, 202, 26);
            int done = 0;
            range.onDone = [&] { ++done; };
            const juce::Point<float> a (7.0f, 13.0f), b (101.0f, 13.0f);
            range.mouseDown (mouse (range, a, a, false));
            range.mouseUp (mouse (range, a, a, false));
            expect (range.getMinimum() <= 0.0 && done == 0, "un clic ne change rien");
            range.mouseDown (mouse (range, a, a, false));
            range.mouseDrag (mouse (range, b, a, true));
            range.mouseUp (mouse (range, b, a, true));
            expectWithinAbsoluteError (range.getMinimum(), 5.5, 0.01);   // 30 s x 0.5^2.5 = 5.3
            expect (range.getMaximum() <= 0.0 && done == 1);
            expectEquals (range.getText(), juce::String ("> 5.5 s"));
        }

        beginTest ("style de toutes les pistes ; changer de type");
        {
            fxp::FxProcessor p;
            p.setDatabase (&db);
            bool mixed = false;
            p.setStyleForAll ("techno");
            expectEquals (p.getStyleForAll (mixed), juce::String ("techno"));
            expect (! mixed);
            expectEquals (p.candidates (riser).size(), 1);
            p.setStyle (down, "house");
            p.getStyleForAll (mixed);
            expect (mixed);
            p.setStyleForAll ({});

            // Le son est aussi du nouveau type : il est garde et ne bouge pas (sa position se lit sur sa fin)
            expect (p.loadSound (free, synthRiser));
            p.setPosition (free, 4.0);
            const double start = p.getTiming (free).start;
            p.setType (free, fxRiser);
            expect (p.getFile (free) == synthRiser);
            expectWithinAbsoluteError (p.getPosition (free), 10.0, 1.0e-6);
            expectWithinAbsoluteError (p.getTiming (free).start, start, 1.0e-6);
            p.setType (free, fxSynth);
            expect (p.getFile (free) == synthRiser);
            expectWithinAbsoluteError (p.getTiming (free).start, start, 1.0e-6);
            // Sinon un autre son est tire
            p.setType (free, fxVoice);
            expectEquals (p.getFile (free).getFileName(), juce::String ("Vox_06.wav"));
            p.setType (free, fxSub);
            expectEquals (p.getFile (free).getFileName(), juce::String ("Vox_06.wav"), "aucun sub : le son reste");
            expect (p.getStatus().contains ("Sub"));
            p.setType (4, fxTransition);
            expect (p.getFile (4) == whoosh, "piste vide : un son du type choisi");
        }

        beginTest ("etat : tout est garde, meme le chemin d'un son introuvable ; annuler / retablir");
        {
            fxp::FxProcessor p;
            p.setDatabase (&db);
            p.loadSound (free, fxFile);
            p.setType (5, fxNoise);
            p.setStyle (free, "techno|house");
            p.setSecondsRange (free, 1.0, 6.0);
            p.setPosition (free, 5.375);
            p.setGridChoice (0);
            setParam (p, "f4_pitch", -3.0f);
            setParam (p, "f4_vol", -6.0f);
            setParam (p, "loop", 4.0f);
            const auto gone = dir.getChildFile ("Gone.wav");
            fxFile.copyFileTo (gone);
            p.loadSound (down, gone);
            juce::MemoryBlock state;
            p.getStateInformation (state);
            gone.deleteFile();

            fxp::FxProcessor copy;
            copy.setDatabase (&db);
            copy.setStateInformation (state.getData(), (int) state.getSize());
            expect (copy.getFile (free) == fxFile && copy.getSample (free) != nullptr);
            expectEquals (copy.getType (5), (int) fxNoise);
            expectEquals (copy.getType (free), fxAnyType);
            expectEquals (copy.getStyle (free), juce::String ("techno|house"));
            expectEquals (copy.getMinSeconds (free), 1.0);
            expectEquals (copy.getMaxSeconds (free), 6.0);
            expectEquals (copy.getPosition (free), 5.375);
            expectEquals (copy.getPitch (free), -3);
            expectEquals (copy.getLoopBeats(), 64.0);
            expectEquals (copy.getGridChoice(), 0);
            expect (copy.getFile (down) == gone && copy.getSample (down) == nullptr, "fichier absent : son chemin reste");
            expect (copy.getSample (riser) == nullptr && copy.getFile (riser) == juce::File());

            for (int k = 0; k < 4; ++k)
                copy.pollHistory (false);
            copy.setPosition (free, 9.0);
            copy.loadSound (free, whoosh);
            for (int k = 0; k < 4; ++k)
                copy.pollHistory (false);
            copy.undo();
            expect (copy.getFile (free) == fxFile);
            expectEquals (copy.getPosition (free), 5.375);
            copy.redo();
            expect (copy.getFile (free) == whoosh);
            expectEquals (copy.getPosition (free), 9.0);
        }

        // Un vrai son : un accord de deux notes (220 Hz a gauche, 330 Hz a droite), 1,7 s, qui monte
        const auto toneFile = dir.getChildFile ("Tone_Riser.wav");
        const int toneLength = (int) (1.7 * 48000);
        juce::AudioBuffer<float> tone (2, toneLength);
        for (int i = 0; i < toneLength; ++i)
            for (int ch = 0; ch < 2; ++ch)
                tone.setSample (ch, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * (ch == 0 ? 220.0 : 330.0) * i / 48000.0));
        writeWav (toneFile, tone, 48000.0);
        auto frequency = [] (const juce::AudioBuffer<float>& b, int ch, int from, int count)
        {
            int crossings = 0, first = -1, last = 0;
            const float* d = b.getReadPointer (ch);
            for (int i = from + 1; i < from + count; ++i)
                if (d[i - 1] < 0.0f && d[i] >= 0.0f)
                {
                    if (first < 0)
                        first = i;
                    last = i;
                    ++crossings;
                }
            return crossings > 1 ? (crossings - 1) * 48000.0 / (last - first) : 0.0;
        };
        auto waitFor = [] (fxp::FxProcessor& p, int track)
        {
            for (int k = 0; k < 2000 && p.isStretching (track); ++k)
                juce::Thread::sleep (5);
            return ! p.isStretching (track);
        };

        beginTest ("allongement : la longueur change, pas la hauteur ni le niveau ; les attaques restent en place");
        {
            for (const double factor : { 0.6, 1.0, 1.37, 2.5 })
            {
                const int length = (int) (toneLength * factor);
                const auto b = fxp::stretchToLength (tone, 1.0, length);
                expectEquals (b.getNumSamples(), length);
                expectWithinAbsoluteError (frequency (b, 0, 6000, length - 12000), 220.0, 0.6);
                expectWithinAbsoluteError (frequency (b, 1, 6000, length - 12000), 330.0, 0.9);
                expectWithinAbsoluteError (b.getRMSLevel (0, 6000, length - 12000), 0.3536f, 0.02f);
            }
            const auto up = fxp::stretchToLength (tone, 2.0, 96000);
            expectWithinAbsoluteError (frequency (up, 0, 6000, 84000), 440.0, 1.2, "une octave plus haut, meme longueur");
            const auto same = fxp::stretchToLength (tone, 1.0, toneLength);
            float worst = 0.0f;
            for (int i = 4096; i < toneLength - 4096; ++i)
                worst = juce::jmax (worst, std::abs (same.getSample (0, i) - tone.getSample (0, i)));
            expect (worst < 0.001f, "sans allongement : le son d'origine");
            std::atomic<bool> cancel { true };
            expectEquals (fxp::stretchToLength (tone, 1.0, 96000, &cancel).getNumSamples(), 0);
        }

        beginTest ("longueur calee : libre, la plus proche, choisie");
        expectEquals (fxp::fitBeats (0, 7.0), 0.0);
        expectEquals (fxp::fitBeats (fxp::fitNearest, 7.0), 8.0);
        expectEquals (fxp::fitBeats (fxp::fitNearest, 5.0), 4.0);
        expectEquals (fxp::fitBeats (fxp::fitNearest, 0.3), 2.0);
        expectEquals (fxp::fitBeats (fxp::fitNearest, 500.0), 64.0);
        expectEquals (fxp::fitBeats (5, 7.0), 16.0);

        beginTest ("riser cale au tempo : exactement les mesures choisies, a la bonne hauteur, et il suit le tempo");
        {
            fxp::FxProcessor p;
            p.setDatabase (&db);
            p.setRenderFolder (dir.getChildFile ("Renders"));
            setParam (p, "normalize", 0.0f);
            setParam (p, "loop", 1.0f);                            // toutes les 2 mesures
            setParam (p, "f1_fit", 3.0f);                          // 1 mesure = 2 s a 120
            FakeHead h;
            p.setPlayHead (&h);
            p.prepareToPlay (48000.0, 512);
            auto play = [&] (double ppq, int samples)
            {
                juce::AudioBuffer<float> out (2, samples), block (2, 512);
                juce::MidiBuffer midi;
                for (int pos = 0; pos < samples; pos += 512)
                {
                    const int n = juce::jmin (512, samples - pos);
                    block.setSize (2, n, false, false, true);
                    h.ppq = ppq + pos * h.bpm / (48000.0 * 60.0);
                    p.processBlock (block, midi);
                    for (int ch = 0; ch < 2; ++ch)
                        out.copyFrom (ch, pos, block, ch, 0, n);
                }
                return out;
            };
            expect (p.loadSound (riser, toneFile));
            expectEquals (p.getTiming (riser).length, 4.0);
            expectEquals (p.getTiming (riser).start, 4.0);
            expect (waitFor (p, riser), "calcul termine");
            auto out = play (0.0, 192000);
            expectWithinAbsoluteError (out.getMagnitude (0, 0, 95900), 0.0f, 1.0e-6f);
            expect (out.getMagnitude (0, 96000, 1200) > 0.3f && out.getMagnitude (0, 190800, 1200) > 0.3f, "de la mesure 2 a sa fin");
            expectWithinAbsoluteError (frequency (out, 0, 100000, 85000), 220.0, 0.6);
            expectWithinAbsoluteError (frequency (out, 1, 100000, 85000), 330.0, 0.9);

            // Le tempo change : la longueur suit tout de suite, la hauteur revient une fois le nouveau calcul fait
            h.bpm = 100.0;                                         // 1 mesure = 2,4 s = 115200 echantillons
            play (0.0, 512);
            expectEquals (p.getTiming (riser).length, 4.0);
            auto tick = [&] { for (int k = 0; k < 2; ++k) p.pollStretch(); expect (waitFor (p, riser)); };
            tick();
            out = play (0.0, 230400);
            expectWithinAbsoluteError (out.getMagnitude (0, 0, 115100), 0.0f, 1.0e-6f);
            expect (out.getMagnitude (0, 229200, 1200) > 0.3f);
            expectWithinAbsoluteError (frequency (out, 0, 120000, 100000), 220.0, 0.6);

            // Pitch : la hauteur change, pas la longueur
            setParam (p, "f1_pitch", 12.0f);
            tick();
            expectEquals (p.getTiming (riser).length, 4.0);
            out = play (0.0, 230400);
            expectWithinAbsoluteError (frequency (out, 0, 120000, 100000), 440.0, 1.2);

            // L'ecoute attend le calcul : jamais a une mauvaise hauteur
            h.playing = false;
            play (0.0, 1024);
            expect (p.loadSound (riser, toneFile));
            p.preview (riser);
            expect (waitFor (p, riser));
            expectWithinAbsoluteError (frequency (play (0.0, 48000), 0, 8000, 38000), 440.0, 1.5);

            // Libre a nouveau
            setParam (p, "f1_fit", 0.0f);
            setParam (p, "f1_pitch", 0.0f);
            tick();
            expectWithinAbsoluteError (p.getTiming (riser).length, 1.7 * 100.0 / 60.0, 1.0e-6);
            p.setPlayHead (nullptr);
        }

        beginTest ("glisser : un fichier tel qu'on l'entend, ou le sample d'origine");
        {
            const auto renders = dir.getChildFile ("Renders");
            fxp::FxProcessor p;
            p.setDatabase (&db);
            p.setRenderFolder (renders);
            setParam (p, "normalize", 0.0f);
            setParam (p, "loop", 1.0f);                            // 2 mesures = 4 s a 120
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            auto read = [&] (const juce::File& f)
            {
                std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
                juce::AudioBuffer<float> b (reader != nullptr ? (int) reader->numChannels : 1, reader != nullptr ? (int) reader->lengthInSamples : 1);
                b.clear();
                if (reader != nullptr)
                    reader->read (&b, 0, b.getNumSamples(), 0, true, true);
                return b;
            };
            expect (p.fileToDrag (impact) == juce::File(), "piste vide");
            p.loadSound (impact, fxFile);
            p.setPosition (impact, 1.1);
            const auto first = p.fileToDrag (impact);
            expect (first.isAChildOf (renders) && first != fxFile);
            auto b = read (first);
            expectEquals (b.getNumSamples(), 192000, "toute la frise");
            expectWithinAbsoluteError (b.getMagnitude (0, 0, 26400), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError (b.getSample (0, 26400), 0.1f, 0.01f);
            expectWithinAbsoluteError (b.getSample (0, 26400 + 47000), 0.8f, 0.01f);
            expectWithinAbsoluteError (b.getMagnitude (0, 26400 + 48000, 192000 - 74400), 0.0f, 1.0e-6f);
            expect (p.fileToDrag (impact) == first, "rien n'a change : le meme fichier");

            setParam (p, "f3_vol", 6.0f);
            const auto louder = p.fileToDrag (impact);
            expect (louder != first && first.existsAsFile(), "un ancien rendu n'est jamais remplace");
            expectWithinAbsoluteError (read (louder).getMagnitude (0, 192000), 0.8f * 1.9953f, 0.01f);   // pas d'ecretage

            p.loadSound (riser, fxFile);                           // il finit pile au bout du fichier
            setParam (p, "f1_pitch", 12.0f);
            b = read (p.fileToDrag (riser));
            expectWithinAbsoluteError (b.getMagnitude (0, 0, 168000), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError (b.getSample (0, 168010), 0.1f, 0.01f);
            expectWithinAbsoluteError (b.getSample (0, 191990), 0.8f, 0.01f);
            p.setPosition (riser, 0.5);                            // a cheval sur la boucle : la fin revient au debut
            b = read (p.fileToDrag (riser));
            expectWithinAbsoluteError (b.getSample (0, 11990), 0.8f, 0.01f);
            expectWithinAbsoluteError (b.getSample (0, 180010), 0.1f, 0.01f);

            setParam (p, "f1_fit", 3.0f);                          // cale : le rendu n'attend pas le calcul du moteur
            p.loadSound (riser, toneFile);
            p.setPosition (riser, 0.0);
            b = read (p.fileToDrag (riser));
            expectEquals (b.getNumSamples(), 192000);
            expectWithinAbsoluteError (b.getMagnitude (0, 0, 95900), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError (frequency (b, 0, 100000, 85000), 440.0, 1.2);

            p.setDraggingOriginal (true);
            expect (p.fileToDrag (riser) == toneFile);
            p.setDraggingOriginal (false);
        }

        proc.setPlayHead (nullptr);
        dir.deleteRecursively();
    }
};

static FxTests fxTests;

/** Vue compacte (par defaut) ou classique : reglage de l'ordinateur, la fenetre change de taille tout de suite. */
class ViewTests : public juce::UnitTest
{
public:
    ViewTests() : juce::UnitTest ("Vue compacte / classique") {}

    void runTest() override
    {
        beginTest ("Vue compacte par defaut, bascule en direct");
        DovakyBeatProcessor proc;
        auto& settings = proc.getDatabase().getSettings();
        const auto saved = settings.getValue ("view");
        settings.removeValue ("view");
        expect (proc.isCompactView(), "sans reglage : vue compacte");

        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
        auto* e = dynamic_cast<DovakyBeatEditor*> (editor.get());
        expect (e != nullptr && e->isCompactView());
        expectEquals (editor->getWidth(), 1040);
        expectEquals (editor->getHeight(), 560);

        e->openSoundPanel (0);
        e->setCompactView (false);
        expect (! proc.isCompactView(), "le choix est garde");
        expectEquals (editor->getWidth(), 1320);
        expectEquals (editor->getHeight(), 800);

        e->setCompactView (true);
        expectEquals (editor->getWidth(), 1040);
        e->openSoundPanel (6);   // piste MIDI sans son : le panneau s'ouvre quand meme
        editor.reset();

        if (saved.isEmpty())
            settings.removeValue ("view");
        else
            settings.setValue ("view", saved);
    }
};

static ViewTests viewTests;


/** --snapshot fichier.png : dessine l'interface hors ecran (pour verifier la mise en page). */
/** Sons synthetiques (kick = sinus qui descend, autres = bruit qui s'eteint) pour des formes d'onde credibles. */
static juce::File writeSyntheticHit (const juce::File& dir, const juce::String& name, bool kick, double decay, double seconds)
{
    const int rate = 44100, length = (int) (rate * seconds);
    juce::AudioBuffer<float> b (1, length);
    juce::Random random (name.hashCode());
    double phase = 0.0;
    for (int i = 0; i < length; ++i)
    {
        const double t = i / (double) rate;
        phase += juce::MathConstants<double>::twoPi * (45.0 + 110.0 * std::exp (-t * 30.0)) / rate;
        const double env = std::exp (-t * decay) * juce::jmin (1.0, t * 2000.0);
        const double v = kick ? std::sin (phase) : random.nextFloat() * 2.0 - 1.0;
        b.setSample (0, i, (float) (0.9 * env * v));
    }
    const auto file = dir.getChildFile (name);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (file), rate, 1, 24, {}, 0));
    if (w != nullptr)
        w->writeFromAudioSampleBuffer (b, 0, length);
    return file;
}

//==============================================================================
class MidiLaneTests : public juce::UnitTest
{
public:
    MidiLaneTests() : juce::UnitTest ("Piste MIDI : un .mid joue le son, cale sur C ; favoris") {}

    /** Rampe lente : la valeur dit ou en est la lecture du sample (donc a quelle vitesse il est joue). */
    static float ramp (double position) { return (float) (position / 96000.0 * 0.9); }

    static juce::File writeMidi (const juce::File& file)
    {
        // 2 mesures (960 ticks par temps) : C3 sur le temps 1, C4 au debut de la 2e mesure
        juce::MidiMessageSequence seq;
        seq.addEvent (juce::MidiMessage::textMetaEvent (3, "Bassline"), 0);
        seq.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 0);
        seq.addEvent (juce::MidiMessage::noteOff (1, 60), 960);
        seq.addEvent (juce::MidiMessage::noteOn (1, 72, (juce::uint8) 127), 4 * 960);
        seq.addEvent (juce::MidiMessage::noteOff (1, 72), 5 * 960);
        seq.addEvent (juce::MidiMessage::endOfTrack(), 8 * 960);
        seq.updateMatchedPairs();
        juce::MidiFile midi;
        midi.setTicksPerQuarterNote (960);
        midi.addTrack (seq);
        file.deleteFile();
        juce::FileOutputStream out (file);
        midi.writeTo (out, 1);
        return file;
    }

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("dovaky-midi");
        dir.createDirectory();

        beginTest ("lecture d'un .mid : notes, longueur en mesures entieres");
        const auto midiFile = writeMidi (dir.getChildFile ("Bassline.mid"));
        juce::String error;
        auto clip = MidiClip::load (midiFile, error);
        expect (clip != nullptr, error);
        expectEquals ((int) clip->notes.size(), 2);
        expectEquals (clip->lengthBeats, 8.0);
        expectEquals (clip->bars(), 2);
        expectEquals (clip->notes[1].note, 72);
        expectEquals (clip->notes[1].start, 4.0);
        expectEquals (clip->notes[1].length, 1.0);
        const auto copy = MidiClip::fromString (clip->notesToString(), clip->name, clip->lengthBeats);
        expectEquals ((int) copy->notes.size(), 2);
        expectEquals (copy->notes[0].velocity, 127);
        expect (isMidiFileName ("a/b/Groove.MID"));
        expect (! isMidiFileName ("a/b/Groove.wav"));

        beginTest ("plugin : deposer un .mid = mode MIDI, le clip boucle sur sa longueur (plus long que le motif)");
        juce::AudioBuffer<float> rampBuffer (1, 96000);
        for (int i = 0; i < 96000; ++i)
            rampBuffer.setSample (0, i, ramp (i));
        const auto rampFile = dir.getChildFile ("Sub_Ramp.wav");
        writeWav (rampFile, rampBuffer, 48000.0);

        DovakyBeatProcessor proc;
        exactLevels (proc);
        FakeHead head;
        proc.setPlayHead (&head);
        proc.prepareToPlay (48000.0, 512);
        expect (proc.loadMidi (0, midiFile));
        expect (proc.isMidiMode (0));
        expect (proc.loadSample (0, rampFile));
        expect (proc.isMidiMode (0), "charger un son garde le mode MIDI");
        expectEquals (proc.getLaneSteps (0), 32, "2 mesures de clip, motif d'1 mesure");
        const double root = proc.getMidiRoot (0);

        auto render = [&] (int totalSamples)
        {
            juce::AudioBuffer<float> out (2, totalSamples), block (2, 512);
            out.clear();
            juce::MidiBuffer midi;
            for (int pos = 0; pos < totalSamples; pos += 512)
            {
                const int n = juce::jmin (512, totalSamples - pos);
                block.setSize (2, n, false, false, true);
                head.ppq = pos / 24000.0;   // 120 BPM a 48 kHz
                proc.processBlock (block, midi);
                out.copyFrom (0, pos, block, 0, 0, n);
            }
            return out;
        };
        head.bpm = 120.0;
        const auto out = render (24000 * 10);
        const double r60 = std::pow (2.0, (60.0 - root) / 12.0), r72 = std::pow (2.0, (72.0 - root) / 12.0);
        expectWithinAbsoluteError (out.getSample (0, 6000), ramp (6000 * r60), 0.01f);
        expectWithinAbsoluteError (out.getSample (0, 4 * 24000 + 6000), ramp (6000 * r72), 0.01f);
        expectWithinAbsoluteError (out.getMagnitude (0, 24000 + 1000, 2 * 24000), 0.0f, 1e-4f);   // note-off : silence
        expectWithinAbsoluteError (out.getSample (0, 8 * 24000 + 6000), ramp (6000 * r60), 0.01f,
                                   "3e mesure : le clip de 2 mesures recommence");
        head.ppq = 4.5;   // 2e mesure du clip, alors que le motif ne fait qu'une mesure
        juce::AudioBuffer<float> one (2, 512);
        juce::MidiBuffer none;
        proc.processBlock (one, none);
        expectEquals (proc.getLanePlayStep (0), 18);
        expectEquals (proc.getPlayStep(), 2);

        beginTest ("le son est cale sur C : sa hauteur devient la racine");
        {
            juce::AudioBuffer<float> sine (1, 48000);
            for (int i = 0; i < 48000; ++i)
                sine.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 110.0 * i / 48000.0));
            const auto sineFile = dir.getChildFile ("Bass_A.wav");
            writeWav (sineFile, sine, 48000.0);
            proc.setCategory (0, catBass);
            expect (proc.loadSample (0, sineFile));
            expect (proc.isMidiMode (0));
            expect (proc.isMidiRootDetected (0));
            expectEquals (juce::roundToInt (proc.getMidiRoot (0)) % 12, 9, "un La");
            expect (! proc.getTuningInfo (0).available, "pas d'accordage en mode MIDI : les notes donnent la hauteur");
        }

        beginTest ("etat : mode MIDI et clip sauvegardes");
        {
            juce::MemoryBlock state;
            proc.getStateInformation (state);
            DovakyBeatProcessor other;
            other.setStateInformation (state.getData(), (int) state.getSize());
            expect (other.isMidiMode (0));
            const auto restored = other.getMidiClip (0);
            expect (restored != nullptr);
            if (restored != nullptr)
            {
                expectEquals ((int) restored->notes.size(), 2);
                expectEquals (restored->lengthBeats, 8.0);
                expectEquals (restored->notes[1].note, 72);
            }
            expect (other.getMidiFile (0) == midiFile);
        }

        beginTest ("export : Simpler en Classic cale sur C, les notes du clip, longueur du clip");
        {
            auto req = proc.makeExportRequest();
            req.exportRoot = dir.getChildFile ("Exports");
            req.jobsDir = dir.getChildFile ("Jobs");
            for (int l = 1; l < numLanes; ++l)
                req.lanes[(size_t) l].muted = true;
            const auto res = exportBeat (req);
            expect (res.ok, res.error);
            const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
            const auto track = job["tracks"][0];
            expectEquals ((double) track["lengthBeats"], 8.0);
            expectEquals (track["simpler"]["mode"].toString(), juce::String ("classic"));
            const double transpose = (double) track["simpler"]["transpose"];
            expectWithinAbsoluteError (std::fmod (transpose + 120.0, 12.0), 3.0, 0.3, "un La remonte de 3 demi-tons sur C");
            expectEquals (track["notes"].size(), 2);
            expectEquals ((int) track["notes"][1][0], 72);
            expectEquals ((double) track["notes"][1][1], 4.0);
        }

        beginTest ("glisser la piste vers Ableton : un .mid au nom du jeton, la demande attend en .drop");
        {
            auto req = proc.makeExportRequest();
            req.exportRoot = dir.getChildFile ("Exports");
            req.jobsDir = dir.getChildFile ("Jobs");
            for (int l = 1; l < numLanes; ++l)
                req.lanes[(size_t) l].muted = true;
            req.dropToken = "dkabcdef";
            const auto res = exportBeat (req);
            expect (res.ok, res.error);
            expectEquals (res.jobFile.getFileExtension(), juce::String (".drop"));
            expect (res.dragFile.getFileName().contains ("dkabcdef"));
            expectEquals (res.dragFile.getFileExtension(), juce::String (".mid"));
            juce::FileInputStream in (res.dragFile);
            juce::MidiFile dragged;
            expect (dragged.readFrom (in));
            int noteOns = 0;
            for (int t = 0; t < dragged.getNumTracks(); ++t)
                for (auto* e : *dragged.getTrack (t))
                    noteOns += e->message.isNoteOn() ? 1 : 0;
            expectEquals (noteOns, 2);
            const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
            expectEquals (job["mode"].toString(), juce::String ("drop"));
            expectEquals (job["token"].toString(), juce::String ("dkabcdef"));
            expectEquals (job["tracks"].size(), 1);
        }

        beginTest ("retour en one-shot puis en MIDI : le clip reste");
        proc.setLaneMode (0, modeShot);
        expect (! proc.isMidiMode (0));
        proc.setLaneMode (0, modeMidi);
        expect (proc.getMidiClip (0) != nullptr);

        beginTest ("editeur MIDI : clip fait de notes (tri, coupe a la fin, longueur bornee)");
        {
            std::vector<MidiNote> notes (3);
            notes[0] = { 6.0, 4.0, 48, 90 };    // depasse la fin : coupee
            notes[1] = { 1.0, 0.5, 60, 100 };
            notes[2] = { 9.0, 1.0, 62, 100 };   // commence apres la fin : ignoree
            auto c = MidiClip::fromNotes (notes, "Edit", 8.0);
            expectEquals ((int) c->notes.size(), 2);
            expectEquals (c->notes[0].note, 60, "triees par debut");
            expectEquals (c->notes[1].length, 2.0);
            expectEquals (MidiClip::fromNotes ({}, "Empty", 1.0)->lengthBeats, 4.0, "au moins une mesure");
            expectEquals (MidiClip::fromNotes ({}, "Huge", 1000.0)->lengthBeats, maxLaneBars * 4.0);
        }

        beginTest ("fichier MIDI reconnu a son en-tete, meme sans extension");
        {
            const auto noExt = dir.getChildFile ("Clip from Live");
            expect (midiFile.copyFileTo (noExt));
            expect (isMidiFile (noExt));
            expect (! isMidiFile (rampFile));
            expect (isMidiFile (juce::File ("/nowhere/Groove.mid")), "l'extension suffit");
        }

        beginTest ("clip selectionne dans Ableton : ses notes arrivent sur la piste (mode MIDI)");
        {
            proc.setLaneMode (1, modeShot);
            const auto before = proc.getMidiClip (1);
            expect (! proc.applyAbletonClipResult (1, juce::JSON::parse (R"({"ok": false, "message": "select a MIDI clip in Live first"})")));
            expect (proc.getMidiClip (1) == before);
            expect (proc.getExportStatus().contains ("select a MIDI clip"));
            expect (proc.applyAbletonClipResult (1, juce::JSON::parse (
                R"({"ok": true, "message": "", "clip": {"name": "Reese", "length": 6.0, "notes": [[40, 2.0, 1.0, 90], [36, 0.0, 0.5, 127]]}})")));
            expect (proc.isMidiMode (1));
            const auto got = proc.getMidiClip (1);
            expect (got != nullptr && got->name == "Reese");
            expectEquals (got->lengthBeats, 8.0, "6 temps : 2 mesures entieres");
            expectEquals ((int) got->notes.size(), 2);
            expectEquals (got->notes[0].note, 36);
            expectEquals (got->notes[1].velocity, 90);
        }

        beginTest ("editeur MIDI : une note jouee a l'arret (ecoute)");
        {
            head.playing = false;
            proc.setLaneMode (0, modeMidi);
            juce::AudioBuffer<float> silent (2, 512);
            juce::MidiBuffer none2;
            proc.processBlock (silent, none2);
            proc.previewNote (0, 60);
            juce::AudioBuffer<float> heard (2, 512);
            proc.processBlock (heard, none2);
            expect (heard.getMagnitude (0, 0, 512) > 0.01f, "la note s'entend");
            head.playing = true;
        }

        beginTest ("editeur MIDI : supprimer, annuler ou recevoir un autre clip pendant qu'on tient une note");
        {
            for (const int what : { 0, 1, 2, 3 })
            {
                PianoRoll roll (juce::Colours::orange);
                roll.setSize (800, 400);
                roll.setSnap (0.25);
                roll.setNotes ({ { 0.0, 1.0, 60, 100 }, { 4.0, 1.0, 64, 100 }, { 8.0, 1.0, 67, 100 } }, 16.0, true);
                int edits = 0;
                roll.onEdited = [&] { ++edits; };
                const auto now = juce::Time::getCurrentTime();
                auto event = [&] (juce::Point<float> at, juce::Point<float> from, bool moved)
                {
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
                                             1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &roll, &roll, now, from, now, 1, moved);
                };
                // La derniere note : a 8,5 temps sur 16 (un clic a cote ajoute une note, qu'on annule)
                const float width = (float) (roll.getWidth() - PianoRoll::keysWidth - PianoRoll::barSize);
                juce::Point<float> at { (float) PianoRoll::keysWidth + width * 8.5f / 16.0f, 0.0f };
                for (float y = (float) PianoRoll::rulerHeight + 2.0f; y < 300.0f && roll.getSelectionSize() == 0; y += 4.0f)
                {
                    at.y = y;
                    const auto before = roll.getNotes().size();
                    roll.mouseDown (event (at, at, false));
                    if (roll.getNotes().size() != before)
                    {
                        roll.mouseUp (event (at, at, false));
                        roll.undo();
                    }
                }
                if (what == 1)
                {
                    // Une note ajoutee, puis tenue : annuler l'enleve sous la souris
                    roll.mouseUp (event (at, at, false));
                    at = at.translated (width * 0.25f, 0.0f);
                    roll.mouseDown (event (at, at, false));
                    roll.mouseUp (event (at, at, false));
                    expectEquals ((int) roll.getNotes().size(), 4);
                    roll.mouseDown (event (at, at, false));
                }
                expectEquals (roll.getSelectionSize(), 1, "une note tenue");
                edits = 0;
                if (what == 0)
                    roll.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
                else if (what == 1)
                    roll.undo();
                else if (what == 2)
                    roll.setNotes ({ { 0.0, 1.0, 62, 100 } }, 16.0, false);
                else
                    roll.clear();
                const auto after = roll.getNotes().size();
                expectEquals ((int) after, what == 0 ? 2 : what == 1 ? 3 : what == 2 ? 1 : 0);
                const auto to = at.translated (60.0f, 12.0f);
                const int editsBefore = edits;
                roll.mouseDrag (event (to, at, true));
                roll.mouseUp (event (to, at, true));
                expectEquals ((int) roll.getNotes().size(), (int) after, "la souris ne tient plus rien");
                expectEquals (edits, editsBefore, "rien de plus a annuler");
            }
        }

        beginTest ("favoris : etoile, liste par type et par mode, propres a l'instance");
        {
            FavouriteList list;
            const auto a = writeTestSample (dir, "Bass_01.wav", 4800, 0.5f, false);
            const auto b = writeTestSample (dir, "Kick_01.wav", 4800, 0.5f, false);
            expect (list.toggle (a, catBass, false));
            expect (list.toggle (b, catKick, false));
            expect (list.contains (a));
            expectEquals (list.forLane (catBass, false).size(), 1);
            expectEquals (list.forLane (catBass, true).size(), 0, "une boucle ne liste pas les one-shots");
            expectEquals (list.forLane (catKick, false)[0].getFileName(), juce::String ("Kick_01.wav"));
            expect (! list.toggle (a, catBass, false), "deuxieme clic : retire");
            expect (! list.contains (a));
            expect (list.toggle (a, catBass, false));
            FavouriteList copy;
            copy.fromString (list.toString());
            expectEquals (copy.count(), 2);
            expectEquals (copy.forLane (catBass, false)[0].getFileName(), juce::String ("Bass_01.wav"));

            // Dans le plugin : l'etoile d'une instance n'apparait pas dans une autre, mais revient avec le projet
            DovakyBeatProcessor first, second;
            first.setCategory (0, catBass);
            second.setCategory (0, catBass);
            expect (first.loadSample (0, a));
            expect (second.loadSample (0, a));
            first.toggleFavourite (0);
            expect (first.isFavourite (0));
            expect (! second.isFavourite (0), "les favoris ne passent pas d'une instance a l'autre");
            first.setFavouritesOnly (0, true);
            first.randomSample (0);
            expect (first.getSampleFile (0) == a, "favoris seulement : le de reste dans les favoris");
            juce::MemoryBlock state;
            first.getStateInformation (state);
            DovakyBeatProcessor reopened;
            reopened.setStateInformation (state.getData(), (int) state.getSize());
            expect (reopened.isFavourite (0), "favoris enregistres avec le projet");
            expect (reopened.isFavouritesOnly (0));
            expectEquals (reopened.getFavouritesCount(), 1);
        }

        dir.deleteRecursively();
    }
};

static MidiLaneTests midiLaneTests;

//==============================================================================
/** Dovaky Sampler : moteur (enveloppe, courbes, Gate, mono / poly), reglage envoye par Dovaky Beat, etat avec le son integre. */
struct SamplerTests : public juce::UnitTest
{
    SamplerTests() : juce::UnitTest ("Dovaky Sampler") {}

    static SampleData::Ptr constant (float value, int length, double rate = 48000.0)
    {
        SampleData::Ptr s = new SampleData();
        s->sampleRate = rate;
        s->buffer.setSize (1, length);
        for (int i = 0; i < length; ++i)
            s->buffer.setSample (0, i, value);
        return s;
    }

    /** Joue une note (et la relache a releaseAt si >= 0) ; renvoie le canal gauche. */
    static juce::AudioBuffer<float> play (const sampler::Settings& s, SampleData::Ptr sample, int length, int releaseAt = -1,
                                          float velocity = 1.0f, int note = 60)
    {
        sampler::Engine engine;
        engine.setSampleRate (48000.0);
        juce::AudioBuffer<float> out (2, length);
        out.clear();
        engine.noteOn (note, velocity, sample, s, 120.0);
        if (releaseAt >= 0)
        {
            engine.render (out, 0, releaseAt);
            engine.noteOff (note, s);
            engine.render (out, releaseAt, length - releaseAt);
        }
        else
        {
            engine.render (out, 0, length);
        }
        return out;
    }

    static void setParam (sampler::SamplerProcessor& p, const char* id, float value)
    {
        auto* param = p.apvts.getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    void runTest() override
    {
        using namespace sampler;
        const auto sample = constant (0.5f, 48000);

        beginTest ("Reglages par defaut : le son tel quel, comme une piste de Dovaky Beat");
        {
            Settings s;
            auto out = play (s, sample, 50000);
            expectWithinAbsoluteError (out.getSample (0, 0), 0.5f, 1.0e-6f);
            expectWithinAbsoluteError (out.getSample (1, 30000), 0.5f, 1.0e-6f);
            expectEquals (out.getSample (0, 48500), 0.0f, "fini a la fin du sample");
            auto soft = play (s, sample, 100, -1, 0.5f);
            expectWithinAbsoluteError (soft.getSample (0, 50), 0.25f, 1.0e-6f, "velocite lineaire");
            s.velocity = 0.0f;
            auto flat = play (s, sample, 100, -1, 0.5f);
            expectWithinAbsoluteError (flat.getSample (0, 50), 0.5f, 1.0e-6f, "Velocity 0 % : volume fixe");
            s.velocity = 1.0f;
            s.volumeDb = -6.0f;
            auto quiet = play (s, sample, 100);
            expectWithinAbsoluteError (quiet.getSample (0, 50), 0.5f * juce::Decibels::decibelsToGain (-6.0f), 1.0e-5f);
        }

        beginTest ("Hauteur : racine, Transpose, frequences d'echantillonnage");
        {
            Settings s;
            expectWithinAbsoluteError (Engine::incrementFor (72, s, 48000.0, 48000.0), 2.0, 1.0e-9);
            expectWithinAbsoluteError (Engine::incrementFor (60, s, 44100.0, 88200.0), 0.5, 1.0e-9);
            s.rootNote = 48;
            s.transpose = -12.0f;
            expectWithinAbsoluteError (Engine::incrementFor (60, s, 48000.0, 48000.0), 1.0, 1.0e-9);
            s.transpose = -11.5f;
            expectWithinAbsoluteError (Engine::incrementFor (60, s, 48000.0, 48000.0), std::pow (2.0, 0.5 / 12.0), 1.0e-9);
        }

        beginTest ("Enveloppe libre : points, courbes, boucle, texte");
        {
            Envelope e = Envelope::flat (0.0f);
            expectEquals (e.insert (100.0, 1.0f), 1);
            expectEquals (e.insert (50.0, 0.5f), 1, "ajoute a sa place (temps croissants)");
            expectEquals (e.count, 3);
            expectWithinAbsoluteError (e.valueAtMs (25.0), 0.25f, 0.001f, "segment droit");
            expectWithinAbsoluteError (e.valueAtMs (75.0), 0.75f, 0.001f);
            expectWithinAbsoluteError (e.valueAtMs (500.0), 1.0f, 1.0e-6f, "apres le dernier point : la valeur reste");
            e[0].curve = 1.0f;
            expectGreaterThan (e.valueAtMs (25.0), 0.35f, "courbe + : bombe vers le haut (montee)");
            e[1].curve = 1.0f;
            Envelope down = Envelope::flat (1.0f);
            down.insert (100.0, 0.0f);
            down[0].curve = 1.0f;
            expectGreaterThan (down.valueAtMs (50.0), 0.6f, "courbe + : bombe vers le haut (descente)");
            down[0].curve = -1.0f;
            expectLessThan (down.valueAtMs (50.0), 0.4f);
            expect (down.isOverAt (100.0 * 48.0, 48.0) && ! down.isOverAt (50.0 * 48.0, 48.0), "fini a 0 apres le dernier point");

            // Boucle : du point 1 au dernier
            Envelope gate = Envelope::flat (1.0f);
            gate.insert (10.0, 1.0f);
            gate.insert (20.0, 0.0f);
            gate.insert (30.0, 1.0f);
            gate.loop = true;
            gate.loopStart = 1;
            expect (gate.hasLoop() && ! gate.isOverAt (1.0e6, 1.0));
            for (double ms : { 12.0, 15.0, 27.0 })
                expectWithinAbsoluteError (gate.valueAtMs (ms + 20.0), gate.valueAtMs (ms), 1.0e-3f, "la boucle se repete");
            expectWithinAbsoluteError (gate.valueAtMs (20.0 + 200.0), 0.0f, 1.0e-3f);

            // Texte (etat du projet) aller-retour
            Envelope back;
            expect (Envelope::fromString (gate.toString(), back) && back == gate);
            expect (! Envelope::fromString ("n'importe quoi", back) && back == gate, "un texte illisible ne change rien");

            // Remise en ordre, enlever des points
            gate.remove (0);
            expectEquals (gate.count, 4, "le premier point reste");
            gate.remove (3);
            expectEquals (gate.count, 3);
            expect (gate.loopStart <= gate.count - 2);
            Envelope messy;
            messy.count = 3;
            messy[0] = { 25.0, 2.0f, 5.0f };
            messy[1] = { 10.0, -1.0f, 0.0f };
            messy[2] = { 40.0, 0.5f, 0.3f };
            messy.sanitize (0.0f, 1.0f);
            expectWithinAbsoluteError (messy[0].ms, 0.0, 1.0e-12, "premier point au debut");
            expect (messy[1].ms >= messy[0].ms && messy[2].ms >= messy[1].ms);
            expectWithinAbsoluteError (messy[0].value, 1.0f, 1.0e-7f);
            expectWithinAbsoluteError (messy[0].curve, 1.0f, 1.0e-7f);
            expectWithinAbsoluteError (messy[2].curve, 0.0f, 1.0e-7f, "le dernier point n'a pas de segment");

            // Types de points : Step (palier), Sharp (angle), Smooth (arrondi)
            using Type = Envelope::Type;
            Envelope steps = Envelope::flat (0.2f);
            steps.insert (100.0, 0.8f);
            steps.insert (200.0, 0.0f);
            steps[0].type = Type::step;
            expectWithinAbsoluteError (steps.valueAtMs (50.0), 0.2f, 1.0e-6f, "Step : la valeur reste jusqu'au point suivant");
            expectWithinAbsoluteError (steps.valueAtMs (99.0), 0.2f, 1.0e-6f);
            expectWithinAbsoluteError (steps.valueAtMs (100.0), 0.8f, 1.0e-3f, "puis saute");
            expectWithinAbsoluteError (steps.valueAtMs (150.0), 0.4f, 0.01f, "le point suivant (Sharp) : segment droit");

            Envelope hill = Envelope::flat (0.0f);
            hill.insert (100.0, 1.0f);
            hill.insert (200.0, 0.0f);
            hill[1].type = Type::smooth;
            expect (hill.isSmoothAt (1) && ! hill.isSmoothAt (0) && ! hill.isSmoothAt (2), "seuls les points du milieu attirent");
            // B-spline de (0, 0) a (200, 0), tiree vers (100, 1) : les deux tiers de la hauteur au milieu, sans passer par le point
            expectWithinAbsoluteError (hill.valueAtMs (100.0), 2.0f / 3.0f, 0.001f, "Smooth : la courbe s'etire vers le point sans l'atteindre");
            expectWithinAbsoluteError (hill.valueAtMs (95.0), hill.valueAtMs (105.0), 0.01f, "le sommet est arrondi (symetrique)");
            float previous = -1.0f, highest = 0.0f;
            for (double ms = 0.0; ms <= 100.0; ms += 1.0)
            {
                const float v = hill.valueAtMs (ms);
                expect (v >= previous - 1.0e-6f, "Smooth : la montee reste montante");
                previous = v;
            }
            for (double ms = 0.0; ms <= 200.0; ms += 1.0)
                highest = juce::jmax (highest, hill.valueAtMs (ms));
            expectLessOrEqual (highest, 1.0f, "jamais au-dela du point");

            // La meme courbe que ShaperBox : relevee au pixel sur deux captures (point Smooth en haut a droite, puis en bas a gauche)
            {
                struct Capture { double x0, y0, xc, yc, x1, y1; std::vector<std::pair<double, double>> curve; };
                const std::vector<Capture> captures {
                    { 36.0, 38.0, 423.5, 142.0, 528.0, 594.0,
                      { { 159.5, 72 }, { 234, 100 }, { 288, 128 }, { 329.5, 156 }, { 361.5, 184 }, { 386.5, 212 }, { 406.5, 240 }, { 424, 268 },
                        { 445, 310 }, { 467.5, 366 }, { 486, 422 }, { 501, 478 }, { 517, 548 } } },
                    { 22.0, 42.0, 57.5, 446.0, 514.0, 598.0,
                      { { 27, 100 }, { 32.5, 156 }, { 41, 212 }, { 55, 268 }, { 70, 310 }, { 91, 352 }, { 119.5, 394 }, { 161, 436 }, { 198, 464 },
                        { 243.5, 492 }, { 300, 520 }, { 368, 548 }, { 449, 576 } } } };
                for (const auto& c : captures)
                {
                    Envelope e = Envelope::flat ((float) -c.y0);
                    e.insert (c.xc - c.x0, (float) -c.yc, Type::smooth);
                    e.insert (c.x1 - c.x0, (float) -c.y1);
                    for (const auto& at : c.curve)
                    {
                        // L'ecart se mesure en travers de la ligne (elle peut etre tres raide)
                        double distance = 1.0e9;
                        for (double x = at.first - 6.0; x <= at.first + 6.0; x += 0.05)
                            distance = juce::jmin (distance, std::hypot (x - at.first, -(double) e.valueAtMs (x - c.x0) - at.second));
                        expectLessThan (distance, 1.6, "a moins de deux pixels de ShaperBox en x = " + juce::String (at.first));
                    }
                }
                // Un Smooth pose sur la droite entre ses voisins : la ligne reste droite
                Envelope straight = Envelope::flat (1.0f);
                straight.insert (100.0, 0.5f, Type::smooth);
                straight.insert (200.0, 0.0f);
                for (double ms = 0.0; ms <= 200.0; ms += 5.0)
                    expectWithinAbsoluteError (straight.valueAtMs (ms), (float) (1.0 - ms / 200.0), 1.0e-4f, "droite");
                // Un Smooth a la verticale d'un voisin, ou deux au meme temps : pas de valeur folle
                Envelope tight = Envelope::flat (0.0f);
                tight.insert (0.0, 1.0f, Type::smooth);
                tight.insert (50.0, 0.2f, Type::smooth);
                tight.insert (50.0, 0.9f, Type::smooth);
                tight.insert (100.0, 0.0f);
                for (double ms = 0.0; ms <= 110.0; ms += 0.5)
                    expect (tight.valueAtMs (ms) >= 0.0f && tight.valueAtMs (ms) <= 1.0f, "reste entre ses points");
            }

            // Deux Smooth de suite : la courbe passe par leur milieu (ici, tout est symetrique)
            Envelope wave = Envelope::flat (0.0f);
            wave.insert (100.0, 1.0f);
            wave.insert (200.0, -1.0f);
            wave.insert (300.0, 0.0f);
            wave[1].type = Type::smooth;
            wave[2].type = Type::smooth;
            expectWithinAbsoluteError (wave.valueAtMs (150.0), 0.0f, 0.01f, "le milieu de deux Smooth");
            expectGreaterThan (wave.valueAtMs (100.0), 0.3f);
            expectLessThan (wave.valueAtMs (100.0), 0.9f);
            expectLessThan (wave.valueAtMs (200.0), -0.3f);

            // Apres un palier, le saut arrive sur le point : il reste Hard
            Envelope afterStep = hill;
            afterStep[0].type = Type::step;
            expect (! afterStep.isSmoothAt (1));
            expectWithinAbsoluteError (afterStep.valueAtMs (100.0), 1.0f, 0.02f);

            // Le type passe dans le texte ; un ancien texte sans type donne des points Hard
            hill[0].type = Type::step;
            expect (Envelope::fromString (hill.toString(), back) && back == hill && back[1].type == Type::smooth && back[0].type == Type::step);
            expect (Envelope::fromString ("0 0;0 0 0;100 1 0.5", back));
            expect (back.count == 2 && back[0].type == Type::sharp && back[1].type == Type::sharp, "ancien texte : Sharp");
            Envelope odd = hill;
            odd[1].type = (Type) 7;
            odd.sanitize (0.0f, 1.0f);
            expect (odd[1].type == Type::sharp, "un type inconnu devient Sharp");
            expect (hill != steps);
            Envelope typed = hill;
            typed[2].type = Type::smooth;
            expect (! (typed == hill), "le type compte dans la comparaison");

            // La montee d'un segment, echantillon par echantillon : celle de l'attaque de Dovaky Beat
            const auto attack = Envelope::fromAdsr (10.0, 0.0f, 0.0, 0.0f, 1.0f).withAttack();   // telle qu'on la joue
            for (int at : { 0, 1, 100, 479 })
                expectWithinAbsoluteError (attack.valueAt (at, 48.0), (float) (at + 1) / 481.0f, 1.0e-6f);
            expectWithinAbsoluteError (attack.valueAt (480, 48.0), 1.0f, 1.0e-7f);
        }

        beginTest ("Attaque : duree et courbe");
        {
            Settings s;
            s.amp = Envelope::fromAdsr (10.0, 0.0f, 0.0, 0.0f, 1.0f);   // 480 echantillons
            const float linear = play (s, sample, 600).getSample (0, 239);
            expectWithinAbsoluteError (linear, 0.25f, 0.01f, "mi-attaque lineaire : moitie du niveau");
            expectWithinAbsoluteError (play (s, sample, 600).getSample (0, 500), 0.5f, 1.0e-6f, "apres l'attaque : plein niveau");
            s.amp = Envelope::fromAdsr (10.0, 1.0f, 0.0, 0.0f, 1.0f);
            const float fast = play (s, sample, 600).getSample (0, 239);
            s.amp = Envelope::fromAdsr (10.0, -1.0f, 0.0, 0.0f, 1.0f);
            const float slow = play (s, sample, 600).getSample (0, 239);
            expectGreaterThan (fast, linear + 0.05f, "courbe + : monte tout de suite");
            expectLessThan (slow, linear - 0.05f, "courbe - : demarre doucement");
        }

        beginTest ("Decay et sustain");
        {
            Settings s;
            s.amp = Envelope::fromAdsr (0.0, 0.0f, 10.0, 0.0f, 0.5f);
            auto out = play (s, sample, 2000);
            expectWithinAbsoluteError (out.getSample (0, 0), 0.5f, 0.01f, "le decay part du plein niveau");
            expectWithinAbsoluteError (out.getSample (0, 240), 0.375f, 0.01f, "mi-decay");
            expectWithinAbsoluteError (out.getSample (0, 1500), 0.25f, 1.0e-5f, "puis le sustain");
            s.amp = Envelope::fromAdsr (0.0, 0.0f, 10.0, -1.0f, 0.5f);
            expectLessThan (play (s, sample, 2000).getSample (0, 240), 0.36f, "courbe du decay");
            s.amp = Envelope::fromAdsr (0.0, 0.0f, 10.0, 0.0f, 0.0f);
            sampler::Engine engine;
            engine.setSampleRate (48000.0);
            juce::AudioBuffer<float> b (2, 2000);
            b.clear();
            engine.noteOn (60, 1.0f, sample, s, 120.0);
            engine.render (b, 0, 2000);
            expectEquals (engine.activeVoices(), 0, "sustain 0 : la voix s'arrete apres le decay");
        }

        beginTest ("Gate : la fin de la note coupe le son avec le release ; One-shot l'ignore");
        {
            Settings s;
            auto oneShot = play (s, sample, 3000, 100);
            expectWithinAbsoluteError (oneShot.getSample (0, 2000), 0.5f, 1.0e-6f, "One-shot : continue apres la fin de la note");
            s.gate = true;
            s.releaseMs = 10.0;   // 480 echantillons
            auto gated = play (s, sample, 3000, 100);
            expectWithinAbsoluteError (gated.getSample (0, 99), 0.5f, 1.0e-6f);
            expectWithinAbsoluteError (gated.getSample (0, 340), 0.25f, 0.01f, "mi-release");
            expectEquals (gated.getSample (0, 700), 0.0f, "apres le release : silence");
            s.releaseCurve = -1.0f;
            expectLessThan (play (s, sample, 3000, 100).getSample (0, 340), 0.24f, "courbe du release");
        }

        beginTest ("Note off : le dernier point de l'enveloppe en Gate, avec sa hauteur ; Time le deplace ; note courte = release");
        {
            Settings s;
            s.gate = true;
            s.shape.lengthMs = 100.0;   // 4800 echantillons
            s.releaseMs = 10.0;         // 480
            s.amp = Envelope::flat (0.2f);
            s.amp.insert (50.0, 0.2f);
            s.amp.insert (150.0, 1.0f);   // apres le note off : jamais joue
            s.amp.noteOffValue = 1.0f;
            auto out = play (s, sample, 12000);   // sample constant a 0.5
            expectWithinAbsoluteError (out.getSample (0, 2300), 0.1f, 0.002f);
            expectWithinAbsoluteError (out.getSample (0, 3600), 0.3f, 0.002f, "la courbe monte vers le note off, plus haut que le point d'avant");
            expectWithinAbsoluteError (out.getSample (0, 4799), 0.5f, 0.002f, "et l'atteint");
            expectWithinAbsoluteError (out.getSample (0, 5040), 0.25f, 0.005f, "puis le release en descend");
            expectEquals (out.getSample (0, 5300), 0.0f, "et s'arrete");
            // Time : le note off s'eloigne avec les autres points
            s.ampTime = 2.0;
            out = play (s, sample, 12000);
            expectWithinAbsoluteError (out.getSample (0, 7200), 0.3f, 0.002f, "Time x2 : deux fois plus tard");
            expectWithinAbsoluteError (out.getSample (0, 9599), 0.5f, 0.002f);
            expectEquals (out.getSample (0, 10100), 0.0f);
            s.gate = false;
            expectEquals (play (s, sample, 12000).getSample (0, 5300), 0.0f, "One-shot : la duree ne suit pas Time");
            s.gate = true;
            s.ampTime = 1.0;
            // Note courte : du niveau ou elle en est, en autant de temps que le release, sans suivre les points d'apres
            out = play (s, sample, 12000, 3000);
            const float level = out.getSample (0, 2999);
            expectWithinAbsoluteError (level, 0.2f, 0.003f);
            expectWithinAbsoluteError (out.getSample (0, 3240), level * 0.5f, 0.003f, "mi-release");
            expectEquals (out.getSample (0, 3490), 0.0f, "coupee aussi vite que le release");
            float before = level;
            for (int i = 3000; i < 3490; ++i)
            {
                expect (out.getSample (0, i) <= before + 1.0e-6f, "le release ne remonte jamais");
                before = out.getSample (0, i);
            }
            // Sans hauteur reglee (anciens projets) : la courbe d'avant, rien ne change
            Envelope old = s.amp;
            old.noteOffValue = -1.0f;
            const auto played = old.withNoteOff (100.0);
            expect (played == old);
            // Un dernier point Smooth a le note off pour voisin
            Envelope soft = Envelope::flat (0.0f);
            soft.insert (50.0, 1.0f, Envelope::Type::smooth);
            expect (soft.withNoteOff (100.0).isSmoothAt (1));
            // Garde dans le projet ; l'ancien texte se lit toujours
            Envelope back;
            expect (Envelope::fromString (s.amp.toString(), back) && back == s.amp && back != old);
            expect (Envelope::fromString (old.toString(), back) && back == old && back.noteOffValue < 0.0f);
        }

        beginTest ("Debut, duree puis release (pas de fondu) ; passage a zero");
        {
            juce::AudioBuffer<float> ramp (1, 48000);
            for (int i = 0; i < 48000; ++i)
                ramp.setSample (0, i, (float) i / 48000.0f);
            SampleData::Ptr r = new SampleData();
            r->sampleRate = 48000.0;
            r->buffer = ramp;
            Settings s;
            s.shape.startMs = 100.0;
            s.shape.lengthMs = 200.0;   // 9600 echantillons
            s.shape.fadePercent = 0.0f;
            s.releaseMs = 10.0;         // 480 echantillons apres la fin de la duree
            auto out = play (s, r, 20000);
            expectWithinAbsoluteError (out.getSample (0, 0), 0.1f, 1.0e-5f, "commence au Start");
            expectWithinAbsoluteError (out.getSample (0, 9599), (4800.0f + 9599.0f) / 48000.0f, 1.0e-5f, "plein jusqu'a la fin de la duree");
            expectWithinAbsoluteError (out.getSample (0, 9840), (4800.0f + 9840.0f) / 48000.0f * 0.5f, 0.01f, "mi-release");
            expectEquals (out.getSample (0, 10090), 0.0f, "fini apres le release");
            s.releaseCurve = -1.0f;
            expectLessThan (play (s, r, 20000).getSample (0, 9840), 0.12f, "courbe du release");
            s.releaseCurve = 0.0f;
            s.shape.lengthMs = 0.0;
            s.shape.lengthBeats = 1.0;   // un temps a 120 BPM = 24000
            auto beat = play (s, r, 30000);
            expectGreaterThan (beat.getSample (0, 23900), 0.5f);
            expectEquals (beat.getSample (0, 24500), 0.0f, "duree en temps : suit le tempo");
            s.gate = true;
            auto early = play (s, r, 30000, 1000);   // Gate : la note relachee avant la fin
            expectEquals (early.getSample (0, 1500), 0.0f, "Gate : release des la fin de la note");

            // Passage a zero : une sinusoide de 100 Hz a 48 kHz passe par zero tous les 240 echantillons
            SampleData sine;
            sine.sampleRate = 48000.0;
            sine.buffer.setSize (1, 4800);
            for (int i = 0; i < 4800; ++i)
                sine.buffer.setSample (0, i, std::sin (juce::MathConstants<float>::twoPi * 100.0f * (float) i / 48000.0f + 0.3f));
            const double zero = nearestZeroCrossing (sine, 1000.0, 480.0);
            expect (std::abs (zero - 1000.0) <= 121.0, "le plus proche");
            expectLessThan (std::abs (sine.buffer.getSample (0, (int) zero)), 0.004f, "sur un passage a zero");
            expectEquals (nearestZeroCrossing (*constant (0.5f, 1000), 300.0, 100.0), 300.0, "pas de passage : la position");
        }

        beginTest ("Enveloppe de hauteur et glide");
        {
            // Une rampe : la valeur lue donne la position dans le sample, donc la vitesse de lecture
            SampleData::Ptr r = new SampleData();
            r->sampleRate = 48000.0;
            r->buffer.setSize (1, 96000);
            for (int i = 0; i < 96000; ++i)
                r->buffer.setSample (0, i, (float) i / 96000.0f);
            auto speedAt = [] (const juce::AudioBuffer<float>& out, int i) { return (out.getSample (0, i + 1) - out.getSample (0, i)) * 96000.0f; };

            Settings s;
            s.pitch = Envelope::fromPitchDrop (12.0f, 10.0, 0.0f);   // 480 echantillons
            auto out = play (s, r, 2000);
            expectWithinAbsoluteError (speedAt (out, 0), 2.0f, 0.02f, "une octave au-dessus au debut");
            expectWithinAbsoluteError (speedAt (out, 240), std::exp2 (0.5f), 0.02f, "a mi-chemin (lineaire en demi-tons)");
            expectWithinAbsoluteError (speedAt (out, 1000), 1.0f, 0.001f, "puis la note");
            s.pitch = Envelope::fromPitchDrop (12.0f, 10.0, 1.0f);
            expectGreaterThan (speedAt (play (s, r, 2000), 240), 1.6f, "courbe : reste haut plus longtemps");
            s.pitch = Envelope::flat (0.0f);
            expectWithinAbsoluteError (speedAt (play (s, r, 2000), 0), 1.0f, 0.001f, "0 : rien ne change");

            // Glide : Mono, la deuxieme note jouee pendant que la premiere est tenue glisse sans relancer le son
            Settings g;
            g.glideMs = 20.0;   // 960 echantillons
            Engine engine;
            engine.setSampleRate (48000.0);
            juce::AudioBuffer<float> o (2, 6000);
            o.clear();
            engine.noteOn (60, 1.0f, r, g, 120.0);
            engine.render (o, 0, 1000);
            engine.noteOn (72, 1.0f, r, g, 120.0);
            engine.render (o, 1000, 5000);
            expectEquals (engine.activeVoices(), 1, "legato : une seule voix");
            expectGreaterThan (o.getSample (0, 1001), o.getSample (0, 999), "le son continue (pas de nouveau depart)");
            expectWithinAbsoluteError (speedAt (o, 1480), std::exp2 (0.5f), 0.03f, "a mi-glide");
            expectWithinAbsoluteError (speedAt (o, 3000), 2.0f, 0.01f, "puis la nouvelle note");
            engine.noteOff (60, g);
            engine.noteOff (72, g);

            // Note precedente relachee : pas de glide, le son repart
            Engine fresh;
            fresh.setSampleRate (48000.0);
            juce::AudioBuffer<float> f (2, 4000);
            f.clear();
            fresh.noteOn (60, 1.0f, r, g, 120.0);
            fresh.render (f, 0, 1000);
            fresh.noteOff (60, g);
            fresh.noteOn (72, 1.0f, r, g, 120.0);
            fresh.render (f, 1000, 3000);
            expectGreaterThan (fresh.activeVoices(), 0);
            expectWithinAbsoluteError (speedAt (f, 3000), 2.0f, 0.01f, "nouvelle note tout de suite a sa hauteur");
            g.poly = true;   // Poly : jamais de glide
            Engine poly;
            poly.setSampleRate (48000.0);
            poly.noteOn (60, 1.0f, r, g, 120.0);
            poly.noteOn (72, 1.0f, r, g, 120.0);
            expectEquals (poly.activeVoices(), 2);
        }

        beginTest ("Mix et Time des enveloppes");
        {
            Settings s;
            s.amp = Envelope::flat (1.0f);
            s.amp.insert (100.0, 0.2f);
            s.pitch = Envelope::flat (12.0f);
            s.pitch.insert (50.0, -6.0f);
            expect (s.heardAmp() == s.amp && s.heardPitch() == s.pitch, "par defaut : telles quelles");

            s.ampMix = 0.0f;
            expect (s.heardAmp().isFlatAt (1.0f), "Mix 0 : volume plein");
            s.ampMix = 0.5f;
            expectWithinAbsoluteError (s.heardAmp().valueAtMs (100.0), 0.6f, 1.0e-6f, "Mix 50 % : a mi-chemin de 1");
            expectWithinAbsoluteError (s.heardAmp().valueAtMs (50.0), 0.5f * (1.0f + s.amp.valueAtMs (50.0)), 1.0e-5f,
                                       "et pareil au milieu d'un segment");
            s.pitchMix = -1.0f;
            expectWithinAbsoluteError (s.heardPitch().valueAtMs (0.0), -12.0f, 1.0e-3f, "Mix -100 % : inversee");
            expectWithinAbsoluteError (s.heardPitch().valueAtMs (50.0), 6.0f, 1.0e-6f);
            s.pitchMix = 0.5f;
            expectWithinAbsoluteError (s.heardPitch().valueAtMs (0.0), 6.0f, 1.0e-3f, "Mix 50 %");

            s.ampMix = 1.0f;
            s.ampTime = 2.0;
            expectWithinAbsoluteError (s.heardAmp()[1].ms, 200.0, 1.0e-9, "Time x2 : deux fois plus tard");
            expectWithinAbsoluteError (s.heardAmp().valueAtMs (100.0), s.amp.valueAtMs (50.0), 1.0e-5f);
            s.pitchTime = 0.5;
            expectWithinAbsoluteError (s.heardPitch()[1].ms, 25.0, 1.0e-9, "Time x0.5 : deux fois plus tot");
            s.ampTime = 100.0;
            expectWithinAbsoluteError (s.heardAmp()[1].ms, 100.0 * Settings::maxTime, 1.0e-9, "Time borne");

            // Le moteur joue l'enveloppe entendue : volume a moitie avec Mix 0 % ... plein
            SampleData::Ptr dc = new SampleData();
            dc->sampleRate = 48000.0;
            dc->buffer.setSize (1, 48000);
            dc->buffer.clear();
            for (int i = 0; i < 48000; ++i)
                dc->buffer.setSample (0, i, 0.5f);
            Settings q;
            q.amp = Envelope::flat (0.2f);
            const float quiet = std::abs (play (q, dc, 2000).getSample (0, 1000));
            q.ampMix = 0.0f;
            const float full = std::abs (play (q, dc, 2000).getSample (0, 1000));
            expectWithinAbsoluteError (quiet / full, 0.2f, 0.01f, "Mix 0 % : l'enveloppe ne compte plus");

            // Les reglages du plugin, pour chaque son
            SamplerProcessor p;
            auto set = [&p] (const char* id, float v)
            {
                auto* param = p.apvts.getParameter (id);
                param->setValueNotifyingHost (param->convertTo0to1 (v));
            };
            const auto defaults = p.settingsFor (0);
            expectWithinAbsoluteError (defaults.ampMix, 1.0f, 1.0e-6f);
            expectWithinAbsoluteError (defaults.ampTime, 1.0, 1.0e-4);
            expectWithinAbsoluteError (defaults.pitchMix, 1.0f, 1.0e-6f);
            expectWithinAbsoluteError (defaults.pitchTime, 1.0, 1.0e-4);
            set (ids::ampMix, 40.0f);
            set (ids::ampTime, 2.0f);
            set ("b_pmix", -50.0f);
            set ("b_ptscale", 0.5f);
            const auto a = p.settingsFor (0);
            const auto b = p.settingsFor (1);
            expectWithinAbsoluteError (a.ampMix, 0.4f, 1.0e-3f);
            expectWithinAbsoluteError (a.ampTime, 2.0, 1.0e-3);
            expectWithinAbsoluteError (a.pitchMix, 1.0f, 1.0e-6f, "A garde son Mix de hauteur");
            expectWithinAbsoluteError (b.pitchMix, -0.5f, 1.0e-3f);
            expectWithinAbsoluteError (b.pitchTime, 0.5, 1.0e-3);
            expectWithinAbsoluteError (b.ampMix, 1.0f, 1.0e-6f, "B garde son Mix de volume");
            auto* time = p.apvts.getParameter (ids::ampTime);
            expectWithinAbsoluteError (time->convertFrom0to1 (0.5f), 1.0f, 1.0e-4f, "x1 au milieu du potard");
            expectEquals (time->getText (time->convertTo0to1 (2.0f), 16), juce::String ("x2"));

            juce::MemoryBlock state;
            p.getStateInformation (state);
            SamplerProcessor copy;
            copy.setStateInformation (state.getData(), (int) state.getSize());
            expectWithinAbsoluteError (copy.settingsFor (0).ampMix, 0.4f, 1.0e-3f, "dans le projet");
            expectWithinAbsoluteError (copy.settingsFor (1).pitchTime, 0.5, 1.0e-3);
        }

        beginTest ("Hauteur du sample au fil du temps");
        {
            auto tone = [] (std::function<double (double)> hz, int length, double rate)
            {
                SampleData::Ptr t = new SampleData();
                t->sampleRate = rate;
                t->buffer.setSize (1, length);
                double phase = 0.0;
                for (int i = 0; i < length; ++i)
                {
                    phase += hz (i / rate) / rate;
                    t->buffer.setSample (0, i, 0.6f * (float) std::sin (juce::MathConstants<double>::twoPi * phase));
                }
                return t;
            };
            const auto a2 = tone ([] (double) { return 110.0; }, 44100, 44100.0);
            const auto points = trackPitch (*a2);
            expectGreaterThan ((int) points.size(), 50);
            int good = 0;
            for (auto& pt : points)
                good += std::abs (pt.note - 45.0f) < 0.1f ? 1 : 0;
            expectGreaterThan (good, (int) points.size() * 9 / 10, "110 Hz = A2 (45)");

            // Une basse qui tombe d'une octave (80 -> 40 Hz) : la courbe descend
            const auto drop = tone ([] (double t) { return 40.0 * std::exp2 (std::exp (-t * 8.0)); }, 48000, 48000.0);
            const auto curve = trackPitch (*drop);
            float early = -1.0f, late = -1.0f;
            for (auto& pt : curve)
            {
                if (early < 0.0f && pt.note >= 0.0f && pt.position > 0.03 * 48000.0)
                    early = pt.note;
                if (pt.note >= 0.0f)
                    late = pt.note;
            }
            expectGreaterThan (early, late + 6.0f, "le debut est plus haut");
            expectWithinAbsoluteError (late, 27.5f, 0.5f, "40 Hz a la fin");

            SampleData quiet;
            quiet.sampleRate = 44100.0;
            quiet.buffer.setSize (1, 44100);
            quiet.buffer.clear();
            expect (trackPitch (quiet).empty(), "silence : pas de hauteur");
        }

        beginTest ("Mono : chaque note coupe la precedente ; Poly : accords ; meme note rejouee coupee");
        {
            Settings s;
            Engine engine;
            engine.setSampleRate (48000.0);
            juce::AudioBuffer<float> b (2, 1000);
            engine.noteOn (60, 1.0f, sample, s, 120.0);
            engine.noteOn (64, 1.0f, sample, s, 120.0);
            b.clear();
            engine.render (b, 0, 1000);
            expectEquals (engine.activeVoices(), 1, "mono");
            expectWithinAbsoluteError (b.getSample (0, 500), 0.5f, 1.0e-6f, "pas d'addition apres le choke");

            s.poly = true;
            Engine poly;
            poly.setSampleRate (48000.0);
            poly.noteOn (60, 1.0f, sample, s, 120.0);
            poly.noteOn (64, 1.0f, sample, s, 120.0);
            poly.noteOn (67, 1.0f, sample, s, 120.0);
            b.clear();
            poly.render (b, 0, 1000);
            expectEquals (poly.activeVoices(), 3, "poly");
            expectWithinAbsoluteError (b.getSample (0, 500), 1.5f, 1.0e-5f);
            poly.noteOn (64, 1.0f, sample, s, 120.0);
            poly.render (b, 0, 1000);
            expectEquals (poly.activeVoices(), 3, "la meme note rejouee coupe l'ancienne");
            poly.allNotesOff();
            poly.render (b, 0, 1000);
            expectEquals (poly.activeVoices(), 0, "All notes off");
        }

        const auto dir = juce::File::createTempFile ("dovaky-sampler");
        dir.createDirectory();
        juce::AudioBuffer<float> tone (2, 24000);
        for (int i = 0; i < tone.getNumSamples(); ++i)
        {
            tone.setSample (0, i, 0.6f * (float) std::sin (i * 0.05));
            tone.setSample (1, i, 0.3f * (float) std::sin (i * 0.07));
        }
        const auto wav = dir.getChildFile ("Reese_Bass_F.wav");
        writeWav (wav, tone, 48000.0);

        beginTest ("Reglage envoye par Dovaky Beat");
        {
            SamplerProcessor p;
            juce::DynamicObject::Ptr params = new juce::DynamicObject();
            params->setProperty (ids::attack, 5.0);
            params->setProperty (ids::length, freeLengthChoice);
            params->setProperty (ids::lengthMs, 120.0);
            params->setProperty (ids::releaseCurve, -40);
            params->setProperty (ids::mode, 1);
            params->setProperty (ids::voices, 1);
            params->setProperty (ids::transpose, -5);
            params->setProperty (ids::fine, 30.0);
            params->setProperty (ids::volume, -3.5);
            params->setProperty ("unknown", 1.0);
            juce::DynamicObject::Ptr patch = new juce::DynamicObject();
            patch->setProperty ("name", "Bass");
            patch->setProperty ("sample", wav.getFullPathName());
            patch->setProperty ("colour", "ff33cc99");
            patch->setProperty ("params", juce::var (params.get()));
            expect (p.applyPatch (juce::var (patch.get())));
            const auto s = p.currentSettings();
            expectEquals (s.amp.count, 1, "l'attaque de Dovaky Beat : le premier point, plus tard que la note");
            expectWithinAbsoluteError (s.amp[0].ms, 5.0, 1.0e-6);
            expectWithinAbsoluteError (s.amp[0].value, 1.0f, 1.0e-6f);
            expect (s.pitch.isFlatAt (0.0f), "pas d'enveloppe de hauteur envoyee : rien ne change");
            expectEquals (s.shape.lengthBeats, 0.0);
            expectWithinAbsoluteError ((float) s.shape.lengthMs, 120.0f, 0.5f);
            expectWithinAbsoluteError (s.releaseCurve, -0.4f, 1.0e-4f);
            expect (s.gate && s.poly);
            expectWithinAbsoluteError (s.transpose, -4.7f, 1.0e-4f);
            expectWithinAbsoluteError (s.volumeDb, -3.5f, 0.05f);
            expect (p.getColour() == defaultSamplerColour(), "la couleur de la piste ne concerne que Dovaky Beat");
            expectEquals (p.getSoundName(), juce::String ("Bass - Reese_Bass_F"));
            expect (p.getSample() != nullptr && p.getSample()->buffer.getNumSamples() == 24000);

            juce::DynamicObject::Ptr missing = new juce::DynamicObject();
            missing->setProperty ("sample", dir.getChildFile ("nope.wav").getFullPathName());
            SamplerProcessor q;
            expect (! q.applyPatch (juce::var (missing.get())));
            expect (q.getStatus().contains ("nope.wav"));
        }

        beginTest ("Etat du projet : le son est dans le plugin (le set reste complet sans le fichier)");
        {
            juce::MemoryBlock state;
            {
                SamplerProcessor p;
                expect (p.loadSampleFile (wav));
                Envelope amp = Envelope::fromAdsr (3.0, 0.2f, 250.0, -0.5f, 0.4f);
                amp.insert (400.0, 0.9f);
                amp.loop = true;
                amp.loopStart = 1;
                p.setEnvelope (SamplerProcessor::Env::amp, amp);
                p.setEnvelope (SamplerProcessor::Env::pitch, Envelope::fromPitchDrop (-7.25f, 80.0, 0.3f));
                setParam (p, ids::root, 48.0f);
                p.getStateInformation (state);
            }
            const auto moved = dir.getChildFile ("gone.wav");
            expect (wav.moveFileTo (moved));
            SamplerProcessor r;
            r.setStateInformation (state.getData(), (int) state.getSize());
            auto s = r.getSample();
            expect (s != nullptr, "son relu depuis l'etat");
            if (s != nullptr)
            {
                expectEquals (s->buffer.getNumChannels(), 2);
                expectEquals (s->buffer.getNumSamples(), 24000);
                expectWithinAbsoluteError (s->buffer.getSample (0, 1234), tone.getSample (0, 1234), 1.0e-4f);
                expectWithinAbsoluteError (s->buffer.getSample (1, 777), tone.getSample (1, 777), 1.0e-4f);
            }
            const auto settings = r.currentSettings();
            {
                Envelope amp = Envelope::fromAdsr (3.0, 0.2f, 250.0, -0.5f, 0.4f);
                amp.insert (400.0, 0.9f);
                amp.loop = true;
                amp.loopStart = 1;
                expect (settings.amp == amp, "enveloppe de volume (points, courbes, boucle) relue");
                expect (settings.pitch == Envelope::fromPitchDrop (-7.25f, 80.0, 0.3f), "enveloppe de hauteur relue");
                expect (settings.amp.hasLoop());
            }
            expectEquals (settings.rootNote, 48);
            expectEquals (r.getSoundName(), juce::String ("Reese_Bass_F"));
            expect (! r.tryClaimPatch (dir.getChildFile ("sampler.claim")), "un plugin restaure ne prend pas de reglage");
            expect (moved.moveFileTo (wav));
        }

        beginTest ("Anciens projets : attaque, decay, sustain et enveloppe de hauteur deviennent des points");
        {
            juce::MemoryBlock state;
            {
                SamplerProcessor p;
                expect (p.loadSampleFile (wav));
                p.getStateInformation (state);
            }
            // Un etat d'avant les enveloppes libres : pas de points, les anciens parametres (A et B)
            auto tree = juce::ValueTree::readFromData (state.getData(), state.getSize());
            tree.removeProperty ("ampEnv", nullptr);
            tree.removeProperty ("pitchEnv", nullptr);
            auto params = tree.getChildWithName ("Params");
            expect (params.isValid());
            auto addOld = [&] (const juce::String& id, float value)
            {
                juce::ValueTree param ("PARAM");
                param.setProperty ("id", id, nullptr);
                param.setProperty ("value", value, nullptr);
                params.appendChild (param, nullptr);
            };
            addOld ("attack", 12.0f);
            addOld ("acurve", 50.0f);
            addOld ("decay", 250.0f);
            addOld ("sustain", 40.0f);
            addOld ("penv", -7.0f);
            addOld ("ptime", 80.0f);
            addOld ("pcurve", 30.0f);
            addOld ("b_sustain", 0.0f);
            addOld ("b_decay", 100.0f);
            juce::MemoryOutputStream out;
            tree.writeToStream (out);
            SamplerProcessor r;
            r.setStateInformation (out.getData(), (int) out.getDataSize());
            expect (r.envelopeFor (0, SamplerProcessor::Env::amp) == Envelope::fromAdsr (12.0, 0.5f, 250.0, 0.0f, 0.4f));
            expect (r.envelopeFor (0, SamplerProcessor::Env::pitch) == Envelope::fromPitchDrop (-7.0f, 80.0, 0.3f));
            expect (r.envelopeFor (1, SamplerProcessor::Env::amp) == Envelope::fromAdsr (0.0, 0.0f, 100.0, 0.0f, 0.0f), "le son B aussi");
            expect (r.envelopeFor (1, SamplerProcessor::Env::pitch).isFlatAt (0.0f));

            // La montee de l'ancienne enveloppe de hauteur (ecart negatif) garde sa forme
            const auto rise = Envelope::fromPitchDrop (-12.0f, 100.0, 0.6f);
            for (double ms : { 10.0, 40.0, 75.0 })
            {
                const float old = -12.0f * fadeCurveGain (0.6f, 1.0f - (float) (ms / 100.0));
                expectWithinAbsoluteError (rise.valueAtMs (ms), old, 0.02f);
            }
        }

        beginTest ("Enveloppes : annuler / retablir, chaque son les siennes");
        {
            SamplerProcessor p;
            expect (p.loadSampleFile (wav));
            p.pollHistory (false);
            Envelope e = Envelope::flat (1.0f);
            e.insert (50.0, 0.2f);
            p.setEnvelope (SamplerProcessor::Env::amp, e);
            p.pollHistory (false);
            expect (p.canUndo());
            p.undo();
            expect (p.getEnvelope (SamplerProcessor::Env::amp).isFlatAt (1.0f), "annule : de nouveau plat");
            p.redo();
            expect (p.getEnvelope (SamplerProcessor::Env::amp) == e);
            p.setEditLayer (1);
            expect (p.getEnvelope (SamplerProcessor::Env::amp).isFlatAt (1.0f), "B a ses propres enveloppes");
            p.setEnvelope (SamplerProcessor::Env::pitch, Envelope::fromPitchDrop (5.0f, 30.0, 0.0f));
            expect (p.envelopeFor (0, SamplerProcessor::Env::pitch).isFlatAt (0.0f));
            expect (! p.settingsFor (1).pitch.isFlat());
            // Des valeurs hors limites sont ramenees dans les bornes
            Envelope wild = Envelope::flat (3.0f);
            wild.insert (-5.0, 2.0f);
            p.setEnvelope (SamplerProcessor::Env::amp, wild);
            const auto kept = p.getEnvelope (SamplerProcessor::Env::amp);
            expectWithinAbsoluteError (kept[0].value, 1.0f, 1.0e-6f);
            expect (kept[1].ms >= 0.0);
        }

        beginTest ("Reglage depose par le script : pris une seule fois, reponse ecrite");
        {
            const auto claim = dir.getChildFile ("sampler.claim");
            juce::DynamicObject::Ptr patch = new juce::DynamicObject();
            patch->setProperty ("name", "Kick");
            patch->setProperty ("sample", wav.getFullPathName());
            claim.replaceWithText (juce::JSON::toString (juce::var (patch.get())));
            SamplerProcessor first, second;
            expect (first.tryClaimPatch (claim));
            expect (! claim.existsAsFile(), "fichier pris");
            expect (! second.tryClaimPatch (claim), "un seul plugin prend le reglage");
            expect (first.getSample() != nullptr);
            const auto answer = juce::JSON::parse (dir.getChildFile ("sampler.answer").loadFileAsString());
            expect ((bool) answer.getProperty ("ok", false));
            expect (! first.tryClaimPatch (claim), "une seule fois");

            claim.replaceWithText (juce::JSON::toString (juce::var (patch.get())));
            claim.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::minutes (5));
            SamplerProcessor late;
            expect (! late.tryClaimPatch (claim), "reglage trop ancien : ignore");
            claim.deleteFile();
        }

        beginTest ("Update : le sampler garde ses reglages, seul ce qui a change dans Dovaky Beat arrive");
        {
            using Env = SamplerProcessor::Env;
            const auto update = dir.getChildFile ("sampler.update"), answerFile = dir.getChildFile ("sampler.updated");
            const auto otherWav = dir.getChildFile ("Other.wav");
            expect (wav.copyFileTo (otherWav));
            auto object = [] (std::initializer_list<std::pair<const char*, juce::var>> values)
            {
                auto* o = new juce::DynamicObject();
                for (auto& v : values)
                    o->setProperty (v.first, v.second);
                return juce::var (o);
            };
            auto state = [&] (const juce::File& source, double tune, double volume)
            {
                return object ({ { "source", source.getFullPathName() }, { "tune", tune }, { "volume", volume } });
            };
            auto patch = [&] (const juce::File& sample, bool onC)
            {
                return object ({ { "name", "Bass" }, { "sample", sample.getFullPathName() },
                                 { "params", object ({ { "transpose", 0 }, { "volume", -6.0 }, { "release", 5.0 } }) },
                                 { "browse", object ({ { "category", "bass" }, { "rootOnC", onC } }) } });
            };
            auto request = [&] (const juce::String& uid, const juce::var& old, const juce::var& now, const juce::File& sample, bool onC = false)
            {
                update.replaceWithText (juce::JSON::toString (object ({ { "uid", uid }, { "oldSample", "Bass - " + wav.getFileName() },
                                                                        { "old", old }, { "new", now }, { "patch", patch (sample, onC) } })));
            };
            auto answer = [&] { return juce::JSON::parse (answerFile.loadFileAsString()); };
            auto value = [] (SamplerProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); };

            // Exporte, puis travaille dans Ableton : courbe, filtre, phase, hauteur, volume, son B, lien
            SamplerProcessor p, kick, bystander;
            expect (kick.loadSampleFile (wav) && bystander.loadSampleFile (wav));
            const auto claim = dir.getChildFile ("sampler.claim");
            claim.replaceWithText (juce::JSON::toString (patch (wav, false)));
            expect (p.tryClaimPatch (claim));
            const auto claimed = juce::JSON::parse (dir.getChildFile ("sampler.answer").loadFileAsString());
            expectEquals (claimed.getProperty ("uid", "").toString(), p.getUid(), "le script apprend son identifiant");
            auto curve = Envelope::flat (0.0f);
            curve.insert (40.0, 7.0f);
            p.setEnvelope (Env::pitch, curve);
            p.linkTo (&kick);
            setParam (p, ids::hpf, 700.0f);
            setParam (p, ids::phase, 45.0f);
            setParam (p, ids::release, 80.0f);
            setParam (p, ids::transpose, 3.0f);
            setParam (p, ids::fine, 20.0f);
            setParam (p, ids::volume, -10.0f);
            p.setEditLayer (1);
            expect (p.loadSampleFile (wav));
            p.pollHistory (false);
            p.pollHistory (false);
            const auto soundB = p.getSample();

            // Un autre son, 2 demi-tons plus haut, 3 dB plus fort dans Dovaky Beat
            request (p.getUid(), state (wav, 0.0, -6.0), state (otherWav, 2.0, -3.0), otherWav);
            expect (! bystander.tryTakeUpdate (update) && ! kick.tryTakeUpdate (update), "pour un autre sampler");
            expect (update.existsAsFile());
            expect (p.tryTakeUpdate (update));
            expect (! update.existsAsFile());
            expect ((bool) answer().getProperty ("ok", false));
            expectEquals (answer().getProperty ("uid", "").toString(), p.getUid());
            expectEquals (p.getEditLayer(), 1, "on regle toujours B");
            expect (p.getSample() == soundB, "B ne bouge pas");
            expectEquals (p.getLinkId(), kick.getUid(), "toujours relie");
            p.setEditLayer (0);
            expect (p.getSampleFile() == otherWav, "le nouveau son");
            expect (p.getEnvelope (Env::pitch) == curve, "la courbe reste");
            expectWithinAbsoluteError (value (p, ids::hpf), 700.0f, 0.5f);
            expectWithinAbsoluteError (value (p, ids::phase), 45.0f, 0.1f);
            expectWithinAbsoluteError (value (p, ids::release), 80.0f, 0.1f);
            expectWithinAbsoluteError (value (p, ids::transpose), 5.0f, 0.01f, "l'ecart s'ajoute au reglage");
            expectWithinAbsoluteError (value (p, ids::fine), 20.0f, 0.11f);
            expectWithinAbsoluteError (value (p, ids::volume), -7.0f, 0.05f);
            p.pollHistory (false);
            p.pollHistory (false);
            expect (p.canUndo());
            p.undo();
            expect (p.getSampleFile() == wav, "annuler rend l'ancien son");
            expectWithinAbsoluteError (value (p, ids::volume), -10.0f, 0.05f);
            p.redo();

            // Le volume seul : le son (meme choisi a la main ici) ne bouge pas
            const auto kept = p.getSample();
            request (p.getUid(), state (otherWav, 2.0, -3.0), state (otherWav, 2.0, -4.0), otherWav);
            expect (p.tryTakeUpdate (update));
            expect (p.getSample() == kept);
            expectWithinAbsoluteError (value (p, ids::volume), -8.0f, 0.05f);
            expectWithinAbsoluteError (value (p, ids::fine), 20.0f, 0.11f);

            // Son introuvable : rien ne change, le script l'apprend
            request (p.getUid(), state (otherWav, 2.0, -4.0), state (dir.getChildFile ("gone.wav"), 7.0, 0.0), dir.getChildFile ("gone.wav"));
            expect (p.tryTakeUpdate (update));
            expect (! (bool) answer().getProperty ("ok", true));
            expect (p.getSample() == kept);
            expectWithinAbsoluteError (value (p, ids::volume), -8.0f, 0.05f);

            // Lien d'une ancienne version (sans identifiant) : le seul sampler qui joue encore ce son, sinon personne
            SamplerProcessor old1;
            old1.applyPatch (patch (wav, false));
            setParam (old1, ids::hpf, 900.0f);
            request ({}, juce::var(), state (otherWav, 0.0, -6.0), otherWav);
            {
                SamplerProcessor old2;
                old2.applyPatch (patch (wav, false));
                expect (! old1.tryTakeUpdate (update) && ! old2.tryTakeUpdate (update), "deux possibles : on ne choisit pas au hasard");
            }
            expect (! kick.tryTakeUpdate (update));
            expect (old1.tryTakeUpdate (update));
            expect (old1.getSampleFile() == otherWav);
            expectWithinAbsoluteError (value (old1, ids::hpf), 900.0f, 0.5f);

            // Demande oubliee : ignoree
            request (p.getUid(), state (otherWav, 2.0, -4.0), state (wav, 0.0, 0.0), wav);
            update.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::minutes (5));
            expect (! p.tryTakeUpdate (update));
            update.deleteFile();
        }

        beginTest ("Plugin : notes MIDI a l'echantillon pres");
        {
            SamplerProcessor p;
            expect (p.loadSampleFile (wav));
            p.setPlayConfigDetails (0, 2, 48000.0, 512);
            p.prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> out (2, 512);
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 100);
            p.processBlock (out, midi);
            expectEquals (out.getMagnitude (0, 100), 0.0f, "rien avant la note");
            expectGreaterThan (out.getMagnitude (100, 412), 0.1f);
            expectEquals ((int) p.playPositions().size(), 1);
        }

        beginTest ("Export Dovaky Beat -> reglage du Dovaky Sampler (meme forme que la piste)");
        {
            LaneExport lane;
            lane.name = "Bass";
            lane.colour = 0xff3366ff;
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            lane.sample = SampleData::load (wav, formats);
            lane.pitchSemitones = 2;
            lane.tuneSemitones = 0.3f;
            lane.volumeDb = -6.0f;
            lane.gainDb = 2.5f;
            lane.shape.startMs = 15.0;
            lane.shape.attackMs = 4.0;
            lane.shape.lengthBeats = 0.5;   // 1/8
            lane.shape.fadePercent = 30.0f;
            lane.shape.curve = -0.6f;
            auto patch = samplerPatch (lane, 128.0, wav);
            auto params = patch["params"];
            expectEquals (patch["sample"].toString(), wav.getFullPathName());
            expectEquals ((int) params["transpose"], 2);
            expectWithinAbsoluteError ((double) params["fine"], 30.0, 0.05);
            // 1/8 a 128 BPM = 234,375 ms ; le fondu (30 %) devient le release, la duree s'arrete ou il commence
            expectEquals ((int) params["len"], freeLengthChoice, "duree en ms : le release vient apres");
            expectWithinAbsoluteError ((double) params["lenms"], 234.375 * 0.7, 0.05);
            expectWithinAbsoluteError ((double) params["release"], 234.375 * 0.3, 0.05);
            expectWithinAbsoluteError ((double) params["rcurve"], -60.0, 1.0e-4);
            expect (! params.hasProperty ("fade") && ! params.hasProperty ("fcurve"), "pas de fondu dans le sampler");
            expectEquals ((int) params["mode"], 0, "One-shot");
            expectEquals ((int) params["voices"], 0, "Mono");
            expectWithinAbsoluteError ((double) params["volume"], -3.5, 1.0e-6);

            SamplerProcessor p;
            expect (p.applyPatch (patch));
            const auto s = p.currentSettings();
            expectWithinAbsoluteError (s.shape.startMs, lane.shape.startMs, 0.05);
            expectWithinAbsoluteError (s.amp[0].ms, lane.shape.attackMs, 0.05, "l'attaque : le premier point du volume");
            expectEquals (s.shape.lengthBeats, 0.0);
            expectWithinAbsoluteError (s.shape.lengthMs, 234.375 * 0.7, 0.05);
            expectEquals (s.shape.fadePercent, 0.0f);
            expectWithinAbsoluteError (s.releaseMs, 234.375 * 0.3, 0.05);
            expectWithinAbsoluteError (s.releaseCurve, -0.6f, 1.0e-4f);
            expectWithinAbsoluteError (s.transpose, 2.3f, 1.0e-4f);

            lane.shape.lengthBeats = 0.0;
            lane.shape.lengthMs = 140.0;
            params = samplerPatch (lane, 128.0, wav)["params"];
            expectEquals ((int) params["len"], freeLengthChoice);
            expectWithinAbsoluteError ((double) params["lenms"], 98.0, 0.05);
            expectWithinAbsoluteError ((double) params["release"], 42.0, 0.05);

            lane.gateNotes = true;   // notes de la duree du son : Gate, avec la forme exacte de la piste
            params = samplerPatch (lane, 128.0, wav)["params"];
            expectEquals ((int) params["mode"], 1);
            expectEquals ((int) params["len"], freeLengthChoice);
            expectWithinAbsoluteError ((double) params["lenms"], 98.0, 0.05);
            expectWithinAbsoluteError ((double) params["release"], 42.0, 0.05);
            expectWithinAbsoluteError ((double) params["rcurve"], -60.0, 1.0e-4);

            lane.gateNotes = false;
            lane.shape.lengthMs = 0.0;
            lane.shape.fadePercent = 0.0f;   // tout le son, sans fondu : jusqu'au bout du sample
            params = samplerPatch (lane, 128.0, wav)["params"];
            expectEquals ((int) params["len"], fullLengthChoice);
            lane.shape.lengthMs = 140.0;
            lane.shape.fadePercent = 30.0f;
            lane.gateNotes = true;

            lane.gateNotes = false;
            lane.midi = true;        // mode MIDI : Gate, poly
            params = samplerPatch (lane, 128.0, wav)["params"];
            expectEquals ((int) params["mode"], 1);
            expectEquals ((int) params["voices"], 1);

            // Dans la demande pour Ableton
            ExportRequest req;
            req.exportRoot = dir.getChildFile ("Exports");
            req.jobsDir = dir.getChildFile ("Jobs");
            lane.midi = false;
            lane.steps[0] = stepOn;
            lane.useSampler = true;
            req.lanes[0] = lane;
            req.lanes[1] = lane;
            req.lanes[1].name = "Kick";
            req.lanes[1].useSampler = false;
            const auto res = exportBeat (req);
            expect (res.ok, res.error);
            const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
            expectEquals (job["tracks"][0]["instrument"].toString(), juce::String ("sampler"));
            expect (juce::File (job["tracks"][0]["sampler"]["sample"].toString()).existsAsFile(), "le sample copie dans l'export");
            expect (job["tracks"][0]["simpler"].isObject(), "le Simpler reste le repli");
            expect (! job["tracks"][1].hasProperty ("instrument"));
        }

        beginTest ("Export -> le Dovaky Sampler sonne exactement comme la piste de Dovaky Beat");
        {
            // Un son riche (deux sinus + decroissance) pour voir hauteur, debut, enveloppe et volume
            juce::AudioBuffer<float> src (2, 30000);
            for (int i = 0; i < src.getNumSamples(); ++i)
            {
                const float env = std::exp (-(float) i / 12000.0f);
                src.setSample (0, i, env * (0.5f * (float) std::sin (i * 0.031) + 0.3f * (float) std::sin (i * 0.173)));
                src.setSample (1, i, env * (0.4f * (float) std::sin (i * 0.029) + 0.2f * (float) std::sin (i * 0.11)));
            }
            const auto file = dir.getChildFile ("Compare.wav");
            writeWav (file, src, 48000.0);
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();

            const double bpm = 124.0, rate = 48000.0;
            const float swing = 0.15f;
            auto compare = [&] (LaneExport lane, const juce::String& what)
            {
                lane.sample = SampleData::load (file, formats);
                lane.useSampler = true;
                lane.name = "Lane";
                lane.colour = 0xff3366ff;

                ExportRequest req;
                req.exportRoot = dir.getChildFile ("CompareExports");
                req.jobsDir = dir.getChildFile ("CompareJobs");
                req.bpm = bpm;
                req.swing = swing;
                req.sampleRate = rate;
                req.lanes[0] = lane;
                const auto res = exportBeat (req);
                expect (res.ok, res.error);
                const auto track = juce::JSON::parse (res.jobFile.loadFileAsString())["tracks"][0];
                expectEquals (track["instrument"].toString(), juce::String ("sampler"), what);

                // Le sampler tel que le script le charge : son reglage, les notes du clip, fader a 0 dB
                SamplerProcessor p;
                expect (p.applyPatch (track["sampler"]), what);
                const auto s = p.currentSettings();
                const auto sample = p.getSample();
                struct Ev { int at; bool on; int note; float velocity; };
                std::vector<Ev> evs;
                const double perBeat = rate * 60.0 / bpm;
                for (const auto& n : *track["notes"].getArray())
                {
                    const int start = (int) std::round ((double) n[1] * perBeat);
                    evs.push_back ({ start, true, (int) n[0], (float) (int) n[3] / 127.0f });
                    evs.push_back ({ (int) std::round (((double) n[1] + (double) n[2]) * perBeat), false, (int) n[0], 0.0f });
                }
                std::stable_sort (evs.begin(), evs.end(), [] (const Ev& a, const Ev& b) { return a.at != b.at ? a.at < b.at : (! a.on && b.on); });

                const auto expected = renderLoop (lane, swing, bpm, rate, numBars, true);
                const int loopLength = expected.getNumSamples();
                juce::AudioBuffer<float> work (2, loopLength + 200000);
                work.clear();
                Engine engine;
                engine.setSampleRate (rate);
                int cursor = 0;
                for (const auto& ev : evs)
                {
                    const int at = juce::jlimit (0, loopLength, ev.at);
                    engine.render (work, cursor, at - cursor);
                    cursor = at;
                    if (ev.on)
                        engine.noteOn (ev.note, ev.velocity, sample, s, bpm);
                    else
                        engine.noteOff (ev.note, s);
                }
                engine.render (work, cursor, work.getNumSamples() - cursor);
                juce::AudioBuffer<float> got (2, loopLength);
                for (int ch = 0; ch < 2; ++ch)
                {
                    got.copyFrom (ch, 0, work, ch, 0, loopLength);
                    for (int offset = loopLength; offset < work.getNumSamples(); offset += loopLength)
                        got.addFrom (ch, 0, work, ch, offset, juce::jmin (loopLength, work.getNumSamples() - offset));
                }

                double diff = 0.0, energy = 0.0;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < loopLength; ++i)
                    {
                        const double d = got.getSample (ch, i) - expected.getSample (ch, i);
                        diff += d * d;
                        energy += (double) expected.getSample (ch, i) * expected.getSample (ch, i);
                    }
                expect (energy > 1.0, what + ": la piste joue");
                const double errorDb = 10.0 * std::log10 (juce::jmax (1.0e-20, diff / energy));
                logMessage ("  " + what + " : ecart " + juce::String (errorDb, 1) + " dB");
                expect (errorDb < -50.0, what + ": ecart " + juce::String (errorDb, 1) + " dB");
            };

            LaneExport oneShot;
            oneShot.category = catPerc;
            for (int st : { 0, 3, 6, 8, 11, 14, 16, 22, 27, 30 })
                oneShot.steps[(size_t) st] = st % 3 == 0 ? stepOn : (uint8_t) 70;   // velocites differentes
            oneShot.pitchSemitones = 2;
            oneShot.tuneSemitones = 0.37f;
            oneShot.volumeDb = -6.0f;
            oneShot.gainDb = 2.37f;
            oneShot.shape.startMs = 15.3;
            oneShot.shape.attackMs = 4.2;
            oneShot.shape.lengthBeats = 0.5;
            oneShot.shape.fadePercent = 30.0f;
            oneShot.shape.curve = -0.63f;
            compare (oneShot, "one-shot, duree en temps, fondu courbe, PITCH + accordage");

            auto freeLength = oneShot;
            freeLength.shape.lengthBeats = 0.0;
            freeLength.shape.lengthMs = 143.7;
            freeLength.shape.curve = 0.45f;
            compare (freeLength, "one-shot, duree libre");

            auto full = oneShot;
            full.shape = {};
            full.pitchSemitones = -5;
            full.tuneSemitones = 0.0f;
            compare (full, "one-shot, son entier");

            auto gateNotes = oneShot;
            gateNotes.gateNotes = true;
            gateNotes.shape.lengthBeats = 0.25;
            compare (gateNotes, "notes de la duree du son (Gate)");

            auto onC = oneShot;
            onC.category = catBass;
            onC.rootOnC = true;
            onC.detectedPitch = 43.3f;
            compare (onC, "basse sur C");

            LaneExport midi;
            midi.category = catBass;
            midi.midi = true;
            midi.midiRoot = 45.2f;
            midi.midiBeats = 4.0;
            midi.volumeDb = -3.0f;
            midi.shape.startMs = 8.0;
            midi.shape.attackMs = 2.0;
            for (auto [pitch, start, length] : { std::tuple<int, double, double> { 36, 0.0, 0.5 }, { 43, 0.5, 1.0 }, { 48, 1.0, 0.75 },
                                                 { 41, 2.0, 1.5 }, { 36, 3.5, 0.25 } })
            {
                NoteEvent n;
                n.pitch = pitch;
                n.startBeats = start;
                n.durationBeats = length;
                n.velocity = 100;
                midi.midiNotes.push_back (n);
            }
            compare (midi, "piste MIDI");
        }

        beginTest ("Export -> le sampler reprend la recherche de la piste (type, style, sample de la bibliotheque)");
        {
            LaneExport lane;
            lane.name = "Bass";
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            lane.sample = SampleData::load (wav, formats);
            lane.category = catBass;
            lane.libraryFile = wav;
            lane.style = "techno";
            lane.filter = "reese";
            lane.samePack = true;
            lane.recentChoice = 1;
            lane.favourites = FavouriteList().toString();
            const auto copy = dir.getChildFile ("Export copy.wav");
            wav.copyFileTo (copy);
            const auto patch = samplerPatch (lane, 120.0, copy);
            expectEquals (patch["browse"]["category"].toString(), juce::String ("bass"));
            expectEquals (patch["browse"]["libraryFile"].toString(), wav.getFullPathName());

            SamplerProcessor p;
            expect (p.applyPatch (patch));
            expectEquals (p.getCategory(), (int) catBass);
            expect (p.getSampleFile() == wav, "le sample de la bibliotheque, pas la copie");
            expectEquals (p.getStyle(), juce::String ("techno"));
            expectEquals (p.getFilter(), juce::String ("reese"));
            expect (p.isSamePack());
            expectEquals (p.getRecentChoice(), 1);
        }

        beginTest ("Choix du son comme une piste : type, fleches, de, mots, meme pack, favoris, etat");
        {
            const auto lib = dir.getChildFile ("BrowseLib");
            const auto packA = lib.getChildFile ("Pack A"), packB = lib.getChildFile ("Pack B");
            packA.createDirectory();
            packB.createDirectory();
            writeTestSample (packA, "Kick_Punchy_01.wav", 4800, 0.5f, false);
            writeTestSample (packA, "Kick_Deep_02.wav", 4800, 0.5f, false);
            writeTestSample (packA, "Kick_909_03.wav", 4800, 0.5f, false);
            writeTestSample (packB, "Kick_Other_04.wav", 4800, 0.5f, false);
            wav.copyFileTo (packB.getChildFile ("Bass_Reese_F.wav"));
            SampleDatabase db (dir.getChildFile ("browse-data"), false);
            for (auto& f : db.getFolders())
                db.removeFolder (f);
            db.addFolder (lib);
            db.scanNow();
            expectEquals (db.getFiles (catKick).size(), 4);
            expectEquals (db.getFiles (catBass).size(), 1);

            SamplerProcessor p;
            p.setDatabase (&db);
            expectEquals (p.getCategory(), (int) catKick);
            p.randomSample();
            expect (p.getSample() != nullptr);
            int total = 0;
            expect (p.getLibraryPosition (total) >= 0);
            expectEquals (total, 4);
            const auto first = p.getSampleFile();
            p.stepSample (+1);
            expect (p.getSampleFile() != first);
            p.stepSample (-1);
            expect (p.getSampleFile() == first);

            p.setFilter ("909");
            p.randomSample();
            expectEquals (p.getSampleFile().getFileName(), juce::String ("Kick_909_03.wav"));
            p.setFilter ({});

            p.setSamePack (true);
            p.getLibraryPosition (total);
            expectEquals (total, 3, "Pack A seulement");
            expectEquals (p.getPack(), juce::String ("Pack A"));
            p.setSamePack (false);

            p.toggleFavourite();
            expect (p.isFavourite());
            p.setFavouritesOnly (true);
            p.getLibraryPosition (total);
            expectEquals (total, 1);
            p.stepSample (+1);
            expectEquals (p.getSampleFile().getFileName(), juce::String ("Kick_909_03.wav"));
            p.setFavouritesOnly (false);

            p.setCategory (catBass);
            expectEquals (p.getSampleFile().getFileName(), juce::String ("Bass_Reese_F.wav"));
            expect (p.getColour() == samplerColour(), "la couleur ne suit pas le type");

            p.setFavouritesOnly (true);
            p.getLibraryPosition (total);
            expectEquals (total, 0, "pas de basse favorite");
            p.stepSample (+1);
            expect (p.getStatus().startsWith ("No favourite"), p.getStatus());
            p.setFavouritesOnly (false);

            p.setRecentChoice (2);
            p.setStyle ("techno");
            juce::MemoryBlock state;
            p.getStateInformation (state);
            SamplerProcessor q;
            q.setDatabase (&db);
            q.setStateInformation (state.getData(), (int) state.getSize());
            expectEquals (q.getCategory(), (int) catBass);
            expectEquals (q.getStyle(), juce::String ("techno"));
            expectEquals (q.getRecentChoice(), 2);
            expect (q.getSampleFile() == p.getSampleFile());
            q.setStyle ({});
            q.setCategory (catKick);
            q.setFavouritesOnly (true);
            q.getLibraryPosition (total);
            expectEquals (total, 1, "les favoris sont gardes avec le projet");

            // Bibliotheque relue quand Dovaky Beat la met a jour
            SampleDatabase reader (dir.getChildFile ("browse-data"), false);
            expectEquals (reader.getFiles (catKick).size(), 4);
            writeTestSample (packB, "Kick_New_05.wav", 4800, 0.5f, false);
            db.scanNow();
            expectEquals (reader.getFiles (catKick).size(), 4);
            reader.reloadFromCache();
            expectEquals (reader.getFiles (catKick).size(), 5);
        }

        beginTest ("On C : Transpose cale la hauteur du son sur la note racine");
        {
            juce::AudioBuffer<float> a2 (1, 48000);
            for (int i = 0; i < a2.getNumSamples(); ++i)
                a2.setSample (0, i, 0.7f * (float) std::sin (juce::MathConstants<double>::twoPi * 110.0 * i / 48000.0));   // A2 = 45
            const auto file = dir.getChildFile ("Sub_A.wav");
            writeWav (file, a2, 48000.0);
            SamplerProcessor p;
            expect (p.loadLibrarySample (file));
            const float pitch = p.getDetectedPitch();
            expectWithinAbsoluteError (pitch, 45.0f, 0.3f);
            p.setRootOnC (true);
            expectWithinAbsoluteError (p.currentSettings().transpose, 60.0f - pitch, 0.011f);
            p.setRootOnC (false);
            expectWithinAbsoluteError (p.currentSettings().transpose, 0.0f, 1.0e-4f);
        }

        beginTest ("Hauteur du sample : chutes rapides, bruit, harmoniques, sons courts");
        {
            constexpr double rate = 44100.0;
            juce::Random random (3);
            struct Sound
            {
                const char* name;
                double seconds, from, to, minGood;   // de from a to (s) : au moins minGood des instants justes a un demi-ton pres
                std::function<double (double)> hz, level, noise;
                std::vector<double> harmonics;
            };
            auto constant = [] (double v) { return [v] (double) { return v; }; };
            auto fall = [] (double perSecond, double top = 1.0) { return [=] (double t) { return top * std::exp (-t * perSecond); }; };
            std::vector<double> saw;
            for (int k = 1; k < 30; ++k)
                saw.push_back (1.0 / k);
            const std::vector<Sound> sounds {
                { "kick", 0.4, 0.004, 0.35, 0.85, [] (double t) { return 48.0 + 200.0 * std::exp (-t / 0.025); }, fall (8.0), constant (0.0), { 1.0 } },
                { "kick avec clic et souffle", 0.4, 0.01, 0.35, 0.85, [] (double t) { return 50.0 + 300.0 * std::exp (-t / 0.02); }, fall (8.0), fall (120.0, 0.15), { 1.0, 0.2 } },
                { "808", 1.2, 0.0, 1.0, 0.95, [] (double t) { return 40.0 * std::exp2 (std::exp (-t * 8.0)); }, fall (2.0), constant (0.0), { 1.0, 0.15 } },
                { "snare", 0.3, 0.01, 0.12, 0.9, [] (double t) { return 180.0 + 60.0 * std::exp (-t / 0.015); }, fall (18.0), fall (15.0, 0.12), { 1.0, 0.4 } },
                { "snare tres bruitee", 0.3, 0.01, 0.12, 0.85, constant (190.0), fall (18.0), fall (15.0, 0.3), { 1.0 } },
                { "reese", 1.0, 0.0, 1.0, 0.95, constant (43.65), fall (1.2), constant (0.0), saw },
                { "fondamentale absente", 0.6, 0.0, 0.6, 0.95, constant (82.0), constant (1.0), constant (0.0), { 0.0, 1.0, 0.8, 0.6 } },
                { "voix", 1.0, 0.0, 1.0, 0.95, [] (double t) { return 220.0 * std::exp2 (0.5 / 12.0 * std::sin (34.5 * t)); }, constant (1.0), constant (0.02), { 0.5, 1.0, 0.9, 0.3 } },
                { "sub de 60 ms", 0.06, 0.0, 0.06, 0.95, constant (55.0), constant (1.0), constant (0.0), { 1.0 } },
                { "bruit blanc", 0.6, 0.0, 0.6, 0.0, nullptr, constant (0.0), constant (0.3), {} } };
            for (auto& sound : sounds)
            {
                SampleData data;
                data.sampleRate = rate;
                data.buffer.setSize (1, (int) (sound.seconds * rate));
                double phase = 0.0;
                for (int i = 0; i < data.buffer.getNumSamples(); ++i)
                {
                    const double t = i / rate;
                    double v = 0.0;
                    for (size_t k = 0; k < sound.harmonics.size(); ++k)
                        v += sound.harmonics[k] * std::sin (juce::MathConstants<double>::twoPi * phase * (double) (k + 1));
                    // bruit a peu pres gaussien : somme de tirages
                    double n = -6.0;
                    for (int k = 0; k < 12; ++k)
                        n += random.nextDouble();
                    data.buffer.setSample (0, i, (float) (0.5 * v * sound.level (t) + n * sound.noise (t)));
                    if (sound.hz != nullptr)
                        phase += sound.hz (t) / rate;
                }
                const auto points = trackPitch (data);
                if (sound.hz == nullptr)
                {
                    expect (points.empty(), juce::String (sound.name) + " : aucune hauteur");
                    continue;
                }
                int good = 0, total = 0;
                for (auto& pt : points)
                    if (const double t = pt.position / rate; t >= sound.from && t <= sound.to)
                    {
                        ++total;
                        good += std::abs (pt.note - (float) (69.0 + 12.0 * std::log2 (sound.hz (t) / 440.0))) < 0.5f ? 1 : 0;
                    }
                expectGreaterThan (total, 10, sound.name);
                expectGreaterOrEqual ((double) good / juce::jmax (1, total), sound.minGood, sound.name);
            }
        }

        beginTest ("Attaque et release : tirer le premier point, courber les segments a la souris");
        {
            SamplerProcessor p;
            expect (p.loadLibrarySample (wav));
            EnvelopeView view (p);
            view.setSize (800, 300);
            using Handle = EnvelopeView::Handle;
            using Kind = EnvelopeView::Kind;
            using Env = SamplerProcessor::Env;
            setParam (p, ids::release, 100.0f);
            view.dragHandleTo (EnvelopeView::handle (Kind::end), { view.computeGeometry().xForHeard (0.25 * 48000.0), 28.0f });
            auto mouse = [&view] (juce::Point<float> from, juce::Point<float> to, bool dragged)
            {
                const auto now = juce::Time::getCurrentTime();
                auto event = [&] (juce::Point<float> at)
                {
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
                                             1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &view, &view, now, from, now, 1, dragged);
                };
                view.mouseDown (event (from));
                if (dragged)
                    view.mouseDrag (event (to));
                view.mouseUp (event (to));
            };

            // Le premier point tire a droite : l'attaque, qu'on voit et qu'on entend
            auto g = view.computeGeometry();
            const auto first = view.handlePosition (g, Handle::point (0));
            mouse (first, { g.xForHeard (0.08 * g.rate), g.yFor (1.0f) }, true);
            auto amp = p.getEnvelope (Env::amp);
            expectEquals (amp.count, 1);
            expect (amp.hasAttack());
            expectWithinAbsoluteError (amp[0].ms, 80.0, 2.0);
            g = view.computeGeometry();
            const double middle = 0.5 * g.heardForMs (amp[0].ms);
            expectWithinAbsoluteError (view.envelopeAt (g, middle), 0.5f, 0.02f, "le son monte tout droit");
            expectWithinAbsoluteError (view.envelopeAt (g, 0.0), 0.0f, 0.01f);
            expectWithinAbsoluteError (view.envelopeAt (g, 0.1 * g.rate), 1.0f, 1.0e-4f);
            expect (p.currentSettings().heardAmp().count == 2, "joue : un point a zero au debut de la note");

            // Tirer sa ligne : la courbe (elle passe sous la souris), sans ajouter de point
            const juce::Point<float> onLine { g.xForHeard (middle), g.yFor (view.envelopeAt (g, middle, true)) };
            expect (view.isOnAttack (onLine));
            mouse (onLine, { onLine.x + 25.0f, g.yFor (0.75f) }, true);
            amp = p.getEnvelope (Env::amp);
            expectEquals (amp.count, 1, "tirer : pas de point");
            expectGreaterThan (amp.attackCurve, 0.1f);
            g = view.computeGeometry();
            expectWithinAbsoluteError (view.envelopeAt (g, middle, true), 0.75f, 0.02f, "la ligne passe sous la souris");
            // ... un simple clic ajoute un point Smooth, dans l'attaque
            mouse ({ onLine.x, g.yFor (0.75f) }, { onLine.x, g.yFor (0.75f) }, false);
            amp = p.getEnvelope (Env::amp);
            expectEquals (amp.count, 2, "un clic : un point");
            expectWithinAbsoluteError (g.heardForMs (amp[0].ms), middle, 60.0);
            expect (amp[0].type == Envelope::Type::smooth);
            view.removePoint (0);
            expectEquals (p.getEnvelope (Env::amp).count, 1);

            // La courbe de l'attaque : gardee dans le projet
            juce::MemoryBlock state;
            p.getStateInformation (state);
            SamplerProcessor copy;
            copy.setStateInformation (state.getData(), (int) state.getSize());
            expect (copy.getEnvelope (Env::amp) == p.getEnvelope (Env::amp) && copy.getEnvelope (Env::amp).attackCurve > 0.1f);

            // Le release : meme geste sur sa ligne (le parametre Release curve suit)
            g = view.computeGeometry();
            const double half = 0.5 * (g.releaseStart + g.releaseEnd);
            const juce::Point<float> onRelease { g.xForHeard (half), g.yFor (view.envelopeAt (g, half, true)) };
            expect (view.handleAt (onRelease).kind == Kind::releaseCurve);
            const int count = p.getEnvelope (Env::amp).count;
            mouse (onRelease, onRelease, false);
            expectWithinAbsoluteError (p.currentSettings().releaseCurve, 0.0f, 1.0e-6f, "un clic ne change rien");
            for (float target : { 0.25f, 0.8f })
            {
                const juce::Point<float> grab { onRelease.x, g.yFor (view.envelopeAt (view.computeGeometry(), half, true)) };
                mouse (grab, { grab.x - 15.0f, g.yFor (target) }, true);
                expectWithinAbsoluteError (view.envelopeAt (view.computeGeometry(), half, true), target, 0.02f, "le release passe sous la souris");
            }
            expectGreaterThan (p.currentSettings().releaseCurve, 0.1f);
            expectEquals (p.getEnvelope (Env::amp).count, count, "pas de point dans le release");
            const float before = p.currentSettings().releaseMs > 0.0 ? (float) p.currentSettings().releaseMs : 0.0f;
            expectWithinAbsoluteError (before, 100.0f, 0.1f, "sa duree ne bouge pas");

            // Enlever l'attaque (menu ou double-clic sur le premier point)
            view.removePoint (0);
            expect (p.getEnvelope (Env::amp).isFlatAt (1.0f));
            // Dans le moteur, le note off et 32 points tiennent avec l'attaque
            Envelope full = Envelope::flat (1.0f);
            full.points[0].ms = 5.0;
            while (full.count < Envelope::maxUserPoints)
                full.insert (10.0 * full.count, 0.5f);
            full.noteOffValue = 0.8f;
            const auto played = full.withAttack().withNoteOff (1000.0);
            expectEquals (played.count, Envelope::maxPoints);
            expectWithinAbsoluteError (played.last().value, 0.8f, 1.0e-6f);
        }

        beginTest ("Forme d'onde : on voit les cycles (une sinus monte puis descend)");
        {
            const auto file = dir.getChildFile ("Cycles.wav");
            {
                // 20 cycles : une vingtaine de pixels chacun dans la vue
                juce::AudioBuffer<float> b (2, 19200);
                for (int i = 0; i < b.getNumSamples(); ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        b.setSample (ch, i, 0.8f * (float) std::sin (juce::MathConstants<double>::twoPi * 50.0 * i / 48000.0));
                writeWav (file, b, 48000.0);
            }
            SamplerProcessor p;
            expect (p.loadSampleFile (file));
            p.setZeroSnap (false);
            EnvelopeView view (p);
            view.setSize (800, 300);
            auto look = [&]
            {
                const auto g = view.computeGeometry();
                const auto image = view.createComponentSnapshot (view.getLocalBounds());
                // Au sommet d'un cycle, la couleur du son est au-dessus du zero et pas en dessous ; au creux, l'inverse
                auto lit = [&] (double seconds, float level)
                {
                    const auto c = image.getPixelAt (juce::roundToInt (g.xForHeard (seconds * g.rate)), juce::roundToInt (g.area.getCentreY() - level * 0.5f * g.area.getHeight()));
                    return c.getSaturation() > 0.3f && c.getBrightness() > 0.35f;
                };
                int good = 0;
                for (int k = 4; k < 12; ++k)
                {
                    good += lit (k * 0.02 + 0.005, 0.5f) && ! lit (k * 0.02 + 0.005, -0.5f) ? 1 : 0;
                    good += lit (k * 0.02 + 0.015, -0.5f) && ! lit (k * 0.02 + 0.015, 0.5f) ? 1 : 0;
                }
                return good;
            };
            expectEquals (look(), 16, "vue d'ensemble");
            view.zoomBy (1.6, 200.0f);
            expect (view.isZoomed());
            view.zoomToFit();
        }

        beginTest ("Forme d'onde : apres le filtre quand il est allume");
        {
            const auto file = dir.getChildFile ("Filtered.wav");
            {
                // 50 Hz (fort) + 3 kHz (faible)
                juce::AudioBuffer<float> b (2, 19200);
                for (int i = 0; i < b.getNumSamples(); ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        b.setSample (ch, i, 0.6f * (float) std::sin (juce::MathConstants<double>::twoPi * 50.0 * i / 48000.0)
                                                + 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 3000.0 * i / 48000.0));
                writeWav (file, b, 48000.0);
            }
            SamplerProcessor p;
            expect (p.loadSampleFile (file));
            p.setZeroSnap (false);
            auto set = [&p] (const char* id, float v)
            {
                auto* param = p.apvts.getParameter (id);
                param->setValueNotifyingHost (param->convertTo0to1 (v));
            };
            EnvelopeView view (p);
            view.setSize (800, 300);

            // Les memes echantillons que le moteur (filtre, hauteur, enveloppe)
            set (ids::filterOn, 1.0f);
            set (ids::hpf, 200.0f);
            set (ids::hpfSlope, 2.0f);
            set (ids::lpf, 5000.0f);
            set (ids::lpfRes, 40.0f);
            auto worst = [&]
            {
                const auto g = view.computeGeometry();
                const auto& mine = view.filteredWave (g);
                const auto& engine = view.renderedLayer (0, g);
                const float gain = juce::Decibels::decibelsToGain (p.currentSettings().volumeDb);
                float d = 0.0f;
                const int n = juce::jmin (15000, (int) juce::jmin (mine.size(), engine.size()));
                expectGreaterThan (n, 9000);
                for (int i = 0; i < n; ++i)
                    d = juce::jmax (d, std::abs (mine[(size_t) i] * view.envelopeAt (g, i) - engine[(size_t) i] / gain));
                return d;
            };
            expectLessThan (worst(), 1.0e-3f);
            set (ids::transpose, 5.0f);
            expectLessThan (worst(), 1.0e-3f, "transpose");
            set (ids::hpf, 90.0f);
            expectLessThan (worst(), 1.0e-3f, "le filtre bouge : recalcule");
            set (ids::transpose, 0.0f);

            // A l'ecran : le passe-haut enleve les cycles de 50 Hz ; eteint, ils reviennent (vue d'ensemble, puis zoome)
            set (ids::hpf, 1000.0f);
            for (double zoom : { 1.0, 20.0, 6.0 })
            {
                if (zoom > 1.0)
                    view.zoomBy (zoom, 200.0f);
                auto height = [&]   // le plus haut pixel de la couleur du son, en part de la hauteur de la vue
                {
                    const auto g = view.computeGeometry();
                    const auto image = view.createComponentSnapshot (view.getLocalBounds());
                    float top = 0.0f;
                    for (int x = (int) g.area.getX() + 20; x < (int) g.area.getRight() - 20; ++x)
                        for (int y = (int) g.area.getY() + 12; y < (int) g.area.getCentreY(); ++y)
                            if (const auto c = image.getPixelAt (x, y); g.heardAt ((float) x) < 0.3 * g.rate && c.getSaturation() > 0.3f && c.getBrightness() > 0.35f)
                            {
                                top = juce::jmax (top, (g.area.getCentreY() - (float) y) / (0.5f * g.area.getHeight()));
                                break;
                            }
                    return top;
                };
                const float with = height();
                set (ids::filterOn, 0.0f);
                const float without = height();
                set (ids::filterOn, 1.0f);
                expect (with > 0.12f && with < 0.45f, "filtre allume : les 3 kHz seuls (" + juce::String (with, 3) + ")");
                expect (without > with + 0.2f, "filtre eteint : le son entier (" + juce::String (without, 3) + ")");
            }
        }

        beginTest ("Vue Pitch : la hauteur se calcule a la demande, les notes restent en place");
        {
            SamplerProcessor p;
            expect (p.loadLibrarySample (wav));
            EnvelopeView view (p);
            view.setSize (800, 300);
            using Handle = EnvelopeView::Handle;
            using Env = SamplerProcessor::Env;
            view.setPitchView (true);
            auto g = view.computeGeometry();
            expect (view.pitchTrack().empty(), "rien n'est calcule d'emblee");
            const float low = g.pitchLow, high = g.pitchHigh;
            for (float semis : { 5.0f, -4.0f, 8.0f, 0.0f })
            {
                view.dragHandleTo (Handle::point (0), { 0.0f, g.yForNote (g.basePitch + semis) });
                const auto now = view.computeGeometry();
                expectEquals (now.pitchLow, low, "tirer un point : la vue ne bouge pas");
                expectEquals (now.pitchHigh, high);
            }
            // Au-dela du bord : la vue suit le point, sans changer d'echelle
            view.dragHandleTo (Handle::point (0), { 0.0f, g.area.getY() - 20.0f });
            auto moved = view.computeGeometry();
            expectGreaterThan (moved.pitchHigh, high);
            expectWithinAbsoluteError (moved.pitchHigh - moved.pitchLow, high - low, 1.0e-3f);
            expectWithinAbsoluteError (view.handlePosition (moved, Handle::point (0)).y, moved.area.getY(), 0.5f, "le point reste au bord");
            view.dragHandleTo (Handle::point (0), { 0.0f, moved.yForNote (moved.basePitch) });
            expectWithinAbsoluteError (view.computeGeometry().pitchHigh, moved.pitchHigh, 1.0e-4f, "et la vue reste la");

            // Maj + molette : les notes ; Fit remet tout
            const auto t = juce::Time::getCurrentTime();
            const juce::Point<float> at { 300.0f, 150.0f };
            const juce::MouseEvent shift (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::shiftModifier,
                                          1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &view, &view, t, at, t, 0, false);
            juce::MouseWheelDetails wheel { 0.0f, 0.4f, false, false, false };
            const auto before = view.computeGeometry();
            view.mouseWheelMove (shift, wheel);
            const auto after = view.computeGeometry();
            expectWithinAbsoluteError (after.pitchLow - before.pitchLow, 0.2f * (high - low), 0.01f, "Maj + molette : les notes defilent");
            expectWithinAbsoluteError (after.viewStart, before.viewStart, 1.0e-9, "pas le temps");
            view.zoomToFit();
            g = view.computeGeometry();
            expectWithinAbsoluteError (g.pitchHigh - g.pitchLow, high - low, 0.01f);

            // Zoom vertical : Cmd + molette partout, ou la molette / le pad sur les noms des notes ; la note visee reste la
            auto event = [&] (juce::Point<float> where, juce::ModifierKeys mods, juce::Point<float> from, bool wasDragged)
            {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), where, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                         &view, &view, t, from, t, 1, wasDragged);
            };
            const juce::Point<float> names { g.area.getX() - 20.0f, 150.0f };
            expect (view.isOverNotes (names) && ! view.isOverNotes (at));
            wheel.deltaY = 0.5f;
            for (const auto& e : { event (at, juce::ModifierKeys::commandModifier, at, false), event (names, {}, names, false) })
            {
                view.zoomToFit();
                g = view.computeGeometry();
                const float aimed = g.noteAt (150.0f);
                view.mouseWheelMove (e, wheel);
                const auto closer = view.computeGeometry();
                expectWithinAbsoluteError (closer.pitchHigh - closer.pitchLow, 0.5f * (high - low), 0.01f, "deux fois plus pres");
                expectWithinAbsoluteError (closer.noteAt (150.0f), aimed, 0.01f);
                expectWithinAbsoluteError (closer.viewLength, g.viewLength, 1.0e-9, "le temps ne zoome pas");
            }
            view.mouseMagnify (event (names, {}, names, false), 2.0f);
            expectWithinAbsoluteError (view.computeGeometry().pitchHigh - view.computeGeometry().pitchLow, 0.25f * (high - low), 0.01f, "le pad aussi");
            // Tirer les noms : la note suit la souris, sans rien changer au son
            {
                g = view.computeGeometry();
                const float grabbed = g.noteAt (120.0f);
                const auto from = names.withY (120.0f), to = names.withY (160.0f);
                view.mouseDown (event (from, juce::ModifierKeys::leftButtonModifier, from, false));
                view.mouseDrag (event (to, juce::ModifierKeys::leftButtonModifier, from, true));
                view.mouseUp (event (to, {}, from, true));
                expectWithinAbsoluteError (view.computeGeometry().noteAt (160.0f), grabbed, 0.01f);
                expectEquals (p.getEnvelope (Env::pitch).count, 1, "aucun point ajoute");
            }
            // Notes zoomees : le point tire plus haut que la vue l'emmene avec lui
            {
                view.zoomToFit();
                g = view.computeGeometry();
                const auto kept = p.getEnvelope (Env::pitch);
                const auto from = view.handlePosition (g, Handle::point (0));
                view.zoomNotesBy (3.0, from.y);
                const auto to = from.withY (g.area.getY() - 60.0f);
                view.mouseDown (event (from, juce::ModifierKeys::leftButtonModifier, from, false));
                view.mouseDrag (event (to, juce::ModifierKeys::leftButtonModifier, from, true));
                g = view.computeGeometry();
                expectWithinAbsoluteError (g.pitchHigh, g.basePitch + p.getEnvelope (Env::pitch)[0].value, 0.01f);
                expectGreaterThan (p.getEnvelope (Env::pitch)[0].value, kept[0].value);
                view.mouseUp (event (to, {}, from, true));
                p.setEnvelope (Env::pitch, kept);
            }
            for (int i = 0; i < 12; ++i)
                view.zoomNotesBy (4.0, 150.0f);
            expectWithinAbsoluteError (view.computeGeometry().pitchHigh - view.computeGeometry().pitchLow, 3.0f, 0.01f, "au plus pres : 3 demi-tons");
            view.zoomToFit();
            g = view.computeGeometry();
            expectWithinAbsoluteError (g.pitchHigh - g.pitchLow, high - low, 0.01f, "Fit : tout");

            // La note ou ca se termine : une 808 qui tombe d'une octave et se pose sur F0, 20 centiemes trop haut
            {
                const auto fall = dir.getChildFile ("Fall_F.wav");
                juce::AudioBuffer<float> b (1, 48000);
                double turn = 0.0;
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const double sec = i / 48000.0, note = 29.2 + 12.0 * std::exp (-sec / 0.05);
                    turn += 440.0 * std::exp2 ((note - 69.0) / 12.0) / 48000.0;
                    b.setSample (0, i, 0.7f * (float) std::sin (juce::MathConstants<double>::twoPi * turn));
                }
                writeWav (fall, b, 48000.0);
                SamplerProcessor q;
                expect (q.loadSampleFile (fall));
                auto setQ = [&q] (const char* id, float v)
                {
                    auto* param = q.apvts.getParameter (id);
                    param->setValueNotifyingHost (param->convertTo0to1 (v));
                };
                setQ (ids::transpose, 0.0f);
                setQ (ids::fine, 0.0f);
                EnvelopeView v (q);
                v.setSize (800, 300);
                v.setPitchView (true);
                expect (! v.endNote (v.computeGeometry(), true).has_value(), "rien de detecte");
                expect (v.detectPitch());
                const auto end = v.endNote (v.computeGeometry(), true);
                expect (end.has_value());
                if (end.has_value())
                {
                    expectWithinAbsoluteError (end->note, 29.2f, 0.06f);
                    expect (EnvelopeView::noteText (end->note).startsWith ("F0 +"), EnvelopeView::noteText (end->note));
                }
                setQ (ids::transpose, 7.0f);
                const auto up = v.endNote (v.computeGeometry(), true), original = v.endNote (v.computeGeometry(), false);
                expect (up.has_value() && std::abs (up->note - 36.2f) < 0.06f, "ce qu'on entend suit Transpose");
                expect (original.has_value() && std::abs (original->note - 29.2f) < 0.06f, "pas le fichier");
                expect (! v.createComponentSnapshot (v.getLocalBounds()).isNull());
                // Une descente de 2 demi-tons a la fin : la note ou la courbe s'arrete, pas la moyenne de la descente
                {
                    Envelope bend = Envelope::flat (0.0f);
                    bend.count = 2;
                    bend[0].ms = 0.0;
                    bend[0].value = 0.0f;
                    bend[1].ms = 5000.0;
                    bend[1].value = -12.0f;
                    q.setEnvelope (Env::pitch, bend);
                    const auto bent = v.computeGeometry();
                    const auto stop = v.endNote (bent, true);
                    expect (stop.has_value());
                    if (stop.has_value())
                        expectWithinAbsoluteError (stop->note, 36.2f - 12.0f * (float) (bent.heardForSource (stop->position) / bent.rate / 5.0), 0.15f);
                }
                // Zoome, Transpose ne fait pas sauter la vue
                v.zoomNotesBy (3.0, 200.0f);
                const auto closeUp = v.computeGeometry();
                setQ (ids::transpose, 24.0f);
                expectWithinAbsoluteError (v.computeGeometry().pitchLow, closeUp.pitchLow, 1.0e-4f, "la vue zoomee reste en place");
                expectEquals (EnvelopeView::noteText (36.01f), juce::String ("C1"));
                expectEquals (EnvelopeView::noteText (35.88f), juce::String ("C1 -12 ct"));
            }

            // Le bouton
            expect (view.detectPitch(), "un sinus : sa hauteur");
            expectGreaterThan ((int) view.pitchTrack().size(), 20);
            const auto other = dir.getChildFile ("Detect_Other.wav");
            {
                juce::AudioBuffer<float> b (1, 12000);
                juce::Random random (5);
                for (int i = 0; i < 12000; ++i)
                    b.setSample (0, i, 0.5f * (random.nextFloat() - 0.5f));
                writeWav (other, b, 48000.0);
            }
            expect (p.loadSampleFile (other));
            expect (view.pitchTrack().empty(), "un autre son : a recalculer");
            expect (! view.detectPitch(), "du bruit : aucune hauteur");
            expect (p.getEnvelope (Env::pitch).count >= 1);
        }

        beginTest ("Settings : les courbes calees sur le temps ou qui suivent la hauteur, une couleur pour tous les samplers");
        {
            SamplerProcessor p;
            expect (p.loadLibrarySample (wav));
            using Handle = EnvelopeView::Handle;
            using Env = SamplerProcessor::Env;
            setParam (p, ids::mode, 0.0f);   // One-shot
            Envelope e = Envelope::flat (1.0f);
            e.insert (100.0, 0.0f);
            p.setEnvelope (Env::amp, e);
            p.setZeroSnap (false);
            // Duree du son a une hauteur donnee : le volume arrive a 0 au bout de 100 ms de courbe
            auto lengthOf = [&p] (int note)
            {
                Engine engine;
                engine.setSampleRate (48000.0);
                engine.noteOn (note, 1.0f, p.getSample(), p.currentSettings(), 120.0);
                juce::AudioBuffer<float> b (2, 16);
                int n = 0;
                while (engine.activeVoices() > 0 && n < 48000)
                {
                    b.clear();
                    engine.render (b, 0, 16);
                    n += 16;
                }
                return n / 48.0;
            };
            expect (! p.isFollowingPitch(), "par defaut : calees sur le temps");
            expectWithinAbsoluteError (lengthOf (60), 100.0, 1.0);
            setParam (p, ids::transpose, 12.0f);
            expectWithinAbsoluteError (lengthOf (60), 100.0, 1.0, "Transpose ne change pas le groove");
            p.setFollowingPitch (true);
            expectWithinAbsoluteError (lengthOf (60), 50.0, 1.0, "une octave plus haut : deux fois plus vite, comme le sample");
            expectWithinAbsoluteError (lengthOf (48), 100.0, 1.0, "la note jouee compte aussi");
            setParam (p, ids::transpose, 0.0f);

            // A l'ecran : ni la courbe ni la forme d'onde ne bougent, et les points se reglent toujours sous la souris
            EnvelopeView view (p);
            view.setSize (800, 300);
            const auto a = view.computeGeometry();
            const float x = view.handlePosition (a, Handle::point (1)).x, wave = a.xForSource (6000.0);
            for (float semis : { 12.0f, -7.0f })
            {
                setParam (p, ids::transpose, semis);
                const auto b = view.computeGeometry();
                expectWithinAbsoluteError (view.handlePosition (b, Handle::point (1)).x, x, 0.1f, "la courbe suit le sample");
                expectWithinAbsoluteError (b.xForSource (6000.0), wave, 0.1f);
                view.dragHandleTo (Handle::point (1), { x + 40.0f, 200.0f });
                expectWithinAbsoluteError (view.handlePosition (view.computeGeometry(), Handle::point (1)).x, x + 40.0f, 0.1f);
                view.dragHandleTo (Handle::point (1), { x, 200.0f });
                const auto release = EnvelopeView::handle (EnvelopeView::Kind::release);
                view.dragHandleTo (EnvelopeView::handle (EnvelopeView::Kind::end), { x + 80.0f, 200.0f });
                view.dragHandleTo (release, { x + 140.0f, 200.0f });
                const auto c = view.computeGeometry();
                expectWithinAbsoluteError (c.xForHeard (c.end), x + 80.0f, 1.0f);
                expectWithinAbsoluteError (view.handlePosition (c, release).x, x + 140.0f, 1.0f);
            }
            juce::MemoryBlock state;
            p.getStateInformation (state);
            SamplerProcessor copy;
            copy.setStateInformation (state.getData(), (int) state.getSize());
            expect (copy.isFollowingPitch(), "garde dans le projet");

            // La couleur : une preference, dans son propre fichier
            const auto preferences = dir.getChildFile ("prefs/sampler.xml");
            preferences.getParentDirectory().createDirectory();
            expect (samplerColour() == defaultSamplerColour());
            saveSamplerColour (preferences, juce::Colours::orange);
            expect (p.getColour() == juce::Colours::orange && copy.getColour() == juce::Colours::orange, "tous les samplers");
            saveSamplerColour (dir.getChildFile ("prefs/other.xml"), defaultSamplerColour());
            expect (p.getColour() == defaultSamplerColour());
            loadSamplerColour (preferences);
            expect (p.getColour() == juce::Colours::orange, "relue");
            saveSamplerColour (preferences, defaultSamplerColour());
            loadSamplerColour (preferences);
            expect (p.getColour() == defaultSamplerColour());
        }

        beginTest ("Mix et Time sur la courbe");
        {
            SamplerProcessor p;
            expect (p.loadLibrarySample (wav));
            EnvelopeView view (p);
            view.setSize (800, 300);
            using Handle = EnvelopeView::Handle;
            using Env = SamplerProcessor::Env;
            auto set = [&p] (const char* id, float v)
            {
                auto* param = p.apvts.getParameter (id);
                param->setValueNotifyingHost (param->convertTo0to1 (v));
            };
            auto g = view.computeGeometry();
            expectEquals (view.addPoint ({ g.xForHeard (0.05 * g.rate), g.yFor (0.4f) }), 1);
            const double ms = p.getEnvelope (Env::amp)[1].ms;

            set (ids::ampTime, 2.0f);
            g = view.computeGeometry();
            expectWithinAbsoluteError ((double) view.handlePosition (g, Handle::point (1)).x, (double) g.xForHeard (2.0 * ms * 0.001 * g.rate), 0.5,
                                       "Time x2 : le point s'affiche deux fois plus tard");
            expectWithinAbsoluteError (view.envelopeAt (g, 2.0 * ms * 0.001 * g.rate), 0.4f, 0.02f, "la courbe passe par lui");
            view.dragHandleTo (Handle::point (1), { g.xForHeard (0.12 * g.rate), g.yFor (0.4f) });
            expectWithinAbsoluteError (p.getEnvelope (Env::amp)[1].ms, 60.0, 1.0, "tire a 120 ms entendues : 60 ms dans l'enveloppe");

            set (ids::ampMix, 0.0f);
            g = view.computeGeometry();
            const double at = g.heardForMs (p.getEnvelope (Env::amp)[1].ms);
            expectWithinAbsoluteError (view.envelopeAt (g, at), 1.0f, 1.0e-4f, "Mix 0 % : on entend le volume plein");
            expectWithinAbsoluteError (view.envelopeAt (g, at, true), 0.4f, 0.02f, "la ligne dessinee passe toujours par le point");
            expect (view.handleAt (view.handlePosition (g, Handle::point (1))) == Handle::point (1));

            view.setPitchView (true);
            g = view.computeGeometry();
            expectWithinAbsoluteError (g.timeScale, 1.0, 1.0e-4, "la hauteur a son propre Time");
            set (ids::pitchTimeScale, 0.5f);
            g = view.computeGeometry();
            expectWithinAbsoluteError (g.timeScale, 0.5, 1.0e-3);
        }

        beginTest ("Forme d'onde sous la courbe : A, B ou sidechain");
        {
            SamplerProcessor p;
            expect (p.loadLibrarySample (wav));
            using Wave = SamplerProcessor::WaveSource;
            EnvelopeView view (p);
            view.setSize (800, 300);
            expect (view.shownWave() == Wave::own, "par defaut : le son edite");
            p.setWaveSource (Wave::otherLayer);
            expect (view.shownWave() == Wave::own, "B sans son : A seul");
            p.setWaveSource (Wave::sidechain);
            expect (view.shownWave() == Wave::sidechain);
            expect (! view.createComponentSnapshot (view.getLocalBounds()).isNull(), "dessin sans sidechain branche");

            // Sidechain : coupe par defaut ; branche, il est enregistre a partir de la note
            expect (! p.isSidechainConnected());
            expect (p.getBusCount (true) == 1 && ! p.getBus (true, 0)->isEnabled());
            expect (p.enableAllBuses());
            p.prepareToPlay (48000.0, 512);
            SamplerProcessor::SidechainTake take;
            expect (! p.followSidechain (take), "pas encore de note");
            juce::AudioBuffer<float> buffer (2, 512);
            juce::MidiBuffer midi;
            auto block = [&] (float level, int noteAt)
            {
                for (int c = 0; c < 2; ++c)
                    buffer.clear (c, 0, 512);
                for (int i = 0; i < 512; ++i)
                    for (int c = 0; c < 2; ++c)
                        buffer.setSample (c, i, (i % 2 == 0 ? level : -level));
                midi.clear();
                if (noteAt >= 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), noteAt);
                p.processBlock (buffer, midi);
            };
            block (0.5f, -1);
            expect (p.isSidechainConnected());
            expect (! p.followSidechain (take), "le sidechain n'est enregistre qu'a partir d'une note");
            block (0.5f, 128);
            expect (p.followSidechain (take));
            expectEquals ((int) take.samples.size() - take.preRoll, 512 - 128, "depuis la note, echantillon par echantillon");
            expectWithinAbsoluteError (take.rate, 48000.0, 1.0e-9);
            expectWithinAbsoluteError (take.samples[(size_t) take.preRoll], 0.5f, 1.0e-6f);
            expectWithinAbsoluteError (take.samples[(size_t) take.preRoll + 1], -0.5f, 1.0e-6f);
            block (0.25f, -1);
            expect (p.followSidechain (take));
            expectEquals ((int) take.samples.size() - take.preRoll, 1024 - 128, "la suite s'ajoute");
            expectWithinAbsoluteError (take.samples[(size_t) take.preRoll], 0.5f, 1.0e-6f);
            expectWithinAbsoluteError (take.samples.back(), -0.25f, 1.0e-6f);
            block (0.1f, 0);
            expect (p.followSidechain (take));
            expectEquals ((int) take.samples.size() - take.preRoll, 512, "une nouvelle note repart de zero");
            expectWithinAbsoluteError (take.samples[(size_t) take.preRoll], 0.1f, 1.0e-6f);
            {
                // Le meme son par le sidechain et en B (sans enveloppe) : la meme courbe, au pixel pres, a tous les zooms
                SamplerProcessor q;
                expect (q.loadLibrarySample (wav));
                q.setZeroSnap (false);
                expect (q.enableAllBuses());
                q.setRateAndBufferSizeDetails (48000.0, 512);
                q.prepareToPlay (48000.0, 512);
                q.setWaveSource (Wave::sidechain);
                EnvelopeView shown (q);
                shown.setSize (800, 300);
                auto tone = [] (int i) { return 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 100.0 * i / 48000.0); };
                for (int start = 0; start < 24000; start += 512)
                {
                    juce::AudioBuffer<float> in (2, 512);
                    for (int i = 0; i < 512; ++i)
                        for (int c = 0; c < 2; ++c)
                            in.setSample (c, i, tone (start + i));
                    juce::MidiBuffer notes;
                    if (start == 0)
                        notes.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
                    q.processBlock (in, notes);
                }
                for (double zoom : { 1.0, 8.0, 6.0 })   // vue d'ensemble, puis x8, puis x48 (la courbe, echantillon par echantillon)
                {
                    if (zoom > 1.0)
                        shown.zoomBy (zoom, 60.0f);
                    const auto geo = shown.computeGeometry();
                    const auto with = shown.createComponentSnapshot (shown.getLocalBounds());
                    q.setWaveSource (Wave::own);
                    const auto without = shown.createComponentSnapshot (shown.getLocalBounds());
                    q.setWaveSource (Wave::sidechain);
                    int checked = 0, good = 0;
                    for (int x = (int) juce::jmax (geo.area.getX(), geo.xForHeard (0.0)) + 12; x < (int) geo.area.getRight() - 12; x += 5)
                    {
                        const double at = geo.heardAt ((float) x + 0.5f);
                        if (at > 0.45 * 48000.0)
                            break;
                        // Ce que le sidechain ajoute dans cette colonne : du zero a la valeur du son, a un pixel ou deux pres
                        const double slope = 0.5 * (geo.heardAt ((float) x + 1.0f) - geo.heardAt ((float) x));
                        float lo = 1.0f, hi = -1.0f;
                        for (double t = at - 2.0 * slope; t <= at + 2.0 * slope + 1.0; t += juce::jmax (0.25, slope * 0.1))
                        {
                            const float v = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 100.0 * t / 48000.0);   // vrai niveau
                            lo = juce::jmin (lo, v);
                            hi = juce::jmax (hi, v);
                        }
                        const float half = geo.area.getHeight() * 0.5f * 0.92f, middle = geo.area.getCentreY();
                        const float top = middle - juce::jmax (0.0f, hi) * half - 2.5f, bottom = middle - juce::jmin (0.0f, lo) * half + 2.5f;
                        bool inside = true, any = false;
                        for (int y = (int) geo.area.getY() + 1; y < (int) geo.area.getBottom() - 1; ++y)
                            if (with.getPixelAt (x, y) != without.getPixelAt (x, y))
                            {
                                any = true;
                                inside = inside && (float) y >= top - 1.0f && (float) y <= bottom + 1.0f;
                            }
                        ++checked;
                        good += any && inside ? 1 : 0;
                    }
                    expectGreaterThan (checked, 40);
                    expectEquals (good, checked, "le sidechain suit exactement le son qui entre");
                }
            }
            expect (! view.createComponentSnapshot (view.getLocalBounds()).isNull(), "dessin du sidechain");
            {
                // L'hote joue, plus aucune note : le sidechain est repris a chaque mesure, la ou tombait la note, et un
                // changement (volume, son) sur l'autre piste se voit
                SamplerProcessor q;
                FakeHead head;
                q.setPlayHead (&head);
                expect (q.loadLibrarySample (wav));
                expect (q.enableAllBuses());
                q.setRateAndBufferSizeDetails (48000.0, 512);
                q.prepareToPlay (48000.0, 512);
                q.setWaveSource (Wave::sidechain);
                EnvelopeView shown (q);
                shown.setSize (800, 300);
                juce::int64 clock = 0;
                auto play = [&] (double beats, float level, juce::int64 noteAt = -1)
                {
                    const auto until = (juce::int64) (beats * 24000.0);
                    for (; clock < until; clock += 512)
                    {
                        juce::AudioBuffer<float> in (2, 512);
                        for (int i = 0; i < 512; ++i)
                            for (int c = 0; c < 2; ++c)   // un coup au 2e temps de chaque mesure (24000 echantillons par temps)
                                in.setSample (c, i, (clock + i) % 96000 >= 24000 && (clock + i) % 96000 < 36000 ? level : 0.0f);
                        juce::MidiBuffer notes;
                        if (noteAt >= clock && noteAt < clock + 512)
                            notes.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), (int) (noteAt - clock));
                        head.ppq = (double) clock / 24000.0;
                        q.processBlock (in, notes);
                    }
                };
                SamplerProcessor::SidechainTake t;
                play (1.6, 0.5f);
                expect (q.followSidechain (t) && ! t.played, "sans aucune note : depuis le debut de la mesure");
                expectWithinAbsoluteError (t.samples[(size_t) t.preRoll + 24001], 0.5f, 1.0e-6f);
                play (7.0, 0.5f, 120000);                              // une note au 2e temps de la mesure 2
                expect (q.followSidechain (t) && t.played);
                expectWithinAbsoluteError (t.samples[(size_t) t.preRoll], 0.5f, 1.0e-6f);
                expectWithinAbsoluteError (t.samples[(size_t) t.preRoll - 1], 0.0f, 1.0e-6f);
                const int note = t.note;
                const auto loud = shown.createComponentSnapshot (shown.getLocalBounds());
                play (9.6, 0.2f);                                      // l'autre piste baisse ; la reprise est au temps 9
                expect (q.followSidechain (t) && ! t.played);
                expectEquals (t.note, note + 1, "une seule reprise par mesure");
                expectWithinAbsoluteError (t.samples[(size_t) t.preRoll], 0.2f, 1.0e-6f);
                expectWithinAbsoluteError (t.samples[(size_t) t.preRoll - 1], 0.0f, 1.0e-6f, "a l'echantillon pres");
                const auto soft = shown.createComponentSnapshot (shown.getLocalBounds());
                const auto geo = shown.computeGeometry();
                const int x = (int) geo.xForHeard (6000.0), y = (int) (geo.area.getCentreY() - geo.area.getHeight() * 0.5f * 0.92f * 0.35f);
                expect (loud.getPixelAt (x, y) != soft.getPixelAt (x, y), "moins fort : dessine moins haut");
                play (25.6, 0.3f);
                expect (q.followSidechain (t));
                expectEquals (t.note, note + 5);
                expectWithinAbsoluteError (t.samples[(size_t) t.preRoll], 0.3f, 1.0e-6f);
                head.playing = false;
                play (32.0, 0.3f);
                expect (q.followSidechain (t));
                expectEquals (t.note, note + 5, "hote arrete : plus de reprise");
                q.setPlayHead (nullptr);
            }
            p.releaseResources();

            // L'autre son : joue par le moteur (tel qu'on l'entend), a la place de la forme d'onde de A
            p.setEditLayer (1);
            expect (p.loadLibrarySample (wav));
            p.setEditLayer (0);
            p.setWaveSource (Wave::otherLayer);
            expect (view.shownWave() == Wave::otherLayer);
            const auto g = view.computeGeometry();
            const auto& b = view.renderedLayer (1, g);
            expectGreaterThan ((int) b.size(), 0);
            float loud = 0.0f;
            for (float v : b)
                loud = juce::jmax (loud, std::abs (v));
            expectGreaterThan (loud, 0.01f, "B s'entend");
            const auto before = b.size();
            auto* volume = p.apvts.getParameter ("b_volume");
            volume->setValueNotifyingHost (volume->convertTo0to1 (-12.0f));
            float quieter = 0.0f;
            for (float v : view.renderedLayer (1, g))
                quieter = juce::jmax (quieter, std::abs (v));
            expectWithinAbsoluteError (quieter / loud, juce::Decibels::decibelsToGain (-12.0f - Settings::defaultVolumeDb), 0.02f,
                                       "rejoue quand un reglage de B change");
            expect (view.renderedLayer (1, g).size() == before);
            expect (! view.createComponentSnapshot (view.getLocalBounds()).isNull(), "dessin de B");
            p.setEditLayer (1);
            expect (view.shownWave() == Wave::otherLayer, "en editant B : l'autre son, c'est A");
        }

        beginTest ("Offset : decaler un son plus tard ou plus tot (latence), Align");
        {
            using Wave = SamplerProcessor::WaveSource;
            auto set = [] (SamplerProcessor& proc, const juce::String& id, float v)
            {
                auto* param = proc.apvts.getParameter (id);
                param->setValueNotifyingHost (param->convertTo0to1 (v));
            };
            // Une note au debut du premier bloc ; le premier echantillon qui s'entend, pour chaque canal de sortie
            auto onset = [] (SamplerProcessor& proc)
            {
                proc.setRateAndBufferSizeDetails (48000.0, 512);
                proc.prepareToPlay (48000.0, 512);   // coupe la note precedente (un court fondu)
                juce::AudioBuffer<float> out (2, 8192), block (2, 512);
                out.clear();
                for (int k = 0; k < 8; ++k)
                {
                    juce::MidiBuffer none;
                    proc.processBlock (block, none);
                }
                for (int pos = 0; pos < 8192; pos += 512)
                {
                    juce::MidiBuffer midi;
                    if (pos == 0)
                        midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 0);
                    block.clear();
                    proc.processBlock (block, midi);
                    out.copyFrom (0, pos, block, 0, 0, 512);
                }
                for (int i = 0; i < 8192; ++i)
                    if (std::abs (out.getSample (0, i)) > 1.0e-4f)
                        return i;
                return -1;
            };

            SamplerProcessor p;
            expect (p.loadSampleFile (wav));
            const int base = onset (p);
            expectGreaterThan (base + 1, 0, "le son s'entend");
            expectEquals (p.getLatencySamples(), 0, "pas de latence par defaut");

            set (p, ids::offset, 10.0f);
            expectEquals (onset (p) - base, 480, "+10 ms : 480 echantillons plus tard");
            expectEquals (p.getLatencySamples(), 0, "plus tard : toujours pas de latence");

            set (p, ids::offset, -10.0f);
            p.updateLatency();
            expectEquals (p.getLatencySamples(), 480, "plus tot : une latence de 10 ms pour l'hote");
            expectEquals (onset (p) - base, 0, "joue des la note, l'hote le recale 10 ms plus tot");

            // Deux sons : B en avance de 10 ms, A a l'heure -> A est retarde de la latence
            p.setEditLayer (1);
            expect (p.loadSampleFile (wav));
            p.setEditLayer (0);
            set (p, ids::offset, 0.0f);
            set (p, "b_offset", -10.0f);
            set (p, ids::layer, 1.0f);
            p.updateLatency();
            expectEquals (p.getLatencySamples(), 480);
            expectEquals (onset (p) - base, 0, "B joue des la note");
            set (p, "b_volume", -60.0f);   // B muet : on entend A seul
            expectEquals (onset (p) - base, 480, "A, a l'heure, sort apres la latence");
            set (p, ids::layer, 0.0f);
            p.updateLatency();
            expectEquals (p.getLatencySamples(), 0, "B coupe : son avance ne compte plus");
            set (p, "b_volume", -6.0f);
            set (p, ids::layer, 1.0f);

            // Align avec B : B (le meme son) 5 ms plus tard -> A se cale 5 ms plus tard aussi
            EnvelopeView view (p);
            view.setSize (800, 300);
            expect (view.alignPhase(), "rien d'affiche en plus : la rotation la plus symetrique");
            expectWithinAbsoluteError (p.offsetMs (0), 0.0f, 1.0e-4f, "sans decaler le son");
            set (p, ids::phase, 0.0f);
            p.updateParts();
            set (p, "b_offset", 5.0f);
            p.setWaveSource (Wave::otherLayer);
            // (deux sinus tenus a 382 et 535 Hz : un battement de 6,5 ms ; les valeurs exactes : le test Phase, un kick)
            auto inStep = [&]
            {
                const auto g = view.computeGeometry();
                const auto a = view.renderedLayer (0, g, 0.3 * g.rate);
                const auto b = view.renderedLayer (1, g, 0.3 * g.rate);
                const int sa = juce::roundToInt (p.offsetMs (0) * 0.001 * g.rate), sb = juce::roundToInt (p.offsetMs (1) * 0.001 * g.rate);
                double ab = 0.0, aa = 1.0e-12, bb = 1.0e-12;
                for (int t = 0; t < (int) (0.15 * g.rate); ++t)
                {
                    const double x = t - sa >= 0 && t - sa < (int) a.size() ? a[(size_t) (t - sa)] : 0.0;
                    const double y = t - sb >= 0 && t - sb < (int) b.size() ? b[(size_t) (t - sb)] : 0.0;
                    ab += x * y;
                    aa += x * x;
                    bb += y * y;
                }
                return ab / std::sqrt (aa * bb);
            };
            expect (view.alignPhase());
            expect (view.getAlignMessage().contains ("offset and phase"), view.getAlignMessage());
            expectWithinAbsoluteError (p.offsetMs (0), 5.0f, 0.05f, "cale sur B");
            expectWithinAbsoluteError (p.phaseDegrees (0), 0.0f, 3.0f, "le meme son : pas de rotation");
            set (p, "b_offset", -7.5f);
            expect (view.alignPhase());
            // Deux battements plus tot : la rotation suffit presque, l'Offset reste ou il est
            expect (view.getAlignMessage().contains ("phase only"), view.getAlignMessage());
            expectWithinAbsoluteError (p.offsetMs (0), 5.0f, 0.05f, "Offset ne bouge pas");
            expectGreaterThan (inStep(), 0.85, "en phase");
            expect (! view.createComponentSnapshot (view.getLocalBounds()).isNull());

            // Align avec le sidechain (comme Neutron : il ecoute) : une boucle de 6 notes ou le son de A arrive 3 ms
            // apres chaque note, avec un charley (bruit) different a chaque fois ; puis 4 ms AVANT la note
            set (p, ids::layer, 0.0f);
            set (p, ids::offset, 0.0f);
            set (p, ids::phase, 0.0f);
            {
                // A : un kick (attaque nette, hauteur qui descend)
                juce::AudioBuffer<float> kick (1, 24000);
                double acc = 0.0;
                for (int i = 0; i < kick.getNumSamples(); ++i)
                {
                    const double t = i / 48000.0;
                    acc += juce::MathConstants<double>::twoPi * (50.0 + 130.0 * std::exp (-t / 0.03)) / 48000.0;
                    const double click = i < 48 ? 0.5 * std::exp (-i / 8.0) * ((i % 2) == 0 ? 1.0 : -1.0) : 0.0;
                    kick.setSample (0, i, (float) (0.8 * std::exp (-t / 0.12) * std::sin (acc) + click));
                }
                const auto kickSc = dir.getChildFile ("Kick_Sc.wav");
                writeWav (kickSc, kick, 48000.0);
                expect (p.loadSampleFile (kickSc));
            }
            const auto g = view.computeGeometry();
            const auto own = view.renderedLayer (0, g, 0.6 * g.rate);
            expect (p.enableAllBuses());
            p.prepareToPlay (g.rate, 512);
            p.setWaveSource (Wave::sidechain);
            expect (! view.alignPhase(), "pas encore de sidechain");
            {
                juce::AudioBuffer<float> silence (2, 512);
                juce::MidiBuffer none;
                p.processBlock (silence, none);   // l'hote envoie le sidechain
            }
            auto listen = [&] (int delay, juce::uint32 seed)
            {
                const int spacing = (int) (0.25 * g.rate), notes = 6;
                juce::AudioBuffer<float> block (2, 512);
                juce::Random noise ((juce::int64) seed);
                std::vector<float> hats ((size_t) (spacing * (notes + 1) + 512));
                for (auto& v : hats)
                    v = 0.05f * (noise.nextFloat() * 2.0f - 1.0f);
                for (int pos = 0; pos < spacing * (notes + 1); pos += 512)
                {
                    block.clear();
                    juce::MidiBuffer midi;
                    for (int i = 0; i < 512; ++i)
                    {
                        const int t = pos + i;
                        float v = hats[(size_t) t];
                        for (int note = 1; note <= notes; ++note)   // les queues des notes se chevauchent
                            if (const int k = t - note * spacing - delay; k >= 0 && k < (int) own.size())
                                v += own[(size_t) k];
                        for (int c = 0; c < 2; ++c)
                            block.setSample (c, i, v);
                        if (t % spacing == 0 && t / spacing >= 1 && t / spacing <= notes)
                            midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), i);
                    }
                    p.processBlock (block, midi);
                    view.listenTick();
                }
            };
            expect (view.alignPhase(), "ecoute");
            expect (view.isListening());
            listen (juce::roundToInt (0.003 * g.rate), 1);
            expect (view.isListening(), "4 secondes d'ecoute");
            expect (view.finishListening());
            expect (view.getAlignMessage().contains ("6 notes") && view.getAlignMessage().contains ("offset and phase"), view.getAlignMessage());
            expectWithinAbsoluteError (p.offsetMs (0), 3.0f, 1000.0f / (float) g.rate + 0.01f, "cale sur le sidechain");
            expectWithinAbsoluteError (p.phaseDegrees (0), 0.0f, 3.0f);
            const float first = p.offsetMs (0);
            expect (view.alignPhase());
            listen (juce::roundToInt (0.003 * g.rate), 2);
            expect (view.finishListening());
            expectWithinAbsoluteError (p.offsetMs (0), first, 0.03f, "ecouter encore : le meme reglage");
            expect (view.alignPhase());
            listen (-juce::roundToInt (0.004 * g.rate), 3);
            expect (view.finishListening());
            expectWithinAbsoluteError (p.offsetMs (0), -4.0f, 1000.0f / (float) g.rate + 0.01f, "le sidechain arrive avant la note");
            // Cliquer pendant l'ecoute l'arrete ; rien entendu : rien ne change
            expect (view.alignPhase());
            expect (view.isListening());
            expect (! view.alignPhase(), "un clic pendant l'ecoute l'arrete");
            expect (! view.isListening());
            expect (view.alignPhase());
            expect (! view.finishListening(), "aucune note entendue");
            expectWithinAbsoluteError (p.offsetMs (0), -4.0f, 1000.0f / (float) g.rate + 0.01f);

            // Bypass : Offset et Phase coupes (gardes), on entend le son sans eux
            set (p, ids::phase, 90.0f);
            p.updateParts();
            p.updateLatency();
            expectEquals (p.getLatencySamples(), juce::roundToInt (0.004 * g.rate));
            expect (p.getPlayedSample() != p.getSample());
            set (p, ids::alignBypass, 1.0f);
            p.updateParts();
            p.updateLatency();
            expectEquals (p.getLatencySamples(), 0, "coupe : plus de latence");
            expect (p.getPlayedSample() == p.getSample(), "coupe : le son sans rotation");
            expectWithinAbsoluteError (p.offsetMs (0), -4.0f, 0.03f, "le reglage est garde");
            expectEquals (p.heardOffsetMs (0), 0.0f);
            set (p, ids::alignBypass, 0.0f);
            p.updateParts();
            expect (p.getPlayedSample() != p.getSample(), "rallume");
            set (p, ids::alignBypass, 1.0f);
            p.setWaveSource (Wave::own);
            expect (view.alignPhase());
            expect (! p.isAlignBypassed (0), "Align rallume Offset + Phase");
            p.releaseResources();
        }

        beginTest ("Phase : rotation du son, visible sur la forme d'onde, et Align");
        {
            // Hilbert et rotation sur un sinus : +90 degres -> un cosinus ; 180 : a l'envers
            SampleData sine;
            sine.sampleRate = 48000.0;
            sine.buffer.setSize (1, 48000);
            const double w = juce::MathConstants<double>::twoPi * 440.0 / 48000.0;
            for (int i = 0; i < 48000; ++i)
                sine.buffer.setSample (0, i, (float) std::sin (w * i));
            const auto h = hilbert (sine);
            const auto quarter = rotatePhase (sine, *h, 90.0f);
            const auto upside = rotatePhase (sine, *h, 180.0f);
            float worstH = 0.0f, worst90 = 0.0f, worst180 = 0.0f;
            for (int i = 4000; i < 44000; ++i)
            {
                worstH = juce::jmax (worstH, std::abs (h->buffer.getSample (0, i) + (float) std::cos (w * i)));
                worst90 = juce::jmax (worst90, std::abs (quarter->buffer.getSample (0, i) - (float) std::cos (w * i)));
                worst180 = juce::jmax (worst180, std::abs (upside->buffer.getSample (0, i) + sine.buffer.getSample (0, i)));
            }
            expectLessThan (worstH, 0.02f, "H(sin) = -cos");
            expectLessThan (worst90, 0.02f, "sinus tourne de 90 : cosinus");
            expectLessThan (worst180, 0.001f, "180 : polarite inversee");
            expectWithinAbsoluteError (quarter->buffer.getSample (0, 0), 0.0f, 1.0e-6f, "l'attaque part du son d'origine : pas de clic");
            expectWithinAbsoluteError (wrapDegrees (190.0f), -170.0f, 1.0e-4f);
            expectWithinAbsoluteError (wrapDegrees (-200.0f), 160.0f, 1.0e-4f);

            auto set = [] (SamplerProcessor& proc, const juce::String& id, float v)
            {
                auto* param = proc.apvts.getParameter (id);
                param->setValueNotifyingHost (param->convertTo0to1 (v));
            };
            auto energy = [] (const SampleData& d)
            {
                double e = 0.0;
                for (int c = 0; c < d.buffer.getNumChannels(); ++c)
                    for (int i = 0; i < d.buffer.getNumSamples(); ++i)
                        e += (double) d.buffer.getSample (c, i) * d.buffer.getSample (c, i);
                return e;
            };
            SamplerProcessor p;
            expect (p.loadSampleFile (wav));
            p.updateParts();
            expect (p.getPlayedSample() == p.getSample(), "Phase 0 : le son d'origine, exactement");
            expectEquals (p.apvts.getParameter (ids::phase)->getCurrentValueAsText(), juce::String::fromUTF8 ("0\xc2\xb0"));
            set (p, ids::phase, 90.0f);
            expectEquals (p.apvts.getParameter (ids::phase)->getCurrentValueAsText(), juce::String::fromUTF8 ("90\xc2\xb0"));
            {
                auto* phaseParam = p.apvts.getParameter (ids::phase);
                expectEquals (phaseParam->getText (phaseParam->convertTo0to1 (2.7e-6f), 0), juce::String::fromUTF8 ("0\xc2\xb0"), "un zero a l'arrondi pres");
                expectEquals (phaseParam->getText (phaseParam->convertTo0to1 (-0.01f), 0), juce::String::fromUTF8 ("0\xc2\xb0"));
                expectEquals (phaseParam->getText (phaseParam->convertTo0to1 (37.4f), 0), juce::String::fromUTF8 ("37.4\xc2\xb0"));
            }
            expect (p.updateParts(), "le son joue change");
            const auto turned = p.getPlayedSample();
            expect (turned != p.getSample(), "la forme d'onde affichee est celle du son tourne");
            expectEquals (turned->buffer.getNumSamples(), p.getSample()->buffer.getNumSamples());
            double diff = 0.0;
            for (int i = 0; i < turned->buffer.getNumSamples(); ++i)
                diff = juce::jmax (diff, (double) std::abs (turned->buffer.getSample (0, i) - p.getSample()->buffer.getSample (0, i)));
            expectGreaterThan (diff, 0.05, "la forme d'onde change");
            expectWithinAbsoluteError (energy (*turned) / energy (*p.getSample()), 1.0, 0.1, "le meme spectre : la meme energie");
            expect (! p.updateParts(), "rien a refaire");
            set (p, ids::phase, 0.0f);
            p.updateParts();
            expect (p.getPlayedSample() == p.getSample(), "retour a 0 : le son d'origine");

            // Ressemblance de A et B tels qu'on les entend (Offset compris), sur le debut du son
            using Wave = SamplerProcessor::WaveSource;
            auto match = [] (SamplerProcessor& proc, EnvelopeView& v)
            {
                const auto g = v.computeGeometry();
                const int length = (int) (0.15 * g.rate);
                const auto a = v.renderedLayer (0, g, 0.3 * g.rate);
                const auto b = v.renderedLayer (1, g, 0.3 * g.rate);
                const int sa = juce::roundToInt (proc.offsetMs (0) * 0.001 * g.rate);
                const int sb = juce::roundToInt (proc.offsetMs (1) * 0.001 * g.rate);
                double ab = 0.0, aa = 1.0e-12, bb = 1.0e-12;
                for (int t = 0; t < length; ++t)
                {
                    const int ka = t - sa, kb = t - sb;
                    const double x = ka >= 0 && ka < (int) a.size() ? a[(size_t) ka] : 0.0;
                    const double y = kb >= 0 && kb < (int) b.size() ? b[(size_t) kb] : 0.0;
                    ab += x * y;
                    aa += x * x;
                    bb += y * y;
                }
                return ab / std::sqrt (aa * bb);
            };

            // Un son tenu (deux sinus) : B a l'envers et 4 ms plus tard -> A tourne (et se decale) pour lui ressembler
            p.setEditLayer (1);
            expect (p.loadSampleFile (wav));
            p.setEditLayer (0);
            set (p, ids::layer, 1.0f);
            set (p, "b_phase", 180.0f);
            set (p, "b_offset", 4.0f);
            p.updateParts();
            p.setWaveSource (Wave::otherLayer);
            EnvelopeView view (p);
            view.setSize (800, 300);
            // (deux sinus tenus : plusieurs couples decalage + rotation se valent, Align prend le plus simple)
            const double before = match (p, view);
            expect (view.alignPhase());
            expectGreaterThan (match (p, view), 0.99, "apres Align : en phase");
            expectGreaterThan (match (p, view), before + 0.2);

            // Un kick (attaque nette, hauteur qui descend) : la rotation et le decalage exacts de B
            juce::AudioBuffer<float> kick (1, 24000);
            double phaseAcc = 0.0;
            for (int i = 0; i < kick.getNumSamples(); ++i)
            {
                const double t = i / 48000.0;
                phaseAcc += juce::MathConstants<double>::twoPi * (50.0 + 130.0 * std::exp (-t / 0.03)) / 48000.0;
                const double click = i < 48 ? 0.5 * std::exp (-i / 8.0) * ((i % 2) == 0 ? 1.0 : -1.0) : 0.0;
                kick.setSample (0, i, (float) (0.8 * std::exp (-t / 0.12) * std::sin (phaseAcc) + click));
            }
            const auto kickFile = dir.getChildFile ("Kick_Phase.wav");
            writeWav (kickFile, kick, 48000.0);
            // Seul (rien d'affiche a cote) : Align tourne la phase pour baisser les cretes
            {
                expect (p.loadSampleFile (kickFile));
                set (p, ids::phase, 0.0f);
                set (p, ids::offset, 0.0f);
                p.updateParts();
                p.setWaveSource (Wave::own);
                auto peakOf = [&]
                {
                    const auto g = view.computeGeometry();
                    const auto& w = view.renderedLayer (0, g, 0.5 * g.rate);
                    float peak = 0.0f;
                    for (size_t i = 0; i < juce::jmin (w.size(), (size_t) (0.5 * g.rate)); ++i)
                        peak = juce::jmax (peak, std::abs (w[i]));
                    return peak;
                };
                const float before = peakOf();
                expect (view.alignPhase());
                expect (std::abs (p.phaseDegrees (0)) > 1.0f, "tourne");
                expectLessThan (peakOf(), before * 0.995f, "des cretes plus basses");
                expectWithinAbsoluteError (p.offsetMs (0), 0.0f, 1.0e-4f);
                p.setWaveSource (Wave::otherLayer);
            }
            for (const auto& [degrees, later] : { std::pair<float, float> { 70.0f, 0.0f }, { -120.0f, 3.0f }, { 160.0f, -7.5f } })
            {
                expect (p.loadSampleFile (kickFile));
                p.setEditLayer (1);
                expect (p.loadSampleFile (kickFile));
                p.setEditLayer (0);
                set (p, ids::phase, 0.0f);
                set (p, ids::offset, 0.0f);
                set (p, "b_phase", degrees);
                set (p, "b_offset", later);
                p.updateParts();
                expect (view.alignPhase());
                expect (p.getPlayedSample() != p.getSample(), "la forme d'onde de A est deja tournee");
                expectWithinAbsoluteError (p.phaseDegrees (0), degrees, 5.0f, "tourne comme B");
                expectWithinAbsoluteError (p.offsetMs (0), later, 0.05f, "decale comme B");
                expectGreaterThan (match (p, view), 0.99);
                const float o = p.offsetMs (0), d = p.phaseDegrees (0);
                expect (view.alignPhase());
                expect (view.alignPhase());
                expectEquals (p.offsetMs (0), o, "cliquer encore : le meme reglage");
                expectEquals (p.phaseDegrees (0), d);
            }
        }

        beginTest ("Align : l'Offset ne bouge que si le recalage est evident");
        {
            constexpr double rate = 48000.0, twoPi = juce::MathConstants<double>::twoPi;
            const int length = (int) (0.15 * rate), maxLag = (int) (0.05 * rate);
            using Signal = std::vector<float>;
            auto kick = [&] (double from, double to, double fall, double decay)
            {
                Signal x ((size_t) (4 * length));
                double acc = 0.0;
                for (size_t i = 0; i < x.size(); ++i)
                {
                    const double t = (double) i / rate;
                    acc += twoPi * (to + (from - to) * std::exp (-t / fall)) / rate;
                    x[i] = (float) (0.8 * std::exp (-t / decay) * std::sin (acc));
                }
                return x;
            };
            auto bass = [&] (double f, double phase)
            {
                Signal x ((size_t) (4 * length));
                for (size_t i = 0; i < x.size(); ++i)
                {
                    const double t = (double) i / rate;
                    double v = 0.0;
                    for (int k = 1; k <= 8; ++k)
                        v += (k == 1 ? 1.0 : 0.4 / k) * std::sin (k * (twoPi * f * t + phase));
                    x[i] = (float) (0.5 * v * std::exp (-t / 0.8) * juce::jmin (1.0, t / 0.002));
                }
                return x;
            };
            auto align = [&] (const Signal& own, const Signal& other, double laterMs, int keepLag)
            {
                SampleData piece;
                piece.sampleRate = rate;
                piece.buffer.setSize (1, 2 * length);
                for (int i = 0; i < 2 * length; ++i)
                    piece.buffer.setSample (0, i, own[(size_t) i]);
                const auto h = hilbert (piece);
                const Signal mine (own.begin(), own.begin() + length),
                             turned (h->buffer.getReadPointer (0), h->buffer.getReadPointer (0) + length);
                const int later = juce::roundToInt (laterMs * 0.001 * rate);
                Signal reference ((size_t) (length + 2 * maxLag), 0.0f);
                for (int t = -maxLag; t < length + maxLag; ++t)
                    if (t - later >= 0)
                        reference[(size_t) (t + maxLag)] = other[(size_t) (t - later)];
                return findAlignment (mine, turned, reference, maxLag, rate, keepLag);
            };
            const auto aKick = kick (180.0, 50.0, 0.03, 0.12), otherKick = kick (150.0, 60.0, 0.05, 0.1);
            // Rien d'evident : la rotation seule (Offset garde, meme s'il n'est pas a zero)
            for (int keep : { 0, 96 })
            {
                for (double f : { 43.65, 55.0, 65.4 })
                {
                    expectEquals (align (bass (f, 0.0), aKick, 0.0, keep).lag, keep, "basse contre kick");
                    expectEquals (align (bass (f, 0.0), aKick, 12.0, keep).lag, keep);
                    const auto turnedBass = align (bass (f, 0.0), bass (f, 1.5), 0.0, keep);
                    expectEquals (turnedBass.lag, keep, "la meme note, une autre phase");
                    expectGreaterThan (turnedBass.match, 0.8, "la rotation suffit");
                }
                expectEquals (align (aKick, otherKick, 0.0, keep).lag, keep, "deux kicks deja ensemble");
            }
            expectEquals (align (aKick, aKick, 1.0, 0).lag, 0, "1 ms : la phase suffit");
            // Evident : la meme attaque, ailleurs
            for (double ms : { -20.0, -5.0, -3.0, 3.0, 5.0, 10.0, 20.0 })
                expectWithinAbsoluteError ((double) align (aKick, aKick, ms, 0).lag, ms * 48.0, 5.0, "un kick en retard ou en avance");
            const auto again = align (aKick, aKick, 10.0, 480);
            expectEquals (again.lag, 480, "deja cale : ne bouge plus");
            expectGreaterThan (again.match, 0.99);
        }

        beginTest ("Enveloppe reglee directement sur la courbe");
        {
            SamplerProcessor p;
            expect (p.loadLibrarySample (wav));
            p.setZeroSnap (false);
            {
                auto* oneShotMode = p.apvts.getParameter (ids::mode);   // Gate par defaut : d'abord le One-shot
                oneShotMode->setValueNotifyingHost (oneShotMode->convertTo0to1 (0.0f));
            }
            EnvelopeView view (p);
            view.setSize (800, 300);
            using Handle = EnvelopeView::Handle;
            using Env = SamplerProcessor::Env;
            const auto hStart = EnvelopeView::handle (EnvelopeView::Kind::start);
            const auto hEnd = EnvelopeView::handle (EnvelopeView::Kind::end);
            const auto hRelease = EnvelopeView::handle (EnvelopeView::Kind::release);
            auto value = [&p] (const char* id) { return p.apvts.getRawParameterValue (id)->load(); };
            auto msPerPixel = [&view]
            {
                const auto g = view.computeGeometry();
                return g.viewLength / g.rate * 1000.0 / g.area.getWidth();
            };

            auto g = view.computeGeometry();
            expect (view.handleAt (view.handlePosition (g, hEnd)) == hEnd);
            view.dragHandleTo (hEnd, { g.xForHeard (0.2 * g.rate), 150.0f });
            expectEquals (juce::roundToInt (value (ids::length)), freeLengthChoice);
            expectWithinAbsoluteError ((double) value (ids::lengthMs), 200.0, 2.0 * msPerPixel());

            g = view.computeGeometry();
            view.dragHandleTo (hEnd, { g.xForHeard (0.24 * g.rate), 150.0f }, true);
            expectEquals (juce::roundToInt (value (ids::length)), 3, "Maj : la valeur de note la plus proche (1/8 a 120 BPM)");

            // Volume : double-clic = un point, on le tire, on courbe son segment, boucle, formes toutes faites
            expect (p.getEnvelope (Env::amp).isFlatAt (1.0f), "par defaut : plat");
            g = view.computeGeometry();
            expectEquals (view.addPoint ({ g.xForHeard (0.05 * g.rate), g.yFor (0.4f) }), 1);
            auto amp = p.getEnvelope (Env::amp);
            expectWithinAbsoluteError (amp[1].ms, 50.0, 2.0 * msPerPixel());
            expectWithinAbsoluteError (amp[1].value, 0.4f, 0.01f);
            g = view.computeGeometry();
            expect (view.handleAt (view.handlePosition (g, Handle::point (1))) == Handle::point (1));
            view.dragHandleTo (Handle::point (1), { g.xForHeard (0.08 * g.rate), g.yFor (0.25f) });
            amp = p.getEnvelope (Env::amp);
            expectWithinAbsoluteError (amp[1].ms, 80.0, 2.0 * msPerPixel());
            expectWithinAbsoluteError (amp[1].value, 0.25f, 0.01f);
            g = view.computeGeometry();
            view.dragHandleTo (Handle::point (0), { g.xForHeard (0.03 * g.rate), g.yFor (0.0f) });
            amp = p.getEnvelope (Env::amp);
            expectWithinAbsoluteError (amp[0].ms, 30.0, 2.0 * msPerPixel(), "le premier point tire vers la droite : l'attaque");
            expectWithinAbsoluteError (amp[0].value, 0.0f, 0.01f);
            g = view.computeGeometry();
            view.dragHandleTo (Handle::point (0), { g.xForHeard (0.0) - 20.0f, g.yFor (0.0f) });
            expectEquals (p.getEnvelope (Env::amp)[0].ms, 0.0, "revenu au debut : plus d'attaque");
            g = view.computeGeometry();
            view.dragHandleTo (Handle::point (1), { g.xForHeard (0.11 * g.rate), g.yFor (0.5f) }, true);
            expectWithinAbsoluteError (p.getEnvelope (Env::amp)[1].ms, 125.0, 0.01, "Maj : sur la grille (double croche a 120 BPM)");
            g = view.computeGeometry();
            expectEquals (view.addPoint ({ g.xForHeard (0.2 * g.rate), g.yFor (0.1f) }), 2);
            g = view.computeGeometry();
            view.dragHandleTo (Handle::point (1), { g.xForHeard (0.3 * g.rate), g.yFor (0.5f) });
            amp = p.getEnvelope (Env::amp);
            expectWithinAbsoluteError (amp[1].ms, amp[2].ms, 1.0e-9, "un point ne passe pas son voisin");
            view.dragHandleTo (Handle::point (1), { g.xForHeard (0.1 * g.rate), g.yFor (0.5f) });
            expect (p.currentSettings().amp == p.getEnvelope (Env::amp), "le son suit la courbe");
            g = view.computeGeometry();
            expectLessThan (view.envelopeAt (g, 0.01 * g.rate), view.envelopeAt (g, 0.1 * g.rate), "la courbe monte");
            view.removePoint (2);
            expectEquals (p.getEnvelope (Env::amp).count, 2);
            view.removePoint (0);
            expectEquals (p.getEnvelope (Env::amp).count, 2, "le premier point reste");
            view.resetEnvelope();
            expect (p.getEnvelope (Env::amp).isFlatAt (1.0f), "Reset : plus d'enveloppe");

            // Types de points : un clic sur un point passe de Hard a Smooth (et retour), comme ShaperBox
            using PointType = Envelope::Type;
            auto click = [&view] (juce::Point<float> at, int clicks, bool dragged, juce::ModifierKeys mods = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier))
            {
                const auto now = juce::Time::getCurrentTime();
                auto event = [&] (juce::Point<float> pos)
                {
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                             &view, &view, now, at, now, clicks, dragged);
                };
                view.mouseDown (event (at));
                view.mouseUp (event (dragged ? at.translated (30.0f, 0.0f) : at));
            };
            g = view.computeGeometry();
            expectEquals (view.addPoint ({ g.xForHeard (0.06 * g.rate), g.yFor (0.3f) }), 1);
            expect (p.getEnvelope (Env::amp)[1].type == PointType::smooth, "un nouveau point est Smooth");
            view.togglePointType (1);
            expect (p.getEnvelope (Env::amp)[1].type == PointType::sharp);
            g = view.computeGeometry();
            expectEquals (view.addPoint ({ g.xForHeard (0.2 * g.rate), g.yFor (0.9f) }), 2);
            g = view.computeGeometry();
            const auto pointAt = view.handlePosition (g, Handle::point (1));
            click (pointAt, 1, false);
            expect (p.getEnvelope (Env::amp)[1].type == PointType::smooth, "clic : Smooth");
            click (pointAt, 1, false);
            expect (p.getEnvelope (Env::amp)[1].type == PointType::sharp, "clic : de nouveau Hard");
            click (pointAt, 1, true);
            expect (p.getEnvelope (Env::amp)[1].type == PointType::sharp, "tirer un point ne change pas son type");
            click (pointAt, 2, false);
            expect (p.getEnvelope (Env::amp)[1].type == PointType::sharp, "le 2e clic d'un double-clic ne change pas le type");
            click (pointAt, 1, false, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier));
            expect (p.getEnvelope (Env::amp)[1].type == PointType::smooth, "Alt + clic : type suivant");
            g = view.computeGeometry();
            expectGreaterThan (view.envelopeAt (g, g.heardForMs (p.getEnvelope (Env::amp)[1].ms)), 0.4f,
                               "Smooth (creux a 30 %) : la courbe s'etire vers le point sans l'atteindre");
            view.setPointTypeOf (1, PointType::step);
            click (pointAt, 1, false);
            expect (p.getEnvelope (Env::amp)[1].type == PointType::sharp, "clic sur un palier : Hard");
            view.removePoint (1);
            view.resetEnvelope();

            // Un clic sur la courbe : un point, exactement sur elle ; loin d'elle, rien
            g = view.computeGeometry();
            expectEquals (view.addPoint ({ g.xForHeard (0.15 * g.rate), g.yFor (0.2f) }), 1);
            view.setPointTypeOf (1, PointType::sharp);
            g = view.computeGeometry();
            {
                const auto lineY = [&] (double heard) { return g.yFor (view.envelopeAt (g, heard, true)); };
                const double at = 0.07 * g.rate;
                const juce::Point<float> close { g.xForHeard (at), lineY (at) + 6.0f };
                const auto spot = view.curveSpotAt (close);
                expect (spot.has_value(), "pres de la courbe : le petit point");
                if (spot.has_value())
                {
                    expectWithinAbsoluteError (spot->position.y, lineY (spot->heard), 0.6f, "il est sur la courbe");
                    expectLessThan (spot->position.getDistanceFrom (close), 6.1f, "au plus pres de la souris");
                    const auto before = view.envelopeAt (g, 0.1 * g.rate, true);
                    click (close, 1, false);   // Grid est eteint par defaut
                    auto now = p.getEnvelope (Env::amp);
                    expectEquals (now.count, 3, "un seul clic : un point");
                    expectWithinAbsoluteError (g.heardForMs (now[1].ms), spot->heard, 1.0);
                    expectWithinAbsoluteError (now[1].value, spot->value, 1.0e-4f);
                    expect (now[1].type == PointType::smooth, "le clic qui l'ajoute ne change pas son type");
                    view.setPointTypeOf (1, PointType::sharp);
                    g = view.computeGeometry();
                    expectWithinAbsoluteError (view.envelopeAt (g, 0.1 * g.rate, true), before, 0.01f, "la courbe ne bouge pas");
                    expect (! view.curveSpotAt (view.handlePosition (g, Handle::point (1))).has_value(), "sur un point : pas de petit point");
                    // Double-clic sur la courbe : le point ajoute au 1er clic reste
                    const auto twice = juce::Point<float> (g.xForHeard (0.11 * g.rate), lineY (0.11 * g.rate));
                    click (twice, 1, false);
                    click (twice, 2, false);
                    const auto t = juce::Time::getCurrentTime();
                    view.mouseDoubleClick (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), twice, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                             &view, &view, t, twice, t, 2, false));
                    expectEquals (p.getEnvelope (Env::amp).count, 4, "double-clic sur la courbe : un point, pas zero");
                }
                expect (! view.curveSpotAt (close.translated (0.0f, 60.0f)).has_value(), "loin de la courbe : rien");
                // Grid : colle a la ligne de la grille quand on passe tout pres
                view.resetEnvelope();
                g = view.computeGeometry();
                const double line = view.gridStep (g);
                const auto magnet = view.curveSpotAt ({ g.xForHeard (line) + 3.0f, g.yFor (1.0f) + 4.0f }, true);
                expect (magnet.has_value());
                if (magnet.has_value())
                {
                    expectWithinAbsoluteError (magnet->heard, line, 1.0e-6, "sur la grille");
                    expectEquals (magnet->value, 1.0f);
                }
            }
            view.resetEnvelope();

            // One-shot : le release part de la fin de la duree (pas de fondu)
            g = view.computeGeometry();
            expect (g.hasLength && view.isAvailable (g, hRelease));
            expectWithinAbsoluteError (g.releaseStart, g.end, 1.0e-9);
            view.dragHandleTo (hRelease, { g.xForHeard (g.end + 0.04 * g.rate), g.area.getBottom() });
            expectWithinAbsoluteError ((double) value (ids::release), 40.0, 2.0 * msPerPixel());
            g = view.computeGeometry();
            expectLessThan (view.envelopeAt (g, g.end + 0.02 * g.rate), view.envelopeAt (g, g.end - 1.0), "le son descend apres la fin");
            expectEquals (view.envelopeAt (g, g.end + 0.041 * g.rate), 0.0f, "puis s'arrete");

            g = view.computeGeometry();
            view.dragHandleTo (hStart, { g.xForSource (0.01 * g.rate), 100.0f });
            expectWithinAbsoluteError ((double) value (ids::start), 10.0, 2.0 * msPerPixel());

            // Aimant : le debut sur un passage a zero
            p.setZeroSnap (true);
            g = view.computeGeometry();
            view.dragHandleTo (hStart, { g.xForSource (0.0123 * g.rate), 100.0f });
            {
                const auto snd = p.getSample();
                const double at = value (ids::start) * 0.001 * snd->sampleRate;
                const double zero = nearestZeroCrossing (*snd, g.sourceAt (g.xForSource (0.0123 * g.rate)), 0.02 * snd->sampleRate);
                expectWithinAbsoluteError (at, zero, 1.0, "debut sur le passage a zero");
            }
            p.setZeroSnap (false);

            // Zoom : autour de la souris, puis defilement et vue d'ensemble
            g = view.computeGeometry();
            const float anchorX = g.area.getX() + g.area.getWidth() * 0.3f;
            const double anchor = g.sourceAt (anchorX);
            view.zoomBy (4.0, anchorX);
            auto zoomed = view.computeGeometry();
            expect (view.isZoomed());
            expectWithinAbsoluteError (zoomed.viewLength, g.viewLength / 4.0, 1.0);
            expectWithinAbsoluteError (zoomed.sourceAt (anchorX), anchor, 1.0, "le point sous la souris ne bouge pas");
            view.scrollBy (0.5);
            expectWithinAbsoluteError (view.computeGeometry().viewStart, zoomed.viewStart + zoomed.viewLength * 0.5, 1.0);
            view.zoomBy (1.0 / 8.0, anchorX);
            expect (! view.isZoomed(), "dezoomer au-dela : retour a la vue d'ensemble");
            view.zoomBy (1000.0, anchorX);
            expectGreaterOrEqual (view.computeGeometry().viewLength, 16.0, "zoom au plus pres : quelques echantillons");
            view.zoomToFit();
            expectEquals (view.computeGeometry().viewLength, view.computeGeometry().total);
            // Le pad : ecarter deux doigts zoome autour de la souris, les pincer revient en arriere
            {
                const auto t = juce::Time::getCurrentTime();
                const juce::Point<float> at { anchorX, g.area.getCentreY() };
                const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), at, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &view, &view, t, at, t, 0, false);
                const double whole = view.computeGeometry().viewLength, under = view.computeGeometry().sourceAt (anchorX);
                for (int i = 0; i < 10; ++i)
                    view.mouseMagnify (e, 1.1f);
                expectWithinAbsoluteError (view.computeGeometry().viewLength, whole / std::pow (1.1, 10.0), whole * 0.001, "ecarter : zoom");
                expectWithinAbsoluteError (view.computeGeometry().sourceAt (anchorX), under, 1.0, "autour de la souris");
                for (int i = 0; i < 12; ++i)
                    view.mouseMagnify (e, 1.0f / 1.1f);
                expect (! view.isZoomed(), "pincer : retour a tout le son");
            }

            // Vue Pitch : l'enveloppe de hauteur se regle sur la courbe
            view.setPitchView (true);
            g = view.computeGeometry();
            expect (view.shownKind() == Env::pitch && view.isAvailable (g, Handle::point (0)));
            expect (view.handleAt (view.handlePosition (g, Handle::point (0))) == Handle::point (0));
            view.dragHandleTo (Handle::point (0), { 200.0f, g.yForNote (g.basePitch + 7.3f) }, true);
            expectWithinAbsoluteError (p.getEnvelope (Env::pitch)[0].value, 7.3f, 0.01f, "Grid ne touche pas a la hauteur");
            expectEquals (p.getEnvelope (Env::pitch)[0].ms, 0.0, "hauteur : le premier point reste au debut de la note");
            view.dragHandleTo (Handle::point (0), { 200.0f, g.yForNote (g.basePitch + 7.3f) }, false, true);
            expectWithinAbsoluteError (p.getEnvelope (Env::pitch)[0].value, 7.0f, 1.0e-4f, "Cmd : un demi-ton entier");
            view.dragHandleTo (Handle::point (0), { 200.0f, g.yForNote (g.basePitch - 2.6f) }, false, true);
            expectWithinAbsoluteError (p.getEnvelope (Env::pitch)[0].value, -3.0f, 1.0e-4f);
            {
                // Pareil quand le son n'est pas accorde (Fine) : l'ecart reste entier
                setParam (p, ids::fine, 37.0f);
                const auto detuned = view.computeGeometry();
                view.dragHandleTo (Handle::point (0), { 200.0f, detuned.yForNote (detuned.basePitch + 5.2f) }, false, true);
                expectWithinAbsoluteError (p.getEnvelope (Env::pitch)[0].value, 5.0f, 1.0e-4f, "Cmd : entier meme avec Fine");
                setParam (p, ids::fine, 0.0f);
            }
            g = view.computeGeometry();
            view.dragHandleTo (Handle::point (0), { 200.0f, g.yForNote (g.basePitch + 7.3f) });
            expectWithinAbsoluteError (p.getEnvelope (Env::pitch)[0].value, 7.3f, 0.15f);
            g = view.computeGeometry();
            expectEquals (view.addPoint ({ g.xForHeard (0.06 * g.rate), g.yForNote (g.basePitch) }), 1);
            expectWithinAbsoluteError (p.getEnvelope (Env::pitch)[1].ms, 60.0, 3.0 * msPerPixel());
            expectWithinAbsoluteError (p.getEnvelope (Env::pitch)[1].value, 0.0f, 0.15f);
            expect (p.getEnvelope (Env::amp).isFlatAt (1.0f), "vue Pitch : le volume ne bouge pas");
            // Vue Pitch : un axe de temps fixe. Monter un point ne fait pas glisser les autres sur le cote
            g = view.computeGeometry();
            const float xOfPoint = view.handlePosition (g, Handle::point (1)).x;
            view.dragHandleTo (Handle::point (0), { 200.0f, g.yForNote (g.basePitch + 12.0f) }, true);
            g = view.computeGeometry();
            expectWithinAbsoluteError (view.handlePosition (g, Handle::point (1)).x, xOfPoint, 0.5f, "le point suivant ne bouge pas");
            expectWithinAbsoluteError (g.sourceForHeard (0.03 * g.rate) - g.start, 0.03 * g.rate * g.increment, 0.5);

            // Grid : le temps sur la grille, dans les deux vues ; Cmd : la hauteur sur une note
            g = view.computeGeometry();
            const double grid = view.gridStep (g);
            expectLessOrEqual (grid, 60.0 / 120.0 * g.rate, "au plus une noire");
            const int added = view.addPoint ({ g.xForHeard (2.3 * grid), g.yForNote (g.basePitch + 3.4f) }, true);
            expect (added > 0 && p.getEnvelope (Env::pitch)[added].type == Envelope::Type::smooth);
            expectGreaterThan (added, 0);
            const auto placed = p.getEnvelope (Env::pitch)[added];
            expectWithinAbsoluteError (g.heardForMs (placed.ms) / grid, 2.0, 1.0e-6, "sur la grille");
            expectWithinAbsoluteError (placed.value, 3.4f, 0.01f, "la hauteur, elle, reste libre");

            // Vue Amp : la forme d'onde comme on l'entend (le debut, plus aigu, est lu plus vite)
            view.setPitchView (false);
            g = view.computeGeometry();
            expectGreaterThan (g.sourceForHeard (0.03 * g.rate) - g.start, 0.03 * g.rate * g.increment * 1.1);
            for (double h : { 0.0, 100.0, 0.02 * g.rate, 0.06 * g.rate, 0.2 * g.rate })
                expectWithinAbsoluteError (g.heardForSource (g.sourceForHeard (h)), h, 0.5);
            view.setPitchView (true);
            view.resetEnvelope();
            expect (p.getEnvelope (Env::pitch).isFlatAt (0.0f));
            view.setPitchView (false);

            // Gate : relachement de la note d'exemple
            auto* mode = p.apvts.getParameter (ids::mode);
            mode->setValueNotifyingHost (mode->convertTo0to1 (1.0f));
            g = view.computeGeometry();
            expect (g.noteOff >= 0.0 && view.isAvailable (g, hRelease));
            view.dragHandleTo (hRelease, { g.xForHeard (g.noteOff + 0.03 * g.rate), g.area.getBottom() });
            expectWithinAbsoluteError ((double) value (ids::release), 30.0, 2.0 * msPerPixel());

            // Gate : le note off est la fin de la duree (une seule poignee, la duree le deplace)
            g = view.computeGeometry();
            expectWithinAbsoluteError (g.noteOff, g.end, 1.0e-9, "note off = fin de la duree");
            expect (view.handleAt (view.handlePosition (g, hEnd)) == hEnd, "le note off : un point sur la courbe");
            expectWithinAbsoluteError (view.handlePosition (g, hEnd).y, g.yFor (view.envelopeAt (g, g.end - 1.0)), 0.5f);
            view.dragHandleTo (hEnd, { g.xForHeard (0.24 * g.rate), 150.0f }, true);
            expectEquals (juce::roundToInt (value (ids::length)), 3, "Maj : le note off sur la valeur de note");
            g = view.computeGeometry();
            expectWithinAbsoluteError (g.noteOff, g.end, 1.0e-9);
            expectWithinAbsoluteError (g.releaseStart, g.noteOff, 1.0e-9, "le release part du note off");

            // Le note off est un point : on regle sa hauteur (la duree garde sa valeur de note), Time le deplace
            {
                using Handle = EnvelopeView::Handle;
                view.resetEnvelope();
                expect (p.getEnvelope (Env::amp).noteOffValue < 0.0f);
                g = view.computeGeometry();
                view.dragHandleTo (Handle::point (0), { 0.0f, g.yFor (0.3f) });
                view.addPoint ({ g.xForHeard (0.1 * g.rate), g.yFor (0.4f) });
                view.setPointTypeOf (1, PointType::sharp);
                view.dragHandleTo (hEnd, { view.handlePosition (g, hEnd).x + 1.0f, g.yFor (0.9f) });
                expectEquals (juce::roundToInt (value (ids::length)), 3, "tire vers le haut : toujours 1/8");
                g = view.computeGeometry();
                expectWithinAbsoluteError (view.handlePosition (g, hEnd).y, g.yFor (0.9f), 0.5f, "plus haut que le point d'avant");
                expect (view.handleAt (view.handlePosition (g, hEnd)) == hEnd);
                expectWithinAbsoluteError (view.envelopeAt (g, 0.175 * g.rate, true), 0.65f, 0.02f, "la ligne va du point d'avant au note off");
                // Il ne passe pas son voisin
                view.dragHandleTo (hEnd, { g.xForHeard (0.03 * g.rate), g.yFor (0.9f) });
                expectWithinAbsoluteError ((double) value (ids::lengthMs), p.getEnvelope (Env::amp)[1].ms, 0.02);
                view.dragHandleTo (hEnd, { g.xForHeard (0.24 * g.rate), g.yFor (0.9f) }, true);
                expectEquals (juce::roundToInt (value (ids::length)), 3);
                // et un point ne le passe pas
                g = view.computeGeometry();
                view.dragHandleTo (Handle::point (1), { g.xForHeard (0.4 * g.rate), g.yFor (0.4f) });
                expectWithinAbsoluteError (p.getEnvelope (Env::amp)[1].ms, 250.0, 0.05);
                view.dragHandleTo (Handle::point (1), { g.xForHeard (0.1 * g.rate), g.yFor (0.4f) });
                // Time x2 : tous les points s'eloignent ensemble
                auto* time = p.apvts.getParameter (ids::ampTime);
                g = view.computeGeometry();
                const float zero = g.xForHeard (0.0), one = view.handlePosition (g, Handle::point (1)).x, off = view.handlePosition (g, hEnd).x;
                time->setValueNotifyingHost (time->convertTo0to1 (2.0f));
                g = view.computeGeometry();
                expectWithinAbsoluteError (view.handlePosition (g, Handle::point (1)).x - zero, 2.0f * (one - zero), 0.5f);
                expectWithinAbsoluteError (view.handlePosition (g, hEnd).x - zero, 2.0f * (off - zero), 0.5f, "le note off aussi");
                time->setValueNotifyingHost (time->convertTo0to1 (1.0f));

                // Un seul clic dans le vide : un point sous la souris (pas apres le note off : c'est le release)
                g = view.computeGeometry();
                const int count = p.getEnvelope (Env::amp).count;
                const juce::Point<float> empty { g.xForHeard (0.17 * g.rate), g.yFor (0.15f) };
                expect (view.handleAt (empty).kind == EnvelopeView::Kind::none && ! view.curveSpotAt (empty).has_value());
                click (empty, 1, false);
                expectEquals (p.getEnvelope (Env::amp).count, count + 1, "un clic : un point");
                expectWithinAbsoluteError (p.getEnvelope (Env::amp)[2].value, 0.15f, 0.01f);
                expect (p.getEnvelope (Env::amp)[2].type == PointType::smooth);
                g = view.computeGeometry();
                click ({ g.xForHeard (g.releaseEnd) + 60.0f, g.yFor (0.6f) }, 1, false);
                expectEquals (p.getEnvelope (Env::amp).count, count + 1, "apres le note off : rien");
                view.removePoint (2);
            }

            // Transpose, Fine, enveloppe de hauteur : la courbe, la grille et le note off restent en place,
            // c'est la forme d'onde qui se resserre ou s'etire
            {
                using Handle = EnvelopeView::Handle;
                auto* start = p.apvts.getParameter (ids::start);
                start->setValueNotifyingHost (start->convertTo0to1 (20.0f));
                view.zoomToFit();
                auto* transpose = p.apvts.getParameter (ids::transpose);
                const auto a = view.computeGeometry();
                const auto pointBefore = view.handlePosition (a, Handle::point (1)), offBefore = view.handlePosition (a, hEnd);
                const double later = a.start + 0.1 * a.rate;   // un endroit du sample
                for (float semis : { 12.0f, -12.0f, 7.0f })
                {
                    transpose->setValueNotifyingHost (transpose->convertTo0to1 (semis));
                    const auto b = view.computeGeometry();
                    const float ratio = std::exp2 (-semis / 12.0f);
                    expectWithinAbsoluteError (view.handlePosition (b, Handle::point (1)).x, pointBefore.x, 0.01f, "le point ne bouge pas");
                    expectWithinAbsoluteError (view.handlePosition (b, hEnd).x, offBefore.x, 0.01f, "le note off non plus");
                    expectWithinAbsoluteError (b.xForSource (b.start), a.xForSource (a.start), 0.01f, "ni la ligne de debut");
                    expectWithinAbsoluteError (view.gridStep (b), view.gridStep (a), 1.0e-6, "ni la grille");
                    expectWithinAbsoluteError (b.xForSource (later) - b.xForSource (b.start), ratio * (a.xForSource (later) - a.xForSource (a.start)), 0.5f,
                                               "la forme d'onde suit la hauteur");
                }
                transpose->setValueNotifyingHost (transpose->convertTo0to1 (0.0f));
                p.setEnvelope (Env::pitch, Envelope::flat (12.0f));
                {
                    const auto b = view.computeGeometry();
                    expectWithinAbsoluteError (view.handlePosition (b, Handle::point (1)).x, pointBefore.x, 0.01f, "enveloppe de hauteur : pareil");
                    expectLessThan (b.xForSource (later), a.xForSource (later) - 1.0f);
                }
                p.setEnvelope (Env::pitch, Envelope::flat (0.0f));

                // Tirer le debut : la ligne suit la souris, la forme d'onde reste en place (meme transposee)
                transpose->setValueNotifyingHost (transpose->convertTo0to1 (12.0f));
                const auto before = view.computeGeometry();
                const float target = before.xForSource (before.start) + 15.0f;
                view.dragHandleTo (hStart, { target, 50.0f });
                const auto after = view.computeGeometry();
                expectWithinAbsoluteError (after.xForSource (after.start), target, 0.1f);
                expectWithinAbsoluteError (after.xForSource (later), before.xForSource (later), 0.1f);
                view.dragHandleTo (hStart, { before.xForSource (before.start), 50.0f });

                // Fit : tout le son a sa hauteur ; il apparait quand le son deborde
                transpose->setValueNotifyingHost (transpose->convertTo0to1 (-12.0f));
                const auto low = view.computeGeometry();
                const double frames = p.getSample()->buffer.getNumSamples();
                expectGreaterThan (low.xForSource (frames), low.area.getRight());
                view.zoomToFit();
                const auto fitted = view.computeGeometry();
                expectWithinAbsoluteError (fitted.xForSource (0.0), fitted.area.getX(), 0.01f);
                expectWithinAbsoluteError (fitted.xForSource (frames), fitted.area.getX() + fitted.area.getWidth() / 1.05f, 0.5f);
                transpose->setValueNotifyingHost (transpose->convertTo0to1 (0.0f));
                start->setValueNotifyingHost (start->convertTo0to1 (0.0f));
                view.zoomToFit();
            }

            // Glisser dans le vide ne touche plus au debut ni a la fin
            {
                const float startBefore = value (ids::start), lengthBefore = value (ids::length);
                g = view.computeGeometry();
                juce::Point<float> from;   // un endroit loin de tout point et de toute ligne
                for (float y = g.area.getY() + 4.0f; y < g.area.getBottom() && from.isOrigin(); y += 7.0f)
                    for (float x = g.area.getX() + 20.0f; x < g.area.getRight() - 140.0f && from.isOrigin(); x += 11.0f)
                        if (view.handleAt ({ x, y }).kind == EnvelopeView::Kind::none && ! view.curveSpotAt ({ x, y }).has_value())
                            from = { x, y };
                expect (view.handleAt (from).kind == EnvelopeView::Kind::none, "dans le vide");
                auto source = juce::Desktop::getInstance().getMainMouseSource();
                const auto t = juce::Time::getCurrentTime();
                auto event = [&] (juce::Point<float> at)
                {
                    return juce::MouseEvent (source, at, {}, juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                                             &view, &view, t, from, t, 1, false);
                };
                view.mouseDown (event (from));
                view.mouseDrag (event (from.translated (120.0f, 0.0f)));
                view.mouseUp (event (from.translated (120.0f, 0.0f)));
                expectEquals (value (ids::start), startBefore, "le debut ne bouge pas");
                expectEquals (value (ids::length), lengthBefore, "la fin non plus");
            }
        }

        // Energie (somme des carres) d'une partie d'un canal ; "diff" : de la derivee (les aigus)
        auto energy = [] (const juce::AudioBuffer<float>& b, int from, int to, bool diff = false, int ch = 0)
        {
            double e = 0.0;
            for (int i = juce::jmax (1, from); i < to; ++i)
            {
                const double v = diff ? (double) b.getSample (ch, i) - b.getSample (ch, i - 1) : (double) b.getSample (ch, i);
                e += v * v;
            }
            return e;
        };
        auto sine = [] (double hz, int length, float amplitude = 0.5f, double decaySeconds = 0.0)
        {
            SampleData::Ptr t = new SampleData();
            t->sampleRate = 48000.0;
            t->buffer.setSize (1, length);
            for (int i = 0; i < length; ++i)
            {
                const double env = decaySeconds > 0.0 ? std::exp (-i / 48000.0 / decaySeconds) : 1.0;
                t->buffer.setSample (0, i, (float) (amplitude * env * std::sin (juce::MathConstants<double>::twoPi * hz * i / 48000.0)));
            }
            return t;
        };
        auto db = [] (double a, double b) { return 10.0 * std::log10 (juce::jmax (1.0e-30, a) / juce::jmax (1.0e-30, b)); };

        beginTest ("Filtre : passe-haut et passe-bas, ils suivent les notes, aux bouts pas de filtre");
        {
            Settings s;
            expect (! s.hpfOn() && ! s.lpfOn(), "par defaut : pas de filtre");
            s.keyTrack = 1.0f;
            expectWithinAbsoluteError (Engine::trackedCutoff (1000.0f, 72, s, 48000.0), 2000.0, 0.01);   // une octave plus haut
            expectWithinAbsoluteError (Engine::trackedCutoff (1000.0f, 48, s, 48000.0), 500.0, 0.01);
            s.keyTrack = 0.5f;
            expectWithinAbsoluteError (Engine::trackedCutoff (1000.0f, 72, s, 48000.0), 1414.21, 0.05);
            s.keyTrack = 0.0f;
            expectWithinAbsoluteError (Engine::trackedCutoff (1000.0f, 96, s, 48000.0), 1000.0, 0.01);
            s.keyTrack = 1.0f;
            expectWithinAbsoluteError (Engine::trackedCutoff (15000.0f, 96, s, 48000.0), 48000.0 * 0.45, 0.01);   // sous Nyquist

            const int n = 24000;
            const auto high = sine (6000.0, n), low = sine (100.0, n);
            const auto dry = play (Settings(), high, n);
            s = Settings();
            s.lpfHz = 600.0f;
            auto out = play (s, high, n);
            expect (db (energy (out, 4800, n), energy (dry, 4800, n)) < -30.0, "le passe-bas coupe les aigus");
            out = play (s, low, n);
            expect (std::abs (db (energy (out, 4800, n), energy (play (Settings(), low, n), 4800, n))) < 0.5, "et laisse passer les graves");
            s = Settings();
            s.hpfHz = 1500.0f;
            out = play (s, low, n);
            expect (db (energy (out, 4800, n), energy (play (Settings(), low, n), 4800, n)) < -30.0, "le passe-haut coupe les graves");

            // Suivi de note : une note une octave plus haut lit le sample deux fois plus vite, le filtre suit
            s = Settings();
            s.lpfHz = 1000.0f;
            const auto tone1k = sine (1000.0, n);
            const double atRoot = db (energy (play (s, tone1k, n, -1, 1.0f, 60), 4800, n / 2), energy (play (Settings(), tone1k, n, -1, 1.0f, 60), 4800, n / 2));
            const double octaveUp = db (energy (play (s, tone1k, n, -1, 1.0f, 72), 4800, n / 2), energy (play (Settings(), tone1k, n, -1, 1.0f, 72), 4800, n / 2));
            expectWithinAbsoluteError (octaveUp, atRoot, 0.5, "la meme place dans le filtre, une octave plus haut");
            s.keyTrack = 0.0f;
            const double fixed = db (energy (play (s, tone1k, n, -1, 1.0f, 72), 4800, n / 2), energy (play (Settings(), tone1k, n, -1, 1.0f, 72), 4800, n / 2));
            expect (fixed < octaveUp - 6.0, "sans suivi, la note aigue est coupee");

            // Resonance : un pic a la frequence de coupure
            s = Settings();
            s.lpfHz = 1000.0f;
            const double flat = energy (play (s, tone1k, n), 4800, n);
            s.lpfResonance = 0.8f;
            expect (db (energy (play (s, tone1k, n), 4800, n), flat) > 12.0, "la resonance accentue la coupure");

            // Pente : 12, 24, 36, 48 dB par octave ; toujours -3 dB a la coupure et plat avant
            for (bool isHigh : { false, true })
                for (int slope = 0; slope < Settings::numSlopes; ++slope)
                {
                    const juce::String what = juce::String (isHigh ? "low cut " : "high cut ") + juce::String (12 * (slope + 1)) + " dB";
                    s = Settings();
                    (isHigh ? s.hpfHz : s.lpfHz) = 1000.0f;
                    (isHigh ? s.hpfSlope : s.lpfSlope) = slope;
                    auto gainAt = [&] (double hz)
                    {
                        const auto tone = sine (hz, n);
                        return db (energy (play (s, tone, n), 9600, n), energy (play (Settings(), tone, n), 9600, n));
                    };
                    expectWithinAbsoluteError (gainAt (1000.0), -3.0, 0.1, what + " : la coupure");
                    expectWithinAbsoluteError (gainAt (isHigh ? 8000.0 : 125.0), 0.0, 0.1, what + " : le reste passe");
                    const double octave = isHigh ? gainAt (500.0) - gainAt (250.0) : gainAt (2000.0) - gainAt (4000.0);
                    expectWithinAbsoluteError (octave, 12.0 * (slope + 1), 1.5, what + " : par octave");
                    (isHigh ? s.hpfResonance : s.lpfResonance) = 1.0f;
                    expectWithinAbsoluteError (gainAt (1000.0), 26.0, 0.5, what + " : la meme resonance");
                }
        }

        beginTest ("Bruit : suit l'amplitude du son, part des basses, avant ou apres le filtre");
        {
            const int n = 48000;
            const auto snare = sine (200.0, n, 0.8f, 0.08);   // un son qui decroit
            Settings s;
            const auto dry = play (s, snare, n);
            s.noiseLevel = 1.0f;
            s.noiseBass = 1.0f;
            auto wet = play (s, snare, n);
            juce::AudioBuffer<float> noise (1, n);
            for (int i = 0; i < n; ++i)
                noise.setSample (0, i, wet.getSample (0, i) - dry.getSample (0, i));
            expect (energy (noise, 0, n) > 0.01, "du bruit s'ajoute");
            // Le bruit decroit comme le son : 80 ms plus tard, environ -8,7 dB
            const double early = energy (noise, 2400, 4800), later = energy (noise, 2400 + 3840, 4800 + 3840);
            const double soundEarly = energy (dry, 2400, 4800), soundLater = energy (dry, 2400 + 3840, 4800 + 3840);
            expectWithinAbsoluteError (db (later, early), db (soundLater, soundEarly), 2.0, "le bruit suit l'enveloppe du son");
            expect (energy (noise, n - 4800, n) < early * 1.0e-4, "plus de son, plus de bruit");
            expect (std::abs (db (energy (play (s, snare, n), 0, n), energy (wet, 0, n))) < 0.01, "le meme bruit a chaque note");

            // Basses : un son tout en graves (60 Hz) ne declenche presque pas de bruit si les basses ne comptent pas
            const auto sub = sine (60.0, n / 2, 0.8f);
            s = Settings();
            const auto subDry = play (s, sub, n / 2);
            s.noiseLevel = 1.0f;
            auto noiseEnergy = [&] (const Settings& st)
            {
                const auto w = play (st, sub, n / 2);
                double e = 0.0;
                for (int i = 4800; i < n / 2; ++i)
                    e += juce::square ((double) w.getSample (0, i) - subDry.getSample (0, i));
                return e;
            };
            s.noiseBass = 1.0f;
            const double withBass = noiseEnergy (s);
            s.noiseBass = 0.0f;
            const double withoutBass = noiseEnergy (s);
            expect (db (withoutBass, withBass) < -12.0, "sans les basses, le bruit suit seulement le haut du son");

            // Avant le filtre : le passe-bas adoucit aussi le bruit ; apres : non
            s = Settings();
            s.noiseLevel = 1.0f;
            s.lpfHz = 400.0f;
            const double pre = energy (play (s, snare, n), 0, 9600, true);
            s.noisePostFilter = true;
            const double post = energy (play (s, snare, n), 0, 9600, true);
            expect (db (post, pre) > 10.0, "apres le filtre, le bruit garde ses aigus");

            // Couleur : sombre = moins d'aigus
            s = Settings();
            s.noiseLevel = 1.0f;
            s.noiseColour = -0.8f;
            const double dark = energy (play (s, snare, n), 0, 9600, true);
            s.noiseColour = 0.8f;
            const double bright = energy (play (s, snare, n), 0, 9600, true);
            expect (db (bright, dark) > 10.0, "la couleur change le timbre du bruit");
        }

        beginTest ("Parties tonale / bruit : separation, somme exacte, volume et egaliseur");
        {
            const int n = 48000;
            SampleData::Ptr mix = new SampleData();
            mix->sampleRate = 48000.0;
            mix->buffer.setSize (2, n);
            juce::Random rng (7);
            juce::AudioBuffer<float> tonePart (2, n), noisePart (2, n);
            for (int i = 0; i < n; ++i)
            {
                const float t = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / 48000.0)
                              + 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 1320.0 * i / 48000.0);
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float z = 0.15f * (rng.nextFloat() * 2.0f - 1.0f);
                    tonePart.setSample (ch, i, t);
                    noisePart.setSample (ch, i, z);
                    mix->buffer.setSample (ch, i, t + z);
                }
            }
            const auto parts = separateParts (*mix);
            expect (parts.tonal != nullptr && parts.noise != nullptr);
            float worst = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    worst = juce::jmax (worst, std::abs (parts.tonal->buffer.getSample (ch, i) + parts.noise->buffer.getSample (ch, i)
                                                         - mix->buffer.getSample (ch, i)));
            expect (worst < 1.0e-6f, "tonal + bruit = le son exact");

            // La partie tonale ressemble aux sinus, la partie bruit au bruit (loin des bords)
            juce::AudioBuffer<float> errTonal (1, n), errNoise (1, n);
            for (int i = 0; i < n; ++i)
            {
                errTonal.setSample (0, i, parts.tonal->buffer.getSample (0, i) - tonePart.getSample (0, i));
                errNoise.setSample (0, i, parts.noise->buffer.getSample (0, i) - noisePart.getSample (0, i));
            }
            const double tonalSnr = db (energy (tonePart, 4800, n - 4800), energy (errTonal, 4800, n - 4800));
            logMessage ("separation : partie tonale a " + juce::String (tonalSnr, 1) + " dB de l'original");
            expect (tonalSnr > 12.0, "la partie tonale garde les notes");
            expect (db (energy (parts.noise->buffer, 4800, n - 4800), energy (noisePart, 4800, n - 4800)) < 2.0
                    && db (energy (parts.noise->buffer, 4800, n - 4800), energy (noisePart, 4800, n - 4800)) > -4.0,
                    "la partie bruit a le volume du bruit");

            // Mixage : tout a 0 dB = le son ; partie bruit coupee = la partie tonale
            PartsSettings ps;
            ps.on = true;
            auto mixed = mixParts (parts, ps);
            worst = 0.0f;
            for (int i = 0; i < n; ++i)
                worst = juce::jmax (worst, std::abs (mixed->buffer.getSample (0, i) - mix->buffer.getSample (0, i)));
            expect (worst < 1.0e-5f, "reglages neutres : le son d'origine");
            ps.noiseDb = PartsSettings::muteDb;
            mixed = mixParts (parts, ps);
            worst = 0.0f;
            for (int i = 0; i < n; ++i)
                worst = juce::jmax (worst, std::abs (mixed->buffer.getSample (0, i) - parts.tonal->buffer.getSample (0, i)));
            expect (worst < 1.0e-6f, "bruit coupe : la partie tonale seule");
            // Egaliseur : +12 dB dans les aigus de la partie bruit
            ps = PartsSettings();
            ps.on = true;
            ps.tonalDb = PartsSettings::muteDb;
            ps.noiseEq[2] = 12.0f;
            mixed = mixParts (parts, ps);
            expect (db (energy (mixed->buffer, 4800, n - 4800, true), energy (parts.noise->buffer, 4800, n - 4800, true)) > 6.0,
                    "les aigus du bruit montent");

            // Solo : une seule partie, meme si l'autre est plus forte ; les deux en solo = comme sans solo
            ps = PartsSettings();
            ps.on = true;
            ps.noiseSolo = true;
            ps.noiseDb = 6.0f;
            expect (! ps.isNeutral());
            mixed = mixParts (parts, ps);
            worst = 0.0f;
            for (int i = 0; i < n; ++i)
                worst = juce::jmax (worst, std::abs (mixed->buffer.getSample (0, i) - 2.0f * parts.noise->buffer.getSample (0, i)));
            expect (worst < 0.01f, "solo bruit : seulement la partie bruit");
            ps = PartsSettings();
            ps.on = true;
            ps.tonalSolo = ps.noiseSolo = true;
            expect (ps.isNeutral(), "les deux en solo : le son d'origine");
        }

        beginTest ("Sampler : reglages par defaut, volume -inf, interface et annuler / retablir");
        {
            SamplerProcessor p;
            expect (! p.isLayerOn(), "le layer B est coupe par defaut");
            expectEquals (juce::roundToInt (p.apvts.getRawParameterValue (ids::mode)->load()), 1, "Gate par defaut");
            auto* volume = p.apvts.getParameter (ids::volume);
            expectEquals (volume->getText (0.0f, 8), juce::String ("-inf"));
            expectWithinAbsoluteError (p.settingsFor (0).volumeDb, -6.0f, 0.01f, "un nouveau sampler joue a -6 dB");
            expectWithinAbsoluteError (p.settingsFor (1).volumeDb, -6.0f, 0.01f, "B aussi");
            for (auto* id : { ids::tonalLevel, ids::noiseLevel })
            {
                auto* level = dynamic_cast<juce::RangedAudioParameter*> (p.apvts.getParameter (id));
                expectEquals (level->getNormalisableRange().end, 0.0f, "parties : 0 dB au plus");
                expectEquals (level->getText (0.0f, 8), juce::String ("-inf"));
                expectEquals (level->getValue(), 1.0f, "par defaut : 0 dB");
            }
            Settings st;
            st.volumeDb = Settings::minVolumeDb;
            expectEquals (Engine::gainFor (1.0f, st), 0.0f, "tout en bas : silence");
            st.volumeDb = Settings::minVolumeDb + 1.0f;
            expectGreaterThan (Engine::gainFor (1.0f, st), 0.0f);

            // Un onglet toujours affiche (le filtre par defaut), garde dans le projet ; le clavier est un onglet
            expectEquals (p.getShownSection(), (int) SamplerProcessor::filterSection);
            p.setShownSection (-1);
            expectEquals (p.getShownSection(), (int) SamplerProcessor::filterSection, "jamais aucun onglet");
            p.setShownSection (SamplerProcessor::keysSection);
            juce::MemoryBlock state;
            p.setLargeCurve (true);
            p.getStateInformation (state);
            p.setLargeCurve (false);
            SamplerProcessor q;
            q.setStateInformation (state.getData(), (int) state.getSize());
            expectEquals (q.getShownSection(), (int) SamplerProcessor::keysSection);
            expect (q.isLargeCurve(), "la courbe en grand : gardee dans le projet");
            {
                // Le bouton de la courbe : la fenetre s'agrandit, la courbe prend toute la place, puis tout revient
                std::unique_ptr<juce::AudioProcessorEditor> made (p.createEditor());
                auto* ed = dynamic_cast<SamplerEditor*> (made.get());
                expect (ed != nullptr);
                auto shownNow = [&]
                {
                    juce::StringArray all;
                    for (auto* c : ed->getChildren())
                        if (c->isVisible())
                            all.add (c->getName() + c->getBounds().toString());
                    return all.joinIntoString ("|");
                };
                const auto before = shownNow();
                const auto size = ed->getLocalBounds();
                auto& curve = ed->getEnvelope();
                const int curveHeight = curve.getHeight();
                curve.onLargeClicked();
                expect (p.isLargeCurve());
                expectGreaterOrEqual (ed->getWidth(), size.getWidth());
                expectGreaterThan (curve.getHeight(), 2 * curveHeight);
                for (bool pitch : { false, true })
                {
                    curve.setPitchView (pitch);
                    for (auto* c : ed->getChildren())
                        if (c->isVisible() && c != &curve)
                        {
                            expect (ed->getLocalBounds().contains (c->getBounds()), "dans la fenetre : " + c->getName());
                            expect (! c->getBounds().intersects (curve.getBounds()), "pas sur la courbe : " + c->getName());
                        }
                }
                expect (! ed->createComponentSnapshot (ed->getLocalBounds()).isNull());
                curve.setPitchView (false);
                curve.onLargeClicked();
                expect (! p.isLargeCurve() && ed->getLocalBounds() == size);
                expectEquals (shownNow(), before, "tout est revenu a sa place");
            }

            // Filtre et bruit : coupes par defaut ; une diode les coupe sans perdre les reglages
            for (int layer = 0; layer < numLayers; ++layer)
                for (auto* id : { ids::filterOn, ids::noiseOn })
                    expectEquals (p.apvts.getRawParameterValue (paramId (id, layer))->load(), 0.0f, "coupe par defaut");
            {
                // Un projet d'avant ces diodes : son filtre et son bruit jouent toujours
                juce::MemoryBlock old;
                p.getStateInformation (old);
                auto tree = juce::ValueTree::readFromData (old.getData(), old.getSize());
                auto params = tree.getChildWithName ("Params");
                for (auto* id : { "filteron", "noiseon", "b_filteron", "b_noiseon" })
                    params.removeChild (params.getChildWithProperty ("id", id), nullptr);
                params.getChildWithProperty ("id", "hpf").setProperty ("value", 300.0f, nullptr);
                params.getChildWithProperty ("id", "b_noise").setProperty ("value", 25.0f, nullptr);
                juce::MemoryOutputStream out;
                tree.writeToStream (out);
                SamplerProcessor r;
                r.setStateInformation (out.getData(), (int) out.getDataSize());
                expect (r.settingsFor (0).hpfOn(), "ancien projet : le filtre reste allume");
                expectGreaterThan (r.settingsFor (1).noiseLevel, 0.0f, "ancien projet : le bruit de B aussi");
                SamplerProcessor same;
                same.setStateInformation (old.getData(), (int) old.getSize());
                expectEquals (same.apvts.getRawParameterValue (ids::filterOn)->load(), 0.0f, "un projet recent garde son choix");
            }
            auto setRaw = [&p] (const char* id, float v)
            {
                auto* param = dynamic_cast<juce::RangedAudioParameter*> (p.apvts.getParameter (id));
                param->setValueNotifyingHost (param->convertTo0to1 (v));
            };
            setRaw (ids::hpf, 200.0f);
            setRaw (ids::noise, 30.0f);
            setRaw (ids::filterOn, 1.0f);
            setRaw (ids::noiseOn, 1.0f);
            expect (p.currentSettings().hpfOn());
            expectGreaterThan (p.currentSettings().noiseLevel, 0.0f);
            setRaw (ids::filterOn, 0.0f);
            setRaw (ids::noiseOn, 0.0f);
            expect (! p.currentSettings().hpfOn() && ! p.currentSettings().lpfOn(), "filtre coupe");
            expectEquals (p.currentSettings().noiseLevel, 0.0f, "bruit coupe");
            expectWithinAbsoluteError (p.apvts.getRawParameterValue (ids::hpf)->load(), 200.0f, 0.5f, "le reglage reste");
            setRaw (ids::filterOn, 1.0f);
            setRaw (ids::noiseOn, 1.0f);
            expect (p.currentSettings().hpfOn(), "rallume : le meme filtre");
            // La pente : 12 dB par defaut, gardee dans le projet, propre a A et a B
            expectEquals (p.currentSettings().hpfSlope + p.currentSettings().lpfSlope, 0);
            setRaw (ids::lpfSlope, 3.0f);
            setRaw ("b_hpslope", 2.0f);
            {
                juce::MemoryBlock saved;
                p.getStateInformation (saved);
                SamplerProcessor r;
                r.setStateInformation (saved.getData(), (int) saved.getSize());
                expectEquals (r.settingsFor (0).lpfSlope, 3);
                expectEquals (r.settingsFor (0).hpfSlope, 0);
                expectEquals (r.settingsFor (1).hpfSlope, 2);
            }
            setRaw (ids::hpf, Settings::minFilterHz);
            setRaw (ids::noise, 0.0f);
            expect (! q.canUndo(), "un projet ouvert : rien a annuler");

            // Annuler / retablir : un reglage, puis le son
            expect (p.loadLibrarySample (wav));
            for (int i = 0; i < 3; ++i)
                p.pollHistory (false);
            const auto first = p.getSample();
            auto* attack = p.apvts.getParameter (ids::release);
            const float attackBefore = attack->getValue();
            attack->setValueNotifyingHost (0.5f);
            p.pollHistory (true);    // potard encore tenu : rien de note
            p.pollHistory (true);
            p.pollHistory (false);
            expect (p.canUndo());
            const auto otherWav = dir.getChildFile ("Undo_Other.wav");
            {
                juce::AudioBuffer<float> b (1, 12000);
                for (int i = 0; i < 12000; ++i)
                    b.setSample (0, i, 0.3f * (float) std::sin (i * 0.02));
                writeWav (otherWav, b, 48000.0);
            }
            expect (p.loadSampleFile (otherWav));
            const auto second = p.getSample();
            p.pollHistory (false);
            p.pollHistory (false);
            p.undo();
            expect (p.getSample() == first, "Annuler : le son revient");
            expectWithinAbsoluteError (attack->getValue(), 0.5f, 1.0e-4f, "le reglage d'apres reste");
            p.undo();
            expectWithinAbsoluteError (attack->getValue(), attackBefore, 1.0e-4f, "Annuler encore : le reglage d'avant");
            expect (p.canRedo());
            p.redo();
            expectWithinAbsoluteError (attack->getValue(), 0.5f, 1.0e-4f, "Retablir");
            p.redo();
            expect (p.getSample() == second);
            expect (p.getSampleFile() == otherWav);
            expect (! p.canRedo());
        }

        beginTest ("Menu Style : un clic ouvre un seul panneau");
        {
            // (ComboBox appelle showPopup en differe, a l'appui puis au relachement ; voir aussi --ui-style-click)
            StyleBox box;
            int opened = 0;
            box.onOpen = [&] { ++opened; };
            const juce::Point<float> at (5.0f, 5.0f);
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
                                      0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &box, &box, now, at, now, 1, false);
            for (int click = 1; click <= 2; ++click)
            {
                box.mouseDown (e);
                box.showPopup();
                box.mouseUp (e);
                box.showPopup();
                expectEquals (opened, click);
            }
        }

        beginTest ("Layer : un deuxieme son complet joue par les memes notes");
        {
            expectEquals (paramId (ids::start, 0), juce::String ("start"));
            expectEquals (paramId (ids::start, 1), juce::String ("b_start"));
            const auto wavB = dir.getChildFile ("Layer_B.wav");
            {
                juce::AudioBuffer<float> b (1, 24000);
                for (int i = 0; i < 24000; ++i)
                    b.setSample (0, i, 0.4f * (float) std::sin (i * 0.013));
                writeWav (wavB, b, 48000.0);
            }
            auto render = [] (SamplerProcessor& proc)
            {
                proc.prepareToPlay (48000.0, 512);
                {
                    // La note d'avant s'eteint (3 ms) : on part du silence
                    juce::AudioBuffer<float> b (2, 512);
                    juce::MidiBuffer none;
                    proc.processBlock (b, none);
                }
                juce::AudioBuffer<float> all (2, 512 * 20);
                all.clear();
                for (int block = 0; block < 20; ++block)
                {
                    juce::AudioBuffer<float> b (2, 512);
                    juce::MidiBuffer midi;
                    if (block == 0)
                        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
                    proc.processBlock (b, midi);
                    for (int ch = 0; ch < 2; ++ch)
                        all.copyFrom (ch, block * 512, b, ch, 0, 512);
                }
                return all;
            };

            SamplerProcessor p;
            expect (p.loadSampleFile (wav));
            expect (! p.hasLayerSound (1) && ! p.isLayerOn());
            p.setEditLayer (1);
            expectEquals (p.getEditLayer(), 1);
            expect (p.loadSampleFile (wavB));
            expect (p.getSampleFile() == wavB && p.hasLayerSound (1));
            expectEquals (p.pid (ids::volume), juce::String ("b_volume"));
            setParam (p, "b_volume", -6.0f);
            expectWithinAbsoluteError (p.currentSettings().volumeDb, -6.0f, 0.05f);
            expectWithinAbsoluteError (p.settingsFor (0).volumeDb, Settings::defaultVolumeDb, 0.05f);
            p.setEditLayer (0);
            expect (p.getSampleFile() == wav, "A garde son son");

            const auto onlyA = render (p);
            setParam (p, ids::layer, 1.0f);
            expect (p.isLayerOn());
            const auto both = render (p);

            SamplerProcessor q;   // B tout seul, avec ses reglages
            expect (q.loadSampleFile (wavB));
            setParam (q, ids::volume, -6.0f);
            const auto onlyB = render (q);
            float worst = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < both.getNumSamples(); ++i)
                    worst = juce::jmax (worst, std::abs (both.getSample (ch, i) - onlyA.getSample (ch, i) - onlyB.getSample (ch, i)));
            expect (worst < 1.0e-5f, "layer allume : A + B");

            // Mute et Solo
            {
                const juce::AudioBuffer<float> silence = [&] { juce::AudioBuffer<float> z (2, both.getNumSamples()); z.clear(); return z; }();
                auto same = [&] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
                {
                    float d = 0.0f;
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < b.getNumSamples(); ++i)
                            d = juce::jmax (d, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));
                    return d < 1.0e-5f;
                };
                setParam (p, "mute", 1.0f);
                expect (same (render (p), onlyB), "A coupe : B seul");
                setParam (p, "b_mute", 1.0f);
                expect (same (render (p), silence), "les deux coupes");
                setParam (p, "mute", 0.0f);
                expect (same (render (p), onlyA), "B coupe : A seul");
                setParam (p, "b_mute", 0.0f);
                setParam (p, "solo", 1.0f);
                expect (same (render (p), onlyA), "Solo A");
                setParam (p, "solo", 0.0f);
                setParam (p, "b_solo", 1.0f);
                expect (same (render (p), onlyB), "Solo B");
                setParam (p, ids::layer, 0.0f);
                expect (same (render (p), onlyA), "Layer B eteint : le Solo de B ne coupe pas A");
                setParam (p, ids::layer, 1.0f);
                setParam (p, "b_solo", 0.0f);
                expect (same (render (p), both), "plus rien de coupe : A + B");

                // En cours de note : un fondu (sans clic), et le son reprend la ou il en est
                p.prepareToPlay (48000.0, 512);
                juce::AudioBuffer<float> live (2, 512 * 20);
                for (int block = -1; block < 20; ++block)
                {
                    juce::AudioBuffer<float> b (2, 512);
                    juce::MidiBuffer midi;
                    if (block == 0)
                        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
                    if (block == 5 || block == 10)
                        setParam (p, "mute", block == 5 ? 1.0f : 0.0f);
                    p.processBlock (b, midi);
                    if (block >= 0)
                        for (int ch = 0; ch < 2; ++ch)
                            live.copyFrom (ch, block * 512, b, ch, 0, 512);
                }
                float muted = 0.0f, back = 0.0f, jump = 0.0f, usual = 0.0f;
                for (int i = 1; i < live.getNumSamples(); ++i)
                {
                    const float a = live.getSample (0, i) - onlyB.getSample (0, i);   // ce qui reste de A
                    if (i >= 6 * 512 && i < 10 * 512)
                        muted = juce::jmax (muted, std::abs (a));
                    if (i >= 11 * 512)
                        back = juce::jmax (back, std::abs (live.getSample (0, i) - both.getSample (0, i)));
                    if (i >= 5 * 512)
                        jump = juce::jmax (jump, std::abs (live.getSample (0, i) - live.getSample (0, i - 1)));
                    usual = juce::jmax (usual, std::abs (both.getSample (0, i) - both.getSample (0, i - 1)));
                }
                expect (muted < 1.0e-5f, "coupe en cours de note");
                expect (back < 1.0e-5f, "remis : la note a continue");
                expect (jump < usual + 0.01f, "sans clic");

                // Les boutons : un seul Solo a la fois
                std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
                auto button = [&] (const juce::String& tip) -> juce::TextButton*
                {
                    for (auto* c : editor->getChildren())
                        if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getTooltip() == tip)
                            return b;
                    return nullptr;
                };
                auto on = [&] (const char* id) { return p.apvts.getRawParameterValue (id)->load() > 0.5f; };
                auto *muteB = button ("Mute sound B"), *soloA = button ("Solo: hear only sound A"), *soloB = button ("Solo: hear only sound B");
                expect (muteB != nullptr && soloA != nullptr && soloB != nullptr);
                if (muteB != nullptr && soloA != nullptr && soloB != nullptr)
                {
                    muteB->onClick();
                    soloA->onClick();
                    expect (on ("b_mute") && on ("solo") && soloA->getToggleState());
                    soloB->onClick();
                    expect (on ("b_solo") && ! on ("solo") && ! on ("b_mute"), "Solo B remplace Solo A, et B s'entend");
                    soloB->onClick();
                    expect (! on ("b_solo") && p.isLayerHeard (0) && p.isLayerHeard (1));
                }
            }

            // Etat : les deux sons et leurs reglages
            juce::MemoryBlock state;
            p.getStateInformation (state);
            SamplerProcessor r;
            r.setStateInformation (state.getData(), (int) state.getSize());
            expect (r.isLayerOn() && r.hasLayerSound (1));
            expect (r.getSample() != nullptr && r.getSample()->buffer.getNumSamples() == 24000);
            r.setEditLayer (1);
            expect (r.getSample() != nullptr && r.getSampleFile() == wavB, "le son B revient (audio integre)");
            expectWithinAbsoluteError (r.currentSettings().volumeDb, -6.0f, 0.05f);
            const auto restored = render (r);
            worst = 0.0f;
            for (int i = 0; i < both.getNumSamples(); ++i)
                worst = juce::jmax (worst, std::abs (restored.getSample (0, i) - both.getSample (0, i)));
            expect (worst < 1.0e-4f, "le projet rouvert sonne pareil");

            // Parties tonale / bruit dans le plugin : rejouees a la demande, neutres = le son d'origine
            r.setEditLayer (0);
            setParam (r, ids::parts, 1.0f);
            r.updateParts();
            expect (r.getPlayedSample() == r.getSample(), "allume mais neutre : le son d'origine");
            setParam (r, ids::noiseLevel, PartsSettings::muteDb);
            expect (r.updateParts());
            expect (r.getPlayedSample() != r.getSample() && r.getParts().tonal != nullptr, "bruit coupe : un son rejoue");
            expect (! r.updateParts(), "rien de nouveau : pas de nouveau calcul");
            setParam (r, ids::parts, 0.0f);
            expect (r.updateParts() && r.getPlayedSample() == r.getSample(), "eteint : le son d'origine");
        }

        dir.deleteRecursively();
    }
};

/** B d'un Dovaky Sampler relie a un autre Dovaky Sampler. */
struct SamplerLinkTests : public juce::UnitTest
{
    SamplerLinkTests() : juce::UnitTest ("Dovaky Sampler : lien") {}

    static void setParam (sampler::SamplerProcessor& p, const char* id, float value) { SamplerTests::setParam (p, id, value); }

    void runTest() override
    {
        using namespace sampler;
        const auto dir = juce::File::createTempFile ("dovaky-link-test");
        dir.createDirectory();

        // ---- Lien : B est un autre Dovaky Sampler. Un kick (180 -> 50 Hz) et un 808 tenu (55 Hz, la1)
        struct SongHead : public juce::AudioPlayHead
        {
            juce::int64 song = 0;
            bool playing = true;
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo info;
                info.setBpm (120.0);
                info.setTimeInSamples (song);
                info.setPpqPosition ((double) song / 24000.0);
                info.setIsPlaying (playing);
                return info;
            }
        };
        const auto kickWav = dir.getChildFile ("Kick_Link.wav"), bassWav = dir.getChildFile ("808_Link.wav");
        {
            juce::AudioBuffer<float> kick (1, 24000), bass (1, 96000);
            double turn = 0.0;
            for (int i = 0; i < 24000; ++i)
            {
                const double t = i / 48000.0;
                kick.setSample (0, i, 0.8f * (float) (std::exp (-t / 0.16) * std::sin (juce::MathConstants<double>::twoPi * turn)));
                turn += (50.0 + 130.0 * std::exp (-t / 0.018)) / 48000.0;
            }
            for (int i = 0; i < 96000; ++i)
                bass.setSample (0, i, 0.5f * (float) (std::exp (-i / 90000.0) * std::sin (juce::MathConstants<double>::twoPi * 55.0 * i / 48000.0 + 2.0)));
            writeWav (kickWav, kick, 48000.0);
            writeWav (bassWav, bass, 48000.0);
        }
        struct Hit { int at; int note; bool kick; int length; };
        // Joue les deux plugins cote a cote ; les sorties sont remises a l'heure (latence de chacun)
        auto play = [&] (SamplerProcessor& bass, SamplerProcessor& kick, const std::vector<Hit>& hits, int length, bool kickFirst, int block = 512,
                         int loopAt = 0, bool playing = true, const std::function<void()>& between = {})
        {
            SongHead head;
            head.playing = playing;
            for (auto* p : { &bass, &kick })
            {
                p->setPlayHead (&head);
                p->setRateAndBufferSizeDetails (48000.0, block);
                p->prepareToPlay (48000.0, block);
                p->updateLatency();
                p->updateLink (true);
                juce::AudioBuffer<float> b (2, block);
                juce::MidiBuffer none;
                p->processBlock (b, none);
            }
            const int extra = juce::jmax (bass.getLatencySamples(), kick.getLatencySamples()) + block;
            std::array<std::vector<float>, 2> out;
            for (int start = 0; start < length + extra; start += block)
            {
                head.song = 480000 + (loopAt > 0 ? start % loopAt : start);
                if (between != nullptr)
                    between();
                for (int k = 0; k < 2; ++k)
                {
                    const bool isKick = (k == 0) == kickFirst;
                    juce::AudioBuffer<float> b (2, block);
                    juce::MidiBuffer midi;
                    for (auto& h : hits)
                        if (h.kick == isKick)
                        {
                            if (h.at >= start && h.at < start + block)
                                midi.addEvent (juce::MidiMessage::noteOn (1, h.note, 1.0f), h.at - start);
                            if (h.at + h.length >= start && h.at + h.length < start + block)
                                midi.addEvent (juce::MidiMessage::noteOff (1, h.note), h.at + h.length - start);
                        }
                    (isKick ? kick : bass).processBlock (b, midi);
                    auto& o = out[isKick ? 1 : 0];
                    o.insert (o.end(), b.getReadPointer (0), b.getReadPointer (0) + block);
                }
            }
            for (int k = 0; k < 2; ++k)
            {
                const int late = (k == 0 ? bass : kick).getLatencySamples();
                out[(size_t) k].erase (out[(size_t) k].begin(), out[(size_t) k].begin() + late);
                out[(size_t) k].resize ((size_t) length);
            }
            bass.setPlayHead (nullptr);
            kick.setPlayHead (nullptr);
            return out;
        };
        // Accord de deux sons entre deux instants (1 : en phase, -1 : ils s'annulent)
        auto inPhase = [] (const std::vector<float>& a, const std::vector<float>& b, int from, int to)
        {
            double ab = 0.0, aa = 1.0e-12, bb = 1.0e-12;
            for (int i = from; i < to; ++i)
            {
                ab += a[(size_t) i] * b[(size_t) i];
                aa += a[(size_t) i] * a[(size_t) i];
                bb += b[(size_t) i] * b[(size_t) i];
            }
            return ab / std::sqrt (aa * bb);
        };
        auto levelOf = [] (const std::vector<float>& a, int from, int to)
        {
            float peak = 0.0f;
            for (int i = from; i < to; ++i)
                peak = juce::jmax (peak, std::abs (a[(size_t) i]));
            return peak;
        };
        auto jumpOf = [] (const std::vector<float>& a)
        {
            float jump = 0.0f;
            for (size_t i = 1; i < a.size(); ++i)
                jump = juce::jmax (jump, std::abs (a[i] - a[i - 1]));
            return jump;
        };
        auto differ = [] (const std::vector<float>& a, const std::vector<float>& b)
        {
            float worst = 0.0f;
            for (size_t i = 0; i < juce::jmin (a.size(), b.size()); ++i)
                worst = juce::jmax (worst, std::abs (a[i] - b[i]));
            return worst;
        };
        const auto wavB2 = dir.getChildFile ("Layer_B2.wav");
        writeWav (wavB2, [] { juce::AudioBuffer<float> b (1, 9600); for (int i = 0; i < 9600; ++i) b.setSample (0, i, 0.3f * (float) std::sin (i * 0.05)); return b; }(), 48000.0);

        beginTest ("Lien : B est un autre Dovaky Sampler (menu, interface, projet, annuler)");
        {
            auto kick = std::make_unique<SamplerProcessor>();
            SamplerProcessor bass;
            expect (kick->loadSampleFile (kickWav) && bass.loadSampleFile (bassWav));
            expect (LinkHub::get().others (&bass).contains (kick.get()) && ! LinkHub::get().others (&bass).contains (&bass));
            juce::AudioProcessor::TrackProperties track;
            track.name = "Kick track";
            kick->updateTrackProperties (track);
            expectEquals (kick->nameInSet(), juce::String ("Kick_Link  (Kick track)"));

            bass.setEditLayer (1);
            expect (bass.loadSampleFile (wavB2));
            setParam (bass, ids::layer, 1.0f);
            std::unique_ptr<juce::AudioProcessorEditor> made (bass.createEditor());
            auto* editor = dynamic_cast<SamplerEditor*> (made.get());
            MenuBox* type = nullptr;
            for (auto* c : editor->getChildren())
                if (auto* box = dynamic_cast<MenuBox*> (c))
                    type = box;
            expect (type != nullptr);
            editor->fillCategoryMenu();
            expectEquals (type->getItemText (0), kick->nameInSet(), "en premier dans le menu Type");
            const int kickId = type->getItemId (0);
            expect (editor->getLinkedEditor() == nullptr);
            editor->chooseCategory (kickId);
            expect (bass.isLinked() && bass.linkedSampler() == kick.get() && ! bass.isLayerOn(), "l'ancien son B ne joue plus");
            expect (editor->getLinkedEditor() != nullptr && editor->getLinkedEditor()->isVisible(), "les reglages de l'autre");
            expectEquals (type->getText(), kick->nameInSet());
            for (auto* c : editor->getChildren())
                if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "FILTER")
                    expect (! b->isVisible(), "les onglets sont ceux de l'autre");
            // Un reglage la-bas, un seul son change ; annuler agit chez lui
            kick->pollHistory (false);
            setParam (*kick, ids::transpose, 3.0f);
            kick->pollHistory (false);
            expect (kick->canUndo());
            editor->undo();
            expectWithinAbsoluteError (kick->currentSettings().transpose, 0.0f, 0.01f, "annule chez l'autre");
            // Un reglage du lien, puis un chez l'autre : annules puis retablis dans l'ordre
            auto settle = [&] { for (int k = 0; k < 4; ++k) { kick->pollHistory (false); bass.pollHistory (false); } };
            settle();
            setParam (bass, ids::linkPitch, 1.0f);
            settle();
            setParam (*kick, ids::transpose, 5.0f);
            settle();
            editor->undo();
            expect (kick->currentSettings().transpose < 0.01f && bass.linkParam (ids::linkPitch), "le dernier geste d'abord");
            settle();
            editor->undo();
            expect (! bass.linkParam (ids::linkPitch) && bass.isLinked(), "puis celui du lien");
            settle();
            editor->redo();
            expect (bass.linkParam (ids::linkPitch) && kick->currentSettings().transpose < 0.01f, "retablis dans l'ordre");
            settle();
            editor->redo();
            expectWithinAbsoluteError (kick->currentSettings().transpose, 5.0f, 0.01f);
            // B de l'autre, choisi dans son editeur : ses potards suivent
            // Grande vue, retour a A, onglet LINK
            editor->setLarge (true);
            expect (editor->getLinkedEditor()->getEnvelope().getHeight() > 300, "la grande courbe est celle de l'autre");
            editor->setLarge (false);
            editor->switchLayer (0);
            expect (editor->getLinkedEditor() == nullptr && bass.isLinkTabShown());
            bool panel = false;
            for (auto* c : editor->getChildren())
                panel = panel || (dynamic_cast<LinkPanel*> (c) != nullptr && c->isVisible());
            expect (panel, "l'onglet LINK est ouvert");
            expect (editor->getEnvelope().shownWave() == SamplerProcessor::WaveSource::otherLayer, "les deux formes d'onde");
            expect (! made->createComponentSnapshot (made->getLocalBounds()).isNull());

            // Projet : le lien revient, l'autre retrouve son identite
            bass.updateLink (true);
            juce::MemoryBlock bassState, kickState;
            bass.getStateInformation (bassState);
            kick->getStateInformation (kickState);
            const auto uid = kick->getUid();
            {
                SamplerProcessor copy;   // piste dupliquee : l'original est encore la
                copy.setStateInformation (kickState.getData(), (int) kickState.getSize());
                expect (copy.getUid() != uid, "une copie n'est pas l'original");
            }
            {
                SamplerProcessor preset;   // un preset charge dans le kick : le lien tient
                expect (preset.loadSampleFile (wavB2));
                juce::MemoryBlock other;
                preset.getStateInformation (other);
                kick->setStateInformation (other.getData(), (int) other.getSize());
                expect (bass.linkedSampler() == kick.get(), "un preset charge dans l'autre garde le lien");
                kick->setStateInformation (kickState.getData(), (int) kickState.getSize());
                kick->setStateInformation (bassState.getData(), (int) bassState.getSize());
                expect (! kick->isLinked(), "jamais relie a lui-meme");
                kick->setStateInformation (kickState.getData(), (int) kickState.getSize());
                bass.updateLink (true);
            }
            // L'autre disparait, son editeur ouvert : rien ne casse, son dernier son reste
            editor->switchLayer (1);
            expect (editor->getLinkedEditor() != nullptr);
            kick = nullptr;
            expect (editor->getLinkedEditor() == nullptr && bass.isLinked() && bass.linkedSampler() == nullptr);
            bass.updateLink (true);
            expect (bass.getLinkSound() != nullptr && bass.getLinkName().startsWith ("Kick_Link"));
            expect (! made->createComponentSnapshot (made->getLocalBounds()).isNull());
            {
                SamplerProcessor reopened;
                reopened.setStateInformation (bassState.getData(), (int) bassState.getSize());
                expect (reopened.isLinked() && reopened.linkedSampler() == nullptr, "l'autre n'est pas encore charge");
                const auto kept = reopened.getLinkSound(), was = bass.getLinkSound();
                expect (kept != nullptr && kept->wave.size() == was->wave.size());
                if (kept != nullptr)
                    expect (differ (kept->wave, was->wave) < 1.0e-3f, "le dernier son connu");
                SamplerProcessor kickAgain;
                kickAgain.setStateInformation (kickState.getData(), (int) kickState.getSize());
                expectEquals (kickAgain.getUid(), uid);
                expect (reopened.linkedSampler() == &kickAgain, "retrouve, quel que soit l'ordre de chargement");
            }
            // Un type du menu : B redevient un son d'ici, celui d'avant
            bass.pollHistory (false);
            bass.pollHistory (false);
            editor->chooseCategory (bass.getCategory() + 1);
            expect (! bass.isLinked() && bass.isLayerOn() && bass.getSampleFile() == wavB2, "le son B d'avant revient");
            // Annuler : le lien revient aussi
            bass.pollHistory (false);
            bass.pollHistory (false);
            expect (bass.canUndo());
            bass.undo();
            expect (bass.isLinked(), "annuler remet le lien");
            bass.redo();
            expect (! bass.isLinked());
        }

        beginTest ("Lien : les deux formes d'onde a la note jouee, a la meme echelle");
        {
            SamplerProcessor kick, bass;
            expect (kick.loadSampleFile (kickWav) && bass.loadSampleFile (bassWav));
            setParam (kick, ids::mode, 0.0f);
            setParam (bass, ids::mode, 1.0f);
            EnvelopeView alone (bass);
            alone.setSize (800, 300);
            const double rootSpeed = alone.computeGeometry().increment;
            bass.linkTo (&kick);
            setParam (bass, ids::linkPhase, 0.0f);
            for (const auto notes : { std::pair<int, int> { 60, 60 }, { 36, 60 }, { 43, 48 }, { 67, 55 } })
            {
                const auto out = play (bass, kick, { { 3000, notes.second, true, 20000 }, { 3000, notes.first, false, 40000 } }, 24000, true);
                bass.updateLink (true);
                const auto name = juce::String (notes.first) + " / " + juce::String (notes.second);
                EnvelopeView a (bass), b (kick);   // la vue de l'808, et celle du kick montree par lui
                b.setOwner (&bass);
                for (auto* v : { &a, &b })
                {
                    v->setSize (800, 300);
                    const bool isBass = v == &a;
                    const auto g = v->computeGeometry();
                    expectWithinAbsoluteError (g.increment / rootSpeed, std::exp2 (((isBass ? notes.first : notes.second) - 60) / 12.0), 1.0e-6, "la note jouee, " + name);
                    const auto own = v->renderedLayer (0, g, 14000.0);
                    const auto other = v->linkedWave();
                    expect (other != nullptr);
                    // Ce qui est dessine = ce qui est sorti des deux plugins, avec le meme temps
                    double worstOwn = 0.0, worstOther = 0.0;
                    for (int i = 0; i < 12000; ++i)
                    {
                        worstOwn = juce::jmax (worstOwn, std::abs ((double) own[(size_t) i] - out[isBass ? 0 : 1][(size_t) (3000 + i)]));
                        worstOther = juce::jmax (worstOther, std::abs ((double) LinkSound::valueAt (other->wave, i * other->rate / g.rate + other->pre)
                                                                      - out[isBass ? 1 : 0][(size_t) (3000 + i)]));
                    }
                    expect (worstOwn < 1.0e-3, "le son de la vue, " + name + " : " + juce::String (worstOwn));
                    expect (worstOther < 1.0e-3, "l'autre son, " + name + " : " + juce::String (worstOther));
                    v->setPitchView (true);
                    expect (! v->createComponentSnapshot (v->getLocalBounds()).isNull());
                }
            }
            // La rotation dessinee : celle de cette note ; le bouton d ecoute (la racine) n'y change rien ; le projet garde la note
            setParam (bass, ids::linkPhase, 1.0f);
            play (bass, kick, { { 3000, 60, true, 20000 }, { 3000, 41, false, 40000 } }, 12000, true);
            bass.updateLink (true);
            expectEquals (bass.shownNote(), 41);
            expectWithinAbsoluteError (bass.shownNoteDegrees(), bass.linkDegrees (41), 0.01f);
            const auto base = bass.getPlayedSample();
            const auto wanted = rotatePhase (*base, *hilbert (*base), bass.linkDegrees (41)), shown = bass.getShownSample();
            float worst = 0.0f;
            for (int i = 0; i < base->buffer.getNumSamples(); i += 7)
                worst = juce::jmax (worst, std::abs (wanted->buffer.getSample (0, i) - shown->buffer.getSample (0, i)));
            expect (worst < 1.0e-2f, "tournee pour la note jouee : " + juce::String (worst));
            kick.previewNote (72, false);
            play (bass, kick, {}, 4000, true);
            expectEquals (kick.shownNote(), 60, "l'ecoute ne compte pas");
            juce::MemoryBlock state;
            bass.getStateInformation (state);
            SamplerProcessor again;
            again.setStateInformation (state.getData(), (int) state.getSize());
            expectEquals (again.shownNote(), 41);
            // Sans lien : la racine, comme avant
            bass.unlink();
            expectWithinAbsoluteError (alone.computeGeometry().increment, rootSpeed, 1.0e-9);
        }

        beginTest ("Sidechain : forme d'onde et Align a la note jouee");
        {
            SamplerProcessor p;
            expect (p.loadSampleFile (bassWav));
            setParam (p, ids::mode, 1.0f);
            EnvelopeView view (p);
            view.setSize (800, 300);
            expect (p.enableAllBuses());
            p.setRateAndBufferSizeDetails (48000.0, 512);
            p.prepareToPlay (48000.0, 512);
            p.setWaveSource (SamplerProcessor::WaveSource::sidechain);
            {
                juce::AudioBuffer<float> silence (2, 512);
                silence.clear();
                juce::MidiBuffer none;
                p.processBlock (silence, none);   // l'hote envoie le sidechain
            }
            const double rootSpeed = view.computeGeometry().increment;
            // Le sidechain : le meme son, joue aux memes notes, tourne de 70 degres
            const auto base = p.getSample();
            const auto turned = rotatePhase (*base, *hilbert (*base), 70.0f);
            const int played[] = { 48, 53, 41, 48, 55, 43 };
            constexpr int spacing = 12000, count = 6;
            auto listen = [&] (int only)
            {
                std::vector<float> side ((size_t) (spacing * (count + 1) + 512), 0.0f);
                for (int k = 0; k < count; ++k)
                {
                    Engine engine;
                    engine.setSampleRate (48000.0);
                    engine.noteOn (only > 0 ? only : played[k], 1.0f, turned, p.settingsFor (0), 120.0);
                    juce::AudioBuffer<float> out (2, spacing);
                    out.clear();
                    engine.render (out, 0, spacing);
                    for (int i = 0; i < spacing; ++i)
                        side[(size_t) ((k + 1) * spacing + i)] += out.getSample (0, i);
                }
                juce::AudioBuffer<float> block (2, 512);
                for (int start = 0; start < spacing * (count + 1); start += 512)
                {
                    juce::MidiBuffer midi;
                    for (int i = 0; i < 512; ++i)
                    {
                        block.setSample (0, i, side[(size_t) (start + i)]);
                        block.setSample (1, i, side[(size_t) (start + i)]);
                        if (const int t = start + i; t % spacing == 0 && t > 0 && t / spacing <= count)
                        {
                            midi.addEvent (juce::MidiMessage::noteOff (1, 0), i);
                            midi.addEvent (juce::MidiMessage::noteOn (1, only > 0 ? only : played[t / spacing - 1], 1.0f), i);
                        }
                    }
                    p.processBlock (block, midi);
                    view.listenTick();
                }
            };
            for (const int only : { 41, 0 })   // toujours la meme note, loin de la racine ; puis une ligne de basse
            {
                setParam (p, ids::phase, 0.0f);
                p.updateParts();
                expect (view.alignPhase() && view.isListening());
                listen (only);
                expect (view.finishListening(), view.getAlignMessage());
                expect (view.getAlignMessage().contains ("6 notes"), view.getAlignMessage());
                expectWithinAbsoluteError (p.phaseDegrees (0), 70.0f, 3.0f, only > 0 ? "une note" : "six notes");
                expectWithinAbsoluteError (p.offsetMs (0), 0.0f, 0.03f);
                expectWithinAbsoluteError (view.computeGeometry().increment / rootSpeed, std::exp2 (((only > 0 ? only : 43) - 60) / 12.0), 1.0e-6, "dessinee a la note jouee");
            }
            p.setWaveSource (SamplerProcessor::WaveSource::own);
            expectWithinAbsoluteError (view.computeGeometry().increment, rootSpeed, 1.0e-9, "seule : la racine");
        }

        beginTest ("Lien : deux basses reliees au meme kick, chacune coupe sa queue quand elle joue");
        {
            SamplerProcessor kick, bass, idle;
            expect (kick.loadSampleFile (kickWav) && bass.loadSampleFile (bassWav) && idle.loadSampleFile (bassWav));
            for (auto* p : { &bass, &idle })
            {
                p->linkTo (&kick);
                setParam (*p, ids::linkCut, 1.0f);
                setParam (*p, ids::mode, 1.0f);
            }
            setParam (idle, ids::linkAt, 300.0f);
            const std::vector<Hit> hits { { 3000, 60, true, 24000 }, { 3000, 41, false, 24000 } };
            const auto alone = play (bass, kick, hits, 24000, true)[1];
            // Leurs fils message passent tour a tour : l'autre basse, muette, ne prend pas la place
            int turn = 0;
            const auto both = play (bass, kick, hits, 24000, true, 512, 0, true, [&] { (++turn % 2 == 0 ? bass : idle).updateLink (true); })[1];
            expectLessThan (levelOf (alone, 3000 + 6200, 24000), 1.0e-3f, "la queue du kick est coupee");
            expectLessThan (differ (alone, both), 1.0e-4f, "pareil avec l'autre basse reliee");
        }

        beginTest ("Lien : relie a un autre kick, il ne coupe plus la queue du premier");
        {
            SamplerProcessor first, second, bass;
            expect (first.loadSampleFile (kickWav) && second.loadSampleFile (kickWav) && bass.loadSampleFile (bassWav));
            const std::vector<Hit> hits { { 3000, 60, true, 24000 }, { 3000, 41, false, 24000 } };
            const auto whole = play (bass, first, hits, 24000, true)[1];
            bass.linkTo (&first);
            setParam (bass, ids::linkCut, 1.0f);
            const auto cut = play (bass, first, hits, 24000, true)[1];
            expectLessThan (levelOf (cut, 3000 + 6200, 24000), 1.0e-3f, "relie : la queue du premier est coupee");
            bass.linkTo (&second);
            expectLessThan (differ (play (bass, first, hits, 24000, true)[1], whole), 1.0e-5f, "relie ailleurs : le premier joue en entier");
            expectLessThan (levelOf (play (bass, second, hits, 24000, true)[1], 3000 + 6200, 24000), 1.0e-3f, "et le second est coupe");
            bass.unlink();
            expectLessThan (differ (play (bass, second, hits, 24000, true)[1], whole), 1.0e-5f, "delie : le second en entier");
        }

        beginTest ("Les notes jouees ne font bouger ni la vue Pitch avec le sidechain, ni un point qu'on tire");
        {
            SamplerProcessor p;
            expect (p.loadSampleFile (bassWav) && p.enableAllBuses());
            p.prepareToPlay (48000.0, 512);
            auto note = [] (SamplerProcessor& s, int n)
            {
                juce::AudioBuffer<float> b (juce::jmax (s.getTotalNumInputChannels(), s.getTotalNumOutputChannels()), 512);
                b.clear();
                juce::MidiBuffer midi;
                midi.addEvent (juce::MidiMessage::noteOn (1, n, 1.0f), 0);
                s.processBlock (b, midi);
            };
            p.setWaveSource (SamplerProcessor::WaveSource::sidechain);
            EnvelopeView view (p);
            view.setSize (800, 300);
            view.setPitchView (true);
            note (p, 60);
            const auto before = view.computeGeometry();
            note (p, 72);
            const auto after = view.computeGeometry();
            expectEquals (p.getSidechainMidi(), 72);
            expectWithinAbsoluteError (after.pitchLow, before.pitchLow, 1.0e-4f, "les notes affichees restent en place");
            expectWithinAbsoluteError (after.basePitch, before.basePitch, 1.0e-4f);
            expectWithinAbsoluteError (after.increment, before.increment, 1.0e-9);

            // Relie, vue Pitch : un point tenu pendant que les notes changent reste ou la souris l'a mis
            SamplerProcessor kick, bass;
            expect (kick.loadSampleFile (kickWav) && bass.loadSampleFile (bassWav));
            bass.linkTo (&kick);
            bass.prepareToPlay (48000.0, 512);
            auto env = Envelope::flat (0.0f);
            env.count = 2;
            env[1] = { 200.0, 5.0f, 0.0f, Envelope::Type::sharp };
            bass.setEnvelope (SamplerProcessor::Env::pitch, env);
            EnvelopeView linked (bass);
            linked.setSize (800, 300);
            linked.setPitchView (true);
            note (bass, 60);
            linked.zoomNotesBy (1.5, 150.0f);
            const auto now = juce::Time::getCurrentTime();
            const auto at = linked.handlePosition (linked.computeGeometry(), EnvelopeView::Handle::point (1));
            auto event = [&] (juce::Point<float> where)
            {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), where, juce::ModifierKeys::leftButtonModifier,
                                         1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &linked, &linked, now, at, now, 1, true);
            };
            linked.mouseDown (event (at));
            linked.mouseDrag (event (at));
            expectWithinAbsoluteError (bass.getEnvelope (SamplerProcessor::Env::pitch)[1].value, 5.0f, 0.05f);
            note (bass, 55);
            linked.mouseDrag (event (at));
            expectWithinAbsoluteError (bass.getEnvelope (SamplerProcessor::Env::pitch)[1].value, 5.0f, 0.05f, "une note jouee ne deplace pas le point");
            linked.mouseUp (event (at));
            expectEquals (linked.drawnNote(), 55, "lache : la vue suit de nouveau la note jouee");
        }

        beginTest ("Align : changer de son pendant l'ecoute l'arrete");
        {
            SamplerProcessor p;
            expect (p.loadSampleFile (bassWav) && p.enableAllBuses());
            p.setEditLayer (1);
            expect (p.loadSampleFile (kickWav));
            p.setEditLayer (0);
            p.prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> b (juce::jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), 512);
            b.clear();
            juce::MidiBuffer none;
            p.processBlock (b, none);
            p.setWaveSource (SamplerProcessor::WaveSource::sidechain);
            EnvelopeView view (p);
            view.setSize (800, 300);
            expect (view.alignPhase() && view.isListening());
            view.listenTick();
            expect (view.isListening());
            p.setEditLayer (1);
            view.listenTick();
            expect (! view.isListening(), "les notes entendues etaient pour A : B n'est pas regle avec");
        }

        beginTest ("Forme d'onde : toujours celle du son, meme change deux fois entre deux dessins");
        {
            SamplerProcessor p;
            expect (p.loadSampleFile (kickWav));
            EnvelopeView view (p);
            view.setSize (600, 240);
            auto picture = [] (EnvelopeView& v) { return v.createComponentSnapshot (v.getLocalBounds()); };
            auto turn = [&] (float degrees)
            {
                setParam (p, ids::phase, degrees);
                p.updateParts();
            };
            int wrong = 0;
            for (int i = 0; i < 12; ++i)
            {
                turn (20.0f + (float) i);
                picture (view);
                turn (100.0f);
                turn (-90.0f - (float) i);
                const auto shown = picture (view);
                EnvelopeView fresh (p);
                fresh.setSize (600, 240);
                const auto right = picture (fresh);
                bool same = true;
                for (int y = 60; y < 230 && same; ++y)
                    for (int x = 20; x < 580 && same; ++x)
                        same = shown.getPixelAt (x, y) == right.getPixelAt (x, y);
                wrong += same ? 0 : 1;
            }
            expectEquals (wrong, 0, "dessins perimes sur 12");
        }

        beginTest ("Clear : efface la courbe affichee, Amp ou Pitch, et elle seule");
        {
            using Env = SamplerProcessor::Env;
            SamplerProcessor p;
            expect (p.loadSampleFile (kickWav));
            EnvelopeView view (p);
            view.setSize (800, 300);
            juce::TextButton* clear = nullptr;
            for (auto* c : view.getChildren())
                if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "Clear")
                    clear = b;
            expect (clear != nullptr);
            auto draw = [&] { view.updateFitButton(); view.createComponentSnapshot (view.getLocalBounds()); };
            draw();
            expect (! clear->isVisible(), "rien a effacer");
            auto curve = [] (float a, float b)
            {
                auto e = Envelope::flat (a);
                e.count = 3;
                e[1] = { 40.0, b, 0.3f, Envelope::Type::smooth };
                e[2] = { 90.0, a, 0.0f, Envelope::Type::sharp };
                return e;
            };
            p.setEnvelope (Env::amp, curve (1.0f, 0.4f));
            p.setEnvelope (Env::pitch, curve (0.0f, 12.0f));
            p.pollHistory (false);
            p.pollHistory (false);
            draw();
            expect (clear->isVisible());
            clear->onClick();
            draw();
            expect (p.getEnvelope (Env::amp) == Envelope::flat (1.0f) && ! clear->isVisible(), "Amp effacee");
            expectEquals (p.getEnvelope (Env::pitch).count, 3, "Pitch intacte");
            view.setPitchView (true);
            draw();
            expect (clear->isVisible());
            for (auto* c : view.getChildren())
                expect (c == clear || ! c->isVisible() || ! c->getBounds().intersects (clear->getBounds()), "ne recouvre aucun bouton");
            p.pollHistory (false);
            p.pollHistory (false);
            clear->onClick();
            expect (p.getEnvelope (Env::pitch) == Envelope::flat (0.0f), "Pitch effacee");
            p.pollHistory (false);
            p.pollHistory (false);
            p.undo();
            expectEquals (p.getEnvelope (Env::pitch).count, 3, "annuler la remet");
        }

        beginTest ("Lien : chaque note de l'808 part en phase avec le kick");
        {
            SamplerProcessor kick, bass;
            expect (kick.loadSampleFile (kickWav) && bass.loadSampleFile (bassWav));
            setParam (kick, ids::mode, 0.0f);
            setParam (bass, ids::mode, 1.0f);
            for (const int note : { 52, 55, 57, 60, 62, 64, 67 })
            {
                const std::vector<Hit> hits { { 3000, 60, true, 20000 }, { 3000, note, false, 40000 } };
                bass.unlink();
                const auto alone = play (bass, kick, hits, 24000, true);
                bass.linkTo (&kick);
                setParam (bass, ids::linkOn, 0.0f);
                expect (differ (play (bass, kick, hits, 24000, true)[0], alone[0]) < 1.0e-6f, "lien coupe : le son d'avant");
                setParam (bass, ids::linkOn, 1.0f);
                expectEquals (bass.getLatencySamples(), 0, "aucune latence");
                const auto fitted = play (bass, kick, hits, 24000, true);
                expect (differ (fitted[1], alone[1]) < 1.0e-6f, "le kick ne change pas");
                // Mieux que toute autre rotation (une sur 15 degres)
                const double got = inPhase (fitted[0], fitted[1], 3000 + 72, 3000 + 7200);
                double best = -1.0;
                bass.unlink();
                for (int d = -180; d < 180; d += 15)
                {
                    setParam (bass, ids::phase, (float) d);
                    bass.updateParts();
                    const auto turned = play (bass, kick, hits, 24000, true);
                    const double v = inPhase (turned[0], turned[1], 3000 + 72, 3000 + 7200);
                    best = juce::jmax (best, v);
                }
                setParam (bass, ids::phase, 0.0f);
                bass.updateParts();
                expect (got > best - 0.02, "note " + juce::String (note) + " : " + juce::String (got, 3) + " contre " + juce::String (best, 3));
                expect (got > 0.02, juce::String (got));
                // (le sample part a 0,9 : le saut du tout debut est a lui)
                auto after = [&] (const std::vector<float>& a) { return jumpOf ({ a.begin() + 3001, a.end() }); };
                expect (after (fitted[0]) < after (alone[0]) + 0.012f, "sans clic : " + juce::String (after (fitted[0])) + " / " + juce::String (after (alone[0])));
            }
            // L'indicateur : jamais pire avec le lien ; la rotation se voit
            bass.linkTo (&kick);
            expect (bass.lowsWithLink (true) >= bass.lowsWithLink (false) - 0.1f,
                    juce::String (bass.lowsWithLink (true)) + " / " + juce::String (bass.lowsWithLink (false)));
            expect (std::abs (bass.linkDegrees (60)) > 1.0f && bass.getShownSample() != bass.getPlayedSample(), "la forme d'onde tournee");
            // Le kick change : la rotation suit
            const float before = bass.linkDegrees (60);
            setParam (kick, ids::phase, 180.0f);
            kick.updateParts();
            bass.updateLink (true);
            expectWithinAbsoluteError (std::abs (wrapDegrees (bass.linkDegrees (60) - before)), 180.0f, 6.0f, "le kick retourne, l'808 aussi");
        }

        beginTest ("Lien : passage de relais (kick puis 808, note tenue, boucle, hote arrete)");
        {
            SamplerProcessor kick, bass;
            expect (kick.loadSampleFile (kickWav) && bass.loadSampleFile (bassWav));
            setParam (kick, ids::mode, 0.0f);
            setParam (bass, ids::mode, 1.0f);
            const std::vector<Hit> hits { { 3000, 60, true, 20000 }, { 3000, 60, false, 70000 }, { 40100, 60, true, 20000 } };
            const auto plain = play (bass, kick, hits, 60000, true);
            bass.linkTo (&kick);
            setParam (bass, ids::linkCut, 1.0f);
            setParam (bass, ids::linkAt, 90.0f);
            setParam (bass, ids::linkFade, 30.0f);
            const auto out = play (bass, kick, hits, 60000, true);
            expect (bass.getLatencySamples() >= 512 && bass.getLatencySamples() <= 512 + 800, juce::String (bass.getLatencySamples()));
            const int from = (int) (0.075 * 48000), to = (int) (0.105 * 48000);
            double got = 1.0, best = -1.0;
            for (const int hit : { 3000, 40100 })
            {
                expect (levelOf (out[0], hit, hit + from - 10) < 1.0e-3f, "l'808 se tait pendant le kick");
                expect (levelOf (out[0], hit + to, hit + to + 2000) > 0.15f, "puis joue");
                expect (levelOf (out[1], hit + to + 10, hit + 19000) < 1.0e-4f, "et le kick est parti");
                expect (differ (std::vector<float> (out[1].begin() + hit, out[1].begin() + hit + from),
                                std::vector<float> (plain[1].begin() + hit, plain[1].begin() + hit + from)) < 1.0e-5f, "le debut du kick est intact");
                // En phase au moment du passage : la somme ne creuse pas
                got = juce::jmin (got, inPhase (out[0], plain[1], hit + from, hit + to));
            }
            setParam (bass, ids::linkPhase, 0.0f);   // le meilleur reglage a la main, sur le premier coup
            for (int d = -180; d < 180; d += 10)
            {
                setParam (bass, ids::phase, (float) d);
                bass.updateParts();
                best = juce::jmax (best, inPhase (play (bass, kick, hits, 9000, true)[0], plain[1], 3000 + from, 3000 + to));
            }
            setParam (bass, ids::phase, 0.0f);
            bass.updateParts();
            setParam (bass, ids::linkPhase, 1.0f);
            expect (got > best - 0.04 && got > 0.7, juce::String (got) + " contre " + juce::String (best));
            expect (levelOf (out[0], 30000, 39900) > 0.15f, "la note tenue joue jusqu'au coup suivant");
            expect (jumpOf (out[0]) < 0.05f, "sans clic : " + juce::String (jumpOf (out[0])));

            // Peu importe lequel des deux l'hote traite d'abord, et la taille des blocs
            for (int block : { 64, 512, 1024 })
            {
                const auto one = play (bass, kick, hits, 60000, true, block), two = play (bass, kick, hits, 60000, false, block);
                expect (differ (one[0], two[0]) < 1.0e-3f, "meme relais dans les deux ordres, bloc de " + juce::String (block) + " : " + juce::String (differ (one[0], two[0])));
                expect (differ (one[1], two[1]) < 1.0e-3f, "la queue du kick aussi : " + juce::String (differ (one[1], two[1])));
                expect (differ (one[0], out[0]) < 1.0e-3f && differ (one[1], out[1]) < 1.0e-3f, "quelle que soit la taille des blocs");
            }
            // Boucle (le temps revient en arriere) et hote arrete
            for (bool kickFirst : { true, false })
            {
                const auto looped = play (bass, kick, hits, 60000, kickFirst, 512, 512 * 64);
                expect (levelOf (looped[0], 40100, 40100 + from - 10) < 1.0e-3f, "le coup apres le retour au debut");
                // (arrete : les blocs vont plus vite que l'heure, seul le premier coup compte)
                const auto stopped = play (bass, kick, { hits[0], hits[1] }, 20000, kickFirst, 512, 0, false);
                expect (levelOf (stopped[0], 3000 + to, 3000 + to + 2000) > 0.15f, "hote arrete : l'808 revient");
            }
            // Un seul kick, sans 808 : sa queue reste entiere
            expect (differ (play (bass, kick, { hits[0] }, 24000, true)[1], plain[1]) < 1.0e-5f, "le kick seul garde sa queue");
            // La queue gardee
            setParam (bass, ids::linkTail, 0.0f);
            expect (differ (play (bass, kick, hits, 60000, true)[1], plain[1]) < 1.0e-5f, "Cut tail coupe : le kick entier");
            setParam (bass, ids::linkTail, 1.0f);
            // Seulement les graves : un son aigu passe
            setParam (bass, ids::linkLow, 1.0f);
            const auto low = play (bass, kick, hits, 60000, true);
            expect (levelOf (low[0], 3400, 3000 + from - 10) < 0.1f * levelOf (low[0], 3000 + to, 3000 + to + 2000), "les graves se taisent");
            setParam (bass, ids::transpose, 36.0f);   // 440 Hz
            const auto high = play (bass, kick, hits, 60000, true);
            expect (levelOf (high[0], 3400, 3000 + from - 10) > 0.8f * levelOf (high[0], 3000 + to, 3000 + to + 2000), "l'aigu reste");
            setParam (bass, ids::transpose, 0.0f);
            setParam (bass, ids::linkLow, 0.0f);
            // Coupe : plus de latence, tout revient
            setParam (bass, ids::linkCut, 0.0f);
            bass.updateLatency();
            expectEquals (bass.getLatencySamples(), 0);
            expect (differ (play (bass, kick, hits, 60000, true)[1], plain[1]) < 1.0e-5f);

            // La ligne du relais, tiree sur la forme d'onde
            setParam (bass, ids::linkCut, 1.0f);
            EnvelopeView view (bass);
            view.setSize (800, 300);
            const auto g = view.computeGeometry();
            const auto grip = view.handlePosition (g, { EnvelopeView::Kind::handoff, -1 });
            expect (view.handleAt ({ grip.x, g.area.getCentreY() }).kind == EnvelopeView::Kind::handoff);
            expect (! view.createComponentSnapshot (view.getLocalBounds()).isNull());
        }

        beginTest ("Lien : le relais tait aussi l'attaque d'une 808 entendue un peu avant le kick");
        {
            const auto punchWav = dir.getChildFile ("808_Punch.wav");   // un clic, puis 250 -> 55 Hz
            {
                juce::AudioBuffer<float> b (1, 96000);
                juce::Random noise (3);
                double turn = 0.0;
                for (int i = 0; i < 96000; ++i)
                {
                    const double t = i / 48000.0;
                    b.setSample (0, i, (float) (0.6 * std::exp (-t / 1.5) * std::sin (juce::MathConstants<double>::twoPi * turn)
                                                + 0.6 * std::exp (-t / 0.002) * (noise.nextDouble() * 2.0 - 1.0)));
                    turn += (55.0 + 195.0 * std::exp (-t / 0.03)) / 48000.0;
                }
                writeWav (punchWav, b, 48000.0);
            }
            const int from = (int) (0.075 * 48000), to = (int) (0.105 * 48000);
            // offset : l'Offset de l'808 (ms) ; early : sa note jouee avant celle du kick (echantillons)
            for (const auto& [offset, early] : { std::pair<float, int> { 0.0f, 0 }, { -1.0f, 0 }, { -4.0f, 0 }, { -15.0f, 0 }, { -50.0f, 0 },
                                                 { 0.0f, 96 }, { 0.0f, 480 }, { -15.0f, 480 }, { -15.0f, -240 }, { 10.0f, 0 } })
                for (const auto& [block, kickFirst] : { std::pair<int, bool> { 64, false }, { 512, true }, { 512, false } })
                    {
                        SamplerProcessor kick, bass;
                        expect (kick.loadSampleFile (kickWav) && bass.loadSampleFile (punchWav));
                        setParam (bass, ids::mode, 1.0f);
                        setParam (bass, ids::offset, offset);
                        // Une note tenue, puis le kick et une nouvelle note
                        const std::vector<Hit> hits { { 1000, 60, false, 9000 }, { 14400, 60, true, 20000 }, { 14400 - early, 60, false, 20000 } };
                        bass.linkTo (&kick);
                        setParam (bass, ids::linkCut, 1.0f);
                        const auto out = play (bass, kick, hits, 30000, kickFirst, block)[0];
                        const juce::String what = "Offset " + juce::String (offset) + ", " + juce::String (early) + " avant, bloc " + juce::String (block);
                        expect (levelOf (out, 11000, 14400 + from - 10) < 1.0e-3f, "rien avant le relais : " + what);
                        expect (levelOf (out, 14400 + to, 14400 + to + 2000) > 0.15f, "puis l'808 : " + what);
                        expect (levelOf (out, 3000, 6000) > 0.15f, "la note sans kick joue : " + what);
                    }
            // Une note nettement avant le kick garde son attaque ; coupee par le kick, sans clic
            SamplerProcessor kick, bass;
            expect (kick.loadSampleFile (kickWav) && bass.loadSampleFile (bassWav));
            setParam (bass, ids::mode, 1.0f);
            bass.linkTo (&kick);
            setParam (bass, ids::linkCut, 1.0f);
            const auto out = play (bass, kick, { { 14400, 60, true, 20000 }, { 14400 - 2400, 60, false, 20000 } }, 30000, true)[0];
            expect (levelOf (out, 12000, 14200) > 0.15f, "50 ms avant : elle s'entend");
            expect (levelOf (out, 14400, 14400 + from - 10) < 1.0e-3f);
            const float jump = jumpOf (std::vector<float> (out.begin() + 12200, out.end()));   // (sans son propre depart)
            expect (jump < 0.05f, "sans clic : " + juce::String (jump));
        }

        beginTest ("Lien : l'808 suit la descente du kick, Tune accorde le kick");
        {
            SamplerProcessor kick, bass;
            expect (kick.loadSampleFile (kickWav) && bass.loadSampleFile (bassWav));
            setParam (kick, ids::mode, 0.0f);
            setParam (bass, ids::mode, 1.0f);
            // Frequence entre deux passages a zero autour d'un instant
            auto hertz = [] (const std::vector<float>& a, int at)
            {
                std::vector<double> crossings;
                for (int i = juce::jmax (1, at - 1200); i < at + 1200; ++i)
                    if (a[(size_t) i - 1] <= 0.0f && a[(size_t) i] > 0.0f)
                        crossings.push_back (i - (double) a[(size_t) i] / (a[(size_t) i] - a[(size_t) i - 1]));
                double best = 0.0, distance = 1.0e9;
                for (size_t i = 1; i < crossings.size(); ++i)
                    if (const double d = std::abs (0.5 * (crossings[i] + crossings[i - 1]) - at); d < distance)
                    {
                        distance = d;
                        best = 48000.0 / (crossings[i] - crossings[i - 1]);
                    }
                return best;
            };
            const std::vector<Hit> hits { { 3000, 60, true, 20000 }, { 3000, 60, false, 40000 } };
            bass.linkTo (&kick);
            const auto sound = bass.getLinkSound();
            expect (sound != nullptr && sound->notes != nullptr, "la hauteur du kick est nette");
            if (sound != nullptr && sound->notes != nullptr)
            {
                expectWithinAbsoluteError (sound->notes->settled, 31.35f, 0.6f, "50 Hz");
                for (size_t i = 1; i < sound->notes->notes.size(); ++i)
                    expect (sound->notes->notes[i] <= sound->notes->notes[i - 1] + 1.0e-4f, "ne fait que descendre");
            }
            const auto flat = play (bass, kick, hits, 30000, true);
            setParam (bass, ids::linkPitch, 1.0f);
            const auto dropped = play (bass, kick, hits, 30000, true);
            const int early = 3000 + 700;   // 15 ms
            logMessage ("15 ms : kick " + juce::String (hertz (flat[1], early), 1) + " Hz, 808 " + juce::String (hertz (flat[0], early), 1) + " -> "
                        + juce::String (hertz (dropped[0], early), 1) + " Hz");
            expect (std::abs (12.0 * std::log2 (hertz (dropped[0], early) / hertz (flat[1], early))) < 2.5, "a la hauteur du kick");
            expectWithinAbsoluteError (hertz (dropped[0], 3000 + 12000), 55.0, 0.3, "puis a sa note");
            expect (inPhase (dropped[0], dropped[1], 3072, 3000 + 3000) > inPhase (flat[0], flat[1], 3072, 3000 + 3000) + 0.1,
                    "en phase pendant la descente : " + juce::String (inPhase (flat[0], flat[1], 3072, 6000)) + " -> " + juce::String (inPhase (dropped[0], dropped[1], 3072, 6000)));
            expect (jumpOf ({ dropped[0].begin() + 3001, dropped[0].end() }) < 0.02f, "sans clic : " + juce::String (jumpOf ({ dropped[0].begin() + 3001, dropped[0].end() })));
            setParam (bass, ids::linkAmount, 0.0f);
            expect (differ (play (bass, kick, hits, 30000, true)[0], flat[0]) < 1.0e-6f, "Amount a 0 : rien");
            setParam (bass, ids::linkAmount, 100.0f);
            EnvelopeView view (bass);
            view.setSize (800, 300);
            view.setPitchView (true);
            expect (! view.createComponentSnapshot (view.getLocalBounds()).isNull());

            // Tune : la fin du kick a la note de l'808 (55 Hz) ; l'808 joue do3 -> son dernier la
            kick.pollHistory (false);
            kick.pollHistory (false);
            expect (bass.tuneLinked());
            kick.pollHistory (false);
            kick.pollHistory (false);
            expectWithinAbsoluteError (bass.getLinkSound()->notes->settled, 33.0f, 0.3f);
            const auto tuned = play (bass, kick, hits, 30000, true);
            expectWithinAbsoluteError (hertz (tuned[1], 3000 + 9000), 55.0, 1.2, "le kick finit sur 55 Hz");
            expect (kick.canUndo(), "annulable chez lui");
        }

        dir.deleteRecursively();
    }
};

static SamplerTests samplerTests;
static SamplerLinkTests samplerLinkTests;

//==============================================================================
/** Comme dans un vrai logiciel : un fil audio joue pendant que le fil message change tout, au hasard (graine fixe).
    Rien ne doit planter, ni sortir de son aberrant, ni rester en l'air, ni se perdre dans le projet.
    A lancer aussi avec -fsanitize=address et -fsanitize=thread. */
struct StressTests : public juce::UnitTest
{
    StressTests() : juce::UnitTest ("Resistance : reglages au hasard pendant la lecture") {}

    /** Fait tourner play sur son propre fil le temps de work. */
    template <typename Play, typename Work>
    static void together (Play play, Work work)
    {
        std::atomic<bool> stop { false };
        std::atomic<int> blocks { 0 };
        std::thread audio ([&]
        {
            while (! stop.load())
            {
                play();
                ++blocks;
                std::this_thread::sleep_for (std::chrono::microseconds (200));
            }
        });
        work();
        while (blocks.load() < 200)
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        stop = true;
        audio.join();
    }

    static bool isSane (const juce::AudioBuffer<float>& b)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                if (! std::isfinite (b.getSample (ch, i)) || std::abs (b.getSample (ch, i)) > 1.0e4f)
                    return false;
        return true;
    }

    struct SharedHead : public juce::AudioPlayHead
    {
        juce::int64 song = 0;
        double bpm = 120.0;
        bool playing = true;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (bpm);
            info.setTimeInSamples (song);
            info.setPpqPosition ((double) song / 48000.0 * bpm / 60.0);
            info.setIsPlaying (playing);
            return info;
        }
        /** Avance ; parfois un saut, un arret, un autre tempo. */
        void move (int numSamples, juce::Random& r)
        {
            song += numSamples;
            if (r.nextInt (40) == 0) song = r.nextInt (400000);
            if (r.nextInt (60) == 0) playing = ! playing;
            if (r.nextInt (80) == 0) bpm = 60.0 + r.nextInt (120);
        }
    };

    static void anyParameter (juce::AudioProcessor& p, juce::Random& r)
    {
        const auto& all = p.getParameters();
        auto* param = all[r.nextInt (all.size())];
        const float v = r.nextInt (4) == 0 ? (float) r.nextInt (2) : r.nextFloat();
        param->setValueNotifyingHost (v);
    }

    static sampler::Envelope anyEnvelope (juce::Random& r, float low, float high)
    {
        auto e = sampler::Envelope::flat (low + r.nextFloat() * (high - low));
        for (int n = r.nextInt (6); --n >= 0;)
            e.insert (r.nextFloat() * (r.nextBool() ? 40.0 : 800.0), low + r.nextFloat() * (high - low));
        e.loop = e.count > 2 && r.nextInt (4) == 0;
        return e;
    }

    void runTest() override
    {
        using namespace sampler;
        const auto dir = juce::File::createTempFile ("dovaky-stress");
        dir.createDirectory();
        juce::Array<juce::File> sounds;
        for (const int length : { 1, 7, 700, 9600, 48000, 120000 })
            for (const double rate : { 44100.0, 96000.0 })
            {
                juce::AudioBuffer<float> b (length == 9600 ? 2 : 1, length);
                for (int ch = 0; ch < b.getNumChannels(); ++ch)
                    for (int i = 0; i < length; ++i)
                        b.setSample (ch, i, 0.7f * (float) (std::exp (-i / (0.4 * length + 1.0)) * std::sin (0.012 * i + 9.0 * (1.0 - std::exp (-i / 900.0)) + ch)));
                sounds.add (dir.getChildFile ("Kick_" + juce::String (length) + "_" + juce::String ((int) rate) + ".wav"));
                writeWav (sounds.getReference (sounds.size() - 1), b, rate);
            }
        auto anySound = [&] (juce::Random& r) { return sounds[r.nextInt (sounds.size())]; };

        beginTest ("Dovaky Sampler : trois samplers relies, avec le sidechain");
        {
            std::array<SamplerProcessor, 3> samplers;   // deux basses, un kick
            SharedHead head;
            for (auto& p : samplers)
            {
                expect (p.enableAllBuses());
                p.setPlayHead (&head);
                p.setRateAndBufferSizeDetails (48000.0, 512);
                p.prepareToPlay (48000.0, 512);
                expect (p.loadSampleFile (sounds[8]));
            }
            samplers[0].linkTo (&samplers[2]);
            samplers[1].linkTo (&samplers[2]);
            std::atomic<bool> sane { true };
            juce::Random notes (11), r (12);
            juce::AudioBuffer<float> buffer (2, 512);
            juce::MidiBuffer midi;
            juce::MemoryBlock state;
            together ([&]
            {
                const int n = 1 + notes.nextInt (512);
                buffer.setSize (2, n, false, false, true);
                for (auto& p : samplers)
                {
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < n; ++i)
                            buffer.setSample (ch, i, notes.nextFloat() - 0.5f);
                    midi.clear();
                    for (int e = notes.nextInt (4); --e >= 0;)
                    {
                        const int note = 24 + notes.nextInt (72);
                        midi.addEvent (notes.nextBool() ? juce::MidiMessage::noteOn (1, note, notes.nextFloat()) : juce::MidiMessage::noteOff (1, note), notes.nextInt (n));
                    }
                    p.processBlock (buffer, midi);
                    if (! isSane (buffer))
                        sane = false;
                }
                head.move (n, notes);
            },
            [&]
            {
                EnvelopeView view (samplers[0]);
                view.setSize (700, 260);
                for (int step = 0; step < 500; ++step)
                {
                    auto& p = samplers[(size_t) r.nextInt (3)];
                    const int layer = r.nextInt (2);
                    switch (r.nextInt (14))
                    {
                        case 0: expect (p.loadSampleFile (anySound (r))); break;
                        case 1: p.setEnvelope (SamplerProcessor::Env::amp, anyEnvelope (r, 0.0f, 1.0f)); break;
                        case 2: p.setEnvelope (SamplerProcessor::Env::pitch, anyEnvelope (r, -48.0f, 48.0f)); break;
                        case 3: p.linkTo (&samplers[(size_t) r.nextInt (3)]); break;
                        case 4: p.unlink(); break;
                        case 5: p.previewNote (30 + r.nextInt (50)); break;
                        case 6: p.getStateInformation (state); break;
                        case 7: if (state.getSize() > 0) p.setStateInformation (state.getData(), (int) state.getSize()); break;
                        case 8: p.undo(); break;
                        case 9: p.redo(); break;
                        case 10: if (p.hasLayerSound (layer) || p.isLinked()) p.setEditLayer (layer); break;
                        case 11: p.tuneLinked(); break;
                        case 12: samplers[0].setWaveSource ((SamplerProcessor::WaveSource) r.nextInt (3)); view.setPitchView (r.nextBool()); break;
                        default: for (int k = 0; k < 4; ++k) anyParameter (p, r);
                    }
                    for (auto& q : samplers)
                    {
                        q.updateParts();
                        q.updateLink();
                        q.updateLatency();
                        q.pollHistory (false);
                    }
                    if (step % 8 == 0)
                        expect (! view.createComponentSnapshot (view.getLocalBounds()).isNull());
                    if (step % 50 == 25)
                        view.alignPhase();
                    view.listenTick();
                }
            });
            expect (sane.load(), "son aberrant");

            // Tout arreter : le silence, vraiment (aucune note qui reste)
            for (auto& p : samplers)
            {
                float peak = 1.0f;
                for (int k = 0; k < 200; ++k)
                {
                    buffer.setSize (2, 512, false, false, true);
                    buffer.clear();
                    midi.clear();
                    if (k == 0)
                        midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
                    p.processBlock (buffer, midi);
                    peak = buffer.getMagnitude (0, 512);
                }
                expectEquals (peak, 0.0f, "silence apres All Notes Off");
                p.setPlayHead (nullptr);
            }
        }

        beginTest ("Dovaky Sampler : le projet rouvert sonne pareil, quels que soient les reglages");
        {
            juce::Random r (21);
            for (int round = 0; round < 25; ++round)
            {
                SamplerProcessor p, again;
                expect (p.loadSampleFile (anySound (r)));
                for (int k = 0; k < 30; ++k)
                    anyParameter (p, r);
                p.setEnvelope (SamplerProcessor::Env::amp, anyEnvelope (r, 0.0f, 1.0f));
                p.setEnvelope (SamplerProcessor::Env::pitch, anyEnvelope (r, -48.0f, 48.0f));
                p.setFollowingPitch (r.nextBool());
                p.setZeroSnap (r.nextBool());
                juce::MemoryBlock state;
                p.getStateInformation (state);
                again.setStateInformation (state.getData(), (int) state.getSize());
                for (int k = 0; k < p.getParameters().size(); ++k)
                    {
                    // Un bouton garde la valeur recue (0.7) mais vaut 0 ou 1 : on compare ce qu'il vaut
                    auto value = [k] (SamplerProcessor& q) { return dynamic_cast<juce::RangedAudioParameter*> (q.getParameters()[k])->convertFrom0to1 (q.getParameters()[k]->getValue()); };
                    const float expected = value (p);
                    expectWithinAbsoluteError (value (again), expected, 1.0e-4f * juce::jmax (1.0f, std::abs (expected)), p.getParameters()[k]->getName (60));
                }
                std::array<juce::AudioBuffer<float>, 2> out;
                for (int k = 0; k < 2; ++k)
                {
                    auto& q = k == 0 ? p : again;
                    auto& o = out[(size_t) k];
                    q.updateParts();
                    q.setRateAndBufferSizeDetails (48000.0, 9600);
                    q.prepareToPlay (48000.0, 9600);
                    o.setSize (2, 9600);
                    juce::MidiBuffer midi;
                    midi.addEvent (juce::MidiMessage::noteOn (1, 57, 0.8f), 100);
                    midi.addEvent (juce::MidiMessage::noteOff (1, 57), 6000);
                    q.processBlock (o, midi);
                }
                float worst = 0.0f;
                for (int i = 0; i < 9600; ++i)
                    worst = juce::jmax (worst, std::abs (out[0].getSample (0, i) - out[1].getSample (0, i)));
                expect (worst < 2.0e-3f * juce::jmax (1.0f, out[0].getMagnitude (0, 9600)), "tour " + juce::String (round) + " : " + juce::String (worst));
            }
        }

        beginTest ("Dovaky Sampler : un preset d'avant certains reglages ne garde pas ceux d'ici");
        {
            SamplerProcessor old, here;
            expect (old.loadSampleFile (sounds[8]) && here.loadSampleFile (sounds[8]));
            juce::MemoryBlock state;
            old.getStateInformation (state);
            auto tree = juce::ValueTree::readFromData (state.getData(), state.getSize());
            auto params = tree.getChildWithName (old.apvts.state.getType());
            const auto lost = paramId (ids::phase, 0);
            params.removeChild (params.getChildWithProperty ("id", lost), nullptr);
            juce::MemoryOutputStream out;
            tree.writeToStream (out);
            auto* param = here.apvts.getParameter (lost);
            param->setValueNotifyingHost (param->convertTo0to1 (90.0f));
            here.setStateInformation (out.getData(), (int) out.getDataSize());
            expectWithinAbsoluteError (here.phaseDegrees (0), 0.0f, 1.0e-3f);
        }

        beginTest ("Dovaky Beat et Dovaky FX");
        {
            DovakyBeatProcessor beat;
            fxp::FxProcessor fx;
            SharedHead head;
            for (auto* p : { (juce::AudioProcessor*) &beat, (juce::AudioProcessor*) &fx })
            {
                p->setPlayHead (&head);
                p->setRateAndBufferSizeDetails (48000.0, 512);
                p->prepareToPlay (48000.0, 512);
            }
            std::atomic<bool> sane { true };
            juce::Random blocks (31), r (32);
            juce::AudioBuffer<float> buffer (2, 512);
            juce::MidiBuffer midi;
            juce::MemoryBlock beatState, fxState;
            together ([&]
            {
                const int n = 1 + blocks.nextInt (512);
                buffer.setSize (2, n, false, false, true);
                midi.clear();
                if (blocks.nextInt (5) == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 36 + blocks.nextInt (8), 0.9f), blocks.nextInt (n));
                beat.processBlock (buffer, midi);
                sane = sane && isSane (buffer);
                fx.processBlock (buffer, midi);
                sane = sane && isSane (buffer);
                head.move (n, blocks);
            },
            [&]
            {
                for (int step = 0; step < 400; ++step)
                {
                    const int lane = r.nextInt (numLanes), track = r.nextInt (fxp::numTracks);
                    switch (r.nextInt (14))
                    {
                        case 0: expect (beat.loadSample (lane, anySound (r))); break;
                        case 1: expect (fx.loadSound (track, anySound (r))); break;
                        case 2: beat.setLaneMode (lane, r.nextInt (numLaneModes)); break;
                        case 3: beat.randomizePattern(); break;
                        case 4: beat.getStateInformation (beatState); fx.getStateInformation (fxState); break;
                        case 5: if (beatState.getSize() > 0) beat.setStateInformation (beatState.getData(), (int) beatState.getSize()); break;
                        case 6: if (fxState.getSize() > 0) fx.setStateInformation (fxState.getData(), (int) fxState.getSize()); break;
                        case 7: beat.undo(); fx.redo(); break;
                        case 8: beat.redo(); fx.undo(); break;
                        case 9: beat.preview (lane); fx.preview (track); beat.previewNote (lane, 40 + r.nextInt (40)); break;
                        case 10: fx.setPosition (track, r.nextInt (64) * 0.25); fx.stopPreview (track); break;
                        case 11:
                        {
                            MidiClip::Ptr clip = new MidiClip();
                            clip->lengthBeats = 4.0 * (1 + r.nextInt (3));
                            for (int k = r.nextInt (12); --k >= 0;)
                                clip->notes.push_back ({ r.nextFloat() * 4.0, 0.05 + r.nextFloat(), 36 + r.nextInt (40), 1 + r.nextInt (127) });
                            beat.setMidiClip (lane, clip);
                            break;
                        }
                        default: anyParameter (beat, r); anyParameter (fx, r);
                    }
                    beat.pollHistory (false);
                    fx.pollHistory (false);
                    fx.pollStretch();
                }
            });
            expect (sane.load(), "son aberrant");
            beat.setPlayHead (nullptr);
            fx.setPlayHead (nullptr);
        }
        dir.deleteRecursively();
    }
};

static StressTests stressTests;

enum class SnapshotView { main, library, shape, styles, colours, settings, midi, sound, soundLoop };

/** Styles d'une bibliotheque Splice typique (kicks), pour la capture du panneau des styles. */
static std::vector<SampleDatabase::StyleFamilyCount> sampleStyleFamilies()
{
    const std::vector<std::pair<juce::String, int>> styles = {
        { "tech house", 412 }, { "house", 388 }, { "techno", 301 }, { "deep house", 164 }, { "afro house", 122 },
        { "melodic techno", 97 }, { "minimal techno", 61 }, { "uk garage", 58 }, { "amapiano", 44 }, { "hard techno", 39 },
        { "nu disco", 31 }, { "bass house", 28 }, { "progressive house", 22 }, { "trap", 356 }, { "hip hop", 298 },
        { "drill", 87 }, { "boom bap", 66 }, { "lo-fi hip hop", 59 }, { "r&b", 41 }, { "reggaeton", 35 }, { "future bass", 29 },
        { "pop", 143 }, { "edm", 121 }, { "afropop & afrobeats", 76 }, { "future house", 48 }, { "trance", 33 },
        { "drum and bass", 131 }, { "dubstep", 84 }, { "breakbeat", 47 }, { "jungle", 25 }, { "ambient", 38 },
        { "synthwave", 27 }, { "downtempo", 24 }, { "funk", 19 }, { "rock", 15 }, { "cinematic", 21 } };
    std::vector<SampleDatabase::StyleFamilyCount> result;
    for (auto& family : styleFamilies())
    {
        SampleDatabase::StyleFamilyCount f;
        f.family = family;
        for (auto& st : styles)
            if (styleFamily (st.first) == family)
            {
                f.styles.push_back (st);
                f.count += st.second;
            }
        if (f.count > 0)
            result.push_back (f);
    }
    return result;
}

static int snapshot (const juce::File& png, SnapshotView view, bool classic = false)
{
    const auto dir = juce::File::createTempFile ("dovaky-snap");
    dir.createDirectory();
    DovakyBeatProcessor proc;
    const char* names[] = { "TE_Kick_Hard_01.wav", "HandClap_Tight_04.wav", "KSHMR_HH_Closed_12.wav",
                            "OpenHat_Sizzle_03.wav", "Snare_Crack_07.wav", "Conga_Hi_02.wav", "Reese_Bass_F.wav" };
    static_assert (numLanes == 7, "un nom de son par piste");
    for (int l = 0; l < numLanes; ++l)
    {
        const double decays[] = { 5.5, 18.0, 45.0, 7.0, 14.0, 22.0, 2.5 };
        const double lengths[] = { 0.6, 0.35, 0.12, 0.6, 0.4, 0.25, 0.8 };
        proc.loadSample (l, writeSyntheticHit (dir, names[l], l == 0 || l == numLanes - 1, decays[l], lengths[l]));
    }
    {
        // Piste 6 en mode loop : une boucle de batterie synthetique de 4 mesures, 1er 1/16 de chaque temps mute
        const int rate = 44100, length = rate * 8;   // 4 mesures a 120 BPM, plus longue que le motif d'une mesure
        juce::AudioBuffer<float> loop (1, length);
        loop.clear();
        juce::Random noise (3);
        for (int i = 0; i < length; ++i)
        {
            const double t = i / (double) rate, beat = std::fmod (t * 2.0, 1.0) / 2.0, sixteenth = std::fmod (t * 8.0, 1.0) / 8.0;
            const double kick = std::exp (-beat * 14.0) * std::sin (juce::MathConstants<double>::twoPi * (50.0 * t + 90.0 * std::exp (-beat * 30.0) / 30.0));
            const double hat = std::exp (-sixteenth * 90.0) * (noise.nextFloat() * 2.0 - 1.0) * (std::fmod (t * 4.0, 1.0) >= 0.5 ? 0.6 : 0.3);
            loop.setSample (0, i, (float) (0.8 * kick + hat));
        }
        const auto file = dir.getChildFile ("Full_Drum_Loop_120bpm.wav");
        writeWav (file, loop, (double) rate);
        proc.setCategory (5, catDrums);
        proc.setLoopMode (5, true);
        proc.loadSample (5, file);
        for (int step = 0; step < 64; step += 4)
            proc.setLoopStep (5, step, false);
    }
    {
        // Piste 7 en mode MIDI : une ligne de basse de 4 mesures (plus longue que le motif d'une mesure)
        juce::String notes;
        const int roots[] = { 41, 41, 44, 39 };
        for (int bar = 0; bar < 4; ++bar)
            for (int k = 0; k < 8; ++k)
            {
                if (k == 3 || (bar == 3 && k >= 6))
                    continue;
                const int note = roots[bar] + (k == 5 ? 12 : k == 7 ? 7 : 0);
                notes << juce::String (bar * 4 + k * 0.5) << ":" << (k == 0 ? "0.75" : "0.4") << ":" << note << ":" << (k % 2 == 0 ? 120 : 90) << ";";
            }
        proc.setMidiClip (6, MidiClip::fromString (notes, "Reese Bassline", 16.0), dir.getChildFile ("Reese Bassline.mid"));
        proc.setLaneMode (6, modeMidi);
    }
    proc.setStatus ({});   // bibliotheque vide dans la capture : pas de message "aucune loop"
    juce::Random r (7);
    auto pattern = defaultPattern();
    pattern[3] = randomLane (catOpenHat, r);
    // Ghost notes : hats fermes sur chaque 1/16 a velocites variees, une ghost note de snare
    for (int s = 0; s < stepsPerBar; ++s)
        pattern[2][(size_t) s] = s % 4 == 2 ? (uint8_t) 127 : (uint8_t) (s % 2 == 1 ? 48 : 79);
    pattern[4][7] = 40;
    pattern[4][12] = stepOn;
    proc.setPattern (pattern);
    proc.setLocked (2, true);
    proc.setSamePack (0, true);
    proc.setTuned (0, true);
    proc.setFilter (1, "punchy");
    proc.setStyle (0, "tech house|techno");   // plusieurs styles (OU) : le selecteur affiche leurs noms
    proc.setStyle (6, familyFilter ("Bass Music"));
    for (auto [id, value] : { std::pair<const char*, float> { "l1_len", 3.0f }, { "l1_fade", 30.0f }, { "l1_start", 8.0f }, { "l1_fcurve", -100.0f },
                              { "key", 20.0f } })
    {
        auto* param = proc.apvts.getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    // Vue compacte (par defaut) ou classique ; le reglage de la machine est remis comme avant
    const bool wasCompact = proc.isCompactView();
    proc.setCompactView (! classic);
    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    proc.setCompactView (wasCompact);
    if (auto* e = dynamic_cast<DovakyBeatEditor*> (editor.get()))
    {
        if (view == SnapshotView::sound)
            e->openSoundPanel (0);
        else if (view == SnapshotView::soundLoop)
            e->openSoundPanel (5);
        else if (view == SnapshotView::library)
            e->openLibrary();
        else if (view == SnapshotView::shape)
            e->openShapeEditor (0);
        else if (view == SnapshotView::settings)
            e->openSettings();
        else if (view == SnapshotView::midi)
            e->openMidiEditor (6);
    }
    juce::Image image (juce::Image::ARGB, editor->getWidth() * 2, editor->getHeight() * 2, true);
    {
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (2.0f));
        editor->paintEntireComponent (g, true);
        if (view == SnapshotView::colours)
        {
            // Settings > Track colours, ouvert sous le bouton Settings
            g.fillAll (juce::Colours::black.withAlpha (0.35f));
            juce::PropertiesFile::Options options;
            options.applicationName = "snapshot";
            juce::PropertiesFile settings (dir.getChildFile ("colours.settings"), options);
            TypeColoursPanel panel (settings, catSnare);
            panel.setTopLeftPosition (editor->getWidth() - panel.getWidth() - 20, 64);
            g.setColour (colours::panel);
            g.fillRoundedRectangle (panel.getBounds().toFloat().expanded (6.0f), 12.0f);
            g.setColour (colours::panelLight);
            g.drawRoundedRectangle (panel.getBounds().toFloat().expanded (6.0f), 12.0f, 1.0f);
            g.reduceClipRegion (panel.getBounds());
            g.setOrigin (panel.getPosition());
            panel.paintEntireComponent (g, true);
        }
        if (view == SnapshotView::styles)
        {
            // Le panneau des styles ouvert sous le menu de style de la piste Kick
            g.fillAll (juce::Colours::black.withAlpha (0.35f));
            StylePicker picker (sampleStyleFamilies(), 3512, "tech house|techno|afro house", categoryColour (catKick), fr ("Style  \xc2\xb7  Kick"));
            picker.setTopLeftPosition (150, 140);
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillRoundedRectangle (picker.getBounds().toFloat().expanded (6.0f).translated (0.0f, 6.0f), 14.0f);
            g.reduceClipRegion (picker.getBounds());
            g.setOrigin (picker.getPosition());
            picker.paintEntireComponent (g, true);
        }
    }
    juce::PNGImageFormat format;
    png.deleteFile();
    juce::FileOutputStream out (png);
    const bool ok = format.writeImageToStream (image, out);
    editor.reset();
    dir.deleteRecursively();
    return ok ? 0 : 1;
}

/** --snapshot-link fichier.png : un 808 relie a un kick, onglet LINK ; --snapshot-link-b : B, les reglages du kick ;
    --snapshot-link-pitch : la vue Pitch ; --snapshot-link-low : un 808 enregistre a 220 Hz, joue deux octaves plus bas. */
static int snapshotLink (const juce::File& png, const juce::String& mode)
{
    const auto dir = juce::File::createTempFile ("dovaky-link-snap");
    dir.createDirectory();
    juce::AudioBuffer<float> kick (1, 20000), bass (1, 72000);
    double turn = 0.0;
    for (int i = 0; i < kick.getNumSamples(); ++i)
    {
        const double t = i / 48000.0;
        kick.setSample (0, i, 0.85f * (float) (std::exp (-t / 0.14) * std::sin (juce::MathConstants<double>::twoPi * turn)));
        turn += (50.0 + 170.0 * std::exp (-t / 0.02)) / 48000.0;
    }
    for (int i = 0; i < bass.getNumSamples(); ++i)
        bass.setSample (0, i, 0.6f * (float) (std::exp (-i / 60000.0) * std::sin (juce::MathConstants<double>::twoPi * (mode.endsWith ("-low") ? 220.0 : 55.0) * i / 48000.0 + 2.0)));
    writeWav (dir.getChildFile ("Kick_Punch_01.wav"), kick, 48000.0);
    writeWav (dir.getChildFile ("808_Deep_A.wav"), bass, 48000.0);
    sampler::SamplerProcessor kickProc, bassProc;
    kickProc.loadSampleFile (dir.getChildFile ("Kick_Punch_01.wav"));
    bassProc.setCategory (cat808);
    bassProc.loadSampleFile (dir.getChildFile ("808_Deep_A.wav"));
    juce::AudioProcessor::TrackProperties track;
    track.name = "Kick";
    kickProc.updateTrackProperties (track);
    bassProc.linkTo (&kickProc);
    for (auto [id, value] : { std::pair<const char*, float> { sampler::ids::linkCut, 1.0f }, { sampler::ids::linkPitch, 1.0f } })
        bassProc.apvts.getParameter (id)->setValueNotifyingHost (value);
    if (mode.endsWith ("-pitch"))
        bassProc.apvts.getParameter (sampler::ids::linkCut)->setValueNotifyingHost (0.0f);
    if (mode.endsWith ("-b"))
        bassProc.setEditLayer (1);
    std::unique_ptr<juce::AudioProcessorEditor> editor (bassProc.createEditor());
    if (auto* ed = dynamic_cast<sampler::SamplerEditor*> (editor.get()))
    {
        if (mode.endsWith ("-low"))
        {
            bassProc.previewNote (36);
            bassProc.setRateAndBufferSizeDetails (48000.0, 512);
            bassProc.prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> b (2, 512);
            juce::MidiBuffer none;
            bassProc.processBlock (b, none);
        }
        bassProc.updateLink (true);
        ed->getEnvelope().setPitchView (mode.endsWith ("-pitch"));
        if (! mode.endsWith ("-b"))
        {
            ed->getEnvelope().createComponentSnapshot (ed->getEnvelope().getLocalBounds());
            ed->getEnvelope().zoomBy (mode.endsWith ("-pitch") ? 5.0f : 4.0f, 0.0f);
        }
        ed->refreshAll();
    }
    juce::Image image (juce::Image::ARGB, editor->getWidth() * 2, editor->getHeight() * 2, true);
    {
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (2.0f));
        editor->paintEntireComponent (g, true);
    }
    juce::PNGImageFormat format;
    png.deleteFile();
    juce::FileOutputStream out (png);
    const bool ok = format.writeImageToStream (image, out);
    editor.reset();
    dir.deleteRecursively();
    return ok ? 0 : 1;
}

/** --snapshot-sampler fichier.png : l'interface du Dovaky Sampler avec une basse et une enveloppe reglee.
    --snapshot-sampler-pitch : la vue Pitch (hauteur du sample et enveloppe de hauteur).
    --snapshot-sampler-wave : la forme d'onde de B sous l'enveloppe de A ; --snapshot-sampler-phase : et A tourne de 90 degres. */
static int snapshotSampler (const juce::File& png, bool pitchView = false, bool otherWave = false, float rotation = 0.0f,
                            bool settings = false, bool sidechain = false, bool large = false)
{
    const auto dir = juce::File::createTempFile ("dovaky-sampler-snap");
    dir.createDirectory();
    const double rate = 44100.0;
    const int length = (int) (rate * 1.6);
    juce::AudioBuffer<float> b (1, length);
    double phase = 0.0;
    for (int i = 0; i < length; ++i)
    {
        const double t = i / rate, f = 43.65 * std::exp2 (7.0 / 12.0 * std::exp (-t * 14.0));   // F1, qui tombe d'une quinte au debut
        phase = std::fmod (phase + f / rate, 1.0);
        const double saw = 2.0 * phase - 1.0, sub = std::sin (juce::MathConstants<double>::twoPi * phase);
        b.setSample (0, i, (float) ((0.35 * saw + 0.55 * sub) * std::exp (-t * 1.2) * juce::jmin (1.0, t * 300.0)));
    }
    const auto pack = dir.getChildFile ("Lib/Deep Bass Pack");
    pack.createDirectory();
    const auto file = pack.getChildFile ("Reese_Bass_F.wav");
    writeWav (file, b, rate);
    for (auto* other : { "Sub_Bass_G.wav", "Wobble_Bass_A.wav", "Bass_Pluck_C.wav" })
        writeWav (pack.getChildFile (other), b, rate);

    SampleDatabase db (dir.getChildFile ("data"), false);
    for (auto& f : db.getFolders())
        db.removeFolder (f);
    db.addFolder (dir.getChildFile ("Lib"));
    db.scanNow();

    sampler::SamplerProcessor proc;
    proc.setDatabase (&db);
    juce::DynamicObject::Ptr params = new juce::DynamicObject();
    for (auto [id, value] : { std::pair<const char*, double> { sampler::ids::start, 12.0 }, { sampler::ids::attack, 60.0 },
                              { sampler::ids::attackCurve, 60.0 }, { sampler::ids::decay, 320.0 }, { sampler::ids::decayCurve, -50.0 },
                              { sampler::ids::sustain, 55.0 }, { sampler::ids::length, 3.0 },
                              { sampler::ids::release, 140.0 }, { sampler::ids::releaseCurve, -40.0 },
                              { sampler::ids::mode, 1.0 }, { sampler::ids::pitchEnv, pitchView ? 12.0 : 0.0 },
                              { sampler::ids::pitchTime, 70.0 }, { sampler::ids::pitchCurve, pitchView ? 45.0 : 0.0 }, { sampler::ids::transpose, -5.0 }, { sampler::ids::volume, -2.5 } })
        params->setProperty (id, value);
    juce::DynamicObject::Ptr patch = new juce::DynamicObject();
    patch->setProperty ("name", "Bass");
    patch->setProperty ("sample", file.getFullPathName());
    patch->setProperty ("colour", categoryColour (catBass).toString());
    patch->setProperty ("params", juce::var (params.get()));
    juce::DynamicObject::Ptr browse = new juce::DynamicObject();
    browse->setProperty ("category", "bass");
    browse->setProperty ("rootOnC", true);
    patch->setProperty ("browse", juce::var (browse.get()));
    proc.applyPatch (juce::var (patch.get()));
    {
        // Des enveloppes dessinees : des points Hard, Smooth et Step, des courbes
        sampler::Envelope e;
        e.count = 0;
        using Type = sampler::Envelope::Type;
        auto add = [&e] (double ms, float v, float c, Type t = Type::sharp) { e[e.count++] = { ms, v, c, t }; };
        if (pitchView)
        {
            // Une chute de 808 arrondie par un point Smooth, puis un petit vibrato (deux Smooth)
            add (0.0, 12.0f, 0.0f); add (20.0, 0.0f, 0.0f, Type::smooth); add (125.0, 0.0f, 0.0f); add (250.0, 0.0f, 0.0f);
            add (300.0, 0.8f, 0.0f, Type::smooth); add (400.0, -0.8f, 0.0f, Type::smooth); add (450.0, 0.0f, 0.0f);
            proc.setEnvelope (sampler::SamplerProcessor::Env::pitch, e);
        }
        else
        {
            // Les trois types de points : Hard (angle), Step (palier), Smooth (la courbe s'etire vers lui)
            e.attackCurve = 0.4f;
            add (25.0, 1.0f, 0.0f); add (70.0, 0.5f, 0.0f, Type::step);
            add (110.0, 0.9f, 0.0f); add (170.0, 0.1f, 0.0f, Type::smooth); add (230.0, 0.75f, 0.0f); add (400.0, 0.3f, 0.0f);
            proc.setEnvelope (sampler::SamplerProcessor::Env::amp, e);
        }
    }
    if (! pitchView)
    {
        // Filtre, bruit, parties tonale / bruit, et un layer B tire dans la bibliotheque
        for (auto [id, value] : { std::pair<const char*, float> { sampler::ids::filterOn, 1.0f }, { sampler::ids::noiseOn, 1.0f }, { sampler::ids::hpf, 35.0f }, { sampler::ids::lpf, 4500.0f },
                                  { sampler::ids::lpfRes, 30.0f }, { sampler::ids::noise, 12.0f }, { sampler::ids::noiseColour, -30.0f },
                                  { sampler::ids::noiseBass, 40.0f }, { sampler::ids::parts, 1.0f }, { sampler::ids::tonalLow, 3.0f },
                                  { sampler::ids::noiseLevel, -8.0f }, { sampler::ids::noiseHigh, -4.0f } })
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (value));
        proc.updateParts();
        proc.setEditLayer (1);
        proc.setEditLayer (0);
        if (auto* param = proc.apvts.getParameter (sampler::ids::layer))
            param->setValueNotifyingHost (1.0f);
        proc.setShownSection (sampler::SamplerProcessor::partsSection);   // une section ouverte (les autres : onglets)
        if (sidechain)
        {
            // Un kick dans l'entree sidechain, a partir d'une note
            proc.enableAllBuses();
            proc.setRateAndBufferSizeDetails (48000.0, 512);
            proc.prepareToPlay (48000.0, 512);
            double phase = 0.0;
            for (int start = 0; start < 48000; start += 512)
            {
                juce::AudioBuffer<float> in (2, 512);
                for (int i = 0; i < 512; ++i)
                {
                    const double t = (start + i) / 48000.0;
                    phase += (48.0 + 180.0 * std::exp (-t / 0.03)) / 48000.0;
                    for (int c = 0; c < 2; ++c)
                        in.setSample (c, i, (float) (0.8 * std::exp (-t * 5.0) * std::sin (juce::MathConstants<double>::twoPi * phase)));
                }
                juce::MidiBuffer notes;
                if (start == 0)
                    notes.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
                proc.processBlock (in, notes);
            }
            proc.setWaveSource (sampler::SamplerProcessor::WaveSource::sidechain);
        }
        if (otherWave)
            proc.setWaveSource (sampler::SamplerProcessor::WaveSource::otherLayer);
        if (auto* param = proc.apvts.getParameter (sampler::ids::phase))
            param->setValueNotifyingHost (param->convertTo0to1 (juce::jmax (0.0f, rotation)));
        proc.updateParts();
    }

    proc.setLargeCurve (large);
    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    if (auto* ed = dynamic_cast<sampler::SamplerEditor*> (editor.get()); ed != nullptr && pitchView)
    {
        ed->getEnvelope().setPitchView (true);
        auto& view = ed->getEnvelope();
        view.detectPitch();
        const auto g = view.computeGeometry();
        if (const auto end = view.endNote (g, true); end.has_value() && rotation > 0.0f)
            view.zoomNotesBy (3.5, g.yForNote (end->note));   // les notes de pres
    }
    std::unique_ptr<sampler::SamplerSettingsPanel> settingsPanel;
    if (settings)
        settingsPanel = std::make_unique<sampler::SamplerSettingsPanel> (proc);
    if (auto* ed = dynamic_cast<sampler::SamplerEditor*> (editor.get()); ed != nullptr && ((otherWave && rotation >= 0.0f) || (sidechain && rotation > 0.0f)))
        ed->getEnvelope().zoomBy (40.0, 40.0f);   // l'attaque de pres : la rotation de phase se voit
    if (auto* ed = dynamic_cast<sampler::SamplerEditor*> (editor.get()); ed != nullptr && rotation < 0.0f)
    {
        // La souris sur un point : son halo (la zone ou il s'attrape)
        auto& view = ed->getEnvelope();
        view.createComponentSnapshot (view.getLocalBounds());   // un premier dessin : la vue connait son son
        const auto g = view.computeGeometry();
        auto at = view.handlePosition (g, sampler::EnvelopeView::Handle::point (2)).translated (6.0f, 4.0f);
        if (rotation < -1.5f)
        {
            // Pres de la courbe, entre deux points : le petit point qui la suit
            const double heard = g.end + (g.releaseStart > 0.0 ? -0.25 * g.end : 0.0);
            at = { g.xForHeard (heard), g.yFor (view.envelopeAt (g, heard, true)) + 5.0f };
        }
        const auto now = juce::Time::getCurrentTime();
        view.mouseMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                          &view, &view, now, at, now, 0, false));
    }
    juce::Image image (juce::Image::ARGB, editor->getWidth() * 2, editor->getHeight() * 2, true);
    {
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (2.0f));
        editor->paintEntireComponent (g, true);
        if (settingsPanel != nullptr)
        {
            settingsPanel->setLookAndFeel (&editor->getLookAndFeel());
            settingsPanel->setTopLeftPosition (editor->getWidth() - settingsPanel->getWidth() - 12, 50);
            g.setColour (colours::panelLight);
            g.fillRoundedRectangle (settingsPanel->getBounds().toFloat(), 8.0f);
            g.reduceClipRegion (settingsPanel->getBounds());
            g.setOrigin (settingsPanel->getPosition());
            settingsPanel->paintEntireComponent (g, true);
            settingsPanel->setLookAndFeel (nullptr);
        }
    }
    settingsPanel.reset();
    juce::PNGImageFormat format;
    png.deleteFile();
    juce::FileOutputStream out (png);
    const bool ok = format.writeImageToStream (image, out);
    editor.reset();
    dir.deleteRecursively();
    return ok ? 0 : 1;
}

/** Capture de Dovaky FX : six pistes garnies de sons synthetiques. */
static int snapshotFx (const juce::File& png, bool settings, bool library)
{
    const auto dir = juce::File::createTempFile ("dovaky-snap");
    dir.createDirectory();
    SampleDatabase db (dir.getChildFile ("data"), false);
    fxp::FxProcessor proc;
    proc.setDatabase (&db);
    struct Sound { const char* name; double seconds; int shape, type; double position; int pitch; };
    const Sound sounds[fxp::numTracks] = {
        { "Riser_White_Noise_Build_01", 8.0, 0, fxRiser, 0.0, 0 },
        { "Downlifter_Sweep_Dark_03", 4.0, 1, fxDownlifter, 0.0, -5 },
        { "Impact_Cinematic_Boom_07", 1.5, 2, fxImpact, 0.0, 0 },
        { "Vocal_Whoosh_Reverse_02", 2.0, 0, fxVoice, 16.0, 3 },
        { "Sub_Drop_Deep_02", 3.0, 1, fxSub, 18.37, 0 },
        { "", 0.0, 0, fxAnyType, 0.0, 0 } };
    juce::Random noise (11);
    for (int i = 0; i < fxp::numTracks; ++i)
    {
        const auto& s = sounds[i];
        proc.setType (i, s.type);
        const int rate = 44100, length = (int) (s.seconds * rate);
        if (length > 0)
        {
            juce::AudioBuffer<float> b (1, length);
            for (int n = 0; n < length; ++n)
            {
                const double x = n / (double) length;
                const double env = s.shape == 0 ? std::pow (x, 1.6) : s.shape == 1 ? std::pow (1.0 - x, 1.4)
                                                                               : std::exp (-x * 6.0) * juce::jmin (1.0, x * 400.0);
                b.setSample (0, n, (float) (0.8 * env * (noise.nextFloat() * 2.0 - 1.0)));
            }
            const auto file = dir.getChildFile (juce::String (s.name) + ".wav");
            writeWav (file, b, (double) rate);
            proc.loadSound (i, file);
        }
        proc.setPosition (i, s.position);
        auto* pitch = proc.apvts.getParameter (fxp::FxProcessor::paramId (i, "pitch"));
        pitch->setValueNotifyingHost (pitch->convertTo0to1 ((float) s.pitch));
    }
    proc.setStyle (0, "techno|tech house");
    proc.setStyle (2, "cinematic");
    proc.setSecondsRange (0, 4.0, 12.0);
    proc.setSecondsRange (2, 0.0, 3.0);
    proc.apvts.getParameter ("f4_on")->setValueNotifyingHost (0.0f);
    auto* fit = proc.apvts.getParameter ("f2_fit");
    fit->setValueNotifyingHost (fit->convertTo0to1 (1.0f));

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    fxp::FxSettingsPanel panel (proc);
    std::unique_ptr<juce::CallOutBox> box;
    std::unique_ptr<LibraryPanel> libraryPanel;
    if (settings)
        box = std::make_unique<juce::CallOutBox> (panel, juce::Rectangle<int> (921, 16, 26, 26), editor.get());
    if (library)
    {
        libraryPanel = std::make_unique<LibraryPanel> (db);
        editor->addAndMakeVisible (*libraryPanel);
        libraryPanel->setBounds (editor->getLocalBounds());
    }
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    juce::PNGImageFormat format;
    png.deleteFile();
    juce::FileOutputStream out (png);
    const bool ok = format.writeImageToStream (image, out);
    box.reset();
    libraryPanel.reset();
    editor.reset();
    dir.deleteRecursively();
    return ok ? 0 : 1;
}

/** Un vrai clic (appui, 100 ms, relache) sur le menu Style, puis Done : une seule fenetre s'ouvre, tient en entier sur
    l'ecran (jamais rognee par le plugin), et se ferme. Demande un ecran (xvfb-run), donc hors des tests habituels :
    --ui-style-click. */
static bool uiStyleClick (juce::AudioProcessor& proc)
{
    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->addToDesktop (0);
    editor->setVisible (true);
    std::function<juce::Component* (juce::Component&)> find = [&] (juce::Component& parent) -> juce::Component*
    {
        for (auto* c : parent.getChildren())
        {
            if (! c->isVisible())
                continue;
            if (dynamic_cast<StyleBox*> (c) != nullptr)
                return c;
            if (auto* inside = find (*c))
                return inside;
        }
        return nullptr;
    };
    auto* style = find (*editor);
    if (style == nullptr)
        return false;
    const auto at = editor->getLocalArea (style, style->getLocalBounds()).getCentre().toFloat();
    auto mouse = [&] (bool down)
    {
        editor->getPeer()->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, at,
                                             down ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys(), 0.0f, 0.0f,
                                             juce::Time::currentTimeMillis());
    };
    auto* modals = juce::ModalComponentManager::getInstance();
    int opened = -1, left = -1;
    bool whole = false;
    juce::Timer::callAfterDelay (300, [&] { mouse (false); mouse (true); });
    juce::Timer::callAfterDelay (400, [&] { mouse (false); });
    juce::Timer::callAfterDelay (460, [&]
    {
        opened = modals->getNumModalComponents();
        if (opened > 0)
        {
            auto* box = modals->getModalComponent (0);
            whole = box->getParentComponent() == nullptr
                    && juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea.contains (box->getScreenBounds());
            for (auto* c : box->getChildComponent (0)->getChildren())
                if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "Done")
                    b->onClick();
        }
    });
    juce::Timer::callAfterDelay (490, [&] { left = modals->getNumModalComponents(); });
    juce::Timer::callAfterDelay (1200, [] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
    juce::MessageManager::getInstance()->runDispatchLoop();
    std::cout << "Fenetres de style, " << proc.getName() << " : " << opened << " ouverte(s), " << (whole ? "entiere" : "ROGNEE")
              << ", " << left << " apres Done" << std::endl;
    return opened == 1 && left == 0 && whole;
}

static int uiStyleClick (const juce::String& which)
{
    if (which == "fx")
    {
        fxp::FxProcessor proc;
        return uiStyleClick (proc) ? 0 : 1;
    }
    if (which == "beat")
    {
        DovakyBeatProcessor proc;
        return uiStyleClick (proc) ? 0 : 1;
    }
    sampler::SamplerProcessor proc;
    return uiStyleClick (proc) ? 0 : 1;
}

/** --ui-link-menu fichier.png : ouvre pour de vrai le menu Type de B (avec un ecran), choisit le premier Dovaky Sampler au clavier,
    et enregistre le menu ouvert. */
static int uiLinkMenu (const juce::File& png)
{
    const auto dir = juce::File::createTempFile ("dovaky-link-ui");
    dir.createDirectory();
    juce::AudioBuffer<float> tone (1, 24000);
    for (int i = 0; i < 24000; ++i)
        tone.setSample (0, i, 0.5f * (float) std::sin (i * 0.01));
    writeWav (dir.getChildFile ("Kick_Punch_01.wav"), tone, 48000.0);
    writeWav (dir.getChildFile ("808_Deep_A.wav"), tone, 48000.0);
    sampler::SamplerProcessor kick, bass;
    kick.loadSampleFile (dir.getChildFile ("Kick_Punch_01.wav"));
    bass.loadSampleFile (dir.getChildFile ("808_Deep_A.wav"));
    bass.setEditLayer (1);
    std::unique_ptr<juce::AudioProcessorEditor> editor (bass.createEditor());
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setVisible (true);
    bool open = false;
    juce::Timer::callAfterDelay (500, [&]
    {
        for (auto* c : editor->getChildren())
            if (auto* box = dynamic_cast<sampler::MenuBox*> (c))
                box->showPopup();
    });
    // (sans gestionnaire de fenetres, le menu se referme vite faute de focus : tout de suite apres)
    juce::Timer::callAfterDelay (550, [&]
    {
        if (auto* menu = juce::Component::getCurrentlyModalComponent())
        {
            open = true;
            juce::PNGImageFormat format;
            png.deleteFile();
            juce::FileOutputStream out (png);
            format.writeImageToStream (menu->createComponentSnapshot (menu->getLocalBounds(), true, 2.0f), out);
            menu->keyPressed (juce::KeyPress (juce::KeyPress::upKey));   // au-dessus du type en cours
            menu->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
        }
    });
    juce::Timer::callAfterDelay (1500, [] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
    juce::MessageManager::getInstance()->runDispatchLoop();
    auto* ed = dynamic_cast<sampler::SamplerEditor*> (editor.get());
    const bool ok = bass.linkedSampler() == &kick && ed != nullptr && ed->getLinkedEditor() != nullptr;
    std::cout << "Menu : " << (open ? "ouvert" : "ferme") << ", lien : " << (ok ? "fait" : "non") << std::endl;
    editor.reset();
    dir.deleteRecursively();
    return ok ? 0 : 1;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juce;
    if (argc == 3 && juce::String (argv[1]) == "--ui-style-click")
        return uiStyleClick (juce::String (argv[2]));   // fx, beat ou sampler
    if (argc == 3 && juce::String (argv[1]) == "--ui-link-menu")
        return uiLinkMenu (juce::File (juce::String (argv[2])));
    if (argc == 3 && juce::String (argv[1]).startsWith ("--snapshot"))
    {
        juce::String mode (argv[1]);
        const bool classic = mode.endsWith ("-classic");
        mode = mode.upToLastOccurrenceOf ("-classic", false, false);
        if (mode == "--snapshot-fx" || mode == "--snapshot-fx-settings" || mode == "--snapshot-fx-library")
            return snapshotFx (juce::File (juce::String (argv[2])), mode == "--snapshot-fx-settings", mode == "--snapshot-fx-library");
        if (mode == "--snapshot-sound" || mode == "--snapshot-sound-loop")
            return snapshot (juce::File (juce::String (argv[2])), mode == "--snapshot-sound" ? SnapshotView::sound : SnapshotView::soundLoop, classic);
        if (mode.startsWith ("--snapshot-link"))
            return snapshotLink (juce::File (juce::String (argv[2])), mode);
        if (mode == "--snapshot-sampler" || mode == "--snapshot-sampler-large" || mode.startsWith ("--snapshot-sampler-pitch") || mode == "--snapshot-sampler-wave"
            || mode == "--snapshot-sampler-phase" || mode == "--snapshot-sampler-hover"
            || mode == "--snapshot-sampler-curve" || mode == "--snapshot-sampler-settings" || mode.startsWith ("--snapshot-sampler-sidechain"))
            return snapshotSampler (juce::File (juce::String (argv[2])), mode.startsWith ("--snapshot-sampler-pitch"),
                                    mode == "--snapshot-sampler-wave" || mode == "--snapshot-sampler-phase",
                                    mode == "--snapshot-sampler-phase" || mode == "--snapshot-sampler-sidechain-zoom" || mode == "--snapshot-sampler-pitch-zoom" ? 90.0f : mode == "--snapshot-sampler-hover" ? -1.0f
                                    : mode == "--snapshot-sampler-curve" ? -2.0f : 0.0f, mode == "--snapshot-sampler-settings", mode.startsWith ("--snapshot-sampler-sidechain"),
                                    mode.endsWith ("-large"));
        return snapshot (juce::File (juce::String (argv[2])), mode == "--snapshot-library" ? SnapshotView::library
                                                             : mode == "--snapshot-styles" ? SnapshotView::styles
                                                             : mode == "--snapshot-shape" ? SnapshotView::shape
                                                             : mode == "--snapshot-colours" ? SnapshotView::colours
                                                             : mode == "--snapshot-settings" ? SnapshotView::settings
                                                             : mode == "--snapshot-midi" ? SnapshotView::midi
                                                                                          : SnapshotView::main, classic);
    }

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    if (argc == 3 && juce::String (argv[1]) == "--only")
    {
        // --only "nom" : un seul groupe de tests
        juce::Array<juce::UnitTest*> chosen;
        for (auto* t : juce::UnitTest::getAllTests())
            if (t->getName() == juce::String (argv[2]))
                chosen.add (t);
        runner.runTests (chosen);
    }
    else
    {
        runner.runAllTests();
    }

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;

    std::cout << (failures == 0 ? "TOUS LES TESTS PASSENT" : "ECHECS : " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
