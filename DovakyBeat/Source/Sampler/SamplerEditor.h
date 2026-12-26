#pragma once

#include <optional>

#include "SamplerProcessor.h"
#include "SamplerLinkPanel.h"
#include "../Look.h"
#include "../StylePicker.h"
#include "../SwatchSelector.h"

namespace dovaky::sampler
{
    /** Forme d'onde haute definition du son et ses enveloppes libres (facon ShaperBox), qu'on dessine sur la courbe :
        clic : ajouter un point (Smooth) ; double-clic sur un point : l'enlever ; tirer un point ; un clic sur un point :
        Hard <-> Smooth (la courbe s'etire vers les points Smooth) ; clic droit : menu (Step, supprimer, reset). Tirer le
        premier point vers la droite : l'attaque. Tirer la ligne de l'attaque ou du release : sa courbe.
        Maj : sur la grille du tempo ; Cmd (vue Pitch) : sur une note. Debut, fin (duree) et release restent des lignes /
        points a part. Molette : zoom (autour de la souris) ; Maj + molette : defiler (vue Pitch : les notes) ; Fit : tout.
        Snap : debut et fin sur un passage a zero. */
    class EnvelopeView : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit EnvelopeView (SamplerProcessor& p);

        /** Ce qu'on attrape : une ligne (debut, fin), le release, un point de l'enveloppe, ou la ligne du release ou de
            l'attaque (on la tire de haut en bas : sa courbe). */
        enum class Kind { none, start, end, release, point, releaseCurve, attackCurve, handoff };
        struct Handle
        {
            Kind kind = Kind::none;
            int index = -1;   // le point
            bool operator== (const Handle& o) const { return kind == o.kind && index == o.index; }
            bool operator!= (const Handle& o) const { return ! operator== (o); }
            static Handle point (int i) { return { Kind::point, i }; }
        };
        static Handle handle (Kind k) { return { k, -1 }; }

        /** Ce qui est dessine : la note racine jouee depuis le debut du son. Temps "entendu" = echantillons
            apres le debut, a la vitesse de la note ; positions "source" = echantillons du sample. */
        struct Geometry
        {
            juce::Rectangle<float> area;
            // L'axe est le temps entendu (0 : le debut du son, negatif avant) : la courbe, la grille et le note off ne
            // bougent pas avec Transpose, Fine ou l'enveloppe de hauteur ; c'est la forme d'onde qui se resserre ou s'etire.
            double total = 1.0;          // longueur de la vue d'ensemble (echantillons entendus)
            double viewStart = 0.0, viewLength = 1.0;   // partie affichee (zoom), en echantillons entendus
            double rate = 44100.0;       // frequence du sample (le temps entendu est compte a cette frequence)
            double increment = 1.0;      // echantillons source par echantillon entendu
            double start = 0.0;          // debut du son (source)
            double end = 0.0;            // fin de la duree (entendu), ou fin du sample
            bool hasLength = false;      // duree reglee (sinon le son va jusqu'au bout du sample)
            double noteOff = -1.0;       // mode Gate : relachement de la note d'exemple (entendu)
            double releaseStart = -1.0, releaseEnd = -1.0;   // le release (entendu) : fin de la duree ou de la note
            // Enveloppe de hauteur : le son est lu plus vite / plus lentement. warp[k] = temps "a vitesse normale"
            // ecoule apres k pas de warpLength / (taille - 1) echantillons entendus ; ensuite, a la vitesse tailSpeed.
            std::vector<double> warp;
            double warpLength = 0.0, tailSpeed = 1.0;
            // Vue Pitch : notes MIDI affichees, hauteur de base entendue (sans l'enveloppe) et note racine
            float pitchLow = 36.0f, pitchHigh = 60.0f, basePitch = 48.0f, rootNote = 60.0f;

