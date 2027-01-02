#pragma once
#include <JuceHeader.h>

namespace look
{
    const juce::Colour ground { 0xff161718 }, panel { 0xff1f2022 }, raised { 0xff2a2c2f }, line { 0xff3a3c41 },
                       text { 0xfff2f2ee }, quiet { 0xffb9bab6 }, stripe { 0xff1c1d1f };

    /** A clip's colour says what it holds, the same everywhere in the app. Chosen by measurement to stay
        apart from each other for colour-blind eyes too, so change them together. Whole songs are neutral. */
    inline std::optional<juce::Colour> findPartColour (const juce::String& part)
    {
        if (part == "Vocals")                               return juce::Colour (0xffd6a90b);
        if (part == "Drums" || part == "Drum pattern")      return juce::Colour (0xffee5e55);
        if (part == "Bass")                                 return juce::Colour (0xff76b2ff);
        if (part == "Piano" || part == "Piano part")        return juce::Colour (0xffaf69e0);
        if (part == "Guitar")                               return juce::Colour (0xff87ee73);
        if (part == "Other")                                return juce::Colour (0xff189c94);
        return {};
    }

    inline juce::Colour forPart (const juce::String& clipName)
    {
        return findPartColour (clipName).value_or (juce::Colour (0xffd9d9d3));
    }

    inline juce::Font font (float size, bool bold = false)
    {
        return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
    }

    /** Breaks a name over lines, between words where it can. Only what doesn't fit on the last line is cut off. */
    inline juce::StringArray wrap (const juce::String& name, const juce::Font& f, int width, int maxLines)
    {
        auto fits = [&] (const juce::String& s) { return juce::GlyphArrangement::getStringWidth (f, s) <= (float) width; };
        juce::StringArray lines;
        auto rest = name.trim();
        while (rest.isNotEmpty() && lines.size() < maxLines - 1 && ! fits (rest))
        {
            int n = 1;
            while (n < rest.length() && fits (rest.substring (0, n + 1).trimEnd()))
                ++n;
            int at = n;
            if (rest[n] != ' ')
                while (at > 0 && ! juce::String (" -_").containsChar (rest[at - 1]))
                    --at;
            if (at < n / 3)
                at = n; // one very long word
            lines.add (rest.substring (0, at).trim());
            rest = rest.substring (at).trim();
        }
        if (rest.isNotEmpty())
            lines.add (rest);
        return lines;
    }

    struct Style : juce::LookAndFeel_V4
    {
        Style()
        {
            using namespace juce;
            setColour (ResizableWindow::backgroundColourId, ground);
            setColour (TextButton::buttonColourId, raised);
            setColour (TextButton::buttonOnColourId, text);
            setColour (TextButton::textColourOffId, text);
            setColour (TextButton::textColourOnId, ground);
            setColour (ToggleButton::textColourId, text);
            setColour (ToggleButton::tickColourId, text);
            setColour (ToggleButton::tickDisabledColourId, quiet);
            setColour (Label::textColourId, text);
            setColour (TextEditor::backgroundColourId, ground);
            setColour (TextEditor::textColourId, text);
            setColour (TextEditor::outlineColourId, line);
            setColour (TextEditor::focusedOutlineColourId, text);
            setColour (ComboBox::backgroundColourId, ground);
            setColour (ComboBox::textColourId, text);
            setColour (ComboBox::outlineColourId, line);
            setColour (ComboBox::arrowColourId, quiet);
            setColour (Slider::trackColourId, text);
            setColour (Slider::backgroundColourId, line);
            setColour (Slider::thumbColourId, text);
            setColour (ScrollBar::thumbColourId, Colour (0xff6b6e74));
            setColour (PopupMenu::backgroundColourId, raised);
            setColour (PopupMenu::textColourId, text);
            setColour (PopupMenu::highlightedBackgroundColourId, line);
            setColour (AlertWindow::backgroundColourId, panel);
            setColour (AlertWindow::textColourId, text);
            setColour (AlertWindow::outlineColourId, line);
            setColour (TooltipWindow::backgroundColourId, raised);
            setColour (TooltipWindow::textColourId, text);
            setColour (ProgressBar::backgroundColourId, ground);
            setColour (ProgressBar::foregroundColourId, text);
        }

        void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool down) override
        {
            auto r = b.getLocalBounds().toFloat().reduced (0.5f);
            auto fill = over || down ? c.contrasting (down ? 0.16f : 0.08f) : c;
            g.setColour (b.isEnabled() ? fill : fill.withMultipliedAlpha (0.5f));
            g.fillRoundedRectangle (r, 5.0f);
            if (const auto part = b.getProperties()["part"].toString(); part.isNotEmpty()) // adds this kind of audio
            {
                g.setColour (forPart (part));
                g.fillRoundedRectangle (r.reduced (6.0f, 9.0f).withWidth (4.0f), 2.0f);
            }
            g.setColour (b.hasKeyboardFocus (true) ? text : line);
            g.drawRoundedRectangle (r, 5.0f, 1.0f);
        }

        juce::Font getTextButtonFont (juce::TextButton&, int height) override   { return font (height < 30 ? 12.5f : 14.5f); }
    };

    /** Play, pause and back to the start, drawn rather than typed so they look the same with any font. */
    struct TransportButton : juce::TextButton
    {
        enum class Shape { play, pause, toStart };
        explicit TransportButton (Shape s) : shape (s)  { show (s); }

        void show (Shape s)
        {
            setTitle (s == Shape::play ? "Play" : s == Shape::pause ? "Pause" : "Back to the start");
            if (std::exchange (shape, s) != s)
                repaint();
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            getLookAndFeel().drawButtonBackground (g, *this, findColour (buttonColourId), over, down);
            auto r = getLocalBounds().toFloat().withSizeKeepingCentre (16.0f, 16.0f);
            juce::Path p;
            if (shape == Shape::play)
                p.addTriangle (r.getX() + 1.5f, r.getY(), r.getX() + 1.5f, r.getBottom(), r.getRight(), r.getCentreY());
            else if (shape == Shape::pause)
            {
                p.addRectangle (r.withWidth (5.0f).translated (1.5f, 0));
                p.addRectangle (r.withWidth (5.0f).translated (9.5f, 0));
            }
            else
            {
                p.addRectangle (r.withWidth (2.5f).translated (1.0f, 0));
                p.addTriangle (r.getRight() - 1.0f, r.getY(), r.getRight() - 1.0f, r.getBottom(), r.getX() + 4.0f, r.getCentreY());
            }
            g.setColour (findColour (textColourOffId));
            g.fillPath (p);
        }

        Shape shape;
    };

    inline void makePrimary (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, text);
        b.setColour (juce::TextButton::textColourOffId, ground);
    }
}
