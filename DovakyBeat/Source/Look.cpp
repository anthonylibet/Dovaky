#include "Look.h"

namespace dovaky
{
    DovakyLook::DovakyLook()
    {
        setColour (juce::ResizableWindow::backgroundColourId, colours::background);
        setColour (juce::TextButton::buttonColourId, colours::panelLight);
        setColour (juce::TextButton::buttonOnColourId, colours::accent);
        setColour (juce::TextButton::textColourOffId, colours::text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        setColour (juce::ComboBox::backgroundColourId, colours::panelLight);
        setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
        setColour (juce::ComboBox::textColourId, colours::text);
        setColour (juce::ComboBox::arrowColourId, colours::textDim);
        setColour (juce::PopupMenu::backgroundColourId, colours::panel);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::accent.withAlpha (0.35f));
        setColour (juce::PopupMenu::textColourId, colours::text);
        setColour (juce::Label::textColourId, colours::text);
        setColour (juce::TextEditor::backgroundColourId, colours::background);
        setColour (juce::TextEditor::outlineColourId, colours::panelLight);
        setColour (juce::TextEditor::focusedOutlineColourId, colours::accent);
        setColour (juce::TextEditor::textColourId, colours::text);
        setColour (juce::CaretComponent::caretColourId, colours::accent);
        setColour (juce::Slider::textBoxTextColourId, colours::textDim);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::rotarySliderFillColourId, colours::accent);
        setColour (juce::Slider::rotarySliderOutlineColourId, colours::cellOff);
        setColour (juce::Slider::thumbColourId, colours::text);
        setColour (juce::TooltipWindow::backgroundColourId, colours::panel);
        setColour (juce::TooltipWindow::textColourId, colours::text);
        setColour (juce::TooltipWindow::outlineColourId, colours::panelLight);
        setColour (juce::ScrollBar::thumbColourId, colours::panelLight);
    }

    void DovakyLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                       float startAngle, float endAngle, juce::Slider& slider)
    {
        const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (3.0f);
        const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f;
        const auto centre = bounds.getCentre();
        const auto lineW = juce::jmax (2.5f, radius * 0.18f);
        const auto arcR = radius - lineW * 0.5f;
        const auto angle = startAngle + pos * (endAngle - startAngle);

        juce::Path track;
        track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (slider.findColour (juce::Slider::rotarySliderOutlineColourId));
        g.strokePath (track, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Arc colore depuis le centre pour les reglages bipolaires (pitch), depuis le debut sinon.
        const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0 && ! slider.getName().contains ("vol");
        const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (slider.findColour (juce::Slider::rotarySliderFillColourId));
        g.strokePath (value, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto tip = centre.getPointOnCircumference (arcR - lineW * 1.2f, angle);
        g.setColour (slider.findColour (juce::Slider::thumbColourId));
        g.drawLine ({ centre.getPointOnCircumference (arcR * 0.25f, angle), tip }, 2.0f);
    }

    void DovakyLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& background,
                                           bool highlighted, bool down)
    {
        auto c = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : background;
        if (! b.isEnabled())       c = c.withMultipliedAlpha (0.4f);
        else if (down)             c = c.brighter (0.25f);
        else if (highlighted)      c = c.brighter (0.12f);

        g.setColour (c);
        g.fillRoundedRectangle (b.getLocalBounds().toFloat().reduced (0.5f), 5.0f);
    }

    juce::Font DovakyLook::getTextButtonFont (juce::TextButton&, int buttonHeight)
    {
        return juce::Font (juce::FontOptions (juce::jmin (14.0f, buttonHeight * 0.52f), juce::Font::bold));
    }

    juce::Font DovakyLook::getComboBoxFont (juce::ComboBox&) { return juce::Font (juce::FontOptions (13.5f)); }
    juce::Font DovakyLook::getLabelFont (juce::Label& l)       { return l.getFont(); }
    juce::Font DovakyLook::getPopupMenuFont()                  { return juce::Font (juce::FontOptions (14.0f)); }

    //==============================================================================
    IconButton::IconButton (Icon i, const juce::String& tooltip) : juce::Button (tooltip), icon (i)
    {
        setTooltip (tooltip);
    }

    void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        auto bg = getToggleState() ? onColour : offColour;
        if (down)             bg = bg.brighter (0.25f);
        else if (highlighted) bg = bg.brighter (0.12f);
        g.setColour (bg);
        g.fillRoundedRectangle (r, juce::jmin (radius, r.getHeight() * 0.5f, r.getWidth() * 0.5f));

        const auto iconArea = label.isEmpty() ? r : r.withWidth (r.getHeight()).translated (6.0f, 0.0f);
        const auto s = juce::jmin (iconArea.getWidth(), iconArea.getHeight()) * 0.5f;
        const auto box = juce::Rectangle<float> (s, s).withCentre (iconArea.getCentre());
        if (label.isNotEmpty())
        {
            g.setColour (isEnabled() ? colours::text : colours::text.withAlpha (0.35f));
            g.setFont (juce::Font (juce::FontOptions (juce::jmin (14.0f, r.getHeight() * 0.52f), juce::Font::bold)));
            g.drawText (label, r.withTrimmedLeft (iconArea.getRight() - r.getX() + 2.0f).withTrimmedRight (8.0f),
                        juce::Justification::centred);
        }
        g.setColour (isEnabled() ? colour : colour.withAlpha (0.35f));

        juce::Path p;
        switch (icon)
        {
            case Icon::previous:
                p.addTriangle (box.getRight(), box.getY(), box.getRight(), box.getBottom(), box.getX() + s * 0.15f, box.getCentreY());
                g.fillPath (p);
                break;

            case Icon::next:
            case Icon::play:
                p.addTriangle (box.getX(), box.getY(), box.getX(), box.getBottom(), box.getRight() - s * 0.15f, box.getCentreY());
                g.fillPath (p);
                break;

            case Icon::stop:
                g.fillRoundedRectangle (box.reduced (s * 0.08f), s * 0.08f);
                break;

            case Icon::dice:
            {
                g.drawRoundedRectangle (box.expanded (s * 0.1f), s * 0.2f, 1.6f);
                const auto d = s * 0.17f;
                for (auto pt : { box.getTopLeft() + juce::Point<float> (s * 0.2f, s * 0.2f),
                                 box.getCentre(),
                                 box.getBottomRight() - juce::Point<float> (s * 0.2f, s * 0.2f) })
                    g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (pt));
                break;
            }

            case Icon::lock:
            {
                const auto body = box.withTrimmedTop (s * 0.42f);
                g.fillRoundedRectangle (body, 2.0f);
                juce::Path shackle;
                const auto w = s * 0.56f;
                const auto top = box.getY() + s * 0.05f;
                const auto openOffset = getToggleState() ? 0.0f : s * 0.22f;
                shackle.startNewSubPath (box.getCentreX() - w / 2, body.getY());
                shackle.lineTo (box.getCentreX() - w / 2, top + w / 2 - openOffset);
                shackle.addCentredArc (box.getCentreX(), top + w / 2 - openOffset, w / 2, w / 2, 0.0f,
                                       -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi);
                if (getToggleState())
                    shackle.lineTo (box.getCentreX() + w / 2, body.getY());
                g.strokePath (shackle, juce::PathStrokeType (1.8f));
                break;
            }

            case Icon::pack:
            {
                // une caisse : boite + couvercle + poignee
                const auto body = box.reduced (s * 0.04f).withTrimmedTop (s * 0.18f);
                g.drawRoundedRectangle (body, 2.0f, 1.6f);
                const float lid = body.getY() + body.getHeight() * 0.34f;
                g.drawLine (body.getX(), lid, body.getRight(), lid, 1.6f);
                g.fillRoundedRectangle (juce::Rectangle<float> (s * 0.3f, s * 0.12f).withCentre ({ box.getCentreX(), lid + s * 0.17f }), 1.0f);
                break;
            }

            case Icon::filter:
            {
                // entonnoir
                p.startNewSubPath (box.getX(), box.getY() + s * 0.08f);
                p.lineTo (box.getRight(), box.getY() + s * 0.08f);
                p.lineTo (box.getCentreX() + s * 0.12f, box.getCentreY() + s * 0.05f);
                p.lineTo (box.getCentreX() + s * 0.12f, box.getBottom());
                p.lineTo (box.getCentreX() - s * 0.12f, box.getBottom() - s * 0.14f);
                p.lineTo (box.getCentreX() - s * 0.12f, box.getCentreY() + s * 0.05f);
                p.closeSubPath();
                g.fillPath (p);
                break;
            }

            case Icon::tune:
            {
                // une croche : tete, hampe, crochet
                const float headW = s * 0.46f, headH = s * 0.34f;
                const auto head = juce::Rectangle<float> (headW, headH).withCentre ({ box.getX() + s * 0.32f, box.getBottom() - headH * 0.5f });
                p.addEllipse (head);
                p.applyTransform (juce::AffineTransform::rotation (-0.35f, head.getCentreX(), head.getCentreY()));
                g.fillPath (p);
                const float stemX = head.getRight() - s * 0.04f;
                g.drawLine (stemX, head.getCentreY() - s * 0.02f, stemX, box.getY(), 1.7f);
                juce::Path flag;
                flag.startNewSubPath (stemX, box.getY());
                flag.quadraticTo (stemX + s * 0.05f, box.getY() + s * 0.3f, box.getRight(), box.getY() + s * 0.48f);
                g.strokePath (flag, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                break;
            }

            case Icon::similar:
            {
                // "≈" : deux vagues
                for (float y : { box.getY() + s * 0.3f, box.getY() + s * 0.72f })
                {
                    juce::Path wave;
                    wave.startNewSubPath (box.getX(), y + s * 0.06f);
                    wave.cubicTo (box.getX() + s * 0.3f, y - s * 0.22f, box.getX() + s * 0.7f, y + s * 0.34f, box.getRight(), y + s * 0.06f - s * 0.12f);
                    g.strokePath (wave, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
                break;
            }

            case Icon::undo:
            case Icon::redo:
            {
                // fleche courbe vers la gauche : revenir en arriere (redo : la meme, retournee)
                const float stroke = 1.9f;
                if (icon == Icon::redo)
                    g.addTransform (juce::AffineTransform::scale (-1.0f, 1.0f, box.getCentreX(), box.getCentreY()));
                juce::Path arc;
                arc.startNewSubPath (box.getX() + s * 0.2f, box.getY() + s * 0.38f);
                arc.lineTo (box.getX() + s * 0.62f, box.getY() + s * 0.38f);
                arc.cubicTo (box.getRight() + s * 0.05f, box.getY() + s * 0.38f,
                             box.getRight() + s * 0.05f, box.getBottom() - s * 0.02f,
                             box.getX() + s * 0.6f, box.getBottom() - s * 0.02f);
                arc.lineTo (box.getX() + s * 0.3f, box.getBottom() - s * 0.02f);
                g.strokePath (arc, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                p.addTriangle (box.getX() - s * 0.05f, box.getY() + s * 0.38f,
                               box.getX() + s * 0.3f, box.getY() + s * 0.12f,
                               box.getX() + s * 0.3f, box.getY() + s * 0.64f);
                g.fillPath (p);
                break;
            }

            case Icon::folder:
            {
                p.addRoundedRectangle (box.withTrimmedTop (s * 0.2f), 2.0f);
                p.addRoundedRectangle (box.withHeight (s * 0.35f).withWidth (s * 0.5f), 2.0f);
                g.fillPath (p);
                break;
            }

            case Icon::star:
            case Icon::favourites:
            {
                // etoile (pleine si le son est favori) ; "favourites" : etoile + lignes de liste
                const bool list = icon == Icon::favourites;
                auto starBox = list ? box.withWidth (s * 0.62f).withHeight (s * 0.62f).translated (-s * 0.12f, -s * 0.1f) : box.expanded (s * 0.12f);
                juce::Path star;
                star.addStar (starBox.getCentre(), 5, starBox.getWidth() * 0.22f, starBox.getWidth() * 0.52f);
                if (icon == Icon::star && ! getToggleState())
                    g.strokePath (star, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                else
                    g.fillPath (star);
                if (list)
                    for (int i = 0; i < 3; ++i)
                    {
                        const float y = box.getY() + s * (0.62f + 0.19f * (float) i);
                        const float x0 = i == 0 ? box.getX() + s * 0.62f : box.getX() - s * 0.05f;
                        g.drawLine (x0, y, box.getRight() + s * 0.1f, y, 1.6f);
                    }
                break;
            }

            case Icon::gear:
            {
                // roue dentee : 8 dents autour d'un anneau
                const auto c = box.getCentre();
                const float outer = s * 0.62f, inner = s * 0.44f;
                juce::Path gear;
                for (int i = 0; i < 16; ++i)
                {
                    const float a0 = juce::MathConstants<float>::twoPi * ((float) i - 0.5f) / 16.0f;
                    const float a1 = juce::MathConstants<float>::twoPi * ((float) i + 0.5f) / 16.0f;
                    const float rad = i % 2 == 0 ? outer : inner;
                    const auto p0 = c.getPointOnCircumference (rad, a0), p1 = c.getPointOnCircumference (rad, a1);
                    if (i == 0) gear.startNewSubPath (p0); else gear.lineTo (p0);
                    gear.lineTo (p1);
                }
                gear.closeSubPath();
                gear.addEllipse (juce::Rectangle<float> (s * 0.4f, s * 0.4f).withCentre (c));
                gear.setUsingNonZeroWinding (false);
                g.fillPath (gear);
                break;
            }

            case Icon::expand:
            case Icon::shrink:
            {
                // deux fleches en diagonale : vers les coins (agrandir) ou vers le centre (revenir)
                const float side = icon == Icon::expand ? 1.0f : -1.0f;
                for (float dir : { 1.0f, -1.0f })
                {
                    const auto corner = box.getCentre().translated (dir * s * 0.55f, -dir * s * 0.55f);
                    const auto middle = box.getCentre().translated (dir * s * 0.12f, -dir * s * 0.12f);
                    const auto tip = side > 0.0f ? corner : middle;
                    const float back = -side * dir * s * 0.34f;
                    p.startNewSubPath (corner);
                    p.lineTo (middle);
                    p.startNewSubPath (tip.translated (back, 0.0f));
                    p.lineTo (tip);
                    p.lineTo (tip.translated (0.0f, -back));
                }
                g.strokePath (p, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                break;
            }

            case Icon::close:
                g.drawLine ({ box.getTopLeft(), box.getBottomRight() }, 2.0f);
                g.drawLine ({ box.getTopRight(), box.getBottomLeft() }, 2.0f);
                break;
        }
    }

    //==============================================================================
    FileDragLabel::FileDragLabel()
    {
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void FileDragLabel::mouseEnter (const juce::MouseEvent&)
    {
        const bool has = getFile && getFile().existsAsFile();
        setMouseCursor (has ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    void FileDragLabel::mouseDrag (const juce::MouseEvent& e)
    {
        if (dragging || e.getDistanceFromDragStart() < 4 || ! getFile)
            return;
        const auto file = getFile();
        if (! file.existsAsFile())
            return;
        dragging = true;
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                                    [safe = juce::Component::SafePointer<FileDragLabel> (this)]
                                                                    { if (safe != nullptr) safe->dragging = false; });
    }

    DragGrip::DragGrip()
    {
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void DragGrip::paint (juce::Graphics& g)
    {
        const auto r = getLocalBounds().toFloat();
        if (isMouseOverOrDragging())
        {
            g.setColour (colour.withAlpha (0.18f));
            g.fillRoundedRectangle (r, 4.0f);
        }
        g.setColour (isMouseOverOrDragging() ? colour : colour.withAlpha (0.55f));
        const float dot = 3.0f, gap = 3.5f;
        const float x0 = r.getCentreX() - (dot + gap) * 0.5f, y0 = r.getCentreY() - (2.0f * dot + 2.5f * gap) * 0.5f - dot * 0.5f;
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 2; ++col)
                g.fillEllipse (x0 + (float) col * (dot + gap), y0 + (float) row * (dot + gap), dot, dot);
    }

    void DragGrip::mouseDrag (const juce::MouseEvent& e)
    {
        if (dragging || e.getDistanceFromDragStart() < 6 || ! makeFile)
            return;
        dragging = true;
        const auto file = makeFile();
        if (! file.existsAsFile())
            return;
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                                    [safe = juce::Component::SafePointer<DragGrip> (this)]
                                                                    { if (safe != nullptr) safe->dragging = false; });
    }

    void FileDragLabel::paint (juce::Graphics& g)
    {
        if (isMouseOverOrDragging() && getFile && getFile().existsAsFile())
        {
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        }
        juce::Label::paint (g);
    }

    //== Dovaky Sampler et Dovaky FX ==============================================
    juce::Font SamplerLook::getTextButtonFont (juce::TextButton&, int buttonHeight)
    {
        return juce::Font (juce::FontOptions (juce::jmin (12.5f, (float) buttonHeight * 0.5f), juce::Font::bold));
    }

    juce::Font SamplerLook::getComboBoxFont (juce::ComboBox&) { return juce::Font (juce::FontOptions (12.5f)); }

    juce::Label* SamplerLook::createSliderTextBox (juce::Slider& slider)
    {
        auto* label = DovakyLook::createSliderTextBox (slider);
        label->setFont (juce::Font (juce::FontOptions (11.0f)));
        return label;
    }

    int SamplerLook::getSliderThumbRadius (juce::Slider& slider)
    {
        // Faders d'EQ : la poignee est une barre fine, la course prend toute la hauteur
        return slider.getName() == "eq" ? 3 : DovakyLook::getSliderThumbRadius (slider);
    }

    void SamplerLook::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos, float minSliderPos,
                                        float maxSliderPos, juce::Slider::SliderStyle style, juce::Slider& slider)
    {
        if (slider.getName() != "eq")
        {
            DovakyLook::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
            return;
        }
        // Petit fader d'EQ : la barre part de 0 dB (le milieu) vers le haut ou le bas
        const auto track = juce::Rectangle<float> ((float) x + (float) width * 0.5f - 3.5f, (float) y - 3.0f, 7.0f, (float) height + 6.0f);
        g.setColour (colours::cellOff);
        g.fillRoundedRectangle (track, 4.0f);
        const float zero = (float) slider.getPositionOfValue (0.0);
        auto fill = juce::Rectangle<float>::leftTopRightBottom (track.getX(), juce::jmin (zero, sliderPos), track.getRight(), juce::jmax (zero, sliderPos));
        g.setColour (slider.findColour (juce::Slider::rotarySliderFillColourId).withMultipliedAlpha (slider.isEnabled() ? 1.0f : 0.5f));
        g.fillRoundedRectangle (fill.withHeight (juce::jmax (2.0f, fill.getHeight())), 3.0f);
        g.setColour (colours::textDim.withAlpha (0.7f));
        g.fillRect (track.getX() - 3.0f, zero - 0.5f, track.getWidth() + 6.0f, 1.0f);
        g.setColour (colours::text);
        g.fillRoundedRectangle (track.getX() - 5.0f, sliderPos - 2.5f, track.getWidth() + 10.0f, 5.0f, 2.5f);
    }

    void LedButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
    {
        const auto dot = getLocalBounds().toFloat().withSizeKeepingCentre (9.0f, 9.0f);
        if (highlighted || down)
        {
            g.setColour (juce::Colours::white.withAlpha (down ? 0.2f : 0.1f));
            g.fillEllipse (dot.expanded (3.0f));
        }
        // Toujours un rond plein : couleur de la piste si la section est allumee, gris sinon
        g.setColour (on ? colour : colours::cellOffAlt);
        g.fillEllipse (dot.expanded (1.0f));
    }
}