            double warped (double heard) const;
            double unwarped (double w) const;
            double sourceForHeard (double heard) const { return start + warped (heard) * increment; }
            double heardForSource (double pos) const { return unwarped ((pos - start) / increment); }
            float xForHeard (double heard) const { return area.getX() + (float) ((heard - viewStart) / viewLength * area.getWidth()); }
            double heardAt (float x) const { return viewStart + (double) (x - area.getX()) / juce::jmax (1.0f, area.getWidth()) * viewLength; }
            float xForSource (double pos) const { return xForHeard (heardForSource (pos)); }
            double sourceAt (float x) const { return sourceForHeard (heardAt (x)); }
            double timeScale = 1.0;      // les points de l'enveloppe affichee sont entendus timeScale fois plus tard (Time...)
            double heardForMs (double ms) const { return ms * timeScale * rate * 0.001; }
            double msForHeard (double heard) const { return heard / (rate * 0.001 * juce::jmax (1.0e-6, timeScale)); }
            float yFor (float gain) const { return area.getBottom() - gain * area.getHeight(); }
            float gainAt (float y) const { return juce::jlimit (0.0f, 1.0f, (area.getBottom() - y) / juce::jmax (1.0f, area.getHeight())); }
            float yForNote (float note) const { return area.getBottom() - (note - pitchLow) / juce::jmax (0.01f, pitchHigh - pitchLow) * area.getHeight(); }
            float noteAt (float y) const { return pitchLow + (area.getBottom() - y) / juce::jmax (1.0f, area.getHeight()) * (pitchHigh - pitchLow); }
        };
        Geometry computeGeometry() const;
        /** Gain de l'enveloppe "entendu" echantillons apres le debut (release compris) ; drawn : sans le Mix
            (la ligne qui passe par les points), sinon tel qu'on l'entend. */
        float envelopeAt (const Geometry&, double heard, bool drawn = false) const;
        /** Valeur de l'enveloppe affichee (volume 0..1, ou ecart de hauteur) en y, et inversement. */
        float yForValue (const Geometry&, float value) const;
        float valueAtY (const Geometry&, float y) const;
        juce::Point<float> handlePosition (const Geometry&, Handle) const;
        Handle handleAt (juce::Point<float>) const;
        /** Vue Amp en Gate : la fin de la duree est le note off, un point de l'enveloppe (sinon : une ligne). */
        bool isNoteOffPoint (const Geometry& g) const { return g.noteOff >= 0.0 && ! pitchView; }
        bool isAvailable (const Geometry&, Handle) const;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override;

        /** Glisser une poignee jusqu'a un point (aussi pour les tests) ; snap : le temps sur la grille ; onNote (vue
            Pitch) : la hauteur sur une note. */
        void dragHandleTo (Handle, juce::Point<float>, bool snap = false, bool onNote = false);
        /** Ajouter un point de l'enveloppe affichee la (pixels de la vue) ; son index, -1 si impossible. */
        int addPoint (juce::Point<float>, bool snap = false, bool onNote = false);
        /** L'endroit de la courbe tout pres de la souris (pas sur un point ni une ligne) : un clic y ajoute un point.
            grid : colle aux lignes de la grille quand on passe a cote. */
        struct CurveSpot
        {
            juce::Point<float> position;
            double heard = 0.0;
            float value = 0.0f;
        };
        std::optional<CurveSpot> curveSpotAt (juce::Point<float>, bool grid = false) const;
        /** La souris est sur la ligne de l'attaque (sans point Smooth au bout) : la tirer change sa courbe. */
        bool isOnAttack (juce::Point<float>) const;
        void removePoint (int index);
        /** Pas de la grille au tempo a ce zoom (echantillons entendus) : de la noire a la quadruple croche. */
        double gridStep (const Geometry&) const;
        /** Type d'un point (Hard, Smooth, Step). Un clic sur un point : Hard <-> Smooth (comme ShaperBox). */
        void setPointTypeOf (int index, Envelope::Type);
        void togglePointType (int index);
        /** L'enveloppe affichee redevient plate (volume plein, hauteur sans ecart). */
        void resetEnvelope();
        /** L'enveloppe affichee (volume ou hauteur) du son edite. */
        Envelope shownEnvelope() const;
        SamplerProcessor::Env shownKind() const { return pitchView ? SamplerProcessor::Env::pitch : SamplerProcessor::Env::amp; }

        /** Zoom : facteur > 1 rapproche, autour de x (pixels de la vue). */
        void zoomBy (double factor, float x);
        void scrollBy (double fraction);   // fraction de la largeur affichee
        /** Vue Pitch : les notes affichees defilent (fraction de la hauteur). */
        void scrollNotesBy (double fraction);
        /** Vue Pitch : zoom vertical, facteur > 1 rapproche les notes, autour de y (pixels de la vue). */
        void zoomNotesBy (double factor, float y);
        /** La colonne des noms de notes, a gauche de la vue Pitch (molette, pad : zoom vertical ; tirer : defiler). */
        bool isOverNotes (juce::Point<float>) const;
        /** Sur quelle note la hauteur detectee se termine : ce qu'on entend (heard), ou le fichier. */
        struct EndNote
        {
            float note = 0.0f;       // MIDI, avec sa fraction
            double position = 0.0;   // echantillons du sample
        };
        std::optional<EndNote> endNote (const Geometry&, bool heard) const;
        /** Une hauteur en toutes lettres : la note, et l'ecart en centiemes s'il compte ("F1", "F1 -12 ct"). */
        static juce::String noteText (float note);
        /** Tout le son dans la vue, a sa hauteur actuelle. */
        void zoomToFit();
        /** Fit apparait quand on a zoome, ou quand le son ne tient plus dans la vue (ou y est tout petit) apres un Transpose. */
        void updateFitButton();
        bool isZoomed() const { return zoomLength > 0.0; }
        /** Le debut sur le passage a zero le plus proche (quand l'aimant s'allume). */
        void snapStartToZero();
        /** Apres un changement du processeur : aimant, couleur ; un autre son revient a la vue d'ensemble. */
        void refreshButtons();
        /** Vue Pitch : la hauteur du sample au fil du temps et l'enveloppe de hauteur (sinon : volume). */
        void setPitchView (bool on);
        bool isPitchView() const { return pitchView; }
        std::function<void()> onViewChanged;      // Amp <-> Pitch : l'editeur montre les reglages de cette enveloppe
        std::function<void()> onLargeClicked;     // le bouton d'agrandissement : l'editeur change de taille
        void setLarge (bool on);                  // l'icone et l'info-bulle de ce bouton
        std::function<void()> onEnvelopeChanged;  // l'enveloppe affichee a change
        /** Ce qui s'ajoute a la forme d'onde du son edite : rien, l'autre son (s'il en a un) ou le sidechain. */
        SamplerProcessor::WaveSource shownWave() const;
        /** Cette vue montre l'autre son d'un lien : owner est le sampler d'ou on le regle (son son A est l'autre forme d'onde). */
        void setOwner (SamplerProcessor* p) { owner = p; }
        /** Le sampler qui porte le lien (et le choix de la forme d'onde ajoutee). */
        SamplerProcessor& linkHost() const { return owner != nullptr ? *owner : processor; }
        /** Le son de l'autre cote du lien (nullptr : pas de lien ici). */
        LinkSound::Ptr linkedWave() const;
        /** La note dessinee : la racine ; relie a un autre sampler, ou avec le sidechain, la derniere jouee
            (les deux sons comme on les entend). Elle ne change pas pendant qu'on tire quelque chose. */
        int drawnNote() const;
        bool hasOtherWave() const;
        /** La part de volume que le relais laisse a ce moment (1 : pas de relais). */
        float relayGain (const Geometry&, double heard) const;
        /** Un son (A ou B) joue par le moteur sur la note racine (echantillons entendus a g.rate, mono ; garde tant
            que ses reglages ne changent pas). */
        const std::vector<float>& renderedLayer (int layer, const Geometry&, double atLeast = 0.0, bool unrotated = false, int note = -1) const;
        /** Align, comme le module Phase de Neutron. L'autre son affiche : Offset et Phase ou les deux se ressemblent
            le plus (tout de suite : le sampler le joue lui-meme). Le sidechain : commence l'ecoute (listenSeconds),
            chaque note jouee avec lui compte ; listenTick() cale a la fin. Rien a cote : la rotation la plus symetrique.
            Pendant l'ecoute : l'arrete. false : rien a quoi se caler (alignMessage dit pourquoi). */
        bool alignPhase();
        bool isListening() const { return listening; }
        float listeningProgress() const;
        /** Appele regulierement par l'editeur : recolte les notes du sidechain et cale a la fin de l'ecoute. */
        void listenTick();
        /** Cale tout de suite sur les notes deja entendues (fin de l'ecoute). */
        bool finishListening();
        void cancelListening();
        juce::String getAlignMessage() const { return alignMessage; }
        static constexpr double listenSeconds = 4.0, maxListenSeconds = 12.0;
        /** Hauteur du sample au fil du temps : vide tant qu'on ne l'a pas demandee (bouton Detect pitch). */
        const std::vector<PitchPoint>& pitchTrack() const;
        /** Calcule la hauteur du sample ; false : aucune hauteur nette. */
        bool detectPitch();
        void clearPitchTrack();

        /** Le son edite apres son filtre, avant son enveloppe de volume : echantillons entendus depuis le debut, mono, au
            moins jusqu'au bord droit de la vue (ou jusqu'a ce que le son s'arrete). */
        const std::vector<float>& filteredWave (const Geometry&) const;
    private:
        struct Peaks
        {
            juce::int64 sample = 0, gainOf = 0;   // SampleData::serial
            std::vector<double> edges;
            float displayGain = 1.0f;
            std::vector<float> mins, maxs;
        };
        void configureVoice() const;
        /** Time de l'enveloppe affichee (ses points sont entendus tant de fois plus tard). */
        double pointTimeScale() const;
        void updateDisplayGain (const SampleData&) const;
        /** edges : position dans le sample des bords des colonnes (une de plus que de colonnes). */
        void updatePeaks (const SampleData&, std::vector<double> edges) const;
        /** Cadre d'ensemble : garde l'endroit de la courbe a l'ecran ; un autre son le recalcule. */
        void updateFrame (const Geometry&, const SampleData&) const;
        /** Bornes du defilement (temps entendu) : le son et le cadre. */
        juce::Range<double> scrollRange (const Geometry&) const;
        void paintWave (juce::Graphics&, const Geometry&, const SampleData&, float scale) const;
        void paintPitch (juce::Graphics&, const Geometry&) const;
        void paintNoteNames (juce::Graphics&, const Geometry&) const;
        /** Par-dessus la forme d'onde du son edite : l'autre son (tel qu'on l'entend) ou le sidechain, en contour. */
        void paintOtherWave (juce::Graphics&, const Geometry&, float scale) const;

        void paintEnvelopeHandles (juce::Graphics&, const Geometry&) const;
        void paintHalo (juce::Graphics&, juce::Point<float>) const;
        void paintDot (juce::Graphics&, juce::Point<float>, juce::Colour, bool big) const;
        void paintNoteOff (juce::Graphics&, const Geometry&, juce::Point<float>, bool big) const;
        void paintPoint (juce::Graphics&, juce::Point<float>, Envelope::Type, bool big) const;
        juce::Colour envelopeColour() const;
        void setParam (const char* id, float value);
        float param (const char* id) const;
        juce::String describe (Handle) const;
        double snapSource (double sourcePos) const;
        double snapHeardToGrid (const Geometry&, double heard) const;
        void setShown (const Envelope&);
        /** L'endroit de la ligne le plus proche de p, entre deux x (moins de curveGrab pixels). */
        std::optional<CurveSpot> closestOnLine (const Geometry&, juce::Point<float> p, float from, float to) const;
        /** La courbe (-1..1) avec laquelle un segment passe a la hauteur voulue ; at : sa valeur pour une courbe. */
        static float curveThrough (float wanted, const std::function<float (float curve)>& at);
        /** L'ecart de hauteur arrondi au demi-ton entier (Cmd). */
        static float onSemitone (float value);
        void updateNoteRange (Geometry&, const Settings&) const;
        void refreshDetectButton();
        int insertPoint (const Geometry&, double heard, float value);
        void dragNoteOffTo (const Geometry&, juce::Point<float>, bool snap);
        /** La valeur de la ligne dessinee (celle qui passe par les points). */
        float lineValueAt (const Geometry&, double heard) const;
        void showMenu (const juce::MouseEvent&);

        SamplerProcessor& processor;
        SamplerProcessor* owner = nullptr;
        mutable Voice voice;                 // la note racine, configuree comme le moteur
        mutable Voice drawnVoice;            // pareil, sans le Mix des enveloppes : la ligne passe par les points
        mutable Peaks peaks;
        struct LayerWave
        {
            std::vector<float> samples;
            juce::String key;
            bool complete = false;
            float peak = 0.0f;
        };
        mutable std::array<LayerWave, 4> layerWaves;   // A et B joues par le moteur (garde tant que rien ne change)
        struct Filtered
        {
            SampleData::Ptr sample;
            std::vector<double> key;      // tout ce qui change le resultat : filtre, hauteur, debut
            SlopeFilter hpf, lpf;         // leur etat, pour calculer la suite sans tout refaire
            std::vector<float> samples;
        };
        mutable Filtered filtered;
        mutable int framedNote = -1;                          // la note dessinee au dernier calcul
        mutable bool followedPitch = false;                   // la hauteur suivait celle de l'autre sampler (lien)
        mutable std::vector<float> cutWave;                   // l'autre son, sa queue coupee par le relais
        mutable SamplerProcessor::SidechainTake shownTake;   // le sidechain affiche, depuis la derniere note
        mutable std::vector<float> shownSidechain;           // ce qu'on dessine : shownTake, puis la suite du precedent
        mutable size_t shownTakeSeen = 0;                    // echantillons de shownTake deja copies dans shownSidechain
        // Align
        struct AlignInput
        {
            Geometry geometry;
            double rate = 0.0;
            int maxLag = 0, length = 0;
            std::vector<float> own, turned;   // le debut du son edite avant la rotation, et H(son)
        };
        /** note : celle ou le son edite est joue (-1 : celle qui est dessinee). */
        bool ownWindow (AlignInput&, bool alone, int note = -1) const;
        /** offsetMs vide : Offset ne bouge pas. */
        void applyAlignment (std::optional<float> offsetMs, float degrees);
        /** Le decalage actuel du son edite, en echantillons a ce rate : Align le garde sauf recalage evident. */
        int currentLag (double rate) const;
        void keepTake (const SamplerProcessor::SidechainTake&);
        bool listening = false;
        double listenStart = 0.0;
        int listenFirstNote = 0, listenLayer = 0;
        std::vector<SamplerProcessor::SidechainTake> listenTakes;
        SamplerProcessor::SidechainTake listenPending;
        juce::String alignMessage;
        Handle hover, dragging;
        std::optional<CurveSpot> hoverSpot;   // le petit point qui suit la courbe sous la souris
        int clickedPoint = -1;                // le point que ce clic vient d'ajouter
        bool pointJustAdded = false;          // pendant ce clic : le lacher ne change pas son type
        std::optional<CurveSpot> pendingSpot; // clic sur l'attaque : un point au lacher, sauf si on a tire (sa courbe)
        // En echantillons entendus depuis le debut du son
        mutable double zoomStart = 0.0, zoomLength = 0.0;   // zoom ; longueur 0 : le cadre d'ensemble
        struct Frame
        {
            juce::int64 sample = 0;               // SampleData::serial ; 0 : a recalculer
            int layer = 0;
            double soundStart = 0.0;              // Start (echantillons du sample) quand le cadre a ete pose
            double follow = 0.0;                  // les courbes suivent la hauteur : leur echelle de temps ; 0 : non
            double start = 0.0, length = 1.0;
        };
        mutable Frame frame;
        int heldNote = -1;   // la note dessinee quand on a commence a tirer
        juce::int64 shownSample = 0;   // SampleData::serial
        bool pitchView = false;
        /** Vue Pitch : les notes affichees. Elles restent en place ; la vue suit seulement quand la courbe atteint un
            bord, ou quand l'utilisateur defile ou zoome (scrolled). */
        struct NoteRange
        {
            bool valid = false, scrolled = false;
            float low = 0.0f, high = 0.0f;
            float contentLow = 0.0f, contentHigh = 0.0f;   // l'enveloppe au dernier dessin : la vue ne suit que ses changements
        };
        mutable NoteRange notes;
        void setNotes (float low, float span);
        std::optional<float> notesDragged;   // on tire la colonne des notes : la note du bas au depart
        bool overNotes = false;
        struct Track
        {
            SampleData::Ptr sample;               // le son analyse
            std::vector<PitchPoint> points;
        };
        std::array<Track, numLayers> tracks;
        juce::String dragText;
        juce::TextButton zeroSnap { "Snap" }, gridButton { "Grid" }, ampButton { "AMP" }, pitchButton { "PITCH" }, fitButton { "Fit" },
                         detectButton { "Detect pitch" }, clearButton { "Clear" };
        IconButton largeButton { IconButton::Icon::expand, "" };
        /** Les points se calent : Grid allume (eteint par defaut), sauf avec Maj (et inversement). */
        bool snapsToGrid (const juce::MouseEvent& e) const { return gridButton.getToggleState() != e.mods.isShiftDown(); }
    };

    /** Petit potard : nom au-dessus, valeur en dessous, relie a un parametre. */
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    /** Settings du Dovaky Sampler : la couleur (de tous les sampler) et ce que Transpose fait aux courbes (ce projet). */
    class SamplerSettingsPanel : public juce::Component, private juce::ChangeListener
    {
    public:
        explicit SamplerSettingsPanel (SamplerProcessor&);
        ~SamplerSettingsPanel() override;
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void refresh();
        SamplerProcessor& processor;
        SwatchSelector selector;
        juce::TextButton defaultColour { "Default" }, keepTime { "Keep the timing" }, followPitch { "Follow the pitch" };
        juce::Rectangle<int> colourTitle, shapeTitle, shapeNote;
    };

    /** Un selecteur dont le menu se refait a chaque ouverture. */
    struct MenuBox : public juce::ComboBox
    {
        std::function<void()> onOpen;
        void showPopup() override
        {
            if (onOpen)
                onOpen();
            juce::ComboBox::showPopup();
        }
    };

    class SamplerEditor : public juce::AudioProcessorEditor,
                          public juce::FileDragAndDropTarget,
                          private LinkHub::Listener,
                          private juce::Timer,
                          private juce::ChangeListener
    {
    public:
        /** owner : cet editeur est montre dans celui d'un autre sampler, relie a celui-ci (sans les deux lignes du haut). */
        explicit SamplerEditor (SamplerProcessor&, SamplerProcessor* owner = nullptr);
        ~SamplerEditor() override;

        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        void resized() override;

        bool isInterestedInFileDrag (const juce::StringArray& files) override;
        void filesDropped (const juce::StringArray& files, int, int) override;
        void fileDragEnter (const juce::StringArray&, int, int) override { dragHover = true; repaint(); }
        void fileDragExit (const juce::StringArray&) override { dragHover = false; repaint(); }
        bool keyPressed (const juce::KeyPress&) override;

        /** Tout ce qui vient de la bibliotheque (nom, position, styles, boutons) : apres un changement. */
        void refreshBrowser();
        EnvelopeView& getEnvelope() { return envelope; }
        /** Les reglages de l'autre sampler, quand on edite B relie a lui (sinon nullptr). */
        SamplerEditor* getLinkedEditor() { return linkedEditor.get(); }
        /** Le menu Type : en editant B, les autres Dovaky Sampler de la session d'abord. */
        void fillCategoryMenu();
        void chooseCategory (int id);
        /** Tout ce qui est affiche, sans attendre le minuteur. */
        void refreshAll()
        {
            refreshBrowser();
            refreshControls();
            if (linkedEditor != nullptr)
                linkedEditor->refreshAll();
        }
        void undo();
        void redo();
        void switchLayer (int layer);
        /** La courbe en grand : la fenetre s'agrandit, la courbe prend la place des onglets et du jeu. */
        void setLarge (bool on);

    private:
        juce::Point<int> wantedSize() const;
        bool shownLarge = false;   // la taille affichee (un autre projet charge peut en changer)
        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override { refreshBrowser(); }
        void addKnob (const char* id, const char* name, const char* tooltip);
        /** Les potards et boutons suivent le son edite (A ou B). */
        void setLayerOn (bool on);
        Knob& knob (const char* id) { return knobs[id]; }
        void setChoice (const char* id, int index);
        void refreshControls();
        void applyColour();
        void openStylePicker();
        void openFilter();
        void showSlopeMenu (int filter);   // 0 : low cut, 1 : high cut
        void openSettings();
        /** Un potard dans une case : nom au-dessus, valeur en dessous. */
        void placeKnob (const char* id, juce::Rectangle<int> cell);
        /** L'onglet affiche sous la courbe (filtre, bruit, parties ou clavier). */
        void showSection (int section);
        /** Allume / coupe une section (filtre, bruit, parties). */
        void toggleSection (int section);

        void samplerGone (SamplerProcessor&) override;
        /** Montre (ou retire) les reglages de l'autre sampler. */
        void updateLinkedEditor();
        /** On edite B, et B est un autre sampler. */
        bool showsLinked() const { return owner == nullptr && processor.isLinked() && processor.getEditLayer() == 1; }
        SamplerProcessor& linkHost() const { return owner != nullptr ? *owner : processor; }
        bool isLarge() const { return linkHost().isLargeCurve(); }
        bool showsLinkTab() const { return linkHost().isLinked() && linkHost().isLinkTabShown(); }
        void attachKnobs();

        SamplerProcessor& processor;
        SamplerProcessor* owner = nullptr;
        SamplerLook look;
        std::unique_ptr<juce::TooltipWindow> tooltips;
        std::unique_ptr<SamplerEditor> linkedEditor;
        juce::Array<juce::String> menuSamplers;   // les samplers du menu Type
        static constexpr int firstSamplerId = 10000;
        int shownLayer = 0;
        bool shownLinked = false;                 // lien present au dernier rangement
        std::unique_ptr<LinkPanel> linkPanel;
        LedButton linkLed;
        juce::TextButton linkTabButton { "LINK" };

        juce::Label position;   // les messages s'affichent dans l'en-tete de la courbe
        FileDragLabel soundName;
        MenuBox category;
        juce::ComboBox recent;
        StyleBox style;
        IconButton prev { IconButton::Icon::previous, "Previous sound" },
                   next { IconButton::Icon::next, "Next sound" },
                   dice { IconButton::Icon::dice, "Random sound (in this style)" },
                   play { IconButton::Icon::play, "Listen (root note)" },
                   samePack { IconButton::Icon::pack, "Stay in the same pack" },
                   similar { IconButton::Icon::similar, "Similar sounds" },
                   filterButton { IconButton::Icon::filter, "Word filter" },
                   star { IconButton::Icon::star, "Keep this sound in the favourites" },
                   favouritesButton { IconButton::Icon::favourites, "Favourites only" };
        juce::TextButton rootOnC { "On C" };
        EnvelopeView envelope;
        std::map<juce::String, Knob> knobs;
        std::array<juce::TextButton, numLengthChoices> lengthButtons;
        juce::TextButton oneShot { "One-shot" }, gate { "Gate" }, mono { "Mono" }, poly { "Poly" };
        std::array<juce::TextButton, numLayers> muteButtons, soloButtons;   // A, B
        void toggleLayer (const char* id, int layer);
        juce::TextButton layerA { "A" }, layerB { "B" }, layerOn { "Layer B" };
        // Sous la courbe : la forme d'onde du son edite seule, ou avec l'autre son, ou avec le sidechain
        juce::TextButton waveLayer { "B" }, waveSidechain { "SC" }, alignButton { "Align" };
        juce::Label waveLabel;
        LedButton alignLed;   // Offset + Phase allumes / coupes (bypass)
        std::array<juce::TextButton, 2> slopeButtons;            // pentes du low cut et du high cut
        juce::TextButton preFilter { "Pre" }, postFilter { "Post" }, tonalSolo { "Solo" }, noiseSolo { "Solo" };
        std::array<juce::TextButton, SamplerProcessor::numSections> sectionTabs;
        std::array<LedButton, SamplerProcessor::keysSection> sectionLeds;   // filtre, bruit, parties (le clavier n'a pas de diode)
        juce::Slider volumeA, volumeB;   // volumes de A et B, toujours sous la main
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volumeAAttachment, volumeBAttachment;
        IconButton undoButton { IconButton::Icon::undo, "Undo" }, redoButton { IconButton::Icon::redo, "Redo" },
                   settingsButton { IconButton::Icon::gear, "Settings: colour, what Transpose does to the curves" };
        juce::MidiKeyboardComponent keyboard;

        // Ce que paint() dessine sous les composants (calcule dans resized)
        juce::Rectangle<int> curveBlock, tabsBlock, playBlock, selectedTab, separator, innerSeparator, curveLine, tabLine;
        std::array<juce::Rectangle<int>, 3> playTracks;          // fonds des trois selecteurs (duree, jeu, voix)
        juce::Rectangle<int> waveTrack;                          // fond du selecteur de forme d'onde
        std::array<juce::Rectangle<int>, 3> filterIcons;         // low cut, high cut, key tracking
        std::array<juce::Rectangle<int>, 2> partTitles;          // "TONAL" et "NOISE" au-dessus de leurs reglages
        bool dragHover = false;
        juce::Colour shownColour;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerEditor)
    };
}
